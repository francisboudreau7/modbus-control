// Malformed, late, split and missing replies from a scripted device (FakeModbusDevice) to the
// client's connection layer (ModbusConnection / PollWorker).

#include "FakeModbusDevice.h"
#include "RawModbusClient.h"
#include "TestSupport.h"

#include <QtTest>

using mbtest::FakeModbusDevice;
using mbtest::FakeReply;
using mbtest::RawModbusClient;

class TstFuzzClient : public QObject
{
    Q_OBJECT
private slots:
    void fakeDeviceAnswersAndMisbehaves();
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

QTEST_GUILESS_MAIN(TstFuzzClient)
#include "tst_fuzz_client.moc"
