// Malformed, late, split and missing replies from a scripted device (FakeModbusDevice) to the
// client's connection layer (ModbusConnection / PollWorker).
//
// Checks: a bad reply gives an error and no data, a write with a bad reply is never reported OK,
// and the next good request (or poll) recovers. A mutated reply can still be a valid reply (other
// data, a flipped data bit): the test computes that from the bytes sent and then expects exactly
// the values of those bytes. A valid reply has protocol id 0, the request's transaction id and
// function code, any unit id and any MBAP length (the size follows from the function code), and
// the right byte count (or the echo of a write). Well-formed replies with another transaction id before it are skipped.

#include "FakeModbusDevice.h"
#include "PollWorker.h"
#include "RawModbusClient.h"
#include "TagCodec.h"
#include "TestSupport.h"

#include <QElapsedTimer>
#include <QEventLoop>
#include <QThread>
#include <QTimer>
#include <QtTest>

#include <algorithm>
#include <mutex>
#include <optional>

using mbtest::FakeModbusDevice;
using mbtest::FakeReply;
using mbtest::RawModbusClient;
using mbtest::TestRandom;

using namespace mb;

namespace {

constexpr int kTimeoutMs = 100;
constexpr int kLateMs = kTimeoutMs + 50;

enum class Fault {
    NoReply,
    Short,
    WrongTid,
    WrongProtocol,
    WrongFunction,
    ExceptionReply,
    BadContent, ///< wrong byte count (read) or wrong echo (write)
    ExtraBytes,
    Split,
    Late,
    CloseMidReply,
    CloseNoReply,
    Random,
};

constexpr Fault kFixedFaults[] = {
    Fault::NoReply,        Fault::Short,          Fault::WrongTid,   Fault::WrongProtocol,
    Fault::WrongFunction,  Fault::ExceptionReply, Fault::BadContent, Fault::ExtraBytes,
    Fault::Split,          Fault::Late,           Fault::CloseMidReply, Fault::CloseNoReply,
};

const char *faultName(Fault f)
{
    switch (f) {
    case Fault::NoReply: return "no reply";
    case Fault::Short: return "short reply";
    case Fault::WrongTid: return "wrong transaction id";
    case Fault::WrongProtocol: return "wrong protocol id";
    case Fault::WrongFunction: return "wrong function code";
    case Fault::ExceptionReply: return "exception reply";
    case Fault::BadContent: return "wrong byte count or echo";
    case Fault::ExtraBytes: return "extra bytes";
    case Fault::Split: return "split reply";
    case Fault::Late: return "late reply";
    case Fault::CloseMidReply: return "close mid-reply";
    case Fault::CloseNoReply: return "close without reply";
    case Fault::Random: return "random mutation";
    }
    return "?";
}

quint16 be(const QByteArray &b, int at)
{
    return static_cast<quint16>((static_cast<quint8>(b[at]) << 8) | static_cast<quint8>(b[at + 1]));
}

void flip(QByteArray &b, int at, int mask)
{
    b[at] = static_cast<char>(static_cast<quint8>(b[at]) ^ mask);
}

/// 1 to 3 random changes to a valid reply.
FakeReply mutate(const QByteArray &valid, TestRandom &rng)
{
    FakeReply r{valid};
    QByteArray &b = r.bytes;
    const int changes = rng.intIn(1, 3);
    for (int i = 0; i < changes && !b.isEmpty(); ++i) {
        const int last = static_cast<int>(b.size()) - 1;
        switch (rng.intIn(0, 9)) {
        case 0: // a bit of the header (MBAP, function code, byte count)
        case 1: flip(b, rng.intIn(0, std::min(8, last)), 1 << rng.intIn(0, 7)); break;
        case 2: flip(b, rng.intIn(0, last), rng.intIn(1, 255)); break; // any byte
        case 3:
            if (rng.chance(0.3))
                b.truncate(rng.intIn(0, last));
            else
                flip(b, last, 1 << rng.intIn(0, 7));
            break;
        case 4: b.append(rng.bytes(rng.intIn(1, 40))); break;
        case 5: b[std::min(7, last)] = static_cast<char>(rng.intIn(0, 255)); break;
        case 6:
            if (last >= 8)
                b[8] = static_cast<char>(rng.intIn(0, 255));
            break;
        case 7:
            if (rng.chance(0.4))
                b = rng.bytes(rng.intIn(1, 40));
            break;
        case 8: b.append(valid); break; // the reply twice
        default:
            r.splitAt = rng.intIn(1, std::max(1, last));
            r.splitDelayMs = rng.intIn(1, 15);
            break;
        }
    }
    if (rng.chance(0.05))
        r.closeAfter = true;
    return r;
}

FakeReply applyFault(Fault fault, const QByteArray &valid, TestRandom &rng)
{
    FakeReply r{valid};
    const int size = static_cast<int>(valid.size());
    switch (fault) {
    case Fault::NoReply: r.bytes.clear(); break;
    case Fault::Short: r.bytes.truncate(rng.intIn(1, size - 1)); break;
    case Fault::WrongTid: flip(r.bytes, 1, rng.intIn(1, 255)); break;
    case Fault::WrongProtocol: flip(r.bytes, 3, rng.intIn(1, 255)); break;
    case Fault::WrongFunction: flip(r.bytes, 7, rng.intIn(1, 127)); break;
    case Fault::ExceptionReply:
        r.bytes = valid.left(9);
        r.bytes[5] = 3; // MBAP length: unit, function, code
        r.bytes[7] = static_cast<char>(static_cast<quint8>(valid[7]) | 0x80);
        r.bytes[8] = static_cast<char>(rng.intIn(1, 4));
        break;
    case Fault::BadContent: flip(r.bytes, 8, rng.intIn(1, 255)); break;
    case Fault::ExtraBytes: r.bytes.append(rng.bytes(rng.intIn(1, 30))); break;
    case Fault::Split:
        r.splitAt = rng.intIn(1, size - 1);
        r.splitDelayMs = 15;
        break;
    case Fault::Late: r.delayMs = kLateMs; break;
    case Fault::CloseMidReply:
        r.bytes.truncate(rng.intIn(1, size - 1));
        r.closeAfter = true;
        break;
    case Fault::CloseNoReply:
        r.bytes.clear();
        r.closeAfter = true;
        break;
    case Fault::Random: return mutate(valid, rng);
    }
    return r;
}

// --- ModbusConnection ----------------------------------------------------------------------

struct Op {
    int fc = 3; ///< 1..6, 15, 16
    quint16 address = 0;
    int count = 1;
    QList<quint16> values; ///< writes

