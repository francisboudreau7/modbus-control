// Random and malformed Modbus TCP requests into the Loop Simulator's server (LoopServer, also
// behind a running LoopController with flow / temperature disturbance slots) and the test server
// (ServerLoop, default and strict32Bit configurations), black box over raw sockets.
//
// Checks after every request: the reply (if any) is a well-formed frame whose function code,
// transaction id, unit id and sizes match the request, an exception is one of 1 / 2 / 3 (and the
// documented one where the servers' contracts name it), a request that got an exception (or no
// reply) changed no register, and a fresh connection still gets a correct answer to a valid read.

#include "ControlLoop.h"
#include "LoopController.h"
#include "LoopServer.h"
#include "ProcessModel.h"
#include "RawModbusClient.h"
#include "ServerConfig.h"
#include "ServerLoop.h"
#include "TestSupport.h"

#include <QElapsedTimer>
#include <QSet>
#include <QThread>
#include <QtTest>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <thread>

using mbtest::RawModbusClient;
using mbtest::TestRandom;

namespace {

quint16 be(const QByteArray &b, int at)
{
    return static_cast<quint16>((static_cast<quint8>(b[at]) << 8) | static_cast<quint8>(b[at + 1]));
}

void put16(QByteArray &out, quint16 v)
{
    out.append(static_cast<char>(v >> 8));
    out.append(static_cast<char>(v & 0xFF));
}

/// One request frame with every header field overridable.
struct Req {
    quint16 tid = 1;
    quint16 proto = 0;
    std::optional<quint16> mbapLen; ///< default pdu.size() + 1
    quint8 unit = 1;
    QByteArray pdu;
    QString what; ///< what was mutated (for failure messages)

