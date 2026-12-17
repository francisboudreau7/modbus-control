#include "LoopController.h"
#include "Scenario.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

#include <cmath>
#include <memory>
#include <utility>
#include <vector>

using namespace mbloop;

namespace {

Scenario sampleScenario()
{
    Scenario s;
    s.params.pumpSpeedPct = 80.0;
    s.params.hvOpeningPct = 35.5;
    s.params.deadTimeS = 3.25;
    s.params.ltNoisePct = 0.5;
    s.params.ltDampingS = 2.0;
    s.params.fcvStrokeS = 10.0;
    s.speedFactor = 5.0;
    return s;
}

// A document with the given settings/state members spliced in; `extra` is raw JSON members.
QByteArray doc(const QString &settings, const QString &state = {}, const QString &top = {})
{
    QString text = QStringLiteral("{\"format\":\"modbus-loop-scenario\",\"version\":1,"
                                  "\"settings\":%1").arg(settings);
    if (!state.isEmpty())
        text += QStringLiteral(",\"state\":%1").arg(state);
    if (!top.isEmpty())
        text += QStringLiteral(",%1").arg(top);
    text += QLatin1Char('}');
    return text.toUtf8();
}

} // namespace

class TstScenario : public QObject
{
    Q_OBJECT
private slots:
    void roundTripWithoutState();
    void roundTripWithState();
    void jsonHasExpectedKeys();
    void defaultsWhenKeysMissing();
    void rangeAndTypeErrors_data();
    void rangeAndTypeErrors();
    void unknownKeysRejected_data();
    void unknownKeysRejected();
    void wrongFormatOrVersionRejected_data();
    void wrongFormatOrVersionRejected();
    void speedFactorRestricted();
    void saveAndLoadFiles();
    void levelFilesHaveNoProcessKey();
    void processRoundTrip_data();
    void processRoundTrip();
    void processErrors();
    void processSettingsErrors();
    void strategyKey();
    void applyScenarioOnControlLoop();
    void stickyValvePresetCycles();
    void controllerLoadsOtherProcess();
    void loadMissingFileReportsPath();
    void applyScenarioSetsParams();
    void applyScenarioWithState();
    void applyScenarioWithoutStateKeepsSteadyStart();
    void pidRoundTripAndDefaults();
    void pidErrors_data();
    void pidErrors();
    void applyScenarioSetsPidAndAuto();
    void outletRoundTripAndDefaults();
    void outletErrors_data();
    void outletErrors();
    void relayRoundTripAndErrors();
    void applyScenarioPumpedOutletAndRelay();
    void shippedIntegratingExampleLoads();
    void everyShippedExampleLoadsWithItsProcess();
};

void TstScenario::roundTripWithoutState()
{
    const Scenario original = sampleScenario();
    QString error;
    const std::optional<Scenario> back = scenarioFromJson(scenarioToJson(original), &error);
    QVERIFY2(back.has_value(), qPrintable(error));
    QCOMPARE(*back, original);
    QVERIFY(!back->state.has_value());
}

void TstScenario::roundTripWithState()
{
    Scenario original = sampleScenario();
    original.state = Scenario::State{.levelPct = 37.25, .outPct = 12.5, .spPct = 66.0, .stemPct = 9.75};
    QString error;
    const std::optional<Scenario> back = scenarioFromJson(scenarioToJson(original), &error);
    QVERIFY2(back.has_value(), qPrintable(error));
    QCOMPARE(*back, original);
    QVERIFY(back->state.has_value());
}

void TstScenario::jsonHasExpectedKeys()
{
    Scenario s;
    const QByteArray withoutState = scenarioToJson(s);
    QVERIFY(withoutState.contains("\"format\": \"modbus-loop-scenario\""));
    QVERIFY(withoutState.contains("\"version\": 1"));
    QVERIFY(withoutState.contains("\"deadTimeS\""));
    QVERIFY(withoutState.contains("\"speedFactor\""));
    QVERIFY(!withoutState.contains("\"state\""));
    QVERIFY(withoutState.contains('\n')); // indented

    s.state = Scenario::State{};
    QVERIFY(scenarioToJson(s).contains("\"state\""));
}

void TstScenario::defaultsWhenKeysMissing()
{
    QString error;
    const std::optional<Scenario> s = scenarioFromJson(
        QByteArrayLiteral("{\"format\":\"modbus-loop-scenario\",\"version\":1}"), &error);
    QVERIFY2(s.has_value(), qPrintable(error));
    QCOMPARE(s->params, LoopParams{});
    QCOMPARE(s->speedFactor, 1.0);
    QVERIFY(!s->state.has_value());

    const std::optional<Scenario> partial = scenarioFromJson(
        doc(QStringLiteral("{\"deadTimeS\":7}"), QStringLiteral("{\"outPct\":20}")), &error);
    QVERIFY2(partial.has_value(), qPrintable(error));
    QCOMPARE(partial->params.deadTimeS, 7.0);
    QCOMPARE(partial->params.pumpSpeedPct, LoopParams{}.pumpSpeedPct);
    QVERIFY(partial->state.has_value());
    QCOMPARE(partial->state->outPct, 20.0);
    QCOMPARE(partial->state->levelPct, 50.0);
    QCOMPARE(partial->state->spPct, 50.0);
    QCOMPARE(partial->state->stemPct, 50.0);
}