    bool isRead() const { return fc <= 4; }
    QByteArray what() const
    {
        return "fc " + QByteArray::number(fc) + " addr " + QByteArray::number(address) + " count "
               + QByteArray::number(count);
    }
};

constexpr int kOpCodes[] = {1, 2, 3, 4, 5, 6, 15, 16};

Op randomOp(int fc, TestRandom &rng)
{
    Op op;
    op.fc = fc;
    op.address = static_cast<quint16>(rng.intIn(0, 60000));
    switch (fc) {
    case 1:
    case 2: op.count = rng.chance(0.7) ? rng.intIn(1, 32) : rng.intIn(1, 2000); break;
    case 3:
    case 4: op.count = rng.chance(0.7) ? rng.intIn(1, 8) : rng.intIn(1, 125); break;
    case 15:
    case 16: op.count = rng.intIn(1, 40); break;
    default: op.count = 1; break;
    }
    if (!op.isRead()) {
        for (int i = 0; i < op.count; ++i)
            op.values.append(static_cast<quint16>(rng.intIn(0, 65535)));
    }
    return op;
}

/// What the client must make of the bytes the device sent for `request`.
struct Verdict {
    bool valid = false;
    int exception = 0; ///< 1..11: a well-formed exception reply
    QList<quint16> values;
};

Verdict judge(const QByteArray &request, const FakeReply &reply, int count)
{
    Verdict v;
    if (reply.delayMs >= kTimeoutMs)
        return v;
    // The first frame with the request's transaction id; a frame with a broken header ends it all.
    QByteArray s = reply.bytes;
    for (;;) {
        if (s.size() < 9 || be(s, 2) != 0)
            return v;
        const int function = static_cast<quint8>(s[7]);
        const int size = function & 0x80                      ? 9
            : function >= 1 && function <= 4                  ? 9 + static_cast<quint8>(s[8])
            : function == 5 || function == 6 || function == 15 || function == 16 ? 12
                                                                                 : 0;
        if (size == 0 || s.size() < size)
            return v;
        if (s.left(2) == request.left(2)) {
            s.truncate(size);
            break;
        }
        s.remove(0, size);
    }
    const int fc = static_cast<quint8>(request[7]);
    const int got = static_cast<quint8>(s[7]);
    if (got == (fc | 0x80)) {
        const int code = static_cast<quint8>(s[8]);
        if (s.size() == 9 && code >= 1 && code <= 11)
            v.exception = code;
        return v;
    }
    if (got != fc)
        return v;
    if (fc <= 4) {
        const int bytes = fc <= 2 ? (count + 7) / 8 : count * 2;
        if (s.size() != 9 + bytes || static_cast<quint8>(s[8]) != bytes)
            return v;
        for (int i = 0; i < count; ++i) {
            v.values.append(fc <= 2 ? quint16((static_cast<quint8>(s[9 + i / 8]) >> (i % 8)) & 1)
                                    : be(s, 9 + 2 * i));
        }
        v.valid = true;
    } else {
        v.valid = s.size() == 12 && s.mid(7, 5) == request.mid(7, 5);
    }
    return v;
}

/// A device and a connection to it; one fault can be planned for the next request.
struct Rig {
    FakeModbusDevice device;
    ModbusConnection connection;
    ConnectionSettings settings;

