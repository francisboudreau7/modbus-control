// ModbusConnection's own Modbus TCP frames against a scripted device (FakeModbusDevice): the bytes
// sent and received as the frame observer sees them, the checks on a reply, late and split replies.

#include "FakeModbusDevice.h"
#include "Frame.h"

#include <QElapsedTimer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QThread>
#include <QtTest>

#include <memory>
#include <mutex>

using mbtest::FakeModbusDevice;
using mbtest::FakeReply;
using namespace mb;

namespace mb {
struct ModbusConnectionTestAccess {
    static void setTransactionId(ModbusConnection &c, quint16 id) { c.m_transactionId = id; }
};
} // namespace mb

namespace {

constexpr int kTimeoutMs = 200;

QByteArray hex(const char *text)
{
    return QByteArray::fromHex(text);
}

QByteArray validReply(const QByteArray &request)
{
    return FakeModbusDevice::validReply(request, [](int address) { return static_cast<quint16>(address); });
}

/// A reply frame to `request` with its transaction id and unit, carrying `pdu`.
QByteArray frameFor(const QByteArray &request, const QByteArray &pdu)
{
    QByteArray out = request.left(4);
    out.append(char(0)).append(static_cast<char>(pdu.size() + 1));
    out.append(request.at(6));
    return out + pdu;
}

QByteArray withByte(QByteArray bytes, int at, int value)
{
    bytes[at] = static_cast<char>(value);
    return bytes;
}

/// The same reply with another transaction id, as a late answer to an earlier request has.
QByteArray staleCopy(const QByteArray &reply)
{
    return withByte(reply, 1, static_cast<quint8>(reply.at(1)) + 100);
}

/// A device, a connection to it and the records its observer got.
struct Rig {
    FakeModbusDevice device;
    ModbusConnection connection;
    ConnectionSettings settings;
    QList<FrameRecord> records;

    bool start(int unitId = 1, int timeoutMs = kTimeoutMs)
    {
        if (!device.start())
            return false;
        settings.port = device.port();
        settings.unitId = unitId;
        settings.timeoutMs = timeoutMs;
        connection.setFrameObserver([this](const FrameRecord &r) { records.append(r); });
        return connection.open(settings).ok();
    }

    /// Every request from now on is answered by `make`.
    void answer(std::function<FakeReply(const QByteArray &)> make) { device.setResponder(std::move(make)); }
    void answerWell()
    {
        answer([](const QByteArray &request) { return FakeReply{validReply(request)}; });
    }

    /// Reads holding registers 5 and 6; `out` starts as {1234}.
    ModbusResult read(QList<quint16> &out)
    {
        out = {1234};
        return connection.readRegisters(Area::HoldingRegister, 5, 2, out);
    }
    bool readsWell()
    {
        answerWell();
        QList<quint16> out;
        return read(out).ok() && out == QList<quint16>{5, 6};
    }
};

/// Answers one request one byte at a time, `gapMs` apart.
class TricklingDevice
{
public:
    bool start(int gapMs)
    {
        QSemaphore listening;
        m_thread.reset(QThread::create([this, gapMs, &listening] {
            QTcpServer server;
            if (server.listen(QHostAddress::LocalHost, 0))
                m_port = server.serverPort();
            listening.release();
            if (m_port == 0 || !server.waitForNewConnection(3000))
                return;
            std::unique_ptr<QTcpSocket> socket(server.nextPendingConnection());
            QByteArray request;
            while (request.size() < 12 && socket->waitForReadyRead(3000))
                request += socket->readAll();
            const QByteArray reply = validReply(request);
            for (const char byte : reply) {
                QThread::msleep(static_cast<unsigned long>(gapMs));
                socket->write(&byte, 1);
                socket->waitForBytesWritten(1000);
            }
            socket->waitForDisconnected(3000);
        }));
        m_thread->start();
        listening.acquire();
        return m_port != 0;
    }
    ~TricklingDevice()
    {
        if (m_thread)
            m_thread->wait();
    }
    quint16 port() const { return m_port; }

private:
    std::unique_ptr<QThread> m_thread;
    quint16 m_port = 0;
};

} // namespace

