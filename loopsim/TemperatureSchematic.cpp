#include "TemperatureSchematic.h"

// Contract stub: the implementation follows the header's documentation.

#include <QGraphicsView>

namespace mbloop {

TemperatureSchematic::TemperatureSchematic(QWidget *parent) : ProcessSchematic(parent) {}
void TemperatureSchematic::refresh(const LoopController &) {}
void TemperatureSchematic::setProcessDataVisible(bool visible) { m_processData = visible; }
bool TemperatureSchematic::processDataVisible() const { return m_processData; }
QString TemperatureSchematic::labelText(const QString &) const { return {}; }
QGraphicsView *TemperatureSchematic::view() const { return m_view; }

} // namespace mbloop