    std::mutex mutex;
    std::optional<Fault> plan;
    TestRandom deviceRng;
    QByteArray request;
    FakeReply sent;
    int generation = 0;
    int goodDelayMs = 0;

    explicit Rig(std::uint64_t seed) : deviceRng(seed) {}

    bool start()
    {
        device.setResponder([this](const QByteArray &frame) {
            std::lock_guard lock(mutex);
            const int gen = ++generation;
            const QByteArray valid = FakeModbusDevice::validReply(frame, [gen](int address) {
                return static_cast<quint16>(gen * 40503u + static_cast<unsigned>(address) * 7u
                                            + (static_cast<unsigned>(address) >> 2));
            });
            FakeReply reply{valid};
            if (plan) {
                reply = applyFault(*plan, valid, deviceRng);
                plan.reset();
            } else {
                reply.delayMs = goodDelayMs;
            }
            request = frame;
            sent = reply;
            return reply;
        });
        if (!device.start())
            return false;
        settings.port = device.port();
        settings.timeoutMs = kTimeoutMs;
        return connection.open(settings).ok();
    }

    ModbusResult run(const Op &op, QList<quint16> &out)
    {
        switch (op.fc) {
        case 1: return connection.readBits(Area::Coil, op.address, quint16(op.count), out);
        case 2: return connection.readBits(Area::DiscreteInput, op.address, quint16(op.count), out);
        case 3: return connection.readRegisters(Area::HoldingRegister, op.address, quint16(op.count), out);
        case 4: return connection.readRegisters(Area::InputRegister, op.address, quint16(op.count), out);
        case 5: return connection.writeCoil(op.address, op.values.first() != 0);
        case 6: return connection.writeSingle(op.address, op.values.first());
        case 15: return connection.writeCoils(op.address, op.values);
        default: return connection.writeMultiple(op.address, op.values);
        }
    }

    /// What PollWorker does after a failed request.
    void afterFailure(const ModbusResult &r)
    {
        if (r.error == ModbusError::ConnectionLost)
            connection.open(settings);
        else if (r.error != ModbusError::Exception)
            connection.flush();
    }

