#include "AnalysisCommon.h"
#include "AnalysisPanel.h"
#include "OpenLoopPage.h"
#include "PlotCursors.h"
#include "NumberSpinBox.h"
#include "Recorder.h"
#include "SampleBatch.h"
#include "StepAnalysis.h"
#include "StepAssistant.h"
#include "Tag.h"
#include "Tuning.h"
#include "TrendPlot.h"

#include <qwt_plot.h>
#include <qwt_plot_curve.h>
#include <qwt_plot_item.h>
#include <qwt_plot_marker.h>
#include <qwt_symbol.h>
#include <qwt_text.h>

#include <QCheckBox>
#include <QColor>
#include <QClipboard>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QGroupBox>
#include <QGuiApplication>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QRegularExpression>
#include <QShortcut>
#include <QLayout>
#include <QStackedWidget>
#include <QToolButton>
#include <QSignalSpy>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QtTest>

#include <cmath>
#include <functional>
#include <optional>

using namespace mb;

namespace {

constexpr TagId kCo = 1;
constexpr TagId kPv = 2;
constexpr TagId kOther = 3;

TagSample good(TagId id, double value)
{
    TagSample s;
    s.tagId = id;
    s.value = value;
    s.quality = Quality::Good;
    return s;
}

Tag makeTag(TagId id, const QString &name, const QString &unit, const QString &color)
{
    Tag t;
    t.id = id;
    t.name = name;
    t.unit = unit;
    t.color = color;
    t.plotted = true;
    return t;
}

QList<Tag> standardTags()
{
    return {
        makeTag(kCo, QStringLiteral("CO"), QStringLiteral("%"), QStringLiteral("#ff0000")),
        makeTag(kPv, QStringLiteral("PV"), QStringLiteral("degC"), QStringLiteral("#0000ff")),
        makeTag(kOther, QStringLiteral("Other"), QString(), QStringLiteral("#00aa00")),
    };
}

/// FOPDT: CO steps 20 -> 30 at coStep; PV = 50 + 10 * (1 - exp(-(t - 11.5) / 4)) after 11.5
/// (so with coStep = 10: K = 1, L = 1.5, T = 4). "Other" follows the PV (2 * pv - 40).
/// pvNoise: +-noise alternating on the PV before the step (deterministic); coRamp: CO rises by
/// coRamp per s from 5 s after the step (a loop that moves by itself).
void appendRows(Recorder &r, int fromIndex, int toIndex, double coStep = 10.0, double pvNoise = 0.0,
                double coRamp = 0.0)
{
    for (int i = fromIndex; i <= toIndex; ++i) {
        const double t = i * 0.1;
        const double co = (t >= coStep ? 30.0 : 20.0)
                          + (t >= coStep + 5.0 ? coRamp * (t - coStep - 5.0) : 0.0);
        double pv = t < 11.5 ? 50.0 : 50.0 + 10.0 * (1.0 - std::exp(-(t - 11.5) / 4.0));
        if (t < 9.0)
            pv += (i % 2 == 0 ? pvNoise : -pvNoise);
        SampleBatch b;
        b.t = t;
        b.samples = {good(kCo, co), good(kPv, pv), good(kOther, 2.0 * pv - 40.0)};
        r.append(b);
    }
}

template<class T>
T *child(QWidget &w, const char *name)
{
    return w.findChild<T *>(QLatin1String(name));
}

QTableWidget *table(QWidget &w, const char *name)
{
    return child<QTableWidget>(w, name);
}

QString g4(double v)
{
    return QString::number(v, 'g', 4);
}

/// Recorder + plot + panel wired together; the panel is configured for the FOPDT data (PV chosen,
/// CO tag as dCO, cursors at 9 s and 40 s) unless `configure` is false.
struct Fx {
    Recorder rec;
    TrendPlot plot;
    AnalysisPanel panel;

    explicit Fx(bool configure = true, const QList<Tag> &tags = standardTags(), double coStep = 10.0,
                double pvNoise = 0.0, double coRamp = 0.0)
    {
        appendRows(rec, 0, 600, coStep, pvNoise, coRamp);
        plot.setRecorder(&rec);
        plot.setTags(tags);
        plot.refresh();
        panel.setRecorder(&rec);
        panel.setPlot(&plot);
        panel.setTags(tags);
        if (configure) {
            AnalysisSettings s;
            s.pvTagId = kPv;
            s.setpointTagIds = {kPv};
            s.deltaCoTagId = kCo;
            s.showModel = true; // off by default since v1.3.3
            s.method = ModelMethod::ZeroTo632; // the default is Smith since v1.3.5
            s.percents = {0.0, 63.2};
            panel.setSettings(s);
            plot.cursors()->setC1(9.0);
            plot.cursors()->setC2(40.0);
        }
    }
    void setCursors(double c1, double c2)
    {
        plot.cursors()->setC1(c1);
        plot.cursors()->setC2(c2);
    }
    void apply(const std::function<void(AnalysisSettings &)> &edit)
    {
        AnalysisSettings s = panel.settings();
        edit(s);
        panel.setSettings(s);
    }
};

int symbolMarkerCount(TrendPlot &plot)
{
    int n = 0;
    const QwtPlotItemList items = plot.plot()->itemList(QwtPlotItem::Rtti_PlotMarker);
    for (QwtPlotItem *item : items) {
        if (static_cast<QwtPlotMarker *>(item)->symbol())
            ++n;
    }
    return n;
}

QStringList markerLabels(TrendPlot &plot)
{
    QStringList out;
    const QwtPlotItemList items = plot.plot()->itemList(QwtPlotItem::Rtti_PlotMarker);
    for (QwtPlotItem *item : items) {
        auto *m = static_cast<QwtPlotMarker *>(item);
        if (m->symbol())
            out << m->label().text();
    }
    return out;
}

QwtPlotCurve *findCurve(TrendPlot &plot, const QString &title)
{
    const QwtPlotItemList items = plot.plot()->itemList(QwtPlotItem::Rtti_PlotCurve);
    for (QwtPlotItem *item : items) {
        if (item->title().text() == title)
            return static_cast<QwtPlotCurve *>(item);
    }
    return nullptr;
}

QwtPlotItemList guideItems(TrendPlot &plot)
{
    return plot.plot()->itemList(QwtPlotItem::Rtti_PlotUserItem + 1);
}

QStringList checkTexts(QWidget &panel)
{
    QStringList out;
    auto *list = child<QListWidget>(panel, "checksList");
    for (int i = 0; i < list->count(); ++i)
        out << list->item(i)->text();
    return out;
}

bool anyContains(const QStringList &list, const QString &part)
{
    for (const QString &s : list) {
        if (s.contains(part))
            return true;
    }
    return false;
}

QString cell(QTableWidget *t, int row, int col)
{
    return t->item(row, col) ? t->item(row, col)->text() : QString();
}

int rowOf(QTableWidget *t, const QString &label)
{
    for (int r = 0; r < t->rowCount(); ++r) {
        if (cell(t, r, 0) == label)
            return r;
    }
    return -1;
}

void selectData(QComboBox *combo, TagId id)
{
    const int idx = combo->findData(id);
    QVERIFY2(idx >= 0, "tag not in combo");
    combo->setCurrentIndex(idx);
}

} // namespace

class TstAnalysisPanel : public QObject
{
    Q_OBJECT
private slots:
    void constructs();
    void freshPanelShowsSmithDefaults();
    void deadTimeFromFirstMoveCheck();
    void pvCoSelection();
    void staleTagsMeanNone();
    void methodCombo();
    void resultsTable();
    void percentRowsWithRanges();
    void checksList();
    void tuningRules();
    void tuningMinutesLambda();
    void tuningNegativeGainAndEmpty();
    void tooltipsResults();
    void tooltipsTuningAndSetpoints();
    void findStep();
    void findStepNoStep();
    void findStepNotSettledCheck();
    void noDeltaCoWording();
    void hintLine();
    void overlays();
    void overlaysRemovedWithPlot();
    void plotDestroyedFirst();
    void detailedLabels();
    void guideLinesAndAxis();
    void readoutText();
    void settingsChangedOnUserEditsOnly();
    void settingsRoundTrip();
    void addRemovePercent();
    void loadedPercentsNormalised();
    void modelPercentRevert();
    void rangesEdit();
    void setpointTable();
    void copyResults();
    void collapsedGroup();
    void refreshRecompute();
    void evictionRecomputes();
    void manyRecomputes();
    void modelColorButton();
    void zeroPercentAtC1();
    void numberInputAcceptsComma();
    void bitTagsAreNotOffered();
    void modeSwitch();
    void modeSwitchOverlays();
    void spCombo();
    void controllerGroup();
    void tuningInChosenForm();
    void tuningFormTooltipsAndNote();
    void tangentMethod();
    void tangentNoisyCheck();
    void compareMethods();
    void compareNormalisedAndSelected();
    void coMovedByItselfCheck();
    void ultimateModeSwitch();
    void ultimateModeHintAndButtons();
    void integratingContext();
    void integratingModeButtonsAndHint();
    void reportApiOpenLoop();
    void stepTestButton();
    void stepTestSetsCursorsAndResults();
    void stepTestStopsOnModeChangeAndReset();
    void stepTestUsesTheCoRange();
};

void TstAnalysisPanel::constructs()
{
    AnalysisPanel panel;
    QVERIFY(panel.results().isEmpty());
    QVERIFY(!panel.settings().showModel); // off by default since v1.3.3
    QVERIFY(panel.readoutText().isEmpty());
    QVERIFY(!child<QPushButton>(panel, "copyResultsButton")->isEnabled());
    QVERIFY(!child<QPushButton>(panel, "exportButton")->isEnabled());
    QVERIFY(!child<QPushButton>(panel, "findStepButton")->isEnabled());
}

void TstAnalysisPanel::freshPanelShowsSmithDefaults()
{
    AnalysisPanel panel;
    QVERIFY(panel.settings().method == ModelMethod::Smith);
    QVERIFY(panel.settings().percents == (QList<double>{0.0, 28.3, 63.2}));
    auto *method = child<QComboBox>(panel, "methodCombo");
    QVERIFY(method->currentData().toInt() == static_cast<int>(ModelMethod::Smith));
    QCOMPARE(child<QDoubleSpinBox>(panel, "fromSpin")->value(), 28.3);
    QCOMPARE(child<QDoubleSpinBox>(panel, "toSpin")->value(), 63.2);
    auto *list = child<QListWidget>(panel, "percentList");
    QCOMPARE(list->count(), 3);
    QCOMPARE(list->item(0)->data(Qt::UserRole).toDouble(), 0.0);
    QCOMPARE(list->item(1)->data(Qt::UserRole).toDouble(), 28.3);
    QCOMPARE(list->item(2)->data(Qt::UserRole).toDouble(), 63.2);

    // setSettings with the defaults (File > New) shows the same.
    panel.setSettings(AnalysisSettings{});
    QCOMPARE(child<QDoubleSpinBox>(panel, "fromSpin")->value(), 28.3);
    QCOMPARE(child<QListWidget>(panel, "percentList")->count(), 3);
}

void TstAnalysisPanel::deadTimeFromFirstMoveCheck()
{
    const QString text = QStringLiteral(
        "L is taken at the first movement of the PV, so lags such as transmitter damping are "
        "counted in T and L is short. Ziegler-Nichols and Cohen-Coon then give a Kp that is too "
        "high: choose the Smith method, or IMC / lambda or SIMC.");
    Fx fx; // ZeroTo632, Ziegler-Nichols by default
    auto *method = child<QComboBox>(fx.panel, "methodCombo");
    auto *rule = child<QComboBox>(fx.panel, "ruleCombo");
    QVERIFY(fx.panel.settings().tuningRule == TuningRule::ZieglerNichols);
    QVERIFY(fx.panel.results().first().valid);
    QVERIFY2(checkTexts(fx.panel).contains(text), qPrintable(checkTexts(fx.panel).join('|')));

    // Switching to Smith removes it, back to 0 % / 63.2 % restores it.
    method->setCurrentIndex(method->findData(static_cast<int>(ModelMethod::Smith)));
    QVERIFY(!checkTexts(fx.panel).contains(text));
    method->setCurrentIndex(method->findData(static_cast<int>(ModelMethod::ZeroTo632)));
    QVERIFY(checkTexts(fx.panel).contains(text));

    // Cohen-Coon keeps it; IMC / lambda and SIMC remove it.
    rule->setCurrentIndex(rule->findData(static_cast<int>(TuningRule::CohenCoon)));
    QVERIFY(checkTexts(fx.panel).contains(text));
    rule->setCurrentIndex(rule->findData(static_cast<int>(TuningRule::ImcLambda)));
    QVERIFY(!checkTexts(fx.panel).contains(text));
    rule->setCurrentIndex(rule->findData(static_cast<int>(TuningRule::Simc)));
    QVERIFY(!checkTexts(fx.panel).contains(text));
    rule->setCurrentIndex(rule->findData(static_cast<int>(TuningRule::ZieglerNichols)));
    QVERIFY(checkTexts(fx.panel).contains(text));
}

void TstAnalysisPanel::pvCoSelection()
{
    Fx fx(false);
    auto *pv = child<QComboBox>(fx.panel, "pvCombo");
    auto *co = child<QComboBox>(fx.panel, "coCombo");
    auto *tags = child<QListWidget>(fx.panel, "setpointTagList");
    auto *spin = child<QDoubleSpinBox>(fx.panel, "deltaCoSpin");
    QCOMPARE(pv->count(), 4);
    QCOMPARE(pv->itemText(0), QStringLiteral("Choose..."));
    QCOMPARE(pv->itemText(2), QStringLiteral("PV [degC]"));
    QCOMPARE(pv->itemText(3), QStringLiteral("Other"));
    QCOMPARE(co->count(), 4);
    QCOMPARE(co->itemText(0), QStringLiteral(u"Typed ΔCO"));
    QVERIFY(spin->isEnabled());

    QSignalSpy changed(&fx.panel, &AnalysisPanel::settingsChanged);
    selectData(pv, kPv);
    QCOMPARE(changed.count(), 1);
    QCOMPARE(fx.panel.settings().pvTagId, kPv);
    QVERIFY(fx.panel.settings().setpointTagIds.contains(kPv));
    QCOMPARE(co->count(), 3); // the PV is not offered as CO
    QCOMPARE(co->findData(kPv), -1);
    // The list shows every plotted tag, the PV checked.
    QCOMPARE(tags->count(), 3);
    for (int i = 0; i < tags->count(); ++i) {
        const bool isPv = tags->item(i)->data(Qt::UserRole).toUInt() == kPv;
        QVERIFY((tags->item(i)->checkState() == Qt::Checked) == isPv);
    }

    selectData(co, kCo);
    QCOMPARE(changed.count(), 2);
    QCOMPARE(fx.panel.settings().deltaCoTagId, kCo);
    QVERIFY(!spin->isEnabled());

    // Choosing the CO tag as PV clears the CO.
    selectData(pv, kCo);
    QCOMPARE(fx.panel.settings().pvTagId, kCo);
    QCOMPARE(fx.panel.settings().deltaCoTagId, TagId(0));
    QCOMPARE(co->currentIndex(), 0);
    QVERIFY(spin->isEnabled());
    QVERIFY(fx.panel.settings().setpointTagIds.contains(kPv));
    QVERIFY(fx.panel.settings().setpointTagIds.contains(kCo));

    // The list mirrors setpointTagIds in both directions.
    pv->setCurrentIndex(0);
    QCOMPARE(fx.panel.settings().pvTagId, TagId(0));
    for (int i = 0; i < tags->count(); ++i) {
        if (tags->item(i)->data(Qt::UserRole).toUInt() == kOther)
            tags->item(i)->setCheckState(Qt::Checked);
    }
    QVERIFY(fx.panel.settings().setpointTagIds.contains(kOther));
    for (int i = 0; i < tags->count(); ++i) {
        if (tags->item(i)->data(Qt::UserRole).toUInt() == kOther)
            tags->item(i)->setCheckState(Qt::Unchecked);
    }
    QVERIFY(!fx.panel.settings().setpointTagIds.contains(kOther));
}

void TstAnalysisPanel::staleTagsMeanNone()
{
    Fx fx(false);
    AnalysisSettings s;
    s.pvTagId = 99; // not in the project
    s.deltaCoTagId = 98;
    s.setpointTagIds = {kPv, 97};
    fx.panel.setSettings(s);
    QCOMPARE(fx.panel.settings().pvTagId, TagId(0));
    QCOMPARE(fx.panel.settings().deltaCoTagId, TagId(0));
    QVERIFY(fx.panel.settings().setpointTagIds.contains(97)); // unknown ids are kept

    fx.apply([](AnalysisSettings &a) {
        a.pvTagId = kPv;
        a.deltaCoTagId = kCo;
    });
    QList<Tag> tags = standardTags();
    tags.removeAt(0); // drop CO
    fx.panel.setTags(tags);
    QCOMPARE(fx.panel.settings().deltaCoTagId, TagId(0));
    QCOMPARE(fx.panel.settings().pvTagId, kPv);
    QCOMPARE(child<QComboBox>(fx.panel, "coCombo")->currentIndex(), 0);
    tags.removeAt(0); // drop PV
    fx.panel.setTags(tags);
    QCOMPARE(fx.panel.settings().pvTagId, TagId(0));
    QCOMPARE(child<QComboBox>(fx.panel, "pvCombo")->currentIndex(), 0);
}

void TstAnalysisPanel::methodCombo()
{
    Fx fx;
    auto *method = child<QComboBox>(fx.panel, "methodCombo");
    auto *from = child<QDoubleSpinBox>(fx.panel, "fromSpin");
    auto *to = child<QDoubleSpinBox>(fx.panel, "toSpin");
    QCOMPARE(method->count(), 5);
    QCOMPARE(method->itemText(1), toString(ModelMethod::Smith));
    QVERIFY(!from->isEnabled());
    QVERIFY(!to->isEnabled());

    QSignalSpy changed(&fx.panel, &AnalysisPanel::settingsChanged);
    method->setCurrentIndex(1);
    QCOMPARE(changed.count(), 1);
    QVERIFY(fx.panel.settings().method == ModelMethod::Smith);
    QCOMPARE(from->value(), 28.3);
    QCOMPARE(to->value(), 63.2);
    QVERIFY(!from->isEnabled());
    const StepResult smith = fx.panel.results().at(0);
    QVERIFY(smith.timeConstant && smith.deadTime);
    QVERIFY(std::abs(*smith.timeConstant - 4.0) < 0.3);
    QVERIFY(std::abs(*smith.deadTime - 1.5) < 0.3);

    method->setCurrentIndex(2);
    QVERIFY(fx.panel.settings().method == ModelMethod::Sundaresan);
    QCOMPARE(from->value(), 35.3);
    QCOMPARE(to->value(), 85.3);
    QVERIFY(std::abs(*fx.panel.results().at(0).timeConstant - 4.0) < 0.4);

    method->setCurrentIndex(4);
    QVERIFY(from->isEnabled());
    QVERIFY(to->isEnabled());
    QVERIFY(fx.panel.settings().method == ModelMethod::Custom);
    from->setValue(10.0);
    QCOMPARE(fx.panel.settings().modelPercentA, 10.0);
    to->setValue(80.0);
    QCOMPARE(fx.panel.settings().modelPercentB, 80.0);
    const StepResult custom = fx.panel.results().at(0);
    QVERIFY(custom.timeConstant);
    QVERIFY(std::abs(*custom.timeConstant - 4.0) < 0.4);
}

