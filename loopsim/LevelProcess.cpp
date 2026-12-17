#include "LevelProcess.h"

// Contract stub: the implementation follows the header's documentation.

#include <cmath>

namespace mbloop {

LevelProcess::LevelProcess(quint32 seed) : m_seed(seed) {}
const LoopParams &LevelProcess::params() const { return m_params; }
void LevelProcess::setParams(const LoopParams &params) { m_params = params; }
void LevelProcess::setLevelM(double) {}
void LevelProcess::fillPipe() {}
LoopState LevelProcess::physicalState() const { return m_state; }

ProcessKind LevelProcess::kind() const { return ProcessKind::Level; }
const char *LevelProcess::title() const { return "Level loop 101"; }
QString LevelProcess::regulatorTag() const { return QStringLiteral("LIC-101"); }
QList<ParamSpec> LevelProcess::paramSpecs() const { return {}; }
double LevelProcess::param(const QString &) const { return std::nan(""); }
bool LevelProcess::setParam(const QString &, double) { return false; }
QList<MeasurementInfo> LevelProcess::measurements() const { return {MeasurementInfo{}}; }
double LevelProcess::measurementPct(int) const { return 0.0; }
QList<ActuatorInfo> LevelProcess::actuators() const { return {ActuatorInfo{}}; }
void LevelProcess::setCommand(int, double) {}
double LevelProcess::command(int) const { return 0.0; }
double LevelProcess::stemPct(int) const { return 0.0; }
void LevelProcess::setStemPct(int, double) {}
double LevelProcess::stepS() const { return 0.010; }
void LevelProcess::step() {}
double LevelProcess::timeS() const { return 0.0; }
void LevelProcess::reset(double) {}
double LevelProcess::resetSpPct(double) const { return 50.0; }
double LevelProcess::steadyPvPct(double) const { return std::nan(""); }
QList<StateValue> LevelProcess::stateValues() const { return {}; }

} // namespace mbloop
