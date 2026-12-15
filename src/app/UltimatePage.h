#pragma once

// Internal page of AnalysisPanel (not a contract): the Ultimate test area (v1.4.1).
// AnalysisPanel.h specifies its controls, texts, tooltips and overlays.

#include "AnalysisCommon.h"
#include "LabReport.h"
#include "UltimateAnalysis.h"

#include <QCoreApplication>
#include <QList>
#include <QStringList>
#include <QWidget>

#include <functional>

class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QListWidget;
class QResizeEvent;
class QTableWidget;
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
///
/// Children: "ultimateTestGroup" ("ultimateTestCombo", "kuSpin" with its label "Gain in use (Kp)",
/// "relayAmplitudeSpin", "relayHysteresisSpin"), "ultimateResultsGroup" ("ultimateResultsTable",
/// "ultimateChecksList"), "ultimateTuningGroup" ("ultimateRuleCombo", "ultimateTuningTable",
/// "ultimateTuningNote"). The tuning table and the gain in use follow the Controller group
/// (AnalysisSettings::controller); Ti and Td follow AnalysisSettings::timeInMinutes.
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
    /// Settings, Results, Checks and Tuning sections (HTML, escaped); empty without a valid result.
    QList<LabReportSection> reportSections() const;

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    friend class ::TstAnalysisPanel;
    friend class ::TstUltimatePage;

    enum class Quantity { Ku, KuPercent, Pu, Cycles, Amplitude, Trend, RelayAmplitude };

    void buildUi();
    void updateTestControls();
    void syncKuSpin();
    void onKuSpinEdited();
    void rebuildResults();
    void rebuildChecks();
    void rebuildTuning();
    QStringList checkSentences() const;
    QString valueText(Quantity q) const;
    QString explain(Quantity q) const;
    QString explainTuning(int column, const TuningRow &row) const;
    QString kuUnit() const;
    /// Ku in %/% (nullopt without both ranges or without Ku).
    std::optional<double> kuPercent() const;
    bool resultUsable() const { return m_analysed && m_result.valid; }

    analysis::Context *m_ctx;
    std::function<void()> m_userEdited;
    UltimateResult m_result;
    bool m_analysed = false;
    QList<QwtPlotItem *> m_overlayItems;
    bool m_overlaysShown = false;
    bool m_updating = false; ///< programmatic control changes: no user handling

    QComboBox *m_testCombo = nullptr;
    QLabel *m_kuLabel = nullptr;
    QDoubleSpinBox *m_kuSpin = nullptr;
    QLabel *m_relayLabel = nullptr;
    QDoubleSpinBox *m_relaySpin = nullptr;
    QLabel *m_hystLabel = nullptr;
    QDoubleSpinBox *m_hystSpin = nullptr;
    QTableWidget *m_resultsTable = nullptr;
    QListWidget *m_checksList = nullptr;
    QComboBox *m_ruleCombo = nullptr;
    QTableWidget *m_tuningTable = nullptr;
    QLabel *m_tuningNote = nullptr;
};

} // namespace mb
