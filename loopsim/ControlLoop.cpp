#include "ControlLoop.h"

// Contract stub: the implementation follows the header's documentation.

namespace mbloop {

ControlLoop::ControlLoop(std::unique_ptr<ProcessModel> process) : m_process(std::move(process)) {}
ControlLoop::~ControlLoop() = default;
ProcessModel &ControlLoop::process() { return *m_process; }
const ProcessModel &ControlLoop::process() const { return *m_process; }
ProcessKind ControlLoop::kind() const { return m_process->kind(); }
StrategyKind ControlLoop::strategy() const { return StrategyKind::Single; }
int ControlLoop::regulatorCount() const { return 1; }
Regulator &ControlLoop::regulator(int) { return m_regulator; }
const Regulator &ControlLoop::regulator(int) const { return m_regulator; }
void ControlLoop::reset(double outPct)
{
    m_process->reset(outPct);
    m_regulator.reset(outPct, m_process->resetSpPct(outPct));
}
void ControlLoop::advance(double) {}
double ControlLoop::timeS() const { return m_process->timeS(); }
double ControlLoop::pvPct() const { return m_process->measurementPct(0); }
double ControlLoop::spPct() const { return m_regulator.spPct(); }
double ControlLoop::outPct() const { return m_regulator.outPct(); }
double ControlLoop::stemPct() const { return m_process->stemPct(0); }
void ControlLoop::setOut(double pct) { m_regulator.setOut(pct); }
void ControlLoop::setSp(double pct) { m_regulator.setSp(pct); }
void ControlLoop::setAuto(bool on) { m_regulator.setAuto(on, pvPct()); }
bool ControlLoop::isAuto() const { return m_regulator.isAuto(); }
void ControlLoop::setRelayOn(bool on) { m_regulator.setRelayOn(on, pvPct()); }
bool ControlLoop::isRelay() const { return m_regulator.isRelay(); }
void ControlLoop::setPid(const PidSettings &pid) { m_regulator.setPid(pid, pvPct()); }
const PidSettings &ControlLoop::pid() const { return m_regulator.pid(); }
void ControlLoop::setRelay(const RelaySettings &relay) { m_regulator.setRelay(relay); }
const RelaySettings &ControlLoop::relay() const { return m_regulator.relay(); }

} // namespace mbloop
