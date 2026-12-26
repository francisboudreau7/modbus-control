// Device profiles of the test server: missing addresses (exception, silent, zeros), read limits and
// extra 32-bit pairs, against ServerLoop running in a thread, over raw sockets.

#include "RawModbusClient.h"
#include "ServerConfig.h"
#include "ServerLoop.h"

#include <QtTest>

#include <atomic>
#include <memory>
#include <thread>

using namespace mbsim;
using mbtest::RawModbusClient;

namespace {

constexpr int kSilenceMs = 30; // how long "no reply" is waited for

/// Holes: holding 20-29, input 20-29, coils 10-19, discrete inputs 10-19. Every area has values
/// right below and above its hole and at its last address.
QByteArray deviceJson(const char *badAddress, const char *extra = "")
{
    return QByteArray(R"({
        "holdingCount": 100, "inputCount": 50, "coilCount": 40, "discreteCount": 40, "tickMs": 5,
        "holes": [ {"area": "holding", "from": 20, "to": 29}, {"area": "input", "from": 20, "to": 29},
                   {"area": "coil", "from": 10, "to": 19}, {"area": "discrete", "from": 10, "to": 19} ],
        "holding": [ {"address": 19, "value": 119}, {"address": 30, "value": 130},
                     {"address": 99, "value": 199} ],
        "signals": [ {"input": 19, "kind": "constant", "offset": 219},
                     {"input": 30, "kind": "constant", "offset": 230},
                     {"input": 49, "kind": "constant", "offset": 249} ],
        "coils": [ {"address": 9, "value": true}, {"address": 20, "value": true},
                   {"address": 39, "value": true} ],
        "bitSignals": [ {"discrete": 9, "kind": "echo", "coil": 9},
                        {"discrete": 20, "kind": "echo", "coil": 20},
                        {"discrete": 39, "kind": "echo", "coil": 39} ],
        "badAddress": ")") + badAddress + "\"" + extra + "}";
}

class Device
{
public:
    explicit Device(const QByteArray &json)
    {
        QString error;
        auto config = parseServerConfig(json, &error);
        if (!config) {
            qWarning("%s", qPrintable(error));
            return;
        }
        config->port = 0;
        m_server = std::make_unique<ServerLoop>(*config);
        if (!m_server->start(&error)) {
            qWarning("%s", qPrintable(error));
            return;
        }
        m_thread = std::thread([this] { m_server->run(m_stop); });
        m_ok = client.connectTo(QStringLiteral("127.0.0.1"), m_server->boundPort());
        QThread::msleep(20); // the first tick has set the echoed inputs
    }
    ~Device()
    {
        m_stop = true;
        if (m_thread.joinable())
            m_thread.join();
    }
    bool ok() const { return m_ok; }
    QByteArray ask(const QByteArray &pdu) { return client.request(pdu); }
    int exception(const QByteArray &pdu) { return RawModbusClient::exceptionCode(ask(pdu)); }
    /// True when the request gets no reply at all.
    bool silent(const QByteArray &pdu) { return client.request(pdu, 1, kSilenceMs).isEmpty() && client.isConnected(); }

    /// Values of `count` addresses from a read reply (FC01..FC04, FC23); empty for anything else.
    QList<int> read(quint8 fc, int address, int count)
    {
        return values(ask(RawModbusClient::readRegisters(fc, quint16(address), quint16(count))), count);
    }
    static QList<int> values(const QByteArray &reply, int count)
    {
        QList<int> out;
        if (reply.size() < 2 || (quint8(reply[0]) & 0x80))
            return out;
        const bool bits = reply[0] == 1 || reply[0] == 2;
        if (reply.size() != 2 + (bits ? (count + 7) / 8 : 2 * count))
            return out;
        for (int i = 0; i < count; ++i) {
            out << (bits ? (quint8(reply[2 + i / 8]) >> (i % 8)) & 1
                         : (quint8(reply[2 + 2 * i]) << 8) | quint8(reply[3 + 2 * i]));
        }
        return out;
    }

