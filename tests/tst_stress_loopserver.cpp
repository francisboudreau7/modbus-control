// Thread stress on the Loop Simulator's Modbus server and controller.
//
// Several client threads write and read every register of the LoopServer while the main thread
// drives the LoopController (ticks, local setters, process switches, scenario loads). Thread
// timing is not deterministic, so the checks inside the stress phases are invariants (a reply is
// always an acknowledgement or the exception the rules prescribe, values stay in range); the exact
// "acknowledged write appears / refused write changes nothing / local change wins" checks run at
// checkpoints where the client threads are paused.

#include "ControlLoop.h"
#include "LoopController.h"
#include "ProcessModel.h"
#include "RawModbusClient.h"
#include "Scenario.h"
#include "TestSupport.h"

#include <QDir>
#include <QElapsedTimer>
#include <QThread>
#include <QtTest>

#include <atomic>
#include <chrono>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <mutex>
#include <vector>

using namespace mbloop;
using mbtest::RawModbusClient;
using mbtest::TestRandom;

namespace {

/// Disturbance slots of a process, taken from its ParamSpecs.
struct SlotInfo {
    int count = 0; ///< enabled slots (contiguous from 0)
    float min[3] = {0, 0, 0};
    float max[3] = {0, 0, 0};
    QString key[3];
};

struct InfoTable {
    SlotInfo info[3];
    const SlotInfo &of(ProcessKind kind) const { return info[static_cast<int>(kind)]; }
    const SlotInfo &of(int kind) const { return info[kind]; }
};

InfoTable buildInfoTable()
{
    InfoTable table;
    for (const ProcessKind kind : {ProcessKind::Level, ProcessKind::Flow, ProcessKind::Temperature}) {
        SlotInfo &si = table.info[static_cast<int>(kind)];
        for (const ParamSpec &spec : createProcess(kind)->paramSpecs()) {
            if (spec.disturbanceSlot < 0 || spec.disturbanceSlot > 2)
                continue;
            const size_t s = static_cast<size_t>(spec.disturbanceSlot);
            si.min[s] = static_cast<float>(spec.min);
            si.max[s] = static_cast<float>(spec.max);
            si.key[s] = spec.key;
            si.count = std::max(si.count, spec.disturbanceSlot + 1);
        }
    }
    return table;
}

constexpr ProcessKind kKinds[] = {ProcessKind::Level, ProcessKind::Flow, ProcessKind::Temperature};

/// State shared by the main thread and the client threads.
struct Shared {
    std::atomic<bool> stop{false};
    std::atomic<bool> pause{false};
    std::atomic<int> paused{0};
    std::atomic<int> alive{0};
    /// Odd while the main thread switches the process (setProcess / loadScenario), even otherwise;
    /// a client request that saw the same even value before and after was served by a loop whose
    /// process (kind) did not change meanwhile.
    std::atomic<unsigned> gen{0};
    std::atomic<int> kind{0};
    std::atomic<long> requests{0};
    std::atomic<long> acks{0};
    std::atomic<long> exceptions{0};
    std::atomic<long> stableChecks{0};
    InfoTable table;
    std::mutex mutex;
    QStringList errors;