void TstAnalysisPanel::resultsTable()
{
    Fx fx;
    QTableWidget *t = table(fx.panel, "resultsTable");
    QVERIFY(t);
    QCOMPARE(t->columnCount(), 2);
    QCOMPARE(t->horizontalHeaderItem(0)->text(), QStringLiteral("Quantity"));
    QCOMPARE(t->horizontalHeaderItem(1)->text(), QStringLiteral("Value"));
    QVERIFY(!t->verticalHeader()->isVisible());
    const QStringList labels = {QStringLiteral("y0"),   QStringLiteral("y100"),
                                QStringLiteral(u"ΔPV"), QStringLiteral(u"ΔCO"),
                                QStringLiteral("K"),    QStringLiteral("L"),
                                QStringLiteral("T"),    QStringLiteral("L/T"),
                                QStringLiteral("Fit error")};
    QCOMPARE(t->rowCount(), int(labels.size()));
    for (int i = 0; i < labels.size(); ++i)
        QCOMPARE(cell(t, i, 0), labels.at(i));

    const StepResult r = fx.panel.results().at(0);
    QVERIFY(r.valid && r.gain && r.deadTime && r.timeConstant && r.deltaCo);
    QCOMPARE(cell(t, 0, 1), g4(r.y0) + QStringLiteral(" degC"));
    QCOMPARE(cell(t, 1, 1), g4(r.y100) + QStringLiteral(" degC"));
    QCOMPARE(cell(t, 2, 1), g4(r.deltaPv) + QStringLiteral(" degC"));
    QCOMPARE(cell(t, 3, 1), g4(*r.deltaCo) + QStringLiteral(" %"));
    QCOMPARE(cell(t, 4, 1), g4(*r.gain) + QStringLiteral(" degC/%"));
    QCOMPARE(cell(t, 5, 1), g4(*r.deadTime) + QStringLiteral(" s"));
    QCOMPARE(cell(t, 6, 1), g4(*r.timeConstant) + QStringLiteral(" s"));
    QCOMPARE(cell(t, 7, 1), g4(*r.deadTime / *r.timeConstant));
    const QString fit = cell(t, 8, 1);
    QVERIFY2(QRegularExpression(QStringLiteral(u"^[0-9.e+-]+ degC \\([0-9.e+-]+ %\\) — Good$"))
                 .match(fit).hasMatch(),
             qPrintable(fit));

    // Typed dCO: no unit; no dCO at all: K and dCO missing.
    fx.apply([](AnalysisSettings &a) {
        a.deltaCoTagId = 0;
        a.manualDeltaCo = 10.0;
    });
    QCOMPARE(cell(t, 3, 1), QStringLiteral("10"));
    QCOMPARE(cell(t, 4, 1), g4(*fx.panel.results().at(0).gain));
    fx.apply([](AnalysisSettings &a) { a.manualDeltaCo = 0.0; });
    QCOMPARE(cell(t, 3, 1), QStringLiteral(u"—"));
    QCOMPARE(cell(t, 4, 1), QStringLiteral(u"—"));
    QVERIFY(cell(t, 5, 1) != QStringLiteral(u"—"));

    // No valid result: dashes.
    fx.plot.cursors()->clear();
    QCOMPARE(cell(t, 0, 1), QStringLiteral(u"—"));
    QCOMPARE(cell(t, 8, 1), QStringLiteral(u"—"));
    QVERIFY(fx.panel.results().isEmpty());
}

void TstAnalysisPanel::percentRowsWithRanges()
{
    Fx fx;
    QTableWidget *t = table(fx.panel, "resultsTable");
    QTableWidget *tt = table(fx.panel, "tuningTable");
    QCOMPARE(rowOf(t, QStringLiteral("K (%/%)")), -1);
    QCOMPARE(tt->columnCount(), 3);

    auto *pvMin = child<QLineEdit>(fx.panel, "pvMinEdit");
    auto *pvMax = child<QLineEdit>(fx.panel, "pvMaxEdit");
    QVERIFY(pvMin && pvMax);
    QTest::keyClicks(pvMin, QStringLiteral("72,3")); // typed: the validator lets the comma in
    QCOMPARE(pvMin->text(), QStringLiteral("72,3"));
    pvMin->clear();
    pvMin->setText(QStringLiteral("0"));
    QCOMPARE(rowOf(t, QStringLiteral("K (%/%)")), -1); // only one value
    pvMax->setText(QStringLiteral("200"));
    const int row = rowOf(t, QStringLiteral("K (%/%)"));
    QVERIFY(row >= 0);
    const StepResult r = fx.panel.results().at(0);
    QCOMPARE(cell(t, row, 1), g4(*r.gain * 100.0 / 200.0) + QStringLiteral(" %/%"));
    QCOMPARE(tt->columnCount(), 4);
    QCOMPARE(tt->horizontalHeaderItem(1)->text(), QStringLiteral("Kp (%/%)"));
    const double kp = *tune(*r.gain, *r.deadTime, *r.timeConstant, TuningRule::ZieglerNichols).at(0).kp;
    QCOMPARE(cell(tt, 0, 1), g4(kp * 200.0 / 100.0));
}

void TstAnalysisPanel::checksList()
{
    // Everything fine: no checks, list hidden.
    {
        Fx fx;
        // Smith: with 0 % / 63.2 % and Ziegler-Nichols the first-movement check is shown.
        fx.apply([](AnalysisSettings &a) { a.method = ModelMethod::Smith; });
        fx.panel.show();
        auto *list = child<QListWidget>(fx.panel, "checksList");
        QVERIFY2(list->count() == 0, qPrintable(checkTexts(fx.panel).join('|')));
        QVERIFY(!list->isVisible());
    }
    // No dCO: K can't be computed.
    {
        Fx fx;
        fx.apply([](AnalysisSettings &a) {
            a.deltaCoTagId = 0;
            a.manualDeltaCo = 0.0;
        });
        QVERIFY(anyContains(checkTexts(fx.panel),
                            QStringLiteral(u"K can't be computed: choose the controller output (CO) "
                                           u"or type ΔCO in step 1.")));
        QVERIFY(!child<QListWidget>(fx.panel, "checksList")->isHidden());
    }
    // C2 too early: the PV is still moving.
    {
        Fx fx;
        fx.setCursors(9.0, 15.0);
        QVERIFY(anyContains(checkTexts(fx.panel),
                            QStringLiteral("The PV is still moving at C2: move C2 later.")));
    }
    // PV reacts before the CO step: negative dead time.
    {
        Fx fx(true, standardTags(), 20.0);
        fx.setCursors(5.0, 40.0);
        const StepResult r = fx.panel.results().at(0);
        QVERIFY(r.deadTime && *r.deadTime < 0.0);
        QVERIFY(anyContains(checkTexts(fx.panel),
                            QStringLiteral("L is negative: C1 is after the start of the response. "
                                           "Move C1 before the step.")));
    }
    // The model points are not reached (C2 just after the start of the response).
    {
        Fx fx;
        fx.apply([](AnalysisSettings &a) { a.method = ModelMethod::Sundaresan; });
        fx.setCursors(9.0, 12.0);
        const StepResult r = fx.panel.results().at(0);
        if (!r.deadTime) {
            QVERIFY(anyContains(checkTexts(fx.panel),
                                QStringLiteral("L and T can't be computed: the PV does not reach both "
                                               "model points (35.3 % and 85.3 %) between the cursors.")));
        }
    }
    // Invalid result: no checks, the error is the hint.
    {
        Fx fx;
        fx.setCursors(9.0, 9.0);
        QCOMPARE(child<QListWidget>(fx.panel, "checksList")->count(), 0);
    }
}

void TstAnalysisPanel::tuningRules()
{
    Fx fx;
    auto *rule = child<QComboBox>(fx.panel, "ruleCombo");
    QTableWidget *t = table(fx.panel, "tuningTable");
    QCOMPARE(rule->count(), 4);
    const StepResult r = fx.panel.results().at(0);
    const double K = *r.gain;
    const double L = *r.deadTime;
    const double T = *r.timeConstant;

    const TuningRule rules[] = {TuningRule::ZieglerNichols, TuningRule::CohenCoon,
                                TuningRule::ImcLambda, TuningRule::Simc};
    for (int i = 0; i < 4; ++i) {
        rule->setCurrentIndex(i);
        QVERIFY(fx.panel.settings().tuningRule == rules[i]);
        QCOMPARE(rule->itemText(i), toString(rules[i]));
        const QList<TuningRow> expected = tune(K, L, T, rules[i], 0.0);
        QCOMPARE(t->rowCount(), 3);
        QCOMPARE(t->verticalHeaderItem(0)->text(), QStringLiteral("P"));
        QCOMPARE(t->verticalHeaderItem(1)->text(), QStringLiteral("PI"));
        QCOMPARE(t->verticalHeaderItem(2)->text(), QStringLiteral("PID"));
        for (int row = 0; row < 3; ++row) {
            const TuningRow &e = expected.at(row);
            if (!e.available) {
                QCOMPARE(cell(t, row, 0), QStringLiteral("not defined"));
                QCOMPARE(t->columnSpan(row, 0), t->columnCount());
                continue;
            }
            QCOMPARE(cell(t, row, 0), g4(*e.kp));
            QCOMPARE(cell(t, row, 1), e.ti ? g4(*e.ti) : QStringLiteral(u"—"));
            QCOMPARE(cell(t, row, 2), e.td ? g4(*e.td) : QStringLiteral(u"—"));
        }
    }
    // The "not defined" rows of IMC / lambda (P) and SIMC (PID).
    rule->setCurrentIndex(2);
    QCOMPARE(cell(t, 0, 0), QStringLiteral("not defined"));
    QVERIFY(!t->item(0, 0)->toolTip().isEmpty());
    rule->setCurrentIndex(3);
    QCOMPARE(cell(t, 2, 0), QStringLiteral("not defined"));
    QVERIFY(cell(t, 1, 0) != QStringLiteral("not defined"));
}

void TstAnalysisPanel::tuningMinutesLambda()
{
    Fx fx;
    auto *rule = child<QComboBox>(fx.panel, "ruleCombo");
    auto *lambda = child<QDoubleSpinBox>(fx.panel, "lambdaSpin");
    auto *minutes = child<QCheckBox>(fx.panel, "minutesCheck");
    auto *note = child<QLabel>(fx.panel, "tuningNote");
    QTableWidget *t = table(fx.panel, "tuningTable");
    const StepResult r = fx.panel.results().at(0);
    const double K = *r.gain;
    const double L = *r.deadTime;
    const double T = *r.timeConstant;

    // lambda is only used by IMC / lambda and SIMC; 0 shows "Auto (= L)".
    QVERIFY(!lambda->isEnabled());
    QCOMPARE(lambda->specialValueText(), QStringLiteral("Auto (= L)"));
    rule->setCurrentIndex(2);
    QVERIFY(lambda->isEnabled());
    rule->setCurrentIndex(3);
    QVERIFY(lambda->isEnabled());
    rule->setCurrentIndex(0);
    QVERIFY(!lambda->isEnabled());

    // Seconds / minutes.
    QCOMPARE(t->horizontalHeaderItem(1)->text(), QStringLiteral("Ti (s)"));
    QVERIFY(note->text().startsWith(
        QStringLiteral(u"Ideal (ISA) form: u = Kp (e + 1/Ti ∫e dt + Td de/dt). Ti and Td in s.")));
    const double ti = *tune(K, L, T, TuningRule::ZieglerNichols).at(1).ti;
    QCOMPARE(cell(t, 1, 1), g4(ti));
    QSignalSpy changed(&fx.panel, &AnalysisPanel::settingsChanged);
    minutes->setChecked(true);
    QCOMPARE(changed.count(), 1);
    QVERIFY(fx.panel.settings().timeInMinutes);
    QCOMPARE(cell(t, 1, 1), g4(ti / 60.0));
    QCOMPARE(t->horizontalHeaderItem(1)->text(), QStringLiteral("Ti (min)"));
    QVERIFY(note->text().endsWith(QStringLiteral("Ti and Td in min.")));
    QVERIFY(t->item(1, 1)->toolTip().contains(QStringLiteral("min")));

    // lambda Auto (= L) and an explicit lambda.
    rule->setCurrentIndex(2);
    QCOMPARE(cell(t, 1, 0), g4(*tune(K, L, T, TuningRule::ImcLambda, 0.0).at(1).kp));
    QVERIFY(t->item(1, 0)->toolTip().contains(QStringLiteral("(Auto)")));
    lambda->setValue(2.0);
    QCOMPARE(fx.panel.settings().lambdaS, 2.0);
    QCOMPARE(cell(t, 1, 0), g4(*tune(K, L, T, TuningRule::ImcLambda, 2.0).at(1).kp));
    QCOMPARE(cell(t, 1, 0), g4(T / (K * (2.0 + L))));
    lambda->setValue(0.0);
    QCOMPARE(cell(t, 1, 0), g4(T / (K * (L + L))));
}

void TstAnalysisPanel::tuningNegativeGainAndEmpty()
{
    // Negative K: negative Kp and the direct-acting note.
    {
        Fx fx;
        fx.apply([](AnalysisSettings &a) {
            a.deltaCoTagId = 0;
            a.manualDeltaCo = -10.0;
        });
        const StepResult r = fx.panel.results().at(0);
        QVERIFY(r.gain && *r.gain < 0.0);
        QTableWidget *t = table(fx.panel, "tuningTable");
        QCOMPARE(t->rowCount(), 3);
        QVERIFY(cell(t, 0, 0).startsWith(u'-'));
        auto *note = child<QLabel>(fx.panel, "tuningNote");
        QVERIFY(note->text().contains(
            QStringLiteral("K is negative: the controller must be direct acting (Kp is shown negative).")));
    }
    // L <= 0 or no K / L / T: no rows.
    {
        Fx fx(true, standardTags(), 20.0);
        fx.setCursors(5.0, 40.0);
        QVERIFY(*fx.panel.results().at(0).deadTime < 0.0);
        QCOMPARE(table(fx.panel, "tuningTable")->rowCount(), 0);
    }
    {
        Fx fx;
        fx.apply([](AnalysisSettings &a) {
            a.deltaCoTagId = 0;
            a.manualDeltaCo = 0.0;
        });
        QCOMPARE(table(fx.panel, "tuningTable")->rowCount(), 0);
        QVERIFY(!child<QLabel>(fx.panel, "tuningNote")->text().contains(QStringLiteral("negative")));
    }
}

void TstAnalysisPanel::tooltipsResults()
{
    Fx fx;
    QTableWidget *t = table(fx.panel, "resultsTable");
    const StepResult r = fx.panel.results().at(0);
    const QString dPv = g4(r.deltaPv);
    const QString dCo = g4(*r.deltaCo);
    const QString k = g4(*r.gain);

    const QString kTip = t->item(rowOf(t, QStringLiteral("K")), 1)->toolTip();
    QVERIFY2(kTip.contains(QStringLiteral(u"K, process gain")), qPrintable(kTip));
    QVERIFY(kTip.contains(QStringLiteral(u"K = ΔPV / ΔCO")));
    QVERIFY2(kTip.contains(QStringLiteral("K = %1 / %2 = %3 degC/%").arg(dPv, dCo, k)), qPrintable(kTip));
    // The label cell has the same tooltip.
    QCOMPARE(t->item(rowOf(t, QStringLiteral("K")), 0)->toolTip(), kTip);

    const QString dPvTip = t->item(2, 1)->toolTip();
    QVERIFY(dPvTip.contains(QStringLiteral(u"ΔPV = y100 - y0")));
    QVERIFY(dPvTip.contains(QStringLiteral(u"ΔPV = %1 - %2 = %3 degC").arg(g4(r.y100), g4(r.y0), dPv)));

    const QString y0Tip = t->item(0, 1)->toolTip();
    QVERIFY(y0Tip.contains(QStringLiteral("y0 = PV(C1)")));
    QVERIFY(y0Tip.contains(QStringLiteral("9.000 s")));
    const QString dCoTip = t->item(3, 1)->toolTip();
    QVERIFY(dCoTip.contains(QStringLiteral(u"ΔCO = CO(C2) - CO(C1)")));
    QVERIFY(dCoTip.contains(QStringLiteral(u"ΔCO = 30 - 20 = 10 %")));

    // L and T with the 0 % / 63.2 % method.
    const double L = *r.deadTime;
    const double T = *r.timeConstant;
    const QString tTip = t->item(rowOf(t, QStringLiteral("T")), 1)->toolTip();
    QVERIFY2(tTip.contains(QStringLiteral("T = t63.2 - t0")), qPrintable(tTip));
    QVERIFY(tTip.contains(QStringLiteral("= %1 s").arg(g4(T))));
    QVERIFY(tTip.contains(QStringLiteral("measured from the step time")));
    const QString lTip = t->item(rowOf(t, QStringLiteral("L")), 1)->toolTip();
    QVERIFY(lTip.contains(QStringLiteral("L = t0")));
    QVERIFY(lTip.contains(QStringLiteral("L = %1 s").arg(g4(L))));

    // Smith: the textbook formula with the crossing times.
    child<QComboBox>(fx.panel, "methodCombo")->setCurrentIndex(1);
    const StepResult s = fx.panel.results().at(0);
    const double Ts = *s.timeConstant;
    const double Ls = *s.deadTime;
    const double ta = Ls - Ts * std::log(1.0 - 0.283);
    const double tb = ta + Ts * (std::log(1.0 - 0.283) - std::log(1.0 - 0.632));
    const QString sT = t->item(rowOf(t, QStringLiteral("T")), 1)->toolTip();
    QVERIFY2(sT.contains(QStringLiteral("T = 1.5 (t63.2 - t28.3)")), qPrintable(sT));
    // Rounded textbook constants: "≈", like Sundaresan.
    QVERIFY2(sT.contains(QStringLiteral(u"T = 1.5 (%1 - %2) ≈ %3 s").arg(g4(tb), g4(ta), g4(Ts))),
             qPrintable(sT));
    const QString sL = t->item(rowOf(t, QStringLiteral("L")), 1)->toolTip();
    QVERIFY2(sL.contains(QStringLiteral("L = t63.2 - T")), qPrintable(sL));
    QVERIFY2(sL.contains(QStringLiteral(u"L = %1 - %2 ≈ %3 s").arg(g4(tb), g4(Ts), g4(Ls))),
             qPrintable(sL));

    // Custom: the generic two-point formula.
    child<QComboBox>(fx.panel, "methodCombo")->setCurrentIndex(4);
    const QString cT = t->item(rowOf(t, QStringLiteral("T")), 1)->toolTip();
    QVERIFY(cT.contains(QStringLiteral("(ln(1 - a) - ln(1 - b))")));
    QVERIFY(t->item(rowOf(t, QStringLiteral("L")), 1)->toolTip().contains(QStringLiteral("T ln(1 - a)")));

    // L/T and the fit.
    const QString ltTip = t->item(rowOf(t, QStringLiteral("L/T")), 1)->toolTip();
    QVERIFY(ltTip.contains(QStringLiteral("below 0.3 easy, above 1 dead-time dominated")));
    const QString fitTip = t->item(rowOf(t, QStringLiteral("Fit error")), 1)->toolTip();
    QVERIFY(fitTip.contains(QStringLiteral("Under 3 % is Good")));
    QVERIFY(fitTip.contains(g4(*fx.panel.results().at(0).fitRms)));

    // User text is escaped.
    QList<Tag> tags = standardTags();
    tags[1].unit = QStringLiteral("<b>&");
    fx.plot.setTags(tags);
    fx.panel.setTags(tags);
    const QString esc = t->item(0, 1)->toolTip();
    QVERIFY2(esc.contains(QStringLiteral("&lt;b&gt;&amp;")), qPrintable(esc));
    QVERIFY(!esc.contains(QStringLiteral("<b>&")));
}