    RawModbusClient client;

private:
    std::unique_ptr<ServerLoop> m_server;
    std::atomic<bool> m_stop{false};
    std::thread m_thread;
    bool m_ok = false;
};

QByteArray words(std::initializer_list<int> values)
{
    QByteArray out;
    for (const int v : values)
        out.append(char(v >> 8)).append(char(v & 0xFF));
    return out;
}

QByteArray maskWrite(int address, int andMask, int orMask)
{
    return QByteArray(1, 0x16) + words({address, andMask, orMask});
}

QByteArray readWrite(int readAddress, int readCount, int writeAddress, const QVector<quint16> &data)
{
    QByteArray pdu = QByteArray(1, 0x17) + words({readAddress, readCount, writeAddress, int(data.size())});
    pdu.append(char(2 * data.size()));
    for (const quint16 v : data)
        pdu += words({v});
    return pdu;
}

/// The value a zeros device reports for one address of the areas above.
int valueAt(int fc, int address)
{
    switch (fc) {
    case 1: return address == 9 || address == 20 || address == 39;
    case 2: return address == 9 || address == 20 || address == 39;
    case 3: return address == 19 ? 119 : address == 30 ? 130 : address == 99 ? 199 : 0;
    default: return address == 19 ? 219 : address == 30 ? 230 : address == 49 ? 249 : 0;
    }
}

} // namespace

class TstServerProfiles : public QObject
{
    Q_OBJECT
private slots:
    void reads_data();
    void reads();
    void writes_data();
    void writes();
    void zerosWritesKeepExistingAddresses();
    void silentKeepsTheConnection();
    void readLimits_data();
    void readLimits();
    void malformedRequestsComeFirst();
    void extraPairs();
    void defaultsAreUnchanged();
};

void TstServerProfiles::reads_data()
{
    QTest::addColumn<QByteArray>("mode");
    QTest::addColumn<int>("fc");
    const char *const modes[] = {"exception", "silent", "zeros"};
    for (const char *mode : modes) {
        for (int fc = 1; fc <= 4; ++fc)
            QTest::addRow("%s FC%02d", mode, fc) << QByteArray(mode) << fc;
    }
}

void TstServerProfiles::reads()
{
    QFETCH(QByteArray, mode);
    QFETCH(int, fc);
    const bool bits = fc <= 2;
    const int holeFrom = bits ? 10 : 20;
    const int holeTo = holeFrom + 9;
    const int size = fc == 3 ? 100 : fc == 4 ? 50 : 40;
    Device device(deviceJson(mode.constData()));
    QVERIFY(device.ok());

    struct Range {
        int address;
        int count;
        bool exists;
    };
    const Range ranges[] = {
        {holeFrom - 2, 2, true},       {holeTo + 1, 2, true},     {size - 1, 1, true},
        {holeFrom - 1, 2, false},      {holeFrom, 1, false},      {holeTo, 1, false},
        {holeTo, 2, false},            {holeFrom - 3, 16, false}, {size - 1, 2, false},
        {size, 1, false},              {65535, 2, false},
    };
    for (const Range &range : ranges) {
        const QByteArray pdu = RawModbusClient::readRegisters(quint8(fc), quint16(range.address), quint16(range.count));
        const QString where = QStringLiteral("address %1 count %2").arg(range.address).arg(range.count);
        if (range.exists || mode == "zeros") {
            QList<int> expected;
            for (int i = 0; i < range.count; ++i)
                expected << (range.address + i < size ? valueAt(fc, range.address + i) : 0);
            QVERIFY2(Device::values(device.ask(pdu), range.count) == expected, qPrintable(where));
        } else if (mode == "exception") {
            QVERIFY2(device.exception(pdu) == 2, qPrintable(where));
        } else {
            QVERIFY2(device.silent(pdu), qPrintable(where));
        }
    }
}

void TstServerProfiles::writes_data()
{
    QTest::addColumn<QByteArray>("mode");
    QTest::addRow("exception") << QByteArray("exception");
    QTest::addRow("silent") << QByteArray("silent");
}