    /// Runs `op` against a reply with `fault` and checks the outcome. Empty string = as expected.
    QByteArray runFaulted(const Op &op, Fault fault)
    {
        {
            std::lock_guard lock(mutex);
            plan = fault;
        }
        const QList<quint16> untouched{1234};
        QList<quint16> out = untouched;
        const ModbusResult r = run(op, out);
        Verdict v;
        bool closed = false;
        QByteArray hex;
        {
            std::lock_guard lock(mutex);
            if (plan)
                return "the device got no request";
            v = judge(request, sent, op.count);
            closed = sent.closeAfter;
            hex = " (sent " + sent.bytes.left(24).toHex() + ", " + QByteArray::number(sent.bytes.size())
                  + " bytes" + (closed ? ", closed" : "") + ")";
        }
        const QByteArray got = ", got error " + QByteArray::number(int(r.error)) + " "
                               + r.message.toUtf8() + hex;
        if (v.valid) {
            if (!r.ok())
                return "a valid reply was refused" + got;
            if (op.isRead() && out != v.values)
                return "wrong values from a valid reply" + hex;
        } else {
            if (r.ok())
                return "a bad reply was accepted" + hex;
            if (r.message.isEmpty())
                return "an error without a message" + got;
            if (out != untouched)
                return "data returned with an error" + got;
            if (v.exception && (r.error != ModbusError::Exception || r.exceptionCode != v.exception))
                return "the exception reply was not reported as such" + got;
            if (!v.exception && r.error == ModbusError::Exception)
                return "reported as an exception" + got;
        }
        if (closed)
            connection.open(settings); // the next request would only find out that it is closed
        else if (!r.ok())
            afterFailure(r);
        return {};
    }

    /// A good request on the same connection. Empty string = it worked.
    QByteArray runGood(const Op &op)
    {
        QList<quint16> out;
        const ModbusResult r = run(op, out);
        std::lock_guard lock(mutex);
        const Verdict v = judge(request, sent, op.count);
        if (!r.ok())
            return "a good request failed: error " + QByteArray::number(int(r.error)) + " " + r.message.toUtf8();
        if (op.isRead() && out != v.values)
            return "a good request returned the data of another reply";
        return {};
    }
};

// --- PollWorker ----------------------------------------------------------------------------

struct PolledBatch {
    SampleBatch batch;
    QHash<int, quint16> registers; ///< register values the device sent well in this cycle
    QHash<int, quint16> coils;
    bool faulted = false;          ///< the fault hit a request of this cycle
};

/// A PollWorker (in the test thread) polling a fake device. A fault is applied to every request
/// with its function code until it is cleared.
class PollRig
{
public:
    explicit PollRig(std::uint64_t seed) : m_rng(seed) {}

    bool start()
    {
        m_device.setResponder([this](const QByteArray &frame) { return respond(frame); });
        if (!m_device.start())
            return false;

        const auto tag = [](TagId id, Area area, quint16 address, ValueType type) {
            Tag t;
            t.id = id;
            t.name = QStringLiteral("t%1").arg(id);
            t.area = area;
            t.address = address;
            t.type = type;
            return t;
        };
        m_tags = {tag(1, Area::HoldingRegister, 0, ValueType::Int16),
                  tag(2, Area::HoldingRegister, 1, ValueType::UInt16),
                  tag(3, Area::HoldingRegister, 2, ValueType::Float32),
                  tag(4, Area::Coil, 0, ValueType::Bool),
                  tag(5, Area::Coil, 1, ValueType::Bool)};
        worker.setTags(m_tags);

        QObject::connect(&worker, &PollWorker::samplesReady, &m_loop, [this](const SampleBatch &batch) {
            std::lock_guard lock(m_mutex);
            batches.append({batch, m_registers, m_coils, m_faulted});
            m_registers.clear();
            m_coils.clear();
            m_faulted = false;
            m_loop.quit();
        });
        QObject::connect(&worker, &PollWorker::writeFinished, &m_loop,
                         [this](quint64 id, const ModbusResult &r) {
                             writes.append({id, r});
                             m_loop.quit();
                         });
        QObject::connect(&worker, &PollWorker::stateChanged, &m_loop,
                         [this](ConnectionState s, const QString &) { state = s; });

        ConnectionSettings settings;
        settings.port = m_device.port();
        settings.timeoutMs = kTimeoutMs;
        settings.pollPeriodMs = 100;
        worker.connectTo(settings);
        return state == ConnectionState::Connected;
    }

    void setFault(int fc, Fault fault)
    {
        std::lock_guard lock(m_mutex);
        m_faultFc = fc;
        m_fault = fault;
    }
    void clearFault()
    {
        std::lock_guard lock(m_mutex);
        m_faultFc = 0;
    }
    /// Reads every tag of a block together again (after an exception it is read tag by tag).
    void replan() { worker.setTags(m_tags); }

