#include "LoopModel.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace mbloop {

namespace {

using namespace loop101;

double clampd(double v, double lo, double hi)
{
    if (std::isnan(v))
        return lo;
    return std::clamp(v, lo, hi);
}

LoopParams clampedParams(const LoopParams &p)
{
    LoopParams c;
    c.pumpSpeedPct = clampd(p.pumpSpeedPct, 0.0, 100.0);
    c.hvOpeningPct = clampd(p.hvOpeningPct, 0.0, 100.0);
    c.deadTimeS = clampd(p.deadTimeS, 0.0, 30.0);
    c.ltNoisePct = clampd(p.ltNoisePct, 0.0, 5.0);
    c.ltDampingS = clampd(p.ltDampingS, 0.0, 60.0);
    c.fcvStrokeS = clampd(p.fcvStrokeS, 0.0, 120.0);
    c.outletMode = p.outletMode == OutletMode::Pump ? OutletMode::Pump : OutletMode::Valve;
    c.outletPumpLpm = clampd(p.outletPumpLpm, 0.0, 300.0);
    return c;
}

std::size_t pipeSteps(double deadTimeS)
{
    return static_cast<std::size_t>(std::llround(deadTimeS / kStepS));
}

double fcvFlow(double stemPct, double pumpPct)
{
    const double s = pumpPct / 100.0;
    const double p = kPumpMaxPressureBar * s * s;
    return kFcvMaxFlowM3s * (stemPct / 100.0) * std::sqrt(p / kPumpMaxPressureBar);
}

double pumpFlowM3s(const LoopParams &p)
{
    return p.outletPumpLpm / 60000.0;
}

} // namespace

LoopModel::LoopModel(quint32 seed) : m_rng(seed) {}

void LoopModel::resizePipe(std::size_t n, double padValue)
{
    while (m_pipe.size() > n)
        m_pipe.pop_front();
    if (m_pipe.size() < n) {
        const double pad = m_pipe.empty() ? padValue : m_pipe.front();
        m_pipe.insert(m_pipe.begin(), n - m_pipe.size(), pad);
    }
}

void LoopModel::refreshPv()
{
    m_state.pvPct = std::clamp(m_lagPct, 0.0, 100.0);
}

void LoopModel::reset(const LoopParams &params, double outPct)
{
    m_params = clampedParams(params);
    outPct = clampd(outPct, 0.0, 100.0);
    m_state = LoopState{};
    m_state.outPct = outPct;
    m_state.spPct = outPct;
    m_state.stemPct = outPct;
    if (m_params.outletMode == OutletMode::Pump)
        m_state.spPct = 50.0; // the level starts at half the tank: SP = the starting level

    const double steady = steadyLevelM(m_params, outPct);
    // Pump outlet: no steady level (NaN), start at half the tank.
    const double h = std::isnan(steady) ? 0.5 * kTankHeightM : std::min(steady, kOverflowLevelM);
    m_state.levelM = h;
    m_state.pumpPressureBar = kPumpMaxPressureBar * std::pow(m_params.pumpSpeedPct / 100.0, 2);
    const double q = fcvFlow(outPct, m_params.pumpSpeedPct);
    m_state.qFcv = q;
    m_state.qIn = q;
    m_state.qHv = m_params.outletMode == OutletMode::Pump
                      ? pumpFlowM3s(m_params)
                      : kHvCoefficient * (m_params.hvOpeningPct / 100.0) * std::sqrt(h);

    m_pipe.assign(pipeSteps(m_params.deadTimeS), q);
    m_carryS = 0.0;
    m_lagPct = 100.0 * h / kTankHeightM;
    m_noisePct = 0.0;
    m_noiseSteps = 0;
    m_integral = 0.0; // Manual after a reset (Relay ends too); the PID settings are kept
    m_pvFilt = 0.0;
    m_dPv = 0.0;
    m_pidSteps = 0;
    refreshPv();
    m_pvFilt = m_state.pvPct;
}

double LoopModel::pidError() const
{
    return m_pid.reverse ? m_state.spPct - m_state.pvPct : m_state.pvPct - m_state.spPct;
}

double LoopModel::pidD() const
{
    if (m_pid.tdS <= 0.0)
        return 0.0;
    const double sign = m_pid.reverse ? -1.0 : 1.0;
    return sign * m_pid.kp * m_pid.tdS * m_dPv;
}

