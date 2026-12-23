#include "StepAssistant.h"

namespace mb {

StepAssistant::StepAssistant(QWidget *parent) : QWidget(parent) {}
void StepAssistant::setWriter(Writer writer) { m_writer = std::move(writer); }
void StepAssistant::setRecorder(const Recorder *recorder) { m_recorder = recorder; }
void StepAssistant::setSignals(const QList<Tag> &, TagId, TagId, ProcessType) {}
void StepAssistant::setConnected(bool) {}
QString StepAssistant::missing() const { return {}; }
StepAssistant::Stage StepAssistant::stage() const { return m_stage; }
void StepAssistant::start() {}
void StepAssistant::stop() {}
void StepAssistant::onWriteOutcome(quint64, bool, const QString &) {}
void StepAssistant::onDataReset() {}
void StepAssistant::tick() {}

} // namespace mb