void TstServerProfiles::writes()
{
    QFETCH(QByteArray, mode);
    Device device(deviceJson(mode.constData()));
    QVERIFY(device.ok());

    // Every write function, partly and wholly in a hole and past the end: refused as a whole.
    const QByteArray refused[] = {
        RawModbusClient::writeCoil(10, true),
        RawModbusClient::writeCoil(40, true),
        RawModbusClient::writeCoils(9, {false, true}),
        RawModbusClient::writeCoils(39, {false, true}),
        RawModbusClient::writeRegister(20, 1),
        RawModbusClient::writeRegister(100, 1),
        RawModbusClient::writeRegisters(19, {1, 2}),
        RawModbusClient::writeRegisters(99, {1, 2}),
        maskWrite(25, 0, 7),
        readWrite(19, 1, 20, {5}),
        readWrite(20, 1, 19, {5}),
        readWrite(30, 1, 99, {5, 6}),
    };
    for (const QByteArray &pdu : refused) {
        if (mode == "exception")
            QVERIFY2(device.exception(pdu) == 2, pdu.toHex().constData());
        else
            QVERIFY2(device.silent(pdu), pdu.toHex().constData());
    }
    QCOMPARE(device.read(3, 19, 1), QList<int>{119});
    QCOMPARE(device.read(3, 30, 1), QList<int>{130});
    QCOMPARE(device.read(3, 99, 1), QList<int>{199});
    QCOMPARE(device.read(1, 9, 1), QList<int>{1});
    QCOMPARE(device.read(1, 39, 1), QList<int>{1});

    // Next to the holes everything is writable.
    QVERIFY(!device.ask(RawModbusClient::writeRegisters(18, {5, 6})).isEmpty());
    QVERIFY(!device.ask(maskWrite(30, 0, 77)).isEmpty());
    QCOMPARE(device.read(3, 18, 2), (QList<int>{5, 6}));
    QCOMPARE(Device::values(device.ask(readWrite(30, 1, 99, {9})), 1), QList<int>{77});
    QCOMPARE(device.read(3, 99, 1), QList<int>{9});
}

void TstServerProfiles::zerosWritesKeepExistingAddresses()
{
    Device device(deviceJson("zeros"));
    QVERIFY(device.ok());

    // FC05 / FC15: replies are the normal echoes.
    QByteArray pdu = RawModbusClient::writeCoil(15, true);
    QCOMPARE(device.ask(pdu), pdu);
    pdu = RawModbusClient::writeCoil(40, true);
    QCOMPARE(device.ask(pdu), pdu);
    pdu = RawModbusClient::writeCoils(8, {true, false, true, true});
    QCOMPARE(device.ask(pdu), pdu.left(5));
    QCOMPARE(device.read(1, 8, 4), (QList<int>{1, 0, 0, 0}));
    QVERIFY(!device.ask(RawModbusClient::writeCoils(39, {false, true})).isEmpty());
    QCOMPARE(device.read(1, 39, 2), (QList<int>{0, 0}));

    // FC06 / FC16, around the hole, at the end and at the highest address.
    pdu = RawModbusClient::writeRegister(25, 1);
    QCOMPARE(device.ask(pdu), pdu);
    pdu = RawModbusClient::writeRegister(65535, 1);
    QCOMPARE(device.ask(pdu), pdu);
    pdu = RawModbusClient::writeRegisters(18, {1, 2, 3});
    QCOMPARE(device.ask(pdu), pdu.left(5));
    QCOMPARE(device.read(3, 18, 3), (QList<int>{1, 2, 0}));
    QVERIFY(!device.ask(RawModbusClient::writeRegisters(98, {4, 5, 6, 7})).isEmpty());
    QCOMPARE(device.read(3, 98, 4), (QList<int>{4, 5, 0, 0}));
    QVERIFY(!device.ask(RawModbusClient::writeRegisters(65535, {4, 5})).isEmpty());

    // FC22: the reply is the echo.
    pdu = maskWrite(20, 0, 7);
    QCOMPARE(device.ask(pdu), pdu);
    pdu = maskWrite(30, 0, 8);
    QCOMPARE(device.ask(pdu), pdu);
    QCOMPARE(device.read(3, 20, 1), QList<int>{0});
    QCOMPARE(device.read(3, 30, 1), QList<int>{8});

    // FC23 writes first, then reads: what went into the hole does not come back.
    QCOMPARE(Device::values(device.ask(readWrite(19, 3, 19, {11, 12, 13})), 3), (QList<int>{11, 0, 0}));
    QCOMPARE(Device::values(device.ask(readWrite(20, 2, 30, {14})), 2), (QList<int>{0, 0}));
    QCOMPARE(Device::values(device.ask(readWrite(30, 1, 99, {15, 16})), 1), QList<int>{14});
    QCOMPARE(device.read(3, 99, 1), QList<int>{15});
}

void TstServerProfiles::silentKeepsTheConnection()
{
    Device device(deviceJson("silent"));
    QVERIFY(device.ok());
    // The refused request and the next one in a single packet: only the next one is answered.
    const QByteArray bytes = RawModbusClient::frame(7, 1, RawModbusClient::readRegisters(3, 20, 1))
        + RawModbusClient::frame(8, 1, RawModbusClient::readRegisters(3, 19, 1));
    QVERIFY(device.client.sendRaw(bytes));
    const QByteArray reply = device.client.readFrame();
    QCOMPARE(reply.left(2), words({8}));
    QCOMPARE(Device::values(reply.mid(7), 1), QList<int>{119});
    QVERIFY(device.client.readAvailable(kSilenceMs).isEmpty());
    QVERIFY(device.client.isConnected());
}