void LoopModel::runPid()
{
    const double dt = kPidPeriodS;
    const double e = pidError();
    const double p = m_pid.kp * e;

    // Derivative on the filtered PV (first-order filter, tau = Td / 10).
    const double oldFilt = m_pvFilt;
    if (m_pid.tdS > 0.0) {
        const double tau = m_pid.tdS / 10.0;
        m_pvFilt += (m_state.pvPct - m_pvFilt) * (1.0 - std::exp(-dt / tau));
        m_dPv = (m_pvFilt - oldFilt) / dt;
    } else {
        m_pvFilt = m_state.pvPct;
        m_dPv = 0.0;
    }
    const double d = pidD();

    if (m_pid.tiS > 0.0) {
        // Conditional integration: no integrating further into a saturated OUT.
        const double iNew = m_integral + m_pid.kp / m_pid.tiS * e * dt;
        const double u = p + iNew + d;
        const bool pushesHigh = u > 100.0 && e > 0.0;
        const bool pushesLow = u < 0.0 && e < 0.0;
        if (!pushesHigh && !pushesLow)
            m_integral = iNew;
    }
    // Ti 0: no integration; m_integral stays a frozen manual-reset bias.
    m_state.outPct = std::clamp(p + m_integral + d, 0.0, 100.0);
}

void LoopModel::step()
{
    LoopState &st = m_state;

    if (st.autoMode || st.relayMode) {
        static const int pidEvery = static_cast<int>(std::llround(kPidPeriodS / kStepS));
        if (++m_pidSteps >= pidEvery) {
            m_pidSteps = 0;
            if (st.relayMode)
                runRelay();
            else
                runPid();
        }
    }

    // Stem moves toward OUT at the stroke rate.
    if (m_params.fcvStrokeS <= 0.0) {
        st.stemPct = st.outPct;
    } else {
        const double maxMove = 100.0 / m_params.fcvStrokeS * kStepS;
        const double d = st.outPct - st.stemPct;
        st.stemPct += std::clamp(d, -maxMove, maxMove);
    }
    st.stemPct = std::clamp(st.stemPct, 0.0, 100.0);

    const double s = m_params.pumpSpeedPct / 100.0;
    st.pumpPressureBar = kPumpMaxPressureBar * s * s;
    st.qFcv = fcvFlow(st.stemPct, m_params.pumpSpeedPct);

    const std::size_t n = pipeSteps(m_params.deadTimeS);
    if (n == 0) {
        m_pipe.clear();
        st.qIn = st.qFcv;
    } else {
        resizePipe(n, st.qFcv);
        m_pipe.push_back(st.qFcv);
        st.qIn = m_pipe.front();
        m_pipe.pop_front();
    }

    if (m_params.outletMode == OutletMode::Pump) {
        // Constant flow, but the empty tank cannot give more than what arrives.
        st.qHv = pumpFlowM3s(m_params);
        // The tank cannot give more than what it holds plus what arrives in this step.
        st.qHv = std::min(st.qHv, st.qIn + std::max(st.levelM, 0.0) * kTankAreaM2 / kStepS);
    } else {
        st.qHv = kHvCoefficient * (m_params.hvOpeningPct / 100.0) * std::sqrt(std::max(st.levelM, 0.0));
    }

    double h = st.levelM + (st.qIn - st.qHv) / kTankAreaM2 * kStepS;
    st.qOverflow = 0.0;
    if (h > kOverflowLevelM) {
        st.qOverflow = (h - kOverflowLevelM) * kTankAreaM2 / kStepS;
        h = kOverflowLevelM;
    }
    if (h < 0.0)
        h = 0.0;
    st.levelM = h;
    st.overflowing = st.qOverflow > 0.0;

    // The sensor noise enters before the transmitter damping, as on a real level transmitter:
    // the damping smooths it (and with it the PID's derivative action).
    const int noiseEvery = static_cast<int>(std::llround(kNoisePeriodS / kStepS));
    if (++m_noiseSteps >= noiseEvery) {
        m_noiseSteps = 0;
        const double u = static_cast<double>(m_rng()) / 4294967296.0; // [0, 1)
        m_noisePct = m_params.ltNoisePct * (2.0 * u - 1.0);
    }
    const double target = 100.0 * h / kTankHeightM + m_noisePct;
    if (m_params.ltDampingS <= 0.0)
        m_lagPct = target;
    else
        m_lagPct += (target - m_lagPct) * (1.0 - std::exp(-kStepS / m_params.ltDampingS));
    refreshPv();

    st.timeS += kStepS;
}

void LoopModel::advance(double seconds)
{
    if (!(seconds > 0.0))
        return;
    m_carryS += seconds;
    const double steps = std::floor(m_carryS / kStepS + 1e-9);
    m_carryS = std::max(0.0, m_carryS - steps * kStepS);
    const long long n = static_cast<long long>(steps);
    for (long long i = 0; i < n; ++i)
        step();
}

const LoopParams &LoopModel::params() const { return m_params; }

void LoopModel::setParams(const LoopParams &params)
{
    m_params = clampedParams(params);
    resizePipe(pipeSteps(m_params.deadTimeS), m_state.qFcv);
    if (m_params.deadTimeS <= 0.0)
        m_pipe.clear();
}

