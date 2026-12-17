#include "Scenario.h"


#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QJsonObject>
#include <QJsonValue>
#include <QSaveFile>
#include <QStringList>

#include <algorithm>
#include <cmath>

namespace mbloop {
namespace {

constexpr qint64 kScenarioVersion = 1;

void setError(QString *error, const QString &message)
{
    if (error)
        *error = message;
}

// Rejects any key not in `allowed`. `prefix` is "" at the top level and "settings." etc. below.
bool checkKeys(const QJsonObject &obj, const QStringList &allowed, const QString &prefix,
               QString *error)
{
    for (const QString &key : obj.keys()) {
        if (!allowed.contains(key)) {
            setError(error, QCoreApplication::translate("mbloop::Scenario", "%1%2: unknown key").arg(prefix, key));
            return false;
        }
    }
    return true;
}

// Optional JSON object member. A missing key is not an error; `out` is set to the object if present.
bool readObject(const QJsonObject &obj, const QString &key, QJsonObject &out, bool &present,
                QString *error)
{
    const QJsonValue value = obj.value(key);
    present = !value.isUndefined();
    if (!present)
        return true;
    if (!value.isObject()) {
        setError(error, QCoreApplication::translate("mbloop::Scenario", "%1: must be an object").arg(key));
        return false;
    }
    out = value.toObject();
    return true;
}

// Optional number in [min, max]. A missing key leaves `out` unchanged.
bool readRange(const QJsonObject &obj, const QString &key, const QString &prefix, double min,
               double max, double &out, QString *error)
{
    const QJsonValue value = obj.value(key);
    if (value.isUndefined())
        return true;
    const QString name = prefix + key;
    if (!value.isDouble()) {
        setError(error, QCoreApplication::translate("mbloop::Scenario", "%1: must be a number").arg(name));
        return false;
    }
    const double d = value.toDouble();
    if (d < min || d > max) {
        setError(error, QCoreApplication::translate("mbloop::Scenario", "%1: must be %2..%3")
                            .arg(name, QString::number(min), QString::number(max)));
        return false;
    }
    out = d;
    return true;
}

bool readSpeedFactor(const QJsonObject &obj, const QString &prefix, double &out, QString *error)
{
    const QJsonValue value = obj.value(QStringLiteral("speedFactor"));
    if (value.isUndefined())
        return true;
    const QString name = prefix + QStringLiteral("speedFactor");
    if (!value.isDouble()) {
        setError(error, QCoreApplication::translate("mbloop::Scenario", "%1: must be a number").arg(name));
        return false;
    }
    const double d = value.toDouble();
    if (d != 1.0 && d != 2.0 && d != 5.0) {
        setError(error, QCoreApplication::translate("mbloop::Scenario", "%1: must be 1, 2 or 5").arg(name));
        return false;
    }
    out = d;
    return true;
}

bool readOutlet(const QJsonObject &settings, const QString &settingsPrefix, LoopParams &p,
                QString *error)
{
    QJsonObject obj;
    bool present = false;
    if (!readObject(settings, QStringLiteral("outlet"), obj, present, error))
        return false;
    if (!present)
        return true;
    const QString prefix = settingsPrefix + QStringLiteral("outlet.");
    if (!checkKeys(obj, {QStringLiteral("mode"), QStringLiteral("flowLpm")}, prefix, error))
        return false;
    if (!readRange(obj, QStringLiteral("flowLpm"), prefix, 0, 300, p.outletPumpLpm, error))
        return false;
    const QJsonValue mode = obj.value(QStringLiteral("mode"));
    if (!mode.isUndefined()) {
        const QString m = mode.isString() ? mode.toString() : QString();
        if (m != QStringLiteral("valve") && m != QStringLiteral("pump")) {
            setError(error, QCoreApplication::translate("mbloop::Scenario",
                                                        "settings.outlet.mode: must be \"valve\" or \"pump\""));
            return false;
        }
        p.outletMode = m == QStringLiteral("pump") ? OutletMode::Pump : OutletMode::Valve;
    }
    return true;
}

bool readSettings(const QJsonObject &root, Scenario &scenario, QString *error)
{
    QJsonObject obj;
    bool present = false;
    if (!readObject(root, QStringLiteral("settings"), obj, present, error))
        return false;
    if (!present)
        return true;
    const QString prefix = QStringLiteral("settings.");
    if (!checkKeys(obj,
                   {QStringLiteral("pumpSpeedPct"), QStringLiteral("hvOpeningPct"),
                    QStringLiteral("deadTimeS"), QStringLiteral("ltNoisePct"),
                    QStringLiteral("ltDampingS"), QStringLiteral("fcvStrokeS"),
                    QStringLiteral("speedFactor"), QStringLiteral("outlet")},
                   prefix, error)) {
        return false;
    }
    LoopParams &p = scenario.params;
    if (!readRange(obj, QStringLiteral("pumpSpeedPct"), prefix, 0, 100, p.pumpSpeedPct, error)
        || !readRange(obj, QStringLiteral("hvOpeningPct"), prefix, 0, 100, p.hvOpeningPct, error)
        || !readRange(obj, QStringLiteral("deadTimeS"), prefix, 0, 30, p.deadTimeS, error)
        || !readRange(obj, QStringLiteral("ltNoisePct"), prefix, 0, 5, p.ltNoisePct, error)
        || !readRange(obj, QStringLiteral("ltDampingS"), prefix, 0, 60, p.ltDampingS, error)
        || !readRange(obj, QStringLiteral("fcvStrokeS"), prefix, 0, 120, p.fcvStrokeS, error)
        || !readSpeedFactor(obj, prefix, scenario.speedFactor, error)) {
        return false;
    }
    return readOutlet(obj, prefix, p, error);
}

// "process" (optional, default "level") and "strategy" (optional, only "single").
bool readProcessAndStrategy(const QJsonObject &root, Scenario &scenario, QString *error)
{
    const QJsonValue process = root.value(QStringLiteral("process"));
    if (!process.isUndefined()) {
        ProcessKind kind = ProcessKind::Level;
        if (!process.isString() || !processKindFromId(process.toString(), &kind)) {
            setError(error, QCoreApplication::translate("mbloop::Scenario",
                                                        "process: must be \"level\", \"flow\" or \"temperature\""));
            return false;
        }
        scenario.process = kind;
    }
    const QJsonValue strategy = root.value(QStringLiteral("strategy"));
    if (!strategy.isUndefined() && !(strategy.isString() && strategy.toString() == QStringLiteral("single"))) {
        setError(error, QCoreApplication::translate("mbloop::Scenario", "strategy: must be \"single\""));
        return false;
    }
    return true;
}

// "settings" of a flow / temperature scenario: the process's ParamSpec keys plus speedFactor.
bool readProcessSettings(const QJsonObject &root, Scenario &scenario, QString *error)
{
    const QList<ParamSpec> specs = createProcess(scenario.process)->paramSpecs();
    for (const ParamSpec &spec : specs)
        scenario.processSettings.insert(spec.key, spec.defaultValue);
    QJsonObject obj;
    bool present = false;
    if (!readObject(root, QStringLiteral("settings"), obj, present, error))
        return false;
    if (!present)
        return true;
    const QString prefix = QStringLiteral("settings.");
    QStringList allowed{QStringLiteral("speedFactor")};
    for (const ParamSpec &spec : specs)
        allowed.append(spec.key);
    if (!checkKeys(obj, allowed, prefix, error))
        return false;
    for (const ParamSpec &spec : specs) {
        double value = spec.defaultValue;
        if (!spec.choices.isEmpty()) {
            const double max = static_cast<double>(spec.choices.size() - 1);
            if (!readRange(obj, spec.key, prefix, 0.0, max, value, error))
                return false;
            if (std::trunc(value) != value) {
                setError(error, QCoreApplication::translate("mbloop::Scenario", "%1%2: must be %3..%4")
                                    .arg(prefix, spec.key, QStringLiteral("0"), QString::number(max)));
                return false;
            }
        } else if (!readRange(obj, spec.key, prefix, spec.min, spec.max, value, error)) {
            return false;
        }
        scenario.processSettings.insert(spec.key, value);
    }
    return readSpeedFactor(obj, prefix, scenario.speedFactor, error);
}

bool readPid(const QJsonObject &root, Scenario &scenario, QString *error)
{
    QJsonObject obj;
    bool present = false;
    if (!readObject(root, QStringLiteral("pid"), obj, present, error))
        return false;
    if (!present)
        return true;
    const QString prefix = QStringLiteral("pid.");
    if (!checkKeys(obj,
                   {QStringLiteral("mode"), QStringLiteral("kp"), QStringLiteral("tiS"),
                    QStringLiteral("tdS"), QStringLiteral("action"), QStringLiteral("relayD"),
                    QStringLiteral("relayH")},
                   prefix, error)) {
        return false;
    }
    PidSettings &pid = scenario.pid;
    if (!readRange(obj, QStringLiteral("relayD"), prefix, 0, 50, scenario.relay.dPct, error)
        || !readRange(obj, QStringLiteral("relayH"), prefix, 0, 10, scenario.relay.hPct, error)
        || !readRange(obj, QStringLiteral("kp"), prefix, 0, 100, pid.kp, error)
        || !readRange(obj, QStringLiteral("tiS"), prefix, 0, 3600, pid.tiS, error)
        || !readRange(obj, QStringLiteral("tdS"), prefix, 0, 600, pid.tdS, error)) {
        return false;
    }
    const QJsonValue mode = obj.value(QStringLiteral("mode"));
    if (!mode.isUndefined()) {
        const QString m = mode.isString() ? mode.toString() : QString();
        if (m != QStringLiteral("manual") && m != QStringLiteral("auto") && m != QStringLiteral("relay")) {
            setError(error, QCoreApplication::translate("mbloop::Scenario",
                                                        "pid.mode: must be \"manual\", \"auto\" or \"relay\""));
            return false;
        }
        scenario.autoMode = m == QStringLiteral("auto");
        scenario.relayMode = m == QStringLiteral("relay");
    }
    const QJsonValue action = obj.value(QStringLiteral("action"));
    if (!action.isUndefined()) {
        const QString a = action.isString() ? action.toString() : QString();
        if (a != QStringLiteral("reverse") && a != QStringLiteral("direct")) {
            setError(error, QCoreApplication::translate("mbloop::Scenario", "pid.action: must be \"reverse\" or \"direct\""));
            return false;
        }
        pid.reverse = a == QStringLiteral("reverse");
    }
    return true;
}

bool readState(const QJsonObject &root, Scenario &scenario, QString *error)
{
    QJsonObject obj;
    bool present = false;
    if (!readObject(root, QStringLiteral("state"), obj, present, error))
        return false;
    if (!present)
        return true;
    const QString prefix = QStringLiteral("state.");
    if (!checkKeys(obj,
                   scenario.process == ProcessKind::Level
                       ? QStringList{QStringLiteral("levelPct"), QStringLiteral("outPct"),
                                     QStringLiteral("spPct"), QStringLiteral("stemPct")}
                       : QStringList{QStringLiteral("outPct"), QStringLiteral("spPct"),
                                     QStringLiteral("stemPct")},
                   prefix, error)) {
        return false;
    }
    Scenario::State state;
    if (!readRange(obj, QStringLiteral("levelPct"), prefix, 0, 99, state.levelPct, error)
        || !readRange(obj, QStringLiteral("outPct"), prefix, 0, 100, state.outPct, error)
        || !readRange(obj, QStringLiteral("spPct"), prefix, 0, 100, state.spPct, error)
        || !readRange(obj, QStringLiteral("stemPct"), prefix, 0, 100, state.stemPct, error)) {
        return false;
    }
    scenario.state = state;
    return true;
}

} // namespace

QByteArray scenarioToJson(const Scenario &scenario)
{
    const LoopParams &p = scenario.params;
    const bool level = scenario.process == ProcessKind::Level;
    QJsonObject settings{
        {QStringLiteral("pumpSpeedPct"), p.pumpSpeedPct},
        {QStringLiteral("hvOpeningPct"), p.hvOpeningPct},
        {QStringLiteral("deadTimeS"), p.deadTimeS},
        {QStringLiteral("ltNoisePct"), p.ltNoisePct},
        {QStringLiteral("ltDampingS"), p.ltDampingS},
        {QStringLiteral("fcvStrokeS"), p.fcvStrokeS},
        {QStringLiteral("speedFactor"), scenario.speedFactor},
    };
    if (!level) {
        settings = QJsonObject{{QStringLiteral("speedFactor"), scenario.speedFactor}};
        for (const ParamSpec &spec : createProcess(scenario.process)->paramSpecs())
            settings.insert(spec.key, scenario.processSettings.value(spec.key, spec.defaultValue));
    } else if (p.outletMode == OutletMode::Pump) {
        settings.insert(QStringLiteral("outlet"),
                        QJsonObject{{QStringLiteral("mode"), QStringLiteral("pump")},
                                    {QStringLiteral("flowLpm"), p.outletPumpLpm}});
    }
    QJsonObject root{
        {QStringLiteral("format"), QStringLiteral("modbus-loop-scenario")},
        {QStringLiteral("version"), static_cast<qint64>(kScenarioVersion)},
        {QStringLiteral("settings"), settings},
    };
    if (!level)
        root.insert(QStringLiteral("process"), processId(scenario.process));
    QJsonObject pid{
        {QStringLiteral("mode"), scenario.relayMode  ? QStringLiteral("relay")
                                 : scenario.autoMode ? QStringLiteral("auto")
                                                     : QStringLiteral("manual")},
        {QStringLiteral("kp"), scenario.pid.kp},
        {QStringLiteral("tiS"), scenario.pid.tiS},
        {QStringLiteral("tdS"), scenario.pid.tdS},
        {QStringLiteral("action"), scenario.pid.reverse ? QStringLiteral("reverse") : QStringLiteral("direct")},
    };
    if (scenario.relayMode || scenario.relay != RelaySettings{}) {
        pid.insert(QStringLiteral("relayD"), scenario.relay.dPct);
        pid.insert(QStringLiteral("relayH"), scenario.relay.hPct);
    }
    root.insert(QStringLiteral("pid"), pid);
    if (scenario.state) {
        const Scenario::State &s = *scenario.state;
        QJsonObject state{
            {QStringLiteral("outPct"), s.outPct},
            {QStringLiteral("spPct"), s.spPct},
            {QStringLiteral("stemPct"), s.stemPct},
        };
        if (level)
            state.insert(QStringLiteral("levelPct"), s.levelPct);
        root.insert(QStringLiteral("state"), state);
    }
    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}

std::optional<Scenario> scenarioFromJson(const QByteArray &json, QString *error)
{
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        setError(error, QCoreApplication::translate("mbloop::Scenario", "Invalid JSON: %1").arg(parseError.errorString()));
        return std::nullopt;
    }
    if (!doc.isObject()) {
        setError(error, QCoreApplication::translate("mbloop::Scenario", "Invalid scenario: top-level value must be a JSON object"));
        return std::nullopt;
    }
    const QJsonObject root = doc.object();

