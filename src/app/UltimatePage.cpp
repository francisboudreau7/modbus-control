#include "UltimatePage.h"

#include "ClipboardCopy.h"
#include "PidForm.h"
#include "PlotCursors.h"
#include "Recorder.h"
#include "Tuning.h"
#include "TrendPlot.h"

#include <qwt_plot.h>
#include <qwt_plot_curve.h>
#include <qwt_plot_item.h>
#include <qwt_plot_marker.h>
#include <qwt_symbol.h>
#include <qwt_text.h>

#include <QAbstractItemView>
#include <QApplication>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QIcon>
#include <QLabel>
#include <QListWidget>
#include <QPair>
#include <QPen>
#include <QResizeEvent>
#include <QSignalBlocker>
#include <QStyle>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace mb {

using namespace analysis;

namespace {

/// setSuffix() resets the edited text, so only call it when the suffix changes.
void setSuffixIfChanged(QDoubleSpinBox *spin, const QString &suffix)
{
    if (spin->suffix() != suffix)
        spin->setSuffix(suffix);
}

/// Sets a spin's value unless that would not change it or the user is typing in it.
void setSpinValue(QDoubleSpinBox *spin, double v)
{
    if (spin->hasFocus() || spin->isAncestorOf(QApplication::focusWidget()))
        return;
    if (std::abs(spin->value() - v) <= 1e-12 * std::max(1.0, std::abs(v)))
        return;
    spin->setValue(v);
}

QString ultimateRuleName(UltimateRule rule)
{
    switch (rule) {
    case UltimateRule::ZieglerNichols:
        return QCoreApplication::translate("mb::AnalysisPanel", "Ziegler-Nichols (closed loop)");
    case UltimateRule::TyreusLuyben:
        return QCoreApplication::translate("mb::AnalysisPanel", "Tyreus-Luyben");
    case UltimateRule::SomeOvershoot:
        return QCoreApplication::translate("mb::AnalysisPanel", "Some overshoot");
    case UltimateRule::NoOvershoot:
        return QCoreApplication::translate("mb::AnalysisPanel", "No overshoot");
    }
    return toString(rule);
}

/// The rule's formula for one cell with %1 = Ku and %2 = Pu; empty when the row is not defined.
/// column: 0 = Kp, 1 = Ti, 2 = Td.
QString ultimateFormula(UltimateRule rule, ControllerKind kind, int column)
{
    struct Entry {
        UltimateRule rule;
        ControllerKind kind;
        const char16_t *kp;
        const char16_t *ti;
        const char16_t *td;
    };
    static const Entry table[] = {
        {UltimateRule::ZieglerNichols, ControllerKind::P, u"0.5 × %1", nullptr, nullptr},
        {UltimateRule::ZieglerNichols, ControllerKind::PI, u"0.45 × %1", u"%2 / 1.2", nullptr},
        {UltimateRule::ZieglerNichols, ControllerKind::PID, u"0.6 × %1", u"%2 / 2", u"%2 / 8"},
        {UltimateRule::TyreusLuyben, ControllerKind::PI, u"%1 / 3.2", u"2.2 × %2", nullptr},
        {UltimateRule::TyreusLuyben, ControllerKind::PID, u"%1 / 2.2", u"2.2 × %2", u"%2 / 6.3"},
        {UltimateRule::SomeOvershoot, ControllerKind::PID, u"0.33 × %1", u"%2 / 2", u"%2 / 3"},
        {UltimateRule::NoOvershoot, ControllerKind::PID, u"0.2 × %1", u"%2 / 2", u"%2 / 3"},
    };
    for (const Entry &e : table) {
        if (e.rule == rule && e.kind == kind) {
            const char16_t *f = column == 0 ? e.kp : column == 1 ? e.ti : e.td;
            return f ? QString::fromUtf16(f) : QString();
        }
    }
    return {};
}

} // namespace

UltimatePage::UltimatePage(Context *context, std::function<void()> userEdited, QWidget *parent)
    : QWidget(parent), m_ctx(context), m_userEdited(std::move(userEdited))
{
    setObjectName(QStringLiteral("ultimatePage"));
    buildUi();
    syncFromSettings();
}

UltimatePage::~UltimatePage()
{
    clearOverlays();
}

// ---------------------------------------------------------------------------------------------
// UI