class TstModbusConnection : public QObject
{
    Q_OBJECT
private slots:
    void everyFunctionCodeIsRecorded();
    void transactionIdWrapsAround();
    void malformedReply_data();
    void malformedReply();
    void wrongLengthFieldIsAccepted_data();
    void wrongLengthFieldIsAccepted();
    void foreignRepliesOnly();
    void exceptionReply_data();
    void exceptionReply();
    void timeoutHasAnEmptyReply();
    void lateReplyIsSkipped();
    void onlyRepliesToOtherRequests();
    void extraBytesAfterAReply();
    void replyInPieces();
    void replyByteByByte();
    void pauseInsideAReply();
    void closeDuringAReply_data();
    void closeDuringAReply();
    void anyUnitIdIsAccepted_data();
    void anyUnitIdIsAccepted();
    void observerIsOptional();
    void refusedRequestsAreNotRecorded();
};

void TstModbusConnection::everyFunctionCodeIsRecorded()
{
    Rig rig;
    QVERIFY(rig.start());
    std::mutex mutex;
    QByteArray received, sent;
    rig.answer([&](const QByteArray &request) {
        std::lock_guard lock(mutex);
        received = request;
        sent = validReply(request);
        return FakeReply{sent};
    });

    const QDateTime before = QDateTime::currentDateTime();
    QList<quint16> out;
    const auto check = [&](const ModbusResult &r, const char *request, const char *reply, FrameOrigin origin) {
        QVERIFY2(r.ok(), qPrintable(r.message));
        QVERIFY(!rig.records.isEmpty());
        const FrameRecord &record = rig.records.last();
        std::lock_guard lock(mutex);
        QCOMPARE(record.request.toHex(), hex(request).toHex());
        QCOMPARE(record.request.toHex(), received.toHex());
        QCOMPARE(record.reply.toHex(), hex(reply).toHex());
        QCOMPARE(record.reply.toHex(), sent.toHex());
        QCOMPARE(record.seq, quint64(rig.records.size()));
        QVERIFY(record.origin == origin);
        QVERIFY(record.result.ok());
        QVERIFY(record.replyMs >= 0.0 && record.replyMs < kTimeoutMs * 5);
        QVERIFY(record.sentAt >= before && record.sentAt <= QDateTime::currentDateTime());
    };

    check(rig.connection.readBits(Area::Coil, 10, 10, out), "000100000006 01 01 000a 000a",
          "000100000005 01 01 02 ff03", FrameOrigin::Poll);
    QCOMPARE(out, QList<quint16>(10, 1));
    check(rig.connection.readBits(Area::DiscreteInput, 0, 3, out), "000200000006 01 02 0000 0003",
          "000200000004 01 02 01 06", FrameOrigin::Poll);
    QCOMPARE(out, (QList<quint16>{0, 1, 1}));
    rig.connection.setOrigin(FrameOrigin::Read);
    check(rig.connection.readRegisters(Area::HoldingRegister, 99, 2, out), "000300000006 01 03 0063 0002",
          "000300000007 01 03 04 0063 0064", FrameOrigin::Read);
    QCOMPARE(out, (QList<quint16>{99, 100}));
    rig.connection.setOrigin(FrameOrigin::Explore);
    check(rig.connection.readRegisters(Area::InputRegister, 0x1234, 1, out), "000400000006 01 04 1234 0001",
          "000400000005 01 04 02 1234", FrameOrigin::Explore);
    QCOMPARE(out, QList<quint16>{0x1234});
    rig.connection.setOrigin(FrameOrigin::Write);
    check(rig.connection.writeCoil(12, true), "000500000006 01 05 000c ff00",
          "000500000006 01 05 000c ff00", FrameOrigin::Write);
    check(rig.connection.writeCoils(20, {1, 0, 1, 1, 0, 0, 0, 0, 7}), "000600000009 01 0f 0014 0009 02 0d01",
          "000600000006 01 0f 0014 0009", FrameOrigin::Write);
    check(rig.connection.writeSingle(100, 125), "000700000006 01 06 0064 007d",
          "000700000006 01 06 0064 007d", FrameOrigin::Write);
    check(rig.connection.writeMultiple(100, {1, 0xABCD}), "00080000000b 01 10 0064 0002 04 0001abcd",
          "000800000006 01 10 0064 0002", FrameOrigin::Write);
    check(rig.connection.writeCoil(12, false), "000900000006 01 05 000c 0000",
          "000900000006 01 05 000c 0000", FrameOrigin::Write);

    // The observer and the numbering survive close() and open().
    rig.connection.close();
    QVERIFY(rig.connection.open(rig.settings).ok());
    check(rig.connection.writeSingle(1, 2), "000a00000006 01 06 0001 0002",
          "000a00000006 01 06 0001 0002", FrameOrigin::Write);

    // The longest reads.
    QVERIFY(rig.connection.readRegisters(Area::HoldingRegister, 1000, 125, out).ok());
    QCOMPARE(out.size(), 125);
    QCOMPARE(out.last(), quint16(1124));
    QCOMPARE(rig.records.last().reply.size(), 9 + 250);
    QVERIFY(rig.connection.readBits(Area::Coil, 0, 2000, out).ok());
    QCOMPARE(out.size(), 2000);
    QCOMPARE(rig.records.last().reply.size(), 9 + 250);
}