    void fail(const QString &message)
    {
        std::lock_guard lock(mutex);
        if (errors.size() < 20)
            errors << message;
    }
    void check(bool ok, const QString &message)
    {
        if (!ok)
            fail(message);
    }
    QString firstErrors()
    {
        std::lock_guard lock(mutex);
        return errors.join(QLatin1String("; "));
    }
    bool hasErrors()
    {
        std::lock_guard lock(mutex);
        return !errors.isEmpty();
    }
};

/// Runs `change` (a process switch) between two increments of the generation counter.
void switching(Shared &sh, LoopController &ctrl, const std::function<void()> &change)
{
    sh.gen.fetch_add(1);
    change();
    sh.kind = static_cast<int>(ctrl.process());
    sh.gen.fetch_add(1);
}

struct Rx {
    bool got = false;
    int exc = 0; ///< 0 = acknowledged
    QVector<quint16> regs;
    QByteArray pdu;
    bool stable = false; ///< no process switch while the request was served
    int kind = 0;        ///< the running process when stable
    unsigned gen = 0;
};

Rx exchange(RawModbusClient &c, Shared &sh, const QByteArray &pdu)
{
    Rx r;
    r.gen = sh.gen.load();
    r.kind = sh.kind.load();
    r.pdu = c.request(pdu);
    const unsigned g2 = sh.gen.load();
    r.stable = r.gen == g2 && (r.gen & 1u) == 0;
    sh.requests.fetch_add(1);
    if (r.pdu.isEmpty()) {
        sh.fail(QStringLiteral("no reply to a request (fc %1)").arg(static_cast<unsigned char>(pdu[0])));
        return r;
    }
    r.got = true;
    r.exc = RawModbusClient::exceptionCode(r.pdu);
    r.regs = RawModbusClient::replyRegisters(r.pdu);
    (r.exc == 0 ? sh.acks : sh.exceptions).fetch_add(1);
    return r;
}

void appendFloat(QVector<quint16> &regs, float v)
{
    regs += RawModbusClient::floatRegisters(v);
}

float wildFloat(TestRandom &rng)
{
    const int pick = rng.intIn(0, 19);
    if (pick == 0)
        return std::numeric_limits<float>::quiet_NaN();
    if (pick == 1)
        return std::numeric_limits<float>::infinity();
    if (pick <= 4)
        return static_cast<float>(rng.uniform(-30.0, 0.0));
    if (pick <= 7)
        return static_cast<float>(rng.uniform(100.0, 400.0));
    return static_cast<float>(rng.uniform(0.0, 100.0));
}

bool inRange(float v, float lo, float hi)
{
    return std::isfinite(v) && v >= lo && v <= hi;
}

/// `outcome` must be `exact` when the request ran on a stable loop and `exact` >= 0, else one of
/// `allowed`.
void verdict(Shared &sh, const char *op, const Rx &rx, int exact, std::initializer_list<int> allowed)
{
    if (!rx.got)
        return;
    if (rx.stable && exact >= 0) {
        sh.stableChecks.fetch_add(1);
        sh.check(rx.exc == exact,
                 QStringLiteral("%1: outcome %2, expected %3 (stable loop, kind %4)")
                     .arg(QLatin1String(op)).arg(rx.exc).arg(exact).arg(rx.kind));
        return;
    }
    bool ok = false;
    for (const int a : allowed)
        ok = ok || a == rx.exc;
    sh.check(ok, QStringLiteral("%1: unexpected outcome %2 (kind %3)").arg(QLatin1String(op)).arg(rx.exc).arg(rx.kind));
}

/// Plausibility of a holding-register read starting at `addr`: float values in range.
void checkHoldingValues(Shared &sh, const Rx &rx, unsigned addr)
{
    if (!rx.got || rx.exc != 0)
        return;
    for (int i = 0; i + 1 < rx.regs.size(); i += 2) {
        const unsigned reg = addr + static_cast<unsigned>(i);
        const float v = RawModbusClient::registersToFloat(rx.regs[i], rx.regs[i + 1]);
        float lo = 0, hi = 100;
        if (reg == 4) {
            hi = 50;
        } else if (reg == 6) {
            hi = 10;
        } else if (reg >= 8) {
            const unsigned slot = (reg - 8) / 2;
            if (!rx.stable || slot > 2) { // a loop switch may be in between: only sanity
                lo = -1e9f;
                hi = 1e9f;
            } else {
                lo = sh.table.of(rx.kind).min[slot];
                hi = sh.table.of(rx.kind).max[slot];
            }
        }
        sh.check(inRange(v, lo, hi),
                 QStringLiteral("holding register %1 read %2, outside %3..%4 (stable %5, kind %6)")
                     .arg(reg).arg(static_cast<double>(v)).arg(static_cast<double>(lo)).arg(static_cast<double>(hi))
                     .arg(rx.stable).arg(rx.kind));
    }
}

/// One random operation of a generic client.
void genericOp(RawModbusClient &c, Shared &sh, TestRandom &rng, bool slotWrites = true)
{
    int op = rng.intIn(0, 15);
    if (!slotWrites && op >= 6 && op <= 8)
        op = 15; // a dedicated-slot client must be the only writer of its slot
    switch (op) {
    case 0: { // SP
        const float v = wildFloat(rng);
        const Rx rx = exchange(c, sh, RawModbusClient::writeRegisters(0, RawModbusClient::floatRegisters(v)));
        verdict(sh, "write SP", rx, inRange(v, 0, 100) ? 0 : 3, {0, 3});
        break;
    }
    case 1: { // OUT: acknowledged, or refused in Auto / Relay
        const float v = wildFloat(rng);
        const Rx rx = exchange(c, sh, RawModbusClient::writeRegisters(2, RawModbusClient::floatRegisters(v)));
        if (inRange(v, 0, 100))
            verdict(sh, "write OUT", rx, -1, {0, 3});
        else
            verdict(sh, "write OUT out of range", rx, 3, {3});
        break;
    }
    case 2: { // SP + OUT in one request
        const float sp = wildFloat(rng);
        const float out = wildFloat(rng);
        QVector<quint16> regs;
        appendFloat(regs, sp);
        appendFloat(regs, out);
        const Rx rx = exchange(c, sh, RawModbusClient::writeRegisters(0, regs));
        if (inRange(sp, 0, 100) && inRange(out, 0, 100))
            verdict(sh, "write SP+OUT", rx, -1, {0, 3});
        else
            verdict(sh, "write SP+OUT invalid", rx, 3, {3});
        break;
    }
    case 3: { // A/M coil
        const Rx rx = exchange(c, sh, RawModbusClient::writeCoil(0, rng.chance(0.5)));
        verdict(sh, "write coil 0", rx, 0, {0});
        break;
    }
    case 4: { // relay coil (less often on)
        const Rx rx = exchange(c, sh, RawModbusClient::writeCoil(1, rng.chance(0.3)));
        verdict(sh, "write coil 1", rx, 0, {0});
        break;
    }
    case 5: { // relay d / h
        const float d = static_cast<float>(rng.uniform(-5.0, 55.0));
        const float h = static_cast<float>(rng.uniform(-1.0, 11.0));
        QVector<quint16> regs;
        appendFloat(regs, d);
        appendFloat(regs, h);
        const Rx rx = exchange(c, sh, RawModbusClient::writeRegisters(4, regs));
        verdict(sh, "write relay d/h", rx, inRange(d, 0, 50) && inRange(h, 0, 10) ? 0 : 3, {0, 3});
        break;
    }
    case 6:
    case 7:
    case 8: { // one or more disturbance slots
        const int first = rng.intIn(0, 2);
        const int n = op == 6 ? 1 : rng.intIn(1, 3 - first);
        QVector<quint16> regs;
        QVector<float> values;
        for (int i = 0; i < n; ++i) {
            const SlotInfo &si = sh.table.of(sh.kind.load());
            const int slot = first + i;
            float v = wildFloat(rng);
            if (slot < si.count && rng.chance(0.7))
                v = static_cast<float>(rng.uniform(si.min[slot], si.max[slot]));
            values << v;
            appendFloat(regs, v);
        }
        const Rx rx = exchange(c, sh, RawModbusClient::writeRegisters(static_cast<quint16>(8 + 2 * first), regs));
        int exact = 0;
        if (rx.stable) {
            const SlotInfo &si = sh.table.of(rx.kind);
            if (first + n > si.count) {
                exact = 2;
            } else {
                for (int i = 0; i < n; ++i)
                    if (!inRange(values[i], si.min[first + i], si.max[first + i]))
                        exact = 3;
            }
        }
        verdict(sh, "write slots", rx, exact, {0, 2, 3});
        break;
    }
    case 9:
    case 10:
    case 11: { // holding read
        const unsigned addr = static_cast<unsigned>(rng.intIn(0, 6) * 2);
        const unsigned count = static_cast<unsigned>(rng.intIn(1, static_cast<int>((14 - addr) / 2)) * 2);
        const Rx rx = exchange(c, sh, RawModbusClient::readRegisters(3, static_cast<quint16>(addr), static_cast<quint16>(count)));
        int exact = 0;
        if (rx.stable && addr + count > 8u + 2u * static_cast<unsigned>(sh.table.of(rx.kind).count))
            exact = 2;
        verdict(sh, "read holding", rx, exact, {0, 2});
        if (rx.got && rx.exc == 0)
            sh.check(rx.regs.size() == static_cast<int>(count),
                     QStringLiteral("holding read returned %1 registers, asked %2").arg(rx.regs.size()).arg(count));
        checkHoldingValues(sh, rx, addr);
        break;
    }
    case 12: { // input read
        const quint16 addr = rng.chance(0.5) ? 0 : 2;
        const quint16 count = addr == 0 ? static_cast<quint16>(rng.chance(0.5) ? 2 : 4) : 2;
        const Rx rx = exchange(c, sh, RawModbusClient::readRegisters(4, addr, count));
        verdict(sh, "read input", rx, 0, {0});
        if (rx.got && rx.exc == 0) {
            sh.check(rx.regs.size() == count, QStringLiteral("input read returned %1 registers").arg(rx.regs.size()));
            for (int i = 0; i + 1 < rx.regs.size(); i += 2) {
                const float v = RawModbusClient::registersToFloat(rx.regs[i], rx.regs[i + 1]);
                sh.check(inRange(v, 0, 100), QStringLiteral("input register %1 read %2").arg(addr + i).arg(static_cast<double>(v)));
            }
        }
        break;
    }
    case 13: { // coil read
        const Rx rx = exchange(c, sh, RawModbusClient::readBits(1, static_cast<quint16>(rng.intIn(0, 1)), 1));
        verdict(sh, "read coil", rx, 0, {0});
        break;
    }
    case 14: { // addresses that are never served
        const int which = rng.intIn(0, 4);
        QByteArray pdu;
        if (which == 0)
            pdu = RawModbusClient::readRegisters(3, 1, 2); // odd start
        else if (which == 1)
            pdu = RawModbusClient::readRegisters(3, 14, 2); // beyond the largest map
        else if (which == 2)
            pdu = RawModbusClient::readRegisters(4, 4, 2); // reserved input registers
        else if (which == 3)
            pdu = RawModbusClient::writeRegister(0, 1); // FC06 is not served
        else
            pdu = RawModbusClient::writeCoil(2, true); // reserved coil
        const Rx rx = exchange(c, sh, pdu);
        verdict(sh, "illegal address", rx, 2, {2});
        break;
    }
    default: { // read everything the current process serves, as one request
        const unsigned count = 8u + 2u * static_cast<unsigned>(sh.table.of(sh.kind.load()).count);
        const Rx rx = exchange(c, sh, RawModbusClient::readRegisters(3, 0, static_cast<quint16>(count)));
        verdict(sh, "read all holding", rx, -1, {0, 2});
        checkHoldingValues(sh, rx, 0);
        break;
    }
    }
}

/// Client thread with a dedicated disturbance slot: write, then read it back. When no process
/// switch happened in between and nobody else writes that slot, the read must return what was
/// written (the main thread's ticks apply the write to the process and publish it again).
void dedicatedOp(RawModbusClient &c, Shared &sh, TestRandom &rng, int slot)
{
    if (rng.chance(0.3)) {
        genericOp(c, sh, rng, false);
        return;
    }
    const SlotInfo &guess = sh.table.of(sh.kind.load());
    float v = wildFloat(rng);
    if (slot < guess.count && rng.chance(0.8))
        v = static_cast<float>(rng.uniform(guess.min[slot], guess.max[slot]));
    const Rx w = exchange(c, sh, RawModbusClient::writeRegisters(static_cast<quint16>(8 + 2 * slot), RawModbusClient::floatRegisters(v)));
    if (!w.got)
        return;
    if (w.stable) {
        const SlotInfo &si = sh.table.of(w.kind);
        const int exact = slot >= si.count ? 2 : (inRange(v, si.min[slot], si.max[slot]) ? 0 : 3);
        verdict(sh, "write own slot", w, exact, {0, 2, 3});
    } else {
        verdict(sh, "write own slot", w, -1, {0, 2, 3});
    }
    if (rng.chance(0.3))
        QThread::usleep(static_cast<unsigned long>(rng.intIn(0, 3000))); // let a tick pass
    const Rx r = exchange(c, sh, RawModbusClient::readRegisters(3, static_cast<quint16>(8 + 2 * slot), 2));
    if (!r.got)
        return;
    if (w.stable && r.stable && w.gen == r.gen) {
        const SlotInfo &si = sh.table.of(r.kind);
        if (slot >= si.count) {
            verdict(sh, "read disabled own slot", r, 2, {2});
        } else {
            verdict(sh, "read own slot", r, 0, {0});
            if (w.exc == 0 && r.exc == 0 && r.regs.size() == 2) {
                const float got = RawModbusClient::registersToFloat(r.regs[0], r.regs[1]);
                sh.check(got == v, QStringLiteral("slot %1: acknowledged write %2 read back as %3 (kind %4)")
                                       .arg(slot).arg(static_cast<double>(v)).arg(static_cast<double>(got)).arg(r.kind));
            }
        }
    }
    checkHoldingValues(sh, r, static_cast<unsigned>(8 + 2 * slot));
}

void clientMain(Shared &sh, quint16 port, quint64 seed, int dedicatedSlot)
{
    RawModbusClient c;
    if (!c.connectTo(QStringLiteral("127.0.0.1"), port)) {
        sh.fail(QStringLiteral("client cannot connect"));
        sh.alive.fetch_sub(1);
        return;
    }
    TestRandom rng(seed);
    while (!sh.stop.load() && !sh.hasErrors()) {
        if (sh.pause.load()) {
            sh.paused.fetch_add(1);
            while (sh.pause.load() && !sh.stop.load())
                QThread::usleep(500);
            sh.paused.fetch_sub(1);
            continue;
        }
        if (dedicatedSlot >= 0)
            dedicatedOp(c, sh, rng, dedicatedSlot);
        else
            genericOp(c, sh, rng);
    }
    sh.alive.fetch_sub(1);
}

/// Client threads, stopped and joined by the destructor.
class Pool
{
public:
    Pool(Shared &sh, quint16 port, int n, quint64 seed, bool dedicated) : m_sh(sh)
    {
        sh.stop = false;
        sh.pause = false;
        sh.alive = n;
        for (int i = 0; i < n; ++i) {
            const int slot = dedicated ? i % 3 : -1;
            m_threads.emplace_back(clientMain, std::ref(sh), port, seed * 7919u + static_cast<quint64>(i), slot);
        }
    }
    ~Pool() { stop(); }
    void stop()
    {
        m_sh.stop = true;
        m_sh.pause = false;
        for (std::thread &t : m_threads)
            if (t.joinable())
                t.join();
        m_threads.clear();
    }
    /// All live clients are between two requests. False when that takes more than 10 s.
    bool pauseAll()
    {
        m_sh.pause = true;
        QElapsedTimer t;
        t.start();
        while (m_sh.paused.load() < m_sh.alive.load()) {
            if (t.elapsed() > 10000)
                return false;
            QThread::usleep(300);
        }
        return true;
    }
    void resume()
    {
        m_sh.pause = false;
        QElapsedTimer t;
        t.start();
        while (m_sh.paused.load() > 0 && t.elapsed() < 10000)
            QThread::usleep(300);
    }

private:
    Shared &m_sh;
    std::vector<std::thread> m_threads;
};

std::vector<Scenario> loadExamples()
{
    std::vector<Scenario> list;
    const QDir dir(QStringLiteral(MC_EXAMPLES_DIR));
    for (const QString &name : dir.entryList({QStringLiteral("*.mbloop")}, QDir::Files, QDir::Name)) {
        QString error;
        const std::optional<Scenario> s = loadScenario(dir.filePath(name), &error);
        if (s)
            list.push_back(*s);
    }
    return list;
}

bool nearly(double a, double b, double tol = 1e-3)
{
    return std::abs(a - b) <= tol;
}

int outcome(RawModbusClient &c, const QByteArray &pdu)
{
    const QByteArray reply = c.request(pdu);
    if (reply.isEmpty())
        return -1;
    return RawModbusClient::exceptionCode(reply);
}

float readFloat(RawModbusClient &c, quint8 fc, quint16 addr)
{
    const QVector<quint16> regs = RawModbusClient::replyRegisters(c.request(RawModbusClient::readRegisters(fc, addr, 2)));
    return regs.size() == 2 ? RawModbusClient::registersToFloat(regs[0], regs[1]) : std::numeric_limits<float>::quiet_NaN();
}

int readCoil(RawModbusClient &c, quint16 addr)
{
    const QByteArray reply = c.request(RawModbusClient::readBits(1, addr, 1));
    if (reply.size() < 3 || RawModbusClient::exceptionCode(reply) != 0)
        return -1;
    return reply[2] & 1;
}

QByteArray writeFloat(quint16 addr, float v)
{
    return RawModbusClient::writeRegisters(addr, RawModbusClient::floatRegisters(v));
}

} // namespace

