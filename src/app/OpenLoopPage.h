#pragma once

// Internal page of AnalysisPanel (not a contract): the open-loop area, groups "3. Model" and
// "4. Tuning". AnalysisPanel.h specifies every control, text, tooltip and overlay listed here.

#include "AnalysisCommon.h"
#include "LabReport.h"

#include <QColor>
#include <QCoreApplication>
#include <QList>
#include <QMap>
#include <QPair>
#include <QWidget>

#include <functional>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QListWidget;
class QPushButton;
class QwtPlotItem;
class QResizeEvent;
class QTableWidget;
class QwtPlot;
class QwtPlotCurve;
class TstAnalysisPanel;
class TstOpenLoopPage;
class QTableWidgetItem;

namespace mb {

/// Page 0 of the panel's "modeStack", object name "openLoopPage". Children: "modelGroup"
/// ("methodCombo", "fromSpin", "toSpin", "tangentT632Check", "resultsTable", "compareRow" with
/// "compare0632Check", "compareSmithCheck", "compareSundaresanCheck", "compareTangentCheck",
/// "compareTable", "showModelCheck", "modelColorButton", "checksList") and "tuningGroup" ("ruleCombo", "lambdaSpin", "minutesCheck", "tuningTable",
/// "tuningNote"). Overlays: the PV's model curve (showModel), the tangent line and point (method
/// Tangent), the model curves of the compared methods.
///
/// The panel owns the Context (settings, tags, recorder, plot, step results) and calls:
/// - syncFromSettings() after it changed the settings (no user-edit hook call);
/// - recompute() after it recomputed Context::results: rebuilds the tables and checks;
/// - rebuildOverlays() inside its own overlay rebuild (attaches the model curve when the
///   overlays are shown; the panel replots once), clearOverlays() (detach + delete),
///   forgetOverlays() (the plot was destroyed and deleted the items);
/// - setOverlaysShown() when the mode changes (Open loop shows them);
/// - copyText() / readoutText() for "Copy results" and the image-export readout.
/// The user's edits write Context::settings and call the user-edit hook given to the
/// constructor (the panel recomputes and emits settingsChanged()).
///
/// v1.4.1: "processTypeCombo" at the top of "modelGroup" (Self-regulating / Integrating); with
/// Integrating the method, from / to, compare and tangent controls are hidden and the results,
/// checks, tuning and model curve come from Context::integrating (see AnalysisPanel.h). Group
/// "keptGroup" ("keepButton", "keptTable", "removeKeptButton", "keptPlot", "keptChecksList") below
/// "tuningGroup" keeps results in AnalysisSettings::keptResults.
///
/// Texts use the "mb::AnalysisPanel" translation context (they moved from AnalysisPanel).
class OpenLoopPage : public QWidget
{
    Q_DECLARE_TR_FUNCTIONS(mb::AnalysisPanel)
public:
    OpenLoopPage(analysis::Context *context, std::function<void()> userEdited,
                 QWidget *parent = nullptr);
    ~OpenLoopPage() override;

    void syncFromSettings();
    void recompute();

    void setOverlaysShown(bool shown);
    bool overlaysShown() const { return m_overlaysShown; }
    void rebuildOverlays();
    void clearOverlays();
    void forgetOverlays();

    /// resultsTable, compareTable (when shown) and tuningTable (with the controller names) as TSV,
    /// separated by empty lines, ending with a line break; then the kept table when it has rows.
    /// Without a current valid result: only the kept table (empty when it has no rows).
    QString copyText() const;
    /// The PV line of AnalysisPanel::readoutText(); empty without a valid PV result.
    QString readoutText() const;
    /// v1.4.1: this page's sections of the lab report (LabReport.h), in report order, built from
    /// the current results with the same texts as the tables (empty list without a valid result).
    QList<LabReportSection> reportSections() const;

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    friend class ::TstAnalysisPanel;
    friend class ::TstOpenLoopPage;

    enum class Quantity {
        Y0, Y100, DeltaPv, DeltaCo, K, KPct, L, T, LOverT, Fit,
        SlopeBefore, SlopeAfter, Kv, KvPct ///< integrating only
    };