void TstModbusConnection::transactionIdWrapsAround()
{
    Rig rig;
    QVERIFY(rig.start());
    ModbusConnectionTestAccess::setTransactionId(rig.connection, 0xFFFE);
    for (int i = 0; i < 3; ++i)
        QVERIFY(rig.readsWell());
    QCOMPARE(rig.records.at(0).request.left(2).toHex(), QByteArray("ffff"));
    QCOMPARE(rig.records.at(1).request.left(2).toHex(), QByteArray("0000"));
    QCOMPARE(rig.records.at(2).request.left(2).toHex(), QByteArray("0001"));
    QCOMPARE(rig.records.at(2).seq, quint64(3));
}

enum class Request { Read, ReadBits, WriteCoil, WriteCoils, WriteSingle, WriteMultiple };
using Breaker = std::function<QByteArray(const QByteArray &request)>;
Q_DECLARE_METATYPE(Request)
Q_DECLARE_METATYPE(Breaker)

void TstModbusConnection::malformedReply_data()
{
    QTest::addColumn<Request>("kind");
    QTest::addColumn<Breaker>("breaker");
    QTest::addColumn<QString>("reason");

    const auto row = [](const char *name, Request kind, const QString &reason, Breaker breaker) {
        QTest::newRow(name) << kind << breaker << reason;
    };
    // Changes one byte of the good reply.
    const auto change = [](int at, int value) {
        return Breaker([at, value](const QByteArray &request) { return withByte(validReply(request), at, value); });
    };
    const auto pdu = [](const char *bytes) {
        return Breaker([bytes](const QByteArray &request) { return frameFor(request, hex(bytes)); });
    };

    row("protocol id", Request::Read, "wrong protocol id", change(3, 1));
    row("function", Request::Read, "wrong function code", change(7, 4));
    row("exception of another function", Request::Read, "wrong function code", pdu("84 02"));
    row("unknown function", Request::Read, "wrong function code", change(7, 0x2B));
    row("short exception", Request::Read, "wrong length", pdu("83"));
    row("byte count", Request::Read, "wrong byte count", change(8, 2));
    row("no byte count", Request::Read, "wrong length", pdu("03"));
    row("one register less", Request::Read, "wrong byte count", pdu("03 02 0005"));
    row("data missing", Request::Read, "wrong length", pdu("03 04 0005"));
    row("bit byte count", Request::ReadBits, "wrong byte count", pdu("01 01 ff"));
    row("bit data missing", Request::ReadBits, "wrong length", pdu("01 02 ff"));
    row("coil echo", Request::WriteCoil, "the echo does not match the request", change(10, 0));
    row("coils count echo", Request::WriteCoils, "the echo does not match the request", change(11, 9));
    row("register echo", Request::WriteSingle, "the echo does not match the request", change(11, 9));
    row("registers address echo", Request::WriteMultiple, "the echo does not match the request", change(9, 9));
    row("short echo", Request::WriteSingle, "wrong length", pdu("06 0005 00"));
}

