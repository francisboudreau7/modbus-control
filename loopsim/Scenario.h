#pragma once

#include "ControlLoop.h"
#include "LoopModel.h"

#include <QByteArray>
#include <QMap>
#include <QString>

#include <optional>

namespace mbloop {

/// A saved loop: settings and, optionally, the state to start from.
struct Scenario {
    ProcessKind process = ProcessKind::Level; ///< 1.4.2: JSON "process" (see below)
    LoopParams params;                        ///< level loop settings (process Level)
    /// 1.4.2: flow / temperature settings by ParamSpec key (JSON "settings" of those processes);
    /// empty for the level loop.
    QMap<QString, double> processSettings;
    PidSettings pid;          ///< JSON "pid" (v1.3.1, see below)
    bool autoMode = false;    ///< JSON "pid.mode": "auto" | "manual" | "relay" ("auto" here)
    bool relayMode = false;   ///< JSON "pid.mode": "relay" (never together with autoMode)
    RelaySettings relay;      ///< JSON "pid.relayD" / "pid.relayH"
    double speedFactor = 1.0; ///< 1, 2 or 5 (1 = real time)
    /// When present, the loop starts from these values instead of the steady state at OUT 50 %.
    struct State {
        double levelPct = 50.0; ///< 0..99 (level loop only)
        double outPct = 50.0;   ///< 0..100
        double spPct = 50.0;    ///< 0..100
        double stemPct = 50.0;  ///< 0..100
        friend bool operator==(const State &, const State &) = default;
    };
    std::optional<State> state;
    friend bool operator==(const Scenario &, const Scenario &) = default;
};

/// JSON (.mbloop, UTF-8, indented):
/// { "format": "modbus-loop-scenario", "version": 1,
///   "settings": { "pumpSpeedPct": 100, "hvOpeningPct": 50, "deadTimeS": 2, "ltNoisePct": 0.05,
///                 "ltDampingS": 2, "fcvStrokeS": 5, "speedFactor": 1 },
///   "state": { "levelPct": 50, "outPct": 50, "spPct": 50, "stemPct": 50 } }   ("state" optional)
/// v1.3.1 (optional, additive): "pid": {"mode": "manual"|"auto", "kp": 1, "tiS": 30, "tdS": 0,
/// "action": "reverse"|"direct"}; ranges kp 0..100, tiS 0..3600, tdS 0..600; always written.
/// "pid.mode" also accepts "relay" (LIC-101 relay test, the bias being the OUT of the "state"); "pid"
/// may hold "relayD" (0..50) and "relayH" (0..10); they are written only when not the defaults (10,
/// 0.5) or when the mode is "relay".
/// "settings" may hold "outlet": {"mode": "valve"|"pump", "flowLpm": 0..300} (Pump outlet, an
/// integrating level; "flowLpm" is the pump flow in L/min, default 150); written only when the
/// mode is "pump", so files of a valve outlet are as before.
/// applyScenario also sets the PID settings and the mode (Auto entered bumplessly after the state).
/// Every key in "settings"/"state" is optional (defaults as in the structs); ranges: pump and HV
/// 0..100, deadTimeS 0..30, ltNoisePct 0..5, ltDampingS 0..60, fcvStrokeS 0..120, speedFactor one of
/// 1, 2, 5, levelPct 0..99, the others 0..100. Wrong format/version, unknown keys, wrong JSON
/// types or out-of-range values: nullopt and an error like "settings.deadTimeS: must be 0..30".
/// 1.4.2: "process": "level" | "flow" | "temperature" at the top level (optional, default "level";
/// written only when not "level", so level files are unchanged). For flow/temperature:
/// "settings" holds that process's ParamSpec keys (choices as their index; every key optional,
/// defaults from the spec; ranges from the spec, error "settings.<key>: must be <min>..<max>")
/// plus "speedFactor"; the level keys (and "outlet") are unknown keys there; "state" may hold
/// outPct, spPct, stemPct (levelPct is an unknown key; the loop restarts at the steady state for
/// outPct with the stem at stemPct, so a transient is not restored); "pid" as for the level loop. All keys of
/// the process are written. "strategy" is reserved: only "single" is accepted (and not written).
QByteArray scenarioToJson(const Scenario &scenario);
std::optional<Scenario> scenarioFromJson(const QByteArray &json, QString *error = nullptr);
/// File helpers; errors include the path.
bool saveScenario(const QString &path, const Scenario &scenario, QString *error = nullptr);
std::optional<Scenario> loadScenario(const QString &path, QString *error = nullptr);

/// Applies a scenario to a model: setParams, then reset(params, 50) and, when state is present,
/// setLevelM / setOut / setSp / setStemPct from it, then fillPipe(). With a Pump outlet and no
/// state the reset uses OUT = LoopModel::balancingOutPct (clamped 0..100) instead of 50, so the
/// level stays at 50 %. Then Auto or Relay (bias = OUT) is entered.
void applyScenario(LoopModel &model, const Scenario &scenario);
/// 1.4.2: any process (the loop must already run scenario.process; a LoopModel is handled as
/// above): settings by key, reset(50) or, with a state, reset(state.outPct) then SP, OUT and
/// stem from the state; then Auto or Relay.
void applyScenario(ControlLoop &loop, const Scenario &scenario);

} // namespace mbloop
