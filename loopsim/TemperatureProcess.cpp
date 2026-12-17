#include "TemperatureProcess.h"

#include <QCoreApplication>

#include <algorithm>
#include <cmath>
#include <limits>

namespace mbloop {

using namespace loop301;

namespace {

/// Steam valve coefficient: steam mass flow in kg/s per bar of supply pressure at full opening
/// (f = 1). Chosen so that, with the default settings (3 bar, 20 L/min, 15 degC inlet, linear
/// valve), OUT 50 % gives about 56 degC and OUT 100 % about 98 degC: at 100 % the steam flow is
/// 0.0525 kg/s (189 kg/h) and releases 115.5 kW, which heats 20 L/min by 83 K.
constexpr double kSteamCs = 0.0175;

double clampd(double v, double lo, double hi)
{
    if (std::isnan(v))
        return lo; // a NaN setting or command must not poison the state
    return std::clamp(v, lo, hi);
}

TemperatureParams clampedParams(TemperatureParams p)
{
    p.inletTempC = clampd(p.inletTempC, 0.0, 50.0);
    p.throughFlowLpm = clampd(p.throughFlowLpm, 5.0, 40.0);
    p.steamPressureBar = clampd(p.steamPressureBar, 0.0, 6.0);
    p.strokeS = clampd(p.strokeS, 0.0, 60.0);
    p.coilLagS = clampd(p.coilLagS, 0.0, 120.0);
    p.thermowellS = clampd(p.thermowellS, 0.0, 60.0);
    p.ttNoisePct = clampd(p.ttNoisePct, 0.0, 5.0);
    return p;
}

/// Inherent characteristic f(y), y = stem / 100.
double valveFactor(ValveCharacteristic c, double stemPct)
{
    const double y = clampd(stemPct, 0.0, 100.0) / 100.0;
    if (c == ValveCharacteristic::Linear)
        return y;
    return y <= 0.0 ? 0.0 : std::pow(kRangeability, y - 1.0);
}

/// Steam heat in W for a stem position.
double steamHeatW(const TemperatureParams &p, double stemPct)
{
    return kSteamCs * valveFactor(p.characteristic, stemPct) * p.steamPressureBar * kLatentHeatJkg;
}

/// Steady water temperature without the boiling clamp.
double steadyUnclampedC(const TemperatureParams &p, double stemPct)
{
    const double flowKgS = p.throughFlowLpm / 60.0;
    return p.inletTempC + steamHeatW(p, stemPct) / (flowKgS * kWaterCpJkgK);
}

double tempToPct(double tempC) { return 100.0 * (tempC - kTtRangeLoC) / (kTtRangeHiC - kTtRangeLoC); }

QString degCText() { return QString::fromUtf8("\xC2\xB0" "C"); }

} // namespace

TemperatureProcess::TemperatureProcess(quint32 seed) : m_rng(seed) { reset(50.0); }

const TemperatureParams &TemperatureProcess::params() const { return m_params; }
void TemperatureProcess::setParams(const TemperatureParams &params) { m_params = clampedParams(params); }
const TemperatureState &TemperatureProcess::state() const { return m_state; }

double TemperatureProcess::steadyTempC(const TemperatureParams &params, double stemPct)
{
    return clampd(steadyUnclampedC(clampedParams(params), stemPct), 0.0, kBoilingC);
}

ProcessKind TemperatureProcess::kind() const { return ProcessKind::Temperature; }
const char *TemperatureProcess::title() const { return QT_TRANSLATE_NOOP("mbloop::Process", "Temperature loop 301"); }
QString TemperatureProcess::regulatorTag() const { return QStringLiteral("TIC-301"); }

QList<ParamSpec> TemperatureProcess::paramSpecs() const
{
    const TemperatureParams d;
    QList<ParamSpec> specs;
    auto add = [&specs](const char *key, const char *label, const QString &unit, double min, double max,
                        double def, double step, int decimals, int slot, bool inWindow) {
        ParamSpec s;
        s.key = QString::fromLatin1(key);
        s.label = label;
        s.unit = unit;
        s.min = min;
        s.max = max;
        s.defaultValue = def;
        s.sliderStep = step;
        s.decimals = decimals;
        s.disturbanceSlot = slot;
        s.inWindow = inWindow;
        specs.append(s);
    };
    add("inletTempC", QT_TRANSLATE_NOOP("mbloop::Process", "Inlet temperature"), degCText(), 0.0, 50.0,
        d.inletTempC, 0.5, 1, 0, true);
    add("throughFlowLpm", QT_TRANSLATE_NOOP("mbloop::Process", "Through-flow"), QStringLiteral("L/min"),
        5.0, 40.0, d.throughFlowLpm, 0.5, 1, 1, true);
    add("steamPressureBar", QT_TRANSLATE_NOOP("mbloop::Process", "Steam pressure"), QStringLiteral("bar"),
        0.0, 6.0, d.steamPressureBar, 0.1, 1, 2, true);
    {
        ParamSpec s;
        s.key = QStringLiteral("valveCharacteristic");
        s.label = QT_TRANSLATE_NOOP("mbloop::Process", "TV-301 characteristic");
        s.min = 0.0;
        s.max = 1.0;
        s.defaultValue = 0.0;
        s.choices = {QT_TRANSLATE_NOOP("mbloop::Process", "Linear"),
                     QT_TRANSLATE_NOOP("mbloop::Process", "Equal percentage")};
        s.inWindow = true;
        specs.append(s);
    }
    add("strokeS", QT_TRANSLATE_NOOP("mbloop::Process", "TV-301 stroke time"), QStringLiteral("s"), 0.0,
        60.0, d.strokeS, 0.1, 1, -1, false);
    add("coilLagS", QT_TRANSLATE_NOOP("mbloop::Process", "Coil lag"), QStringLiteral("s"), 0.0, 120.0,
        d.coilLagS, 0.5, 1, -1, false);
    add("thermowellS", QT_TRANSLATE_NOOP("mbloop::Process", "Thermowell lag"), QStringLiteral("s"), 0.0,
        60.0, d.thermowellS, 0.5, 1, -1, false);
    add("ttNoisePct", QT_TRANSLATE_NOOP("mbloop::Process", "TT-301 noise"), QStringLiteral("%"), 0.0, 5.0,
        d.ttNoisePct, 0.01, 2, -1, false);
    return specs;
}

double TemperatureProcess::param(const QString &key) const
{
    if (key == QLatin1String("inletTempC"))
        return m_params.inletTempC;
    if (key == QLatin1String("throughFlowLpm"))
        return m_params.throughFlowLpm;
    if (key == QLatin1String("steamPressureBar"))
        return m_params.steamPressureBar;
    if (key == QLatin1String("valveCharacteristic"))
        return m_params.characteristic == ValveCharacteristic::EqualPercentage ? 1.0 : 0.0;
    if (key == QLatin1String("strokeS"))
        return m_params.strokeS;
    if (key == QLatin1String("coilLagS"))
        return m_params.coilLagS;
    if (key == QLatin1String("thermowellS"))
        return m_params.thermowellS;
    if (key == QLatin1String("ttNoisePct"))
        return m_params.ttNoisePct;
    return std::numeric_limits<double>::quiet_NaN();
}

bool TemperatureProcess::setParam(const QString &key, double value)
{
    TemperatureParams p = m_params;
    if (key == QLatin1String("inletTempC"))
        p.inletTempC = value;
    else if (key == QLatin1String("throughFlowLpm"))
        p.throughFlowLpm = value;
    else if (key == QLatin1String("steamPressureBar"))
        p.steamPressureBar = value;
    else if (key == QLatin1String("valveCharacteristic"))
        p.characteristic = std::round(clampd(value, 0.0, 1.0)) >= 1.0 ? ValveCharacteristic::EqualPercentage
                                                                      : ValveCharacteristic::Linear;
    else if (key == QLatin1String("strokeS"))
        p.strokeS = value;
    else if (key == QLatin1String("coilLagS"))
        p.coilLagS = value;
    else if (key == QLatin1String("thermowellS"))
        p.thermowellS = value;
    else if (key == QLatin1String("ttNoisePct"))
        p.ttNoisePct = value;
    else
        return false;
    setParams(p);
    return true;
}

QList<MeasurementInfo> TemperatureProcess::measurements() const
{
    MeasurementInfo m;
    m.tag = QStringLiteral("TT-301");
    m.rangeLo = kTtRangeLoC;
    m.rangeHi = kTtRangeHiC;
    m.unit = degCText();
    m.decimals = 1;
    return {m};
}

double TemperatureProcess::measurementPct(int) const { return m_state.pvPct; }

QList<ActuatorInfo> TemperatureProcess::actuators() const
{
    ActuatorInfo a;
    a.tag = QStringLiteral("TV-301");
    a.failClosed = true;
    return {a};
}

void TemperatureProcess::setCommand(int, double pct) { m_state.commandPct = clampd(pct, 0.0, 100.0); }
double TemperatureProcess::command(int) const { return m_state.commandPct; }
double TemperatureProcess::stemPct(int) const { return m_state.stemPct; }
void TemperatureProcess::setStemPct(int, double pct) { m_state.stemPct = clampd(pct, 0.0, 100.0); }
double TemperatureProcess::stepS() const { return kStepS; }

void TemperatureProcess::step()
{
    TemperatureState &st = m_state;
    const TemperatureParams &p = m_params;

    // Stem moves toward the command at the stroke rate.
    if (p.strokeS <= 0.0) {
        st.stemPct = st.commandPct;
    } else {
        const double maxMove = 100.0 / p.strokeS * kStepS;
        st.stemPct += std::clamp(st.commandPct - st.stemPct, -maxMove, maxMove);
    }
    st.stemPct = clampd(st.stemPct, 0.0, 100.0);

    // Steam, coil lag.
    const double qsW = steamHeatW(p, st.stemPct);
    st.steamFlowKgH = kSteamCs * valveFactor(p.characteristic, st.stemPct) * p.steamPressureBar * 3600.0;
    st.steamHeatKw = qsW / 1000.0;
    double qcW = st.coilHeatKw * 1000.0;
    if (p.coilLagS <= 0.0)
        qcW = qsW;
    else
        qcW += (qsW - qcW) * (1.0 - std::exp(-kStepS / p.coilLagS));
    st.coilHeatKw = qcW / 1000.0;

    // Stirred tank energy balance (explicit Euler); 1 L of water = 1 kg.
    const double flowKgS = p.throughFlowLpm / 60.0;
    double t = st.tankTempC;
    t += (flowKgS * (p.inletTempC - t) + qcW / kWaterCpJkgK) / kTankVolumeL * kStepS;
    st.boiling = t >= kBoilingC;
    t = clampd(t, 0.0, kBoilingC);
    st.tankTempC = t;
    st.inletTempC = p.inletTempC;

    // Plug-flow pipe: the new water enters, the same volume leaves at the other end.
    m_pipe.emplace_back(t, flowKgS * kStepS);
    double leaving = flowKgS * kStepS;
    while (leaving > 1e-15 && m_pipe.size() > 1) {
        auto &front = m_pipe.front();
        if (front.second <= leaving) {
            leaving -= front.second;
            m_pipe.pop_front();
        } else {
            front.second -= leaving;
            leaving = 0.0;
        }
    }
    st.sensorTempC = m_pipe.front().first;
    st.pipeDelayS = kPipeVolumeL / flowKgS;

    // Sensor noise enters before the thermowell lag (as for LT-101).
    const int noiseEvery = static_cast<int>(std::llround(kNoisePeriodS / kStepS));
    if (++m_noiseSteps >= noiseEvery) {
        m_noiseSteps = 0;
        const double u = static_cast<double>(m_rng()) / 4294967296.0; // [0, 1)
        m_noisePct = p.ttNoisePct * (2.0 * u - 1.0);
    }
    const double target = tempToPct(st.sensorTempC) + m_noisePct;
    if (p.thermowellS <= 0.0)
        m_lagPct = target;
    else
        m_lagPct += (target - m_lagPct) * (1.0 - std::exp(-kStepS / p.thermowellS));
    st.pvPct = clampd(m_lagPct, 0.0, 100.0);

    st.timeS += kStepS;
}

double TemperatureProcess::timeS() const { return m_state.timeS; }

void TemperatureProcess::reset(double outPct)
{
    outPct = clampd(outPct, 0.0, 100.0);
    m_state = TemperatureState{};
    TemperatureState &st = m_state;
    st.commandPct = outPct;
    st.stemPct = outPct;

    const double qsW = steamHeatW(m_params, outPct);
    st.steamFlowKgH = kSteamCs * valveFactor(m_params.characteristic, outPct) * m_params.steamPressureBar * 3600.0;
    st.steamHeatKw = qsW / 1000.0;
    st.coilHeatKw = st.steamHeatKw;
    const double unclamped = steadyUnclampedC(m_params, outPct);
    st.boiling = unclamped > kBoilingC;
    st.tankTempC = clampd(unclamped, 0.0, kBoilingC);
    st.sensorTempC = st.tankTempC;
    st.inletTempC = m_params.inletTempC;
    st.pipeDelayS = kPipeVolumeL / (m_params.throughFlowLpm / 60.0);

    m_pipe.clear();
    m_pipe.emplace_back(st.tankTempC, kPipeVolumeL);
    m_lagPct = tempToPct(st.tankTempC);
    m_noisePct = 0.0;
    m_noiseSteps = 0;
    st.pvPct = clampd(m_lagPct, 0.0, 100.0);
}

double TemperatureProcess::resetSpPct(double outPct) const
{
    return clampd(tempToPct(steadyTempC(m_params, outPct)), 0.0, 100.0);
}

double TemperatureProcess::steadyPvPct(double outPct) const
{
    return tempToPct(steadyTempC(m_params, outPct));
}

QList<StateValue> TemperatureProcess::stateValues() const
{
    const TemperatureState &s = m_state;
    const QString degC = degCText();
    QList<StateValue> v;
    auto add = [&v](const char *key, const char *label, double value, const QString &unit, int decimals) {
        StateValue sv;
        sv.key = QString::fromLatin1(key);
        sv.label = label;
        sv.value = value;
        sv.unit = unit;
        sv.decimals = decimals;
        v.append(sv);
    };
    add("tankTempC", QT_TRANSLATE_NOOP("mbloop::Process", "Tank temperature"), s.tankTempC, degC, 1);
    add("sensorTempC", QT_TRANSLATE_NOOP("mbloop::Process", "Temperature at TT-301"), s.sensorTempC, degC, 1);
    add("steamFlowKgH", QT_TRANSLATE_NOOP("mbloop::Process", "Steam flow"), s.steamFlowKgH, QStringLiteral("kg/h"), 1);
    add("steamHeatKw", QT_TRANSLATE_NOOP("mbloop::Process", "Steam heat"), s.steamHeatKw, QStringLiteral("kW"), 1);
    add("coilHeatKw", QT_TRANSLATE_NOOP("mbloop::Process", "Heat to the water"), s.coilHeatKw, QStringLiteral("kW"), 1);
    add("pipeDelayS", QT_TRANSLATE_NOOP("mbloop::Process", "Pipe delay"), s.pipeDelayS, QStringLiteral("s"), 1);
    add("inletTempC", QT_TRANSLATE_NOOP("mbloop::Process", "Inlet temperature"), s.inletTempC, degC, 1);
    return v;
}

} // namespace mbloop