    /// The next poll cycle's samples; nullopt after 3 s without one.
    std::optional<PolledBatch> nextBatch()
    {
        if (!waitFor([this] { return !batches.isEmpty(); }))
            return std::nullopt;
        return batches.takeFirst();
    }

    /// The result of the write `id`; nullopt after 3 s.
    std::optional<ModbusResult> waitWrite(quint64 id)
    {
        if (!waitFor([this] { return !writes.isEmpty(); }))
            return std::nullopt;
        const auto w = writes.takeFirst();
        if (w.first != id)
            return std::nullopt;
        return w.second;
    }

    /// Empty string when every Good sample holds what the device sent in this cycle.
    QByteArray checkValues(const PolledBatch &b) const
    {
        if (b.batch.samples.size() != m_tags.size())
            return "a batch without one sample per tag";
        for (int i = 0; i < m_tags.size(); ++i) {
            const Tag &tag = m_tags.at(i);
            const TagSample &s = b.batch.samples.at(i);
            if (s.quality != Quality::Good)
                continue;
            const QHash<int, quint16> &sent = tag.isBit() ? b.coils : b.registers;
            const int regs = registerCount(tag.type);
            for (int k = 0; k < regs; ++k) {
                if (!sent.contains(tag.address + k))
                    return "Good sample of tag " + QByteArray::number(tag.id) + " without a good reply";
            }
            const quint32 raw = combineRegisters(tag, sent.value(tag.address),
                                                 regs == 2 ? sent.value(tag.address + 1) : quint16(0));
            if (s.raw != raw)
                return "wrong value of tag " + QByteArray::number(tag.id);
        }
        return {};
    }

    /// True when the tags of one area are all Good (`good`) / none is Good (`!good`).
    static bool areaGood(const PolledBatch &b, bool coils, bool good)
    {
        for (int i = coils ? 3 : 0; i < (coils ? 5 : 3); ++i) {
            if ((b.batch.samples.at(i).quality == Quality::Good) != good)
                return false;
        }
        return true;
    }
    static QByteArray qualities(const PolledBatch &b)
    {
        QByteArray out;
        for (const TagSample &s : b.batch.samples)
            out += toString(s.quality).toLatin1() + ' ';
        return out;
    }

    PollWorker worker;
    ConnectionState state = ConnectionState::Disconnected;
    QList<PolledBatch> batches;
    QList<std::pair<quint64, ModbusResult>> writes;

private:
    template<typename Done> bool waitFor(Done done)
    {
        QElapsedTimer timer;
        timer.start();
        QTimer guard;
        guard.setSingleShot(true);
        QObject::connect(&guard, &QTimer::timeout, &m_loop, &QEventLoop::quit);
        while (!done()) {
            if (timer.elapsed() > 3000)
                return false;
            guard.start(3000);
            m_loop.exec();
        }
        return true;
    }

    FakeReply respond(const QByteArray &frame)
    {
        std::lock_guard lock(m_mutex);
        const int gen = ++m_generation;
        const int fc = static_cast<quint8>(frame[7]);
        const auto value = [gen, fc](int address) {
            if (fc <= 2)
                return static_cast<quint16>((gen + address) & 1);
            return static_cast<quint16>(((gen & 0x0FFF) << 4) | (address & 0x0F));
        };
        const QByteArray valid = FakeModbusDevice::validReply(frame, value);
        FakeReply reply{valid};
        reply.delayMs = 3; // as on a network: the reply is not there as soon as the request is sent
        bool good = true;
        if (m_faultFc == fc) {
            m_faulted = true;
            reply = applyFault(m_fault, valid, m_rng);
            good = m_fault == Fault::Split || m_fault == Fault::ExtraBytes;
            if (good)
                reply.delayMs = 3;
        }
        if (good && (fc == 1 || fc == 3)) {
            QHash<int, quint16> &dst = fc == 1 ? m_coils : m_registers;
            for (int i = 0; i < be(frame, 10); ++i)
                dst.insert(be(frame, 8) + i, value(be(frame, 8) + i));
        }
        return reply;
    }

    FakeModbusDevice m_device;
    QList<Tag> m_tags;
    QEventLoop m_loop;