class TstStressLoopserver : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void quiescedRules_data();
    void quiescedRules();
    void examplesServe();
    void switchStorm();
    void mixedStress();
    void connectionChurn();

private:
    void quiesced(LoopController &ctrl, RawModbusClient &c, TestRandom &rng);
    void runStress(const char *what, std::uint64_t seed, int clients, bool dedicated, int durationMs, bool fullOps);

    InfoTable m_table;
    std::vector<Scenario> m_examples;
};

void TstStressLoopserver::initTestCase()
{
    m_table = buildInfoTable();
    m_examples = loadExamples();
    QVERIFY2(m_examples.size() >= 5, "shipped examples not found");
    QCOMPARE(m_table.of(ProcessKind::Level).count, 3);
    QCOMPARE(m_table.of(ProcessKind::Flow).count, 2);
    QCOMPARE(m_table.of(ProcessKind::Temperature).count, 3);
}

/// Exact checks with the client threads absent or paused; `c` is a connected client.
void TstStressLoopserver::quiesced(LoopController &ctrl, RawModbusClient &c, TestRandom &rng)
{
    ctrl.setRelayOn(false);
    ctrl.setAuto(false);
    ctrl.tickFor(0);
    const SlotInfo &si = m_table.of(ctrl.process());
    ControlLoop &loop = ctrl.loop();
    const QByteArray nameBytes = processId(ctrl.process()).toUtf8();
    const char *pname = nameBytes.constData();
    auto fl = [&](double lo, double hi) { return static_cast<float>(rng.uniform(lo, hi)); };

    // Mode coil follows the controller (ON = Manual).
    QVERIFY2(readCoil(c, 0) == 1, pname);

    // An acknowledged OUT write is in the loop after the next tick, and readable.
    {
        const float v = fl(1, 99);
        QVERIFY2(outcome(c, writeFloat(2, v)) == 0, pname);
        ctrl.tickFor(0);
        QVERIFY2(nearly(loop.outPct(), v), pname);
        QVERIFY2(readFloat(c, 3, 2) == v, pname);
    }
    // Same for SP, also when written together with OUT.
    {
        const float sp = fl(1, 99);
        const float out = fl(1, 99);
        QVector<quint16> regs;
        appendFloat(regs, sp);
        appendFloat(regs, out);
        QVERIFY2(outcome(c, RawModbusClient::writeRegisters(0, regs)) == 0, pname);
        ctrl.tickFor(0);
        QVERIFY2(nearly(loop.spPct(), sp) && nearly(loop.outPct(), out), pname);
        QVERIFY2(readFloat(c, 3, 0) == sp && readFloat(c, 3, 2) == out, pname);
    }
    // Refused writes change nothing: out of range, NaN, and SP in a refused combined write.
    {
        const double sp0 = loop.spPct();
        const double out0 = loop.outPct();
        QVERIFY2(outcome(c, writeFloat(2, 150.0f)) == 3, pname);
        QVERIFY2(outcome(c, writeFloat(0, -1.0f)) == 3, pname);
        QVERIFY2(outcome(c, writeFloat(2, std::numeric_limits<float>::quiet_NaN())) == 3, pname);
        QVector<quint16> regs;
        appendFloat(regs, 12.5f);
        appendFloat(regs, 180.0f);
        QVERIFY2(outcome(c, RawModbusClient::writeRegisters(0, regs)) == 3, pname);
        ctrl.tickFor(0);
        QVERIFY2(nearly(loop.spPct(), sp0) && nearly(loop.outPct(), out0), pname);
    }
    // Disturbance slots: acknowledged writes reach the process, refused ones do not; slots the
    // process does not have are illegal addresses, also inside a longer read.
    for (int s = 0; s < 3; ++s) {
        const quint16 addr = static_cast<quint16>(8 + 2 * s);
        if (s >= si.count) {
            QVERIFY2(outcome(c, RawModbusClient::readRegisters(3, addr, 2)) == 2, pname);
            QVERIFY2(outcome(c, writeFloat(addr, 1.0f)) == 2, pname);
            QVERIFY2(outcome(c, RawModbusClient::readRegisters(3, 0, static_cast<quint16>(addr + 2))) == 2, pname);
            continue;
        }
        const float v = fl(si.min[s], si.max[s]);
        QVERIFY2(outcome(c, writeFloat(addr, v)) == 0, pname);
        ctrl.tickFor(0);
        QVERIFY2(nearly(loop.process().param(si.key[s]), v), qUtf8Printable(QStringLiteral("%1 slot %2").arg(pname).arg(s)));
        QVERIFY2(readFloat(c, 3, addr) == v, pname);
        QVERIFY2(outcome(c, writeFloat(addr, si.max[s] + 1.0f)) == 3, pname);
        QVERIFY2(outcome(c, writeFloat(addr, std::numeric_limits<float>::infinity())) == 3, pname);
        ctrl.tickFor(0);
        QVERIFY2(nearly(loop.process().param(si.key[s]), v), pname);
        QVERIFY2(readFloat(c, 3, addr) == v, pname);
    }
    if (si.count > 0)
        QVERIFY2(outcome(c, RawModbusClient::readRegisters(3, 8, static_cast<quint16>(2 * si.count))) == 0, pname);

    // A local change made after a client write wins on the next tick.
    {
        const float a = fl(1, 40);
        const float b = fl(60, 99);
        QVERIFY2(outcome(c, writeFloat(2, a)) == 0, pname);
        ctrl.setOut(b);
        ctrl.tickFor(0);
        QVERIFY2(nearly(loop.outPct(), b), pname);
        QVERIFY2(readFloat(c, 3, 2) == static_cast<float>(loop.outPct()), pname);
        QVERIFY2(outcome(c, writeFloat(0, a)) == 0, pname);
        ctrl.setSp(b);
        ctrl.tickFor(0);
        QVERIFY2(nearly(loop.spPct(), b), pname);
        if (si.count > 0) {
            const float x = si.min[0] + (si.max[0] - si.min[0]) * 0.25f;
            const float y = si.min[0] + (si.max[0] - si.min[0]) * 0.75f;
            QVERIFY2(outcome(c, writeFloat(8, x)) == 0, pname);
            QVERIFY2(ctrl.setParam(si.key[0], y), pname);
            ctrl.tickFor(0);
            QVERIFY2(nearly(loop.process().param(si.key[0]), y), pname);
            QVERIFY2(readFloat(c, 3, 8) == static_cast<float>(y), pname);
        }
        if (ctrl.process() == ProcessKind::Level) {
            QVERIFY2(outcome(c, writeFloat(8, 20.0f)) == 0, pname);
            ctrl.setPumpSpeed(80.0);
            QVERIFY2(outcome(c, writeFloat(10, 30.0f)) == 0, pname);
            ctrl.setHvOpening(70.0);
            ctrl.tickFor(0);
            QVERIFY2(nearly(loop.process().param(QStringLiteral("pumpSpeedPct")), 80.0), pname);
            QVERIFY2(nearly(loop.process().param(QStringLiteral("hvOpeningPct")), 70.0), pname);
        }
    }
    // An acknowledged OUT write is not lost by switching to Auto right after it.
    {
        const float a = fl(10, 90);
        QVERIFY2(outcome(c, writeFloat(2, a)) == 0, pname);
        ctrl.setAuto(true);
        QVERIFY2(nearly(loop.outPct(), a), pname);
        QVERIFY2(readCoil(c, 0) == 0, pname);
    }
    // Auto: OUT is closed to clients, SP and the slots are not; the A/M coil is always accepted.
    {
        const double out0 = loop.outPct();
        QVERIFY2(outcome(c, writeFloat(2, 33.0f)) == 3, pname);
        const float sp = fl(10, 90);
        QVERIFY2(outcome(c, writeFloat(0, sp)) == 0, pname);
        QVector<quint16> regs;
        appendFloat(regs, 44.0f);
        appendFloat(regs, 55.0f);
        QVERIFY2(outcome(c, RawModbusClient::writeRegisters(0, regs)) == 3, pname); // SP part not written either
        if (si.count > 0)
            QVERIFY2(outcome(c, writeFloat(8, fl(si.min[0], si.max[0]))) == 0, pname);
        ctrl.tickFor(0);
        QVERIFY2(nearly(loop.outPct(), out0), pname);
        QVERIFY2(nearly(loop.spPct(), sp), pname);
        QVERIFY2(outcome(c, RawModbusClient::writeCoil(0, true)) == 0, pname);
        ctrl.tickFor(0);
        QVERIFY2(!loop.isAuto() && readCoil(c, 0) == 1, pname);
        QVERIFY2(outcome(c, RawModbusClient::writeCoil(0, false)) == 0, pname);
        ctrl.tickFor(0);
        QVERIFY2(loop.isAuto() && readCoil(c, 0) == 0, pname);
    }
    // Relay test through coil 1, relay d / h through registers 4-7.
    {
        const float d = fl(1, 40);
        const float h = fl(0.1, 9);
        QVector<quint16> regs;
        appendFloat(regs, d);
        appendFloat(regs, h);
        QVERIFY2(outcome(c, RawModbusClient::writeRegisters(4, regs)) == 0, pname);
        QVERIFY2(outcome(c, writeFloat(4, 51.0f)) == 3, pname);
        QVERIFY2(outcome(c, writeFloat(6, 11.0f)) == 3, pname);
        QVERIFY2(outcome(c, RawModbusClient::writeCoil(1, true)) == 0, pname);
        ctrl.tickFor(0);
        QVERIFY2(loop.isRelay() && readCoil(c, 1) == 1, pname);
        QVERIFY2(nearly(loop.relay().dPct, d) && nearly(loop.relay().hPct, h), pname);
        QVERIFY2(outcome(c, writeFloat(2, 20.0f)) == 3, pname);
        QVERIFY2(outcome(c, RawModbusClient::writeCoil(1, false)) == 0, pname);
        ctrl.tickFor(0);
        QVERIFY2(!loop.isRelay() && readCoil(c, 1) == 0, pname);
    }
    ctrl.setAuto(false);
    ctrl.tickFor(0);
    // The reads of every enabled slot stay inside the running loop's ranges.
    for (int s = 0; s < si.count; ++s) {
        const float v = readFloat(c, 3, static_cast<quint16>(8 + 2 * s));
        QVERIFY2(inRange(v, si.min[s], si.max[s]), pname);
    }
}