void UltimatePage::buildUi()
{
    auto *col = new QVBoxLayout(this);
    col->setContentsMargins(0, 0, 0, 0);

    // 3. Test
    auto *testGroup = new QGroupBox(tr("3. Test"), this);
    testGroup->setObjectName(QStringLiteral("ultimateTestGroup"));
    auto *tg = new QGridLayout(testGroup);
    m_testCombo = new QComboBox(testGroup);
    m_testCombo->setObjectName(QStringLiteral("ultimateTestCombo"));
    m_testCombo->addItem(tr("Sustained oscillation"),
                         static_cast<int>(UltimateTest::SustainedOscillation));
    m_testCombo->addItem(tr("Relay test"), static_cast<int>(UltimateTest::Relay));
    m_testCombo->setToolTip(
        tr("Sustained oscillation: the controller is P-only and its gain was raised until the PV "
           "oscillates steadily; Ku is that gain. Relay test: an on-off output of amplitude d "
           "makes the PV oscillate by itself and Ku is estimated from the PV amplitude."));
    m_kuLabel = new QLabel(testGroup);
    m_kuSpin = makePrecisionSpin("kuSpin", 1e-9, 1e9, 1.0, testGroup);
    m_relayLabel = new QLabel(tr("Relay amplitude d"), testGroup);
    m_relaySpin = makePrecisionSpin("relayAmplitudeSpin", 0.0, 1e9, 0.0, testGroup);
    m_relaySpin->setSpecialValueText(tr("From the CO"));
    m_relaySpin->setToolTip(
        tr("Amplitude d of the relay: the output swings by +d and -d around its bias. \"From the CO\" "
           "measures it from the controller output tag (half of its maximum minus minimum between "
           "the cursors)."));
    m_hystLabel = new QLabel(tr("Hysteresis h"), testGroup);
    m_hystSpin = makePrecisionSpin("relayHysteresisSpin", 0.0, 1e9, 0.0, testGroup);
    m_hystSpin->setToolTip(
        tr("Hysteresis h of the relay switch, in PV units (0 = none). It is used in the formula of Ku."));
    tg->addWidget(new QLabel(tr("Test"), testGroup), 0, 0);
    tg->addWidget(m_testCombo, 0, 1);
    tg->addWidget(m_kuLabel, 1, 0);
    tg->addWidget(m_kuSpin, 1, 1);
    tg->addWidget(m_relayLabel, 2, 0);
    tg->addWidget(m_relaySpin, 2, 1);
    tg->addWidget(m_hystLabel, 3, 0);
    tg->addWidget(m_hystSpin, 3, 1);
    col->addWidget(testGroup);
    connect(m_testCombo, &QComboBox::currentIndexChanged, this, [this] {
        if (m_updating)
            return;
        m_ctx->settings.ultimate.test = static_cast<UltimateTest>(m_testCombo->currentData().toInt());
        updateTestControls();
        m_userEdited();
    });
    connect(m_kuSpin, &QDoubleSpinBox::valueChanged, this, [this] { onKuSpinEdited(); });
    connect(m_relaySpin, &QDoubleSpinBox::valueChanged, this, [this](double v) {
        if (m_updating)
            return;
        m_ctx->settings.ultimate.relayAmplitude = v;
        m_userEdited();
    });
    connect(m_hystSpin, &QDoubleSpinBox::valueChanged, this, [this](double v) {
        if (m_updating)
            return;
        m_ctx->settings.ultimate.relayHysteresis = v;
        m_userEdited();
    });

    // 4. Results
    auto *resultsGroup = new QGroupBox(tr("4. Results"), this);
    resultsGroup->setObjectName(QStringLiteral("ultimateResultsGroup"));
    auto *rg = new QVBoxLayout(resultsGroup);
    m_resultsTable = new QTableWidget(0, 2, resultsGroup);
    m_resultsTable->setObjectName(QStringLiteral("ultimateResultsTable"));
    m_resultsTable->setHorizontalHeaderLabels({tr("Quantity"), tr("Value")});
    m_resultsTable->verticalHeader()->setVisible(false);
    m_resultsTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_resultsTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_resultsTable->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setupTable(m_resultsTable);
    m_checksList = new QListWidget(resultsGroup);
    m_checksList->setObjectName(QStringLiteral("ultimateChecksList"));
    m_checksList->setSelectionMode(QAbstractItemView::NoSelection);
    m_checksList->setFocusPolicy(Qt::NoFocus);
    m_checksList->setWordWrap(true);
    m_checksList->setTextElideMode(Qt::ElideNone);
    m_checksList->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_checksList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_checksList->setVisible(false);
    rg->addWidget(m_resultsTable);
    rg->addWidget(m_checksList);
    col->addWidget(resultsGroup);

    // 5. Tuning
    auto *tuningGroup = new QGroupBox(tr("5. Tuning"), this);
    tuningGroup->setObjectName(QStringLiteral("ultimateTuningGroup"));
    auto *ug = new QGridLayout(tuningGroup);
    m_ruleCombo = new QComboBox(tuningGroup);
    m_ruleCombo->setObjectName(QStringLiteral("ultimateRuleCombo"));
    for (UltimateRule r : {UltimateRule::ZieglerNichols, UltimateRule::TyreusLuyben,
                           UltimateRule::SomeOvershoot, UltimateRule::NoOvershoot})
        m_ruleCombo->addItem(ultimateRuleName(r), static_cast<int>(r));
    m_ruleCombo->setToolTip(
        tr("Tuning rule that turns Ku and Pu into controller settings. Ziegler-Nichols is the "
           "classic (and lively) one; Tyreus-Luyben, Some overshoot and No overshoot are gentler."));
    m_tuningTable = new QTableWidget(0, 3, tuningGroup);
    m_tuningTable->setObjectName(QStringLiteral("ultimateTuningTable"));
    m_tuningTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_tuningTable->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setupTable(m_tuningTable);
    m_tuningNote = new QLabel(tuningGroup);
    m_tuningNote->setObjectName(QStringLiteral("ultimateTuningNote"));
    m_tuningNote->setWordWrap(true);
    ug->addWidget(new QLabel(tr("Rule"), tuningGroup), 0, 0);
    ug->addWidget(m_ruleCombo, 0, 1);
    ug->addWidget(m_tuningTable, 1, 0, 1, 2);
    ug->addWidget(m_tuningNote, 2, 0, 1, 2);
    col->addWidget(tuningGroup);
    connect(m_ruleCombo, &QComboBox::currentIndexChanged, this, [this] {
        if (m_updating)
            return;
        m_ctx->settings.ultimate.rule = static_cast<UltimateRule>(m_ruleCombo->currentData().toInt());
        rebuildTuning();
        m_userEdited();
    });
}