    std::mutex m_mutex;
    TestRandom m_rng;
    int m_faultFc = 0;
    Fault m_fault = Fault::NoReply;
    bool m_faulted = false;
    int m_generation = 0;
    QHash<int, quint16> m_registers;
    QHash<int, quint16> m_coils;
};

} // namespace

class TstFuzzClient : public QObject
{
    Q_OBJECT
private slots:
    void fakeDeviceAnswersAndMisbehaves();
    void everyFaultOnEveryRequest();
    void randomMutations();
    void lateReplyDoesNotShiftLaterAnswers();
    void pollWorkerBadReplies();
    void pollWorkerBadWriteReplies();
};

void TstFuzzClient::fakeDeviceAnswersAndMisbehaves()
{
    // Checks the test helpers: a valid reply, a split reply, a missing reply and a close.
    FakeModbusDevice device;
    QVERIFY(device.start());
    RawModbusClient c;
    QVERIFY(c.connectTo(QStringLiteral("127.0.0.1"), device.port()));
    const QVector<quint16> regs = RawModbusClient::replyRegisters(c.request(RawModbusClient::readRegisters(0x03, 10, 3)));
    QCOMPARE(regs, (QVector<quint16>{10, 11, 12}));

    device.setResponder([](const QByteArray &req) {
        FakeReply r{FakeModbusDevice::validReply(req, [](int) { return quint16(7); })};
        r.splitAt = 5;
        r.splitDelayMs = 50;
        return r;
    });
    QCOMPARE(RawModbusClient::replyRegisters(c.request(RawModbusClient::readRegisters(0x04, 0, 2))),
             (QVector<quint16>{7, 7}));

    device.setResponder([](const QByteArray &) { return FakeReply{}; });
    QVERIFY(c.request(RawModbusClient::readRegisters(0x03, 0, 1), 1, 300).isEmpty());

    device.setResponder([](const QByteArray &) {
        FakeReply r;
        r.closeAfter = true;
        return r;
    });
    QVERIFY(c.request(RawModbusClient::readRegisters(0x03, 0, 1), 1, 1000).isEmpty());
    QCOMPARE(device.requestCount(), 4);
    QCOMPARE(device.connectionCount(), 1);
}

void TstFuzzClient::everyFaultOnEveryRequest()
{
    const std::uint64_t seed = mbtest::testSeed(0x5EED0001, "everyFaultOnEveryRequest");
    TestRandom rng(seed);
    Rig rig(seed + 1);
    QVERIFY(rig.start());
    mbtest::Watchdog watchdog(60.0 * mbtest::scaled(1, 10), QStringLiteral("everyFaultOnEveryRequest"));

    const int rounds = mbtest::scaled(1, 4);
    for (int round = 0; round < rounds; ++round) {
        int shift = rng.intIn(0, 7);
        for (const Fault fault : kFixedFaults) {
            // The faults that wait for the timeout run on a few request kinds, the others on all.
            const bool slow = fault == Fault::NoReply || fault == Fault::Short || fault == Fault::Late;
            const int kinds = slow ? mbtest::scaled(3, 8) : 8;
            for (int k = 0; k < kinds; ++k) {
                const int fc = kOpCodes[(shift + k) % 8];
                const Op op = randomOp(fc, rng);
                const QByteArray where = QByteArray(faultName(fault)) + ", " + op.what() + ": ";
                QByteArray error = rig.runFaulted(op, fault);
                QVERIFY2(error.isEmpty(), where + error);
                if (fault == Fault::Late) {
                    // The stale reply may arrive during the next request: that one may fail, but
                    // must not take it as its own.
                    const Op next = randomOp(fc, rng);
                    QList<quint16> out;
                    const ModbusResult r = rig.run(next, out);
                    if (r.ok()) {
                        std::lock_guard lock(rig.mutex);
                        QVERIFY2(!next.isRead() || out == judge(rig.request, rig.sent, next.count).values,
                                 where + "the next request got the stale data");
                    } else {
                        rig.afterFailure(r);
                    }
                    QThread::msleep(kLateMs - kTimeoutMs + 20);
                }
                error = rig.runGood(randomOp(fc, rng));
                QVERIFY2(error.isEmpty(), where + "afterwards " + error);
            }
            shift += 3;
        }
    }
}