    QByteArray raw() const
    {
        QByteArray out;
        put16(out, tid);
        put16(out, proto);
        put16(out, mbapLen ? *mbapLen : static_cast<quint16>(pdu.size() + 1));
        out.append(static_cast<char>(unit));
        out.append(pdu);
        return out;
    }
    quint8 fc() const { return pdu.isEmpty() ? 0 : static_cast<quint8>(pdu[0]); }
    /// Bytes after the function code.
    QByteArray data() const { return pdu.mid(1); }
};

/// Register image read through the public protocol (what a client sees).
struct Snapshot {
    QVector<quint16> hr;
    QVector<quint16> ir;
    QVector<bool> coils;
    QByteArray key; ///< all probe replies concatenated: equal keys = equal state
    bool ok = false;
    QString error;
};

struct Target {
    QString name;
    bool loop = false;
    bool strict32 = false;
    quint16 port = 0;
    int holdingRegs = 0;
    int inputRegs = 0;
    int coilCount = 0;
    int discreteCount = 0;
    QSet<unsigned> holdingPairs; ///< strict32Bit: first register of each 32-bit holding value
    QSet<unsigned> inputPairs;
    mbloop::LoopServer *loopServer = nullptr;
    QList<QByteArray> basePdus; ///< valid requests the mutations start from
    QList<QByteArray> probes;   ///< snapshot requests (all must be answered normally)
};

QByteArray pduRead(quint8 fc, int addr, int count)
{
    return RawModbusClient::readRegisters(fc, static_cast<quint16>(addr), static_cast<quint16>(count));
}

const QByteArray &pickBase(TestRandom &rng, const QList<QByteArray> &list)
{
    return list[rng.intIn(0, static_cast<int>(list.size()) - 1)];
}

std::uint64_t nameSeed(const QString &name)
{
    return static_cast<std::uint64_t>(qHash(name));
}

std::map<quint16, std::unique_ptr<RawModbusClient>> g_probeConnections;

/// One probe connection per server, kept open (a new connection costs ~10 ms here); a failed probe
/// is retried once on a fresh connection.
Snapshot takeSnapshot(const Target &t, bool retry = true)
{
    Snapshot s;
    std::unique_ptr<RawModbusClient> &conn = g_probeConnections[t.port];
    if (!conn || !conn->isConnected()) {
        conn = std::make_unique<RawModbusClient>();
        if (!conn->connectTo(QStringLiteral("127.0.0.1"), t.port)) {
            s.error = QStringLiteral("snapshot: cannot connect");
            return s;
        }
    }
    RawModbusClient &c = *conn;
    for (const QByteArray &probe : t.probes) {
        const QByteArray reply = c.request(probe, 1, 3000);
        if (reply.isEmpty() && retry) {
            conn.reset();
            return takeSnapshot(t, false);
        }
        if (reply.isEmpty() || reply[0] != probe[0]) {
            s.error = QStringLiteral("snapshot: no normal reply to probe fc %1 (%2)")
                          .arg(static_cast<quint8>(probe[0]))
                          .arg(reply.isEmpty() ? QStringLiteral("none") : QString::fromLatin1(reply.toHex()));
            return s;
        }
        s.key += reply;
        const quint8 fc = static_cast<quint8>(probe[0]);
        const int addr = be(probe, 1);
        const int count = be(probe, 3);
        if (fc == 3 || fc == 4) {
            const QVector<quint16> regs = RawModbusClient::replyRegisters(reply);
            if (regs.size() != count) {
                s.error = QStringLiteral("snapshot: wrong register count");
                return s;
            }
            QVector<quint16> &dst = fc == 3 ? s.hr : s.ir;
            if (dst.size() < addr + count)
                dst.resize(addr + count);
            for (int i = 0; i < count; ++i)
                dst[addr + i] = regs[i];
        } else if (fc == 1) {
            if (s.coils.size() < addr + count)
                s.coils.resize(addr + count);
            for (int i = 0; i < count; ++i)
                s.coils[addr + i] = (static_cast<quint8>(reply[2 + i / 8]) >> (i % 8)) & 1;
        }
    }
    s.ok = true;
    return s;
}

/// Independent statement of the LoopServer's request rules (see LoopServer.h): the set of allowed
/// outcomes of a request (0 = acknowledged, else the exception code).
std::set<int> expectLoop(const QByteArray &pdu, int holdingRegs)
{
    if (pdu.isEmpty())
        return {0, 1, 2, 3}; // not a request
    const quint8 fc = static_cast<quint8>(pdu[0]);
    if (fc >= 0x80)
        return {}; // a function code with the exception bit is not a request: no reply, or the connection closes
    const QByteArray d = pdu.mid(1);
    const int n = d.size();
    auto validPair = [](int addr, int count, int regs) {
        return addr % 2 == 0 && count >= 2 && count % 2 == 0 && addr + count <= regs;
    };
    switch (fc) {
    case 4:
        if (n < 4)
            return {3};
        return validPair(be(d, 0), be(d, 2), 4) ? std::set<int>{0} : std::set<int>{2};
    case 3:
        if (n < 4)
            return {3};
        return validPair(be(d, 0), be(d, 2), holdingRegs) ? std::set<int>{0} : std::set<int>{2};
    case 1:
        if (n < 4)
            return {3};
        return (be(d, 0) >= 2 || be(d, 2) != 1) ? std::set<int>{2} : std::set<int>{0};
    case 5:
        if (n < 4)
            return {3};
        if (be(d, 0) >= 2)
            return {2};
        return (be(d, 2) == 0xFF00 || be(d, 2) == 0) ? std::set<int>{0} : std::set<int>{3};
    case 15:
        if (n < 4)
            return {3};
        if (be(d, 0) >= 2 || be(d, 2) != 1)
            return {2};
        return (n >= 6 && static_cast<quint8>(d[4]) == 1) ? std::set<int>{0} : std::set<int>{3};
    case 16: {
        if (n < 4)
            return {3};
        const int addr = be(d, 0);
        const int count = be(d, 2);
        if (!validPair(addr, count, holdingRegs))
            return {2};
        if (n < 5 || static_cast<quint8>(d[4]) != count * 2 || n < 5 + count * 2)
            return {3};
        // SP / OUT 0..100, d 0..50, h 0..10 must be finite and in range; a disturbance slot has its
        // own range (unknown here), and OUT may be refused while in Auto.
        for (int i = 0; i < count / 2; ++i) {
            const int reg = addr + i * 2;
            if (reg >= 8)
                continue;
            float v = 0;
            const quint32 bits = (quint32(be(d, 5 + i * 4)) << 16) | be(d, 7 + i * 4);
            std::memcpy(&v, &bits, 4);
            const float limit = reg == 4 ? 50.0f : (reg == 6 ? 10.0f : 100.0f);
            if (!std::isfinite(v) || v < 0.0f || v > limit)
                return {3};
        }
        return {0, 3};
    }
    default:
        return {2}; // FC06, FC02 and every other function: illegal data address (LoopServer.h)
    }
}

/// What libmodbus (the test server's engine) answers; several outcomes when two rules apply.
std::set<int> expectSim(const Target &t, const QByteArray &pdu)
{
    if (pdu.isEmpty())
        return {0, 1, 2, 3};
    const quint8 fc = static_cast<quint8>(pdu[0]);
    if (fc >= 0x80)
        return {};
    const QByteArray d = pdu.mid(1);
    const int n = d.size();
    auto splits = [&](const QSet<unsigned> &pairs, unsigned first, unsigned count) {
        if (count == 0)
            return false;
        const unsigned last = first + count - 1;
        return (first > 0 && pairs.contains(first - 1)) || pairs.contains(last);
    };
    if (t.strict32 && n >= 4) {
        if ((fc == 3 && splits(t.holdingPairs, be(d, 0), be(d, 2)))
            || (fc == 4 && splits(t.inputPairs, be(d, 0), be(d, 2)))
            || (fc == 6 && splits(t.holdingPairs, be(d, 0), 1))
            || (fc == 16 && splits(t.holdingPairs, be(d, 0), be(d, 2))))
            return {2};
    }
    auto readRule = [&](int maxCount, int size) -> std::set<int> {
        if (n < 4)
            return {0, 1, 2, 3};
        const int addr = be(d, 0);
        const int count = be(d, 2);
        if (count < 1 || count > maxCount)
            return {3};
        return addr + count > size ? std::set<int>{2} : std::set<int>{0};
    };
    switch (fc) {
    case 1: return readRule(2000, t.coilCount);
    case 2: return readRule(2000, t.discreteCount);
    case 3: return readRule(125, t.holdingRegs);
    case 4: return readRule(125, t.inputRegs);
    case 5:
        if (n < 4)
            return {0, 1, 2, 3};
        if (be(d, 0) >= t.coilCount)
            return {2};
        return (be(d, 2) == 0xFF00 || be(d, 2) == 0) ? std::set<int>{0} : std::set<int>{3};
    case 6:
        if (n < 4)
            return {0, 1, 2, 3};
        return be(d, 0) >= t.holdingRegs ? std::set<int>{2} : std::set<int>{0};
    case 15: {
        if (n < 5)
            return {0, 1, 2, 3};
        const int addr = be(d, 0);
        const int count = be(d, 2);
        const bool valueBad = count < 1 || count > 1968 || static_cast<quint8>(d[4]) * 8 < count;
        const bool addrBad = addr + count > t.coilCount;
        if (valueBad && addrBad)
            return {2, 3};
        return valueBad ? std::set<int>{3} : (addrBad ? std::set<int>{2} : std::set<int>{0});
    }
    case 16: {
        if (n < 5)
            return {0, 1, 2, 3};
        const int addr = be(d, 0);
        const int count = be(d, 2);
        const bool valueBad = count < 1 || count > 123 || static_cast<quint8>(d[4]) != count * 2;
        const bool addrBad = addr + count > t.holdingRegs;
        if (valueBad && addrBad)
            return {2, 3};
        return valueBad ? std::set<int>{3} : (addrBad ? std::set<int>{2} : std::set<int>{0});
    }
    case 0x11: case 0x16: case 0x17:
        return {0, 1, 2, 3}; // libmodbus' own report-slave-id, mask-write and write-and-read
    default:
        return {1};
    }
}

/// Structural check of one reply frame; empty string = fine. When `req` is given the reply must
/// belong to it.
QString checkFrame(const QByteArray &f, const Req *req)
{
    if (f.size() < 9)
        return QStringLiteral("reply too short: %1").arg(QString::fromLatin1(f.toHex()));
    if (be(f, 2) != 0)
        return QStringLiteral("reply with protocol id %1").arg(be(f, 2));
    if (be(f, 4) != f.size() - 6)
        return QStringLiteral("reply MBAP length %1 does not match %2 bytes").arg(be(f, 4)).arg(f.size());
    const quint8 fc = static_cast<quint8>(f[7]);
    if ((fc & 0x80) && f.size() == 9) {
        const int code = static_cast<quint8>(f[8]);
        if (code < 1 || code > 3)
            return QStringLiteral("exception code %1 is not 1, 2 or 3").arg(code);
    }
    if (req) {
        if (be(f, 0) != req->tid)
            return QStringLiteral("reply transaction id %1 for request %2").arg(be(f, 0)).arg(req->tid);
        if (static_cast<quint8>(f[6]) != req->unit)
            return QStringLiteral("reply unit id %1 for request unit %2").arg(static_cast<quint8>(f[6])).arg(req->unit);
        const quint8 rfc = req->fc();
        if (fc != rfc && fc != (rfc | 0x80))
            return QStringLiteral("reply function %1 for request function %2").arg(fc).arg(rfc);
    }
    return {};
}

/// The data of a normal reply to a request, checked against the request and the register image.
QString checkNormalReply(const Target &t, const Req &req, const QByteArray &f, const Snapshot &snap)
{
    const QByteArray pdu = f.mid(7);
    const QByteArray d = req.data();
    const quint8 fc = req.fc();
    switch (fc) {
    case 1:
    case 2: {
        const int count = be(d, 2);
        const int bytes = (count + 7) / 8;
        if (pdu.size() != 2 + bytes || static_cast<quint8>(pdu[1]) != bytes)
            return QStringLiteral("bit read reply: %1 bytes, byte count %2 for %3 bits").arg(pdu.size()).arg(static_cast<quint8>(pdu[1])).arg(count);
        if (fc == 1) {
            for (int i = 0; i < count; ++i) {
                const int addr = be(d, 0) + i;
                const bool bit = (static_cast<quint8>(pdu[2 + i / 8]) >> (i % 8)) & 1;
                if (addr < snap.coils.size() && bit != snap.coils[addr])
                    return QStringLiteral("coil %1 read as %2, state says %3").arg(addr).arg(bit).arg(snap.coils[addr]);
            }
        }
        return {};
    }
    case 3:
    case 4: {
        const int count = be(d, 2);
        if (pdu.size() != 2 + count * 2 || static_cast<quint8>(pdu[1]) != count * 2)
            return QStringLiteral("register read reply: %1 bytes, byte count %2 for %3 registers").arg(pdu.size()).arg(static_cast<quint8>(pdu[1])).arg(count);
        const QVector<quint16> &image = fc == 3 ? snap.hr : snap.ir;
        for (int i = 0; i < count; ++i) {
            const int addr = be(d, 0) + i;
            const bool moving = fc == 4 && !t.loop; // the test server's inputs follow signals
            if (!moving && addr < image.size() && be(pdu, 2 + i * 2) != image[addr])
                return QStringLiteral("register %1 read as %2, state says %3").arg(addr).arg(be(pdu, 2 + i * 2)).arg(image[addr]);
        }
        return {};
    }
    case 5:
    case 6:
    case 15:
    case 16:
        if (pdu.size() != 5 || pdu.mid(1) != req.pdu.mid(1, 4))
            return QStringLiteral("write reply is not the echo of address and value / count");
        return {};
    default:
        if (fc == 0x11 || fc == 0x16 || fc == 0x17)
            return {}; // libmodbus' own replies
        return QStringLiteral("normal reply to function %1").arg(fc);
    }
}

bool isWriteFc(quint8 fc)
{
    return fc == 5 || fc == 6 || fc == 15 || fc == 16 || fc == 0x16 || fc == 0x17;
}

/// The code of a reply frame: 0 for a normal reply, else the exception code.
int outcomeOf(const QByteArray &f)
{
    const quint8 fc = static_cast<quint8>(f[7]);
    return ((fc & 0x80) && f.size() == 9) ? static_cast<quint8>(f[8]) : 0;
}

/// A test server (ServerLoop) running in a thread.
class SimServer
{
public:
    explicit SimServer(const mbsim::ServerConfig &config) : m_server(config) {}
    ~SimServer() { stop(); }
    bool start(QString *error)
    {
        if (!m_server.start(error))
            return false;
        m_thread = std::thread([this] { m_server.run(m_stop); });
        return true;
    }
    void stop()
    {
        m_stop = true;
        if (m_thread.joinable())
            m_thread.join();
    }
    quint16 port() const { return m_server.boundPort(); }

private:
    mbsim::ServerLoop m_server;
    std::atomic<bool> m_stop{false};
    std::thread m_thread;
};

qint64 g_exchangeNs = 0;
qint64 g_snapshotNs = 0;

struct Reply {
    bool got = false;
    QByteArray frame;
    QList<QByteArray> more; ///< further frames that arrived
};

} // namespace