void UltimatePage::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    rebuildChecks();
}

// ---------------------------------------------------------------------------------------------
// Controls <-> settings

void UltimatePage::syncFromSettings()
{
    const UltimateSettings &u = m_ctx->settings.ultimate;
    const bool was = m_updating;
    m_updating = true;
    {
        const QSignalBlocker b1(m_testCombo);
        const QSignalBlocker b2(m_relaySpin);
        const QSignalBlocker b3(m_hystSpin);
        const QSignalBlocker b4(m_ruleCombo);
        m_testCombo->setCurrentIndex(std::max(0, m_testCombo->findData(static_cast<int>(u.test))));
        setSpinValue(m_relaySpin, u.relayAmplitude);
        setSpinValue(m_hystSpin, u.relayHysteresis);
        m_ruleCombo->setCurrentIndex(std::max(0, m_ruleCombo->findData(static_cast<int>(u.rule))));
    }
    updateTestControls();
    m_updating = was;
}

void UltimatePage::updateTestControls()
{
    const bool was = m_updating;
    m_updating = true;
    const bool sustained = m_ctx->settings.ultimate.test == UltimateTest::SustainedOscillation;
    m_kuLabel->setVisible(sustained);
    m_kuSpin->setVisible(sustained);
    m_relayLabel->setVisible(!sustained);
    m_relaySpin->setVisible(!sustained);
    m_hystLabel->setVisible(!sustained);
    m_hystSpin->setVisible(!sustained);
    const QString cu = m_ctx->coUnit();
    const QString pu = m_ctx->pvUnit();
    setSuffixIfChanged(m_relaySpin, cu.isEmpty() ? QString() : u' ' + cu);
    setSuffixIfChanged(m_hystSpin, pu.isEmpty() ? QString() : u' ' + pu);
    syncKuSpin();
    m_updating = was;
}

void UltimatePage::syncKuSpin()
{
    const AnalysisSettings &s = m_ctx->settings;
    const PidColumnLabels labels = pidColumnLabels(s.controller, s.timeInMinutes);
    m_kuLabel->setText(tr("Gain in use (%1)").arg(labels.gain));
    const FormValues fv =
        toForm(IdealPid{s.ultimate.kuTyped, std::nullopt, std::nullopt}, s.controller,
               m_ctx->pidSpans(), s.timeInMinutes);
    const bool pb = s.controller.gain == GainUnit::ProportionalBand;
    QString suffix;
    if (pb) {
        suffix = QStringLiteral(" %");
    } else {
        const QString unit = kuUnit();
        suffix = unit.isEmpty() ? QString() : u' ' + unit;
    }
    setSuffixIfChanged(m_kuSpin, suffix);
    if (fv.available && fv.gain) {
        const QSignalBlocker b(m_kuSpin);
        setSpinValue(m_kuSpin, *fv.gain);
        m_kuSpin->setEnabled(true);
        m_kuSpin->setToolTip(
            tr("The gain of the P-only controller when the loop oscillated steadily, shown in the "
               "gain form chosen in the Controller group. This is Ku."));
    } else {
        m_kuSpin->setEnabled(false);
        m_kuSpin->setToolTip(fv.reason);
    }
}

void UltimatePage::onKuSpinEdited()
{
    if (m_updating)
        return;
    const AnalysisSettings &s = m_ctx->settings;
    FormValues fv;
    fv.gain = m_kuSpin->value();
    const std::optional<IdealPid> ideal =
        fromForm(fv, s.controller, m_ctx->pidSpans(), s.timeInMinutes);
    if (!ideal || !(ideal->kp > 0.0) || !std::isfinite(ideal->kp)) {
        const bool was = m_updating;
        m_updating = true;
        syncKuSpin();
        m_updating = was;
        return;
    }
    m_ctx->settings.ultimate.kuTyped = ideal->kp;
    m_userEdited();
}

// ---------------------------------------------------------------------------------------------
// Recompute

QString UltimatePage::resultError() const
{
    return (m_analysed && !m_result.valid) ? m_result.error : QString();
}

QString UltimatePage::kuUnit() const
{
    const QString pu = m_ctx->pvUnit();
    const QString cu = m_ctx->coUnit();
    return (!pu.isEmpty() && !cu.isEmpty()) ? cu + u'/' + pu : QString();
}

std::optional<double> UltimatePage::kuPercent() const
{
    if (!m_result.ku || !m_ctx->percentGainsShown())
        return std::nullopt;
    return *m_result.ku * *m_ctx->pvSpan() / *m_ctx->coSpan();
}

void UltimatePage::recompute()
{
    const AnalysisSettings &s = m_ctx->settings;
    m_result = UltimateResult{};
    m_analysed = false;
    if (m_ctx->recorder && m_ctx->hasBothCursors() && s.pvTagId != 0) {
        const PlotCursors *cur = m_ctx->cursors();
        m_result = analyzeUltimate(*m_ctx->recorder, s.pvTagId, s.deltaCoTagId, cur->c1(), cur->c2(),
                                   s.ultimate, s.coRangeMin, s.coRangeMax);
        m_analysed = true;
    }
    updateTestControls();
    rebuildResults();
    rebuildChecks();
    rebuildTuning();
}

// ---------------------------------------------------------------------------------------------
// Results