void TstModbusConnection::malformedReply()
{
    QFETCH(Request, kind);
    QFETCH(Breaker, breaker);
    QFETCH(QString, reason);

    Rig rig;
    QVERIFY(rig.start());
    std::mutex mutex;
    QByteArray sent;
    rig.answer([&](const QByteArray &request) {
        std::lock_guard lock(mutex);
        sent = breaker(request);
        return FakeReply{sent};
    });

    QList<quint16> out{1234};
    ModbusResult r;
    switch (kind) {
    case Request::Read: r = rig.connection.readRegisters(Area::HoldingRegister, 5, 2, out); break;
    case Request::ReadBits: r = rig.connection.readBits(Area::Coil, 5, 9, out); break;
    case Request::WriteCoil: r = rig.connection.writeCoil(5, true); break;
    case Request::WriteCoils: r = rig.connection.writeCoils(5, {1, 0}); break;
    case Request::WriteSingle: r = rig.connection.writeSingle(5, 7); break;
    case Request::WriteMultiple: r = rig.connection.writeMultiple(5, {7, 8}); break;
    }
    QVERIFY(r.error == ModbusError::Other);
    QCOMPARE(r.message, "Malformed reply: " + reason);
    QCOMPARE(out, QList<quint16>{1234});

    QCOMPARE(rig.records.size(), 1);
    const FrameRecord record = rig.records.first();
    QVERIFY(record.result.error == ModbusError::Other);
    QCOMPARE(record.result.message, r.message);
    {
        std::lock_guard lock(mutex);
        QCOMPARE(record.reply.toHex(), sent.toHex());
    }

    // Nothing is left over for the next request.
    QVERIFY(rig.readsWell());
}

void TstModbusConnection::wrongLengthFieldIsAccepted_data()
{
    QTest::addColumn<int>("length");
    for (const int length : {0, 1, 3, 5, 6, 8, 255, 256, 65535})
        QTest::newRow(QByteArray::number(length).constData()) << length;
}

// Simple devices may, for example, copy the header of the request into the reply. The size of a
// reply is known without its length field.
void TstModbusConnection::wrongLengthFieldIsAccepted()
{
    QFETCH(int, length);
    Rig rig;
    QVERIFY(rig.start());
    const auto withLength = [length](const QByteArray &frame) {
        return FakeReply{withByte(withByte(frame, 4, length >> 8), 5, length & 0xFF)};
    };
    rig.answer([&](const QByteArray &request) { return withLength(validReply(request)); });
    QElapsedTimer timer;
    timer.start();
    for (int i = 0; i < 3; ++i) {
        QList<quint16> out;
        QVERIFY(rig.read(out).ok());
        QCOMPARE(out, (QList<quint16>{5, 6}));
    }
    QVERIFY(rig.connection.writeSingle(5, 7).ok());
    QVERIFY(rig.connection.writeMultiple(5, {7, 8}).ok());
    QCOMPARE(rig.records.first().reply.size(), 13);

    rig.answer([&](const QByteArray &request) { return withLength(frameFor(request, hex("83 02"))); });
    QList<quint16> out;
    const ModbusResult refused = rig.read(out);
    QVERIFY(refused.error == ModbusError::Exception);
    QCOMPARE(refused.exceptionCode, 2);
    QVERIFY(timer.elapsed() < 6 * kTimeoutMs); // nothing was waited for
}

// A device that always answers with transaction id 0: the reason is told apart from silence.
void TstModbusConnection::foreignRepliesOnly()
{
    Rig rig;
    QVERIFY(rig.start());
    rig.answer([](const QByteArray &request) {
        return FakeReply{withByte(withByte(validReply(request), 0, 0x55), 1, 0x55)};
    });
    QList<quint16> out;
    const ModbusResult r = rig.read(out);
    QVERIFY(r.error == ModbusError::Timeout);
    QCOMPARE(r.message, QStringLiteral("Only replies with another transaction id came"));
    QCOMPARE(rig.records.last().skippedReplies, 1);
    QVERIFY(rig.records.last().reply.isEmpty());
    QVERIFY(rig.readsWell());
    QCOMPARE(rig.records.last().skippedReplies, 0);
}