void TstScenario::rangeAndTypeErrors_data()
{
    QTest::addColumn<QByteArray>("json");
    QTest::addColumn<QString>("key");

    QTest::newRow("pump high") << doc(QStringLiteral("{\"pumpSpeedPct\":101}")) << QStringLiteral("settings.pumpSpeedPct");
    QTest::newRow("pump low") << doc(QStringLiteral("{\"pumpSpeedPct\":-1}")) << QStringLiteral("settings.pumpSpeedPct");
    QTest::newRow("hv high") << doc(QStringLiteral("{\"hvOpeningPct\":100.5}")) << QStringLiteral("settings.hvOpeningPct");
    QTest::newRow("deadTime high") << doc(QStringLiteral("{\"deadTimeS\":31}")) << QStringLiteral("settings.deadTimeS");
    QTest::newRow("deadTime low") << doc(QStringLiteral("{\"deadTimeS\":-0.1}")) << QStringLiteral("settings.deadTimeS");
    QTest::newRow("noise high") << doc(QStringLiteral("{\"ltNoisePct\":5.1}")) << QStringLiteral("settings.ltNoisePct");
    QTest::newRow("damping high") << doc(QStringLiteral("{\"ltDampingS\":61}")) << QStringLiteral("settings.ltDampingS");
    QTest::newRow("stroke high") << doc(QStringLiteral("{\"fcvStrokeS\":121}")) << QStringLiteral("settings.fcvStrokeS");
    QTest::newRow("settings wrong type") << doc(QStringLiteral("{\"deadTimeS\":\"2\"}")) << QStringLiteral("settings.deadTimeS");
    QTest::newRow("settings bool") << doc(QStringLiteral("{\"pumpSpeedPct\":true}")) << QStringLiteral("settings.pumpSpeedPct");
    QTest::newRow("level 100") << doc(QStringLiteral("{}"), QStringLiteral("{\"levelPct\":100}")) << QStringLiteral("state.levelPct");
    QTest::newRow("out high") << doc(QStringLiteral("{}"), QStringLiteral("{\"outPct\":101}")) << QStringLiteral("state.outPct");
    QTest::newRow("sp low") << doc(QStringLiteral("{}"), QStringLiteral("{\"spPct\":-5}")) << QStringLiteral("state.spPct");
    QTest::newRow("stem high") << doc(QStringLiteral("{}"), QStringLiteral("{\"stemPct\":150}")) << QStringLiteral("state.stemPct");
    QTest::newRow("state wrong type") << doc(QStringLiteral("{}"), QStringLiteral("{\"outPct\":\"x\"}")) << QStringLiteral("state.outPct");
    QTest::newRow("speed 3") << doc(QStringLiteral("{\"speedFactor\":3}")) << QStringLiteral("settings.speedFactor");
    QTest::newRow("speed string") << doc(QStringLiteral("{\"speedFactor\":\"2\"}")) << QStringLiteral("settings.speedFactor");
    QTest::newRow("settings not object") << QByteArrayLiteral("{\"format\":\"modbus-loop-scenario\",\"version\":1,\"settings\":[]}") << QStringLiteral("settings");
    QTest::newRow("state not object") << QByteArrayLiteral("{\"format\":\"modbus-loop-scenario\",\"version\":1,\"state\":5}") << QStringLiteral("state");
}

void TstScenario::rangeAndTypeErrors()
{
    QFETCH(QByteArray, json);
    QFETCH(QString, key);
    QString error;
    QVERIFY(!scenarioFromJson(json, &error).has_value());
    QVERIFY2(error.contains(key), qPrintable(error));
}

void TstScenario::unknownKeysRejected_data()
{
    QTest::addColumn<QByteArray>("json");
    QTest::addColumn<QString>("key");

    QTest::newRow("settings unknown")
        << doc(QStringLiteral("{\"pumpSpeed\":50}")) << QStringLiteral("settings.pumpSpeed");
    QTest::newRow("state unknown")
        << doc(QStringLiteral("{}"), QStringLiteral("{\"levelM\":0.5}")) << QStringLiteral("state.levelM");
    QTest::newRow("top unknown")
        << doc(QStringLiteral("{}"), {}, QStringLiteral("\"comment\":\"hi\"")) << QStringLiteral("comment");
}

void TstScenario::unknownKeysRejected()
{
    QFETCH(QByteArray, json);
    QFETCH(QString, key);
    QString error;
    QVERIFY(!scenarioFromJson(json, &error).has_value());
    QVERIFY2(error.contains(key), qPrintable(error));
    QVERIFY2(error.contains(QStringLiteral("unknown")), qPrintable(error));
}