class TstFuzzServers : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase();
    void cleanupTestCase();

    void serversAnswer();
    void documentedRefusals();
    void mutatedRequests();
    void randomBytes();
    void truncatedFrames();
    void concatenatedFrames();
    void splitFrames();
    void manyConnections();
    void stalledClientDoesNotBlockForever();

private:
    bool addLoopTarget(const QString &name, mbloop::LoopServer *server, int expectSlots);
    bool addSimTarget(const QString &name, bool strict);
    void verifyAlive(const Target &t, const QString &context);
    Reply exchange(const Target &t, const Req &req, int replyMs);
    void runRequest(Target &t, Snapshot &state, const Req &req, int replyMs);
    Req mutate(TestRandom &rng, const Target &t, const QByteArray &base);
    static int slotsOf(mbloop::ProcessKind kind);

    QList<Target> m_targets;
    std::unique_ptr<mbloop::LoopServer> m_plainLoop;
    std::unique_ptr<mbloop::LoopController> m_flow;
    std::unique_ptr<mbloop::LoopController> m_temp;
    std::unique_ptr<SimServer> m_sim;
    std::unique_ptr<SimServer> m_simStrict;
};

int TstFuzzServers::slotsOf(mbloop::ProcessKind kind)
{
    int enabled = 0;
    for (const mbloop::ParamSpec &spec : mbloop::createProcess(kind)->paramSpecs())
        if (spec.disturbanceSlot >= 0)
            enabled = std::max(enabled, spec.disturbanceSlot + 1);
    return enabled;
}

bool TstFuzzServers::addLoopTarget(const QString &name, mbloop::LoopServer *server, int expectSlots)
{
    Target t;
    t.name = name;
    t.loop = true;
    t.loopServer = server;
    t.port = server->port();
    t.holdingRegs = 8 + 2 * expectSlots;
    t.inputRegs = 4;
    t.coilCount = 2;
    {
        // the served holding registers are 8 + 2 per enabled slot: a read of exactly that many works
        // and one more pair does not
        RawModbusClient c;
        if (!c.connectTo(QStringLiteral("127.0.0.1"), t.port))
            return false;
        if (RawModbusClient::replyRegisters(c.request(pduRead(3, 0, t.holdingRegs))).size() != t.holdingRegs
            || RawModbusClient::exceptionCode(c.request(pduRead(3, 0, t.holdingRegs + 2))) != 2) {
            qWarning("%s: holding register map is not 8 + 2 x %d registers", qPrintable(name), expectSlots);
            return false;
        }
    }
    t.probes = {pduRead(4, 0, 4), pduRead(3, 0, t.holdingRegs), pduRead(1, 0, 1), pduRead(1, 1, 1)};
    t.basePdus = {pduRead(4, 0, 2), pduRead(4, 0, 4), pduRead(4, 2, 2), pduRead(3, 0, 2), pduRead(3, 0, 8),
                  pduRead(3, 2, 4), pduRead(1, 0, 1), pduRead(1, 1, 1), RawModbusClient::writeCoil(0, false),
                  RawModbusClient::writeCoil(1, false), RawModbusClient::writeCoils(1, {false}),
                  RawModbusClient::writeCoils(0, {false}),
                  RawModbusClient::writeRegisters(0, RawModbusClient::floatRegisters(40.0f)),
                  RawModbusClient::writeRegisters(2, RawModbusClient::floatRegisters(60.0f)),
                  RawModbusClient::writeRegisters(4, RawModbusClient::floatRegisters(10.0f)),
                  RawModbusClient::writeRegisters(6, RawModbusClient::floatRegisters(0.5f)),
                  RawModbusClient::writeRegisters(0, {0x4220, 0x0000, 0x4270, 0x0000})};
    if (t.holdingRegs > 8) {
        t.basePdus << pduRead(3, 8, 2) << pduRead(3, 0, t.holdingRegs) << pduRead(3, 8, t.holdingRegs - 8);
        t.basePdus << RawModbusClient::writeRegisters(8, RawModbusClient::floatRegisters(1.0f));
    }
    m_targets.append(t);
    return true;
}

bool TstFuzzServers::addSimTarget(const QString &name, bool strict)
{
    mbsim::ServerConfig config = mbsim::ServerConfig::defaults();
    config.port = 0;
    config.strict32Bit = strict;
    std::unique_ptr<SimServer> &holder = strict ? m_simStrict : m_sim;
    holder = std::make_unique<SimServer>(config);
    QString error;
    if (!holder->start(&error)) {
        qWarning("%s: %s", qPrintable(name), qPrintable(error));
        return false;
    }
    Target t;
    t.name = name;
    t.strict32 = strict;
    t.port = holder->port();
    t.holdingRegs = config.holdingCount;
    t.inputRegs = config.inputCount;
    t.coilCount = config.coilCount;
    t.discreteCount = config.discreteCount;
    if (strict) {
        for (const mbsim::HoldingValue &h : config.holdingValues)
            if (h.format != mbsim::RegisterFormat::Int16 && h.format != mbsim::RegisterFormat::UInt16)
                t.holdingPairs.insert(h.address);
        for (const mbsim::SignalBinding &b : config.signalBindings)
            if (b.format != mbsim::RegisterFormat::Int16 && b.format != mbsim::RegisterFormat::UInt16)
                t.inputPairs.insert(b.inputAddress);
        if (!t.holdingPairs.contains(110) || !t.holdingPairs.contains(120) || !t.inputPairs.contains(20)
            || !t.inputPairs.contains(24)) {
            qWarning("the default configuration has no 32-bit values at 110, 120, 20, 24");
            return false;
        }
    }
    t.probes = {pduRead(3, 0, 100), pduRead(3, 100, 100), pduRead(1, 0, 16)};
    t.basePdus = {pduRead(3, 0, 10), pduRead(3, 110, 2), pduRead(3, 100, 100), pduRead(3, 120, 2),
                  pduRead(4, 0, 5), pduRead(4, 20, 2), pduRead(4, 22, 4), pduRead(4, 24, 2), pduRead(1, 0, 16),
                  pduRead(2, 0, 16), RawModbusClient::writeCoil(5, true), RawModbusClient::writeCoil(3, false),
                  RawModbusClient::writeRegister(5, 1234), RawModbusClient::writeCoils(4, {true, false, true}),
                  RawModbusClient::writeRegisters(10, {1, 2}),
                  RawModbusClient::writeRegisters(110, RawModbusClient::floatRegisters(5.5f)),
                  RawModbusClient::writeRegisters(120, {0, 77})};
    m_targets.append(t);
    return true;
}