void TstStressLoopserver::quiescedRules_data()
{
    QTest::addColumn<int>("kind");
    QTest::newRow("level") << static_cast<int>(ProcessKind::Level);
    QTest::newRow("flow") << static_cast<int>(ProcessKind::Flow);
    QTest::newRow("temperature") << static_cast<int>(ProcessKind::Temperature);
}

void TstStressLoopserver::quiescedRules()
{
    QFETCH(int, kind);
    mbtest::Watchdog wd(30, QStringLiteral("quiescedRules"));
    LoopController ctrl;
    QString error;
    QVERIFY2(ctrl.startServer(QStringLiteral("127.0.0.1"), 0, &error), qUtf8Printable(error));
    RawModbusClient c;
    QVERIFY(c.connectTo(QStringLiteral("127.0.0.1"), ctrl.server().port()));
    ctrl.setProcess(static_cast<ProcessKind>(kind));
    TestRandom rng(mbtest::testSeed(391001u + static_cast<unsigned>(kind), "quiescedRules"));
    for (int i = 0; i < mbtest::scaled(3, 20); ++i) {
        quiesced(ctrl, c, rng);
        if (QTest::currentTestFailed())
            return;
    }
}

void TstStressLoopserver::examplesServe()
{
    mbtest::Watchdog wd(40, QStringLiteral("examplesServe"));
    LoopController ctrl;
    QString error;
    QVERIFY2(ctrl.startServer(QStringLiteral("127.0.0.1"), 0, &error), qUtf8Printable(error));
    RawModbusClient c;
    QVERIFY(c.connectTo(QStringLiteral("127.0.0.1"), ctrl.server().port()));
    TestRandom rng(mbtest::testSeed(391002, "examplesServe"));
    for (int round = 0; round < mbtest::scaled(1, 5); ++round) {
        for (size_t i = 0; i < m_examples.size(); ++i) {
            const Scenario &s = m_examples[i];
            ctrl.loadScenario(s);
            QCOMPARE(ctrl.process(), s.process);
            // The scenario's mode and SP are what the server publishes.
            QCOMPARE(readCoil(c, 0), s.autoMode ? 0 : 1);
            QVERIFY(nearly(readFloat(c, 3, 0), ctrl.loop().spPct(), 1e-3));
            quiesced(ctrl, c, rng);
            if (QTest::currentTestFailed()) {
                qWarning("failed after scenario %zu (process %s)", i, qUtf8Printable(processId(s.process)));
                return;
            }
        }
    }
}