void TstAnalysisPanel::tooltipsTuningAndSetpoints()
{
    Fx fx;
    QTableWidget *t = table(fx.panel, "tuningTable");
    const StepResult r = fx.panel.results().at(0);
    const double K = *r.gain;
    const double L = *r.deadTime;
    const double T = *r.timeConstant;
    const TuningRow pid = tune(K, L, T, TuningRule::ZieglerNichols).at(2);

    const QString kpTip = t->item(2, 0)->toolTip();
    QVERIFY2(kpTip.contains(QStringLiteral(u"Kp = 1.2 × T / (K × L)")), qPrintable(kpTip));
    QVERIFY2(kpTip.contains(QStringLiteral(u"Kp = 1.2 × %1 / (%2 × %3) = %4 %/degC")
                                .arg(g4(T), g4(K), g4(L), g4(*pid.kp))),
             qPrintable(kpTip));
    const QString tiTip = t->item(2, 1)->toolTip();
    QVERIFY(tiTip.contains(QStringLiteral(u"Ti = 2 × L")));
    QVERIFY(tiTip.contains(QStringLiteral(u"Ti = 2 × %1 = %2 s").arg(g4(L), g4(*pid.ti))));
    QVERIFY(t->item(2, 2)->toolTip().contains(QStringLiteral(u"Td = 0.5 × L")));

    child<QComboBox>(fx.panel, "ruleCombo")->setCurrentIndex(1); // Cohen-Coon uses r = L / T
    const QString cc = t->item(1, 1)->toolTip();
    QVERIFY(cc.contains(QStringLiteral("r = L / T")));
    QVERIFY(cc.contains(QStringLiteral("r = L / T = %1 / %2 = %3").arg(g4(L), g4(T), g4(L / T))));

    // Kp (%/%)
    child<QComboBox>(fx.panel, "ruleCombo")->setCurrentIndex(0);
    fx.apply([](AnalysisSettings &a) {
        a.pvRangeMin = 0.0;
        a.pvRangeMax = 200.0;
    });
    QCOMPARE(t->columnCount(), 4);
    const QString pct = t->item(0, 1)->toolTip();
    QVERIFY(pct.contains(QStringLiteral(u"Kp (%/%) = Kp × PV span / CO span")));
    const double kp = *tune(K, L, T, TuningRule::ZieglerNichols).at(0).kp;
    QCOMPARE(cell(t, 0, 1), g4(kp * 200.0 / 100.0));

    // Setpoint table cells.
    QTableWidget *sp = table(fx.panel, "setpointTable");
    QVERIFY(sp->rowCount() >= 2);
    const QString target = sp->item(1, 2)->toolTip();
    QVERIFY(target.contains(QStringLiteral("target = y0 + p (y100 - y0)")));
    QVERIFY(target.contains(g4(r.setpoints.at(1).target)));
    const QString time = sp->item(1, 4)->toolTip();
    QVERIFY(time.contains(QStringLiteral("time at which the PV reaches y0 + p (y100 - y0)")));
    QVERIFY(time.contains(g4(r.setpoints.at(1).target)));
}

void TstAnalysisPanel::findStep()
{
    Fx fx(false);
    auto *button = child<QPushButton>(fx.panel, "findStepButton");
    auto *hint = child<QLabel>(fx.panel, "hintLabel");
    QVERIFY(!button->isEnabled());
    QVERIFY(button->toolTip().contains(QStringLiteral("process value")));
    fx.apply([](AnalysisSettings &a) { a.pvTagId = kPv; });
    QVERIFY(!button->isEnabled());
    QVERIFY(button->toolTip().contains(QStringLiteral("controller output")));
    fx.apply([](AnalysisSettings &a) { a.deltaCoTagId = kCo; });
    QVERIFY(button->isEnabled());
    QVERIFY(!fx.plot.cursors()->hasC1());
    QVERIFY(hint->text().startsWith(QStringLiteral("Place C1 just before the step")));

    QSignalSpy results(&fx.panel, &AnalysisPanel::resultsChanged);
    button->click();
    QVERIFY(fx.plot.cursors()->hasC1() && fx.plot.cursors()->hasC2());
    QCOMPARE(results.count(), 1); // recomputed once
    const double c1 = fx.plot.cursors()->c1();
    const double c2 = fx.plot.cursors()->c2();
    QVERIFY2(c1 > 1.0 && c1 < 10.0, qPrintable(QString::number(c1)));
    QVERIFY2(c2 > 15.0, qPrintable(QString::number(c2)));
    QCOMPARE(fx.panel.results().size(), 1);
    QVERIFY(fx.panel.results().at(0).valid);
    QVERIFY(hint->text().isEmpty());
    QVERIFY(child<QLabel>(fx.panel, "cursorLabel")->text().startsWith(QStringLiteral("C1 = ")));
}

void TstAnalysisPanel::findStepNoStep()
{
    Recorder rec;
    for (int i = 0; i <= 300; ++i) {
        SampleBatch b;
        b.t = i * 0.1;
        b.samples = {good(kCo, 20.0), good(kPv, 50.0 + 0.001 * i), good(kOther, 1.0)};
        rec.append(b);
    }
    TrendPlot plot;
    plot.setRecorder(&rec);
    plot.setTags(standardTags());
    AnalysisPanel panel;
    panel.setRecorder(&rec);
    panel.setPlot(&plot);
    panel.setTags(standardTags());
    AnalysisSettings s;
    s.pvTagId = kPv;
    s.deltaCoTagId = kCo;
    panel.setSettings(s);
    auto *button = child<QPushButton>(panel, "findStepButton");
    QVERIFY(button->isEnabled());
    button->click();
    QVERIFY(!plot.cursors()->hasC1());
    QCOMPARE(child<QLabel>(panel, "hintLabel")->text(),
             QStringLiteral("No step found in the controller output in the visible range."));
}

void TstAnalysisPanel::findStepNotSettledCheck()
{
    // CO step at 10 s; the PV follows a first-order response with a +-0.5 alternating ripple (5 %
    // of the 10 degC step, above the 2 % settling band), so findStep() never sees it settle, while
    // the least-squares slope at C2 stays tiny: checkStep() alone does not report NotSettled.
    Recorder rec;
    for (int i = 0; i <= 600; ++i) {
        const double t = i * 0.1;
        const double pv = (t < 11.5 ? 50.0 : 50.0 + 10.0 * (1.0 - std::exp(-(t - 11.5) / 4.0)))
                          + ((i % 2) ? 0.5 : -0.5);
        SampleBatch b;
        b.t = t;
        b.samples = {good(kCo, t >= 10.0 ? 30.0 : 20.0), good(kPv, pv), good(kOther, 1.0)};
        rec.append(b);
    }
    const auto window = mb::findStep(rec, kCo, kPv, 0.0, 60.0);
    QVERIFY(window.has_value());
    QVERIFY(!window->settled);

    TrendPlot plot;
    plot.setRecorder(&rec);
    plot.setTags(standardTags());
    AnalysisPanel panel;
    panel.setRecorder(&rec);
    panel.setPlot(&plot);
    panel.setTags(standardTags());
    AnalysisSettings s;
    s.pvTagId = kPv;
    s.setpointTagIds = {kPv};
    s.deltaCoTagId = kCo;
    panel.setSettings(s);
    const QString notSettled = QStringLiteral("The PV is still moving at C2: move C2 later.");

    child<QPushButton>(panel, "findStepButton")->click();
    QVERIFY(plot.cursors()->hasC1() && plot.cursors()->hasC2());
    QVERIFY(panel.results().first().valid);
    QVERIFY2(!checkStep(rec, panel.results().first()).contains(StepCheck::NotSettled),
             "the slope test must not fire for this test to mean anything");
    QVERIFY2(anyContains(checkTexts(panel), notSettled), qPrintable(checkTexts(panel).join('|')));
    QVERIFY(!child<QListWidget>(panel, "checksList")->isHidden());

    // A cursor moved by the user (not by Find step) drops the remembered verdict.
    plot.cursors()->setC2(plot.cursors()->c2() - 1.0);
    QVERIFY(!anyContains(checkTexts(panel), notSettled));

    // Find step again brings it back; changing the CO tag clears it.
    child<QPushButton>(panel, "findStepButton")->click();
    QVERIFY(anyContains(checkTexts(panel), notSettled));
    AnalysisSettings typed = panel.settings();
    typed.deltaCoTagId = 0;
    typed.manualDeltaCo = 10.0;
    panel.setSettings(typed);
    QVERIFY(!anyContains(checkTexts(panel), notSettled));
}

void TstAnalysisPanel::noDeltaCoWording()
{
    const QString tagText = QStringLiteral("The controller output (CO) does not change between the "
                                           "cursors: K can't be computed. Move the cursors around "
                                           "the step.");
    const QString typedText = QStringLiteral(u"K can't be computed: choose the controller output (CO) "
                                             u"or type ΔCO in step 1.");
    // CO tag chosen, but it is flat between the cursors (its step is at 20 s) while the PV moves.
    Fx fx(true, standardTags(), 20.0);
    fx.setCursors(9.0, 18.0);
    QVERIFY(fx.panel.results().at(0).valid);
    QVERIFY(!fx.panel.results().at(0).deltaCo.has_value());
    QStringList texts = checkTexts(fx.panel);
    QVERIFY2(anyContains(texts, tagText), qPrintable(texts.join('|')));
    QVERIFY(!anyContains(texts, typedText));

    // Typed ΔCO of 0: the "choose the CO or type" text.
    fx.apply([](AnalysisSettings &a) {
        a.deltaCoTagId = 0;
        a.manualDeltaCo = 0.0;
    });
    texts = checkTexts(fx.panel);
    QVERIFY2(anyContains(texts, typedText), qPrintable(texts.join('|')));
    QVERIFY(!anyContains(texts, tagText));
}

void TstAnalysisPanel::hintLine()
{
    Fx fx(false);
    auto *hint = child<QLabel>(fx.panel, "hintLabel");
    auto *label = child<QLabel>(fx.panel, "cursorLabel");
    QCOMPARE(hint->text(), QStringLiteral("Choose the process value (PV) in step 1."));
    QCOMPARE(label->text(), QStringLiteral(u"C1 = —, C2 = —"));
    fx.apply([](AnalysisSettings &a) { a.pvTagId = kPv; });
    QCOMPARE(hint->text(),
             QStringLiteral("Place C1 just before the step and C2 after the PV has settled, or click "
                            "Find step."));
    fx.plot.cursors()->setC1(10.0);
    QVERIFY(hint->text().startsWith(QStringLiteral("Place C1")));
    QCOMPARE(label->text(), QStringLiteral(u"C1 = 10.000 s, C2 = —"));
    fx.plot.cursors()->setC2(30.0);
    QCOMPARE(label->text(), QStringLiteral("C1 = 10.000 s, C2 = 30.000 s"));
    QVERIFY(hint->text().isEmpty());
    fx.plot.cursors()->setC2(10.0);
    QVERIFY(!fx.panel.results().at(0).valid);
    QCOMPARE(hint->text(), fx.panel.results().at(0).error);
    QVERIFY(!hint->text().isEmpty());
}

void TstAnalysisPanel::overlays()
{
    Fx fx;
    QCOMPARE(symbolMarkerCount(fx.plot), 2);
    QVERIFY(markerLabels(fx.plot).contains(QStringLiteral("63.2 %")));
    // Model curve for the PV only.
    QwtPlotCurve *model = findCurve(fx.plot, QStringLiteral("PV model"));
    QVERIFY(model);
    QVERIFY(!findCurve(fx.plot, QStringLiteral("Other model")));
    QVERIFY(!model->testItemAttribute(QwtPlotItem::Legend));
    QVERIFY(model->dataSize() >= 400);
    QCOMPARE(model->pen().style(), Qt::DashLine);
    QCOMPARE(model->pen().color(), QColor(QStringLiteral("#202020"))); // not the tag colour (v1.3.3)

    // Markers on a second tag only while it is checked.
    auto *tags = child<QListWidget>(fx.panel, "setpointTagList");
    QListWidgetItem *other = nullptr;
    for (int i = 0; i < tags->count(); ++i) {
        if (tags->item(i)->data(Qt::UserRole).toUInt() == kOther)
            other = tags->item(i);
    }
    QVERIFY(other);
    other->setCheckState(Qt::Checked);
    QCOMPARE(fx.panel.results().size(), 2);
    QCOMPARE(fx.panel.results().at(0).tagId, kPv);
    QCOMPARE(fx.panel.results().at(1).tagId, kOther);
    QCOMPARE(symbolMarkerCount(fx.plot), 4);
    QVERIFY(!findCurve(fx.plot, QStringLiteral("Other model")));
    QCOMPARE(table(fx.panel, "setpointTable")->rowCount(), 4);
    other->setCheckState(Qt::Unchecked);
    QCOMPARE(fx.panel.results().size(), 1);
    QCOMPARE(symbolMarkerCount(fx.plot), 2);
    QCOMPARE(table(fx.panel, "setpointTable")->rowCount(), 2);

    // A tag that is not plotted gets no markers (nor a list entry) even if listed.
    QList<Tag> tags2 = standardTags();
    tags2[2].plotted = false;
    fx.plot.setTags(tags2);
    fx.panel.setTags(tags2);
    fx.apply([](AnalysisSettings &a) { a.setpointTagIds = {kPv, kOther}; });
    QCOMPARE(tags->count(), 2); // CO and PV
    QCOMPARE(symbolMarkerCount(fx.plot), 2);

    // The PV is listed (it is chosen) but, not being plotted, it has no markers, no guide lines,
    // no model curve and no setpoint rows. It is still analysed (results, tuning).
    tags2[1].plotted = false;
    fx.plot.setTags(tags2);
    fx.panel.setTags(tags2);
    QCOMPARE(symbolMarkerCount(fx.plot), 0);
    QVERIFY(!findCurve(fx.plot, QStringLiteral("PV model")));
    QVERIFY(guideItems(fx.plot).isEmpty());
    QCOMPARE(table(fx.panel, "setpointTable")->rowCount(), 0);
    QCOMPARE(tags->count(), 2); // CO (plotted) and PV (chosen)
    QCOMPARE(fx.panel.results().size(), 1); // the PV only: "Other" is neither plotted nor analysed
    QVERIFY(fx.panel.results().at(0).valid && fx.panel.results().at(0).timeConstant);
    QVERIFY(table(fx.panel, "tuningTable")->rowCount() > 0);

    // Plotted again: everything returns.
    tags2[1].plotted = true;
    fx.plot.setTags(tags2);
    fx.panel.setTags(tags2);
    QCOMPARE(symbolMarkerCount(fx.plot), 2);
    QVERIFY(findCurve(fx.plot, QStringLiteral("PV model")));

    // Unchecking the PV removes its markers.
    fx.apply([](AnalysisSettings &a) { a.setpointTagIds = {}; });
    QCOMPARE(symbolMarkerCount(fx.plot), 0);

    // showModel off; no cursors.
    fx.apply([](AnalysisSettings &a) {
        a.setpointTagIds = {kPv};
        a.showModel = false;
    });
    QVERIFY(!findCurve(fx.plot, QStringLiteral("PV model")));
    QCOMPARE(symbolMarkerCount(fx.plot), 2);
    fx.plot.cursors()->clear();
    QCOMPARE(symbolMarkerCount(fx.plot), 0);
    QVERIFY(guideItems(fx.plot).isEmpty());
}

void TstAnalysisPanel::overlaysRemovedWithPlot()
{
    Fx fx;
    QVERIFY(symbolMarkerCount(fx.plot) > 0);
    QVERIFY(findCurve(fx.plot, QStringLiteral("PV model")));
    QCOMPARE(guideItems(fx.plot).size(), 1);
    fx.panel.setPlot(nullptr);
    QCOMPARE(symbolMarkerCount(fx.plot), 0);
    QVERIFY(!findCurve(fx.plot, QStringLiteral("PV model")));
    QVERIFY(guideItems(fx.plot).isEmpty());
    QVERIFY(fx.panel.results().isEmpty());
    QVERIFY(fx.panel.readoutText().isEmpty());

    // Not connected to the old plot's cursors any more.
    QSignalSpy results(&fx.panel, &AnalysisPanel::resultsChanged);
    fx.plot.cursors()->setC1(5.0);
    QCOMPARE(results.count(), 0);

    // Back on the plot: overlays return.
    fx.panel.setPlot(&fx.plot);
    QVERIFY(symbolMarkerCount(fx.plot) > 0);
    QVERIFY(findCurve(fx.plot, QStringLiteral("PV model")));
}

void TstAnalysisPanel::plotDestroyedFirst()
{
    Recorder rec;
    appendRows(rec, 0, 600);
    auto *plot = new TrendPlot;
    plot->setRecorder(&rec);
    plot->setTags(standardTags());
    AnalysisPanel panel;
    panel.setRecorder(&rec);
    panel.setPlot(plot);
    panel.setTags(standardTags());
    AnalysisSettings s;
    s.pvTagId = kPv;
    s.deltaCoTagId = kCo;
    s.setpointTagIds = {kPv};
    s.showModel = true;
    panel.setSettings(s);
    plot->cursors()->setC1(9.0);
    plot->cursors()->setC2(40.0);
    QVERIFY(!panel.results().isEmpty());
    delete plot; // takes its overlay items with it
    QVERIFY(panel.results().isEmpty());
    panel.setSettings(s); // must not touch freed items
    QVERIFY(panel.readoutText().isEmpty());
}