void TstFuzzServers::initTestCase()
{
    QString error;
    // Loop server alone: no disturbance slot enabled (the 1.4.1 register map).
    m_plainLoop = std::make_unique<mbloop::LoopServer>();
    QVERIFY2(m_plainLoop->start(QStringLiteral("127.0.0.1"), 0, &error), qPrintable(error));
    QVERIFY(addLoopTarget(QStringLiteral("loop-server"), m_plainLoop.get(), 0));
    // Loop controllers: flow and temperature enable disturbance slots.
    m_flow = std::make_unique<mbloop::LoopController>(1);
    m_flow->setProcess(mbloop::ProcessKind::Flow);
    QVERIFY2(m_flow->startServer(QStringLiteral("127.0.0.1"), 0, &error), qPrintable(error));
    QVERIFY2(slotsOf(mbloop::ProcessKind::Flow) > 0, "the flow loop has no disturbance slot");
    QVERIFY(addLoopTarget(QStringLiteral("loop-flow"), &m_flow->server(), slotsOf(mbloop::ProcessKind::Flow)));
    m_temp = std::make_unique<mbloop::LoopController>(1);
    m_temp->setProcess(mbloop::ProcessKind::Temperature);
    QVERIFY2(m_temp->startServer(QStringLiteral("127.0.0.1"), 0, &error), qPrintable(error));
    QVERIFY2(slotsOf(mbloop::ProcessKind::Temperature) > 0, "the temperature loop has no disturbance slot");
    QVERIFY(addLoopTarget(QStringLiteral("loop-temperature"), &m_temp->server(), slotsOf(mbloop::ProcessKind::Temperature)));
    QVERIFY(addSimTarget(QStringLiteral("test-server"), false));
    QVERIFY(addSimTarget(QStringLiteral("test-server-strict32"), true));
    for (const Target &t : std::as_const(m_targets)) {
        const Snapshot s = takeSnapshot(t);
        QVERIFY2(s.ok, qPrintable(t.name + ": " + s.error));
    }
}

void TstFuzzServers::cleanupTestCase()
{
    g_probeConnections.clear();
    m_sim.reset();
    m_simStrict.reset();
    m_flow.reset();
    m_temp.reset();
    m_plainLoop.reset();
}

void TstFuzzServers::verifyAlive(const Target &t, const QString &context)
{
    RawModbusClient c;
    QVERIFY2(c.connectTo(QStringLiteral("127.0.0.1"), t.port, 3000), qPrintable(t.name + ": no connection " + context));
    const QByteArray reply = c.request(t.loop ? pduRead(4, 0, 2) : pduRead(3, 0, 4), 1, 3000);
    QVERIFY2(!reply.isEmpty(), qPrintable(t.name + ": no answer to a valid read " + context));
    QCOMPARE(RawModbusClient::replyRegisters(reply).size(), t.loop ? 2 : 4);
    // and a refusal still works
    QCOMPARE(RawModbusClient::exceptionCode(c.request(pduRead(3, 60000, 2), 1, 3000)), 2);
}

Reply TstFuzzServers::exchange(const Target &t, const Req &req, int replyMs)
{
    Reply r;
    RawModbusClient c;
    if (!c.connectTo(QStringLiteral("127.0.0.1"), t.port, 3000))
        return r;
    c.sendRaw(req.raw());
    r.frame = c.readFrame(replyMs);
    r.got = !r.frame.isEmpty();
    if (r.got) {
        for (int i = 0; i < 8; ++i) {
            const QByteArray more = c.readFrame(3);
            if (more.isEmpty())
                break;
            r.more << more;
        }
    }
    c.close(); // never leave a half-read request: the server would wait for its rest
    return r;
}

void TstFuzzServers::runRequest(Target &t, Snapshot &state, const Req &req, int replyMs)
{
    QElapsedTimer stopwatch;
    stopwatch.start();
    const Reply reply = exchange(t, req, replyMs);
    g_exchangeNs += stopwatch.nsecsElapsed();
    const QString ctx = QStringLiteral("%1: %2 request %3")
                            .arg(t.name, req.what, QString::fromLatin1(req.raw().toHex()));
    bool ackedWrite = false;
    if (reply.got) {
        QString problem = checkFrame(reply.frame, &req);
        if (problem.isEmpty()) {
            const int code = outcomeOf(reply.frame);
            const std::set<int> allowed = t.loop ? expectLoop(req.pdu, t.holdingRegs) : expectSim(t, req.pdu);
            if (!allowed.count(code)) {
                QStringList l;
                for (const int a : allowed)
                    l << QString::number(a);
                problem = QStringLiteral("outcome %1 (0 = acknowledged), allowed: %2 (reply %3)")
                              .arg(code)
                              .arg(l.join(QLatin1Char('/')), QString::fromLatin1(reply.frame.toHex()));
            } else if (code == 0) {
                problem = checkNormalReply(t, req, reply.frame, state);
            }
            ackedWrite = code == 0 && isWriteFc(req.fc());
        }
        if (problem.isEmpty()) {
            for (const QByteArray &m : reply.more) {
                problem = checkFrame(m, nullptr);
                if (!problem.isEmpty())
                    break;
            }
        }
        QVERIFY2(problem.isEmpty(), qPrintable(ctx + ": " + problem));
    }
    // Unless a write was acknowledged, nothing may have changed.
    stopwatch.restart();
    const Snapshot after = takeSnapshot(t);
    g_snapshotNs += stopwatch.nsecsElapsed();
    QVERIFY2(after.ok, qPrintable(ctx + ": " + after.error));
    if (!ackedWrite && reply.more.isEmpty()) {
        QVERIFY2(after.key == state.key, qPrintable(ctx + ": a refused or unanswered request changed the registers"));
    }
    state = after;
}

