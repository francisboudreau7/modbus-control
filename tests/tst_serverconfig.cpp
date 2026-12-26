#include "ServerConfig.h"

#include <QtTest>
#include <QTemporaryFile>

using namespace mbsim;

namespace {

QList<SignalBinding> defaultBindings()
{
    return {
        {0, {SignalKind::Sine, 1000.0, 0.0, 5.0, 2.0, 0}},
        {1, {SignalKind::Triangle, 1000.0, 0.0, 10.0, 2.0, 0}},
        {2, {SignalKind::Counter, 1000.0, 0.0, 5.0, 2.0, 0}},
        {3, {SignalKind::Square, 1000.0, 0.0, 4.0, 2.0, 0}},
        {4, {SignalKind::Noise, 100.0, 0.0, 5.0, 2.0, 0}},
        {5, {SignalKind::Sawtooth, 1000.0, 0.0, 8.0, 2.0, 0}},
        {10, {SignalKind::Lag, 1000.0, 0.0, 5.0, 2.0, 100, 1.0}},
        {20, {SignalKind::Sine, 123.456, 0.0, 5.0, 2.0, 0}, RegisterFormat::Float32, WordOrder::ABCD},
        {22, {SignalKind::Sine, 123.456, 0.0, 5.0, 2.0, 0}, RegisterFormat::Float32, WordOrder::CDAB},
        {24, {SignalKind::Sawtooth, 100000.0, 0.0, 8.0, 2.0, 0}, RegisterFormat::Int32, WordOrder::ABCD},
    };
}

void compareBinding(const SignalBinding &actual, const SignalBinding &expected)
{
    QCOMPARE(actual.inputAddress, expected.inputAddress);
    QCOMPARE(static_cast<int>(actual.params.kind), static_cast<int>(expected.params.kind));
    QCOMPARE(actual.params.amplitude, expected.params.amplitude);
    QCOMPARE(actual.params.offset, expected.params.offset);
    QCOMPARE(actual.params.periodS, expected.params.periodS);
    QCOMPARE(actual.params.tauS, expected.params.tauS);
    QCOMPARE(actual.params.sourceAddress, expected.params.sourceAddress);
    QCOMPARE(actual.params.deadTimeS, expected.params.deadTimeS);
    QCOMPARE(static_cast<int>(actual.format), static_cast<int>(expected.format));
    QCOMPARE(static_cast<int>(actual.byteOrder), static_cast<int>(expected.byteOrder));
}

void compareBindings(const QList<SignalBinding> &actual, const QList<SignalBinding> &expected)
{
    QCOMPARE(actual.size(), expected.size());
    for (qsizetype i = 0; i < expected.size(); ++i)
        compareBinding(actual.at(i), expected.at(i));
}

void compareConfigs(const ServerConfig &a, const ServerConfig &b)
{
    QCOMPARE(a.host, b.host);
    QCOMPARE(a.port, b.port);
    QCOMPARE(a.unitId, b.unitId);
    QCOMPARE(a.holdingCount, b.holdingCount);
    QCOMPARE(a.inputCount, b.inputCount);
    QCOMPARE(a.tickMs, b.tickMs);
    QCOMPARE(a.delayMs, b.delayMs);
    QCOMPARE(a.dropPercent, b.dropPercent);
    QCOMPARE(a.verbose, b.verbose);
    compareBindings(a.signalBindings, b.signalBindings);
    QCOMPARE(a.holdingValues.size(), b.holdingValues.size());
    for (qsizetype i = 0; i < a.holdingValues.size(); ++i) {
        const HoldingValue &x = a.holdingValues.at(i);
        const HoldingValue &y = b.holdingValues.at(i);
        QCOMPARE(x.address, y.address);
        QCOMPARE(x.value, y.value);
        QCOMPARE(static_cast<int>(x.format), static_cast<int>(y.format));
        QCOMPARE(static_cast<int>(x.byteOrder), static_cast<int>(y.byteOrder));
    }
}

} // namespace

class TstServerConfig : public QObject
{
    Q_OBJECT
private slots:
    void defaultsMatchSpec();
    void emptyObjectGivesDefaults();
    void fullOverrideOfScalarKeys();
    void signalsArrayReplacesDefaults();
    void signalsEmptyArrayRemovesAll();
    void signalPerKeyDefaults();
    void lagBindingKeys();
    void formatAndByteOrder_data();
    void formatAndByteOrder();
    void signalKindStrings_data();
    void signalKindStrings();
    void acceptsBoundaryValues_data();
    void acceptsBoundaryValues();
    void rejects_data();
    void rejects();
    void loadMissingFileFails();
    void loadTemporaryFileWorks();
    void holdingKeysAndDefaults();
    void holdingFormats_data();
    void holdingFormats();
    void holdingBoundaryValues_data();
    void holdingBoundaryValues();
    void holdingRejects_data();
    void holdingRejects();
    void defaultHoldingDroppedWhenItDoesNotFit();
    void defaultHoldingEncoding();
    void unsignedEncoding();
    void strict32BitKey();
    void bitDefaults();
    void bitKeys();
    void bitCountsShrinkDefaultSignals();
    void bitRejects_data();
    void bitRejects();
    void profileKeys();
    void profileRejects_data();
    void profileRejects();
    void defaultsMakeWayForHoles();
    void shippedProfiles_data();
    void shippedProfiles();
};

void TstServerConfig::defaultsMatchSpec()
{
    const ServerConfig cfg = ServerConfig::defaults();
    QCOMPARE(cfg.host, QStringLiteral("127.0.0.1"));
    QCOMPARE(cfg.port, quint16(1502));
    QCOMPARE(cfg.unitId, 1);
    QCOMPARE(cfg.holdingCount, 200);
    QCOMPARE(cfg.inputCount, 64);
    QCOMPARE(cfg.tickMs, 50);
    QCOMPARE(cfg.delayMs, 0);
    QCOMPARE(cfg.dropPercent, 0.0);
    QVERIFY(!cfg.verbose);
    compareBindings(cfg.signalBindings, defaultBindings());
    QCOMPARE(cfg.signalBindings.size(), 10);

    const SignalBinding &lag = cfg.signalBindings.at(6);
    QCOMPARE(lag.inputAddress, quint16(10));
    QCOMPARE(lag.params.sourceAddress, quint16(100));
    QCOMPARE(lag.params.tauS, 2.0);
    QCOMPARE(lag.params.deadTimeS, 1.0);
    QCOMPARE(static_cast<int>(lag.format), static_cast<int>(RegisterFormat::Int16));

    // The 32-bit defaults: IR20-21 float32 ABCD, IR22-23 float32 CDAB, IR24-25 int32 ABCD.
    const SignalBinding &ir20 = cfg.signalBindings.at(7);
    QCOMPARE(ir20.inputAddress, quint16(20));
    QCOMPARE(static_cast<int>(ir20.format), static_cast<int>(RegisterFormat::Float32));
    QCOMPARE(static_cast<int>(ir20.byteOrder), static_cast<int>(WordOrder::ABCD));
    const SignalBinding &ir22 = cfg.signalBindings.at(8);
    QCOMPARE(ir22.inputAddress, quint16(22));
    QCOMPARE(static_cast<int>(ir22.format), static_cast<int>(RegisterFormat::Float32));
    QCOMPARE(static_cast<int>(ir22.byteOrder), static_cast<int>(WordOrder::CDAB));
    const SignalBinding &ir24 = cfg.signalBindings.at(9);
    QCOMPARE(ir24.inputAddress, quint16(24));
    QCOMPARE(static_cast<int>(ir24.format), static_cast<int>(RegisterFormat::Int32));
    QCOMPARE(static_cast<int>(ir24.byteOrder), static_cast<int>(WordOrder::ABCD));

    // The CM50-like default holding values: HR110-111 float32 CDAB 52.3, HR120-121 int32 ABCD 100.
    QCOMPARE(cfg.holdingValues.size(), 2);
    const HoldingValue &setpoint = cfg.holdingValues.at(0);
    QCOMPARE(setpoint.address, quint16(110));
    QCOMPARE(setpoint.value, 52.3);
    QCOMPARE(static_cast<int>(setpoint.format), static_cast<int>(RegisterFormat::Float32));
    QCOMPARE(static_cast<int>(setpoint.byteOrder), static_cast<int>(WordOrder::CDAB));
    const HoldingValue &int32Value = cfg.holdingValues.at(1);
    QCOMPARE(int32Value.address, quint16(120));
    QCOMPARE(int32Value.value, 100.0);
    QCOMPARE(static_cast<int>(int32Value.format), static_cast<int>(RegisterFormat::Int32));
    QCOMPARE(static_cast<int>(int32Value.byteOrder), static_cast<int>(WordOrder::ABCD));
}