void TstAnalysisPanel::detailedLabels()
{
    Fx fx;
    QStringList labels = markerLabels(fx.plot);
    QCOMPARE(labels.size(), 2);
    const QwtPlotItemList items = fx.plot.plot()->itemList(QwtPlotItem::Rtti_PlotMarker);
    for (QwtPlotItem *item : items) {
        auto *m = static_cast<QwtPlotMarker *>(item);
        if (!m->symbol())
            continue; // the C1/C2 cursor lines
        const QwtText l = m->label();
        QVERIFY(l.backgroundBrush().style() != Qt::NoBrush);
        QVERIFY(l.backgroundBrush().color().alpha() >= 200);
        QCOMPARE(l.borderPen().color(), QColor(QStringLiteral("#0000ff")));
        QCOMPARE(m->symbol()->brush().color(), QColor(Qt::white));
        QVERIFY(m->symbol()->pen().color().lightness() < 80);
        QVERIFY(m->z() > 20.0);
        QVERIFY(l.color().lightness() < 80);
    }

    QSignalSpy changed(&fx.panel, &AnalysisPanel::settingsChanged);
    auto *check = child<QCheckBox>(fx.panel, "detailedLabelsCheck");
    check->setChecked(true);
    QCOMPARE(changed.count(), 1);
    labels = markerLabels(fx.plot);
    QString detailed;
    for (const QString &l : labels)
        if (l.startsWith(QStringLiteral("63.2 %")))
            detailed = l;
    const QStringList lines = detailed.split(u'\n');
    QCOMPARE(lines.size(), 3);
    QVERIFY2(lines.at(1).startsWith(QStringLiteral("t = 15.")), qPrintable(lines.at(1)));
    QVERIFY2(lines.at(2).startsWith(QStringLiteral("y = 56.3")), qPrintable(lines.at(2)));
    QVERIFY(lines.at(2).endsWith(QStringLiteral(" degC")));

    AnalysisSettings s = fx.panel.settings();
    s.detailedLabels = false;
    fx.panel.setSettings(s);
    QVERIFY(!check->isChecked());
    QCOMPARE(changed.count(), 1);
    QVERIFY(markerLabels(fx.plot).contains(QStringLiteral("63.2 %")));
}

void TstAnalysisPanel::guideLinesAndAxis()
{
    QList<Tag> tags = standardTags();
    tags[1].axis = YAxis::Right;
    Fx fx(true, tags);
    QCOMPARE(guideItems(fx.plot).size(), 1);
    QVERIFY(guideItems(fx.plot).at(0)->title().text().contains(QStringLiteral("(2 points)")));
    QVERIFY(!guideItems(fx.plot).at(0)->testItemAttribute(QwtPlotItem::Legend));
    QVERIFY(guideItems(fx.plot).at(0)->yAxis() == QwtPlot::yRight);
    int markers = 0;
    const QwtPlotItemList items = fx.plot.plot()->itemList(QwtPlotItem::Rtti_PlotMarker);
    for (QwtPlotItem *item : items) {
        if (static_cast<QwtPlotMarker *>(item)->symbol()) {
            ++markers;
            QVERIFY(item->yAxis() == QwtPlot::yRight);
        }
    }
    QCOMPARE(markers, 2);
    QVERIFY(findCurve(fx.plot, QStringLiteral("PV model"))->yAxis() == QwtPlot::yRight);
    fx.plot.resize(900, 500);
    fx.plot.show();
    QVERIFY(!fx.plot.grab().isNull());

    QSignalSpy changed(&fx.panel, &AnalysisPanel::settingsChanged);
    child<QCheckBox>(fx.panel, "guideLinesCheck")->setChecked(false);
    QCOMPARE(changed.count(), 1);
    QCOMPARE(guideItems(fx.plot).size(), 0);
    QVERIFY(!fx.plot.grab().isNull());
    child<QCheckBox>(fx.panel, "guideLinesCheck")->setChecked(true);
    QCOMPARE(guideItems(fx.plot).size(), 1);
}

void TstAnalysisPanel::readoutText()
{
    Fx fx;
    const QString text = fx.panel.readoutText();
    const QStringList lines = text.split(u'\n');
    // No cursor line: the cursor panel's readout comes before this text.
    QCOMPARE(lines.size(), 1);
    QVERIFY(!text.contains(QStringLiteral("C1 = ")));
    const StepResult r = fx.panel.results().at(0);
    const QString expected =
        QStringLiteral("PV [degC] (0 % / 63.2 %): K = %1 degC/%, L = %2 s, T = %3 s, fit %4 % (Good)")
            .arg(g4(*r.gain), g4(*r.deadTime), g4(*r.timeConstant),
                 QString::number(*r.fitRmsPercent, 'g', 3));
    QCOMPARE(lines.at(0), expected);

    // Another setpoint tag adds a line with its setpoint times.
    fx.apply([](AnalysisSettings &a) { a.setpointTagIds = {kPv, kOther}; });
    const QStringList more = fx.panel.readoutText().split(u'\n');
    QCOMPARE(more.size(), 2);
    QVERIFY(more.at(1).startsWith(QStringLiteral("Other: 0 % at ")));
    QVERIFY(more.at(1).contains(QStringLiteral(", 63.2 % at ")));

    fx.apply([](AnalysisSettings &a) { a.method = ModelMethod::Smith; });
    QVERIFY(fx.panel.readoutText().contains(QStringLiteral("(28.3 % / 63.2 %)")));

    fx.plot.cursors()->clear();
    QVERIFY(fx.panel.readoutText().isEmpty());
    fx.setCursors(9.0, 9.0); // invalid
    QVERIFY(fx.panel.readoutText().isEmpty());
}

void TstAnalysisPanel::settingsChangedOnUserEditsOnly()
{
    Fx fx;
    QSignalSpy changed(&fx.panel, &AnalysisPanel::settingsChanged);
    // Programmatic changes: none.
    AnalysisSettings s = fx.panel.settings();
    s.tuningRule = TuningRule::Simc;
    s.lambdaS = 3.0;
    s.timeInMinutes = true;
    s.method = ModelMethod::Smith;
    s.pvRangeMin = 1.0;
    s.pvRangeMax = 5.0;
    s.coRangeMin = 10.0;
    s.coRangeMax = 20.0;
    s.smoothingS = 0.2;
    fx.panel.setSettings(s);
    fx.panel.setTags(standardTags());
    fx.plot.cursors()->setC1(8.0);
    QCOMPARE(changed.count(), 0);
    QVERIFY(fx.panel.settings() == s);

    // One signal per user edit.
    child<QComboBox>(fx.panel, "ruleCombo")->setCurrentIndex(0);
    QCOMPARE(changed.count(), 1);
    child<QDoubleSpinBox>(fx.panel, "lambdaSpin")->setValue(5.0);
    QCOMPARE(changed.count(), 2);
    child<QCheckBox>(fx.panel, "minutesCheck")->setChecked(false);
    QCOMPARE(changed.count(), 3);
    child<QComboBox>(fx.panel, "methodCombo")->setCurrentIndex(0);
    QCOMPARE(changed.count(), 4);
    child<QLineEdit>(fx.panel, "pvMinEdit")->setText(QStringLiteral("2"));
    QCOMPARE(changed.count(), 5);
    child<QLineEdit>(fx.panel, "pvMinEdit")->setText(QStringLiteral("2"));
    QCOMPARE(changed.count(), 5); // unchanged
    child<QDoubleSpinBox>(fx.panel, "coMaxSpin")->setValue(50.0);
    QCOMPARE(changed.count(), 6);
    child<QCheckBox>(fx.panel, "showModelCheck")->setChecked(false);
    QCOMPARE(changed.count(), 7);
    child<QComboBox>(fx.panel, "referenceCombo")->setCurrentIndex(1);
    QCOMPARE(changed.count(), 8);
    child<QDoubleSpinBox>(fx.panel, "deltaCoSpin")->setValue(3.0);
    QCOMPARE(changed.count(), 9);
    QCOMPARE(fx.panel.settings().coRangeMax, 50.0);
    QCOMPARE(fx.panel.settings().pvRangeMin, std::optional<double>(2.0));
    QVERIFY(!fx.panel.settings().showModel);
}

void TstAnalysisPanel::settingsRoundTrip()
{
    Fx fx(false);
    AnalysisSettings s;
    s.percents = {10.0, 50.0, 90.0};
    s.reference = ReferenceMode::WindowMean;
    s.referenceWindowS = 2.5;
    s.smoothingS = 0.6;
    s.method = ModelMethod::Custom;
    s.modelPercentA = 10.0;
    s.modelPercentB = 70.0;
    s.pvTagId = kPv;
    s.setpointTagIds = {kPv, kOther};
    s.deltaCoTagId = kCo;
    s.manualDeltaCo = 12.5;
    s.detailedLabels = true;
    s.showModel = false;
    s.guideLines = false;
    s.pvRangeMin = -5.0;
    s.pvRangeMax = 105.0;
    s.coRangeMin = 1.0;
    s.coRangeMax = 99.0;
    s.tuningRule = TuningRule::ImcLambda;
    s.lambdaS = 1.5;
    s.timeInMinutes = true;
    QSignalSpy changed(&fx.panel, &AnalysisPanel::settingsChanged);
    fx.panel.setSettings(s);
    QCOMPARE(changed.count(), 0);
    QVERIFY(fx.panel.settings() == s);
    QCOMPARE(child<QListWidget>(fx.panel, "percentList")->count(), 3);
    QCOMPARE(child<QComboBox>(fx.panel, "referenceCombo")->currentIndex(), 1);
    QVERIFY(child<QDoubleSpinBox>(fx.panel, "windowSpin")->isEnabled());
    QCOMPARE(child<QDoubleSpinBox>(fx.panel, "smoothingSpin")->value(), 0.6);
    QCOMPARE(child<QDoubleSpinBox>(fx.panel, "fromSpin")->value(), 10.0);
    QCOMPARE(child<QDoubleSpinBox>(fx.panel, "toSpin")->value(), 70.0);
    QVERIFY(child<QDoubleSpinBox>(fx.panel, "fromSpin")->isEnabled());
    QCOMPARE(child<QComboBox>(fx.panel, "pvCombo")->currentData().toUInt(), kPv);
    QCOMPARE(child<QComboBox>(fx.panel, "coCombo")->currentData().toUInt(), kCo);
    QCOMPARE(child<QDoubleSpinBox>(fx.panel, "coMinSpin")->value(), 1.0);
    QCOMPARE(child<QLineEdit>(fx.panel, "pvMaxEdit")->text(), QStringLiteral("105"));
    QCOMPARE(child<QComboBox>(fx.panel, "ruleCombo")->currentIndex(), 2);
    QCOMPARE(child<QDoubleSpinBox>(fx.panel, "lambdaSpin")->value(), 1.5);
    QVERIFY(child<QCheckBox>(fx.panel, "minutesCheck")->isChecked());
    QVERIFY(!child<QCheckBox>(fx.panel, "showModelCheck")->isChecked());
    QVERIFY(child<QCheckBox>(fx.panel, "detailedLabelsCheck")->isChecked());

    // A real edit emits exactly once and keeps the other fields (also those a spin box shows rounded).
    AnalysisSettings t = s;
    t.referenceWindowS = 0.25;
    t.smoothingS = 0.125;
    fx.panel.setSettings(t);
    child<QComboBox>(fx.panel, "referenceCombo")->setCurrentIndex(0);
    QCOMPARE(changed.count(), 1);
    QCOMPARE(fx.panel.settings().referenceWindowS, 0.25);
    QCOMPARE(fx.panel.settings().smoothingS, 0.125);
}

void TstAnalysisPanel::addRemovePercent()
{
    Fx fx;
    auto *list = child<QListWidget>(fx.panel, "percentList");
    auto *spin = child<QDoubleSpinBox>(fx.panel, "percentSpin");
    auto *add = child<QPushButton>(fx.panel, "addPercentButton");
    auto *remove = child<QPushButton>(fx.panel, "removePercentButton");
    QVERIFY(list && spin && add && remove);
    QCOMPARE(list->count(), 2);

    QSignalSpy changed(&fx.panel, &AnalysisPanel::settingsChanged);
    spin->setValue(28.3);
    add->click();
    QCOMPARE(changed.count(), 1);
    QCOMPARE(list->count(), 3);
    QCOMPARE(list->item(1)->text(), QStringLiteral("28.3 %"));
    QCOMPARE(fx.panel.settings().percents, (QList<double>{0.0, 28.3, 63.2}));
    QCOMPARE(table(fx.panel, "setpointTable")->rowCount(), 3);

    add->click(); // duplicate
    QCOMPARE(changed.count(), 1);
    QCOMPARE(list->count(), 3);

    list->setCurrentRow(1);
    remove->click();
    QCOMPARE(changed.count(), 2);
    QCOMPARE(fx.panel.settings().percents, (QList<double>{0.0, 63.2}));
    QCOMPARE(table(fx.panel, "setpointTable")->rowCount(), 2);

    for (int i = 1; list->count() < 20; ++i) {
        spin->setValue(i + 0.5);
        add->click();
    }
    QCOMPARE(list->count(), 20);
    const qsizetype before = changed.count();
    spin->setValue(99.0);
    add->click();
    QCOMPARE(list->count(), 20);
    QCOMPARE(changed.count(), before);
}

void TstAnalysisPanel::loadedPercentsNormalised()
{
    Fx fx(false);
    AnalysisSettings s;
    s.percents = {63.2, 0.0, 63.2, 28.3, 150.0};
    fx.panel.setSettings(s);
    QCOMPARE(fx.panel.settings().percents, (QList<double>{0.0, 28.3, 63.2}));
    QCOMPARE(child<QListWidget>(fx.panel, "percentList")->count(), 3);
}

void TstAnalysisPanel::modelPercentRevert()
{
    Fx fx;
    auto *method = child<QComboBox>(fx.panel, "methodCombo");
    auto *from = child<QDoubleSpinBox>(fx.panel, "fromSpin");
    auto *to = child<QDoubleSpinBox>(fx.panel, "toSpin");
    method->setCurrentIndex(4);
    QSignalSpy changed(&fx.panel, &AnalysisPanel::settingsChanged);
    from->setValue(70.0); // would make a >= b
    QCOMPARE(from->value(), 0.0);
    QCOMPARE(to->value(), 63.2);
    QCOMPARE(changed.count(), 0);
    to->setValue(0.0);
    QCOMPARE(to->value(), 63.2);
    QCOMPARE(changed.count(), 0);
    from->setValue(10.0);
    QCOMPARE(changed.count(), 1);
    QCOMPARE(fx.panel.settings().modelPercentA, 10.0);
}

void TstAnalysisPanel::rangesEdit()
{
    Fx fx;
    auto *pvMin = child<QLineEdit>(fx.panel, "pvMinEdit");
    auto *pvMax = child<QLineEdit>(fx.panel, "pvMaxEdit");
    QVERIFY(!fx.panel.settings().pvRangeMin);
    pvMin->setText(QStringLiteral("-10.5"));
    pvMax->setText(QStringLiteral("abc")); // not a number: not set
    QCOMPARE(fx.panel.settings().pvRangeMin, std::optional<double>(-10.5));
    QVERIFY(!fx.panel.settings().pvRangeMax);
    QCOMPARE(rowOf(table(fx.panel, "resultsTable"), QStringLiteral("K (%/%)")), -1);
    pvMax->setText(QStringLiteral("-10.5")); // zero span counts as not set
    QCOMPARE(rowOf(table(fx.panel, "resultsTable"), QStringLiteral("K (%/%)")), -1);
    pvMax->setText(QStringLiteral("89.5"));
    QVERIFY(rowOf(table(fx.panel, "resultsTable"), QStringLiteral("K (%/%)")) >= 0);
    pvMin->clear();
    QVERIFY(!fx.panel.settings().pvRangeMin);
    QCOMPARE(rowOf(table(fx.panel, "resultsTable"), QStringLiteral("K (%/%)")), -1);
    QCOMPARE(child<QDoubleSpinBox>(fx.panel, "coMinSpin")->value(), 0.0);
    QCOMPARE(child<QDoubleSpinBox>(fx.panel, "coMaxSpin")->value(), 100.0);
}

void TstAnalysisPanel::setpointTable()
{
    Fx fx;
    QTableWidget *sp = table(fx.panel, "setpointTable");
    QCOMPARE(sp->columnCount(), 6);
    QCOMPARE(sp->horizontalHeaderItem(0)->text(), QStringLiteral("Tag"));
    QCOMPARE(sp->horizontalHeaderItem(5)->text(), QStringLiteral(u"t − C1 (s)"));
    QCOMPARE(sp->rowCount(), 2);
    QCOMPARE(cell(sp, 0, 0), QStringLiteral("PV [degC]"));
    QCOMPARE(cell(sp, 0, 1), QStringLiteral("0"));
    QCOMPARE(cell(sp, 1, 1), QStringLiteral("63.2"));
    QCOMPARE(cell(sp, 0, 4).toDouble(), 9.0); // 0 % is C1 itself (v1.3.3)
    QVERIFY(std::abs(cell(sp, 1, 4).toDouble() - 15.5) < 0.15);
    QVERIFY(std::abs(cell(sp, 1, 5).toDouble() - (cell(sp, 1, 4).toDouble() - 9.0)) < 0.01);
    QCOMPARE(sp->selectionMode(), QAbstractItemView::ExtendedSelection);
}

void TstAnalysisPanel::copyResults()
{
    Fx fx;
    auto *button = child<QPushButton>(fx.panel, "copyResultsButton");
    auto *exportButton = child<QPushButton>(fx.panel, "exportButton");
    QVERIFY(button->isEnabled());
    QVERIFY(exportButton->isEnabled());
    QSignalSpy exportSpy(&fx.panel, &AnalysisPanel::exportResultsRequested);
    exportButton->click();
    QCOMPARE(exportSpy.count(), 1);

    QGuiApplication::clipboard()->setText(QString());
    button->click();
    const QString text = QGuiApplication::clipboard()->text();
    QVERIFY(text.contains(QStringLiteral("Quantity\tValue")));
    QVERIFY(text.contains(QStringLiteral("Controller\tKp")));
    QVERIFY(text.contains(QStringLiteral("PID\t")));
    QVERIFY(text.contains(QStringLiteral("Tag\t%")));
    QVERIFY(text.contains(QStringLiteral("63.2")));
    QVERIFY(text.contains(QStringLiteral("\r\n\r\n")));
    QVERIFY(text.indexOf(QStringLiteral("Quantity")) < text.indexOf(QStringLiteral("Controller")));
    QVERIFY(text.indexOf(QStringLiteral("Controller")) < text.indexOf(QStringLiteral("Tag\t%")));

    for (const char *name : {"resultsTable", "tuningTable", "setpointTable"}) {
        QTableWidget *t = table(fx.panel, name);
        QCOMPARE(t->selectionMode(), QAbstractItemView::ExtendedSelection);
        bool found = false;
        const auto shortcuts = t->findChildren<QShortcut *>();
        for (QShortcut *sc : shortcuts)
            found = found || sc->key() == QKeySequence(QKeySequence::Copy);
        QVERIFY(found);
    }

    fx.plot.cursors()->clear();
    QVERIFY(!button->isEnabled());
    QVERIFY(!exportButton->isEnabled());
}