Req TstFuzzServers::mutate(TestRandom &rng, const Target &t, const QByteArray &base)
{
    static const quint16 counts[] = {0, 1, 2, 3, 4, 7, 8, 9, 14, 15, 16, 17, 100, 123, 124, 125, 126, 127, 200, 1967,
                                     1968, 1969, 2000, 2001, 4000, 0x7FFF, 0x8000, 0xFFFE, 0xFFFF};
    static const quint16 addrs[] = {0, 1, 2, 3, 5, 7, 8, 9, 13, 14, 15, 16, 31, 32, 55, 56, 63, 64, 99, 100, 199, 200,
                                    201, 0x7FFF, 0x8000, 0xFFFE, 0xFFFF};
    static const quint8 fcs[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 11, 12, 15, 16, 17, 20, 21, 22, 23, 24, 43, 0x80, 0x81, 0x83,
                                 0x84, 0x86, 0x90, 0xFF, 0x2B, 0x7F};
    static const quint16 lens[] = {0, 1, 2, 3, 5, 6, 7, 8, 9, 10, 11, 12, 13, 100, 253, 254, 255, 256, 260, 261, 0x7FFF,
                                   0xFFFF};
    static const quint16 coilValues[] = {0, 1, 0xFF, 0x00FF, 0xFF01, 0x0100, 0x8000, 0xFFFF, 0xFF00, 0x0000};
    Req r;
    r.pdu = base;
    r.tid = static_cast<quint16>(rng.intIn(1, 65535));
    QStringList what;
    const int ops = rng.intIn(1, 3);
    for (int i = 0; i < ops; ++i) {
        const int op = rng.intIn(0, 13);
        QByteArray &p = r.pdu;
        switch (op) {
        case 0:
            if (!p.isEmpty())
                p[0] = static_cast<char>(rng.pick(fcs));
            what << "function";
            break;
        case 1:
            if (p.size() >= 3) {
                const quint16 a = rng.chance(0.8) ? rng.pick(addrs) : static_cast<quint16>(rng.intIn(0, 65535));
                p[1] = static_cast<char>(a >> 8);
                p[2] = static_cast<char>(a & 0xFF);
            }
            what << "address";
            break;
        case 2:
            if (p.size() >= 5) {
                const quint16 c = rng.chance(0.85) ? rng.pick(counts) : static_cast<quint16>(rng.intIn(0, 65535));
                p[3] = static_cast<char>(c >> 8);
                p[4] = static_cast<char>(c & 0xFF);
            }
            what << "count";
            break;
        case 3:
            if (p.size() >= 6 && (static_cast<quint8>(p[0]) == 15 || static_cast<quint8>(p[0]) == 16)) {
                const int count = be(p, 3);
                const int good = static_cast<quint8>(p[0]) == 16 ? count * 2 : (count + 7) / 8;
                const int choices[] = {0, 1, good - 1, good + 1, good + 2, good * 2, 255, 254, 3, 5, 7};
                p[5] = static_cast<char>(rng.pick(choices) & 0xFF);
            }
            what << "byte count";
            break;
        case 4:
            p.truncate(rng.intIn(0, static_cast<int>(p.size())));
            what << "truncated pdu";
            break;
        case 5:
            p.append(rng.bytes(rng.intIn(1, 12)));
            what << "trailing bytes";
            break;
        case 6:
            if (!p.isEmpty()) {
                const int at = rng.intIn(0, static_cast<int>(p.size()) - 1);
                p[at] = static_cast<char>(rng.chance(0.5) ? (static_cast<quint8>(p[at]) ^ (1 << rng.intIn(0, 7))) : rng.intIn(0, 255));
            }
            what << "byte flip";
            break;
        case 7:
            if (p.size() >= 5 && (static_cast<quint8>(p[0]) == 5 || rng.chance(0.3))) {
                const quint16 v = rng.chance(0.8) ? rng.pick(coilValues) : static_cast<quint16>(rng.intIn(0, 65535));
                p[3] = static_cast<char>(v >> 8);
                p[4] = static_cast<char>(v & 0xFF);
            }
            what << "value";
            break;
        case 8:
            r.proto = static_cast<quint16>(rng.chance(0.5) ? rng.intIn(1, 65535) : 0);
            what << "protocol id";
            break;
        case 9: {
            const int units[] = {0, 2, 17, 247, 248, 254, 255, rng.intIn(0, 255)};
            r.unit = static_cast<quint8>(rng.pick(units));
            what << "unit id";
            break;
        }
        case 10:
            r.mbapLen = rng.chance(0.85) ? rng.pick(lens) : static_cast<quint16>(rng.intIn(0, 65535));
            what << "mbap length";
            break;
        case 11:
            // one register of a float pair, or a single write on a float pair
            if (t.loop) {
                p = rng.chance(0.5) ? RawModbusClient::writeRegister(static_cast<quint16>(rng.intIn(0, 13)), static_cast<quint16>(rng.intIn(0, 65535)))
                                    : RawModbusClient::writeRegisters(static_cast<quint16>(rng.intIn(0, 13)),
                                                                      {static_cast<quint16>(rng.intIn(0, 65535))});
            } else {
                p = RawModbusClient::writeRegisters(rng.pick(addrs), {static_cast<quint16>(rng.intIn(0, 65535))});
            }
            what << "half float";
            break;
        case 12:
            // write with too few data bytes
            if (p.size() > 7 && (static_cast<quint8>(p[0]) == 15 || static_cast<quint8>(p[0]) == 16))
                p.truncate(rng.intIn(6, static_cast<int>(p.size()) - 1));
            what << "short data";
            break;
        case 13:
            // wild floats in a register write (NaN, Inf, huge, negative, just outside a range)
            if (!p.isEmpty() && static_cast<quint8>(p[0]) == 16 && p.size() >= 11) {
                const float values[] = {std::nanf(""), INFINITY, -INFINITY, 1e30f, -1.0f, 100.5f, 101.0f, 50.1f, 10.1f, 51.0f,
                                        -0.0f, 3e38f, 1e-40f};
                const QVector<quint16> regs = RawModbusClient::floatRegisters(rng.pick(values));
                p[7] = static_cast<char>(regs[0] >> 8);
                p[8] = static_cast<char>(regs[0] & 0xFF);
                p[9] = static_cast<char>(regs[1] >> 8);
                p[10] = static_cast<char>(regs[1] & 0xFF);
            }
            what << "float value";
            break;
        default:
            break;
        }
    }
    r.what = what.join(QLatin1Char('+'));
    return r;
}

void TstFuzzServers::serversAnswer()
{
    for (const Target &t : std::as_const(m_targets)) {
        verifyAlive(t, QStringLiteral("(start)"));
        QVERIFY(!QTest::currentTestFailed());
    }
}