void TstServerConfig::emptyObjectGivesDefaults()
{
    QString error;
    const auto cfg = parseServerConfig("{}", &error);
    QVERIFY2(cfg.has_value(), qPrintable(error));
    compareConfigs(*cfg, ServerConfig::defaults());
}

void TstServerConfig::fullOverrideOfScalarKeys()
{
    const QByteArray json = R"JSON({
        "host": "127.0.0.1", "port": 2502, "unitId": 7,
        "holdingCount": 150, "inputCount": 32, "tickMs": 20,
        "delayMs": 15, "dropPercent": 2.5, "verbose": true
    })JSON";
    QString error;
    const auto cfg = parseServerConfig(json, &error);
    QVERIFY2(cfg.has_value(), qPrintable(error));
    QCOMPARE(cfg->host, QStringLiteral("127.0.0.1"));
    QCOMPARE(cfg->port, quint16(2502));
    QCOMPARE(cfg->unitId, 7);
    QCOMPARE(cfg->holdingCount, 150);
    QCOMPARE(cfg->inputCount, 32);
    QCOMPARE(cfg->tickMs, 20);
    QCOMPARE(cfg->delayMs, 15);
    QCOMPARE(cfg->dropPercent, 2.5);
    QVERIFY(cfg->verbose);
    // No "signals" key, so the default bindings stay.
    compareBindings(cfg->signalBindings, defaultBindings());
}

void TstServerConfig::signalsArrayReplacesDefaults()
{
    const QByteArray json = R"JSON({"signals":[
        {"input":3,"kind":"square","amplitude":500,"offset":10,"periodS":2}
    ]})JSON";
    QString error;
    const auto cfg = parseServerConfig(json, &error);
    QVERIFY2(cfg.has_value(), qPrintable(error));
    compareBindings(cfg->signalBindings,
                    {{3, {SignalKind::Square, 500.0, 10.0, 2.0, 2.0, 0}}});
}

void TstServerConfig::signalsEmptyArrayRemovesAll()
{
    QString error;
    const auto cfg = parseServerConfig(R"JSON({"signals":[]})JSON", &error);
    QVERIFY2(cfg.has_value(), qPrintable(error));
    QVERIFY(cfg->signalBindings.isEmpty());
}

void TstServerConfig::signalPerKeyDefaults()
{
    QString error;
    const auto cfg = parseServerConfig(R"JSON({"signals":[{"kind":"noise"}]})JSON", &error);
    QVERIFY2(cfg.has_value(), qPrintable(error));
    compareBindings(cfg->signalBindings,
                    {{0, {SignalKind::Noise, 1000.0, 0.0, 5.0, 2.0, 0}}});
}

void TstServerConfig::lagBindingKeys()
{
    QString error;
    const auto cfg = parseServerConfig(
        R"JSON({"signals":[{"input":12,"kind":"lag","source":42,"tauS":3.5,"deadTimeS":2.5,"offset":7}]})JSON", &error);
    QVERIFY2(cfg.has_value(), qPrintable(error));
    compareBindings(cfg->signalBindings,
                    {{12, {SignalKind::Lag, 1000.0, 7.0, 5.0, 3.5, 42, 2.5}}});
}

void TstServerConfig::formatAndByteOrder_data()
{
    QTest::addColumn<QByteArray>("json");
    QTest::addColumn<int>("format");
    QTest::addColumn<int>("order");
    const int int16 = static_cast<int>(RegisterFormat::Int16);
    const int int32 = static_cast<int>(RegisterFormat::Int32);
    const int float32 = static_cast<int>(RegisterFormat::Float32);
    const int abcd = static_cast<int>(WordOrder::ABCD);
    const int cdab = static_cast<int>(WordOrder::CDAB);
    const int badc = static_cast<int>(WordOrder::BADC);
    const int dcba = static_cast<int>(WordOrder::DCBA);
    QTest::newRow("defaults") << QByteArray(R"({"signals":[{"input":4,"kind":"sine"}]})") << int16 << abcd;
    QTest::newRow("int16 CDAB") << QByteArray(R"({"signals":[{"input":4,"kind":"sine","format":"int16","byteOrder":"CDAB"}]})")
                                << int16 << cdab;
    QTest::newRow("int32 BADC") << QByteArray(R"({"signals":[{"input":4,"kind":"sine","format":"int32","byteOrder":"BADC"}]})")
                                << int32 << badc;
    QTest::newRow("float32 DCBA") << QByteArray(R"({"signals":[{"input":4,"kind":"sine","format":"float32","byteOrder":"DCBA"}]})")
                                  << float32 << dcba;
    QTest::newRow("float32 default order") << QByteArray(R"({"signals":[{"input":4,"kind":"sine","format":"float32"}]})")
                                           << float32 << abcd;
    QTest::newRow("byteOrder without format") << QByteArray(R"({"signals":[{"input":4,"kind":"counter","byteOrder":"DCBA"}]})")
                                              << int16 << dcba;
}

void TstServerConfig::formatAndByteOrder()
{
    QFETCH(QByteArray, json);
    QFETCH(int, format);
    QFETCH(int, order);
    QString error;
    const auto cfg = parseServerConfig(json, &error);
    QVERIFY2(cfg.has_value(), qPrintable(error));
    QCOMPARE(cfg->signalBindings.size(), 1);
    QCOMPARE(static_cast<int>(cfg->signalBindings.at(0).format), format);
    QCOMPARE(static_cast<int>(cfg->signalBindings.at(0).byteOrder), order);
}

void TstServerConfig::signalKindStrings_data()
{
    QTest::addColumn<QString>("kindName");
    QTest::addColumn<int>("expected");
    QTest::newRow("constant") << QStringLiteral("constant") << static_cast<int>(SignalKind::Constant);
    QTest::newRow("sine") << QStringLiteral("sine") << static_cast<int>(SignalKind::Sine);
    QTest::newRow("triangle") << QStringLiteral("triangle") << static_cast<int>(SignalKind::Triangle);
    QTest::newRow("sawtooth") << QStringLiteral("sawtooth") << static_cast<int>(SignalKind::Sawtooth);
    QTest::newRow("square") << QStringLiteral("square") << static_cast<int>(SignalKind::Square);
    QTest::newRow("counter") << QStringLiteral("counter") << static_cast<int>(SignalKind::Counter);
    QTest::newRow("noise") << QStringLiteral("noise") << static_cast<int>(SignalKind::Noise);
    QTest::newRow("lag") << QStringLiteral("lag") << static_cast<int>(SignalKind::Lag);
}