void TstScenario::wrongFormatOrVersionRejected_data()
{
    QTest::addColumn<QByteArray>("json");

    QTest::newRow("missing format") << QByteArrayLiteral("{\"version\":1}");
    QTest::newRow("other format") << QByteArrayLiteral("{\"format\":\"modbus-control-project\",\"version\":1}");
    QTest::newRow("missing version") << QByteArrayLiteral("{\"format\":\"modbus-loop-scenario\"}");
    QTest::newRow("version 2") << QByteArrayLiteral("{\"format\":\"modbus-loop-scenario\",\"version\":2}");
    QTest::newRow("version 0") << QByteArrayLiteral("{\"format\":\"modbus-loop-scenario\",\"version\":0}");
    QTest::newRow("version fraction") << QByteArrayLiteral("{\"format\":\"modbus-loop-scenario\",\"version\":1.5}");
    QTest::newRow("version string") << QByteArrayLiteral("{\"format\":\"modbus-loop-scenario\",\"version\":\"1\"}");
    QTest::newRow("array") << QByteArrayLiteral("[1,2]");
    QTest::newRow("bad json") << QByteArrayLiteral("{\"format\":");
}

void TstScenario::wrongFormatOrVersionRejected()
{
    QFETCH(QByteArray, json);
    QString error;
    QVERIFY(!scenarioFromJson(json, &error).has_value());
    QVERIFY(!error.isEmpty());
}

void TstScenario::speedFactorRestricted()
{
    for (double ok : {1.0, 2.0, 5.0}) {
        QString error;
        const QByteArray json = doc(QStringLiteral("{\"speedFactor\":%1}").arg(ok));
        const std::optional<Scenario> s = scenarioFromJson(json, &error);
        QVERIFY2(s.has_value(), qPrintable(error));
        QCOMPARE(s->speedFactor, ok);
    }
    QString error;
    QVERIFY(!scenarioFromJson(doc(QStringLiteral("{\"speedFactor\":3}")), &error).has_value());
    QCOMPARE(error, QStringLiteral("settings.speedFactor: must be 1, 2 or 5"));
    QVERIFY(!scenarioFromJson(doc(QStringLiteral("{\"speedFactor\":10}")), &error).has_value()); // removed in 1.3.0
}

void TstScenario::saveAndLoadFiles()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("loop.mbloop"));

    Scenario original = sampleScenario();
    original.state = Scenario::State{.levelPct = 61.0, .outPct = 40.0, .spPct = 55.5, .stemPct = 38.0};
    QString error;
    QVERIFY2(saveScenario(path, original, &error), qPrintable(error));
    QVERIFY(QFile::exists(path));

    const std::optional<Scenario> loaded = loadScenario(path, &error);
    QVERIFY2(loaded.has_value(), qPrintable(error));
    QCOMPARE(*loaded, original);

    // Overwriting with a scenario without state works too.
    const Scenario plain = sampleScenario();
    QVERIFY2(saveScenario(path, plain, &error), qPrintable(error));
    const std::optional<Scenario> again = loadScenario(path, &error);
    QVERIFY2(again.has_value(), qPrintable(error));
    QCOMPARE(*again, plain);
}

void TstScenario::loadMissingFileReportsPath()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("does-not-exist.mbloop"));
    QString error;
    QVERIFY(!loadScenario(path, &error).has_value());
    QVERIFY2(error.contains(path), qPrintable(error));
}

void TstScenario::applyScenarioSetsParams()
{
    LoopModel model;
    const Scenario s = sampleScenario();
    applyScenario(model, s);
    QCOMPARE(model.params(), s.params);
}

void TstScenario::applyScenarioWithState()
{
    LoopModel model;
    Scenario s = sampleScenario();
    s.state = Scenario::State{.levelPct = 42.0, .outPct = 30.0, .spPct = 44.0, .stemPct = 28.0};
    applyScenario(model, s);
    QCOMPARE(model.params(), s.params);
    QCOMPARE(model.state().outPct, 30.0);
    QCOMPARE(model.state().spPct, 44.0);
}

void TstScenario::applyScenarioWithoutStateKeepsSteadyStart()
{
    LoopModel model;
    Scenario s = sampleScenario();
    applyScenario(model, s);
    // Without state the model is reset with OUT = SP = 50.
    QCOMPARE(model.state().outPct, 50.0);
    QCOMPARE(model.state().spPct, 50.0);
}

void TstScenario::pidRoundTripAndDefaults()
{
    Scenario s = sampleScenario();
    s.pid.kp = 2.5;
    s.pid.tiS = 12.0;
    s.pid.tdS = 3.0;
    s.pid.reverse = false;
    s.autoMode = true;
    const QByteArray json = scenarioToJson(s);
    QVERIFY(json.contains("\"pid\""));
    QVERIFY(json.contains("\"mode\": \"auto\""));
    QVERIFY(json.contains("\"action\": \"direct\""));
    QString error;
    const std::optional<Scenario> back = scenarioFromJson(json, &error);
    QVERIFY2(back.has_value(), qPrintable(error));
    QVERIFY(*back == s);

    // always written, also for the defaults
    QVERIFY(scenarioToJson(Scenario{}).contains("\"pid\""));
    // old files without "pid": defaults, Manual
    const std::optional<Scenario> old = scenarioFromJson(
        QByteArrayLiteral("{\"format\":\"modbus-loop-scenario\",\"version\":1}"), &error);
    QVERIFY(old.has_value());
    QVERIFY(old->pid == PidSettings{});
    QVERIFY(!old->autoMode);
    QVERIFY(old->pid.reverse && old->pid.kp == 1.0 && old->pid.tiS == 30.0 && old->pid.tdS == 0.0);
    const std::optional<Scenario> partial = scenarioFromJson(
        doc(QStringLiteral("{}"), {}, QStringLiteral("\"pid\":{\"kp\":4}")), &error);
    QVERIFY2(partial.has_value(), qPrintable(error));
    QCOMPARE(partial->pid.kp, 4.0);
    QCOMPARE(partial->pid.tiS, 30.0);
    QVERIFY(!partial->autoMode);
}

