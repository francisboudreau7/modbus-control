#pragma once

#include "ProcessSchematic.h"

#include <QHash>

class QGraphicsItemGroup;
class QGraphicsScene;
class QGraphicsSimpleTextItem;
class TstLoopWindow;
class TstFlowProcess;

namespace mbloop {

/// ISA schematic of flow loop 201 (conventions in ProcessSchematic.h). Items [names]:
/// - base tank TK-201 ["TK-201"]; P-201 pump (circle, inner triangle downstream) ["P-201"], labels
///   "pump-title" ("P-201") and "pump-value" ("100 %  2.10 bar");
/// - FCV-201 globe valve with diaphragm actuator and "FC" ["FCV-201"], labels "fcv-title",
///   "fcv-value" ("OUT 50.0 %  12.00 mA") and "fcv-position" ("Position 48.7 %");
/// - FE-201 orifice plate (two short bars across the line) ["FE-201"]; FT-201 field bubble
///   ["FT-201"] with "ft-value" ("101.3 L/min  12.10 mA");
/// - HV-202 hand valve (T handle) ["HV-202"] with "hv-value" ("100 % open"); return line to TK-201;
/// - FIC-201 panel bubble ["FIC-201"] with "fic-value" ("PV 101.3 L/min  SP 100.0 L/min  OUT 50.0 %");
/// - dashed signal lines FT-201 -> FIC-201 -> FCV-201; process data group ["process-data"].
class FlowSchematic : public ProcessSchematic
{
    Q_OBJECT
public:
    explicit FlowSchematic(QWidget *parent = nullptr);
    void refresh(const LoopController &controller) override;
    void setProcessDataVisible(bool visible) override;
    bool processDataVisible() const override;
    QString labelText(const QString &name) const override;
    QGraphicsView *view() const override;

private:
    friend class ::TstLoopWindow;
    friend class ::TstFlowProcess;
    // Implementation-defined; the private section may change freely.
    QGraphicsView *m_view = nullptr;
    QGraphicsScene *m_scene = nullptr;
    bool m_processData = false;
    QGraphicsItemGroup *m_processGroup = nullptr;
    QHash<QString, QGraphicsSimpleTextItem *> m_labels;

    void build();
};

} // namespace mbloop