void TstFuzzServers::documentedRefusals()
{
    // Requests the servers must refuse with a known exception; nothing changes.
    mbtest::Watchdog wd(30, QStringLiteral("documented refusals"));
    for (Target &t : m_targets) {
        const Snapshot state = takeSnapshot(t);
        QVERIFY2(state.ok, qPrintable(state.error));
        RawModbusClient shared; // one connection, reopened when a server closes it
        auto expectException = [&](const QByteArray &pdu, int code, const char *what) {
            if (!shared.isConnected())
                QVERIFY2(shared.connectTo(QStringLiteral("127.0.0.1"), t.port), qPrintable(t.name + ": connect"));
            const QByteArray reply = shared.request(pdu, 1, 3000);
            QVERIFY2(!reply.isEmpty(), qPrintable(t.name + ": no reply to " + what));
            QVERIFY2(RawModbusClient::exceptionCode(reply) == code,
                     qPrintable(QStringLiteral("%1: %2 got %3, wanted exception %4")
                                    .arg(t.name, what, QString::fromLatin1(reply.toHex()), QString::number(code))));
        };
        if (t.loop) {
            for (int addr = 0; addr < t.holdingRegs; ++addr)
                expectException(RawModbusClient::writeRegister(static_cast<quint16>(addr), 0), 2, "FC06");
            expectException(pduRead(3, 1, 2), 2, "FC03 at odd address");
            expectException(pduRead(3, 0, 1), 2, "FC03 count 1");
            expectException(pduRead(3, 0, 3), 2, "FC03 odd count");
            expectException(pduRead(3, 0, 0), 2, "FC03 count 0");
            expectException(pduRead(3, 0, static_cast<quint16>(t.holdingRegs + 2)), 2, "FC03 past the map");
            expectException(pduRead(3, 0, 125), 2, "FC03 count 125");
            expectException(pduRead(3, 0xFFFE, 2), 2, "FC03 at 0xFFFE");
            expectException(pduRead(4, 1, 2), 2, "FC04 at odd address");
            expectException(pduRead(4, 0, 6), 2, "FC04 past the map");
            expectException(pduRead(4, 4, 2), 2, "FC04 reserved registers");
            expectException(pduRead(3, 32, 2), 2, "FC03 reserved registers");
            expectException(pduRead(2, 0, 1), 2, "FC02");
            expectException(pduRead(1, 0, 2), 2, "FC01 count 2");
            expectException(pduRead(1, 2, 1), 2, "FC01 reserved coil");
            expectException(RawModbusClient::writeCoil(2, true), 2, "FC05 reserved coil");
            for (const quint16 v : {quint16(1), quint16(0xFF), quint16(0xFF01), quint16(0x8000), quint16(0xFFFF)}) {
                QByteArray pdu = RawModbusClient::writeCoil(1, true);
                pdu[3] = static_cast<char>(v >> 8);
                pdu[4] = static_cast<char>(v & 0xFF);
                expectException(pdu, 3, "FC05 with a value other than 0x0000 / 0xFF00");
            }
            expectException(RawModbusClient::writeCoils(0, {true, false}), 2, "FC15 count 2");
            QByteArray fc15 = RawModbusClient::writeCoils(1, {true});
            fc15[5] = 2; // byte count 2 for one coil
            fc15.append('\0');
            expectException(fc15, 3, "FC15 byte count 2");
            expectException(RawModbusClient::writeRegisters(0, {0x4220}), 2, "FC16 one register");
            expectException(RawModbusClient::writeRegisters(1, {0x4220, 0}), 2, "FC16 odd address");
            expectException(RawModbusClient::writeRegisters(0, {0x4220, 0, 0}), 2, "FC16 odd count");
            expectException(RawModbusClient::writeRegisters(0, RawModbusClient::floatRegisters(101.0f)), 3, "SP 101");
            expectException(RawModbusClient::writeRegisters(0, RawModbusClient::floatRegisters(-0.5f)), 3, "SP -0.5");
            expectException(RawModbusClient::writeRegisters(0, RawModbusClient::floatRegisters(std::nanf(""))), 3, "SP NaN");
            expectException(RawModbusClient::writeRegisters(0, RawModbusClient::floatRegisters(INFINITY)), 3, "SP inf");
            expectException(RawModbusClient::writeRegisters(4, RawModbusClient::floatRegisters(50.5f)), 3, "d 50.5");
            expectException(RawModbusClient::writeRegisters(6, RawModbusClient::floatRegisters(10.5f)), 3, "h 10.5");
            expectException(RawModbusClient::writeRegisters(2, RawModbusClient::floatRegisters(1e30f)), 3, "OUT 1e30");
            // a combined SP + OUT write with an invalid OUT writes neither
            expectException(RawModbusClient::writeRegisters(0, RawModbusClient::floatRegisters(30.0f) + RawModbusClient::floatRegisters(500.0f)),
                            3, "SP ok + OUT bad");
            expectException(RawModbusClient::readRegisters(0x2B, 0, 1), 2, "FC43");
            if (t.holdingRegs > 8) {
                expectException(pduRead(3, static_cast<quint16>(t.holdingRegs), 2), 2, "FC03 first unserved slot");
                expectException(pduRead(3, 8, static_cast<quint16>(t.holdingRegs - 8 + 2)), 2, "FC03 into an unserved slot");
                expectException(RawModbusClient::writeRegisters(8, RawModbusClient::floatRegisters(std::nanf(""))), 3, "slot NaN");
                expectException(RawModbusClient::writeRegisters(8, RawModbusClient::floatRegisters(1e30f)), 3, "slot 1e30");
                expectException(RawModbusClient::writeRegisters(8, RawModbusClient::floatRegisters(-1e30f)), 3, "slot -1e30");
                expectException(RawModbusClient::writeRegisters(static_cast<quint16>(t.holdingRegs), RawModbusClient::floatRegisters(1.0f)),
                                2, "write to an unserved slot");
            } else {
                expectException(pduRead(3, 8, 2), 2, "FC03 slot without a disturbance slot");
                expectException(RawModbusClient::writeRegisters(8, RawModbusClient::floatRegisters(1.0f)), 2, "write to a disabled slot");
            }
        } else {
            expectException(pduRead(3, 0, 0), 3, "FC03 count 0");
            expectException(pduRead(3, 0, 126), 3, "FC03 count 126");
            expectException(pduRead(3, 0, 0xFFFF), 3, "FC03 count 65535");
            expectException(pduRead(4, 0, 126), 3, "FC04 count 126");
            expectException(pduRead(3, 150, 100), 2, "FC03 past the map");
            expectException(pduRead(3, 0xFFFF, 1), 2, "FC03 at 65535");
            expectException(pduRead(4, 60, 5), 2, "FC04 past the map");
            expectException(pduRead(1, 10, 10), 2, "FC01 past the map");
            expectException(pduRead(2, 0, 17), 2, "FC02 past the map");
            expectException(pduRead(1, 0, 0), 3, "FC01 count 0");
            expectException(pduRead(1, 0, 2001), 3, "FC01 count 2001");
            expectException(RawModbusClient::writeCoil(16, true), 2, "FC05 past the map");
            expectException(RawModbusClient::writeRegister(200, 1), 2, "FC06 past the map");
            for (const quint16 v : {quint16(1), quint16(0xFF), quint16(0xFF01), quint16(0x8000), quint16(0xFFFF)}) {
                QByteArray pdu = RawModbusClient::writeCoil(1, true);
                pdu[3] = static_cast<char>(v >> 8);
                pdu[4] = static_cast<char>(v & 0xFF);
                expectException(pdu, 3, "FC05 with a value other than 0x0000 / 0xFF00");
            }
            expectException(RawModbusClient::writeRegisters(199, {1, 2}), 2, "FC16 past the map");
            QByteArray badCount = RawModbusClient::writeRegisters(10, {1, 2});
            badCount[5] = 3; // byte count 3 for 2 registers
            expectException(badCount, 3, "FC16 byte count 3");
            QByteArray zeroCount = RawModbusClient::writeRegisters(10, {1, 2});
            zeroCount[3] = 0;
            zeroCount[4] = 0;
            zeroCount[5] = 0;
            expectException(zeroCount, 3, "FC16 count 0");
            expectException(RawModbusClient::readRegisters(0x2B, 0, 1), 1, "FC43");
            if (t.strict32) {
                expectException(pduRead(3, 110, 1), 2, "strict: half of the float at 110");
                expectException(pduRead(3, 111, 1), 2, "strict: other half of the float at 110");
                expectException(pduRead(3, 109, 2), 2, "strict: read ending inside a pair");
                expectException(pduRead(3, 111, 2), 2, "strict: read starting inside a pair");
                expectException(pduRead(4, 20, 1), 2, "strict: half of an input float");
                expectException(pduRead(4, 23, 2), 2, "strict: input read straddling pairs");
                expectException(RawModbusClient::writeRegister(120, 5), 2, "strict: FC06 on a pair");
                expectException(RawModbusClient::writeRegister(121, 5), 2, "strict: FC06 on a pair's second register");
                expectException(RawModbusClient::writeRegisters(121, {1, 2}), 2, "strict: FC16 starting inside a pair");
                expectException(RawModbusClient::writeRegisters(119, {1, 2}), 2, "strict: FC16 ending inside a pair");
                // whole pairs and unrelated registers still work
                RawModbusClient c;
                QVERIFY(c.connectTo(QStringLiteral("127.0.0.1"), t.port));
                QCOMPARE(RawModbusClient::replyRegisters(c.request(pduRead(3, 110, 2))).size(), 2);
                QCOMPARE(RawModbusClient::replyRegisters(c.request(pduRead(3, 108, 6))).size(), 6);
                QCOMPARE(RawModbusClient::replyRegisters(c.request(pduRead(4, 20, 6))).size(), 6);
            }
        }
        QVERIFY(!QTest::currentTestFailed());
        const Snapshot after = takeSnapshot(t);
        QVERIFY2(after.ok && after.key == state.key, qPrintable(t.name + ": a refused request changed a register"));
        verifyAlive(t, QStringLiteral("after the documented refusals"));
        QVERIFY(!QTest::currentTestFailed());
    }
}

void TstFuzzServers::mutatedRequests()
{
    const std::uint64_t seed = mbtest::testSeed(393001, "mutatedRequests");
    mbtest::Watchdog wd(mbtest::longMode() ? 900 : 120, QStringLiteral("mutated requests"));
    const int perTarget = mbtest::scaled(40, 3000);
    for (Target &t : m_targets) {
        TestRandom rng(seed ^ nameSeed(t.name));
        Snapshot state = takeSnapshot(t);
        QVERIFY2(state.ok, qPrintable(state.error));
        QElapsedTimer timer;
        timer.start();
        for (int i = 0; i < perTarget; ++i) {
            const Req req = mutate(rng, t, pickBase(rng, t.basePdus));
            // a frame whose length lies makes the server wait for bytes that never come: those get a
            // longer window (the client closes the connection afterwards)
            runRequest(t, state, req, req.mbapLen ? 40 : 25);
            if (QTest::currentTestFailed()) {
                qWarning("%s: failed at iteration %d (replay with MC_TEST_SEED=%llu)", qPrintable(t.name), i,
                         static_cast<unsigned long long>(seed));
                return;
            }
        }
        qInfo("%s: %d mutated requests in %lld ms (exchange %lld ms, snapshots %lld ms)", qPrintable(t.name), perTarget,
              timer.elapsed(), g_exchangeNs / 1000000, g_snapshotNs / 1000000);
        g_exchangeNs = g_snapshotNs = 0;
        verifyAlive(t, QStringLiteral("after mutated requests"));
        if (QTest::currentTestFailed())
            return;
    }
}