void TstAnalysisPanel::collapsedGroup()
{
    // The setpoint options live on their own page (the main window's Setpoints dock), not in the
    // panel's layout; the panel keeps driving them.
    Fx fx;
    QVERIFY(!child<QGroupBox>(fx.panel, "setpointsGroup"));
    QWidget *page = fx.panel.setpointsPage();
    QVERIFY(page);
    QCOMPARE(page->objectName(), QStringLiteral("setpointsPage"));
    QVERIFY(page->isAncestorOf(child<QListWidget>(fx.panel, "setpointTagList")));
    QVERIFY(page->isAncestorOf(child<QTableWidget>(fx.panel, "setpointTable")));
    fx.panel.show();
    QVERIFY(!page->isVisible()); // hidden until a dock takes it
    QWidget host;
    auto *lay = new QVBoxLayout(&host);
    lay->addWidget(page);
    page->show();
    host.show();
    QVERIFY(page->isVisible());
    QVERIFY(host.findChild<QTableWidget *>(QStringLiteral("setpointTable")));
    for (const char *name : {"signalsGroup", "cursorsGroup", "modelGroup", "tuningGroup"})
        QVERIFY(child<QGroupBox>(fx.panel, name));
    lay->removeWidget(page);
    page->setParent(&fx.panel); // the panel's own child again (deleted with it)
}

void TstAnalysisPanel::refreshRecompute()
{
    // Data ends inside the cursor range: new rows change the result.
    {
        Recorder rec;
        appendRows(rec, 0, 300); // to t = 30
        TrendPlot plot;
        plot.setRecorder(&rec);
        plot.setTags(standardTags());
        AnalysisPanel panel;
        panel.setRecorder(&rec);
        panel.setPlot(&plot);
        panel.setTags(standardTags());
        AnalysisSettings s;
        s.pvTagId = kPv;
        s.deltaCoTagId = kCo;
        panel.setSettings(s);
        plot.cursors()->setC1(9.0);
        plot.cursors()->setC2(40.0);
        panel.refresh();
        QSignalSpy results(&panel, &AnalysisPanel::resultsChanged);
        appendRows(rec, 301, 320);
        panel.refresh();
        QCOMPARE(results.count(), 1);
        panel.refresh(); // nothing new
        QCOMPARE(results.count(), 1);
    }
    // Data already beyond max(C1, C2) + S/2: appended rows cannot change anything.
    {
        Fx fx;
        fx.panel.refresh();
        QSignalSpy results(&fx.panel, &AnalysisPanel::resultsChanged);
        appendRows(fx.rec, 601, 650);
        fx.panel.refresh();
        QCOMPARE(results.count(), 0);

        fx.rec.clear();
        fx.panel.resetData();
        QVERIFY(results.count() >= 1);
        QVERIFY(fx.panel.results().isEmpty() || !fx.panel.results()[0].valid);
    }
}

void TstAnalysisPanel::evictionRecomputes()
{
    Recorder rec(400); // 40 s at 0.1 s
    appendRows(rec, 0, 399);
    TrendPlot plot;
    plot.setRecorder(&rec);
    plot.setTags(standardTags());
    AnalysisPanel panel;
    panel.setRecorder(&rec);
    panel.setPlot(&plot);
    panel.setTags(standardTags());
    AnalysisSettings s;
    s.pvTagId = kPv;
    s.deltaCoTagId = kCo;
    panel.setSettings(s);
    plot.cursors()->setC1(9.0);
    plot.cursors()->setC2(30.0);
    QCOMPARE(panel.results().size(), 1);
    QVERIFY(panel.results().at(0).valid);

    appendRows(rec, 400, 499);
    QSignalSpy changed(&panel, &AnalysisPanel::resultsChanged);
    panel.refresh();
    QCOMPARE(changed.count(), 1);
    QVERIFY(!panel.results().at(0).valid);
}

void TstAnalysisPanel::manyRecomputes()
{
    Recorder rec;
    TrendPlot plot;
    auto *panel = new AnalysisPanel;
    appendRows(rec, 0, 600);
    plot.setRecorder(&rec);
    plot.setTags(standardTags());
    panel->setRecorder(&rec);
    panel->setPlot(&plot);
    panel->setTags(standardTags());
    AnalysisSettings s;
    s.pvTagId = kPv;
    s.setpointTagIds = {kPv};
    s.deltaCoTagId = kCo;
    s.method = ModelMethod::ZeroTo632; // the default is Smith since v1.3.5
    s.percents = {0.0, 63.2};
    panel->setSettings(s);
    plot.cursors()->setC2(40.0);
    for (int i = 0; i < 50; ++i)
        plot.cursors()->setC1(9.0 + 0.01 * i);
    QCOMPARE(guideItems(plot).size(), 1);
    QCOMPARE(symbolMarkerCount(plot), 2);
    delete panel; // detaches and deletes its items: no crash / double delete
    QCOMPARE(symbolMarkerCount(plot), 0);
    QVERIFY(!findCurve(plot, QStringLiteral("PV model")));
    QVERIFY(guideItems(plot).isEmpty());
}

void TstAnalysisPanel::modelColorButton()
{
    // Default: model curve off, colour #202020.
    AnalysisPanel fresh;
    QVERIFY(!child<QCheckBox>(fresh, "showModelCheck")->isChecked());
    QCOMPARE(fresh.settings().modelColor, QStringLiteral("#202020"));

    Fx fx;
    auto *button = child<QPushButton>(fx.panel, "modelColorButton");
    QVERIFY(button);
    QCOMPARE(button->toolTip(), QStringLiteral("Colour of the model curve"));
    QwtPlotCurve *model = findCurve(fx.plot, QStringLiteral("PV [degC] model"));
    if (!model)
        model = findCurve(fx.plot, QStringLiteral("PV model"));
    QVERIFY(model);
    QCOMPARE(model->pen().color(), QColor(QStringLiteral("#202020")));
    const QwtPlotCurve *pv = findCurve(fx.plot, QStringLiteral("PV [degC]"));
    QVERIFY(pv);
    QCOMPARE(model->pen().widthF(), pv->pen().widthF() + 1.0);
    QCOMPARE(model->pen().style(), Qt::DashLine);

    QColor offered;
    fx.panel.m_openLoopPage->m_pickColor = [&](const QColor &initial, QWidget *) {
        offered = initial;
        return QColor(QStringLiteral("#FF8000"));
    };
    QSignalSpy spy(&fx.panel, &AnalysisPanel::settingsChanged);
    button->click();
    QCOMPARE(offered, QColor(QStringLiteral("#202020")));
    QCOMPARE(spy.count(), 1);
    QCOMPARE(fx.panel.settings().modelColor, QStringLiteral("#ff8000"));
    model = findCurve(fx.plot, QStringLiteral("PV model"));
    QVERIFY(model);
    QCOMPARE(model->pen().color(), QColor(QStringLiteral("#ff8000")));
    QVERIFY(button->styleSheet().contains(QStringLiteral("#ff8000")));

    // Cancelled dialog: nothing changes.
    fx.panel.m_openLoopPage->m_pickColor = [](const QColor &, QWidget *) { return QColor(); };
    button->click();
    QCOMPARE(spy.count(), 1);

    // setSettings updates the swatch without emitting.
    fx.apply([](AnalysisSettings &a) { a.modelColor = QStringLiteral("#00FF00"); });
    QCOMPARE(spy.count(), 1);
    QVERIFY(button->styleSheet().contains(QStringLiteral("#00ff00")));
}

void TstAnalysisPanel::zeroPercentAtC1()
{
    // Periodic PV; the mean before C1 is crossed after C1, but 0 % stays at C1 with Y = y0.
    Recorder rec;
    for (int i = 0; i <= 400; ++i) {
        const double t = i / 10.0;
        SampleBatch b;
        b.t = t;
        b.samples = {good(kPv, 10.0 * std::sin(2.0 * 3.14159265358979 * t / 10.0))};
        rec.append(b);
    }
    TrendPlot plot;
    AnalysisPanel panel;
    const QList<Tag> tags = standardTags();
    plot.setRecorder(&rec);
    plot.setTags(tags);
    plot.refresh();
    panel.setRecorder(&rec);
    panel.setPlot(&plot);
    panel.setTags(tags);
    AnalysisSettings s;
    s.pvTagId = kPv;
    s.setpointTagIds = {kPv};
    s.reference = ReferenceMode::WindowMean;
    s.referenceWindowS = 1.0;
    s.percents = {0.0, 50.0};
    panel.setSettings(s);
    plot.cursors()->setC1(12.0);
    plot.cursors()->setC2(17.0);

    const StepResult r = panel.results().at(0);
    QVERIFY(r.valid);
    QVERIFY(r.setpoints.at(0).found);
    QCOMPARE(r.setpoints.at(0).time, 12.0);
    QCOMPARE(r.setpoints.at(0).target, r.y0);
    QVERIFY(r.setpoints.at(1).time > 12.0);

    QTableWidget *sp = table(panel, "setpointTable");
    QCOMPARE(sp->rowCount(), 2);
    QCOMPARE(cell(sp, 0, 4).toDouble(), 12.0);
    QCOMPARE(cell(sp, 0, 5).toDouble(), 0.0);
    QVERIFY(cell(sp, 1, 5).toDouble() > 0.0);
    const QString tip = sp->item(0, 4)->toolTip();
    QVERIFY2(tip.contains(QStringLiteral("placed at C1")), qPrintable(tip));
    QVERIFY(!tip.contains(QStringLiteral("time at which the PV reaches")));
    QVERIFY(sp->item(1, 4)->toolTip().contains(QStringLiteral("time at which the PV reaches")));
}

void TstAnalysisPanel::numberInputAcceptsComma()
{
    QLocale::setDefault(QLocale(QLocale::French, QLocale::Canada));
    {
        AnalysisPanel panel;
        auto *spin = child<QDoubleSpinBox>(panel, "lambdaSpin");
        QVERIFY(spin);
        QVERIFY(dynamic_cast<NumberSpinBox *>(spin));
        spin->findChild<QLineEdit *>()->setText(QStringLiteral("2,5"));
        spin->interpretText();
        QCOMPARE(spin->value(), 2.5);
        QVERIFY(spin->text().contains(u'.'));
        for (const char *name : {"deltaCoSpin", "coMinSpin", "coMaxSpin", "fromSpin", "toSpin",
                                 "windowSpin", "smoothingSpin", "percentSpin"})
            QVERIFY2(dynamic_cast<NumberSpinBox *>(child<QDoubleSpinBox>(panel, name)), name);
    }
    QLocale::setDefault(QLocale::c());
}

void TstAnalysisPanel::bitTagsAreNotOffered()
{
    QList<Tag> tags = standardTags();
    Tag bit = makeTag(9, QStringLiteral("Pump"), QString(), QStringLiteral("#123456"));
    bit.area = Area::Coil;
    bit.type = ValueType::Bool;
    tags.append(bit);
    Fx fx(true, tags);
    auto *pv = child<QComboBox>(fx.panel, "pvCombo");
    auto *co = child<QComboBox>(fx.panel, "coCombo");
    auto *list = child<QListWidget>(fx.panel, "setpointTagList");
    QCOMPARE(pv->findData(9u), -1);
    QCOMPARE(co->findData(9u), -1);
    QCOMPARE(pv->count(), 4); // Choose... + the three register tags
    QCOMPARE(list->count(), 3);
    for (int i = 0; i < list->count(); ++i)
        QVERIFY(list->item(i)->data(Qt::UserRole).toUInt() != 9u);

    // A project that names a bit tag loads and treats it as not chosen.
    fx.apply([](AnalysisSettings &s) {
        s.pvTagId = 9;
        s.deltaCoTagId = 9;
        s.setpointTagIds = {9};
    });
    QCOMPARE(fx.panel.settings().pvTagId, TagId(0));
    QCOMPARE(fx.panel.settings().deltaCoTagId, TagId(0));
    QCOMPARE(pv->currentIndex(), 0);
    QCOMPARE(co->currentIndex(), 0);
    QVERIFY(fx.panel.results().isEmpty());

    // A bit tag among the setpoint tags is not analysed.
    fx.apply([](AnalysisSettings &s) {
        s.pvTagId = kPv;
        s.setpointTagIds = {kPv, kOther};
    });
    const qsizetype two = fx.panel.results().size();
    QCOMPARE(two, qsizetype(2));
    fx.apply([](AnalysisSettings &s) { s.setpointTagIds = {kPv, 9}; });
    QCOMPARE(fx.panel.results().size(), qsizetype(1));

    // A tag that becomes a bit tag while chosen is dropped.
    Fx fx2(true);
    QCOMPARE(fx2.panel.settings().pvTagId, kPv);
    QList<Tag> changed = standardTags();
    changed[1].area = Area::DiscreteInput;
    changed[1].type = ValueType::Bool;
    fx2.panel.setTags(changed);
    QCOMPARE(fx2.panel.settings().pvTagId, TagId(0));
}

void TstAnalysisPanel::modeSwitch()
{
    Fx fx;
    auto *modeSwitch = child<QWidget>(fx.panel, "modeSwitch");
    auto *open = child<QToolButton>(fx.panel, "openLoopButton");
    auto *closed = child<QToolButton>(fx.panel, "closedLoopButton");
    auto *stack = child<QStackedWidget>(fx.panel, "modeStack");
    QWidget *openPage = child<QWidget>(fx.panel, "openLoopPage");
    QWidget *closedPage = child<QWidget>(fx.panel, "closedLoopPage");
    QVERIFY(modeSwitch && open && closed && stack && openPage && closedPage);
    QVERIFY(modeSwitch->isAncestorOf(open) && modeSwitch->isAncestorOf(closed));
    QCOMPARE(open->text(), QStringLiteral("Open loop"));
    QCOMPARE(closed->text(), QStringLiteral("Closed loop"));
    QVERIFY(open->isCheckable() && closed->isCheckable());
    QCOMPARE(stack->count(), 3);
    QCOMPARE(stack->widget(0), openPage);
    QCOMPARE(stack->widget(1), closedPage);
    QCOMPARE(stack->widget(2), child<QWidget>(fx.panel, "ultimatePage"));
    for (const char *name : {"modelGroup", "tuningGroup", "resultsTable", "checksList",
                             "tuningTable", "methodCombo", "ruleCombo"})
        QVERIFY2(openPage->isAncestorOf(child<QWidget>(fx.panel, name)), name);
    for (const char *name : {"closedTestGroup", "performanceGroup", "predictionGroup"})
        QVERIFY2(closedPage->isAncestorOf(child<QWidget>(fx.panel, name)), name);
    QVERIFY(!child<QLabel>(fx.panel, "closedLoopPlaceholder"));

    // Default: Open loop.
    QVERIFY(fx.panel.settings().mode == AnalysisMode::OpenLoop);
    QVERIFY(open->isChecked() && !closed->isChecked());
    QCOMPARE(stack->currentWidget(), openPage);

    // The user switches: the closed page is shown, settingsChanged once, no state is lost.
    const AnalysisSettings before = fx.panel.settings();
    const qsizetype resultCount = fx.panel.results().size();
    QTableWidget *results = table(fx.panel, "resultsTable");
    const QString kText = cell(results, rowOf(results, QStringLiteral("K")), 1);
    QSignalSpy changed(&fx.panel, &AnalysisPanel::settingsChanged);
    QSignalSpy recomputed(&fx.panel, &AnalysisPanel::resultsChanged);
    closed->click();
    QCOMPARE(changed.count(), 1);
    QCOMPARE(recomputed.count(), 0); // only the page and the overlays change
    QVERIFY(fx.panel.settings().mode == AnalysisMode::ClosedLoop);
    QVERIFY(!open->isChecked() && closed->isChecked());
    QCOMPARE(stack->currentWidget(), closedPage);
    QCOMPARE(fx.panel.settings().pvTagId, before.pvTagId);
    QCOMPARE(fx.panel.settings().percents, before.percents);
    QCOMPARE(fx.panel.results().size(), resultCount);
    QCOMPARE(cell(results, rowOf(results, QStringLiteral("K")), 1), kText);
    closed->click(); // already selected: nothing
    QCOMPARE(changed.count(), 1);

    // The stack is as tall as the shown page; the hidden page's height is ignored.
    QVERIFY(stack->sizeHint().height() <= closedPage->sizeHint().height());
    QVERIFY(stack->minimumSizeHint().height() <= closedPage->minimumSizeHint().height());

    open->click();
    QCOMPARE(changed.count(), 2);
    QVERIFY(fx.panel.settings().mode == AnalysisMode::OpenLoop);
    QCOMPARE(stack->currentWidget(), openPage);
    QVERIFY(stack->sizeHint().height() >= openPage->sizeHint().height());

    // setSettings selects the mode without emitting.
    fx.apply([](AnalysisSettings &a) { a.mode = AnalysisMode::ClosedLoop; });
    QCOMPARE(changed.count(), 2);
    QVERIFY(closed->isChecked() && !open->isChecked());
    QCOMPARE(stack->currentWidget(), closedPage);
    QVERIFY(fx.panel.settings().mode == AnalysisMode::ClosedLoop);
    fx.apply([](AnalysisSettings &a) { a.mode = AnalysisMode::OpenLoop; });
    QCOMPARE(changed.count(), 2);
    QCOMPARE(stack->currentWidget(), openPage);
}

void TstAnalysisPanel::modeSwitchOverlays()
{
    Fx fx;
    auto *open = child<QToolButton>(fx.panel, "openLoopButton");
    auto *closed = child<QToolButton>(fx.panel, "closedLoopButton");
    QVERIFY(findCurve(fx.plot, QStringLiteral("PV model")));
    QCOMPARE(symbolMarkerCount(fx.plot), 2);
    const QString readout = fx.panel.readoutText();
    QVERIFY(!readout.isEmpty());

    // Closed loop: the open-loop model curve leaves the plot; the setpoint markers (setpoints
    // page, shared by both modes) stay.
    closed->click();
    QVERIFY(!findCurve(fx.plot, QStringLiteral("PV model")));
    QCOMPARE(symbolMarkerCount(fx.plot), 2);
    QCOMPARE(fx.panel.readoutText(), readout); // open-loop results, as before
    // Recomputes in Closed loop don't bring it back.
    fx.setCursors(9.0, 41.0);
    QVERIFY(!findCurve(fx.plot, QStringLiteral("PV model")));
    fx.apply([](AnalysisSettings &a) { a.showModel = true; });
    QVERIFY(!findCurve(fx.plot, QStringLiteral("PV model")));

    // Back to Open loop: the curve returns.
    open->click();
    QwtPlotCurve *model = findCurve(fx.plot, QStringLiteral("PV model"));
    QVERIFY(model);
    QVERIFY(model->dataSize() >= 400);
    QCOMPARE(symbolMarkerCount(fx.plot), 2);

    // Loaded in Closed loop: no model curve; back in Open loop it is there again.
    fx.apply([](AnalysisSettings &a) { a.mode = AnalysisMode::ClosedLoop; });
    QVERIFY(!findCurve(fx.plot, QStringLiteral("PV model")));
    fx.apply([](AnalysisSettings &a) { a.mode = AnalysisMode::OpenLoop; });
    QVERIFY(findCurve(fx.plot, QStringLiteral("PV model")));
}

