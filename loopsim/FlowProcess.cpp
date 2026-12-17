#include "FlowProcess.h"

#include <QCoreApplication>

#include <algorithm>
#include <cmath>
#include <limits>

namespace mbloop {

using namespace loop201;

namespace {

// Hydraulic constants, in bar and L/min (the equations of FlowProcess.h are homogeneous, so the
// unit of q does not matter as long as all coefficients agree).
//
// They are chosen so that, with the default settings (pump 100 %, HV-202 100 % open, equal
// percentage valve R = 50), OUT 50 % gives about 100 L/min and OUT 100 % about 180 L/min:
//   q*^2 = p0 / (kp + kl0 + 1 / (Cv f)^2)
//   OUT 100 %: f = 1      -> 180^2 = p0 / (kLine + 1 / Cv^2)
//   OUT  50 %: f = 0.1414 -> 100^2 = p0 / (kLine + 50 / Cv^2)        with kLine = kp + kl0.
constexpr double kShutoffHeadBar = 3.0;      ///< p0: pump discharge pressure at zero flow, full speed
constexpr double kPumpSlope = 4.0e-5;        ///< kp: pump curve droop, bar / (L/min)^2
constexpr double kLineResistance = 4.836e-5; ///< kl0: line + orifice + HV-202 fully open, bar / (L/min)^2
constexpr double kValveCv = 486.0;           ///< Cv: FCV-201 flow at f = 1 and 1 bar, L/min / sqrt(bar)

double clampd(double v, double lo, double hi)
{
    if (std::isnan(v))
        return lo;
    return std::clamp(v, lo, hi);
}

FlowParams clampedParams(const FlowParams &p)
{
    FlowParams c;
    c.pumpSpeedPct = clampd(p.pumpSpeedPct, 0.0, 100.0);
    c.hvOpeningPct = clampd(p.hvOpeningPct, 0.0, 100.0);
    c.characteristic = p.characteristic == ValveCharacteristic::Linear ? ValveCharacteristic::Linear
                                                                       : ValveCharacteristic::EqualPercentage;
    c.stictionPct = clampd(p.stictionPct, 0.0, 5.0);
    c.strokeS = clampd(p.strokeS, 0.0, 30.0);
    c.deadTimeS = clampd(p.deadTimeS, 0.0, 5.0);
    c.ftNoisePct = clampd(p.ftNoisePct, 0.0, 5.0);
    c.ftDampingS = clampd(p.ftDampingS, 0.0, 10.0);
    return c;
}

std::size_t delaySteps(double deadTimeS)
{
    return static_cast<std::size_t>(std::llround(deadTimeS / kStepS));
}

/// Inherent characteristic f(y), y = stem / 100. Equal percentage is shut tight at 0.
double valveF(ValveCharacteristic ch, double stemPct)
{
    const double y = std::clamp(stemPct, 0.0, 100.0) / 100.0;
    if (y <= 0.0)
        return 0.0;
    if (ch == ValveCharacteristic::Linear)
        return y;
    return std::pow(kRangeability, y - 1.0);
}

/// Line resistance kl(v): grows as 1 / v^2 when HV-202 closes (a throttling orifice); v = 0 is
/// handled by the callers (no flow).
double lineResistance(double hvOpeningPct)
{
    const double v = std::clamp(hvOpeningPct, 0.0, 100.0) / 100.0;
    return kLineResistance / (v * v);
}

} // namespace

FlowProcess::FlowProcess(quint32 seed) : m_rng(seed)
{
    reset(50.0);
}

void FlowProcess::resizeDelay(std::size_t n, double padValue)
{
    while (m_delay.size() > n)
        m_delay.pop_front();
    if (m_delay.size() < n) {
        const double pad = m_delay.empty() ? padValue : m_delay.front();
        m_delay.insert(m_delay.begin(), n - m_delay.size(), pad);
    }
}

void FlowProcess::refreshPv()
{
    m_state.pvPct = std::clamp(m_lagPct, 0.0, 100.0);
}

void FlowProcess::refreshPressures()
{
    const double s = m_params.pumpSpeedPct / 100.0;
    const double q = m_state.flowLpm;
    m_state.pumpPressureBar = std::max(0.0, s * s * kShutoffHeadBar - kPumpSlope * q * q);
    if (m_params.hvOpeningPct <= 0.0) {
        m_state.valveDpBar = m_state.pumpPressureBar; // closed downstream: the valve sees the pump
    } else {
        // What the pump delivers minus what the line takes; equals q^2 / (Cv f)^2 in steady state.
        m_state.valveDpBar = std::max(0.0, m_state.pumpPressureBar - lineResistance(m_params.hvOpeningPct) * q * q);
    }
}

const FlowParams &FlowProcess::params() const { return m_params; }

void FlowProcess::setParams(const FlowParams &params)
{
    m_params = clampedParams(params);
    m_state.steadyFlowLpm = steadyFlowLpm(m_params, m_state.stemPct);
    resizeDelay(delaySteps(m_params.deadTimeS), m_state.flowLpm);
    if (m_params.deadTimeS <= 0.0)
        m_delay.clear();
    refreshPressures();
}

const FlowState &FlowProcess::state() const { return m_state; }

double FlowProcess::steadyFlowLpm(const FlowParams &params, double stemPct)
{
    const FlowParams p = clampedParams(params);
    const double s = p.pumpSpeedPct / 100.0;
    const double f = valveF(p.characteristic, stemPct);
    if (s <= 0.0 || p.hvOpeningPct <= 0.0 || f <= 0.0)
        return 0.0;
    const double cvf = kValveCv * f;
    return s * std::sqrt(kShutoffHeadBar / (kPumpSlope + lineResistance(p.hvOpeningPct) + 1.0 / (cvf * cvf)));
}

ProcessKind FlowProcess::kind() const { return ProcessKind::Flow; }
const char *FlowProcess::title() const { return QT_TRANSLATE_NOOP("mbloop::Process", "Flow loop 201"); }
QString FlowProcess::regulatorTag() const { return QStringLiteral("FIC-201"); }

QList<ParamSpec> FlowProcess::paramSpecs() const
{
    const FlowParams d;
    QList<ParamSpec> specs;
    {
        ParamSpec s;
        s.key = QStringLiteral("pumpSpeedPct");
        s.label = QT_TRANSLATE_NOOP("mbloop::Process", "P-201 speed");
        s.unit = QStringLiteral("%");
        s.min = 0.0;
        s.max = 100.0;
        s.defaultValue = d.pumpSpeedPct;
        s.sliderStep = 1.0;
        s.decimals = 0;
        s.disturbanceSlot = 0;
        specs.append(s);
    }
    {
        ParamSpec s;
        s.key = QStringLiteral("hvOpeningPct");
        s.label = QT_TRANSLATE_NOOP("mbloop::Process", "HV-202 opening");
        s.unit = QStringLiteral("%");
        s.min = 0.0;
        s.max = 100.0;
        s.defaultValue = d.hvOpeningPct;
        s.sliderStep = 1.0;
        s.decimals = 0;
        s.disturbanceSlot = 1;
        specs.append(s);
    }
    {
        ParamSpec s;
        s.key = QStringLiteral("valveCharacteristic");
        s.label = QT_TRANSLATE_NOOP("mbloop::Process", "FCV-201 characteristic");
        s.min = 0.0;
        s.max = 1.0;
        s.defaultValue = d.characteristic == ValveCharacteristic::Linear ? 0.0 : 1.0;
        s.choices = {QT_TRANSLATE_NOOP("mbloop::Process", "Linear"),
                     QT_TRANSLATE_NOOP("mbloop::Process", "Equal percentage")};
        specs.append(s);
    }
    {
        ParamSpec s;
        s.key = QStringLiteral("stictionPct");
        s.label = QT_TRANSLATE_NOOP("mbloop::Process", "FCV-201 stiction");
        s.unit = QStringLiteral("%");
        s.min = 0.0;
        s.max = 5.0;
        s.defaultValue = d.stictionPct;
        s.sliderStep = 0.1;
        s.decimals = 1;
        specs.append(s);
    }
    auto numberSetting = [&specs](const char *key, const char *label, const QString &unit, double max,
                                  double def, double step, int decimals) {
        ParamSpec s;
        s.key = QString::fromLatin1(key);
        s.label = label;
        s.unit = unit;
        s.min = 0.0;
        s.max = max;
        s.defaultValue = def;
        s.sliderStep = step;
        s.decimals = decimals;
        s.inWindow = false;
        specs.append(s);
    };
    numberSetting("strokeS", QT_TRANSLATE_NOOP("mbloop::Process", "FCV-201 stroke time"),
                  QStringLiteral("s"), 30.0, d.strokeS, 0.1, 1);
    numberSetting("deadTimeS", QT_TRANSLATE_NOOP("mbloop::Process", "Dead time"), QStringLiteral("s"),
                  5.0, d.deadTimeS, 0.1, 1);
    numberSetting("ftNoisePct", QT_TRANSLATE_NOOP("mbloop::Process", "FT-201 noise"),
                  QStringLiteral("%"), 5.0, d.ftNoisePct, 0.01, 2);
    numberSetting("ftDampingS", QT_TRANSLATE_NOOP("mbloop::Process", "FT-201 damping"),
                  QStringLiteral("s"), 10.0, d.ftDampingS, 0.1, 1);
    return specs;
}

double FlowProcess::param(const QString &key) const
{
    if (key == QLatin1String("pumpSpeedPct"))
        return m_params.pumpSpeedPct;
    if (key == QLatin1String("hvOpeningPct"))
        return m_params.hvOpeningPct;
    if (key == QLatin1String("valveCharacteristic"))
        return m_params.characteristic == ValveCharacteristic::Linear ? 0.0 : 1.0;
    if (key == QLatin1String("stictionPct"))
        return m_params.stictionPct;
    if (key == QLatin1String("strokeS"))
        return m_params.strokeS;
    if (key == QLatin1String("deadTimeS"))
        return m_params.deadTimeS;
    if (key == QLatin1String("ftNoisePct"))
        return m_params.ftNoisePct;
    if (key == QLatin1String("ftDampingS"))
        return m_params.ftDampingS;
    return std::numeric_limits<double>::quiet_NaN();
}

bool FlowProcess::setParam(const QString &key, double value)
{
    FlowParams p = m_params;
    if (key == QLatin1String("pumpSpeedPct"))
        p.pumpSpeedPct = value;
    else if (key == QLatin1String("hvOpeningPct"))
        p.hvOpeningPct = value;
    else if (key == QLatin1String("valveCharacteristic"))
        p.characteristic = std::round(clampd(value, 0.0, 1.0)) >= 1.0 ? ValveCharacteristic::EqualPercentage
                                                                      : ValveCharacteristic::Linear;
    else if (key == QLatin1String("stictionPct"))
        p.stictionPct = value;
    else if (key == QLatin1String("strokeS"))
        p.strokeS = value;
    else if (key == QLatin1String("deadTimeS"))
        p.deadTimeS = value;
    else if (key == QLatin1String("ftNoisePct"))
        p.ftNoisePct = value;
    else if (key == QLatin1String("ftDampingS"))
        p.ftDampingS = value;
    else
        return false;
    setParams(p);
    return true;
}

QList<MeasurementInfo> FlowProcess::measurements() const
{
    MeasurementInfo m;
    m.tag = QStringLiteral("FT-201");
    m.rangeLo = 0.0;
    m.rangeHi = kFtRangeLpm;
    m.unit = QStringLiteral("L/min");
    m.decimals = 1;
    return {m};
}

double FlowProcess::measurementPct(int) const { return m_state.pvPct; }

QList<ActuatorInfo> FlowProcess::actuators() const
{
    ActuatorInfo a;
    a.tag = QStringLiteral("FCV-201");
    a.failClosed = true;
    return {a};
}

void FlowProcess::setCommand(int, double pct) { m_state.commandPct = clampd(pct, 0.0, 100.0); }
double FlowProcess::command(int) const { return m_state.commandPct; }
double FlowProcess::stemPct(int) const { return m_state.stemPct; }

void FlowProcess::setStemPct(int, double pct)
{
    m_state.stemPct = clampd(pct, 0.0, 100.0);
    m_slipTargetPct = std::nan("");
    m_state.steadyFlowLpm = steadyFlowLpm(m_params, m_state.stemPct);
}

double FlowProcess::stepS() const { return kStepS; }

void FlowProcess::step()
{
    FlowState &st = m_state;

    // FCV-201 stem. Without stiction it follows the command at the stroke rate (instantly with a
    // zero stroke time). With a dead band b > 0 it is stuck: it does not move until the command
    // differs from the stem by more than b, then it slips toward the command minus b / 2 on the
    // side it came from (at the stroke rate, so a slow valve stays slow) and sticks again there,
    // with b / 2 of the command still unfollowed. A command at an end stop (0 or 100 %) takes the
    // stem to the end stop (also from less than b away), so the valve still shuts. A PI loop in Auto therefore builds up,
    // slips, overshoots and builds up the other way: a limit cycle.
    double stemTarget = st.commandPct;
    if (m_params.stictionPct > 0.0) {
        const double err = st.commandPct - st.stemPct;
        // Where a slip in direction `dir` stops for the current command.
        const auto slipEnd = [&](double dir) {
            if (st.commandPct <= 0.0 || st.commandPct >= 100.0)
                return st.commandPct;
            return st.commandPct - dir * 0.5 * m_params.stictionPct;
        };
        if (!std::isnan(m_slipTargetPct)) {
            // Slipping: follow the command; stick again when it no longer pulls this way.
            const double dir = m_slipTargetPct >= st.stemPct ? 1.0 : -1.0;
            const double end = slipEnd(dir);
            m_slipTargetPct = (end - st.stemPct) * dir > 0.0 ? end : std::nan("");
        }
        // A command at an end stop pulls the stem there even from inside the dead band.
        const bool toEndStop = (st.commandPct <= 0.0 || st.commandPct >= 100.0) && err != 0.0;
        if (std::isnan(m_slipTargetPct) && (std::abs(err) > m_params.stictionPct || toEndStop))
            m_slipTargetPct = slipEnd(err > 0.0 ? 1.0 : -1.0);
        stemTarget = std::isnan(m_slipTargetPct) ? st.stemPct : m_slipTargetPct;
    } else {
        m_slipTargetPct = std::nan("");
    }
    if (m_params.strokeS <= 0.0) {
        st.stemPct = stemTarget;
    } else {
        const double maxMove = 100.0 / m_params.strokeS * kStepS;
        st.stemPct += std::clamp(stemTarget - st.stemPct, -maxMove, maxMove);
    }
    st.stemPct = std::clamp(st.stemPct, 0.0, 100.0);
    if (!std::isnan(m_slipTargetPct) && std::abs(st.stemPct - m_slipTargetPct) < 1e-9)
        m_slipTargetPct = std::nan(""); // the slip is over: stuck again

    // Steady flow for this stem and the fluid inertia (exact first-order step response).
    st.steadyFlowLpm = steadyFlowLpm(m_params, st.stemPct);
    st.flowLpm += (st.steadyFlowLpm - st.flowLpm) * (1.0 - std::exp(-kStepS / kFluidTauS));
    refreshPressures();

    // Transport delay.
    double delayed = st.flowLpm;
    const std::size_t n = delaySteps(m_params.deadTimeS);
    if (n == 0) {
        m_delay.clear();
    } else {
        resizeDelay(n, st.flowLpm);
        m_delay.push_back(st.flowLpm);
        delayed = m_delay.front();
        m_delay.pop_front();
    }

    // Noise enters before the transmitter damping, as on a real transmitter.
    const int noiseEvery = static_cast<int>(std::llround(kNoisePeriodS / kStepS));
    if (++m_noiseSteps >= noiseEvery) {
        m_noiseSteps = 0;
        const double u = static_cast<double>(m_rng()) / 4294967296.0; // [0, 1)
        m_noisePct = m_params.ftNoisePct * (2.0 * u - 1.0);
    }
    const double target = 100.0 * delayed / kFtRangeLpm + m_noisePct;
    if (m_params.ftDampingS <= 0.0)
        m_lagPct = target;
    else
        m_lagPct += (target - m_lagPct) * (1.0 - std::exp(-kStepS / m_params.ftDampingS));
    refreshPv();

    st.timeS += kStepS;
}

double FlowProcess::timeS() const { return m_state.timeS; }

void FlowProcess::reset(double outPct)
{
    outPct = clampd(outPct, 0.0, 100.0);
    m_state = FlowState{};
    m_state.commandPct = outPct;
    m_state.stemPct = outPct;
    m_slipTargetPct = std::nan("");
    m_state.steadyFlowLpm = steadyFlowLpm(m_params, outPct);
    m_state.flowLpm = m_state.steadyFlowLpm;
    refreshPressures();
    m_delay.assign(delaySteps(m_params.deadTimeS), m_state.flowLpm);
    m_lagPct = 100.0 * m_state.flowLpm / kFtRangeLpm;
    m_noisePct = 0.0;
    m_noiseSteps = 0;
    refreshPv();
}

double FlowProcess::resetSpPct(double) const { return m_state.pvPct; }

double FlowProcess::steadyPvPct(double outPct) const
{
    return 100.0 * steadyFlowLpm(m_params, clampd(outPct, 0.0, 100.0)) / kFtRangeLpm;
}

QList<StateValue> FlowProcess::stateValues() const
{
    const FlowState &s = m_state;
    QList<StateValue> v;
    auto add = [&v](const char *key, const char *label, double value, const char *unit, int decimals) {
        StateValue sv;
        sv.key = QString::fromLatin1(key);
        sv.label = label;
        sv.value = value;
        sv.unit = QString::fromLatin1(unit);
        sv.decimals = decimals;
        v.append(sv);
    };
    add("flowLpm", QT_TRANSLATE_NOOP("mbloop::Process", "Flow"), s.flowLpm, "L/min", 1);
    add("steadyFlowLpm", QT_TRANSLATE_NOOP("mbloop::Process", "Steady flow"), s.steadyFlowLpm, "L/min", 1);
    add("pumpPressureBar", QT_TRANSLATE_NOOP("mbloop::Process", "P-201 pressure"), s.pumpPressureBar, "bar", 2);
    add("valveDpBar", QT_TRANSLATE_NOOP("mbloop::Process", "FCV-201 pressure drop"), s.valveDpBar, "bar", 2);
    add("stemPct", QT_TRANSLATE_NOOP("mbloop::Process", "FCV-201 position"), s.stemPct, "%", 1);
    return v;
}

} // namespace mbloop