void TstFuzzServers::randomBytes()
{
    const std::uint64_t seed = mbtest::testSeed(393002, "randomBytes");
    mbtest::Watchdog wd(mbtest::longMode() ? 900 : 60, QStringLiteral("random bytes"));
    const int bursts = mbtest::scaled(20, 1500);
    for (Target &t : m_targets) {
        TestRandom rng(seed ^ nameSeed(t.name));
        QElapsedTimer timer;
        timer.start();
        for (int i = 0; i < bursts; ++i) {
            RawModbusClient c;
            QVERIFY2(c.connectTo(QStringLiteral("127.0.0.1"), t.port, 3000), qPrintable(t.name + ": connect failed"));
            QByteArray junk;
            switch (rng.intIn(0, 3)) {
            case 0:
                junk = rng.bytes(rng.intIn(1, 400));
                break;
            case 1: // a plausible MBAP header followed by noise
                junk = rng.bytes(2);
                put16(junk, 0);
                put16(junk, static_cast<quint16>(rng.intIn(0, 300)));
                junk += rng.bytes(rng.intIn(1, 300));
                break;
            case 2: // zeros or 0xFF
                junk = QByteArray(rng.intIn(1, 300), rng.chance(0.5) ? '\0' : '\xFF');
                break;
            default: // several mutated frames
                for (int k = rng.intIn(2, 6); k > 0; --k)
                    junk += mutate(rng, t, pickBase(rng, t.basePdus)).raw();
                break;
            }
            c.sendRaw(junk);
            // whatever comes back must at least be well-formed frames
            for (int k = 0; k < 8; ++k) {
                const QByteArray f = c.readFrame(k == 0 ? 20 : 3);
                if (f.isEmpty())
                    break;
                const QString problem = checkFrame(f, nullptr);
                QVERIFY2(problem.isEmpty(), qPrintable(t.name + ": burst " + QString::number(i) + ": " + problem
                                                           + " frame " + QString::fromLatin1(f.toHex()) + " after sending "
                                                           + QString::fromLatin1(junk.left(80).toHex()) + " (" + QString::number(junk.size()) + " bytes)"));
            }
            c.close();
            if (i % 10 == 9) {
                verifyAlive(t, QStringLiteral("after random burst %1").arg(i));
                if (QTest::currentTestFailed())
                    return;
            }
        }
        qInfo("%s: %d random bursts in %lld ms", qPrintable(t.name), bursts, timer.elapsed());
        verifyAlive(t, QStringLiteral("after random bytes"));
        QVERIFY(!QTest::currentTestFailed());
    }
}

void TstFuzzServers::truncatedFrames()
{
    mbtest::Watchdog wd(mbtest::longMode() ? 600 : 40, QStringLiteral("truncated frames"));
    const std::uint64_t seed = mbtest::testSeed(393003, "truncatedFrames");
    for (Target &t : m_targets) {
        const Snapshot state = takeSnapshot(t);
        QVERIFY2(state.ok, qPrintable(state.error));
        TestRandom rng(seed ^ nameSeed(t.name));
        // every prefix of a write frame is closed after sending: an incomplete write must never take
        // effect nor get a reply
        Req full;
        full.tid = 9;
        full.pdu = t.loop ? RawModbusClient::writeRegisters(0, RawModbusClient::floatRegisters(77.0f))
                          : RawModbusClient::writeRegisters(10, {0x1234, 0x5678});
        const QByteArray bytes = full.raw();
        for (int len = 0; len < bytes.size(); ++len) {
            RawModbusClient c;
            QVERIFY(c.connectTo(QStringLiteral("127.0.0.1"), t.port, 3000));
            if (len > 0)
                c.sendRaw(bytes.left(len));
            const QByteArray reply = c.readFrame(8);
            QVERIFY2(reply.isEmpty(), qPrintable(QStringLiteral("%1: a reply to %2 of %3 frame bytes").arg(t.name).arg(len).arg(bytes.size())));
            c.close();
        }
        const Snapshot after = takeSnapshot(t);
        QVERIFY2(after.ok && after.key == state.key, qPrintable(t.name + ": an incomplete write took effect"));
        // random prefixes of mutated frames
        for (int i = 0; i < mbtest::scaled(10, 600); ++i) {
            const Req r = mutate(rng, t, pickBase(rng, t.basePdus));
            const QByteArray raw = r.raw();
            RawModbusClient c;
            QVERIFY(c.connectTo(QStringLiteral("127.0.0.1"), t.port, 3000));
            c.sendRaw(raw.left(rng.intIn(0, static_cast<int>(raw.size()) - 1)));
            c.readFrame(5);
            c.close();
            if (i % 10 == 9) {
                verifyAlive(t, QStringLiteral("after truncated frame %1").arg(i));
                if (QTest::currentTestFailed())
                    return;
            }
        }
        verifyAlive(t, QStringLiteral("after truncated frames"));
        QVERIFY(!QTest::currentTestFailed());
    }
}

void TstFuzzServers::concatenatedFrames()
{
    mbtest::Watchdog wd(mbtest::longMode() ? 600 : 40, QStringLiteral("concatenated frames"));
    const std::uint64_t seed = mbtest::testSeed(393004, "concatenatedFrames");
    for (Target &t : m_targets) {
        TestRandom rng(seed ^ nameSeed(t.name));
        const Snapshot state = takeSnapshot(t);
        QVERIFY2(state.ok, qPrintable(state.error));
        // Read requests, valid and refused ones (all correctly framed), in one write: the replies
        // come back in order, each right.
        const QList<QByteArray> reads = t.loop
            ? QList<QByteArray>{pduRead(4, 0, 2), pduRead(3, 0, 8), pduRead(1, 0, 1), pduRead(3, 1, 2), pduRead(4, 8, 2),
                                pduRead(3, 0, 0)}
            : QList<QByteArray>{pduRead(3, 0, 10), pduRead(3, 100, 20), pduRead(1, 0, 8), pduRead(3, 150, 100),
                                pduRead(3, 0, 0), pduRead(2, 0, 4)};
        for (int round = 0; round < mbtest::scaled(12, 400); ++round) {
            const int n = rng.intIn(2, 8);
            QByteArray wire;
            QList<Req> sent;
            for (int i = 0; i < n; ++i) {
                Req r;
                r.tid = static_cast<quint16>(100 + i + round * 10);
                r.unit = static_cast<quint8>(t.loop && rng.chance(0.2) ? rng.intIn(0, 255) : 1); // the test server answers its own unit id only
                r.pdu = pickBase(rng, reads);
                r.what = QStringLiteral("concatenated #%1").arg(i);
                sent << r;
                wire += r.raw();
            }
            RawModbusClient c;
            QVERIFY(c.connectTo(QStringLiteral("127.0.0.1"), t.port, 3000));
            QVERIFY(c.sendRaw(wire));
            for (const Req &r : std::as_const(sent)) {
                const QByteArray f = c.readFrame(3000);
                QVERIFY2(!f.isEmpty(), qPrintable(QStringLiteral("%1: no reply to %2 of %3 concatenated requests; sent %4").arg(t.name, r.what).arg(n).arg(QString::fromLatin1(wire.toHex()))));
                QString problem = checkFrame(f, &r);
                if (problem.isEmpty()) {
                    const std::set<int> allowed = t.loop ? expectLoop(r.pdu, t.holdingRegs) : expectSim(t, r.pdu);
                    const int code = outcomeOf(f);
                    if (!allowed.count(code))
                        problem = QStringLiteral("outcome %1 not allowed").arg(code);
                    else if (code == 0)
                        problem = checkNormalReply(t, r, f, state);
                }
                QVERIFY2(problem.isEmpty(), qPrintable(t.name + ": " + r.what + ": " + problem));
            }
            QVERIFY2(c.readFrame(2).isEmpty(), "an extra reply");
        }
        verifyAlive(t, QStringLiteral("after concatenated frames"));
        QVERIFY(!QTest::currentTestFailed());
    }
}