void TstAnalysisPanel::spCombo()
{
    QList<Tag> tags = standardTags();
    Tag bit = makeTag(9, QStringLiteral("Pump"), QString(), QStringLiteral("#123456"));
    bit.area = Area::Coil;
    bit.type = ValueType::Bool;
    tags.append(bit);
    Fx fx(true, tags);
    auto *sp = child<QComboBox>(fx.panel, "spCombo");
    QVERIFY(sp);
    QVERIFY(child<QGroupBox>(fx.panel, "signalsGroup")->isAncestorOf(sp));
    // "Typed" + every non-bit tag except the PV.
    QCOMPARE(sp->count(), 3);
    QCOMPARE(sp->itemText(0), QStringLiteral("Typed"));
    QCOMPARE(sp->itemData(0).toUInt(), 0u);
    QCOMPARE(sp->itemText(1), QStringLiteral("CO [%]"));
    QCOMPARE(sp->itemText(2), QStringLiteral("Other"));
    QCOMPARE(sp->findData(kPv), -1);
    QCOMPARE(sp->findData(9u), -1);
    QCOMPARE(sp->currentIndex(), 0);
    QCOMPARE(fx.panel.settings().spTagId, TagId(0));

    // The user's choice is a setting.
    QSignalSpy changed(&fx.panel, &AnalysisPanel::settingsChanged);
    selectData(sp, kOther);
    QCOMPARE(changed.count(), 1);
    QCOMPARE(fx.panel.settings().spTagId, kOther);

    // Kept across setTags while the tag exists.
    fx.panel.setTags(tags);
    QCOMPARE(fx.panel.settings().spTagId, kOther);
    QCOMPARE(sp->currentData().toUInt(), kOther);
    // Removed: back to Typed.
    QList<Tag> fewer = tags;
    fewer.removeAt(2); // Other
    fx.panel.setTags(fewer);
    QCOMPARE(fx.panel.settings().spTagId, TagId(0));
    QCOMPARE(sp->currentIndex(), 0);
    QCOMPARE(sp->count(), 2);
    fx.panel.setTags(tags);

    // Round trip through settings (no signal); unknown, bit and PV tags mean Typed.
    const qsizetype emitted = changed.count();
    fx.apply([](AnalysisSettings &a) { a.spTagId = kCo; });
    QCOMPARE(changed.count(), emitted);
    QCOMPARE(fx.panel.settings().spTagId, kCo);
    QCOMPARE(sp->currentData().toUInt(), kCo);
    for (TagId bad : {TagId(99), TagId(9), kPv}) {
        fx.apply([bad](AnalysisSettings &a) { a.spTagId = bad; });
        QCOMPARE(fx.panel.settings().spTagId, TagId(0));
        QCOMPARE(sp->currentIndex(), 0);
    }

    // Choosing the SP tag as PV clears the SP (as for the CO).
    fx.apply([](AnalysisSettings &a) { a.spTagId = kOther; });
    selectData(child<QComboBox>(fx.panel, "pvCombo"), kOther);
    QCOMPARE(fx.panel.settings().spTagId, TagId(0));
    QCOMPARE(sp->findData(kOther), -1);
    QVERIFY(sp->findData(kPv) >= 0);
}

void TstAnalysisPanel::controllerGroup()
{
    Fx fx;
    auto *group = child<QGroupBox>(fx.panel, "controllerGroup");
    auto *form = child<QComboBox>(fx.panel, "formCombo");
    auto *gain = child<QComboBox>(fx.panel, "gainUnitCombo");
    auto *integral = child<QComboBox>(fx.panel, "integralUnitCombo");
    QVERIFY(group && form && gain && integral);
    QCOMPARE(group->title(), QStringLiteral("Controller"));
    QVERIFY(group->isAncestorOf(form) && group->isAncestorOf(gain) && group->isAncestorOf(integral));
    QCOMPARE(form->count(), 3);
    QCOMPARE(gain->count(), 2);
    QCOMPARE(integral->count(), 2);
    QCOMPARE(form->itemText(0), toString(PidForm::Ideal));
    QCOMPARE(form->itemText(1), toString(PidForm::Series));
    QCOMPARE(form->itemText(2), toString(PidForm::Parallel));
    QCOMPARE(gain->itemText(0), QStringLiteral("Kp"));
    QCOMPARE(gain->itemText(1), QStringLiteral("PB (%)"));
    QCOMPARE(integral->itemText(0), toString(IntegralUnit::Time));
    QCOMPARE(integral->itemText(1), toString(IntegralUnit::RepeatsPerMinute));
    QVERIFY(!form->toolTip().isEmpty() && !gain->toolTip().isEmpty() && !integral->toolTip().isEmpty());
    QVERIFY(fx.panel.settings().controller == ControllerSettings{});
    QVERIFY(integral->isEnabled());

    // Between "2. Cursors" and the mode switch.
    auto *cursors = child<QGroupBox>(fx.panel, "cursorsGroup");
    auto *modeSwitch = child<QWidget>(fx.panel, "modeSwitch");
    QLayout *layout = group->parentWidget()->layout();
    QVERIFY(layout->indexOf(cursors) >= 0);
    QCOMPARE(layout->indexOf(group), layout->indexOf(cursors) + 1);
    QCOMPARE(layout->indexOf(modeSwitch), layout->indexOf(group) + 1);

    // User edits: one settingsChanged each, results recomputed.
    QSignalSpy changed(&fx.panel, &AnalysisPanel::settingsChanged);
    QSignalSpy results(&fx.panel, &AnalysisPanel::resultsChanged);
    form->setCurrentIndex(1);
    QCOMPARE(changed.count(), 1);
    QVERIFY(results.count() >= 1);
    QVERIFY(fx.panel.settings().controller.form == PidForm::Series);
    QVERIFY(integral->isEnabled());
    form->setCurrentIndex(2);
    QCOMPARE(changed.count(), 2);
    QVERIFY(fx.panel.settings().controller.form == PidForm::Parallel);
    QVERIFY(!integral->isEnabled()); // Parallel always shows Ki
    form->setCurrentIndex(0);
    gain->setCurrentIndex(1);
    integral->setCurrentIndex(1);
    QCOMPARE(changed.count(), 5);
    const ControllerSettings c = fx.panel.settings().controller;
    QVERIFY(c.form == PidForm::Ideal && c.gain == GainUnit::ProportionalBand
            && c.integral == IntegralUnit::RepeatsPerMinute);

    // setSettings updates the combos without a signal; File > New resets them.
    fx.apply([](AnalysisSettings &a) {
        a.controller = ControllerSettings{PidForm::Parallel, GainUnit::Gain, IntegralUnit::Time};
    });
    QCOMPARE(changed.count(), 5);
    QCOMPARE(form->currentIndex(), 2);
    QCOMPARE(gain->currentIndex(), 0);
    QCOMPARE(integral->currentIndex(), 0);
    QVERIFY(!integral->isEnabled());
    fx.panel.setSettings(AnalysisSettings{});
    QCOMPARE(form->currentIndex(), 0);
    QVERIFY(integral->isEnabled());
    QVERIFY(fx.panel.settings().controller == ControllerSettings{});
}

void TstAnalysisPanel::tuningInChosenForm()
{
    Fx fx; // 0 % / 63.2 %, Ziegler-Nichols: PID = 1.2 T / (K L), Ti = 2 L, Td = L / 2 (r = 0)
    QTableWidget *tt = table(fx.panel, "tuningTable");
    const StepResult r = fx.panel.results().at(0);
    QVERIFY(r.gain && r.deadTime && r.timeConstant);
    const double K = *r.gain;
    const double L = *r.deadTime;
    const double T = *r.timeConstant;
    QVERIFY(std::abs(K - 1.0) < 0.05 && std::abs(L - 1.5) < 0.3 && std::abs(T - 4.0) < 0.3);
    const double kpP = T / (K * L);
    const double kpPid = 1.2 * T / (K * L);
    QCOMPARE(tt->rowCount(), 3);
    QCOMPARE(tt->verticalHeaderItem(2)->text(), QStringLiteral("PID"));

    // Ideal (default): headers and values as before.
    QCOMPARE(tt->columnCount(), 3);
    QCOMPARE(tt->horizontalHeaderItem(0)->text(), QStringLiteral("Kp"));
    QCOMPARE(tt->horizontalHeaderItem(1)->text(), QStringLiteral("Ti (s)"));
    QCOMPARE(tt->horizontalHeaderItem(2)->text(), QStringLiteral("Td (s)"));
    QCOMPARE(cell(tt, 2, 0), g4(kpPid));
    QCOMPARE(cell(tt, 2, 1), g4(2.0 * L));
    QCOMPARE(cell(tt, 2, 2), g4(0.5 * L));

    // Series: r = 1 - 4 Td / Ti = 0, so Kc' = Kp / 2, Ti' = Td' = Ti / 2 = L. P row unchanged.
    child<QComboBox>(fx.panel, "formCombo")->setCurrentIndex(1);
    QCOMPARE(tt->columnCount(), 3);
    QCOMPARE(tt->horizontalHeaderItem(0)->text(), QStringLiteral("Kc'"));
    QCOMPARE(tt->horizontalHeaderItem(1)->text(), QStringLiteral("Ti' (s)"));
    QCOMPARE(tt->horizontalHeaderItem(2)->text(), QStringLiteral("Td' (s)"));
    QCOMPARE(cell(tt, 0, 0), g4(kpP));
    QCOMPARE(cell(tt, 0, 1), QStringLiteral(u"—"));
    QCOMPARE(cell(tt, 2, 0), g4(kpPid / 2.0));
    QCOMPARE(cell(tt, 2, 1), g4(L));
    QCOMPARE(cell(tt, 2, 2), g4(L));

    // Parallel: Ki = Kp / Ti = Kp / (2 L), Kd = Kp Td = Kp L / 2; the integral combo has no effect.
    child<QComboBox>(fx.panel, "formCombo")->setCurrentIndex(2);
    QCOMPARE(tt->horizontalHeaderItem(0)->text(), QStringLiteral("Kp"));
    QCOMPARE(tt->horizontalHeaderItem(1)->text(), QStringLiteral("Ki (1/s)"));
    QCOMPARE(tt->horizontalHeaderItem(2)->text(), QStringLiteral("Kd (s)"));
    QCOMPARE(cell(tt, 2, 0), g4(kpPid));
    QCOMPARE(cell(tt, 2, 1), g4(kpPid / (2.0 * L)));
    QCOMPARE(cell(tt, 2, 2), g4(kpPid * L / 2.0));
    child<QCheckBox>(fx.panel, "minutesCheck")->setChecked(true);
    QCOMPARE(tt->horizontalHeaderItem(1)->text(), QStringLiteral("Ki (1/min)"));
    QCOMPARE(tt->horizontalHeaderItem(2)->text(), QStringLiteral("Kd (min)"));
    QCOMPARE(cell(tt, 2, 1), g4(kpPid / (2.0 * L / 60.0)));
    QCOMPARE(cell(tt, 2, 2), g4(kpPid * L / 2.0 / 60.0));
    child<QCheckBox>(fx.panel, "minutesCheck")->setChecked(false);

    // Repeats per minute (Ideal and Series): 60 / Ti.
    child<QComboBox>(fx.panel, "formCombo")->setCurrentIndex(0);
    child<QComboBox>(fx.panel, "integralUnitCombo")->setCurrentIndex(1);
    QCOMPARE(tt->horizontalHeaderItem(1)->text(), toString(IntegralUnit::RepeatsPerMinute));
    QCOMPARE(cell(tt, 2, 1), g4(60.0 / (2.0 * L)));
    QCOMPARE(cell(tt, 1, 1), g4(60.0 / (L / 0.3))); // PI: Ti = L / 0.3
    child<QComboBox>(fx.panel, "formCombo")->setCurrentIndex(1);
    QCOMPARE(cell(tt, 2, 1), g4(60.0 / L)); // Ti' = L
    child<QComboBox>(fx.panel, "integralUnitCombo")->setCurrentIndex(0);
    child<QComboBox>(fx.panel, "formCombo")->setCurrentIndex(0);

    // PB without the ranges: the reason across the row; no value cells.
    child<QComboBox>(fx.panel, "gainUnitCombo")->setCurrentIndex(1);
    QCOMPARE(tt->rowCount(), 3);
    for (int row = 0; row < 3; ++row) {
        QCOMPARE(cell(tt, row, 0), QStringLiteral("The proportional band needs the PV and CO ranges."));
        QCOMPARE(tt->columnSpan(row, 0), tt->columnCount());
    }
    QCOMPARE(tt->horizontalHeaderItem(0)->text(), QStringLiteral("PB (%)"));

    // With ranges (PV 0..200, CO 0..100): Kp% = Kp * 200 / 100, PB = 100 / Kp%; no Kp (%/%) column.
    fx.apply([](AnalysisSettings &a) {
        a.pvRangeMin = 0.0;
        a.pvRangeMax = 200.0;
    });
    QCOMPARE(tt->columnCount(), 3);
    QCOMPARE(tt->horizontalHeaderItem(0)->text(), QStringLiteral("PB (%)"));
    QCOMPARE(cell(tt, 2, 0), g4(100.0 / (kpPid * 2.0)));
    QCOMPARE(cell(tt, 0, 0), g4(100.0 / (kpP * 2.0)));
    QCOMPARE(cell(tt, 2, 1), g4(2.0 * L)); // Ti and Td are not scaled
    // PB with Parallel: Ki = Kp% / Ti.
    child<QComboBox>(fx.panel, "formCombo")->setCurrentIndex(2);
    QCOMPARE(cell(tt, 2, 1), g4(kpPid * 2.0 / (2.0 * L)));
    QCOMPARE(cell(tt, 2, 2), g4(kpPid * 2.0 * L / 2.0));
    // Series + PB: Kc' = Kp / 2.
    child<QComboBox>(fx.panel, "formCombo")->setCurrentIndex(1);
    QCOMPARE(cell(tt, 2, 0), g4(100.0 / (kpPid / 2.0 * 2.0)));

    // Back to the gain: the Kp (%/%) column returns only for Ideal.
    child<QComboBox>(fx.panel, "gainUnitCombo")->setCurrentIndex(0);
    QCOMPARE(tt->columnCount(), 3); // Series
    child<QComboBox>(fx.panel, "formCombo")->setCurrentIndex(2);
    QCOMPARE(tt->columnCount(), 3); // Parallel
    child<QComboBox>(fx.panel, "formCombo")->setCurrentIndex(0);
    QCOMPARE(tt->columnCount(), 4);
    QCOMPARE(tt->horizontalHeaderItem(1)->text(), QStringLiteral("Kp (%/%)"));
    QCOMPARE(cell(tt, 2, 1), g4(kpPid * 200.0 / 100.0));
}

void TstAnalysisPanel::tuningFormTooltipsAndNote()
{
    Fx fx;
    QTableWidget *tt = table(fx.panel, "tuningTable");
    auto *note = child<QLabel>(fx.panel, "tuningNote");
    const StepResult r = fx.panel.results().at(0);
    const double L = *r.deadTime;
    QVERIFY(!note->text().contains(QStringLiteral("Converted from the ideal form.")));
    const QString idealTip = tt->item(2, 0)->toolTip();

    child<QComboBox>(fx.panel, "formCombo")->setCurrentIndex(1);
    QVERIFY(note->text().contains(QStringLiteral("Ideal (ISA) form: u = Kp")));
    QVERIFY(note->text().contains(QStringLiteral("Converted from the ideal form.")));
    const QString gainTip = tt->item(2, 0)->toolTip();
    // The rule's formula first, then the conversion with the numbers.
    QVERIFY2(gainTip.contains(QStringLiteral("Kp = 1.2")), qPrintable(gainTip));
    QVERIFY2(gainTip.indexOf(QStringLiteral("Kp = 1.2")) < gainTip.indexOf(QStringLiteral("Kc'")),
             qPrintable(gainTip));
    QVERIFY2(gainTip.contains(QStringLiteral(u"Kc' = Kp (1 + √r) / 2 with r = 1 - 4 Td / Ti = 0")),
             qPrintable(gainTip));
    const QString tiTip = tt->item(2, 1)->toolTip();
    QVERIFY2(tiTip.contains(QStringLiteral(u"Ti' = Ti (1 + √r) / 2")), qPrintable(tiTip));
    QVERIFY2(tiTip.contains(QStringLiteral("= %1 s").arg(g4(L))), qPrintable(tiTip));
    const QString tdTip = tt->item(2, 2)->toolTip();
    QVERIFY2(tdTip.contains(QStringLiteral(u"Td' = Ti (1 - √r) / 2")), qPrintable(tdTip));

    child<QComboBox>(fx.panel, "formCombo")->setCurrentIndex(2);
    QVERIFY(note->text().contains(QStringLiteral("Converted from the ideal form.")));
    const QString kiTip = tt->item(2, 1)->toolTip();
    QVERIFY2(kiTip.contains(QStringLiteral("Ki = Kp / Ti")), qPrintable(kiTip));
    QVERIFY2(kiTip.contains(QStringLiteral("1/s")), qPrintable(kiTip));
    QVERIFY2(tt->item(2, 2)->toolTip().contains(QStringLiteral("Kd = Kp Td")),
             qPrintable(tt->item(2, 2)->toolTip()));

    child<QComboBox>(fx.panel, "formCombo")->setCurrentIndex(0);
    child<QComboBox>(fx.panel, "integralUnitCombo")->setCurrentIndex(1);
    QVERIFY2(tt->item(2, 1)->toolTip().contains(QStringLiteral("Repeats/min = 60 / Ti")),
             qPrintable(tt->item(2, 1)->toolTip()));
    child<QComboBox>(fx.panel, "integralUnitCombo")->setCurrentIndex(0);
    QCOMPARE(tt->item(2, 0)->toolTip(), idealTip); // Ideal + Kp: nothing is added

    fx.apply([](AnalysisSettings &a) {
        a.pvRangeMin = 0.0;
        a.pvRangeMax = 200.0;
        a.controller.gain = GainUnit::ProportionalBand;
    });
    const QString pbTip = tt->item(2, 0)->toolTip();
    QVERIFY2(pbTip.contains(QStringLiteral(u"PB = 100 / (Kp × PV span / CO span)")), qPrintable(pbTip));
    QVERIFY2(pbTip.contains(QStringLiteral(u"PB = 100 / (")), qPrintable(pbTip));
    QVERIFY2(pbTip.contains(QStringLiteral(" 200 / 100")), qPrintable(pbTip));
}