void TstScenario::pidErrors_data()
{
    QTest::addColumn<QString>("pid");
    QTest::addColumn<QString>("key");
    QTest::newRow("kp low") << QStringLiteral("{\"kp\":-1}") << QStringLiteral("pid.kp");
    QTest::newRow("kp high") << QStringLiteral("{\"kp\":100.5}") << QStringLiteral("pid.kp");
    QTest::newRow("ti high") << QStringLiteral("{\"tiS\":3601}") << QStringLiteral("pid.tiS");
    QTest::newRow("ti low") << QStringLiteral("{\"tiS\":-1}") << QStringLiteral("pid.tiS");
    QTest::newRow("td high") << QStringLiteral("{\"tdS\":601}") << QStringLiteral("pid.tdS");
    QTest::newRow("td string") << QStringLiteral("{\"tdS\":\"1\"}") << QStringLiteral("pid.tdS");
    QTest::newRow("mode bad") << QStringLiteral("{\"mode\":\"cascade\"}") << QStringLiteral("pid.mode");
    QTest::newRow("mode number") << QStringLiteral("{\"mode\":1}") << QStringLiteral("pid.mode");
    QTest::newRow("action bad") << QStringLiteral("{\"action\":\"up\"}") << QStringLiteral("pid.action");
    QTest::newRow("unknown key") << QStringLiteral("{\"gain\":1}") << QStringLiteral("pid.gain");
    QTest::newRow("not object") << QStringLiteral("[]") << QStringLiteral("pid");
}

void TstScenario::pidErrors()
{
    QFETCH(QString, pid);
    QFETCH(QString, key);
    QString error;
    QVERIFY(!scenarioFromJson(doc(QStringLiteral("{}"), {}, QStringLiteral("\"pid\":") + pid), &error).has_value());
    QVERIFY2(error.contains(key), qPrintable(error));
}

void TstScenario::applyScenarioSetsPidAndAuto()
{
    LoopModel model;
    Scenario s = sampleScenario();
    s.pid.kp = 3.0;
    s.pid.tiS = 0.0;
    s.pid.reverse = false;
    s.autoMode = true;
    s.state = Scenario::State{.levelPct = 42.0, .outPct = 30.0, .spPct = 44.0, .stemPct = 28.0};
    applyScenario(model, s);
    QVERIFY(model.pid() == s.pid);
    QVERIFY(model.isAuto());
    QCOMPARE(model.state().outPct, 30.0); // entered bumplessly
    QCOMPARE(model.state().spPct, 44.0);

    s.autoMode = false;
    applyScenario(model, s);
    QVERIFY(!model.isAuto());
}

void TstScenario::outletRoundTripAndDefaults()
{
    // Valve outlet: no "outlet" key written, as before.
    Scenario valve = sampleScenario();
    QVERIFY(!scenarioToJson(valve).contains("outlet"));
    QVERIFY(!scenarioToJson(valve).contains("relay"));

    Scenario pump = sampleScenario();
    pump.params.outletMode = OutletMode::Pump;
    pump.params.outletPumpLpm = 123.5;
    const QByteArray json = scenarioToJson(pump);
    QVERIFY(json.contains("\"outlet\""));
    QVERIFY(json.contains("\"pump\""));
    QVERIFY(json.contains("\"flowLpm\": 123.5"));
    QString error;
    const std::optional<Scenario> back = scenarioFromJson(json, &error);
    QVERIFY2(back.has_value(), qPrintable(error));
    QCOMPARE(*back, pump);

    // Mode alone: default flow 150; explicit valve keeps the valve.
    auto only = scenarioFromJson(doc(QStringLiteral("{\"outlet\":{\"mode\":\"pump\"}}")), &error);
    QVERIFY2(only.has_value(), qPrintable(error));
    QVERIFY(only->params.outletMode == OutletMode::Pump);
    QCOMPARE(only->params.outletPumpLpm, 150.0);
    only = scenarioFromJson(doc(QStringLiteral("{\"outlet\":{\"mode\":\"valve\"}}")), &error);
    QVERIFY2(only.has_value(), qPrintable(error));
    QVERIFY(only->params.outletMode == OutletMode::Valve);
    // Bounds are inclusive.
    QVERIFY(scenarioFromJson(doc(QStringLiteral("{\"outlet\":{\"mode\":\"pump\",\"flowLpm\":300}}"))).has_value());
    QVERIFY(scenarioFromJson(doc(QStringLiteral("{\"outlet\":{\"mode\":\"pump\",\"flowLpm\":0}}"))).has_value());
}