void TstFuzzServers::splitFrames()
{
    mbtest::Watchdog wd(mbtest::longMode() ? 600 : 40, QStringLiteral("split frames"));
    for (int index = 0; index < m_targets.size(); ++index) {
        if (!mbtest::longMode() && index != 0 && index != 3)
            continue; // short mode: one Loop server and the test server
        Target &t = m_targets[index];
        const Snapshot state = takeSnapshot(t);
        QVERIFY2(state.ok, qPrintable(state.error));
        Req r;
        r.tid = 0x1234;
        r.pdu = t.loop ? pduRead(3, 0, 8) : pduRead(3, 0, 10);
        const QByteArray bytes = r.raw();
        // sent byte by byte with small delays
        {
            RawModbusClient c;
            QVERIFY(c.connectTo(QStringLiteral("127.0.0.1"), t.port, 3000));
            for (int i = 0; i < bytes.size(); ++i) {
                QVERIFY(c.sendRaw(bytes.mid(i, 1)));
                QThread::msleep(static_cast<unsigned long>(1 + i % 4));
            }
            const QByteArray f = c.readFrame(3000);
            QVERIFY2(!f.isEmpty(), qPrintable(t.name + ": no reply to a request sent byte by byte"));
            QVERIFY2(checkFrame(f, &r).isEmpty(), qPrintable(checkFrame(f, &r)));
            QVERIFY2(checkNormalReply(t, r, f, state).isEmpty(), qPrintable(checkNormalReply(t, r, f, state)));
        }
        // split at every position, with a pause; then the same request again on the same connection,
        // split the other way
        for (int split = 1; split < bytes.size(); ++split) {
            RawModbusClient c;
            QVERIFY(c.connectTo(QStringLiteral("127.0.0.1"), t.port, 3000));
            QVERIFY(c.sendRaw(bytes.left(split)));
            QThread::msleep(8);
            QVERIFY(c.sendRaw(bytes.mid(split)));
            const QByteArray f = c.readFrame(3000);
            QVERIFY2(!f.isEmpty(), qPrintable(QStringLiteral("%1: no reply to a request split at %2").arg(t.name).arg(split)));
            QVERIFY2(checkNormalReply(t, r, f, state).isEmpty(), qPrintable(checkNormalReply(t, r, f, state)));
            QVERIFY(c.sendRaw(bytes.left(bytes.size() - split)));
            QThread::msleep(4);
            QVERIFY(c.sendRaw(bytes.mid(bytes.size() - split)));
            const QByteArray g = c.readFrame(3000);
            QVERIFY2(!g.isEmpty(), qPrintable(QStringLiteral("%1: no reply to the second split request (%2)").arg(t.name).arg(split)));
        }
        // a write sent byte by byte takes effect once complete, not before
        if (t.loop) {
            Req w;
            w.tid = 77;
            w.pdu = RawModbusClient::writeRegisters(0, RawModbusClient::floatRegisters(33.0f));
            const QByteArray wb = w.raw();
            RawModbusClient c;
            QVERIFY(c.connectTo(QStringLiteral("127.0.0.1"), t.port, 3000));
            for (int i = 0; i < wb.size() - 1; ++i)
                QVERIFY(c.sendRaw(wb.mid(i, 1)));
            QThread::msleep(20);
            QVERIFY(c.sendRaw(wb.right(1)));
            const QByteArray f = c.readFrame(3000);
            QVERIFY2(!f.isEmpty() && f[7] == 0x10, "write sent byte by byte not acknowledged");
            const Snapshot after = takeSnapshot(t);
            QVERIFY(after.ok);
            QCOMPARE(RawModbusClient::registersToFloat(after.hr[0], after.hr[1]), 33.0f);
            RawModbusClient back; // put the setpoint back
            QVERIFY(back.connectTo(QStringLiteral("127.0.0.1"), t.port));
            QVERIFY(!back.request(RawModbusClient::writeRegisters(0, {state.hr[0], state.hr[1]})).isEmpty());
        }
        verifyAlive(t, QStringLiteral("after split frames"));
        QVERIFY(!QTest::currentTestFailed());
    }
}

void TstFuzzServers::manyConnections()
{
    mbtest::Watchdog wd(mbtest::longMode() ? 600 : 40, QStringLiteral("many connections"));
    const std::uint64_t seed = mbtest::testSeed(393005, "manyConnections");
    for (int index = 0; index < m_targets.size(); ++index) {
        if (!mbtest::longMode() && index != 1 && index != 4)
            continue; // short mode: one Loop controller and the strict test server
        Target &t = m_targets[index];
        TestRandom rng(seed ^ nameSeed(t.name));
        const Snapshot state = takeSnapshot(t);
        QVERIFY2(state.ok, qPrintable(state.error));
        for (int round = 0; round < mbtest::scaled(1, 20); ++round) {
            std::vector<std::unique_ptr<RawModbusClient>> clients;
            const int n = 50; // the servers accept 60
            for (int i = 0; i < n; ++i) {
                auto c = std::make_unique<RawModbusClient>();
                QVERIFY2(c->connectTo(QStringLiteral("127.0.0.1"), t.port, 3000),
                         qPrintable(QStringLiteral("%1: connection %2 refused").arg(t.name).arg(i)));
                clients.push_back(std::move(c));
            }
            // every connection asks something, in random order; some send garbage or half a frame
            std::vector<int> order(n);
            for (int i = 0; i < n; ++i)
                order[static_cast<size_t>(i)] = i;
            std::shuffle(order.begin(), order.end(), rng.engine());
            QSet<int> answered;
            for (const int i : order) {
                RawModbusClient &c = *clients[static_cast<size_t>(i)];
                const int kind = rng.intIn(0, 5);
                if (kind == 0) {
                    c.sendRaw(rng.bytes(rng.intIn(1, 30)));
                    c.close();
                } else if (kind == 1) {
                    Req r;
                    r.pdu = t.basePdus[0];
                    c.sendRaw(r.raw().left(rng.intIn(1, 8)));
                    c.close();
                } else {
                    const QByteArray reply = c.request(t.loop ? pduRead(4, 0, 2) : pduRead(3, 0, 4), 1, 3000);
                    QVERIFY2(!reply.isEmpty(), qPrintable(QStringLiteral("%1: connection %2 got no answer with %3 clients").arg(t.name).arg(i).arg(n)));
                    answered << i;
                }
            }
            for (const int i : answered)
                QVERIFY2(!clients[static_cast<size_t>(i)]->request(t.loop ? pduRead(3, 0, 2) : pduRead(4, 0, 2), 1, 3000).isEmpty(),
                         "a second request on a held connection");
            clients.clear();
            g_probeConnections.erase(t.port); // the snapshot connection is a client too
            // the Loop server drops the closed connections
            if (t.loopServer) {
                QElapsedTimer wait;
                wait.start();
                while (t.loopServer->clientCount() > 0 && wait.elapsed() < 3000)
                    QThread::msleep(20);
                QVERIFY2(t.loopServer->clientCount() == 0,
                         qPrintable(QStringLiteral("%1: %2 connections still counted").arg(t.name).arg(t.loopServer->clientCount())));
            }
            verifyAlive(t, QStringLiteral("after %1 connections").arg(n));
            QVERIFY(!QTest::currentTestFailed());
        }
        const Snapshot after = takeSnapshot(t);
        QVERIFY(after.ok && after.key == state.key);
    }
}

void TstFuzzServers::stalledClientDoesNotBlockForever()
{
    // The servers handle one request at a time on a single thread, so a client that sends half a
    // frame and then goes silent holds up the others until libmodbus' byte timeout (0.5 s) runs
    // out. The others must then be served, and the silent client is dropped.
    mbtest::Watchdog wd(30, QStringLiteral("stalled client"));
    for (const int index : {0, 3}) { // one Loop server, the test server
        const Target &t = m_targets[index];
        RawModbusClient stalled;
        QVERIFY(stalled.connectTo(QStringLiteral("127.0.0.1"), t.port));
        Req r;
        r.pdu = pduRead(3, 0, 2);
        QVERIFY(stalled.sendRaw(r.raw().left(9)));
        QThread::msleep(50);
        QElapsedTimer timer;
        timer.start();
        RawModbusClient other;
        QVERIFY(other.connectTo(QStringLiteral("127.0.0.1"), t.port, 3000));
        const QByteArray reply = other.request(t.loop ? pduRead(4, 0, 2) : pduRead(3, 0, 2), 1, 5000);
        QVERIFY2(!reply.isEmpty(), qPrintable(t.name + ": a client with half a frame blocks the others for good"));
        qInfo("%s: another client waited %lld ms behind half a frame", qPrintable(t.name), timer.elapsed());
        QVERIFY2(timer.elapsed() < 2500, "waiting behind half a frame took more than 2.5 s");
        // the stalled client is dropped: its connection ends
        stalled.readAvailable(500);
        QVERIFY2(!stalled.isConnected(), qPrintable(t.name + ": the silent client is still connected"));
        verifyAlive(t, QStringLiteral("after a stalled client"));
    }
}

QTEST_GUILESS_MAIN(TstFuzzServers)
#include "tst_fuzz_servers.moc"