    bool integratingShown() const;
    /// The integrating result when the process type is Integrating and it is valid, else null.
    const IntegratingResult *integratingResult() const;
    QString kvUnit() const;
    QString explainIntegrating(Quantity quantity, const IntegratingResult *r) const;
    QString explainIntegratingTuning(int column, ControllerKind kind, const TuningRow &row,
                                     const IntegratingResult &r) const;
    /// The current PV result can be kept; `why` (when given) says what is missing.
    bool canKeep(QString *why = nullptr) const;
    std::optional<KeptResult> currentKept() const;
    void onKeep();
    void onRemoveKept();
    void onKeptItemChanged(QTableWidgetItem *item);
    void rebuildKept();
    /// The sentences of the checks list, in order (also used by the report).
    QStringList currentCheckTexts() const;
    void fillChecksList(QListWidget *list, const QStringList &texts);
    QStringList keptCheckTexts() const;

    void buildUi();
    void syncModelSpins();
    void updateEnabled();
    void updateModelColorButton();
    void onPickModelColor();
    void onMethodChanged();
    void onModelPercentChanged();
    void rebuildResultsTable();
    void rebuildChecks();
    void rebuildTuningTable();
    void rebuildCompare();
    void onCompareToggled();
    /// Methods shown in compareTable: settings.compareMethods without the selected method.
    QList<ModelMethod> comparedMethods() const;
    /// CO changes after the step (the loop looks closed): see AnalysisPanel.h.
    bool coMovedAfterStep(const StepResult &result) const;

    // Tooltips (all text built in these functions).
    QString explainResult(Quantity quantity, const StepResult *result) const;
    QString explainModelTime(bool forL, const StepResult *result, ModelMethod method) const;
    QString explainTuning(int column, ControllerKind kind, const TuningRow &row,
                          const StepResult &result) const;

    analysis::Context *m_ctx;
    std::function<void()> m_userEdited;

    QComboBox *m_processTypeCombo = nullptr;
    QLabel *m_methodLabel = nullptr;
    QLabel *m_fromLabel = nullptr;
    QLabel *m_toLabel = nullptr;
    QComboBox *m_methodCombo = nullptr;
    QDoubleSpinBox *m_fromSpin = nullptr;
    QDoubleSpinBox *m_toSpin = nullptr;
    QCheckBox *m_tangentT632Check = nullptr;
    QTableWidget *m_resultsTable = nullptr;
    QWidget *m_compareRow = nullptr;
    QMap<ModelMethod, QCheckBox *> m_compareChecks;
    QTableWidget *m_compareTable = nullptr;
    /// Results of the compared methods (same order as comparedMethods()), computed by recompute().
    QList<QPair<ModelMethod, StepResult>> m_compareResults;
    QCheckBox *m_showModelCheck = nullptr;
    QPushButton *m_modelColorButton = nullptr;
    /// Seam for the colour dialog: (current colour, parent) -> chosen colour, invalid when
    /// cancelled. Tests replace it.
    std::function<QColor(const QColor &, QWidget *)> m_pickColor;
    QListWidget *m_checksList = nullptr;
    QComboBox *m_ruleCombo = nullptr;
    QDoubleSpinBox *m_lambdaSpin = nullptr;
    QCheckBox *m_minutesCheck = nullptr;
    QTableWidget *m_tuningTable = nullptr;
    QLabel *m_tuningNote = nullptr;
    QPushButton *m_keepButton = nullptr;
    QPushButton *m_removeKeptButton = nullptr;
    QTableWidget *m_keptTable = nullptr;
    QwtPlot *m_keptPlot = nullptr;
    QListWidget *m_keptChecksList = nullptr;
    QList<QwtPlotItem *> m_keptItems; ///< owned by keptPlot (deleted with it)
    QString m_keptPlotKey;
    QStringList m_keptKey;            ///< what the kept table shows (rebuild only on change)

    QList<QwtPlotItem *> m_overlayItems; ///< model, tangent and compared curves (owned while attached)
    bool m_overlaysShown = true;
    bool m_updating = false; ///< programmatic control changes: no user handling
    double m_prevFrom = 0.0;
    double m_prevTo = 63.2;
};

} // namespace mb