QString UltimatePage::valueText(Quantity q) const
{
    if (!resultUsable())
        return kDash;
    const UltimateResult &r = m_result;
    switch (q) {
    case Quantity::Ku:
        return r.ku ? withUnit(g4(*r.ku), kuUnit()) : kDash;
    case Quantity::KuPercent: {
        const std::optional<double> v = kuPercent();
        return v ? g4(*v) + QStringLiteral(" %/%") : kDash;
    }
    case Quantity::Pu:
        return r.pu ? g4(*r.pu) + QStringLiteral(" s") : kDash;
    case Quantity::Cycles:
        return QString::number(r.cycles);
    case Quantity::Amplitude:
        return r.amplitude ? withUnit(g4(*r.amplitude), m_ctx->pvUnit()) : kDash;
    case Quantity::Trend: {
        QString word;
        switch (r.trend) {
        case AmplitudeTrend::Sustained:
            word = tr("Sustained");
            break;
        case AmplitudeTrend::Growing:
            word = tr("Growing");
            break;
        case AmplitudeTrend::Decaying:
            word = tr("Decaying");
            break;
        }
        return r.amplitudeRatio ? tr("%1 (last / first = %2)").arg(word, g4(*r.amplitudeRatio)) : word;
    }
    case Quantity::RelayAmplitude:
        return r.relayAmplitude ? withUnit(g4(*r.relayAmplitude), m_ctx->coUnit()) : kDash;
    }
    return kDash;
}

void UltimatePage::rebuildResults()
{
    struct Row {
        Quantity q;
        QString label;
    };
    const bool relay = m_ctx->settings.ultimate.test == UltimateTest::Relay;
    QList<Row> rows{{Quantity::Ku, QStringLiteral("Ku")}};
    if (m_ctx->percentGainsShown())
        rows.append({Quantity::KuPercent, QStringLiteral("Ku (%/%)")});
    rows.append({{Quantity::Pu, QStringLiteral("Pu")},
                 {Quantity::Cycles, tr("Cycles")},
                 {Quantity::Amplitude, tr("Amplitude a")},
                 {Quantity::Trend, tr("Amplitude trend")}});
    if (relay)
        rows.append({Quantity::RelayAmplitude, tr("Relay amplitude d")});

    m_resultsTable->clearContents();
    m_resultsTable->setRowCount(0);
    for (const Row &row : std::as_const(rows)) {
        const int n = m_resultsTable->rowCount();
        m_resultsTable->insertRow(n);
        const QString tooltip = explain(row.q);
        m_resultsTable->setItem(n, 0, makeItem(row.label, false, tooltip));
        m_resultsTable->setItem(n, 1, makeItem(valueText(row.q), true, tooltip));
    }
    fitTableHeight(m_resultsTable);
}