void TstServerConfig::signalKindStrings()
{
    QFETCH(QString, kindName);
    QFETCH(int, expected);

    const QByteArray json = QStringLiteral(R"JSON({"signals":[{"input":0,"kind":"%1"}]})JSON")
                                .arg(kindName)
                                .toUtf8();
    QString error;
    const auto cfg = parseServerConfig(json, &error);
    QVERIFY2(cfg.has_value(), qPrintable(error));
    QCOMPARE(cfg->signalBindings.size(), 1);
    QCOMPARE(static_cast<int>(cfg->signalBindings.at(0).params.kind), expected);
}

void TstServerConfig::acceptsBoundaryValues_data()
{
    QTest::addColumn<QByteArray>("json");
    QTest::newRow("port 65535") << QByteArray(R"({"port":65535})");
    QTest::newRow("counts at 65536") << QByteArray(R"({"holdingCount":65536,"inputCount":65536})");
    QTest::newRow("counts at 1") << QByteArray(R"({"holdingCount":1,"inputCount":1,"signals":[]})");
    QTest::newRow("dropPercent 100") << QByteArray(R"({"dropPercent":100})");
    QTest::newRow("tickMs 1") << QByteArray(R"({"tickMs":1})");
    QTest::newRow("unitId 0") << QByteArray(R"({"unitId":0})");
    QTest::newRow("unitId 247") << QByteArray(R"({"unitId":247})");
    QTest::newRow("input at inputCount-1")
        << QByteArray(R"({"inputCount":8,"signals":[{"input":7,"kind":"counter"}]})");
    QTest::newRow("lag source at holdingCount-1")
        << QByteArray(R"({"holdingCount":51,"signals":[{"input":10,"kind":"lag","source":50}]})");
    QTest::newRow("deadTimeS 0")
        << QByteArray(R"({"signals":[{"input":10,"kind":"lag","source":1,"deadTimeS":0}]})");
    QTest::newRow("deadTimeS 60")
        << QByteArray(R"({"signals":[{"input":10,"kind":"lag","source":1,"deadTimeS":60}]})");
    QTest::newRow("small period") << QByteArray(R"({"signals":[{"kind":"sine","periodS":0.001}]})");
    QTest::newRow("float32 ending at inputCount-1")
        << QByteArray(R"({"inputCount":8,"signals":[{"input":6,"kind":"sine","format":"float32"}]})");
    QTest::newRow("int32 ending at inputCount-1")
        << QByteArray(R"({"inputCount":8,"signals":[{"input":6,"kind":"counter","format":"int32","byteOrder":"DCBA"}]})");
}

void TstServerConfig::acceptsBoundaryValues()
{
    QFETCH(QByteArray, json);
    QString error;
    const auto cfg = parseServerConfig(json, &error);
    QVERIFY2(cfg.has_value(), qPrintable(error));
}

void TstServerConfig::rejects_data()
{
    QTest::addColumn<QByteArray>("json");
    QTest::addColumn<QString>("key");
    QTest::newRow("invalid JSON") << QByteArray("{") << QStringLiteral("Invalid JSON");
    QTest::newRow("unknown format") << QByteArray(R"({"signals":[{"kind":"sine","format":"int64"}]})")
                                    << QStringLiteral("format");
    QTest::newRow("format is case-sensitive") << QByteArray(R"({"signals":[{"kind":"sine","format":"Float32"}]})")
                                              << QStringLiteral("format");
    QTest::newRow("format not a string") << QByteArray(R"({"signals":[{"kind":"sine","format":32}]})")
                                         << QStringLiteral("format");
    QTest::newRow("unknown byteOrder") << QByteArray(R"({"signals":[{"kind":"sine","format":"int32","byteOrder":"ABC"}]})")
                                       << QStringLiteral("byteOrder");
    QTest::newRow("byteOrder is case-sensitive") << QByteArray(R"({"signals":[{"kind":"sine","byteOrder":"abcd"}]})")
                                                 << QStringLiteral("byteOrder");
    QTest::newRow("float32 at inputCount-1")
        << QByteArray(R"({"inputCount":8,"signals":[{"input":7,"kind":"sine","format":"float32"}]})")
        << QStringLiteral("signals[0].input");
    QTest::newRow("int32 at inputCount-1")
        << QByteArray(R"({"inputCount":8,"signals":[{"input":7,"kind":"counter","format":"int32","byteOrder":"CDAB"}]})")
        << QStringLiteral("signals[0].input");
    QTest::newRow("float32 past 65535")
        << QByteArray(R"({"signals":[{"input":65535,"kind":"sine","format":"float32"}]})")
        << QStringLiteral("signals[0].input");
    QTest::newRow("top-level array") << QByteArray("[]") << QStringLiteral("object");
    QTest::newRow("port as string") << QByteArray(R"({"port":"1502"})") << QStringLiteral("port");
    QTest::newRow("port 0") << QByteArray(R"({"port":0})") << QStringLiteral("port");
    QTest::newRow("port 65536") << QByteArray(R"({"port":65536})") << QStringLiteral("port");
    QTest::newRow("port fractional") << QByteArray(R"({"port":1.5})") << QStringLiteral("port");
    QTest::newRow("holdingCount 0") << QByteArray(R"({"holdingCount":0})") << QStringLiteral("holdingCount");
    QTest::newRow("inputCount 65537") << QByteArray(R"({"inputCount":65537})") << QStringLiteral("inputCount");
    QTest::newRow("unitId 248") << QByteArray(R"({"unitId":248})") << QStringLiteral("unitId");
    QTest::newRow("unitId 255") << QByteArray(R"({"unitId":255})") << QStringLiteral("unitId");
    QTest::newRow("unitId -1") << QByteArray(R"({"unitId":-1})") << QStringLiteral("unitId");
    QTest::newRow("tickMs 0") << QByteArray(R"({"tickMs":0})") << QStringLiteral("tickMs");
    QTest::newRow("delayMs negative") << QByteArray(R"({"delayMs":-1})") << QStringLiteral("delayMs");
    QTest::newRow("dropPercent 150") << QByteArray(R"({"dropPercent":150})") << QStringLiteral("dropPercent");
    QTest::newRow("dropPercent -1") << QByteArray(R"({"dropPercent":-1})") << QStringLiteral("dropPercent");
    QTest::newRow("verbose as string") << QByteArray(R"({"verbose":"yes"})") << QStringLiteral("verbose");
    QTest::newRow("empty host") << QByteArray(R"({"host":""})") << QStringLiteral("host");
    QTest::newRow("signals not an array") << QByteArray(R"({"signals":{}})") << QStringLiteral("signals");
    QTest::newRow("signal not an object") << QByteArray(R"({"signals":[5]})") << QStringLiteral("signals[0]");
    QTest::newRow("unknown kind") << QByteArray(R"({"signals":[{"kind":"wobble"}]})") << QStringLiteral("kind");
    QTest::newRow("kind is case-sensitive") << QByteArray(R"({"signals":[{"kind":"Sine"}]})") << QStringLiteral("kind");
    QTest::newRow("kind not a string") << QByteArray(R"({"signals":[{"kind":1}]})") << QStringLiteral("kind");
    QTest::newRow("negative input") << QByteArray(R"({"signals":[{"input":-1,"kind":"sine"}]})")
                                    << QStringLiteral("signals[0].input");
    QTest::newRow("input >= inputCount")
        << QByteArray(R"({"inputCount":8,"signals":[{"input":8,"kind":"counter"}]})")
        << QStringLiteral("signals[0].input");
    QTest::newRow("lag source >= holdingCount")
        << QByteArray(R"({"holdingCount":50,"signals":[{"input":10,"kind":"lag","source":50}]})")
        << QStringLiteral("signals[0].source");
    QTest::newRow("periodS 0") << QByteArray(R"({"signals":[{"kind":"sine","periodS":0}]})")
                               << QStringLiteral("signals[0].periodS");
    QTest::newRow("periodS as string") << QByteArray(R"({"signals":[{"kind":"sine","periodS":"5"}]})")
                                       << QStringLiteral("periodS");
    QTest::newRow("tauS -1") << QByteArray(R"({"signals":[{"kind":"lag","source":1,"tauS":-1}]})")
                             << QStringLiteral("signals[0].tauS");
    QTest::newRow("deadTimeS -1") << QByteArray(R"({"signals":[{"kind":"lag","source":1,"deadTimeS":-1}]})")
                                  << QStringLiteral("signals[0].deadTimeS");
    QTest::newRow("deadTimeS 61") << QByteArray(R"({"signals":[{"kind":"lag","source":1,"deadTimeS":61}]})")
                                  << QStringLiteral("signals[0].deadTimeS");
    QTest::newRow("deadTimeS as string")
        << QByteArray(R"({"signals":[{"kind":"lag","source":1,"deadTimeS":"1"}]})")
        << QStringLiteral("signals[0].deadTimeS");
}

