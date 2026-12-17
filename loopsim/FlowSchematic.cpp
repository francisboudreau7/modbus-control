#include "FlowSchematic.h"

// Contract stub: the implementation follows the header's documentation.

#include <QGraphicsView>

namespace mbloop {

FlowSchematic::FlowSchematic(QWidget *parent) : ProcessSchematic(parent) {}
void FlowSchematic::refresh(const LoopController &) {}
void FlowSchematic::setProcessDataVisible(bool visible) { m_processData = visible; }
bool FlowSchematic::processDataVisible() const { return m_processData; }
QString FlowSchematic::labelText(const QString &) const { return {}; }
QGraphicsView *FlowSchematic::view() const { return m_view; }

} // namespace mbloop