QString UltimatePage::explain(Quantity q) const
{
    const UltimateResult &r = m_result;
    const UltimateSettings &us = m_ctx->settings.ultimate;
    const bool ok = resultUsable();
    const QString pu = m_ctx->pvUnit();
    const QString cu = m_ctx->coUnit();
    QString name;
    QString meaning;
    QStringList lines;
    switch (q) {
    case Quantity::Ku: {
        name = tr("Ku, ultimate gain");
        meaning = tr("the controller gain at which the loop oscillates steadily.");
        if (us.test == UltimateTest::SustainedOscillation) {
            lines << tr("Ku = the gain in use (typed in step 3)");
            if (ok && r.ku)
                lines << QStringLiteral("Ku = ") + withUnit(g4(*r.ku), kuUnit());
        } else {
            const bool hyst = us.relayHysteresis > 0.0 && ok && r.amplitude
                              && us.relayHysteresis < *r.amplitude;
            lines << (hyst ? tr("Ku = 4 d / (π √(a² − h²)) (relay with hysteresis h)")
                           : tr("Ku = 4 d / (π a)"));
            if (ok && r.ku && r.relayAmplitude && r.amplitude) {
                if (hyst) {
                    lines << QStringLiteral(u"Ku = 4 × %1 / (π × √(%2² − %3²)) = %4")
                                 .arg(g4p(*r.relayAmplitude), g4p(*r.amplitude),
                                      g4p(us.relayHysteresis), g4(*r.ku));
                } else {
                    lines << QStringLiteral(u"Ku = 4 × %1 / (π × %2) = %3")
                                 .arg(g4p(*r.relayAmplitude), g4p(*r.amplitude), g4(*r.ku));
                }
            } else {
                lines << tr("Choose the controller output (CO) tag in step 1 or type d in step 3.");
            }
            lines << tr("This describing-function estimate is approximate: for lag-dominant processes "
                        "it is typically 10-20 % low.");
        }
        break;
    }
    case Quantity::KuPercent: {
        name = QStringLiteral("Ku (%/%)");
        meaning = tr("the ultimate gain for signals expressed in percent of their ranges.");
        lines << tr("Ku (%/%) = Ku × PV span / CO span");
        const std::optional<double> v = kuPercent();
        if (ok && v) {
            lines << QStringLiteral(u"Ku (%/%) = %1 × %2 / %3 = %4 %/%")
                         .arg(g4p(*r.ku), g4p(*m_ctx->pvSpan()), g4p(*m_ctx->coSpan()), g4(*v));
        }
        break;
    }
    case Quantity::Pu: {
        name = tr("Pu, ultimate period");
        meaning = tr("the period of the steady oscillation.");
        lines << tr("Pu = mean of the intervals between consecutive maxima and between consecutive "
                    "minima");
        if (ok && r.pu) {
            lines << tr("%1 maxima and %2 minima between the cursors: Pu = %3 s")
                         .arg(QString::number(r.maxTimes.size()), QString::number(r.minTimes.size()),
                              g4(*r.pu));
            if (r.maxTimes.size() >= 2) {
                lines << tr("First maximum at %1, last maximum at %2.")
                             .arg(fmtSeconds(r.maxTimes.first()), fmtSeconds(r.maxTimes.last()));
            }
        }
        break;
    }
    case Quantity::Cycles: {
        name = tr("Cycles");
        meaning = tr("the number of full oscillations between the cursors; at least 3 are needed for "
                     "a reliable Pu.");
        lines << tr("cycles = number of maxima − 1");
        if (ok)
            lines << QStringLiteral("cycles = %1 − 1 = %2")
                         .arg(QString::number(r.maxTimes.size()), QString::number(r.cycles));
        break;
    }
    case Quantity::Amplitude: {
        name = tr("Amplitude a");
        meaning = tr("half of the mean peak-to-peak swing of the PV.");
        lines << tr("a = mean peak-to-peak swing / 2");
        if (ok && r.amplitude)
            lines << QStringLiteral("a = %1 / 2 = %2")
                         .arg(g4p(2.0 * *r.amplitude), withUnit(g4(*r.amplitude), pu));
        break;
    }
    case Quantity::Trend: {
        name = tr("Amplitude trend");
        meaning = tr("how the swing changes between the first and the last cycle: it must stay "
                     "constant for Ku and Pu to be valid.");
        lines << tr("ratio = last peak-to-peak / first peak-to-peak");
        if (ok && r.amplitudeRatio)
            lines << QStringLiteral("ratio = %1").arg(g4(*r.amplitudeRatio));
        lines << tr("Sustained within ±15 % of 1 (0.85 to 1.15); above that the oscillation is growing, "
                    "below it is decaying.");
        break;
    }
    case Quantity::RelayAmplitude: {
        name = tr("Relay amplitude d");
        meaning = tr("half of the swing of the relay output, in controller-output units.");
        if (us.relayAmplitude > 0.0) {
            lines << tr("d = typed in step 3");
        } else {
            lines << tr("d = (CO max − CO min) / 2 between the cursors");
            if (ok && r.outMax && r.outMin)
                lines << QStringLiteral("d = (%1 − %2) / 2 = %3")
                             .arg(g4p(*r.outMax), g4p(*r.outMin), g4((*r.outMax - *r.outMin) / 2.0));
        }
        if (ok && r.relayAmplitude)
            lines << QStringLiteral("d = ") + withUnit(g4(*r.relayAmplitude), cu);
        break;
    }
    }
    return tip(name, meaning, lines);
}

// ---------------------------------------------------------------------------------------------
// Checks

QStringList UltimatePage::checkSentences() const
{
    QStringList out;
    if (!m_analysed)
        return out;
    const bool relay = m_ctx->settings.ultimate.test == UltimateTest::Relay;
    for (UltimateCheck c : std::as_const(m_result.checks)) {
        switch (c) {
        case UltimateCheck::FewCycles:
            out << tr("Fewer than three full cycles between the cursors: Pu is uncertain. Move the "
                      "cursors to include more cycles.");
            break;
        case UltimateCheck::AmplitudeNotConstant:
            if (relay) {
                out << tr("The amplitude is %1 between the cursors: the relay oscillation has not "
                          "settled yet, so Ku is uncertain. Move the cursors to the part where the "
                          "amplitude stays constant.")
                           .arg(m_result.trend == AmplitudeTrend::Growing ? tr("growing") : tr("decaying"));
            } else if (m_result.trend == AmplitudeTrend::Growing) {
                out << tr("The amplitude is growing: the gain in use is above Ku. Lower the gain a "
                          "little: Ku is reached when the amplitude stays constant.");
            } else {
                out << tr("The amplitude is decaying: the gain in use is below Ku. Raise the gain a "
                          "little: Ku is reached when the amplitude stays constant.");
            }
            break;
        case UltimateCheck::OutputSaturated:
            out << tr("The controller output reached the limit of its range: the oscillation is "
                      "clipped, so Ku and Pu are not reliable. Use a smaller relay amplitude or a "
                      "lower gain.");
            break;
        case UltimateCheck::Asymmetric:
            out << tr("The PV spends much more time on one side of its mean than on the other: the "
                      "oscillation is not symmetric. This can come from an offset in the output or "
                      "from a non-linear valve, and Ku is less reliable.");
            break;
        case UltimateCheck::NoOutput:
            out << tr("Ku can't be computed: the relay amplitude d is unknown. Choose the controller "
                      "output (CO) tag in step 1 (it must move between the cursors), or type d.");
            break;
        case UltimateCheck::HysteresisLarge:
            out << tr("The hysteresis h is not smaller than the amplitude of the PV: it does not "
                      "match this oscillation, so Ku is computed without it and comes out low. "
                      "Check the value of h that your relay uses.");
            break;
        }
    }
    return out;
}

