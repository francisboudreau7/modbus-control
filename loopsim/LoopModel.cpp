#include "LoopModel.h"

#include "LevelPhysics.h"
#include "LevelProcess.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace mbloop {

using level_detail::clampd;
using level_detail::clampedParams;
using level_detail::fcvFlow;
using level_detail::pumpFlowM3s;

LoopModel::LoopModel(quint32 seed)
    : ControlLoop(std::make_unique<LevelProcess>(seed)),
      m_level(static_cast<LevelProcess *>(m_process.get()))
{
    m_regulator.reset(0.0, 50.0); // the 1.4.1 initial LoopState: OUT 0, SP 50
}

void LoopModel::reset(const LoopParams &params, double outPct)
{
    m_level->setParams(params);
    outPct = clampd(outPct, 0.0, 100.0);
    ControlLoop::reset(outPct);
    // Level loop: SP = OUT at the start (the pumped outlet starts at half the tank).
    m_regulator.setSp(m_level->params().outletMode == OutletMode::Pump ? 50.0 : outPct);
}

void LoopModel::advance(double seconds) { ControlLoop::advance(seconds); }

const LoopParams &LoopModel::params() const { return m_level->params(); }
void LoopModel::setParams(const LoopParams &params) { m_level->setParams(params); }
void LoopModel::setOut(double pct) { ControlLoop::setOut(pct); }
void LoopModel::setSp(double pct) { ControlLoop::setSp(pct); }
void LoopModel::setLevelM(double h) { m_level->setLevelM(h); }
void LoopModel::setStemPct(double pct) { m_level->setStemPct(0, pct); }
void LoopModel::fillPipe() { m_level->fillPipe(); }

const LoopState &LoopModel::state() const
{
    m_stateCache = m_level->physicalState();
    m_stateCache.outPct = m_regulator.outPct();
    m_stateCache.spPct = m_regulator.spPct();
    m_stateCache.autoMode = m_regulator.isAuto();
    m_stateCache.relayMode = m_regulator.isRelay();
    m_stateCache.relayBiasPct = m_regulator.relayBiasPct();
    return m_stateCache;
}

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
    const double x = inflow / (loop101::kHvCoefficient * v);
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
                               : loop101::kHvCoefficient * (p.hvOpeningPct / 100.0)
                                     * std::sqrt(0.5 * loop101::kTankHeightM);
    return 100.0 * outflow / full;
}

void LoopModel::setPid(const PidSettings &pid) { ControlLoop::setPid(pid); }
const PidSettings &LoopModel::pid() const { return ControlLoop::pid(); }
void LoopModel::setAuto(bool on) { ControlLoop::setAuto(on); }
bool LoopModel::isAuto() const { return ControlLoop::isAuto(); }
void LoopModel::setRelay(const RelaySettings &relay) { ControlLoop::setRelay(relay); }
const RelaySettings &LoopModel::relay() const { return ControlLoop::relay(); }
void LoopModel::setRelayOn(bool on) { ControlLoop::setRelayOn(on); }
bool LoopModel::isRelay() const { return ControlLoop::isRelay(); }

} // namespace mbloop