void TstFuzzClient::randomMutations()
{
    const std::uint64_t seed = mbtest::testSeed(0x5EED0002, "randomMutations");
    TestRandom rng(seed);
    Rig rig(seed + 1);
    QVERIFY(rig.start());
    mbtest::Watchdog watchdog(60.0 * mbtest::scaled(1, 20), QStringLiteral("randomMutations"));

    const int cases = mbtest::scaled(80, 1000);
    for (int i = 0; i < cases; ++i) {
        const Op op = randomOp(rng.pick(kOpCodes), rng);
        const QByteArray where = "case " + QByteArray::number(i) + ", " + op.what() + ": ";
        QByteArray error = rig.runFaulted(op, Fault::Random);
        QVERIFY2(error.isEmpty(), where + error);
        // The rest of a split reply may still be on its way.
        int wait = 0;
        {
            std::lock_guard lock(rig.mutex);
            if (rig.sent.splitAt >= 0)
                wait = rig.sent.splitDelayMs + 10;
        }
        if (wait > 0)
            QThread::msleep(static_cast<unsigned long>(wait));
        error = rig.runGood(randomOp(rng.pick(kOpCodes), rng));
        QVERIFY2(error.isEmpty(), where + "afterwards " + error);
    }
}

void TstFuzzClient::lateReplyDoesNotShiftLaterAnswers()
{
    // A device that is slow once, then answers each request after a few ms. The late reply must
    // not leave every later request reading the reply of the request before it.
    TestRandom rng(mbtest::testSeed(0x5EED0003, "lateReplyDoesNotShiftLaterAnswers"));
    Rig rig(1);
    QVERIFY(rig.start());
    rig.goodDelayMs = 10;

    const QList<int> codes = mbtest::longMode() ? QList<int>{1, 2, 3, 4, 5, 6, 15, 16} : QList<int>{3, 16};
    for (const int fc : codes) {
        const QByteArray error = rig.runFaulted(randomOp(fc, rng), Fault::Late);
        QVERIFY2(error.isEmpty(), error);
        QThread::msleep(kLateMs); // the next poll, after the late reply has arrived
        for (int k = 0; k < 4; ++k) {
            const QByteArray next = rig.runGood(randomOp(fc, rng));
            QVERIFY2(next.isEmpty(), "fc " + QByteArray::number(fc) + ", request " + QByteArray::number(k + 1)
                                         + " after the late reply: " + next);
            QThread::msleep(20);
        }
    }
}