void UltimatePage::rebuildChecks()
{
    m_checksList->clear();
    const QStringList texts = checkSentences();
    if (!texts.isEmpty()) {
        const QIcon icon = style()->standardIcon(QStyle::SP_MessageBoxWarning);
        const int textWidth = std::max(120, m_checksList->viewport()->width() - 40);
        int total = 4;
        for (const QString &text : texts) {
            auto *item = new QListWidgetItem(icon, text, m_checksList);
            item->setFlags(Qt::ItemIsEnabled);
            item->setToolTip(text);
            const int h = m_checksList->fontMetrics()
                              .boundingRect(0, 0, textWidth, 2000, Qt::TextWordWrap, text)
                              .height()
                          + 8;
            item->setSizeHint(QSize(0, std::max(h, 24)));
            total += std::max(h, 24);
        }
        m_checksList->setFixedHeight(total);
    }
    m_checksList->setVisible(m_checksList->count() > 0);
}

// ---------------------------------------------------------------------------------------------
// Tuning

void UltimatePage::rebuildTuning()
{
    const AnalysisSettings &settings = m_ctx->settings;
    const ControllerSettings &controller = settings.controller;
    const bool minutes = settings.timeInMinutes;
    m_tuningTable->clearSpans();
    m_tuningTable->setRowCount(0);
    const bool pct = m_ctx->percentGainsShown() && controller.form == PidForm::Ideal
                     && controller.gain == GainUnit::Gain;
    const PidColumnLabels labels = pidColumnLabels(controller, minutes);
    QStringList headers{labels.gain};
    if (pct)
        headers << QStringLiteral("Kp (%/%)");
    headers << labels.integral << labels.derivative;
    m_tuningTable->setColumnCount(int(headers.size()));
    m_tuningTable->setHorizontalHeaderLabels(headers);

    QList<TuningRow> rows;
    if (resultUsable() && m_result.ku && m_result.pu)
        rows = tuneUltimate(*m_result.ku, *m_result.pu, settings.ultimate.rule);
    QStringList rowLabels;
    const PidSpans spans = m_ctx->pidSpans();
    for (int i = 0; i < rows.size(); ++i) {
        const TuningRow &row = rows.at(i);
        rowLabels << toString(row.kind);
        m_tuningTable->insertRow(i);
        if (!row.available) {
            const QString toolTip =
                tip(toString(row.kind),
                    tr("%1 gives no %2 setting.")
                        .arg(ultimateRuleName(settings.ultimate.rule), toString(row.kind)),
                    {});
            m_tuningTable->setItem(i, 0, makeItem(tr("not defined"), false, toolTip));
            m_tuningTable->setSpan(i, 0, 1, m_tuningTable->columnCount());
            continue;
        }
        const IdealPid ideal{row.kp.value_or(0.0), row.ti, row.td};
        const FormValues fv = toForm(ideal, controller, spans, minutes);
        if (!fv.available) {
            const QString toolTip = tip(toString(row.kind), fv.reason, {});
            m_tuningTable->setItem(i, 0, makeItem(fv.reason, false, toolTip));
            m_tuningTable->setSpan(i, 0, 1, m_tuningTable->columnCount());
            continue;
        }
        int c = 0;
        auto put = [&](const QString &text, int column, int part) {
            QString toolTip = explainTuning(column, row);
            if (part >= 0)
                toolTip = appendLines(toolTip, pidConversionLines(part, ideal, controller, spans, minutes));
            m_tuningTable->setItem(i, c++, makeItem(text, true, toolTip));
        };
        put(row.kp ? g4(fv.gain) : kDash, 0, 0);
        if (pct)
            put(row.kp ? g4(*row.kp * *m_ctx->pvSpan() / *m_ctx->coSpan()) : kDash, 3, -1);
        put(g4(fv.integral), 1, 1);
        put(g4(fv.derivative), 2, 2);
    }
    m_tuningTable->setVerticalHeaderLabels(rowLabels);
    fitTableHeight(m_tuningTable);

    QString note = tr("Ideal (ISA) form: u = Kp (e + 1/Ti ∫e dt + Td de/dt). Ti and Td in %1.")
                       .arg(minutes ? tr("min") : tr("s"));
    if (controller.form != PidForm::Ideal)
        note += u' ' + tr("Converted from the ideal form.");
    m_tuningNote->setText(note);
}

QString UltimatePage::explainTuning(int column, const TuningRow &row) const
{
    // column: 0 = Kp, 1 = Ti, 2 = Td, 3 = Kp (%/%)
    const UltimateRule rule = m_ctx->settings.ultimate.rule;
    const bool minutes = m_ctx->settings.timeInMinutes;
    const double ku = m_result.ku.value_or(kNaN);
    const double pu = m_result.pu.value_or(kNaN);
    const QString kindName = toString(row.kind);
    const QString ruleText = ultimateRuleName(rule);
    QString name;
    QString meaning;
    QStringList lines;

    if (column == 3) {
        name = QStringLiteral("Kp (%/%), ") + kindName;
        meaning = tr("controller gain for signals expressed in percent of their ranges.");
        lines << tr("Kp (%/%) = Kp × PV span / CO span");
        if (row.kp && m_ctx->pvSpan() && m_ctx->coSpan()) {
            lines << QStringLiteral(u"Kp (%/%) = %1 × %2 / %3 = %4 %/%")
                         .arg(g4p(*row.kp), g4p(*m_ctx->pvSpan()), g4p(*m_ctx->coSpan()),
                              g4(*row.kp * *m_ctx->pvSpan() / *m_ctx->coSpan()));
        }
        return tip(name, meaning, lines);
    }

    const QString format = ultimateFormula(rule, row.kind, column);
    const QString symbol = column == 0 ? QStringLiteral("Kp") : column == 1 ? QStringLiteral("Ti")
                                                                            : QStringLiteral("Td");
    name = symbol + QStringLiteral(", ") + kindName + QStringLiteral(" (") + ruleText + u')';
    meaning = column == 0   ? tr("proportional gain: controller output change per unit of PV error.")
              : column == 1 ? tr("integral time: how long the integral action takes to repeat the "
                                 "proportional action.")
                            : tr("derivative time: how far ahead the derivative action looks.");
    if (!format.isEmpty()) {
        lines << symbol + QStringLiteral(" = ")
                     + substitute(format, {QStringLiteral("Ku"), QStringLiteral("Pu")});
        const std::optional<double> value = column == 0 ? row.kp : column == 1 ? row.ti : row.td;
        if (value && std::isfinite(ku) && std::isfinite(pu)) {
            QString result = column == 0 ? withUnit(g4(*value), kuUnit()) : g4(*value) + QStringLiteral(" s");
            if (column != 0 && minutes)
                result += QStringLiteral(" = ") + g4(*value / 60.0) + QStringLiteral(" min");
            lines << symbol + QStringLiteral(" = ") + substitute(format, {g4p(ku), g4p(pu)})
                         + QStringLiteral(" = ") + result;
        }
    }
    return tip(name, meaning, lines);
}

