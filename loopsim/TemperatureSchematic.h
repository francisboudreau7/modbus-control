#pragma once

#include "ProcessSchematic.h"

#include <QHash>

class QGraphicsItemGroup;
class QGraphicsPathItem;
class QGraphicsRectItem;
class QGraphicsScene;
class QGraphicsSimpleTextItem;
class TstLoopWindow;
class TstTemperatureProcess;

namespace mbloop {

/// ISA schematic of temperature loop 301 (conventions in ProcessSchematic.h). Items [names]:
/// - inlet water line with "inlet-value" ("15.0 °C  20.0 L/min");
/// - TK-301 stirred tank (agitator symbol) ["TK-301"], water drawn in a colour from blue (cold)
///   to red (hot) by the tank temperature, "tank-value" ("57.3 °C");
/// - steam supply line with "steam-value" ("3.00 bar  102 kg/h"); TV-301 globe valve with
///   diaphragm actuator and "FC" ["TV-301"], labels "tv-title", "tv-value" ("OUT 50.0 %  12.00 mA")
///   and "tv-position" ("Position 48.7 %"); steam coil inside TK-301 ["coil"] and condensate line;
/// - outlet pipe to TT-301 in a thermowell (field bubble) ["TT-301"] with "tt-value"
///   ("57.1 °C  13.14 mA"); "boiling" warning label shown while TemperatureState::boiling;
/// - TIC-301 panel bubble ["TIC-301"] with "tic-value" ("PV 57.1 °C  SP 57.0 °C  OUT 50.0 %");
/// - dashed signal lines TT-301 -> TIC-301 -> TV-301; process data group ["process-data"].
class TemperatureSchematic : public ProcessSchematic
{
    Q_OBJECT
public:
    explicit TemperatureSchematic(QWidget *parent = nullptr);
    void refresh(const LoopController &controller) override;
    void setProcessDataVisible(bool visible) override;
    bool processDataVisible() const override;
    QString labelText(const QString &name) const override;
    QGraphicsView *view() const override;

private:
    friend class ::TstLoopWindow;
    friend class ::TstTemperatureProcess;
    // Implementation-defined; the private section may change freely.
    QGraphicsView *m_view = nullptr;
    QGraphicsScene *m_scene = nullptr;
    bool m_processData = false;
    QHash<QString, QGraphicsSimpleTextItem *> m_labels;
    QGraphicsRectItem *m_water = nullptr;
    QGraphicsItemGroup *m_processGroup = nullptr;
    QGraphicsPathItem *m_coil = nullptr;
    void build();
};

} // namespace mbloop