void TstServerProfiles::readLimits_data()
{
    writes_data();
    QTest::addRow("zeros") << QByteArray("zeros");
}

void TstServerProfiles::readLimits()
{
    QFETCH(QByteArray, mode);
    Device device(deviceJson(mode.constData(), R"(, "maxReadRegisters": 8, "maxReadBits": 9)"));
    QVERIFY(device.ok());
    for (int fc = 1; fc <= 4; ++fc) {
        const int limit = fc <= 2 ? 9 : 8;
        QCOMPARE(device.read(quint8(fc), 30, limit).size(), limit);
        QCOMPARE(device.exception(RawModbusClient::readRegisters(quint8(fc), 30, quint16(limit + 1))), 3);
        // The length is checked before the address.
        QCOMPARE(device.exception(RawModbusClient::readRegisters(quint8(fc), 15, quint16(limit + 1))), 3);
    }
    QCOMPARE(Device::values(device.ask(readWrite(30, 8, 40, {1})), 8).size(), 8);
    QCOMPARE(device.exception(readWrite(30, 9, 40, {1})), 3);
    // Writes are not limited.
    const QByteArray write = RawModbusClient::writeRegisters(60, QVector<quint16>(20, 3));
    QCOMPARE(device.ask(write), write.left(5));
}

void TstServerProfiles::malformedRequestsComeFirst()
{
    Device device(deviceJson("silent"));
    QVERIFY(device.ok());
    QCOMPARE(device.exception(RawModbusClient::readRegisters(3, 20, 0)), 3);
    QCOMPARE(device.exception(RawModbusClient::readRegisters(3, 20, 126)), 3);
    QCOMPARE(device.exception(RawModbusClient::readBits(1, 10, 2001)), 3);
    QCOMPARE(device.exception(QByteArray(1, 0x05) + words({10, 0x1234})), 3);
    QCOMPARE(device.exception(QByteArray(1, 0x07)), 1);
    // Report slave id carries no address.
    QVERIFY(device.ask(QByteArray(1, 0x11)).startsWith(char(0x11)));
}

void TstServerProfiles::extraPairs()
{
    const char *extra = R"(, "strict32Bit": true,
        "pairs": [ {"area": "holding", "address": 18}, {"area": "input", "address": 30} ])";
    {
        Device device(deviceJson("zeros", extra));
        QVERIFY(device.ok());
        QCOMPARE(device.exception(RawModbusClient::readRegisters(3, 18, 1)), 2);
        QCOMPARE(device.exception(RawModbusClient::readRegisters(3, 19, 1)), 2);
        QCOMPARE(device.exception(RawModbusClient::readRegisters(4, 31, 1)), 2);
        QCOMPARE(device.exception(RawModbusClient::writeRegister(19, 1)), 2);
        QCOMPARE(device.exception(RawModbusClient::writeRegisters(19, {1, 2})), 2); // split and in a hole
        QCOMPARE(device.read(3, 18, 2), (QList<int>{0, 119}));
        QCOMPARE(device.read(3, 18, 4), (QList<int>{0, 119, 0, 0}));
        QCOMPARE(device.read(4, 30, 2), (QList<int>{230, 0}));
    }
    // A missing address is checked before a split value.
    Device device(deviceJson("silent", extra));
    QVERIFY(device.ok());
    QVERIFY(device.silent(RawModbusClient::readRegisters(3, 19, 2)));
    QCOMPARE(device.exception(RawModbusClient::readRegisters(3, 19, 1)), 2);
}

void TstServerProfiles::defaultsAreUnchanged()
{
    Device device("{}");
    QVERIFY(device.ok());
    QCOMPARE(device.read(3, 0, 125).size(), 125);
    QCOMPARE(device.read(1, 0, 16).size(), 16);
    QCOMPARE(device.exception(RawModbusClient::readRegisters(3, 199, 2)), 2);
    QCOMPARE(device.exception(RawModbusClient::writeRegister(200, 1)), 2);
    QCOMPARE(device.exception(RawModbusClient::writeCoil(16, true)), 2);
    QCOMPARE(device.exception(readWrite(0, 1, 200, {1})), 2);
}

QTEST_GUILESS_MAIN(TstServerProfiles)
#include "tst_serverprofiles.moc"
