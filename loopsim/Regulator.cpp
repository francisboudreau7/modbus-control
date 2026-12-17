#include "Regulator.h"

#include <algorithm>
#include <cmath>

namespace mbloop {

namespace {

double clampd(double v, double lo, double hi)
{
    if (std::isnan(v))
        return lo;
    return std::clamp(v, lo, hi);
}

} // namespace

void Regulator::reset(double outPct, double spPct)
{
    m_mode = RegulatorMode::Manual; // Auto and Relay end; the PID and relay settings are kept
    m_out = clampd(outPct, 0.0, 100.0);
    m_sp = clampd(spPct, 0.0, 100.0);
    m_bias = 0.0;
    m_integral = 0.0;
    m_pvFilt = 0.0;
    m_dPv = 0.0;
}

double Regulator::pidError(double pvPct) const
{
    return m_pid.reverse ? m_sp - pvPct : pvPct - m_sp;
}

double Regulator::pidD() const
{
    if (m_pid.tdS <= 0.0)
        return 0.0;
    const double sign = m_pid.reverse ? -1.0 : 1.0;
    return sign * m_pid.kp * m_pid.tdS * m_dPv;
}

void Regulator::runPid(double pvPct, double dt)
{
    const double e = pidError(pvPct);
    const double p = m_pid.kp * e;

    // Derivative on the filtered PV (first-order filter, tau = Td / 10).
    const double oldFilt = m_pvFilt;
    if (m_pid.tdS > 0.0) {
        const double tau = m_pid.tdS / 10.0;
        m_pvFilt += (pvPct - m_pvFilt) * (1.0 - std::exp(-dt / tau));
        m_dPv = (m_pvFilt - oldFilt) / dt;
    } else {
        m_pvFilt = pvPct;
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
    m_out = std::clamp(p + m_integral + d, 0.0, 100.0);
}

void Regulator::runRelay(double pvPct)
{
    const double up = std::clamp(m_bias + m_relay.dPct, 0.0, 100.0);
    const double down = std::clamp(m_bias - m_relay.dPct, 0.0, 100.0);
    const bool low = pvPct < m_sp - m_relay.hPct;
    const bool high = pvPct > m_sp + m_relay.hPct;
    // Reverse: PV low -> OUT up. Direct: PV low -> OUT down.
    if (low)
        m_out = m_pid.reverse ? up : down;
    else if (high)
        m_out = m_pid.reverse ? down : up;
}

void Regulator::execute(double pvPct, double dtS)
{
    if (m_mode == RegulatorMode::Auto)
        runPid(pvPct, dtS);
    else if (m_mode == RegulatorMode::Relay)
        runRelay(pvPct);
}

RegulatorMode Regulator::mode() const { return m_mode; }

bool Regulator::setMode(RegulatorMode mode, double pvPct)
{
    switch (mode) {
    case RegulatorMode::Manual:
        if (m_mode == RegulatorMode::Relay)
            setRelayOn(false, pvPct);
        else
            setAuto(false, pvPct);
        return true;
    case RegulatorMode::Auto:
        setAuto(true, pvPct);
        return true;
    case RegulatorMode::Relay:
        setRelayOn(true, pvPct);
        return true;
    case RegulatorMode::Cascade:
        return false;
    }
    return false;
}

void Regulator::setAuto(bool on, double pvPct)
{
    if (on && m_mode == RegulatorMode::Relay)
        setRelayOn(false, pvPct); // OUT stays at bias, Manual; Auto is entered below
    if (on == (m_mode == RegulatorMode::Auto))
        return;
    m_mode = on ? RegulatorMode::Auto : RegulatorMode::Manual;
    if (on) {
        m_pvFilt = pvPct;
        m_dPv = 0.0;
        m_integral = m_out - m_pid.kp * pidError(pvPct);
    }
}

bool Regulator::isAuto() const { return m_mode == RegulatorMode::Auto; }

void Regulator::setRelayOn(bool on, double)
{
    if (on == (m_mode == RegulatorMode::Relay))
        return;
    if (on) {
        m_mode = RegulatorMode::Relay; // from Auto: OUT stays, the relay takes over from here
        m_bias = m_out;
    } else {
        m_mode = RegulatorMode::Manual;
        m_out = m_bias;
    }
}

bool Regulator::isRelay() const { return m_mode == RegulatorMode::Relay; }
double Regulator::relayBiasPct() const { return m_bias; }

void Regulator::setOut(double pct)
{
    if (m_mode == RegulatorMode::Manual)
        m_out = clampd(pct, 0.0, 100.0);
}

double Regulator::outPct() const { return m_out; }
void Regulator::setSp(double pct) { m_sp = clampd(pct, 0.0, 100.0); }
double Regulator::spPct() const { return m_sp; }

void Regulator::track(double outPct)
{
    m_out = clampd(outPct, 0.0, 100.0);
}

void Regulator::setPid(const PidSettings &pid, double pvPct)
{
    PidSettings c;
    c.kp = clampd(pid.kp, 0.0, 100.0);
    c.tiS = clampd(pid.tiS, 0.0, 3600.0);
    c.tdS = clampd(pid.tdS, 0.0, 600.0);
    c.reverse = pid.reverse;
    m_pid = c;
    if (m_mode == RegulatorMode::Auto) {
        // Bumpless: re-balance I (the bias when Ti = 0) so OUT does not jump.
        m_integral = m_out - m_pid.kp * pidError(pvPct) - pidD();
    }
}

const PidSettings &Regulator::pid() const { return m_pid; }

void Regulator::setRelay(const RelaySettings &relay)
{
    m_relay.dPct = clampd(relay.dPct, 0.0, 50.0);
    m_relay.hPct = clampd(relay.hPct, 0.0, 10.0);
}

const RelaySettings &Regulator::relay() const { return m_relay; }

} // namespace mbloop