void TstScenario::outletErrors_data()
{
    QTest::addColumn<QString>("outlet");
    QTest::addColumn<QString>("key");
    QTest::newRow("not object") << "5" << "outlet";
    QTest::newRow("bad mode") << "{\"mode\":\"tap\"}" << "settings.outlet.mode";
    QTest::newRow("mode type") << "{\"mode\":3}" << "settings.outlet.mode";
    QTest::newRow("flow high") << "{\"mode\":\"pump\",\"flowLpm\":300.5}" << "settings.outlet.flowLpm: must be 0..300";
    QTest::newRow("flow negative") << "{\"flowLpm\":-1}" << "settings.outlet.flowLpm";
    QTest::newRow("flow type") << "{\"flowLpm\":\"fast\"}" << "settings.outlet.flowLpm: must be a number";
    QTest::newRow("unknown key") << "{\"speed\":1}" << "settings.outlet.speed: unknown key";
}

void TstScenario::outletErrors()
{
    QFETCH(QString, outlet);
    QFETCH(QString, key);
    QString error;
    QVERIFY(!scenarioFromJson(doc(QStringLiteral("{\"outlet\":") + outlet + QStringLiteral("}")), &error).has_value());
    QVERIFY2(error.contains(key), qPrintable(error));
}

void TstScenario::relayRoundTripAndErrors()
{
    Scenario s = sampleScenario();
    s.relayMode = true;
    s.relay = RelaySettings{.dPct = 12.5, .hPct = 1.25};
    QByteArray json = scenarioToJson(s);
    QVERIFY(json.contains("\"mode\": \"relay\""));
    QString error;
    auto back = scenarioFromJson(json, &error);
    QVERIFY2(back.has_value(), qPrintable(error));
    QCOMPARE(*back, s);
    QVERIFY(back->relayMode && !back->autoMode);

    // Manual with non-default relay settings keeps them; defaults are not written.
    s.relayMode = false;
    back = scenarioFromJson(scenarioToJson(s), &error);
    QVERIFY2(back.has_value(), qPrintable(error));
    QCOMPARE(*back, s);
    QVERIFY(!scenarioToJson(sampleScenario()).contains("relayD"));

    // Parsing.
    auto parsed = scenarioFromJson(doc(QStringLiteral("{}"), {}, QStringLiteral("\"pid\":{\"mode\":\"relay\",\"relayD\":50,\"relayH\":10}")), &error);
    QVERIFY2(parsed.has_value(), qPrintable(error));
    QVERIFY(parsed->relayMode && !parsed->autoMode);
    QCOMPARE(parsed->relay.dPct, 50.0);
    QCOMPARE(parsed->relay.hPct, 10.0);
    parsed = scenarioFromJson(doc(QStringLiteral("{}"), {}, QStringLiteral("\"pid\":{\"mode\":\"auto\"}")), &error);
    QVERIFY(parsed && parsed->autoMode && !parsed->relayMode);
    QCOMPARE(parsed->relay, RelaySettings{});

    // Errors.
    const std::vector<std::pair<QString, QString>> bad = {
        {QStringLiteral("{\"relayD\":50.5}"), QStringLiteral("pid.relayD: must be 0..50")},
        {QStringLiteral("{\"relayD\":-1}"), QStringLiteral("pid.relayD")},
        {QStringLiteral("{\"relayH\":10.5}"), QStringLiteral("pid.relayH: must be 0..10")},
        {QStringLiteral("{\"relayH\":\"x\"}"), QStringLiteral("pid.relayH: must be a number")},
        {QStringLiteral("{\"mode\":\"bang\"}"), QStringLiteral("pid.mode")},
    };
    for (const auto &[pid, key] : bad) {
        QVERIFY(!scenarioFromJson(doc(QStringLiteral("{}"), {}, QStringLiteral("\"pid\":") + pid), &error).has_value());
        QVERIFY2(error.contains(key), qPrintable(error));
    }
}

void TstScenario::applyScenarioPumpedOutletAndRelay()
{
    // Pump, no state: the reset uses the balancing OUT, so the level holds at 50 %.
    LoopModel model;
    Scenario s = sampleScenario();
    s.params.deadTimeS = 0.0;
    s.params.pumpSpeedPct = 100.0;
    s.params.outletMode = OutletMode::Pump;
    s.params.outletPumpLpm = 90.0;
    applyScenario(model, s);
    QVERIFY(model.params().outletMode == OutletMode::Pump);
    QVERIFY(qAbs(model.state().outPct - 30.0) < 1e-9);
    QCOMPARE(model.state().levelM, 0.5);
    model.advance(60.0);
    QVERIFY(qAbs(model.state().levelM - 0.5) < 1e-6);

    // With a state, the state wins; relay mode takes the state's OUT as bias.
    s.state = Scenario::State{.levelPct = 40.0, .outPct = 45.0, .spPct = 60.0, .stemPct = 45.0};
    s.relayMode = true;
    s.relay = RelaySettings{.dPct = 7.0, .hPct = 1.0};
    applyScenario(model, s);
    QVERIFY(model.isRelay() && !model.isAuto());
    QCOMPARE(model.state().relayBiasPct, 45.0);
    QCOMPARE(model.state().outPct, 45.0);
    QCOMPARE(model.relay().dPct, 7.0);
    QCOMPARE(model.relay().hPct, 1.0);
    // Auto wins over a stray relay flag; a plain scenario ends the relay.
    s.autoMode = true;
    applyScenario(model, s);
    QVERIFY(model.isAuto() && !model.isRelay());
    s.autoMode = false;
    s.relayMode = false;
    applyScenario(model, s);
    QVERIFY(!model.isAuto() && !model.isRelay());
}

