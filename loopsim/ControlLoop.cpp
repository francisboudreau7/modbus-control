#include "ControlLoop.h"

#include <algorithm>
#include <cmath>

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

void ControlLoop::applyOut()
{
    m_process->setCommand(0, m_regulator.outPct());
}

void ControlLoop::reset(double outPct)
{
    m_process->reset(outPct);
    m_regulator.reset(outPct, m_process->resetSpPct(outPct));
    applyOut();
    m_carryS = 0.0;
    m_sinceRegSteps = 0;
}

void ControlLoop::advance(double seconds)
{
    if (!(seconds > 0.0))
        return;
    const double stepS = m_process->stepS();
    m_carryS += seconds;
    const double steps = std::floor(m_carryS / stepS + 1e-9);
    m_carryS = std::max(0.0, m_carryS - steps * stepS);
    const long long n = static_cast<long long>(steps);
    const int regEvery = static_cast<int>(std::llround(kRegulatorPeriodS / stepS));
    for (long long i = 0; i < n; ++i) {
        // The regulator runs before every regEvery-th step, on the measurement the previous step
        // left (Auto and Relay only; entering one of them restarts the count).
        if (m_regulator.mode() != RegulatorMode::Manual && ++m_sinceRegSteps >= regEvery) {
            m_sinceRegSteps = 0;
            m_regulator.execute(m_process->measurementPct(0), kRegulatorPeriodS);
            applyOut();
        }
        m_process->step();
    }
}

double ControlLoop::timeS() const { return m_process->timeS(); }
double ControlLoop::pvPct() const { return m_process->measurementPct(0); }
double ControlLoop::spPct() const { return m_regulator.spPct(); }
double ControlLoop::outPct() const { return m_regulator.outPct(); }
double ControlLoop::stemPct() const { return m_process->stemPct(0); }

void ControlLoop::setOut(double pct)
{
    m_regulator.setOut(pct);
    applyOut();
}

void ControlLoop::setSp(double pct) { m_regulator.setSp(pct); }

void ControlLoop::setAuto(bool on)
{
    const RegulatorMode before = m_regulator.mode();
    m_regulator.setAuto(on, pvPct());
    if (m_regulator.mode() != before && m_regulator.mode() != RegulatorMode::Manual)
        m_sinceRegSteps = 0;
    applyOut();
}

bool ControlLoop::isAuto() const { return m_regulator.isAuto(); }

void ControlLoop::setRelayOn(bool on)
{
    const RegulatorMode before = m_regulator.mode();
    m_regulator.setRelayOn(on, pvPct());
    if (m_regulator.mode() != before && m_regulator.mode() != RegulatorMode::Manual)
        m_sinceRegSteps = 0;
    applyOut();
}

bool ControlLoop::isRelay() const { return m_regulator.isRelay(); }

void ControlLoop::setPid(const PidSettings &pid)
{
    m_regulator.setPid(pid, pvPct());
    applyOut();
}

const PidSettings &ControlLoop::pid() const { return m_regulator.pid(); }
void ControlLoop::setRelay(const RelaySettings &relay) { m_regulator.setRelay(relay); }
const RelaySettings &ControlLoop::relay() const { return m_regulator.relay(); }

} // namespace mbloop