void LoopModel::setOut(double pct)
{
    if (!m_state.autoMode && !m_state.relayMode)
        m_state.outPct = clampd(pct, 0.0, 100.0);
}
void LoopModel::setSp(double pct) { m_state.spPct = clampd(pct, 0.0, 100.0); }

void LoopModel::setLevelM(double h)
{
    h = clampd(h, 0.0, kOverflowLevelM);
    m_state.levelM = h;
    m_lagPct = 100.0 * h / kTankHeightM;
    refreshPv();
}

void LoopModel::setStemPct(double pct) { m_state.stemPct = clampd(pct, 0.0, 100.0); }

void LoopModel::fillPipe()
{
    const double q = fcvFlow(m_state.stemPct, m_params.pumpSpeedPct);
    m_state.qFcv = q;
    m_pipe.assign(pipeSteps(m_params.deadTimeS), q);
}

const LoopState &LoopModel::state() const { return m_state; }

double LoopModel::steadyLevelM(const LoopParams &params, double outPct)
{
    const LoopParams p = clampedParams(params);
    if (p.outletMode == OutletMode::Pump)
        return std::numeric_limits<double>::quiet_NaN();
    const double inflow = fcvFlow(clampd(outPct, 0.0, 100.0), p.pumpSpeedPct);
    if (inflow <= 0.0)
        return 0.0;
    const double v = p.hvOpeningPct / 100.0;
    if (v <= 0.0)
        return std::numeric_limits<double>::infinity();
    const double x = inflow / (kHvCoefficient * v);
    return x * x;
}

double LoopModel::balancingOutPct(const LoopParams &params)
{
    const LoopParams p = clampedParams(params);
    const double full = fcvFlow(100.0, p.pumpSpeedPct);
    if (full <= 0.0)
        return std::numeric_limits<double>::quiet_NaN();
    const double outflow = p.outletMode == OutletMode::Pump
                               ? pumpFlowM3s(p)
                               : kHvCoefficient * (p.hvOpeningPct / 100.0) * std::sqrt(0.5 * kTankHeightM);
    return 100.0 * outflow / full;
}

void LoopModel::setPid(const PidSettings &pid)
{
    PidSettings c;
    c.kp = clampd(pid.kp, 0.0, 100.0);
    c.tiS = clampd(pid.tiS, 0.0, 3600.0);
    c.tdS = clampd(pid.tdS, 0.0, 600.0);
    c.reverse = pid.reverse;
    m_pid = c;
    if (m_state.autoMode) {
        // Bumpless: re-balance I (the bias when Ti = 0) so OUT does not jump.
        m_integral = m_state.outPct - m_pid.kp * pidError() - pidD();
    }
}

const PidSettings &LoopModel::pid() const { return m_pid; }

void LoopModel::setAuto(bool on)
{
    if (on && m_state.relayMode)
        setRelayOn(false); // OUT stays at bias, Manual; Auto is entered below
    if (on == m_state.autoMode)
        return;
    m_state.autoMode = on;
    if (on) {
        m_pvFilt = m_state.pvPct;
        m_dPv = 0.0;
        m_pidSteps = 0;
        m_integral = m_state.outPct - m_pid.kp * pidError();
    }
}

bool LoopModel::isAuto() const { return m_state.autoMode; }

void LoopModel::setRelay(const RelaySettings &relay)
{
    m_relay.dPct = clampd(relay.dPct, 0.0, 50.0);
    m_relay.hPct = clampd(relay.hPct, 0.0, 10.0);
}

const RelaySettings &LoopModel::relay() const { return m_relay; }

void LoopModel::setRelayOn(bool on)
{
    if (on == m_state.relayMode)
        return;
    if (on) {
        m_state.autoMode = false; // from Auto: OUT stays, the relay takes over from here
        m_state.relayMode = true;
        m_state.relayBiasPct = m_state.outPct;
        m_pidSteps = 0;
    } else {
        m_state.relayMode = false;
        m_state.outPct = m_state.relayBiasPct;
    }
}

bool LoopModel::isRelay() const { return m_state.relayMode; }

void LoopModel::runRelay()
{
    const double sp = m_state.spPct;
    const double pv = m_state.pvPct;
    const double up = std::clamp(m_state.relayBiasPct + m_relay.dPct, 0.0, 100.0);
    const double down = std::clamp(m_state.relayBiasPct - m_relay.dPct, 0.0, 100.0);
    const bool low = pv < sp - m_relay.hPct;
    const bool high = pv > sp + m_relay.hPct;
    // Reverse: PV low -> OUT up. Direct: PV low -> OUT down.
    if (low)
        m_state.outPct = m_pid.reverse ? up : down;
    else if (high)
        m_state.outPct = m_pid.reverse ? down : up;
}

} // namespace mbloop