void TstServerConfig::rejects()
{
    QFETCH(QByteArray, json);
    QFETCH(QString, key);
    QString error;
    const auto cfg = parseServerConfig(json, &error);
    QVERIFY(!cfg.has_value());
    QVERIFY2(error.contains(key), qPrintable(error));
}

void TstServerConfig::loadMissingFileFails()
{
    QString error;
    const auto cfg = loadServerConfig(QStringLiteral("no-such-dir/missing-server.json"), &error);
    QVERIFY(!cfg.has_value());
    QVERIFY(!error.isEmpty());
}

void TstServerConfig::loadTemporaryFileWorks()
{
    QTemporaryFile file;
    QVERIFY(file.open());
    QVERIFY(file.write(R"({"port":2000,"holdingCount":120})") > 0);
    file.flush();
    file.close();

    QString error;
    const auto cfg = loadServerConfig(file.fileName(), &error);
    QVERIFY2(cfg.has_value(), qPrintable(error));
    QCOMPARE(cfg->port, quint16(2000));
    QCOMPARE(cfg->holdingCount, 120);
}

void TstServerConfig::holdingKeysAndDefaults()
{
    QString error;
    const auto cfg = parseServerConfig(R"JSON({"holding":[{"address":5,"value":7}]})JSON", &error);
    QVERIFY2(cfg.has_value(), qPrintable(error));
    // "holding" replaces the default initial values; format and byteOrder default to int16 ABCD.
    QCOMPARE(cfg->holdingValues.size(), 1);
    const HoldingValue &entry = cfg->holdingValues.at(0);
    QCOMPARE(entry.address, quint16(5));
    QCOMPARE(entry.value, 7.0);
    QCOMPARE(static_cast<int>(entry.format), static_cast<int>(RegisterFormat::Int16));
    QCOMPARE(static_cast<int>(entry.byteOrder), static_cast<int>(WordOrder::ABCD));

    const auto empty = parseServerConfig(R"JSON({"holding":[]})JSON", &error);
    QVERIFY2(empty.has_value(), qPrintable(error));
    QVERIFY(empty->holdingValues.isEmpty());
}

void TstServerConfig::holdingFormats_data()
{
    QTest::addColumn<QByteArray>("json");
    QTest::addColumn<int>("format");
    QTest::addColumn<int>("order");
    QTest::addColumn<double>("value");
    const int int16 = static_cast<int>(RegisterFormat::Int16);
    const int uint16 = static_cast<int>(RegisterFormat::UInt16);
    const int int32 = static_cast<int>(RegisterFormat::Int32);
    const int uint32 = static_cast<int>(RegisterFormat::UInt32);
    const int float32 = static_cast<int>(RegisterFormat::Float32);
    const int abcd = static_cast<int>(WordOrder::ABCD);
    const int cdab = static_cast<int>(WordOrder::CDAB);
    const int badc = static_cast<int>(WordOrder::BADC);
    const int dcba = static_cast<int>(WordOrder::DCBA);
    QTest::newRow("int16 negative") << QByteArray(R"({"holding":[{"address":0,"value":-5}]})") << int16 << abcd << -5.0;
    QTest::newRow("uint16 max") << QByteArray(R"({"holding":[{"address":0,"value":65535,"format":"uint16"}]})")
                                << uint16 << abcd << 65535.0;
    QTest::newRow("int32 CDAB") << QByteArray(R"({"holding":[{"address":0,"value":-100,"format":"int32","byteOrder":"CDAB"}]})")
                                << int32 << cdab << -100.0;
    QTest::newRow("uint32 BADC") << QByteArray(R"({"holding":[{"address":0,"value":3000000000,"format":"uint32","byteOrder":"BADC"}]})")
                                 << uint32 << badc << 3000000000.0;
    QTest::newRow("float32 DCBA") << QByteArray(R"({"holding":[{"address":0,"value":52.3,"format":"float32","byteOrder":"DCBA"}]})")
                                  << float32 << dcba << 52.3;
    QTest::newRow("16-bit ignores byteOrder") << QByteArray(R"({"holding":[{"address":0,"value":1,"byteOrder":"DCBA"}]})")
                                              << int16 << dcba << 1.0;
}

void TstServerConfig::holdingFormats()
{
    QFETCH(QByteArray, json);
    QFETCH(int, format);
    QFETCH(int, order);
    QFETCH(double, value);
    QString error;
    const auto cfg = parseServerConfig(json, &error);
    QVERIFY2(cfg.has_value(), qPrintable(error));
    QCOMPARE(cfg->holdingValues.size(), 1);
    QCOMPARE(static_cast<int>(cfg->holdingValues.at(0).format), format);
    QCOMPARE(static_cast<int>(cfg->holdingValues.at(0).byteOrder), order);
    QCOMPARE(cfg->holdingValues.at(0).value, value);
}

void TstServerConfig::holdingBoundaryValues_data()
{
    QTest::addColumn<QByteArray>("json");
    QTest::newRow("int16 min") << QByteArray(R"({"holding":[{"address":0,"value":-32768}]})");
    QTest::newRow("int16 max") << QByteArray(R"({"holding":[{"address":0,"value":32767}]})");
    QTest::newRow("uint16 max")
        << QByteArray(R"({"holdingCount":65536,"holding":[{"address":65535,"value":65535,"format":"uint16"}]})");
    QTest::newRow("int32 min") << QByteArray(R"({"holding":[{"address":0,"value":-2147483648,"format":"int32"}]})");
    QTest::newRow("uint32 max") << QByteArray(R"({"holding":[{"address":0,"value":4294967295,"format":"uint32"}]})");
    QTest::newRow("float32 max") << QByteArray(R"({"holding":[{"address":0,"value":3.4028234663852886e38,"format":"float32"}]})");
    QTest::newRow("32-bit ending at holdingCount-1")
        << QByteArray(R"({"holdingCount":3,"signals":[],"holding":[{"address":1,"value":1,"format":"int32"}]})");
    QTest::newRow("adjacent 32-bit entries")
        << QByteArray(R"({"holding":[{"address":0,"value":1,"format":"int32"},{"address":2,"value":2}]})");
}