    if (root.value(QStringLiteral("format")).toString() != QStringLiteral("modbus-loop-scenario")) {
        setError(error, QCoreApplication::translate("mbloop::Scenario", "Not a loop scenario: \"format\" must be \"modbus-loop-scenario\""));
        return std::nullopt;
    }
    const QJsonValue versionValue = root.value(QStringLiteral("version"));
    if (versionValue.isUndefined()) {
        setError(error, QCoreApplication::translate("mbloop::Scenario", "Invalid scenario: \"version\" is missing"));
        return std::nullopt;
    }
    const double version = versionValue.toDouble();
    if (!versionValue.isDouble() || std::trunc(version) != version) {
        setError(error, QCoreApplication::translate("mbloop::Scenario", "Invalid scenario: \"version\" must be an integer"));
        return std::nullopt;
    }
    if (version != static_cast<double>(kScenarioVersion)) {
        setError(error, QCoreApplication::translate("mbloop::Scenario", "Unsupported scenario version %1 (expected %2)")
                            .arg(QString::number(version, 'f', 0))
                            .arg(kScenarioVersion));
        return std::nullopt;
    }
    if (!checkKeys(root,
                   {QStringLiteral("format"), QStringLiteral("version"),
                    QStringLiteral("settings"), QStringLiteral("pid"), QStringLiteral("state"),
                    QStringLiteral("process"), QStringLiteral("strategy")},
                   QString(), error)) {
        return std::nullopt;
    }