void TstScenario::shippedIntegratingExampleLoads()
{
    const QString path = QStringLiteral(MC_EXAMPLES_DIR "/loop101-integrating.mbloop");
    QString error;
    const std::optional<Scenario> s = loadScenario(path, &error);
    QVERIFY2(s.has_value(), qPrintable(error));
    QVERIFY(s->params.outletMode == OutletMode::Pump);
    QCOMPARE(s->params.outletPumpLpm, 150.0);
    QVERIFY(!s->autoMode && !s->relayMode);
    QVERIFY(s->state.has_value());
    QCOMPARE(s->state->levelPct, 50.0);
    QCOMPARE(s->state->outPct, 50.0);
    // The state is balanced: OUT 50 % equals the pump flow, so the level holds.
    LoopModel model;
    applyScenario(model, *s);
    model.advance(120.0);
    QVERIFY(qAbs(model.state().levelM - 0.5) < 1e-6);
    // Saving what was loaded gives the same scenario back.
    const std::optional<Scenario> again = scenarioFromJson(scenarioToJson(*s), &error);
    QVERIFY2(again.has_value(), qPrintable(error));
    QCOMPARE(*again, *s);
}

void TstScenario::everyShippedExampleLoadsWithItsProcess()
{
    const QDir dir(QStringLiteral(MC_EXAMPLES_DIR));
    const QStringList files = dir.entryList({QStringLiteral("*.mbloop")}, QDir::Files);
    QVERIFY(files.size() >= 8);
    for (const QString &name : files) {
        QString error;
        const std::optional<Scenario> s = loadScenario(dir.filePath(name), &error);
        QVERIFY2(s.has_value(), qPrintable(name + ": " + error));
        ProcessKind expected = ProcessKind::Level;
        if (name.startsWith(QLatin1String("flow201")))
            expected = ProcessKind::Flow;
        else if (name.startsWith(QLatin1String("temp301")))
            expected = ProcessKind::Temperature;
        else
            QVERIFY2(name.startsWith(QLatin1String("loop101")), qPrintable(name));
        QVERIFY2(s->process == expected, qPrintable(name));
        // Applies to a loop of that process without trouble.
        const std::unique_ptr<ControlLoop> loop = std::make_unique<ControlLoop>(createProcess(s->process));
        applyScenario(*loop, *s);
        loop->advance(1.0);
        QVERIFY2(std::isfinite(loop->pvPct()), qPrintable(name));
    }
}

namespace {

// A scenario of `kind` with every setting of its process at a non-default value.
Scenario processScenario(ProcessKind kind)
{
    Scenario s;
    s.process = kind;
    s.speedFactor = 2.0;
    for (const ParamSpec &spec : createProcess(kind)->paramSpecs()) {
        double v = spec.min + 0.25 * (spec.max - spec.min);
        if (!spec.choices.isEmpty())
            v = static_cast<double>(spec.choices.size() - 1);
        s.processSettings.insert(spec.key, v);
    }
    s.pid.kp = 2.5;
    s.pid.tiS = 12.0;
    s.autoMode = true;
    Scenario::State st;
    st.outPct = 35.0;
    st.spPct = 44.0;
    st.stemPct = 33.0;
    s.state = st;
    return s;
}

} // namespace

void TstScenario::levelFilesHaveNoProcessKey()
{
    const QByteArray json = scenarioToJson(sampleScenario());
    QVERIFY(!json.contains("\"process\""));
    QVERIFY(!json.contains("\"strategy\""));
    QString error;
    const auto back = scenarioFromJson(json, &error);
    QVERIFY2(back.has_value(), qPrintable(error));
    QCOMPARE(back->process, ProcessKind::Level);
    QVERIFY(back->processSettings.isEmpty());
    QCOMPARE(scenarioToJson(*back), json);
    // an explicit "level" is accepted and not written back
    const auto explicitLevel = scenarioFromJson(doc("{}", {}, "\"process\":\"level\""), &error);
    QVERIFY2(explicitLevel.has_value(), qPrintable(error));
    QVERIFY(!scenarioToJson(*explicitLevel).contains("\"process\""));
}

void TstScenario::processRoundTrip_data()
{
    QTest::addColumn<int>("kind");
    QTest::newRow("flow") << static_cast<int>(ProcessKind::Flow);
    QTest::newRow("temperature") << static_cast<int>(ProcessKind::Temperature);
}

