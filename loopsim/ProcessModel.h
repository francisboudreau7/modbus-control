#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include <memory>

namespace mbloop {

/// The processes the simulator can run (one at a time). Ids are used in scenario files
/// ("process") and on the command line (--loop).
enum class ProcessKind {
    Level,       ///< "level": level loop 101 (LT-101, LIC-101, FCV-101), the default
    Flow,        ///< "flow": flow loop 201 (FT-201, FIC-201, FCV-201)
    Temperature  ///< "temperature": temperature loop 301 (TT-301, TIC-301, TV-301)
};

/// "level", "flow" or "temperature".
QString processId(ProcessKind kind);
/// Inverse of processId (exact, lower case); false for an unknown id (kind unchanged).
bool processKindFromId(const QString &id, ProcessKind *kind);

/// One setting of a process: a window slider (or combo), a scenario key and, for a disturbance,
/// a Modbus holding register pair.
struct ParamSpec {
    QString key;            ///< scenario "settings" key, e.g. "pumpSpeedPct"
    const char *label = ""; ///< English label, translated with
                            ///< QCoreApplication::translate("mbloop::Process", label)
                            ///< (mark it with QT_TRANSLATE_NOOP("mbloop::Process", ...))
    QString unit;           ///< "%", "L/min", "°C", "bar", "s" (not translated); empty for a choice
    double min = 0.0;
    double max = 100.0;
    double defaultValue = 0.0;
    double sliderStep = 1.0; ///< slider resolution in the unit
    int decimals = 0;        ///< shown decimals
    /// Choice setting (e.g. valve characteristic): the value is the index 0..choices.size()-1,
    /// shown as a combo with these English texts (translated like `label`); empty for a number.
    QList<const char *> choices;
    /// Shown in the window's bottom bar (sliders / combos). Settings without it are set from
    /// scenario files only (e.g. noise, damping, dead time).
    bool inWindow = true;
    /// Disturbance slot 0..2 = holding registers 9-10 / 11-12 / 13-14 (1-based), -1 = none.
    /// Disturbances are writable by Modbus clients in every regulator mode.
    int disturbanceSlot = -1;
    /// Object name of the window control (tests), e.g. "pumpSlider"; empty = "param-" + key.
    QString objectName;
};

/// A transmitter: its PV goes to the regulator and to Modbus as 0..100 % of its range.
struct MeasurementInfo {
    QString tag;  ///< "LT-101", "FT-201", "TT-301"
    double rangeLo = 0.0;
    double rangeHi = 100.0;
    QString unit; ///< "%", "L/min", "°C"
    int decimals = 1;
};

/// A final control element driven by a regulator command 0..100 %.
struct ActuatorInfo {
    QString tag;            ///< "FCV-101", "FCV-201", "TV-301"
    bool failClosed = true; ///< shown as "FC" (or "FO") under the actuator
};

/// One line of the "process data" panel and of tests: a named physical value.
struct StateValue {
    QString key;            ///< stable id for tests, e.g. "flowLpm"
    const char *label = ""; ///< English, translated like ParamSpec::label
    double value = 0.0;
    QString unit;
    int decimals = 1;
};

/// A simulated process: transmitters, final control elements and the physics in between.
/// Pure computation, deterministic for a given seed. No regulator inside: ControlLoop runs the
/// regulator(s) and passes their outputs as actuator commands.
///
/// Time: step() advances by stepS() of simulation time with the current commands. The loop calls
/// it repeatedly and runs the regulators every kRegulatorPeriodS (ControlLoop.h), so stepS() must
/// divide kRegulatorPeriodS exactly (0.010 s for the three processes).
///
/// 1.4.2: one measurement and one actuator per process. The lists exist for 1.4.3 (cascade:
/// a second measurement, the slave's PV; split range: a second actuator).
class ProcessModel
{
public:
    virtual ~ProcessModel() = default;

    virtual ProcessKind kind() const = 0;
    /// "Level loop 101", "Flow loop 201", "Temperature loop 301" (English, translated with
    /// QCoreApplication::translate("mbloop::Process", ...)).
    virtual const char *title() const = 0;
    /// Regulator tag: "LIC-101", "FIC-201", "TIC-301".
    virtual QString regulatorTag() const = 0;

    virtual QList<ParamSpec> paramSpecs() const = 0;
    /// Current value of a setting (NaN for an unknown key).
    virtual double param(const QString &key) const = 0;
    /// Sets a setting, clamped to its range (a choice: rounded to an index). False for an unknown
    /// key. Does not touch the state (except what the physics derives from it on the next step).
    virtual bool setParam(const QString &key, double value) = 0;

    virtual QList<MeasurementInfo> measurements() const = 0;
    /// Transmitter output in % of its range, noise and damping included, clamped 0..100.
    virtual double measurementPct(int index) const = 0;

    virtual QList<ActuatorInfo> actuators() const = 0;
    virtual void setCommand(int index, double pct) = 0; ///< regulator output, clamped 0..100
    virtual double command(int index) const = 0;
    virtual double stemPct(int index) const = 0;        ///< actual valve position 0..100
    virtual void setStemPct(int index, double pct) = 0; ///< scenario load (clamped)

    virtual double stepS() const = 0;
    virtual void step() = 0;
    virtual double timeS() const = 0; ///< simulation time since reset

    /// Initial state for command 0 = `outPct`: stems at the command, the physics at the steady
    /// state for it (or, without one, a documented starting point), transmitter lags settled,
    /// noise 0, time 0.
    virtual void reset(double outPct) = 0;
    /// After reset(outPct): the SP the regulator starts with (flow and temperature: the PV; level:
    /// OUT, or 50 % with the pumped outlet).
    virtual double resetSpPct(double outPct) const = 0;
    /// Steady transmitter output (% of range, no noise, not clamped) for command 0 = `outPct` and
    /// the current settings; NaN when there is no single steady state (integrating process).
    virtual double steadyPvPct(double outPct) const = 0;

    /// Values for the process-data panel and tests.
    virtual QList<StateValue> stateValues() const = 0;
};

/// New process of `kind` with its default settings, reset at OUT 50 %.
std::unique_ptr<ProcessModel> createProcess(ProcessKind kind, quint32 seed = 1);

} // namespace mbloop