    Scenario scenario;
    if (!readProcessAndStrategy(root, scenario, error))
        return std::nullopt;
    const bool settingsOk = scenario.process == ProcessKind::Level
                                ? readSettings(root, scenario, error)
                                : readProcessSettings(root, scenario, error);
    if (!settingsOk || !readPid(root, scenario, error) || !readState(root, scenario, error))
        return std::nullopt;
    return scenario;
}

bool saveScenario(const QString &path, const Scenario &scenario, QString *error)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        setError(error, QCoreApplication::translate("mbloop::Scenario", "Cannot write \"%1\": %2").arg(path, file.errorString()));
        return false;
    }
    const QByteArray json = scenarioToJson(scenario);
    if (file.write(json) != json.size()) {
        setError(error, QCoreApplication::translate("mbloop::Scenario", "Cannot write \"%1\": %2").arg(path, file.errorString()));
        return false;
    }
    if (!file.commit()) {
        setError(error, QCoreApplication::translate("mbloop::Scenario", "Cannot save \"%1\": %2").arg(path, file.errorString()));
        return false;
    }
    return true;
}

std::optional<Scenario> loadScenario(const QString &path, QString *error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        setError(error, QCoreApplication::translate("mbloop::Scenario", "Cannot open \"%1\": %2").arg(path, file.errorString()));
        return std::nullopt;
    }
    const QByteArray json = file.readAll();
    if (file.error() != QFile::NoError) {
        setError(error, QCoreApplication::translate("mbloop::Scenario", "Cannot read \"%1\": %2").arg(path, file.errorString()));
        return std::nullopt;
    }
    QString parseError;
    std::optional<Scenario> scenario = scenarioFromJson(json, &parseError);
    if (!scenario)
        setError(error, QStringLiteral("%1: %2").arg(path, parseError));
    return scenario;
}