void TstScenario::processRoundTrip()
{
    QFETCH(int, kind);
    const ProcessKind k = static_cast<ProcessKind>(kind);
    const Scenario s = processScenario(k);
    const QByteArray json = scenarioToJson(s);
    QVERIFY(json.contains(QByteArray("\"process\": \"") + processId(k).toUtf8() + "\""));
    QVERIFY(!json.contains("levelPct"));
    QVERIFY(!json.contains("\"strategy\""));
    QString error;
    const auto back = scenarioFromJson(json, &error);
    QVERIFY2(back.has_value(), qPrintable(error));
    QCOMPARE(back->process, k);
    QVERIFY(*back == s);
    QCOMPARE(scenarioToJson(*back), json);
    // every key of the process is written (the specs of the stubs may be empty until the
    // process exists)
    for (const ParamSpec &spec : createProcess(k)->paramSpecs())
        QVERIFY2(json.contains(spec.key.toUtf8()), qPrintable(spec.key));
    // defaults from the specs when a key is missing
    const auto minimal = scenarioFromJson(
        QByteArray("{\"format\":\"modbus-loop-scenario\",\"version\":1,\"process\":\"")
            + processId(k).toUtf8() + "\"}",
        &error);
    QVERIFY2(minimal.has_value(), qPrintable(error));
    for (const ParamSpec &spec : createProcess(k)->paramSpecs())
        QCOMPARE(minimal->processSettings.value(spec.key), spec.defaultValue);
}

void TstScenario::processErrors()
{
    QString error;
    auto bad = [&error](const QByteArray &json) {
        error.clear();
        return !scenarioFromJson(json, &error).has_value() && !error.isEmpty();
    };
    QVERIFY(bad(doc("{}", {}, "\"process\":\"boiler\"")));
    QVERIFY(error.startsWith("process:"));
    QVERIFY(bad(doc("{}", {}, "\"process\":3")));
    QVERIFY(bad(doc("{}", {}, "\"process\":\"Flow\""))); // exact, lower case
    // level keys are unknown in the settings and state of another process
    QVERIFY(bad(doc("{\"outlet\":{\"mode\":\"pump\"}}", {}, "\"process\":\"flow\"")));
    QVERIFY(error.contains("settings.outlet: unknown key"));
    QVERIFY(bad(doc("{\"nonsense\":1}", {}, "\"process\":\"temperature\"")));
    QVERIFY(error.contains("settings.nonsense: unknown key"));
    QVERIFY(bad(doc("{}", "{\"levelPct\":50}", "\"process\":\"flow\"")));
    QVERIFY(error.contains("state.levelPct: unknown key"));
    // speedFactor and the state keep their rules
    QVERIFY(bad(doc("{\"speedFactor\":3}", {}, "\"process\":\"flow\"")));
    QVERIFY(bad(doc("{}", "{\"spPct\":101}", "\"process\":\"flow\"")));
    QVERIFY(error.contains("state.spPct: must be 0..100"));
    const auto ok = scenarioFromJson(doc("{\"speedFactor\":5}", "{\"outPct\":10,\"spPct\":20,\"stemPct\":30}",
                                         "\"process\":\"flow\""),
                                     &error);
    QVERIFY2(ok.has_value(), qPrintable(error));
    QCOMPARE(ok->speedFactor, 5.0);
    QCOMPARE(ok->state->stemPct, 30.0);
}

void TstScenario::processSettingsErrors()
{
    // per-spec ranges: "settings.<key>: must be <min>..<max>"; choices are indexes
    for (ProcessKind k : {ProcessKind::Flow, ProcessKind::Temperature}) {
        for (const ParamSpec &spec : createProcess(k)->paramSpecs()) {
            const double max = spec.choices.isEmpty() ? spec.max : spec.choices.size() - 1;
            const double min = spec.choices.isEmpty() ? spec.min : 0.0;
            QString error;
            const QByteArray high = doc(QStringLiteral("{\"%1\":%2}").arg(spec.key).arg(max + 1), {},
                                        QStringLiteral("\"process\":\"%1\"").arg(processId(k)));
            QVERIFY(!scenarioFromJson(high, &error).has_value());
            QCOMPARE(error, QStringLiteral("settings.%1: must be %2..%3")
                                .arg(spec.key, QString::number(min), QString::number(max)));
            const QByteArray text = doc(QStringLiteral("{\"%1\":\"x\"}").arg(spec.key), {},
                                        QStringLiteral("\"process\":\"%1\"").arg(processId(k)));
            QVERIFY(!scenarioFromJson(text, &error).has_value());
            QVERIFY(error.contains("must be a number"));
            const QByteArray fine = doc(QStringLiteral("{\"%1\":%2}").arg(spec.key).arg(max), {},
                                        QStringLiteral("\"process\":\"%1\"").arg(processId(k)));
            QVERIFY2(scenarioFromJson(fine, &error).has_value(), qPrintable(error));
        }
    }
    // the level loop itself: the generic message format is the 1.4.1 one
    QString error;
    QVERIFY(!scenarioFromJson(doc("{\"deadTimeS\":31}"), &error).has_value());
    QCOMPARE(error, QString("settings.deadTimeS: must be 0..30"));
}