void TstStressLoopserver::runStress(const char *what, std::uint64_t seed, int clients, bool dedicated, int durationMs,
                                    bool fullOps)
{
    mbtest::Watchdog wd(durationMs / 1000.0 + 40.0, QString::fromLatin1(what));
    TestRandom rng(seed);
    LoopController ctrl(static_cast<quint32>(seed));
    QString error;
    QVERIFY2(ctrl.startServer(QStringLiteral("127.0.0.1"), 0, &error), qUtf8Printable(error));
    const quint16 port = ctrl.server().port();
    Shared sh;
    sh.table = m_table;
    sh.kind = static_cast<int>(ctrl.process());
    RawModbusClient mainClient;
    QVERIFY(mainClient.connectTo(QStringLiteral("127.0.0.1"), port));

    {
        Pool pool(sh, port, clients, seed, dedicated);
        QElapsedTimer total;
        total.start();
        QElapsedTimer sinceCheckpoint;
        sinceCheckpoint.start();
        long ops = 0;
        int checkpoints = 0;
        int switches = 0;
        while (total.elapsed() < durationMs && !sh.hasErrors()) {
            ++ops;
            const int op = fullOps ? rng.intIn(0, 17) : rng.intIn(0, 3);
            switch (op) {
            case 0:
            case 1:
            case 2:
                ctrl.tickFor(rng.uniform(0.005, 0.15));
                break;
            case 3:
            case 13:
                switching(sh, ctrl, [&] { ctrl.setProcess(kKinds[rng.intIn(0, 2)]); });
                ++switches;
                break;
            case 4:
                ctrl.setOut(rng.uniform(0, 100));
                break;
            case 5:
                ctrl.setSp(rng.uniform(0, 100));
                break;
            case 6:
                ctrl.setAuto(rng.chance(0.5));
                break;
            case 7:
                ctrl.setRelayOn(rng.chance(0.4));
                break;
            case 8: {
                RelaySettings r;
                r.dPct = rng.uniform(0, 50);
                r.hPct = rng.uniform(0, 10);
                ctrl.setRelay(r);
                break;
            }
            case 9:
            case 10: {
                const SlotInfo &si = m_table.of(ctrl.process());
                if (si.count > 0) {
                    const int s = rng.intIn(0, si.count - 1);
                    ctrl.setParam(si.key[s], rng.uniform(si.min[s], si.max[s]));
                }
                break;
            }
            case 11:
                if (ctrl.process() == ProcessKind::Level) {
                    ctrl.setPumpSpeed(rng.uniform(0, 100));
                    ctrl.setHvOpening(rng.uniform(0, 100));
                }
                break;
            case 12:
                ctrl.resetState();
                break;
            case 14: {
                const Scenario &s = m_examples[static_cast<size_t>(rng.intIn(0, static_cast<int>(m_examples.size()) - 1))];
                switching(sh, ctrl, [&] { ctrl.loadScenario(s); });
                ++switches;
                break;
            }
            case 15:
                ctrl.setPaused(rng.chance(0.2));
                ctrl.setSpeedFactor(rng.chance(0.5) ? 1.0 : 5.0);
                break;
            default:
                ctrl.tickFor(0.02);
                break;
            }
            if (rng.chance(0.5))
                QThread::usleep(static_cast<unsigned long>(rng.intIn(100, 1500)));

            // Invariant at every step: what the running process holds is inside its slot ranges.
            {
                const SlotInfo &si = m_table.of(ctrl.process());
                for (int s = 0; s < si.count; ++s) {
                    const double v = ctrl.loop().process().param(si.key[s]);
                    sh.check(v >= si.min[s] - 1e-4 && v <= si.max[s] + 1e-4,
                             QStringLiteral("process %1 holds %2 for slot %3 outside %4..%5")
                                 .arg(processId(ctrl.process())).arg(v).arg(s)
                                 .arg(static_cast<double>(si.min[s])).arg(static_cast<double>(si.max[s])));
                }
            }

            if (fullOps && sinceCheckpoint.elapsed() > 250) {
                sinceCheckpoint.restart();
                ctrl.setPaused(false);
                if (!pool.pauseAll()) {
                    sh.fail(QStringLiteral("client threads did not pause (deadlock?)"));
                    break;
                }
                quiesced(ctrl, mainClient, rng);
                pool.resume();
                ++checkpoints;
                if (QTest::currentTestFailed()) {
                    pool.stop();
                    return;
                }
            }
        }
        pool.stop();
        const QString errors = sh.firstErrors();
        QVERIFY2(errors.isEmpty(), qUtf8Printable(errors));
        qInfo("%s: %ld main ops, %d process switches, %d checkpoints, %ld client requests (%ld acknowledged, "
              "%ld exceptions, %ld exact stable checks)",
              what, ops, switches, checkpoints, sh.requests.load(), sh.acks.load(), sh.exceptions.load(),
              sh.stableChecks.load());
        QVERIFY2(sh.requests.load() > 200, "clients made too few requests");
    }

    // Final exact check with no client thread at all; the server still serves its connection.
    ctrl.setPaused(false);
    quiesced(ctrl, mainClient, rng);
    QVERIFY(ctrl.server().clientCount() >= 1);
}