void TstFuzzClient::pollWorkerBadReplies()
{
    const std::uint64_t seed = mbtest::testSeed(0x5EED0004, "pollWorkerBadReplies");
    mbtest::Watchdog watchdog(60.0 * mbtest::scaled(1, 10), QStringLiteral("pollWorkerBadReplies"));
    PollRig rig(seed);
    QVERIFY(rig.start());

    const auto expectGoodCycle = [&rig](const QByteArray &where) {
        const auto b = rig.nextBatch();
        QVERIFY2(b, where + "no poll");
        QVERIFY2(PollRig::areaGood(*b, false, true) && PollRig::areaGood(*b, true, true),
                 where + "not recovered: " + PollRig::qualities(*b));
        QVERIFY2(rig.checkValues(*b).isEmpty(), where + rig.checkValues(*b));
    };
    expectGoodCycle("first cycle: ");

    struct Case { Fault fault; bool coils; };
    QList<Case> cases;
    for (const Fault f : kFixedFaults) {
        cases.append({f, false});
        // The coil block gets every fault in the long run, a few of them otherwise.
        if (mbtest::longMode() || f == Fault::BadContent
            || f == Fault::ExceptionReply || f == Fault::ExtraBytes) {
            cases.append({f, true});
        }
    }
    TestRandom rng(seed + 1);
    for (int i = static_cast<int>(cases.size()) - 1; i > 0; --i)
        cases.swapItemsAt(i, rng.intIn(0, i));

    for (int round = 0; round < mbtest::scaled(1, 3); ++round) {
        for (const Case &c : std::as_const(cases)) {
            const QByteArray where = QByteArray(faultName(c.fault)) + (c.coils ? " (coils): " : " (registers): ");
            const bool harmless = c.fault == Fault::Split || c.fault == Fault::ExtraBytes;
            rig.setFault(c.coils ? 1 : 3, c.fault);
            std::optional<PolledBatch> b;
            do {
                b = rig.nextBatch();
                QVERIFY2(b, where + "no poll");
            } while (!b->faulted);
            rig.clearFault();
            QVERIFY2(rig.checkValues(*b).isEmpty(), where + rig.checkValues(*b));
            QVERIFY2(PollRig::areaGood(*b, c.coils, harmless), where + PollRig::qualities(*b));
            if (harmless)
                QVERIFY2(PollRig::areaGood(*b, !c.coils, true), where + PollRig::qualities(*b));

            if (c.fault == Fault::CloseMidReply || c.fault == Fault::CloseNoReply) {
                // Gap batches (all Disconnected) until the worker has reconnected.
                QElapsedTimer timer;
                timer.start();
                do {
                    b = rig.nextBatch();
                    QVERIFY2(b && timer.elapsed() < 3000, where + "no reconnect");
                    QVERIFY2(rig.checkValues(*b).isEmpty(), where + rig.checkValues(*b));
                } while (rig.state != ConnectionState::Connected || !PollRig::areaGood(*b, false, true));
            } else if (c.fault == Fault::Late) {
                // The stale reply may arrive during the next cycle.
                b = rig.nextBatch();
                QVERIFY2(b, where + "no poll");
                QVERIFY2(rig.checkValues(*b).isEmpty(), where + rig.checkValues(*b));
            }
            if (c.fault == Fault::ExceptionReply)
                rig.replan();
            expectGoodCycle(where);
            if (QTest::currentTestFailed())
                return;
        }
    }
}

void TstFuzzClient::pollWorkerBadWriteReplies()
{
    const std::uint64_t seed = mbtest::testSeed(0x5EED0005, "pollWorkerBadWriteReplies");
    mbtest::Watchdog watchdog(60.0 * mbtest::scaled(1, 10), QStringLiteral("pollWorkerBadWriteReplies"));
    PollRig rig(seed);
    QVERIFY(rig.start());
    QVERIFY(rig.nextBatch());

    constexpr int kWriteCodes[] = {5, 6, 15, 16};
    TestRandom rng(seed + 1);
    quint64 id = 0;
    const auto write = [&rig, &id](int fc) -> std::optional<ModbusResult> {
        ++id;
        const QList<quint16> values = fc == 15 || fc == 16 ? QList<quint16>{1, 0, 1} : QList<quint16>{1};
        if (fc == 5 || fc == 15)
            rig.worker.writeCoils(id, 20, values);
        else
            rig.worker.writeRegisters(id, 20, values);
        return rig.waitWrite(id);
    };

    for (int round = 0; round < mbtest::scaled(1, 4); ++round) {
        int k = rng.intIn(0, 3);
        for (const Fault fault : kFixedFaults) {
            const int fc = kWriteCodes[k++ % 4];
            const QByteArray where = QByteArray(faultName(fault)) + ", fc " + QByteArray::number(fc) + ": ";
            const bool harmless = fault == Fault::Split || fault == Fault::ExtraBytes;
            rig.setFault(fc, fault);
            std::optional<ModbusResult> r = write(fc);
            rig.clearFault();
            QVERIFY2(r, where + "no result");
            QVERIFY2(r->ok() == harmless, where + (r->ok() ? QByteArray("reported OK") : r->message.toUtf8()));

            if (fault == Fault::CloseMidReply || fault == Fault::CloseNoReply) {
                QElapsedTimer timer;
                timer.start();
                while (rig.state != ConnectionState::Connected)
                    QVERIFY2(rig.nextBatch() && timer.elapsed() < 3000, where + "no reconnect");
            } else if (fault == Fault::Late) {
                QTest::qWait(kLateMs);
            }
            r = write(fc);
            QVERIFY2(r && r->ok(), where + "the next write failed: " + (r ? r->message.toUtf8() : QByteArray()));
            rig.batches.clear();
        }
    }
    QVERIFY(rig.writes.isEmpty());
}

QTEST_GUILESS_MAIN(TstFuzzClient)
#include "tst_fuzz_client.moc"
