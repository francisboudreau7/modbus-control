#pragma once

// Internal page of AnalysisPanel (not a contract): the Ultimate test area (v1.4.1).
// AnalysisPanel.h specifies its controls, texts, tooltips and overlays.

#include "AnalysisCommon.h"
#include "LabReport.h"
#include "UltimateAnalysis.h"

#include <QCoreApplication>
#include <QList>
#include <QWidget>

#include <functional>

class QwtPlotItem;
class TstAnalysisPanel;
class TstUltimatePage;

namespace mb {

/// Page 2 of the panel's "modeStack", object name "ultimatePage". Same protocol as
/// ClosedLoopPage: the panel calls syncFromSettings(), recompute() (the page runs
/// analyzeUltimate() itself on the Context's PV / CO and cursors), the overlay functions,
/// copyText(), readoutText() and reportSections(); user edits write
/// Context::settings.ultimate and call the user-edit hook. Texts use the "mb::AnalysisPanel"
/// translation context.
class UltimatePage : public QWidget
{
    Q_DECLARE_TR_FUNCTIONS(mb::AnalysisPanel)
public:
    UltimatePage(analysis::Context *context, std::function<void()> userEdited,
                 QWidget *parent = nullptr);
    ~UltimatePage() override;

    void syncFromSettings();
    void recompute();
    /// The result's error text (empty when valid or not analysed); for the panel's hint.
    QString resultError() const;

    void setOverlaysShown(bool shown);
    bool overlaysShown() const { return m_overlaysShown; }
    void rebuildOverlays();
    void clearOverlays();
    void forgetOverlays();

    /// Results table and tuning table as TSV; empty without a valid result.
    QString copyText() const;
    /// "Ultimate test (relay): Ku = 2.31 %/%, Pu = 41.2 s, 4 cycles, amplitude sustained";
    /// empty without a valid result.
    QString readoutText() const;
    QList<LabReportSection> reportSections() const;

private:
    friend class ::TstAnalysisPanel;
    friend class ::TstUltimatePage;

    analysis::Context *m_ctx;
    std::function<void()> m_userEdited;
    UltimateResult m_result;
    bool m_analysed = false;
    QList<QwtPlotItem *> m_overlayItems;
    bool m_overlaysShown = false;
};

} // namespace mb