// ---------------------------------------------------------------------------------------------
// Plot overlays

void UltimatePage::setOverlaysShown(bool shown)
{
    if (shown == m_overlaysShown)
        return;
    m_overlaysShown = shown;
    rebuildOverlays();
}

void UltimatePage::clearOverlays()
{
    for (QwtPlotItem *item : std::as_const(m_overlayItems)) {
        item->detach();
        delete item;
    }
    m_overlayItems.clear();
}

void UltimatePage::forgetOverlays()
{
    m_overlayItems.clear();
}

void UltimatePage::rebuildOverlays()
{
    clearOverlays();
    if (!m_ctx->plot || !m_overlaysShown || !resultUsable() || !m_ctx->hasBothCursors())
        return;
    const Tag *pvTag = m_ctx->tagById(m_ctx->settings.pvTagId);
    if (!pvTag || !pvTag->plotted)
        return;
    const UltimateResult &r = m_result;
    QwtPlot *plot = m_ctx->plot->plot();
    const int axis = pvTag->axis == YAxis::Right ? QwtPlot::yRight : QwtPlot::yLeft;
    QColor color(pvTag->color);
    if (!color.isValid())
        color = QColor(0x20, 0x20, 0x20);

    auto attach = [&](QwtPlotItem *item, double z) {
        item->setItemAttribute(QwtPlotItem::Legend, false);
        item->setYAxis(axis);
        item->setZ(z);
        item->attach(plot);
        m_overlayItems.append(item);
    };
    // Maxima (filled discs) and minima (hollow discs) of the PV.
    auto extremes = [&](const QList<double> &t, const QList<double> &y, bool filled,
                        const QString &title) {
        if (t.isEmpty())
            return;
        QVector<QPointF> pts;
        pts.reserve(t.size());
        for (qsizetype i = 0; i < t.size() && i < y.size(); ++i)
            pts.append(QPointF(t.at(i), y.at(i)));
        auto *curve = new QwtPlotCurve(title);
        curve->setStyle(QwtPlotCurve::NoCurve);
        curve->setSamples(pts);
        curve->setSymbol(new QwtSymbol(QwtSymbol::Ellipse,
                                       filled ? QBrush(color) : QBrush(QColor(255, 255, 255)),
                                       QPen(color.darker(130), 1.5), QSize(7, 7)));
        attach(curve, 25.0);
    };
    extremes(r.maxTimes, r.maxValues, true, tr("Maxima"));
    extremes(r.minTimes, r.minValues, false, tr("Minima"));

    // Pu: a dashed line from the first to the last maximum.
    if (r.maxTimes.size() >= 2 && r.maxValues.size() >= 2 && r.pu) {
        const QPointF a(r.maxTimes.first(), r.maxValues.first());
        const QPointF b(r.maxTimes.last(), r.maxValues.last());
        auto *line = new QwtPlotCurve(tr("Pu"));
        line->setSamples(QVector<QPointF>{a, b});
        line->setPen(QPen(color.darker(130), 1.5, Qt::DashLine));
        attach(line, 12.0);

        auto *label = new QwtPlotMarker;
        label->setValue((a + b) / 2.0);
        QwtText text(tr("Pu = %1 s").arg(g4(*r.pu)));
        text.setColor(QColor(0x20, 0x20, 0x20));
        text.setBackgroundBrush(QColor(255, 255, 255, 235));
        text.setBorderPen(QPen(color, 1));
        text.setBorderRadius(3);
        label->setLabel(text);
        label->setLabelAlignment(Qt::AlignHCenter | Qt::AlignTop);
        attach(label, 26.0);
    }
}

// ---------------------------------------------------------------------------------------------
// Copy / readout / report

QString UltimatePage::copyText() const
{
    if (!resultUsable())
        return {};
    QString text = tableToTsv(m_resultsTable->model(), {}) + QStringLiteral("\r\n");
    if (m_tuningTable->rowCount() > 0) {
        // The controller names are row headers, which tableToTsv() does not include.
        const QStringList lines = tableToTsv(m_tuningTable->model(), {}).split(QStringLiteral("\r\n"));
        for (int i = 0; i < lines.size(); ++i) {
            if (lines.at(i).isEmpty() && i == lines.size() - 1)
                break;
            const QString kind =
                i == 0 ? tr("Controller")
                       : (m_tuningTable->verticalHeaderItem(i - 1)
                              ? m_tuningTable->verticalHeaderItem(i - 1)->text()
                              : QString());
            text += kind + u'\t' + lines.at(i) + QStringLiteral("\r\n");
        }
    }
    return text;
}