void TstAnalysisPanel::tangentMethod()
{
    Fx fx;
    auto *method = child<QComboBox>(fx.panel, "methodCombo");
    auto *from = child<QDoubleSpinBox>(fx.panel, "fromSpin");
    auto *to = child<QDoubleSpinBox>(fx.panel, "toSpin");
    auto *t632 = child<QCheckBox>(fx.panel, "tangentT632Check");
    QVERIFY(t632);
    QCOMPARE(method->count(), 5);
    QCOMPARE(method->itemData(3).toInt(), static_cast<int>(ModelMethod::Tangent));
    QCOMPARE(method->itemData(4).toInt(), static_cast<int>(ModelMethod::Custom));
    QVERIFY(!t632->isVisibleTo(&fx.panel));
    const QStringList labels0 = markerLabels(fx.plot);
    QVERIFY(!labels0.contains(QString()));

    QSignalSpy changed(&fx.panel, &AnalysisPanel::settingsChanged);
    method->setCurrentIndex(3);
    QCOMPARE(changed.count(), 1);
    QVERIFY(fx.panel.settings().method == ModelMethod::Tangent);
    QVERIFY(!from->isEnabled() && !to->isEnabled());
    QVERIFY(t632->isVisibleTo(&fx.panel));
    const StepResult r = fx.panel.results().at(0);
    QVERIFY(r.valid && r.tangent && r.deadTime && r.timeConstant);
    // The steepest point of the FOPDT response is its start: slope = dPV / T = 2.5 per s.
    QVERIFY(std::abs(*r.timeConstant - 4.0) < 0.5);
    QVERIFY(std::abs(*r.deadTime - 1.5) < 0.5);

    // Tooltips of L and T.
    QTableWidget *t = table(fx.panel, "resultsTable");
    const QString lTip = t->item(rowOf(t, QStringLiteral("L")), 1)->toolTip();
    QVERIFY2(lTip.contains(QStringLiteral("L = time the tangent reaches y0 - step time")), qPrintable(lTip));
    QVERIFY2(lTip.contains(QStringLiteral("= %1 s").arg(g4(*r.deadTime))), qPrintable(lTip));
    QVERIFY2(lTip.contains(g4(r.tangent->slope)), qPrintable(lTip));
    const QString tTip = t->item(rowOf(t, QStringLiteral("T")), 1)->toolTip();
    QVERIFY2(tTip.contains(QStringLiteral(u"T = ΔPV / slope")), qPrintable(tTip));
    QVERIFY2(tTip.contains(QStringLiteral("= %1 s").arg(g4(*r.timeConstant))), qPrintable(tTip));

    // Overlay: the tangent from its crossing of y0 to its crossing of y100, and a marker.
    QwtPlotCurve *line = findCurve(fx.plot, QStringLiteral("PV tangent"));
    QVERIFY(line);
    QCOMPARE(line->dataSize(), size_t(2));
    QVERIFY(line->pen().style() == Qt::DashLine);
    QVERIFY(!line->testItemAttribute(QwtPlotItem::Legend));
    QCOMPARE(line->pen().color(), QColor(fx.panel.settings().modelColor));
    QVERIFY(std::abs(line->sample(0).y() - r.y0) < 1e-9);
    QVERIFY(std::abs(line->sample(1).y() - r.y100) < 1e-9);
    QVERIFY(line->sample(0).x() < line->sample(1).x());
    QVERIFY(std::abs(line->sample(0).x() - 11.5) < 0.5);
    const double slope = (line->sample(1).y() - line->sample(0).y()) / (line->sample(1).x() - line->sample(0).x());
    QVERIFY(std::abs(slope - r.tangent->slope) < 1e-6);
    QVERIFY(markerLabels(fx.plot).contains(QString())); // the tangent point has no label
    // It is there even without the model curve.
    QVERIFY(findCurve(fx.plot, QStringLiteral("PV model")));
    fx.apply([](AnalysisSettings &a) { a.showModel = false; });
    QVERIFY(findCurve(fx.plot, QStringLiteral("PV tangent")));
    QVERIFY(!findCurve(fx.plot, QStringLiteral("PV model")));
    QVERIFY(markerLabels(fx.plot).contains(QString()));

    // T from the 63.2 % point.
    QSignalSpy changed2(&fx.panel, &AnalysisPanel::settingsChanged);
    t632->setChecked(true);
    QCOMPARE(changed2.count(), 1);
    QVERIFY(fx.panel.settings().tangentT632);
    const StepResult r632 = fx.panel.results().at(0);
    QVERIFY(r632.timeConstant);
    QVERIFY(std::abs(*r632.timeConstant - 4.0) < 0.5);
    const QString tTip2 = t->item(rowOf(t, QStringLiteral("T")), 1)->toolTip();
    QVERIFY2(tTip2.contains(QStringLiteral("T = t63.2 - step time - L")), qPrintable(tTip2));
    t632->setChecked(false);
    QVERIFY(!fx.panel.settings().tangentT632);

    // Removed when the method changes ...
    method->setCurrentIndex(1);
    QVERIFY(!findCurve(fx.plot, QStringLiteral("PV tangent")));
    QVERIFY(!markerLabels(fx.plot).contains(QString()));
    QVERIFY(!t632->isVisibleTo(&fx.panel));
    // ... and with the mode (back again when the mode returns).
    method->setCurrentIndex(3);
    QVERIFY(findCurve(fx.plot, QStringLiteral("PV tangent")));
    child<QToolButton>(fx.panel, "closedLoopButton")->click();
    QVERIFY(!findCurve(fx.plot, QStringLiteral("PV tangent")));
    child<QToolButton>(fx.panel, "openLoopButton")->click();
    QVERIFY(findCurve(fx.plot, QStringLiteral("PV tangent")));

    // Not drawn when the PV is not plotted.
    QList<Tag> tags = standardTags();
    tags[1].plotted = false;
    fx.panel.setTags(tags);
    QVERIFY(!findCurve(fx.plot, QStringLiteral("PV tangent")));
}

void TstAnalysisPanel::tangentNoisyCheck()
{
    const QString text = QStringLiteral(
        "The tangent is taken on noisy data, so its slope is uncertain. Set a smoothing S, or "
        "choose the Smith method.");
    Fx fx(true, standardTags(), 10.0, 0.4); // PV noise of +-0.4 before the step: 4 % of the step
    QVERIFY(!checkTexts(fx.panel).contains(text)); // 0 % / 63.2 %
    fx.apply([](AnalysisSettings &a) { a.method = ModelMethod::Tangent; });
    QVERIFY2(fx.panel.results().at(0).valid, "tangent result");
    QVERIFY2(checkTexts(fx.panel).contains(text), qPrintable(checkTexts(fx.panel).join('|')));
    Fx clean;
    clean.apply([](AnalysisSettings &a) { a.method = ModelMethod::Tangent; });
    QVERIFY(!checkTexts(clean.panel).contains(text));
}

void TstAnalysisPanel::compareMethods()
{
    Fx fx; // ZeroTo632 selected, showModel on
    auto *table_ = table(fx.panel, "compareTable");
    QVERIFY(table_);
    auto *c0632 = child<QCheckBox>(fx.panel, "compare0632Check");
    auto *smith = child<QCheckBox>(fx.panel, "compareSmithCheck");
    auto *sund = child<QCheckBox>(fx.panel, "compareSundaresanCheck");
    auto *tang = child<QCheckBox>(fx.panel, "compareTangentCheck");
    QVERIFY(c0632 && smith && sund && tang);
    QVERIFY(table_->isHidden()); // nothing compared
    QVERIFY(!c0632->isVisibleTo(&fx.panel)); // the selected method's own box
    QVERIFY(smith->isVisibleTo(&fx.panel) && sund->isVisibleTo(&fx.panel) && tang->isVisibleTo(&fx.panel));
    QVERIFY(fx.panel.settings().compareMethods.isEmpty());
    const QString mainTitle = QStringLiteral("PV model");
    QVERIFY(findCurve(fx.plot, mainTitle));

    QSignalSpy changed(&fx.panel, &AnalysisPanel::settingsChanged);
    smith->setChecked(true);
    QCOMPARE(changed.count(), 1);
    QVERIFY(fx.panel.settings().compareMethods == (QList<ModelMethod>{ModelMethod::Smith}));
    QVERIFY(!table_->isHidden());
    QCOMPARE(table_->columnCount(), 4);
    QCOMPARE(table_->horizontalHeaderItem(0)->text(), QStringLiteral("Method"));
    QCOMPARE(table_->horizontalHeaderItem(1)->text(), QStringLiteral("L (s)"));
    QCOMPARE(table_->horizontalHeaderItem(2)->text(), QStringLiteral("T (s)"));
    QCOMPARE(table_->horizontalHeaderItem(3)->text(), QStringLiteral("Fit error"));
    QCOMPARE(table_->rowCount(), 2);
    QVERIFY(cell(table_, 0, 0).contains(QStringLiteral("(used for tuning)")));
    QVERIFY(cell(table_, 0, 0).contains(analysis::methodName(ModelMethod::ZeroTo632)));
    QCOMPARE(cell(table_, 1, 0), analysis::methodName(ModelMethod::Smith));
    const StepResult main = fx.panel.results().at(0);
    QCOMPARE(cell(table_, 0, 1), g4(*main.deadTime));
    QCOMPARE(cell(table_, 0, 2), g4(*main.timeConstant));
    AnalysisSettings other = fx.panel.settings();
    other.method = ModelMethod::Smith;
    const StepResult smithResult = analyzeStep(fx.rec, kPv, 9.0, 40.0, other);
    QVERIFY(smithResult.deadTime && smithResult.timeConstant && smithResult.fitRmsPercent);
    QCOMPARE(cell(table_, 1, 1), g4(*smithResult.deadTime));
    QCOMPARE(cell(table_, 1, 2), g4(*smithResult.timeConstant));
    QVERIFY(cell(table_, 1, 3).startsWith(QString::number(*smithResult.fitRmsPercent, 'g', 3)));
    QVERIFY(cell(table_, 1, 3).contains(QStringLiteral(" %")));
    QVERIFY2(table_->item(1, 1)->toolTip().contains(QStringLiteral("L = t63.2 - T")),
             qPrintable(table_->item(1, 1)->toolTip()));
    QVERIFY2(table_->item(1, 2)->toolTip().contains(QStringLiteral("T = 1.5 (t63.2 - t28.3)")),
             qPrintable(table_->item(1, 2)->toolTip()));
    QVERIFY(table_->item(1, 3)->toolTip().contains(QStringLiteral("Fit error")));
    // The tuning still follows the selected method.
    QVERIFY(fx.panel.settings().method == ModelMethod::ZeroTo632);
    QVERIFY(fx.panel.results().at(0).deadTime == main.deadTime);

    const QString smithTitle = QStringLiteral("PV model (%1)").arg(analysis::methodName(ModelMethod::Smith));
    QwtPlotCurve *smithCurve = findCurve(fx.plot, smithTitle);
    QVERIFY(smithCurve);
    QVERIFY(!smithCurve->testItemAttribute(QwtPlotItem::Legend));
    QVERIFY(smithCurve->pen().style() == Qt::DashDotLine);
    QCOMPARE(smithCurve->pen().color(), QColor(fx.panel.settings().modelColor));
    QVERIFY(findCurve(fx.plot, mainTitle)->pen().style() == Qt::DashLine);

    // More methods: the fixed order and a distinct dash pattern each.
    tang->setChecked(true);
    sund->setChecked(true);
    QVERIFY(fx.panel.settings().compareMethods
            == (QList<ModelMethod>{ModelMethod::Smith, ModelMethod::Sundaresan, ModelMethod::Tangent}));
    QCOMPARE(table_->rowCount(), 4);
    QCOMPARE(cell(table_, 2, 0), analysis::methodName(ModelMethod::Sundaresan));
    QCOMPARE(cell(table_, 3, 0), analysis::methodName(ModelMethod::Tangent));
    QList<Qt::PenStyle> styles;
    for (ModelMethod m : {ModelMethod::Smith, ModelMethod::Sundaresan, ModelMethod::Tangent}) {
        QwtPlotCurve *c = findCurve(fx.plot, QStringLiteral("PV model (%1)").arg(analysis::methodName(m)));
        QVERIFY2(c, "compared curve");
        styles << c->pen().style();
    }
    QVERIFY(styles[0] != styles[1] && styles[1] != styles[2] && styles[0] != styles[2]);
    QVERIFY(!styles.contains(Qt::DashLine));
    QVERIFY(!styles.contains(Qt::SolidLine));

    // The curves are drawn while compared even without the main model curve.
    fx.apply([](AnalysisSettings &a) { a.showModel = false; });
    QVERIFY(!findCurve(fx.plot, mainTitle));
    QVERIFY(findCurve(fx.plot, smithTitle));
    QCOMPARE(table_->rowCount(), 4);

    // Copy results includes the table.
    QGuiApplication::clipboard()->setText(QString());
    child<QPushButton>(fx.panel, "copyResultsButton")->click();
    const QString text = QGuiApplication::clipboard()->text();
    QVERIFY2(text.contains(QStringLiteral("Method\tL (s)\tT (s)\tFit error")), qPrintable(text));
    QVERIFY(text.contains(QStringLiteral("(used for tuning)")));
    QVERIFY(text.indexOf(QStringLiteral("Quantity")) < text.indexOf(QStringLiteral("Method\t")));
    QVERIFY(text.indexOf(QStringLiteral("Method\t")) < text.indexOf(QStringLiteral("Controller")));

    // Mode: the curves leave the plot in Closed loop mode and return.
    child<QToolButton>(fx.panel, "closedLoopButton")->click();
    QVERIFY(!findCurve(fx.plot, smithTitle));
    child<QToolButton>(fx.panel, "openLoopButton")->click();
    QVERIFY(findCurve(fx.plot, smithTitle));

    // Unchecking removes them; nothing compared: the table is hidden and not copied.
    smith->setChecked(false);
    QVERIFY(!findCurve(fx.plot, smithTitle));
    QCOMPARE(table_->rowCount(), 3);
    sund->setChecked(false);
    tang->setChecked(false);
    QVERIFY(fx.panel.settings().compareMethods.isEmpty());
    QVERIFY(table_->isHidden());
    QVERIFY(!findCurve(fx.plot, QStringLiteral("PV model (%1)").arg(analysis::methodName(ModelMethod::Tangent))));
    QGuiApplication::clipboard()->setText(QString());
    child<QPushButton>(fx.panel, "copyResultsButton")->click();
    QVERIFY(!QGuiApplication::clipboard()->text().contains(QStringLiteral("(used for tuning)")));

    // Without a valid result the compared rows show dashes.
    smith->setChecked(true);
    fx.plot.cursors()->clear();
    QVERIFY(!table_->isHidden());
    QCOMPARE(cell(table_, 1, 1), QStringLiteral(u"—"));
    QCOMPARE(cell(table_, 1, 3), QStringLiteral(u"—"));
}

void TstAnalysisPanel::compareNormalisedAndSelected()
{
    Fx fx;
    auto *table_ = table(fx.panel, "compareTable");
    // A loaded list is put in order, without Custom and duplicates.
    fx.apply([](AnalysisSettings &a) {
        a.compareMethods = {ModelMethod::Tangent, ModelMethod::Custom, ModelMethod::Smith,
                            ModelMethod::Smith};
    });
    QVERIFY(fx.panel.settings().compareMethods
            == (QList<ModelMethod>{ModelMethod::Smith, ModelMethod::Tangent}));
    QVERIFY(child<QCheckBox>(fx.panel, "compareSmithCheck")->isChecked());
    QVERIFY(child<QCheckBox>(fx.panel, "compareTangentCheck")->isChecked());
    QVERIFY(!child<QCheckBox>(fx.panel, "compareSundaresanCheck")->isChecked());
    QCOMPARE(table_->rowCount(), 3);

    // The selected method is not compared with itself, and its own box is hidden.
    auto *method = child<QComboBox>(fx.panel, "methodCombo");
    method->setCurrentIndex(method->findData(static_cast<int>(ModelMethod::Smith)));
    QVERIFY(!child<QCheckBox>(fx.panel, "compareSmithCheck")->isVisibleTo(&fx.panel));
    QVERIFY(child<QCheckBox>(fx.panel, "compare0632Check")->isVisibleTo(&fx.panel));
    QCOMPARE(table_->rowCount(), 2);
    QVERIFY(cell(table_, 0, 0).contains(QStringLiteral("(used for tuning)")));
    QVERIFY(cell(table_, 0, 0).contains(analysis::methodName(ModelMethod::Smith)));
    QCOMPARE(cell(table_, 1, 0), analysis::methodName(ModelMethod::Tangent));
    QVERIFY(!findCurve(fx.plot, QStringLiteral("PV model (%1)").arg(analysis::methodName(ModelMethod::Smith))));
    QVERIFY(findCurve(fx.plot, QStringLiteral("PV model (%1)").arg(analysis::methodName(ModelMethod::Tangent))));

    // Custom selected: all four may be compared.
    method->setCurrentIndex(method->findData(static_cast<int>(ModelMethod::Custom)));
    QVERIFY(child<QCheckBox>(fx.panel, "compareSmithCheck")->isVisibleTo(&fx.panel));
    QCOMPARE(table_->rowCount(), 3);
    QVERIFY(fx.panel.settings().compareMethods
            == (QList<ModelMethod>{ModelMethod::Smith, ModelMethod::Tangent}));
}

void TstAnalysisPanel::coMovedByItselfCheck()
{
    const QString text = QStringLiteral(
        "The controller output changes after the step: the loop looks closed. Put the controller "
        "in manual for an open-loop test, or use the Closed loop area.");
    {
        Fx clean; // CO steps once and stays
        QVERIFY(clean.panel.results().at(0).valid);
        QVERIFY2(!anyContains(checkTexts(clean.panel), QStringLiteral("loop looks closed")),
                 qPrintable(checkTexts(clean.panel).join('|')));
    }
    // CO ramps after the step (0.2 per s from 5 s after it; dCO = 15): a drift over the window.
    Fx ramp(true, standardTags(), 10.0, 0.0, 0.2);
    const StepResult r = ramp.panel.results().at(0);
    QVERIFY(r.valid && r.deltaCo);
    QVERIFY2(checkTexts(ramp.panel).contains(text), qPrintable(checkTexts(ramp.panel).join('|')));
    // It is the last item.
    QCOMPARE(checkTexts(ramp.panel).last(), text);

    // No CO tag chosen (typed dCO): the check can't run.
    ramp.apply([](AnalysisSettings &a) {
        a.deltaCoTagId = 0;
        a.manualDeltaCo = 10.0;
    });
    QVERIFY(!anyContains(checkTexts(ramp.panel), QStringLiteral("loop looks closed")));
    ramp.apply([](AnalysisSettings &a) { a.deltaCoTagId = kCo; });
    QVERIFY(checkTexts(ramp.panel).contains(text));
    // Cursors that end before the ramp: no drift in the window.
    ramp.setCursors(9.0, 14.0);
    QVERIFY(!anyContains(checkTexts(ramp.panel), QStringLiteral("loop looks closed")));

    // A jump of the CO between two samples after the step (a second step).
    Recorder rec;
    TrendPlot plot;
    AnalysisPanel panel;
    for (int i = 0; i <= 600; ++i) {
        const double t = i * 0.1;
        const double co = t >= 25.0 ? 33.0 : (t >= 10.0 ? 30.0 : 20.0); // a second step at 25 s
        const double pv = t < 11.5 ? 50.0 : 50.0 + 10.0 * (1.0 - std::exp(-(t - 11.5) / 4.0));
        SampleBatch b;
        b.t = t;
        b.samples = {good(kCo, co), good(kPv, pv), good(kOther, pv)};
        rec.append(b);
    }
    const QList<Tag> tags = standardTags();
    plot.setRecorder(&rec);
    plot.setTags(tags);
    plot.refresh();
    panel.setRecorder(&rec);
    panel.setPlot(&plot);
    panel.setTags(tags);
    AnalysisSettings s;
    s.pvTagId = kPv;
    s.setpointTagIds = {kPv};
    s.deltaCoTagId = kCo;
    s.method = ModelMethod::ZeroTo632;
    panel.setSettings(s);
    plot.cursors()->setC1(9.0);
    plot.cursors()->setC2(40.0);
    QVERIFY(panel.results().at(0).valid && panel.results().at(0).deltaCo);
    // dCO = 13, the second step is 3 = 23 % of it: more than 10 %.
    QVERIFY2(anyContains(checkTexts(panel), QStringLiteral("loop looks closed")),
             qPrintable(checkTexts(panel).join('|')));
}

