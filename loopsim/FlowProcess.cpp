#include "FlowProcess.h"

// Contract stub: the implementation follows the header's documentation.

#include <cmath>

namespace mbloop {

FlowProcess::FlowProcess(quint32 seed) : m_rng(seed) {}
const FlowParams &FlowProcess::params() const { return m_params; }
void FlowProcess::setParams(const FlowParams &params) { m_params = params; }
const FlowState &FlowProcess::state() const { return m_state; }
double FlowProcess::steadyFlowLpm(const FlowParams &, double) { return 0.0; }

ProcessKind FlowProcess::kind() const { return ProcessKind::Flow; }
const char *FlowProcess::title() const { return "Flow loop 201"; }
QString FlowProcess::regulatorTag() const { return QStringLiteral("FIC-201"); }
QList<ParamSpec> FlowProcess::paramSpecs() const { return {}; }
double FlowProcess::param(const QString &) const { return std::nan(""); }
bool FlowProcess::setParam(const QString &, double) { return false; }
QList<MeasurementInfo> FlowProcess::measurements() const { return {MeasurementInfo{}}; }
double FlowProcess::measurementPct(int) const { return 0.0; }
QList<ActuatorInfo> FlowProcess::actuators() const { return {ActuatorInfo{}}; }
void FlowProcess::setCommand(int, double) {}
double FlowProcess::command(int) const { return 0.0; }
double FlowProcess::stemPct(int) const { return 0.0; }
void FlowProcess::setStemPct(int, double) {}
double FlowProcess::stepS() const { return 0.010; }
void FlowProcess::step() {}
double FlowProcess::timeS() const { return 0.0; }
void FlowProcess::reset(double) {}
double FlowProcess::resetSpPct(double) const { return 50.0; }
double FlowProcess::steadyPvPct(double) const { return std::nan(""); }
QList<StateValue> FlowProcess::stateValues() const { return {}; }

} // namespace mbloop