QString UltimatePage::readoutText() const
{
    if (!resultUsable())
        return {};
    const UltimateResult &r = m_result;
    const bool relay = m_ctx->settings.ultimate.test == UltimateTest::Relay;
    QString ku = kDash;
    if (r.ku) {
        const std::optional<double> pct = kuPercent();
        ku = pct ? g4(*pct) + QStringLiteral(" %/%") : withUnit(g4(*r.ku), kuUnit());
    }
    const QString pu = r.pu ? g4(*r.pu) + QStringLiteral(" s") : kDash;
    const QString cycles = r.cycles == 1 ? tr("1 cycle") : tr("%1 cycles").arg(r.cycles);
    QString trend;
    switch (r.trend) {
    case AmplitudeTrend::Sustained:
        trend = tr("sustained");
        break;
    case AmplitudeTrend::Growing:
        trend = tr("growing");
        break;
    case AmplitudeTrend::Decaying:
        trend = tr("decaying");
        break;
    }
    return tr("Ultimate test (%1): Ku = %2, Pu = %3, %4, amplitude %5")
        .arg(relay ? tr("relay") : tr("sustained oscillation"), ku, pu, cycles, trend);
}

QList<LabReportSection> UltimatePage::reportSections() const
{
    if (!resultUsable())
        return {};
    const AnalysisSettings &s = m_ctx->settings;
    const UltimateSettings &u = s.ultimate;
    const bool relay = u.test == UltimateTest::Relay;
    auto esc = [](const QString &t) { return t.toHtmlEscaped(); };

    // Settings
    QList<QPair<QString, QString>> kv;
    const Tag *pv = m_ctx->tagById(s.pvTagId);
    const Tag *co = m_ctx->tagById(s.deltaCoTagId);
    kv << qMakePair(tr("Process value (PV)"), pv ? tagLabel(*pv) : kDash);
    kv << qMakePair(tr("Controller output (CO)"), co ? tagLabel(*co) : tr("not chosen"));
    kv << qMakePair(tr("Test"), relay ? tr("Relay test") : tr("Sustained oscillation"));
    if (relay) {
        kv << qMakePair(tr("Relay amplitude d"),
                        u.relayAmplitude > 0.0
                            ? withUnit(g4(u.relayAmplitude), m_ctx->coUnit())
                            : tr("From the CO") + (m_result.relayAmplitude
                                                       ? QStringLiteral(" (")
                                                             + withUnit(g4(*m_result.relayAmplitude),
                                                                        m_ctx->coUnit())
                                                             + u')'
                                                       : QString()));
        kv << qMakePair(tr("Hysteresis h"), withUnit(g4(u.relayHysteresis), m_ctx->pvUnit()));
    } else {
        kv << qMakePair(m_kuLabel->text(),
                        m_kuSpin->isEnabled() ? m_kuSpin->text() : withUnit(g4(u.kuTyped), kuUnit()));
    }
    kv << qMakePair(tr("Cursors"),
                    QStringLiteral("C1 = %1, C2 = %2").arg(fmtSeconds(m_result.t1), fmtSeconds(m_result.t2)));
    kv << qMakePair(tr("Controller form"), toString(s.controller.form));
    kv << qMakePair(tr("Tuning rule"), ultimateRuleName(u.rule));
    QString settingsHtml = QStringLiteral("<table border=\"1\" cellspacing=\"0\" cellpadding=\"3\">\n");
    for (const auto &pair : std::as_const(kv))
        settingsHtml += QStringLiteral("<tr><th align=\"left\">%1</th><td>%2</td></tr>\n")
                            .arg(esc(pair.first), esc(pair.second));
    settingsHtml += QStringLiteral("</table>");

    // Checks
    const QStringList checks = checkSentences();
    QString checksHtml;
    if (checks.isEmpty()) {
        checksHtml = QStringLiteral("<p>") + esc(tr("No problems found.")) + QStringLiteral("</p>");
    } else {
        checksHtml = QStringLiteral("<ul>");
        for (const QString &c : checks)
            checksHtml += QStringLiteral("<li>") + esc(c) + QStringLiteral("</li>");
        checksHtml += QStringLiteral("</ul>");
    }

    // Tuning
    QString tuningHtml = QStringLiteral("<p>") + esc(tr("Rule: %1.").arg(ultimateRuleName(u.rule)) + u' '
                                                     + m_tuningNote->text())
                         + QStringLiteral("</p>");
    if (m_tuningTable->rowCount() > 0)
        tuningHtml += tableToHtml(m_tuningTable);
    else
        tuningHtml += QStringLiteral("<p>") + esc(tr("Ku or Pu is missing: no tuning can be computed."))
                      + QStringLiteral("</p>");

    return {
        {LabReportSection::Kind::Settings, tr("Settings"), settingsHtml},
        {LabReportSection::Kind::Results, tr("Results"), tableToHtml(m_resultsTable)},
        {LabReportSection::Kind::Checks, tr("Checks"), checksHtml},
        {LabReportSection::Kind::Tuning, tr("Tuning"), tuningHtml},
    };
}

} // namespace mb