void TstServerConfig::holdingBoundaryValues()
{
    QFETCH(QByteArray, json);
    QString error;
    const auto cfg = parseServerConfig(json, &error);
    QVERIFY2(cfg.has_value(), qPrintable(error));
}

void TstServerConfig::holdingRejects_data()
{
    QTest::addColumn<QByteArray>("json");
    QTest::addColumn<QString>("key");
    QTest::newRow("holding not an array") << QByteArray(R"({"holding":{}})") << QStringLiteral("holding");
    QTest::newRow("entry not an object") << QByteArray(R"({"holding":[5]})") << QStringLiteral("holding[0]");
    QTest::newRow("address missing") << QByteArray(R"({"holding":[{"value":1}]})") << QStringLiteral("holding[0].address");
    QTest::newRow("value missing") << QByteArray(R"({"holding":[{"address":1}]})") << QStringLiteral("holding[0].value");
    QTest::newRow("address fractional") << QByteArray(R"({"holding":[{"address":1.5,"value":1}]})")
                                        << QStringLiteral("holding[0].address");
    QTest::newRow("address negative") << QByteArray(R"({"holding":[{"address":-1,"value":1}]})")
                                      << QStringLiteral("holding[0].address");
    QTest::newRow("address past holdingCount") << QByteArray(R"({"holding":[{"address":200,"value":1}]})")
                                               << QStringLiteral("holding[0].address");
    QTest::newRow("32-bit past holdingCount")
        << QByteArray(R"({"holding":[{"address":199,"value":1,"format":"int32"}]})") << QStringLiteral("holding[0].address");
    QTest::newRow("value as string") << QByteArray(R"({"holding":[{"address":1,"value":"1"}]})")
                                     << QStringLiteral("holding[0].value");
    QTest::newRow("value null") << QByteArray(R"({"holding":[{"address":1,"value":null}]})")
                                << QStringLiteral("holding[0].value");
    QTest::newRow("int16 too large") << QByteArray(R"({"holding":[{"address":1,"value":32768}]})")
                                     << QStringLiteral("holding[0].value");
    QTest::newRow("uint16 negative") << QByteArray(R"({"holding":[{"address":1,"value":-1,"format":"uint16"}]})")
                                     << QStringLiteral("holding[0].value");
    QTest::newRow("int16 fraction") << QByteArray(R"({"holding":[{"address":1,"value":1.5}]})")
                                    << QStringLiteral("holding[0].value");
    QTest::newRow("int32 too large") << QByteArray(R"({"holding":[{"address":1,"value":2147483648,"format":"int32"}]})")
                                     << QStringLiteral("holding[0].value");
    QTest::newRow("uint32 too large") << QByteArray(R"({"holding":[{"address":1,"value":4294967296,"format":"uint32"}]})")
                                      << QStringLiteral("holding[0].value");
    QTest::newRow("int32 fraction") << QByteArray(R"({"holding":[{"address":1,"value":1.5,"format":"int32"}]})")
                                    << QStringLiteral("holding[0].value");
    QTest::newRow("float32 too large") << QByteArray(R"({"holding":[{"address":1,"value":1e39,"format":"float32"}]})")
                                       << QStringLiteral("holding[0].value");
    QTest::newRow("unknown format") << QByteArray(R"({"holding":[{"address":1,"value":1,"format":"int64"}]})")
                                    << QStringLiteral("holding[0].format");
    QTest::newRow("format is case-sensitive") << QByteArray(R"({"holding":[{"address":1,"value":1,"format":"Int16"}]})")
                                              << QStringLiteral("holding[0].format");
    QTest::newRow("unsigned format not accepted for signals")
        << QByteArray(R"({"signals":[{"kind":"sine","format":"uint16"}]})") << QStringLiteral("format");
    QTest::newRow("unknown byteOrder") << QByteArray(R"({"holding":[{"address":1,"value":1,"format":"int32","byteOrder":"ABC"}]})")
                                       << QStringLiteral("holding[0].byteOrder");
    QTest::newRow("unknown key") << QByteArray(R"({"holding":[{"address":1,"value":1,"kind":"sine"}]})")
                                 << QStringLiteral("holding[0].kind");
    QTest::newRow("32-bit overlaps next entry")
        << QByteArray(R"({"holding":[{"address":5,"value":1,"format":"int32"},{"address":6,"value":2}]})")
        << QStringLiteral("overlaps");
    QTest::newRow("same address twice") << QByteArray(R"({"holding":[{"address":5,"value":1},{"address":5,"value":2}]})")
                                        << QStringLiteral("overlaps");
    QTest::newRow("explicit entry does not fit holdingCount")
        << QByteArray(R"({"holdingCount":100,"signals":[],"holding":[{"address":110,"value":1}]})")
        << QStringLiteral("holding[0].address");
}

void TstServerConfig::holdingRejects()
{
    QFETCH(QByteArray, json);
    QFETCH(QString, key);
    QString error;
    const auto cfg = parseServerConfig(json, &error);
    QVERIFY(!cfg.has_value());
    QVERIFY2(error.contains(key), qPrintable(error));
}

void TstServerConfig::defaultHoldingDroppedWhenItDoesNotFit()
{
    // Without a "holding" key, default initial values that do not fit below holdingCount are
    // dropped, so files written before the key existed still load.
    QString error;
    auto cfg = parseServerConfig(R"JSON({"holdingCount":101})JSON", &error);
    QVERIFY2(cfg.has_value(), qPrintable(error));
    QVERIFY(cfg->holdingValues.isEmpty());

    cfg = parseServerConfig(R"JSON({"holdingCount":112})JSON", &error);
    QVERIFY2(cfg.has_value(), qPrintable(error));
    QCOMPARE(cfg->holdingValues.size(), 1);
    QCOMPARE(cfg->holdingValues.at(0).address, quint16(110));

    cfg = parseServerConfig(R"JSON({"holdingCount":122})JSON", &error);
    QVERIFY2(cfg.has_value(), qPrintable(error));
    QCOMPARE(cfg->holdingValues.size(), 2);
}

void TstServerConfig::defaultHoldingEncoding()
{
    // ServerLoop::start writes each entry with encodeRegisters(); check the default entries.
    const ServerConfig cfg = ServerConfig::defaults();
    QCOMPARE(cfg.holdingValues.size(), 2);
    quint16 regs[2] = {0, 0};
    const HoldingValue &setpoint = cfg.holdingValues.at(0);
    encodeRegisters(setpoint.value, setpoint.format, setpoint.byteOrder, regs);
    QCOMPARE(regs[0], quint16(0x3333)); // HR110
    QCOMPARE(regs[1], quint16(0x4251)); // HR111
    const HoldingValue &int32Value = cfg.holdingValues.at(1);
    encodeRegisters(int32Value.value, int32Value.format, int32Value.byteOrder, regs);
    QCOMPARE(regs[0], quint16(0x0000)); // HR120
    QCOMPARE(regs[1], quint16(0x0064)); // HR121
}