void TstAnalysisPanel::ultimateModeSwitch()
{
    Fx fx;
    auto *open = child<QToolButton>(fx.panel, "openLoopButton");
    auto *closed = child<QToolButton>(fx.panel, "closedLoopButton");
    auto *ultimate = child<QToolButton>(fx.panel, "ultimateButton");
    auto *stack = child<QStackedWidget>(fx.panel, "modeStack");
    QWidget *ultimatePage = child<QWidget>(fx.panel, "ultimatePage");
    QWidget *modeSwitch = child<QWidget>(fx.panel, "modeSwitch");
    QVERIFY(ultimate && ultimatePage && modeSwitch->isAncestorOf(ultimate));
    QCOMPARE(ultimate->text(), QStringLiteral("Ultimate test"));
    QVERIFY(ultimate->isCheckable() && !ultimate->isChecked());
    QCOMPARE(stack->indexOf(ultimatePage), 2);

    const AnalysisSettings before = fx.panel.settings();
    const qsizetype resultCount = fx.panel.results().size();
    QSignalSpy changed(&fx.panel, &AnalysisPanel::settingsChanged);
    QSignalSpy recomputed(&fx.panel, &AnalysisPanel::resultsChanged);
    ultimate->click();
    QCOMPARE(changed.count(), 1);
    QCOMPARE(recomputed.count(), 0); // only the page and the overlays change
    QVERIFY(fx.panel.settings().mode == AnalysisMode::Ultimate);
    QVERIFY(ultimate->isChecked() && !open->isChecked() && !closed->isChecked());
    QCOMPARE(stack->currentWidget(), ultimatePage);
    QCOMPARE(fx.panel.settings().pvTagId, before.pvTagId);
    QCOMPARE(fx.panel.results().size(), resultCount);
    ultimate->click(); // already selected: nothing
    QCOMPARE(changed.count(), 1);
    // The stack is as tall as the shown page.
    QCoreApplication::processEvents(); // the layout request
    QVERIFY(stack->layout()->sizeHint().height() <= ultimatePage->sizeHint().height());
    // The other buttons switch away from it, once each.
    closed->click();
    QCOMPARE(changed.count(), 2);
    QVERIFY(!ultimate->isChecked() && closed->isChecked());
    ultimate->click();
    open->click();
    QCOMPARE(changed.count(), 4);
    QVERIFY(open->isChecked() && !ultimate->isChecked());
    QCOMPARE(stack->currentWidget(), child<QWidget>(fx.panel, "openLoopPage"));
    // setSettings selects the mode without emitting.
    fx.apply([](AnalysisSettings &a) { a.mode = AnalysisMode::Ultimate; });
    QCOMPARE(changed.count(), 4);
    QVERIFY(ultimate->isChecked() && !open->isChecked());
    QCOMPARE(stack->currentWidget(), ultimatePage);
    fx.apply([](AnalysisSettings &a) { a.mode = AnalysisMode::OpenLoop; });
    QCOMPARE(changed.count(), 4);
    QVERIFY(open->isChecked() && !ultimate->isChecked());
    // The ultimate settings round-trip.
    fx.apply([](AnalysisSettings &a) {
        a.ultimate.test = UltimateTest::Relay;
        a.ultimate.relayAmplitude = 7.5;
        a.ultimate.relayHysteresis = 0.25;
        a.ultimate.rule = UltimateRule::TyreusLuyben;
        a.ultimate.kuTyped = 2.5;
    });
    QCOMPARE(fx.panel.settings().ultimate.relayAmplitude, 7.5);
    QCOMPARE(fx.panel.settings().ultimate.relayHysteresis, 0.25);
    QVERIFY(fx.panel.settings().ultimate.rule == UltimateRule::TyreusLuyben);
    QVERIFY(fx.panel.settings().ultimate.test == UltimateTest::Relay);
    QCOMPARE(fx.panel.settings().ultimate.kuTyped, 2.5);
}

void TstAnalysisPanel::ultimateModeHintAndButtons()
{
    Fx fx(false);
    auto *hint = child<QLabel>(fx.panel, "hintLabel");
    auto *find = child<QPushButton>(fx.panel, "findStepButton");
    auto *exportButton = child<QPushButton>(fx.panel, "exportButton");
    auto *copy = child<QPushButton>(fx.panel, "copyResultsButton");
    fx.apply([](AnalysisSettings &a) {
        a.mode = AnalysisMode::Ultimate;
    });
    QCOMPARE(hint->text(), QStringLiteral("Choose the process value (PV) in step 1."));
    fx.apply([](AnalysisSettings &a) {
        a.pvTagId = kPv;
        a.deltaCoTagId = kCo;
    });
    QVERIFY(!fx.plot.cursors()->hasC1());
    QVERIFY2(hint->text().contains(QStringLiteral("C1 and C2 around at least three full oscillations")),
             qPrintable(hint->text()));
    // Find step is disabled although a CO tag and a PV are chosen.
    QVERIFY(!find->isEnabled());
    QVERIFY(!find->toolTip().isEmpty());
    fx.apply([](AnalysisSettings &a) { a.mode = AnalysisMode::OpenLoop; });
    QVERIFY(find->isEnabled());
    QVERIFY(hint->text().startsWith(QStringLiteral("Place C1 just before the step")));

    // A step response has no oscillation: the page's error is the hint, Copy is disabled.
    fx.apply([](AnalysisSettings &a) { a.mode = AnalysisMode::Ultimate; });
    fx.setCursors(9.0, 40.0);
    QVERIFY(!hint->text().isEmpty());
    QVERIFY2(hint->text().contains(QStringLiteral("oscillation")), qPrintable(hint->text()));
    QVERIFY(!find->isEnabled());
    QVERIFY(!copy->isEnabled());
    QVERIFY(!exportButton->isEnabled());
    QVERIFY(exportButton->toolTip().contains(QStringLiteral("covers the open-loop results")));
    QVERIFY(fx.panel.readoutText().isEmpty());
    // Back in Open loop mode the open-loop copy and export work again.
    child<QToolButton>(fx.panel, "openLoopButton")->click();
    QVERIFY(copy->isEnabled() && exportButton->isEnabled());
    QVERIFY(exportButton->toolTip().isEmpty());
    QVERIFY(find->isEnabled());
}

void TstAnalysisPanel::integratingContext()
{
    Fx fx;
    QVERIFY(!fx.panel.m_ctx->integrating.has_value()); // self-regulating by default
    fx.apply([](AnalysisSettings &a) { a.processType = ProcessType::Integrating; });
    QVERIFY(fx.panel.m_ctx->integrating.has_value());
    QCOMPARE(fx.panel.m_ctx->integrating->tagId, kPv);
    fx.apply([](AnalysisSettings &a) { a.processType = ProcessType::SelfRegulating; });
    QVERIFY(!fx.panel.m_ctx->integrating.has_value());
    // Integrating, but without a PV or without a cursor: none.
    fx.apply([](AnalysisSettings &a) { a.processType = ProcessType::Integrating; });
    QVERIFY(fx.panel.m_ctx->integrating.has_value());
    fx.plot.cursors()->clear();
    QVERIFY(!fx.panel.m_ctx->integrating.has_value());
    fx.setCursors(9.0, 40.0);
    QVERIFY(fx.panel.m_ctx->integrating.has_value());
    fx.apply([](AnalysisSettings &a) { a.pvTagId = 0; });
    QVERIFY(!fx.panel.m_ctx->integrating.has_value());
}

void TstAnalysisPanel::integratingModeButtonsAndHint()
{
    Fx fx;
    auto *hint = child<QLabel>(fx.panel, "hintLabel");
    auto *exportButton = child<QPushButton>(fx.panel, "exportButton");
    auto *copy = child<QPushButton>(fx.panel, "copyResultsButton");
    QVERIFY(exportButton->isEnabled());
    QVERIFY(copy->isEnabled());
    fx.apply([](AnalysisSettings &a) { a.processType = ProcessType::Integrating; });
    const auto &ir = fx.panel.m_ctx->integrating;
    QVERIFY(ir.has_value());
    // The CSV holds the self-regulating numbers: disabled while Integrating, with a tooltip.
    QVERIFY(!exportButton->isEnabled());
    QVERIFY(exportButton->toolTip().contains(QStringLiteral("integrating numbers")));
    // Copy and the hint follow the integrating result.
    QCOMPARE(copy->isEnabled(), ir->valid);
    if (!ir->valid) {
        QVERIFY(!ir->error.isEmpty());
        QCOMPARE(hint->text(), ir->error);
        QVERIFY(fx.panel.readoutText().isEmpty());
        // The kept table can still be copied.
        fx.apply([](AnalysisSettings &a) {
            KeptResult k;
            k.label = QStringLiteral("Step 1");
            k.processType = ProcessType::SelfRegulating;
            k.pvAtStart = 20.0;
            k.deltaCo = 10.0;
            k.gain = 1.0;
            k.deadTimeS = 2.0;
            k.timeConstantS = 5.0;
            a.keptResults = {k};
        });
        QVERIFY(copy->isEnabled());
        QGuiApplication::clipboard()->setText(QString());
        copy->click();
        QVERIFY(QGuiApplication::clipboard()->text().contains(QStringLiteral("Step 1")));
        QVERIFY(!QGuiApplication::clipboard()->text().contains(QStringLiteral("Controller")));
    } else {
        QVERIFY(!fx.panel.readoutText().startsWith(u'\n'));
    }
    fx.apply([](AnalysisSettings &a) { a.processType = ProcessType::SelfRegulating; });
    QVERIFY(exportButton->isEnabled());
    QVERIFY(exportButton->toolTip().isEmpty());
}

void TstAnalysisPanel::reportApiOpenLoop()
{
    Fx fx;
    QCOMPARE(fx.panel.areaName(), QStringLiteral("Open loop"));
    using Kind = LabReportSection::Kind;
    QCOMPARE(fx.panel.availableReportKinds(),
             (QList<Kind>{Kind::Settings, Kind::Results, Kind::Checks, Kind::Tuning, Kind::Kept}));
    fx.apply([](AnalysisSettings &a) { a.mode = AnalysisMode::ClosedLoop; });
    QCOMPARE(fx.panel.areaName(), QStringLiteral("Closed loop"));
    QCOMPARE(fx.panel.availableReportKinds(),
             (QList<Kind>{Kind::Settings, Kind::Checks, Kind::Performance}));
    fx.apply([](AnalysisSettings &a) { a.mode = AnalysisMode::Ultimate; });
    QCOMPARE(fx.panel.areaName(), QStringLiteral("Ultimate test"));
    QCOMPARE(fx.panel.availableReportKinds(),
             (QList<Kind>{Kind::Settings, Kind::Results, Kind::Checks, Kind::Tuning}));
}

namespace {

/// A step test through the panel: rows are appended by hand, the assistant ticked once a second.
struct StepFx {
    Recorder rec;
    TrendPlot plot;
    AnalysisPanel panel;
    double t = 0.0;
    double co = 20.0;
    double pv = 50.0;

    explicit StepFx(bool writableCo = true)
    {
        QList<Tag> tags = standardTags();
        tags[0].writable = writableCo;
        plot.setRecorder(&rec);
        plot.setTags(tags);
        panel.setRecorder(&rec);
        panel.setPlot(&plot);
        panel.setTags(tags);
        AnalysisSettings s;
        s.pvTagId = kPv;
        s.setpointTagIds = {kPv};
        s.deltaCoTagId = kCo;
        panel.setSettings(s);
        panel.stepAssistant()->setWriter([this](TagId, double value) -> quint64 {
            co = value;
            return 1;
        });
    }
    void run(double seconds)
    {
        const int rows = int(std::lround(seconds * 10));
        for (int i = 1; i <= rows; ++i) {
            t += 0.1;
            pv += (50.0 + (co - 20.0) - pv) * (1.0 - std::exp(-0.1 / 4.0));
            SampleBatch b;
            b.t = t;
            b.samples = {good(kCo, co), good(kPv, pv), good(kOther, 1.0)};
            rec.append(b);
            if (i % 10 == 0 || i == rows) {
                panel.refresh();
                panel.stepAssistant()->tick();
            }
        }
    }
};

} // namespace

void TstAnalysisPanel::stepTestButton()
{
    Fx fx(false);
    auto *button = child<QPushButton>(fx.panel, "stepTestButton");
    StepAssistant *assistant = fx.panel.stepAssistant();
    QVERIFY(button && assistant);
    QCOMPARE(button->text(), QStringLiteral("Step test..."));
    QVERIFY(!assistant->isVisibleTo(&fx.panel));
    QVERIFY(!button->isEnabled());
    QCOMPARE(button->toolTip(), assistant->missing());
    QVERIFY(button->toolTip().startsWith(QStringLiteral("Choose the PV")));
    fx.apply([](AnalysisSettings &a) {
        a.pvTagId = kPv;
        a.deltaCoTagId = kCo;
    });
    QCOMPARE(button->toolTip(), QStringLiteral("Connect first."));
    assistant->setConnected(true);
    QVERIFY(button->isEnabled());
    QVERIFY(button->toolTip().startsWith(QStringLiteral("Guides you")));

    button->click();
    QCOMPARE(assistant->stage(), StepAssistant::Stage::Prepare);
    QVERIFY(assistant->isVisibleTo(&fx.panel));
    QVERIFY(!button->isEnabled());
    QCOMPARE(button->toolTip(), QStringLiteral("A step test is running below."));
    assistant->stop();
    QVERIFY(button->isEnabled());
    QVERIFY(!assistant->isVisibleTo(&fx.panel));

    // Open loop only.
    child<QToolButton>(fx.panel, "closedLoopButton")->click();
    QVERIFY(!button->isEnabled());
    QVERIFY(button->toolTip().contains(QStringLiteral("Open loop")));
    child<QToolButton>(fx.panel, "openLoopButton")->click();
    QVERIFY(button->isEnabled());

    // Removing the CO tag ends a test through the panel.
    button->click();
    QSignalSpy messages(assistant, &StepAssistant::message);
    QList<Tag> tags = standardTags();
    tags.removeFirst();
    fx.panel.setTags(tags);
    QCOMPARE(assistant->stage(), StepAssistant::Stage::Idle);
    QCOMPARE(messages.count(), 1);
    QVERIFY(!button->isEnabled());
}

void TstAnalysisPanel::stepTestSetsCursorsAndResults()
{
    StepFx fx;
    StepAssistant *assistant = fx.panel.stepAssistant();
    assistant->setConnected(true);
    fx.run(20);
    QSignalSpy interacted(fx.plot.cursors(), &PlotCursors::interacted);
    child<QPushButton>(fx.panel, "stepTestButton")->click();
    child<QDoubleSpinBox>(*assistant, "newValueSpin")->setValue(30.0);
    child<QPushButton>(*assistant, "writeButton")->click();
    fx.run(2);
    QCOMPARE(assistant->stage(), StepAssistant::Stage::Watching);
    // The strip does not make the dock any wider.
    QVERIFY(assistant->minimumSizeHint().width()
            <= child<QGroupBox>(fx.panel, "signalsGroup")->minimumSizeHint().width());
    QVERIFY(fx.plot.cursors()->hasC1() && !fx.plot.cursors()->hasC2());
    QVERIFY(std::abs(fx.plot.cursors()->c1() - 20.0) < 0.05);
    fx.run(60);
    QCOMPARE(assistant->stage(), StepAssistant::Stage::Ready);
    child<QPushButton>(*assistant, "placeC2Button")->click();
    QCOMPARE(assistant->stage(), StepAssistant::Stage::Done);
    QVERIFY(std::abs(fx.plot.cursors()->c2() - fx.t) < 0.05);
    QCOMPARE(interacted.count(), 0); // the trend keeps running
    QCOMPARE(fx.panel.results().size(), 1);
    QVERIFY(fx.panel.results().at(0).valid);
    QVERIFY(table(fx.panel, "resultsTable")->rowCount() > 0);
    QVERIFY(child<QPushButton>(fx.panel, "stepTestButton")->isEnabled());

    // Moving a cursor by hand is allowed and changes nothing in the strip.
    fx.plot.cursors()->setC2(40.0);
    QCOMPARE(assistant->stage(), StepAssistant::Stage::Done);
}

void TstAnalysisPanel::stepTestStopsOnModeChangeAndReset()
{
    StepFx fx;
    StepAssistant *assistant = fx.panel.stepAssistant();
    assistant->setConnected(true);
    fx.run(20);
    assistant->start();
    child<QToolButton>(fx.panel, "ultimateButton")->click();
    QCOMPARE(assistant->stage(), StepAssistant::Stage::Idle);
    child<QToolButton>(fx.panel, "openLoopButton")->click();

    // A mode set by loading a project stops it too.
    assistant->start();
    AnalysisSettings s = fx.panel.settings();
    s.mode = AnalysisMode::ClosedLoop;
    fx.panel.setSettings(s);
    QCOMPARE(assistant->stage(), StepAssistant::Stage::Idle);
    s.mode = AnalysisMode::OpenLoop;
    fx.panel.setSettings(s);

    assistant->start();
    QSignalSpy messages(assistant, &StepAssistant::message);
    fx.rec.clear();
    fx.panel.resetData();
    QCOMPARE(assistant->stage(), StepAssistant::Stage::Idle);
    QCOMPARE(messages.count(), 1);

    assistant->start();
    child<QComboBox>(fx.panel, "processTypeCombo")->setCurrentIndex(1);
    QCOMPARE(assistant->stage(), StepAssistant::Stage::Idle);
}

void TstAnalysisPanel::stepTestUsesTheCoRange()
{
    StepFx fx(false);
    fx.panel.stepAssistant()->setConnected(true);
    AnalysisSettings s = fx.panel.settings();
    s.coRangeMin = 0.0;
    s.coRangeMax = 1000.0; // 1 % is 10
    fx.panel.setSettings(s);
    fx.run(20);
    fx.panel.stepAssistant()->start();
    fx.run(3);
    fx.co = 25.0;
    fx.run(6);
    QCOMPARE(fx.panel.stepAssistant()->stage(), StepAssistant::Stage::Prepare);
    fx.co = 45.0;
    fx.run(4);
    QCOMPARE(fx.panel.stepAssistant()->stage(), StepAssistant::Stage::Watching);
}

QTEST_MAIN(TstAnalysisPanel)
#include "tst_analysispanel.moc"
