#pragma once

#include <QString>
#include <QWidget>

class QGraphicsView;

namespace mbloop {

class LoopController;

/// Base of the ISA schematic of each loop (QGraphicsScene in a QGraphicsView, scales with the
/// view; ISA-5.1-style symbols drawn with QPainterPath, no images). Conventions shared by every
/// loop: process lines solid 2 px with flow arrows, instrument signal lines dashed; transmitters
/// are field bubbles (circle), regulators panel bubbles (circle with a horizontal line); the
/// actuator shows "FC" or "FO"; value labels are QGraphicsSimpleTextItem with names for tests
/// (QGraphicsItem data(0) = name); % with 1 decimal, mA with 2, L/min with 1, degC with 1, bar
/// with 2. The process-data group (hidden by default) lists ProcessModel::stateValues().
/// The level schematic is SchematicView (LoopWindow.h); FlowSchematic and TemperatureSchematic
/// are in their own files.
class ProcessSchematic : public QWidget
{
    Q_OBJECT
public:
    explicit ProcessSchematic(QWidget *parent = nullptr) : QWidget(parent) {}
    /// Updates every value and animation from the controller's current loop. A schematic only
    /// draws its own process kind (it ignores a controller running another process).
    virtual void refresh(const LoopController &controller) = 0;
    virtual void setProcessDataVisible(bool visible) = 0;
    virtual bool processDataVisible() const = 0;
    /// The text of the label named `name` (tests); empty when unknown or hidden.
    virtual QString labelText(const QString &name) const = 0;
    virtual QGraphicsView *view() const = 0;
};

} // namespace mbloop
