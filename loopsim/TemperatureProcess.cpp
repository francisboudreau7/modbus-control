#include "TemperatureProcess.h"

// Contract stub: the implementation follows the header's documentation.

#include <cmath>

namespace mbloop {

TemperatureProcess::TemperatureProcess(quint32 seed) : m_rng(seed) {}
const TemperatureParams &TemperatureProcess::params() const { return m_params; }
void TemperatureProcess::setParams(const TemperatureParams &params) { m_params = params; }
const TemperatureState &TemperatureProcess::state() const { return m_state; }
double TemperatureProcess::steadyTempC(const TemperatureParams &, double) { return 0.0; }

ProcessKind TemperatureProcess::kind() const { return ProcessKind::Temperature; }
const char *TemperatureProcess::title() const { return "Temperature loop 301"; }
QString TemperatureProcess::regulatorTag() const { return QStringLiteral("TIC-301"); }
QList<ParamSpec> TemperatureProcess::paramSpecs() const { return {}; }
double TemperatureProcess::param(const QString &) const { return std::nan(""); }
bool TemperatureProcess::setParam(const QString &, double) { return false; }
QList<MeasurementInfo> TemperatureProcess::measurements() const { return {MeasurementInfo{}}; }
double TemperatureProcess::measurementPct(int) const { return 0.0; }
QList<ActuatorInfo> TemperatureProcess::actuators() const { return {ActuatorInfo{}}; }
void TemperatureProcess::setCommand(int, double) {}
double TemperatureProcess::command(int) const { return 0.0; }
double TemperatureProcess::stemPct(int) const { return 0.0; }
void TemperatureProcess::setStemPct(int, double) {}
double TemperatureProcess::stepS() const { return 0.010; }
void TemperatureProcess::step() {}
double TemperatureProcess::timeS() const { return 0.0; }
void TemperatureProcess::reset(double) {}
double TemperatureProcess::resetSpPct(double) const { return 50.0; }
double TemperatureProcess::steadyPvPct(double) const { return std::nan(""); }
QList<StateValue> TemperatureProcess::stateValues() const { return {}; }

} // namespace mbloop