void TstModbusConnection::exceptionReply_data()
{
    QTest::addColumn<int>("code");
    for (const int code : {0, 1, 2, 3, 4, 6, 9, 10, 11, 12, 200})
        QTest::addRow("code %d", code) << code;
}

void TstModbusConnection::exceptionReply()
{
    QFETCH(int, code);
    Rig rig;
    QVERIFY(rig.start());
    rig.answer([code](const QByteArray &request) {
        QByteArray pdu = hex("83");
        pdu.append(static_cast<char>(code));
        return FakeReply{frameFor(request, pdu)};
    });
    QList<quint16> out;
    const ModbusResult r = rig.read(out);
    if (code >= 1 && code <= 11) {
        QVERIFY(r.error == ModbusError::Exception);
        QCOMPARE(r.exceptionCode, code);
        QVERIFY2(r.message.startsWith(QStringLiteral("Modbus exception %1: ").arg(code)), qPrintable(r.message));
        if (code == 2)
            QCOMPARE(r.message, QStringLiteral("Modbus exception 2: Illegal data address"));
    } else {
        QVERIFY(r.error == ModbusError::Other);
        QCOMPARE(r.exceptionCode, 0);
        QVERIFY(!r.message.isEmpty());
    }
    QCOMPARE(out, QList<quint16>{1234});
    QCOMPARE(rig.records.size(), 1);
    QCOMPARE(rig.records.first().reply.size(), 9);
    QVERIFY(rig.records.first().replyMs >= 0.0);
    QVERIFY(rig.readsWell());
}

void TstModbusConnection::timeoutHasAnEmptyReply()
{
    Rig rig;
    QVERIFY(rig.start());
    rig.answer([](const QByteArray &) { return FakeReply{}; });
    QList<quint16> out;
    QElapsedTimer timer;
    timer.start();
    const ModbusResult r = rig.read(out);
    QVERIFY(timer.elapsed() >= kTimeoutMs - 5);
    QVERIFY(r.error == ModbusError::Timeout);
    QVERIFY(!r.message.isEmpty());
    QCOMPARE(out, QList<quint16>{1234});
    QCOMPARE(rig.records.size(), 1);
    QCOMPARE(rig.records.first().request.size(), 12);
    QVERIFY(rig.records.first().reply.isEmpty());
    QCOMPARE(rig.records.first().replyMs, -1.0);
    QVERIFY(rig.records.first().result.error == ModbusError::Timeout);
}

void TstModbusConnection::lateReplyIsSkipped()
{
    Rig rig;
    QVERIFY(rig.start(1, 400));
    // The first request is answered too late, the second one after that late answer.
    int request = 0; // device thread only
    rig.answer([&request](const QByteArray &frame) {
        FakeReply reply{validReply(frame)};
        reply.delayMs = ++request == 1 ? 600 : 350;
        return reply;
    });
    QList<quint16> out;
    QVERIFY(rig.connection.readRegisters(Area::HoldingRegister, 40, 2, out).error == ModbusError::Timeout);
    const ModbusResult r = rig.read(out);
    QVERIFY2(r.ok(), qPrintable(r.message));
    QCOMPARE(out, (QList<quint16>{5, 6}));
    QCOMPARE(rig.records.size(), 2);
    QCOMPARE(rig.records.last().reply.size(), 13); // the late reply is not part of it
    QCOMPARE(rig.records.last().reply.left(2), rig.records.last().request.left(2));
}