void applyScenario(LoopModel &model, const Scenario &scenario)
{
    model.setParams(scenario.params);
    model.setAuto(false);
    model.setPid(scenario.pid);
    model.setRelay(scenario.relay);
    double resetOut = 50.0;
    if (scenario.params.outletMode == OutletMode::Pump) {
        const double balance = LoopModel::balancingOutPct(scenario.params);
        if (!std::isnan(balance))
            resetOut = std::clamp(balance, 0.0, 100.0);
    }
    model.reset(scenario.params, resetOut);
    if (scenario.state) {
        const Scenario::State &s = *scenario.state;
        model.setLevelM(s.levelPct / 100.0 * loop101::kTankHeightM);
        model.setOut(s.outPct);
        model.setSp(s.spPct);
        model.setStemPct(s.stemPct);
        model.fillPipe();
    }
    model.setAuto(scenario.autoMode); // bumpless: OUT stays as set above
    model.setRelayOn(scenario.relayMode && !scenario.autoMode); // bias = OUT as set above
}

void applyScenario(ControlLoop &loop, const Scenario &scenario)
{
    if (auto *level = dynamic_cast<LoopModel *>(&loop)) {
        applyScenario(*level, scenario);
        return;
    }
    ProcessModel &process = loop.process();
    loop.setAuto(false);
    for (const ParamSpec &spec : process.paramSpecs())
        process.setParam(spec.key, scenario.processSettings.value(spec.key, spec.defaultValue));
    loop.setPid(scenario.pid);
    loop.setRelay(scenario.relay);
    loop.reset(scenario.state ? std::clamp(scenario.state->outPct, 0.0, 100.0) : 50.0);
    if (scenario.state) {
        const Scenario::State &s = *scenario.state;
        loop.setSp(s.spPct);
        loop.setOut(s.outPct);
        process.setStemPct(0, s.stemPct);
    }
    loop.setAuto(scenario.autoMode); // bumpless: OUT stays as set above
    loop.setRelayOn(scenario.relayMode && !scenario.autoMode); // bias = OUT as set above
}

} // namespace mbloop