void TstServerConfig::unsignedEncoding()
{
    quint16 regs[2] = {0, 0};
    encodeRegisters(65535.0, RegisterFormat::UInt16, WordOrder::ABCD, regs);
    QCOMPARE(regs[0], quint16(0xFFFF));
    encodeRegisters(70000.0, RegisterFormat::UInt16, WordOrder::ABCD, regs);
    QCOMPARE(regs[0], quint16(0xFFFF));
    encodeRegisters(-5.0, RegisterFormat::UInt16, WordOrder::ABCD, regs);
    QCOMPARE(regs[0], quint16(0));
    encodeRegisters(305419896.0, RegisterFormat::UInt32, WordOrder::ABCD, regs);
    QCOMPARE(regs[0], quint16(0x1234));
    QCOMPARE(regs[1], quint16(0x5678));
    encodeRegisters(4294967296.0, RegisterFormat::UInt32, WordOrder::ABCD, regs);
    QCOMPARE(regs[0], quint16(0xFFFF));
    QCOMPARE(regs[1], quint16(0xFFFF));
    encodeRegisters(-1.0, RegisterFormat::UInt32, WordOrder::CDAB, regs);
    QCOMPARE(regs[0], quint16(0));
    QCOMPARE(regs[1], quint16(0));
}

void TstServerConfig::strict32BitKey()
{
    QVERIFY(!ServerConfig::defaults().strict32Bit);
    QString error;
    const auto empty = parseServerConfig("{}", &error);
    QVERIFY2(empty.has_value(), qPrintable(error));
    QVERIFY(!empty->strict32Bit);

    const auto on = parseServerConfig(R"JSON({"strict32Bit": true})JSON", &error);
    QVERIFY2(on.has_value(), qPrintable(error));
    QVERIFY(on->strict32Bit);

    const auto off = parseServerConfig(R"JSON({"strict32Bit": false})JSON", &error);
    QVERIFY2(off.has_value(), qPrintable(error));
    QVERIFY(!off->strict32Bit);

    for (const char *json : {R"JSON({"strict32Bit": 1})JSON", R"JSON({"strict32Bit": "true"})JSON"}) {
        const auto bad = parseServerConfig(json, &error);
        QVERIFY(!bad.has_value());
        QVERIFY2(error.contains(QStringLiteral("strict32Bit")), qPrintable(error));
        QVERIFY2(error.contains(QStringLiteral("must be true or false")), qPrintable(error));
    }
}

void TstServerConfig::bitDefaults()
{
    const ServerConfig cfg = ServerConfig::defaults();
    QCOMPARE(cfg.coilCount, 16);
    QCOMPARE(cfg.discreteCount, 16);
    QVERIFY(cfg.coilsOn.isEmpty());
    QCOMPARE(cfg.bitBindings.size(), 3);
    QCOMPARE(cfg.bitBindings.at(0).discreteAddress, quint16(0));
    QCOMPARE(int(cfg.bitBindings.at(0).kind), int(BitBinding::Kind::Square));
    QCOMPARE(cfg.bitBindings.at(0).periodS, 4.0);
    QCOMPARE(cfg.bitBindings.at(1).discreteAddress, quint16(1));
    QCOMPARE(int(cfg.bitBindings.at(1).kind), int(BitBinding::Kind::Echo));
    QCOMPARE(cfg.bitBindings.at(1).coil, quint16(0));
    QCOMPARE(cfg.bitBindings.at(2).discreteAddress, quint16(2));
    QCOMPARE(int(cfg.bitBindings.at(2).kind), int(BitBinding::Kind::Echo));
    QCOMPARE(cfg.bitBindings.at(2).coil, quint16(1));

    QString error;
    const auto parsed = parseServerConfig("{}", &error);
    QVERIFY2(parsed.has_value(), qPrintable(error));
    QCOMPARE(parsed->coilCount, 16);
    QCOMPARE(parsed->bitBindings.size(), 3);
}

void TstServerConfig::bitKeys()
{
    QString error;
    const auto cfg = parseServerConfig(R"JSON({
        "coilCount": 40, "discreteCount": 8,
        "coils": [ {"address": 3, "value": true}, {"address": 5, "value": false}, {"address": 39, "value": true} ],
        "bitSignals": [ {"discrete": 0, "kind": "square", "periodS": 2.5},
                        {"discrete": 7, "kind": "echo", "coil": 39},
                        {"discrete": 4} ]
    })JSON", &error);
    QVERIFY2(cfg.has_value(), qPrintable(error));
    QCOMPARE(cfg->coilCount, 40);
    QCOMPARE(cfg->discreteCount, 8);
    QCOMPARE(cfg->coilsOn, (QList<quint16>{3, 39}));
    QCOMPARE(cfg->bitBindings.size(), 3);
    QCOMPARE(int(cfg->bitBindings.at(0).kind), int(BitBinding::Kind::Square));
    QCOMPARE(cfg->bitBindings.at(0).periodS, 2.5);
    QCOMPARE(int(cfg->bitBindings.at(1).kind), int(BitBinding::Kind::Echo));
    QCOMPARE(cfg->bitBindings.at(1).discreteAddress, quint16(7));
    QCOMPARE(cfg->bitBindings.at(1).coil, quint16(39));
    QCOMPARE(int(cfg->bitBindings.at(2).kind), int(BitBinding::Kind::Square)); // default kind
    QCOMPARE(cfg->bitBindings.at(2).periodS, 4.0);

    // Present arrays replace the defaults, also when empty.
    const auto none = parseServerConfig(R"JSON({"coils": [], "bitSignals": []})JSON", &error);
    QVERIFY2(none.has_value(), qPrintable(error));
    QVERIFY(none->coilsOn.isEmpty());
    QVERIFY(none->bitBindings.isEmpty());

    // Boundary: the largest counts.
    QVERIFY(parseServerConfig(R"JSON({"coilCount": 65536, "discreteCount": 65536,
        "coils": [ {"address": 65535, "value": true} ]})JSON", &error).has_value());
}

void TstServerConfig::bitCountsShrinkDefaultSignals()
{
    // Without "bitSignals", default bindings that do not fit the counts are dropped.
    QString error;
    auto cfg = parseServerConfig(R"JSON({"coilCount": 1})JSON", &error);
    QVERIFY2(cfg.has_value(), qPrintable(error));
    QCOMPARE(cfg->bitBindings.size(), 2); // DI2 echoes coil 1
    cfg = parseServerConfig(R"JSON({"discreteCount": 1})JSON", &error);
    QVERIFY2(cfg.has_value(), qPrintable(error));
    QCOMPARE(cfg->bitBindings.size(), 1);
    QCOMPARE(cfg->bitBindings.at(0).discreteAddress, quint16(0));
}