void TstModbusConnection::onlyRepliesToOtherRequests()
{
    Rig rig;
    QVERIFY(rig.start());
    const auto stale = [&rig](int count, bool thenTheRightOne) {
        rig.answer([count, thenTheRightOne](const QByteArray &request) {
            const QByteArray good = validReply(request);
            QByteArray bytes = staleCopy(good).repeated(count);
            if (thenTheRightOne)
                bytes += good;
            return FakeReply{bytes};
        });
    };
    QList<quint16> out;

    stale(5, true);
    QVERIFY(rig.read(out).ok());
    QCOMPARE(out, (QList<quint16>{5, 6}));
    QCOMPARE(rig.records.last().reply.size(), 13);

    stale(2, false);
    QVERIFY(rig.read(out).error == ModbusError::Timeout);
    QCOMPARE(out, QList<quint16>{1234});
    QVERIFY(rig.records.last().reply.isEmpty());

    // The number of skipped replies is bounded.
    stale(100, true);
    QElapsedTimer timer;
    timer.start();
    QVERIFY(rig.read(out).error == ModbusError::Timeout);
    QVERIFY(timer.elapsed() < kTimeoutMs * 5);
    QVERIFY(rig.records.last().reply.isEmpty());
    QVERIFY(rig.readsWell());
}

void TstModbusConnection::extraBytesAfterAReply()
{
    Rig rig;
    QVERIFY(rig.start());
    rig.answer([](const QByteArray &request) { return FakeReply{validReply(request) + hex("deadbeef")}; });
    QList<quint16> out;
    QVERIFY(rig.read(out).ok());
    QCOMPARE(out, (QList<quint16>{5, 6}));
    QCOMPARE(rig.records.last().reply.size(), 13);
    QVERIFY(rig.readsWell());
}

void TstModbusConnection::replyInPieces()
{
    Rig rig;
    QVERIFY(rig.start());
    for (int at = 1; at < 13; ++at) {
        rig.answer([at](const QByteArray &request) {
            FakeReply reply{validReply(request)};
            reply.splitAt = at;
            reply.splitDelayMs = 10;
            return reply;
        });
        QList<quint16> out;
        const ModbusResult r = rig.read(out);
        QVERIFY2(r.ok(), qPrintable(QStringLiteral("split at %1: %2").arg(at).arg(r.message)));
        QCOMPARE(out, (QList<quint16>{5, 6}));
        QCOMPARE(rig.records.last().reply.size(), 13);
    }
}

void TstModbusConnection::replyByteByByte()
{
    // 13 bytes, 40 ms apart: longer in all than the timeout, which applies to each piece.
    TricklingDevice device;
    QVERIFY(device.start(40));
    ModbusConnection connection;
    ConnectionSettings settings;
    settings.port = device.port();
    settings.timeoutMs = kTimeoutMs;
    QList<FrameRecord> records;
    connection.setFrameObserver([&records](const FrameRecord &r) { records.append(r); });
    QVERIFY(connection.open(settings).ok());
    QList<quint16> out;
    const ModbusResult r = connection.readRegisters(Area::HoldingRegister, 5, 2, out);
    QVERIFY2(r.ok(), qPrintable(r.message));
    QCOMPARE(out, (QList<quint16>{5, 6}));
    QCOMPARE(records.size(), 1);
    QCOMPARE(records.first().reply.size(), 13);
    QVERIFY(records.first().replyMs > kTimeoutMs);
    connection.close();
}

void TstModbusConnection::pauseInsideAReply()
{
    Rig rig;
    QVERIFY(rig.start());
    rig.answer([](const QByteArray &request) {
        FakeReply reply{validReply(request)};
        reply.splitAt = 8;
        reply.splitDelayMs = kTimeoutMs * 2;
        return reply;
    });
    QList<quint16> out;
    QVERIFY(rig.read(out).error == ModbusError::Timeout);
    QCOMPARE(out, QList<quint16>{1234});
    QCOMPARE(rig.records.last().reply.size(), 8);
    QCOMPARE(rig.records.last().replyMs, -1.0);
    QTest::qWait(kTimeoutMs * 2); // the rest arrives and is discarded by the next request
    QVERIFY(rig.readsWell());
}

void TstModbusConnection::closeDuringAReply_data()
{
    QTest::addColumn<int>("bytes");
    QTest::newRow("before the reply") << 0;
    QTest::newRow("in the header") << 4;
    QTest::newRow("in the data") << 11;
}