void TstStressLoopserver::switchStorm()
{
    const std::uint64_t seed = mbtest::testSeed(391003, "switchStorm");
    runStress("switchStorm", seed, 3, true, mbtest::scaled(2500, 20000), false);
}

void TstStressLoopserver::mixedStress()
{
    const std::uint64_t seed = mbtest::testSeed(391004, "mixedStress");
    runStress("mixedStress", seed, mbtest::longMode() ? 4 : 3, false, mbtest::scaled(4000, 30000), true);
}

void TstStressLoopserver::connectionChurn()
{
    mbtest::Watchdog wd(60, QStringLiteral("connectionChurn"));
    LoopController ctrl;
    QString error;
    QVERIFY2(ctrl.startServer(QStringLiteral("127.0.0.1"), 0, &error), qUtf8Printable(error));
    const quint16 port = ctrl.server().port();
    std::atomic<int> failures{0};
    std::atomic<int> rounds{0};
    const int perThread = mbtest::scaled(40, 400);
    std::vector<std::thread> threads;
    const std::uint64_t seed = mbtest::testSeed(391005, "connectionChurn");
    for (int t = 0; t < 4; ++t) {
        threads.emplace_back([&, t] {
            TestRandom rng(seed + static_cast<unsigned>(t));
            for (int i = 0; i < perThread; ++i) {
                RawModbusClient c;
                if (!c.connectTo(QStringLiteral("127.0.0.1"), port, 3000)) {
                    ++failures;
                    ++rounds;
                    continue;
                }
                const int n = rng.intIn(0, 3);
                for (int k = 0; k < n; ++k) {
                    const QByteArray reply = c.request(k == 0 ? RawModbusClient::readRegisters(4, 0, 2)
                                                              : writeFloat(0, static_cast<float>(rng.uniform(0, 100))));
                    if (reply.isEmpty() || RawModbusClient::exceptionCode(reply) != 0)
                        ++failures;
                }
                if (rng.chance(0.2)) // half a request, then drop the connection
                    c.sendRaw(RawModbusClient::frame(1, 1, RawModbusClient::readRegisters(3, 0, 2)).left(9));
                c.close();
                ++rounds;
            }
        });
    }
    QElapsedTimer t;
    t.start();
    while (rounds.load() < 4 * perThread && t.elapsed() < 40000) {
        ctrl.tickFor(0.05);
        QThread::msleep(2);
    }
    for (std::thread &th : threads)
        th.join();
    QCOMPARE(failures.load(), 0);
    QCOMPARE(rounds.load(), 4 * perThread);
    // Every connection is released.
    QElapsedTimer wait;
    wait.start();
    while (ctrl.server().clientCount() != 0 && wait.elapsed() < 5000)
        QThread::msleep(20);
    QCOMPARE(ctrl.server().clientCount(), 0);
    // And the server still answers.
    RawModbusClient c;
    QVERIFY(c.connectTo(QStringLiteral("127.0.0.1"), port));
    QVERIFY(!c.request(RawModbusClient::readRegisters(4, 0, 2)).isEmpty());
}

QTEST_GUILESS_MAIN(TstStressLoopserver)
#include "tst_stress_loopserver.moc"