void TstServerConfig::bitRejects_data()
{
    QTest::addColumn<QByteArray>("json");
    QTest::addColumn<QString>("key");
    QTest::newRow("coilCount zero") << QByteArray(R"({"coilCount":0})") << QStringLiteral("coilCount");
    QTest::newRow("coilCount too large") << QByteArray(R"({"coilCount":65537})") << QStringLiteral("coilCount");
    QTest::newRow("discreteCount zero") << QByteArray(R"({"discreteCount":0})") << QStringLiteral("discreteCount");
    QTest::newRow("discreteCount fractional") << QByteArray(R"({"discreteCount":1.5})") << QStringLiteral("discreteCount");
    QTest::newRow("coils not an array") << QByteArray(R"({"coils":{}})") << QStringLiteral("coils");
    QTest::newRow("coil entry not an object") << QByteArray(R"({"coils":[1]})") << QStringLiteral("coils[0]");
    QTest::newRow("coil address missing") << QByteArray(R"({"coils":[{"value":true}]})")
                                          << QStringLiteral("coils[0].address");
    QTest::newRow("coil value missing") << QByteArray(R"({"coils":[{"address":1}]})") << QStringLiteral("coils[0].value");
    QTest::newRow("coil value number") << QByteArray(R"({"coils":[{"address":1,"value":1}]})")
                                       << QStringLiteral("coils[0].value");
    QTest::newRow("coil value string") << QByteArray(R"({"coils":[{"address":1,"value":"true"}]})")
                                       << QStringLiteral("coils[0].value");
    QTest::newRow("coil unknown key") << QByteArray(R"({"coils":[{"address":1,"value":true,"x":1}]})")
                                      << QStringLiteral("coils[0].x");
    QTest::newRow("coil address outside coilCount") << QByteArray(R"({"coilCount":4,"coils":[{"address":4,"value":true}]})")
                                                    << QStringLiteral("coils[0].address");
    QTest::newRow("coil address negative") << QByteArray(R"({"coils":[{"address":-1,"value":true}]})")
                                           << QStringLiteral("coils[0].address");
    QTest::newRow("bitSignals not an array") << QByteArray(R"({"bitSignals":1})") << QStringLiteral("bitSignals");
    QTest::newRow("bit signal not an object") << QByteArray(R"({"bitSignals":[true]})") << QStringLiteral("bitSignals[0]");
    QTest::newRow("bit signal discrete missing") << QByteArray(R"({"bitSignals":[{"kind":"square"}]})")
                                                 << QStringLiteral("bitSignals[0].discrete");
    QTest::newRow("bit signal unknown kind") << QByteArray(R"({"bitSignals":[{"discrete":0,"kind":"sine"}]})")
                                             << QStringLiteral("bitSignals[0].kind");
    QTest::newRow("bit signal unknown key") << QByteArray(R"({"bitSignals":[{"discrete":0,"format":"int16"}]})")
                                            << QStringLiteral("bitSignals[0].format");
    QTest::newRow("discrete outside discreteCount")
        << QByteArray(R"({"discreteCount":2,"bitSignals":[{"discrete":2}]})") << QStringLiteral("bitSignals[0].discrete");
    QTest::newRow("discrete driven twice")
        << QByteArray(R"({"bitSignals":[{"discrete":3},{"discrete":3,"kind":"echo","coil":0}]})")
        << QStringLiteral("bitSignals[1].discrete");
    QTest::newRow("period zero") << QByteArray(R"({"bitSignals":[{"discrete":0,"periodS":0}]})")
                                 << QStringLiteral("bitSignals[0].periodS");
    QTest::newRow("period negative") << QByteArray(R"({"bitSignals":[{"discrete":0,"periodS":-1}]})")
                                     << QStringLiteral("bitSignals[0].periodS");
    QTest::newRow("echo coil outside coilCount")
        << QByteArray(R"({"coilCount":2,"bitSignals":[{"discrete":0,"kind":"echo","coil":2}]})")
        << QStringLiteral("bitSignals[0].coil");
}

void TstServerConfig::bitRejects()
{
    QFETCH(QByteArray, json);
    QFETCH(QString, key);
    QString error;
    const auto cfg = parseServerConfig(json, &error);
    QVERIFY(!cfg.has_value());
    QVERIFY2(error.contains(key), qPrintable(error));
}

void TstServerConfig::profileKeys()
{
    const ServerConfig def = ServerConfig::defaults();
    QVERIFY(def.holes.isEmpty());
    QCOMPARE(def.badAddress, BadAddress::Exception);
    QCOMPARE(def.maxReadRegisters, 125);
    QCOMPARE(def.maxReadBits, 2000);
    QVERIFY(def.holdingPairs.isEmpty() && def.inputPairs.isEmpty());

    QString error;
    const auto cfg = parseServerConfig(R"JSON({
        "holes": [ {"area": "holding", "from": 40, "to": 99}, {"area": "holding", "from": 100, "to": 100},
                   {"area": "input", "from": 40, "to": 63}, {"area": "coil", "from": 8, "to": 15},
                   {"area": "discrete", "from": 15, "to": 15} ],
        "badAddress": "silent", "maxReadRegisters": 1, "maxReadBits": 1,
        "pairs": [ {"area": "holding", "address": 0}, {"area": "input", "address": 30},
                   {"area": "holding", "address": 110}, {"area": "input", "address": 20},
                   {"area": "holding", "address": 0}, {"area": "holding", "address": 2},
                   {"area": "holding", "address": 198} ] })JSON",
                                       &error);
    QVERIFY2(cfg.has_value(), qPrintable(error));
    QCOMPARE(cfg->holes.size(), 5);
    QCOMPARE(cfg->holes.first(), (AddressHole{RegisterArea::Holding, 40, 99}));
    QCOMPARE(cfg->holes.last(), (AddressHole{RegisterArea::Discrete, 15, 15}));
    QCOMPARE(cfg->badAddress, BadAddress::Silent);
    QCOMPARE(cfg->maxReadRegisters, 1);
    QCOMPARE(cfg->maxReadBits, 1);
    // 110 and input 20 repeat existing 32-bit values, which is allowed.
    QCOMPARE(cfg->holdingPairs, (QList<quint16>{0, 110, 0, 2, 198}));
    QCOMPARE(cfg->inputPairs, (QList<quint16>{30, 20}));

    // Defaults the file does not mention make way for its pairs.
    const auto across = parseServerConfig(
        R"({"pairs":[{"area":"holding","address":111},{"area":"input","address":19}]})", &error);
    QVERIFY2(across.has_value(), qPrintable(error));
    QVERIFY(std::none_of(across->holdingValues.cbegin(), across->holdingValues.cend(),
                         [](const HoldingValue &v) { return v.address == 110; }));
    QVERIFY(std::any_of(across->holdingValues.cbegin(), across->holdingValues.cend(),
                        [](const HoldingValue &v) { return v.address == 120; }));
    QVERIFY(std::none_of(across->signalBindings.cbegin(), across->signalBindings.cend(),
                         [](const SignalBinding &b) { return b.inputAddress == 20; }));

    for (const char *mode : {"exception", "zeros"}) {
        const auto other = parseServerConfig(QByteArray("{\"badAddress\": \"") + mode + "\"}", &error);
        QVERIFY2(other.has_value(), qPrintable(error));
        QCOMPARE(other->badAddress, QByteArray(mode) == "zeros" ? BadAddress::Zeros : BadAddress::Exception);
    }
}