void TstModbusConnection::closeDuringAReply()
{
    QFETCH(int, bytes);
    Rig rig;
    QVERIFY(rig.start());
    rig.answer([bytes](const QByteArray &request) {
        FakeReply reply{validReply(request).left(bytes)};
        reply.closeAfter = true;
        return reply;
    });
    QList<quint16> out;
    const ModbusResult r = rig.read(out);
    QVERIFY2(r.error == ModbusError::ConnectionLost, qPrintable(r.message));
    QVERIFY(!r.message.isEmpty());
    QCOMPARE(out, QList<quint16>{1234});
    QCOMPARE(rig.records.size(), 1);
    QCOMPARE(rig.records.first().reply.size(), bytes);
    QCOMPARE(rig.records.first().replyMs, -1.0);

    // Still lost until it is reopened.
    QVERIFY(rig.read(out).error == ModbusError::ConnectionLost);
    QVERIFY(rig.connection.open(rig.settings).ok());
    QVERIFY(rig.readsWell());
}

void TstModbusConnection::anyUnitIdIsAccepted_data()
{
    QTest::addColumn<int>("asked");
    QTest::addColumn<int>("answered");
    QTest::newRow("same") << 17 << 17;
    QTest::newRow("another") << 17 << 18;
    QTest::newRow("0 for a normal one") << 17 << 0;
    QTest::newRow("255 for a normal one") << 17 << 255;
    QTest::newRow("asked 0, own id") << 0 << 7;
    QTest::newRow("asked 255, own id") << 255 << 1;
}

// Some devices always answer with their own unit id. The record shows what they sent.
void TstModbusConnection::anyUnitIdIsAccepted()
{
    QFETCH(int, asked);
    QFETCH(int, answered);
    Rig rig;
    QVERIFY(rig.start(asked));
    rig.answer([answered](const QByteArray &request) {
        return FakeReply{withByte(validReply(request), 6, answered)};
    });
    QList<quint16> out;
    QVERIFY(rig.read(out).ok());
    QCOMPARE(out, (QList<quint16>{5, 6}));
    QCOMPARE(static_cast<quint8>(rig.records.last().request.at(6)), quint8(asked));
    QCOMPARE(static_cast<quint8>(rig.records.last().reply.at(6)), quint8(answered));
}

void TstModbusConnection::observerIsOptional()
{
    Rig rig;
    QVERIFY(rig.start());
    rig.connection.setFrameObserver({});
    QVERIFY(rig.readsWell());
    rig.answer([](const QByteArray &request) { return FakeReply{withByte(validReply(request), 3, 1)}; });
    QList<quint16> out;
    QCOMPARE(rig.read(out).message, QStringLiteral("Malformed reply: wrong protocol id"));
    QVERIFY(rig.readsWell());
    QVERIFY(rig.records.isEmpty());

    // Exchanges without an observer are counted too.
    rig.connection.setFrameObserver([&rig](const FrameRecord &r) { rig.records.append(r); });
    QVERIFY(rig.readsWell());
    QCOMPARE(rig.records.size(), 1);
    QCOMPARE(rig.records.first().seq, quint64(4));
}

void TstModbusConnection::refusedRequestsAreNotRecorded()
{
    Rig rig;
    QVERIFY(rig.start());
    QList<quint16> out;
    QVERIFY(rig.connection.readRegisters(Area::HoldingRegister, 0, 126, out).error == ModbusError::InvalidArgument);
    QVERIFY(rig.connection.readBits(Area::HoldingRegister, 0, 1, out).error == ModbusError::InvalidArgument);
    QVERIFY(rig.connection.writeMultiple(65535, {1, 2}).error == ModbusError::InvalidArgument);
    QVERIFY(rig.connection.writeCoils(0, {}).error == ModbusError::InvalidArgument);
    rig.connection.close();
    QVERIFY(rig.connection.writeSingle(0, 1).error == ModbusError::NotConnected);
    QVERIFY(rig.records.isEmpty());
    QCOMPARE(rig.device.requestCount(), 0);
}

QTEST_GUILESS_MAIN(TstModbusConnection)
#include "tst_modbusconnection.moc"