void TstScenario::strategyKey()
{
    QString error;
    const auto single = scenarioFromJson(doc("{}", {}, "\"strategy\":\"single\""), &error);
    QVERIFY2(single.has_value(), qPrintable(error));
    QVERIFY(!scenarioToJson(*single).contains("strategy"));
    QVERIFY(!scenarioFromJson(doc("{}", {}, "\"strategy\":\"cascade\""), &error).has_value());
    QVERIFY(error.startsWith("strategy:"));
    QVERIFY(!scenarioFromJson(doc("{}", {}, "\"strategy\":1"), &error).has_value());
}

void TstScenario::applyScenarioOnControlLoop()
{
    for (ProcessKind k : {ProcessKind::Flow, ProcessKind::Temperature}) {
        const Scenario s = processScenario(k);
        ControlLoop loop(createProcess(k));
        applyScenario(loop, s);
        QCOMPARE(loop.kind(), k);
        QVERIFY(loop.isAuto());
        QCOMPARE(loop.spPct(), 44.0);
        QCOMPARE(loop.outPct(), 35.0);
        QCOMPARE(loop.pid().kp, 2.5);
        QCOMPARE(loop.pid().tiS, 12.0);
        for (const ParamSpec &spec : createProcess(k)->paramSpecs())
            QCOMPARE(loop.process().param(spec.key), s.processSettings.value(spec.key));
        // no state: back to OUT 50 in Manual
        Scenario plain = s;
        plain.state.reset();
        plain.autoMode = false;
        applyScenario(loop, plain);
        QVERIFY(!loop.isAuto());
        QCOMPARE(loop.outPct(), 50.0);
    }
    // the level loop through the ControlLoop overload is the LoopModel path
    LoopModel level;
    Scenario s = sampleScenario();
    applyScenario(static_cast<ControlLoop &>(level), s);
    QCOMPARE(level.params().pumpSpeedPct, 80.0);
    QCOMPARE(level.params().deadTimeS, 3.25);
}

void TstScenario::controllerLoadsOtherProcess()
{
    LoopController c;
    QCOMPARE(c.process(), ProcessKind::Level);
    const Scenario flow = processScenario(ProcessKind::Flow);
    c.loadScenario(flow);
    QCOMPARE(c.process(), ProcessKind::Flow);
    QCOMPARE(c.loop().spPct(), 44.0);
    QVERIFY(c.loop().isAuto());
    QCOMPARE(c.speedFactor(), 2.0);
    // what the controller saves is what it loaded
    const Scenario back = c.currentScenario();
    QCOMPARE(back.process, ProcessKind::Flow);
    QCOMPARE(back.processSettings, flow.processSettings);
    QCOMPARE(back.state->spPct, 44.0);
    QCOMPARE(back.state->outPct, 35.0);
    // and back to a level scenario
    c.loadScenario(sampleScenario());
    QCOMPARE(c.process(), ProcessKind::Level);
    QCOMPARE(c.model().params().pumpSpeedPct, 80.0);
}

void TstScenario::stickyValvePresetCycles()
{
    // The sticky-valve preset shows a stick-slip limit cycle from the start (the numbers the
    // guides quote are printed).
    QString error;
    const std::optional<Scenario> s =
        loadScenario(QDir(QStringLiteral(MC_EXAMPLES_DIR)).filePath("flow201-sticky-valve.mbloop"), &error);
    QVERIFY2(s.has_value(), qPrintable(error));
    for (double ti : {1.0, 2.0}) {
        ControlLoop loop(createProcess(s->process));
        applyScenario(loop, *s);
        PidSettings pid = loop.pid();
        pid.tiS = ti;
        loop.setPid(pid);
        loop.advance(120.0); // past the start
        double lo = 1e9, hi = -1e9;
        std::vector<double> ups; // times PV crosses SP upward
        double prev = loop.pvPct() - loop.spPct();
        const double dt = 0.1;
        for (int i = 0; i < 3000; ++i) { // 300 s
            loop.advance(dt);
            const double e = loop.pvPct() - loop.spPct();
            lo = std::min(lo, loop.pvPct());
            hi = std::max(hi, loop.pvPct());
            if (prev < 0.0 && e >= 0.0 && (ups.empty() || i * dt - ups.back() > 3.0))
                ups.push_back(i * dt);
            prev = e;
        }
        QVERIFY2(ups.size() >= 3, qPrintable(QString("Ti %1: %2 crossings").arg(ti).arg(ups.size())));
        const double period = (ups.back() - ups.front()) / static_cast<double>(ups.size() - 1);
        qInfo("sticky valve Ti %.0f s: PV %.2f..%.2f %% (p-p %.2f %%), period %.1f s", ti, lo, hi,
              hi - lo, period);
        QVERIFY(hi - lo > 0.5);
    }
}

QTEST_MAIN(TstScenario)
#include "tst_scenario.moc"