void TstServerConfig::profileRejects_data()
{
    QTest::addColumn<QByteArray>("json");
    QTest::addColumn<QString>("message");
    auto row = [](const char *name, const char *json, const char *message) {
        QTest::newRow(name) << QByteArray(json) << QString::fromLatin1(message);
    };
    row("holes not an array", R"({"holes":{}})", "\"holes\" must be an array");
    row("hole not an object", R"({"holes":[1]})", "\"holes[0]\" must be an object");
    row("hole unknown key", R"({"holes":[{"area":"coil","from":0,"to":1,"x":1}]})", "\"holes[0].x\" is not a known key");
    row("hole without area", R"({"holes":[{"from":0,"to":1}]})", "\"holes[0].area\" is required");
    row("hole area", R"({"holes":[{"area":"hr","from":0,"to":1}]})", "\"holes[0].area\" has unknown area \"hr\"");
    row("hole area type", R"({"holes":[{"area":3,"from":0,"to":1}]})", "\"holes[0].area\" must be a string");
    row("hole without from", R"({"holes":[{"area":"coil","to":1}]})", "\"holes[0].from\" is required");
    row("hole without to", R"({"holes":[{"area":"coil","from":1}]})", "\"holes[0].to\" is required");
    row("hole from negative", R"({"holes":[{"area":"coil","from":-1,"to":1}]})", "\"holes[0].from\" must be an integer");
    row("hole to too large", R"({"holes":[{"area":"coil","from":1,"to":65536}]})", "\"holes[0].to\" must be an integer");
    row("hole reversed", R"({"holes":[{"area":"coil","from":5,"to":4}]})", "\"holes[0].from\" is 5");
    row("hole past holding", R"({"holes":[{"area":"holding","from":150,"to":200}]})", "below holdingCount (200)");
    row("hole past input", R"({"holes":[{"area":"input","from":64,"to":64}]})", "below inputCount (64)");
    row("hole past coils", R"({"holes":[{"area":"coil","from":16,"to":16}]})", "below coilCount (16)");
    row("hole past discrete", R"({"holes":[{"area":"discrete","from":0,"to":16}]})", "below discreteCount (16)");
    row("holes overlap", R"({"holes":[{"area":"coil","from":4,"to":8},{"area":"coil","from":8,"to":9}]})",
        "\"holes[1]\" overlaps \"holes[0]\"");
    row("holding value in hole",
        R"({"holding":[{"address":9,"value":1,"format":"int32"}],"holes":[{"area":"holding","from":10,"to":11}]})",
        "\"holding[0].address\" is 9, which is in a hole");
    row("signal in hole", R"({"signals":[{"input":5,"kind":"sine"}],"holes":[{"area":"input","from":5,"to":5}]})",
        "\"signals[0].input\" is 5, which is in a hole");
    row("coil in hole", R"({"coils":[{"address":6,"value":true}],"holes":[{"area":"coil","from":6,"to":7}]})",
        "\"coils[0].address\" is 6, which is in a hole");
    row("coil off in hole",
        R"({"coils":[{"address":1,"value":true},{"address":7,"value":false}],"holes":[{"area":"coil","from":6,"to":7}]})",
        "\"coils[1].address\" is 7, which is in a hole");
    row("bit signal in hole", R"({"bitSignals":[{"discrete":3}],"holes":[{"area":"discrete","from":3,"to":3}]})",
        "\"bitSignals[0].discrete\" is 3, which is in a hole");
    row("echo of a coil in a hole",
        R"({"bitSignals":[{"discrete":3,"kind":"echo","coil":6}],"holes":[{"area":"coil","from":6,"to":6}]})",
        "\"bitSignals[0].coil\" is 6, which is in a hole");
    row("badAddress unknown", R"({"badAddress":"Silent"})", "\"badAddress\" has unknown value \"Silent\"");
    row("badAddress type", R"({"badAddress":0})", "\"badAddress\" must be a string");
    row("maxReadRegisters 0", R"({"maxReadRegisters":0})", "\"maxReadRegisters\" must be an integer from 1 to 125");
    row("maxReadRegisters 126", R"({"maxReadRegisters":126})", "\"maxReadRegisters\"");
    row("maxReadBits 0", R"({"maxReadBits":0})", "\"maxReadBits\" must be an integer from 1 to 2000");
    row("maxReadBits 2001", R"({"maxReadBits":2001})", "\"maxReadBits\"");
    row("pairs not an array", R"({"pairs":1})", "\"pairs\" must be an array");
    row("pair not an object", R"({"pairs":[1]})", "\"pairs[0]\" must be an object");
    row("pair unknown key", R"({"pairs":[{"area":"input","address":1,"x":1}]})", "\"pairs[0].x\" is not a known key");
    row("pair without area", R"({"pairs":[{"address":1}]})", "\"pairs[0].area\" is required");
    row("pair of coils", R"({"pairs":[{"area":"coil","address":1}]})", "has unknown area \"coil\"");
    row("pair without address", R"({"pairs":[{"area":"input"}]})", "\"pairs[0].address\" is required");
    row("pair past holding", R"({"pairs":[{"area":"holding","address":199}]})", "must fit below holdingCount (200)");
    row("pair past input", R"({"pairs":[{"area":"input","address":63}]})", "must fit below inputCount (64)");
    row("pair in hole", R"({"pairs":[{"area":"holding","address":9}],"holes":[{"area":"holding","from":10,"to":10}]})",
        "\"pairs[0].address\" is 9, which is in a hole");
    row("pair across a value", R"({"pairs":[{"area":"holding","address":111}],"holding":[{"address":110,"value":1,"format":"int32"}]})", "which overlaps \"holding[0]\"");
    row("pair across a signal", R"({"pairs":[{"area":"input","address":19}],"signals":[{"input":20,"kind":"sine","format":"float32"}]})", "which overlaps \"signals[0]\"");
    row("pair across a pair", R"({"pairs":[{"area":"input","address":41},{"area":"input","address":40}]})",
        "which overlaps \"pairs[0]\"");
}

void TstServerConfig::profileRejects()
{
    QFETCH(QByteArray, json);
    QFETCH(QString, message);
    QString error;
    QVERIFY(!parseServerConfig(json, &error).has_value());
    QVERIFY2(error.contains(message), qPrintable(error));
}

void TstServerConfig::defaultsMakeWayForHoles()
{
    // A file with holes only: the default values and signals under them are left out.
    QString error;
    const auto cfg = parseServerConfig(R"JSON({"holes": [
        {"area": "holding", "from": 111, "to": 111}, {"area": "input", "from": 0, "to": 20},
        {"area": "coil", "from": 1, "to": 1}, {"area": "discrete", "from": 0, "to": 0} ]})JSON",
                                       &error);
    QVERIFY2(cfg.has_value(), qPrintable(error));
    QCOMPARE(cfg->holdingValues.size(), 1);
    QCOMPARE(cfg->holdingValues.first().address, quint16(120));
    QCOMPARE(cfg->signalBindings.size(), 2);
    QCOMPARE(cfg->signalBindings.first().inputAddress, quint16(22));
    QCOMPARE(cfg->bitBindings.size(), 1);
    QCOMPARE(cfg->bitBindings.first().discreteAddress, quint16(1));
}

void TstServerConfig::shippedProfiles_data()
{
    QTest::addColumn<QString>("file");
    QTest::addColumn<int>("mode");
    QTest::newRow("cm50-like") << QStringLiteral("cm50-like.json") << int(BadAddress::Exception);
    QTest::newRow("sparse-plc") << QStringLiteral("sparse-plc.json") << int(BadAddress::Exception);
    QTest::newRow("silent-device") << QStringLiteral("silent-device.json") << int(BadAddress::Silent);
    QTest::newRow("zeros-device") << QStringLiteral("zeros-device.json") << int(BadAddress::Zeros);
}

void TstServerConfig::shippedProfiles()
{
    QFETCH(QString, file);
    QFETCH(int, mode);
    QString error;
    const auto cfg = loadServerConfig(QStringLiteral(MC_SERVER_PROFILES_DIR "/") + file, &error);
    QVERIFY2(cfg.has_value(), qPrintable(error));
    QCOMPARE(int(cfg->badAddress), mode);
    QVERIFY(!cfg->holes.isEmpty());
    QVERIFY(!cfg->holdingValues.isEmpty());
    QVERIFY(!cfg->signalBindings.isEmpty());
    QCOMPARE(cfg->strict32Bit, file.startsWith(QStringLiteral("cm50")));
    QCOMPARE(cfg->maxReadRegisters, file.startsWith(QStringLiteral("sparse")) ? 64 : 125);
}

QTEST_GUILESS_MAIN(TstServerConfig)
#include "tst_serverconfig.moc"
