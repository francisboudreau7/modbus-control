#include "Regulator.h"

// Contract stub: the implementation (extracted from LoopModel 1.4.1) follows the header.

namespace mbloop {

void Regulator::reset(double outPct, double spPct)
{
    m_mode = RegulatorMode::Manual;
    m_out = outPct;
    m_sp = spPct;
}
void Regulator::execute(double, double) {}
RegulatorMode Regulator::mode() const { return m_mode; }
bool Regulator::setMode(RegulatorMode mode, double)
{
    if (mode == RegulatorMode::Cascade)
        return false;
    m_mode = mode;
    return true;
}
void Regulator::setAuto(bool on, double) { m_mode = on ? RegulatorMode::Auto : RegulatorMode::Manual; }
bool Regulator::isAuto() const { return m_mode == RegulatorMode::Auto; }
void Regulator::setRelayOn(bool on, double) { m_mode = on ? RegulatorMode::Relay : RegulatorMode::Manual; }
bool Regulator::isRelay() const { return m_mode == RegulatorMode::Relay; }
double Regulator::relayBiasPct() const { return m_bias; }
void Regulator::setOut(double pct) { m_out = pct; }
double Regulator::outPct() const { return m_out; }
void Regulator::setSp(double pct) { m_sp = pct; }
double Regulator::spPct() const { return m_sp; }
void Regulator::track(double outPct) { m_out = outPct; }
void Regulator::setPid(const PidSettings &pid, double) { m_pid = pid; }
const PidSettings &Regulator::pid() const { return m_pid; }
void Regulator::setRelay(const RelaySettings &relay) { m_relay = relay; }
const RelaySettings &Regulator::relay() const { return m_relay; }

} // namespace mbloop
