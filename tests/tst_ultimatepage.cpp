#include "AnalysisPanel.h"
#include "LabReport.h"
#include "PidForm.h"
#include "PlotCursors.h"
#include "Recorder.h"
#include "SampleBatch.h"
#include "StepAnalysis.h"
#include "Tag.h"
#include "TrendPlot.h"
#include "Tuning.h"
#include "UltimateAnalysis.h"
#include "UltimatePage.h"

#include <qwt_plot.h>
#include <qwt_plot_curve.h>
#include <qwt_plot_item.h>
#include <qwt_plot_marker.h>
#include <qwt_text.h>

#include <QClipboard>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QGroupBox>
#include <QGuiApplication>
#include <QLabel>
#include <QListWidget>
#include <QPen>
#include <QPushButton>
#include <QSignalSpy>
#include <QStackedWidget>
#include <QTableWidget>
#include <QToolButton>
#include <QtTest>

#include <cmath>
#include <functional>

using namespace mb;

namespace {

constexpr TagId kCo = 1;
constexpr TagId kPv = 2;
constexpr double kPi = 3.14159265358979323846;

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

QList<Tag> standardTags(const QString &pvName = QStringLiteral("PV"))
{
    return {
        makeTag(kCo, QStringLiteral("CO"), QStringLiteral("%"), QStringLiteral("#ff0000")),
        makeTag(kPv, pvName, QStringLiteral("degC"), QStringLiteral("#0000ff")),
    };
}

using Fn = std::function<double(double)>;

void fill(Recorder &rec, double tEnd, const Fn &pv, const Fn &co)
{
    for (int i = 0; i <= int(std::lround(tEnd / 0.1)); ++i) {
        const double t = i * 0.1;
        SampleBatch b;
        b.t = t;
        b.samples = {good(kCo, co(t)), good(kPv, pv(t))};
        rec.append(b);
    }
}

/// PV = 50 + amp sin(2 pi t / 40): maxima at 10, 50, 90, ... (on the sample grid).
Fn sine(double amp)
{
    return [amp](double t) { return 50.0 + amp * std::sin(2.0 * kPi * t / 40.0); };
}

/// Relay output: 50 +- d, switching with the PV.
Fn square(double mid, double d)
{
    return [mid, d](double t) { return mid + (std::sin(2.0 * kPi * t / 40.0) >= 0.0 ? d : -d); };
}

template<class T>
T *child(QWidget &w, const char *name)
{
    return w.findChild<T *>(QLatin1String(name));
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

QString g4(double v)
{
    return QString::number(v, 'g', 4);
}

struct Options {
    bool relay = false;
    double amp = 2.75;
    double d = 10.0;
    Fn pv;
    Fn co;
    double c1 = 0.0;
    double c2 = 200.0;
    QString pvName = QStringLiteral("PV");
    bool coTag = true;
};

/// Recorder + plot + panel in Ultimate mode around a synthetic oscillation (period 40 s).
struct Fx {
    Recorder rec;
    TrendPlot plot;
    AnalysisPanel panel;

    explicit Fx(const Options &o = {})
    {
        fill(rec, 200.0, o.pv ? o.pv : sine(o.amp), o.co ? o.co : square(50.0, o.d));
        const QList<Tag> tags = standardTags(o.pvName);
        plot.setRecorder(&rec);
        plot.setTags(tags);
        plot.refresh();
        panel.setRecorder(&rec);
        panel.setPlot(&plot);
        panel.setTags(tags);
        AnalysisSettings s;
        s.pvTagId = kPv;
        s.setpointTagIds = {kPv};
        s.deltaCoTagId = o.coTag ? kCo : 0;
        s.mode = AnalysisMode::Ultimate;
        s.ultimate.test = o.relay ? UltimateTest::Relay : UltimateTest::SustainedOscillation;
        s.ultimate.kuTyped = 3.0;
        panel.setSettings(s);
        setCursors(o.c1, o.c2);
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
    UltimatePage *page() { return static_cast<UltimatePage *>(child<QWidget>(panel, "ultimatePage")); }
    QTableWidget *results() { return child<QTableWidget>(panel, "ultimateResultsTable"); }
    QTableWidget *tuning() { return child<QTableWidget>(panel, "ultimateTuningTable"); }
    QStringList checks()
    {
        QStringList out;
        auto *list = child<QListWidget>(panel, "ultimateChecksList");
        for (int i = 0; i < list->count(); ++i)
            out << list->item(i)->text();
        return out;
    }
};

bool anyContains(const QStringList &list, const QString &part)
{
    for (const QString &s : list) {
        if (s.contains(part))
            return true;
    }
    return false;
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

QStringList allMarkerLabels(TrendPlot &plot)
{
    QStringList out;
    const QwtPlotItemList items = plot.plot()->itemList(QwtPlotItem::Rtti_PlotMarker);
    for (QwtPlotItem *item : items)
        out << static_cast<QwtPlotMarker *>(item)->label().text();
    return out;
}

} // namespace

class TstUltimatePage : public QObject
{
    Q_OBJECT
private slots:
    void structure();
    void sustainedResults();
    void relayResults();
    void relayHysteresisAndTypedAmplitude();
    void noOutputCheck();
    void checksFromResult();
    void checkSentencesAreCreated();
    void resultErrorAndEmptyTables();
    void tuningIdealForm();
    void tuningSeriesAndPb();
    void tuningNotDefinedRows();
    void percentRows();
    void gainInUseSpin();
    void userEdits();
    void overlays();
    void copyAndReadout();
    void reportSections();
};

void TstUltimatePage::structure()
{
    Fx fx;
    QWidget *page = fx.page();
    QVERIFY(page);
    auto *stack = child<QStackedWidget>(fx.panel, "modeStack");
    QCOMPARE(stack->currentWidget(), page);
    for (const char *name : {"ultimateTestGroup", "ultimateResultsGroup", "ultimateTuningGroup"})
        QVERIFY2(page->isAncestorOf(child<QWidget>(fx.panel, name)), name);
    QCOMPARE(child<QGroupBox>(fx.panel, "ultimateTestGroup")->title(), QStringLiteral("3. Test"));
    QCOMPARE(child<QGroupBox>(fx.panel, "ultimateResultsGroup")->title(), QStringLiteral("4. Results"));
    QCOMPARE(child<QGroupBox>(fx.panel, "ultimateTuningGroup")->title(), QStringLiteral("5. Tuning"));
    auto *test = child<QComboBox>(fx.panel, "ultimateTestCombo");
    QCOMPARE(test->count(), 2);
    QCOMPARE(test->itemText(0), QStringLiteral("Sustained oscillation"));
    QCOMPARE(test->itemText(1), QStringLiteral("Relay test"));
    QCOMPARE(child<QComboBox>(fx.panel, "ultimateRuleCombo")->count(), 4);

    // Sustained: the gain in use; relay: d and h.
    auto *ku = child<QDoubleSpinBox>(fx.panel, "kuSpin");
    auto *d = child<QDoubleSpinBox>(fx.panel, "relayAmplitudeSpin");
    auto *h = child<QDoubleSpinBox>(fx.panel, "relayHysteresisSpin");
    QVERIFY(ku && d && h);
    QVERIFY(!ku->isHidden() && d->isHidden() && h->isHidden());
    QCOMPARE(d->specialValueText(), QStringLiteral("From the CO"));
    QCOMPARE(ku->value(), 3.0);
    fx.apply([](AnalysisSettings &a) { a.ultimate.test = UltimateTest::Relay; });
    QVERIFY(ku->isHidden() && !d->isHidden() && !h->isHidden());
}

void TstUltimatePage::sustainedResults()
{
    Fx fx;
    QTableWidget *t = fx.results();
    const UltimateResult &r = fx.page()->m_result;
    QVERIFY(r.valid);
    QCOMPARE(r.cycles, 4);
    QCOMPARE(t->columnCount(), 2);
    QCOMPARE(t->horizontalHeaderItem(0)->text(), QStringLiteral("Quantity"));
    QCOMPARE(t->horizontalHeaderItem(1)->text(), QStringLiteral("Value"));
    QCOMPARE(cell(t, rowOf(t, QStringLiteral("Ku")), 1), QStringLiteral("3 %/degC"));
    QVERIFY(cell(t, rowOf(t, QStringLiteral("Pu")), 1).startsWith(QStringLiteral("40")));
    QVERIFY(cell(t, rowOf(t, QStringLiteral("Pu")), 1).endsWith(QStringLiteral(" s")));
    QCOMPARE(cell(t, rowOf(t, QStringLiteral("Cycles")), 1), QStringLiteral("4"));
    QCOMPARE(cell(t, rowOf(t, QStringLiteral("Amplitude a")), 1), QStringLiteral("2.75 degC"));
    QVERIFY(cell(t, rowOf(t, QStringLiteral("Amplitude trend")), 1).startsWith(QStringLiteral("Sustained")));
    // No Ku (%/%) without ranges, no relay row for the sustained test.
    QCOMPARE(rowOf(t, QStringLiteral("Ku (%/%)")), -1);
    QCOMPARE(rowOf(t, QStringLiteral("Relay amplitude d")), -1);
    QVERIFY(fx.checks().isEmpty());
    QVERIFY(child<QListWidget>(fx.panel, "ultimateChecksList")->isHidden());

    // Every cell has a tooltip.
    for (int r2 = 0; r2 < t->rowCount(); ++r2) {
        QVERIFY(!t->item(r2, 0)->toolTip().isEmpty());
        QVERIFY(!t->item(r2, 1)->toolTip().isEmpty());
    }
    const QString kuTip = t->item(rowOf(t, QStringLiteral("Ku")), 1)->toolTip();
    QVERIFY(kuTip.contains(QStringLiteral("gain in use")));
    const QString puTip = t->item(rowOf(t, QStringLiteral("Pu")), 1)->toolTip();
    QVERIFY(puTip.contains(QStringLiteral("mean")));
    QVERIFY(puTip.contains(QStringLiteral("5 maxima")));
    const QString aTip = t->item(rowOf(t, QStringLiteral("Amplitude a")), 1)->toolTip();
    QVERIFY2(aTip.contains(QStringLiteral("a = 5.5 / 2 = 2.75 degC")), qPrintable(aTip));
    const QString trendTip = t->item(rowOf(t, QStringLiteral("Amplitude trend")), 1)->toolTip();
    QVERIFY(trendTip.contains(QStringLiteral("last peak-to-peak / first peak-to-peak")));
}

void TstUltimatePage::relayResults()
{
    Options o;
    o.relay = true;
    Fx fx(o);
    QTableWidget *t = fx.results();
    const double ku = 4.0 * 10.0 / (kPi * 2.75);
    QCOMPARE(cell(t, rowOf(t, QStringLiteral("Ku")), 1), g4(ku) + QStringLiteral(" %/degC"));
    QCOMPARE(cell(t, rowOf(t, QStringLiteral("Relay amplitude d")), 1), QStringLiteral("10 %"));
    const QString tip = t->item(rowOf(t, QStringLiteral("Ku")), 1)->toolTip();
    QVERIFY2(tip.contains(QStringLiteral("Ku = 4 d / (π a)")), qPrintable(tip));
    QVERIFY2(tip.contains(QStringLiteral("Ku = 4 × 10 / (π × 2.75) = ") + g4(ku)), qPrintable(tip));
    QVERIFY2(tip.contains(QStringLiteral("10-20 %")), qPrintable(tip));
    QVERIFY(tip.contains(QStringLiteral("approximate")));
    const QString dTip = t->item(rowOf(t, QStringLiteral("Relay amplitude d")), 1)->toolTip();
    QVERIFY2(dTip.contains(QStringLiteral("(CO max")), qPrintable(dTip));
    QVERIFY(fx.checks().isEmpty());
}

void TstUltimatePage::relayHysteresisAndTypedAmplitude()
{
    Options o;
    o.relay = true;
    Fx fx(o);
    fx.apply([](AnalysisSettings &a) {
        a.ultimate.relayHysteresis = 1.0;
        a.ultimate.relayAmplitude = 8.0;
    });
    QTableWidget *t = fx.results();
    const double ku = 4.0 * 8.0 / (kPi * std::sqrt(2.75 * 2.75 - 1.0));
    QCOMPARE(cell(t, rowOf(t, QStringLiteral("Ku")), 1), g4(ku) + QStringLiteral(" %/degC"));
    QCOMPARE(cell(t, rowOf(t, QStringLiteral("Relay amplitude d")), 1), QStringLiteral("8 %"));
    const QString tip = t->item(rowOf(t, QStringLiteral("Ku")), 1)->toolTip();
    QVERIFY2(tip.contains(QStringLiteral("√(a² − h²)")), qPrintable(tip));
    QVERIFY2(tip.contains(QStringLiteral("= ") + g4(ku)), qPrintable(tip));
    const QString dTip = t->item(rowOf(t, QStringLiteral("Relay amplitude d")), 1)->toolTip();
    QVERIFY(dTip.contains(QStringLiteral("typed")));
}

void TstUltimatePage::noOutputCheck()
{
    Options o;
    o.relay = true;
    o.coTag = false;
    Fx fx(o);
    QVERIFY2(anyContains(fx.checks(), QStringLiteral("the relay amplitude d is unknown. Choose the "
                                                     "controller output (CO) tag in step 1")),
             qPrintable(fx.checks().join('|')));
    QCOMPARE(cell(fx.results(), rowOf(fx.results(), QStringLiteral("Ku")), 1), QStringLiteral("—"));
    QCOMPARE(fx.tuning()->rowCount(), 0); // no Ku: no tuning
    // Typing d fixes it.
    fx.apply([](AnalysisSettings &a) { a.ultimate.relayAmplitude = 10.0; });
    QVERIFY(fx.checks().isEmpty());
    QVERIFY(cell(fx.results(), rowOf(fx.results(), QStringLiteral("Ku")), 1).startsWith(QStringLiteral("4.63")));
    QCOMPARE(fx.tuning()->rowCount(), 3);
}

void TstUltimatePage::checksFromResult()
{
    // Few cycles: one cycle between the cursors.
    {
        Fx fx;
        fx.setCursors(5.0, 60.0);
        QVERIFY2(anyContains(fx.checks(), QStringLiteral("Fewer than three full cycles between the "
                                                         "cursors: Pu is uncertain.")),
                 qPrintable(fx.checks().join('|')));
        QVERIFY(anyContains(fx.checks(), QStringLiteral("Move the cursors to include more cycles.")));
        QVERIFY(!child<QListWidget>(fx.panel, "ultimateChecksList")->isHidden());
    }
    // Growing amplitude.
    {
        Options o;
        o.pv = [](double t) { return 50.0 + (1.0 + t / 50.0) * std::sin(2.0 * kPi * t / 40.0); };
        Fx fx(o);
        QVERIFY2(anyContains(fx.checks(), QStringLiteral("growing")), qPrintable(fx.checks().join('|')));
        QVERIFY(anyContains(fx.checks(), QStringLiteral("Ku is reached when the amplitude stays constant")));
        QVERIFY(cell(fx.results(), rowOf(fx.results(), QStringLiteral("Amplitude trend")), 1)
                    .startsWith(QStringLiteral("Growing")));
    }
    // Decaying amplitude.
    {
        Options o;
        o.pv = [](double t) { return 50.0 + (5.0 - t / 50.0) * std::sin(2.0 * kPi * t / 40.0); };
        Fx fx(o);
        QVERIFY2(anyContains(fx.checks(), QStringLiteral("decaying")), qPrintable(fx.checks().join('|')));
    }
    // Output at its limit (CO range 0..100).
    {
        Options o;
        o.relay = true;
        o.co = square(50.0, 50.0);
        Fx fx(o);
        QVERIFY2(anyContains(fx.checks(), QStringLiteral("limit of its range")),
                 qPrintable(fx.checks().join('|')));
    }
    // Asymmetric: narrow peaks (the PV is above its mean less than 40 % of the time).
    {
        Options o;
        o.pv = [](double t) { return 40.0 + 3.0 * std::exp(2.0 * std::sin(2.0 * kPi * t / 40.0)); };
        Fx fx(o);
        QVERIFY2(anyContains(fx.checks(), QStringLiteral("non-linear valve")),
                 qPrintable(fx.checks().join('|')));
    }
}

void TstUltimatePage::checkSentencesAreCreated()
{
    // Every UltimateCheck has its own plain sentence.
    Fx fx;
    UltimatePage *page = fx.page();
    page->m_analysed = true;
    page->m_result.valid = true;
    page->m_result.checks = {UltimateCheck::FewCycles, UltimateCheck::AmplitudeNotConstant,
                             UltimateCheck::OutputSaturated, UltimateCheck::Asymmetric,
                             UltimateCheck::NoOutput};
    const QStringList s = page->checkSentences();
    QCOMPARE(s.size(), 5);
    QVERIFY(s.at(0).startsWith(QStringLiteral("Fewer than three full cycles")));
    QVERIFY(s.at(1).contains(QStringLiteral("amplitude")));
    QVERIFY(s.at(2).contains(QStringLiteral("limit")));
    QVERIFY(s.at(3).contains(QStringLiteral("offset")) && s.at(3).contains(QStringLiteral("valve")));
    QVERIFY(s.at(4).contains(QStringLiteral("controller output (CO)")));
    QCOMPARE(QSet<QString>(s.begin(), s.end()).size(), 5);
    page->rebuildChecks();
    QCOMPARE(fx.checks(), s);
}

void TstUltimatePage::resultErrorAndEmptyTables()
{
    Options o;
    o.pv = [](double) { return 50.0; }; // flat PV: no oscillation
    Fx fx(o);
    QVERIFY(!fx.page()->m_result.valid);
    QVERIFY(!fx.page()->resultError().isEmpty());
    auto *hint = child<QLabel>(fx.panel, "hintLabel");
    QCOMPARE(hint->text(), fx.page()->resultError());
    QCOMPARE(cell(fx.results(), rowOf(fx.results(), QStringLiteral("Ku")), 1), QStringLiteral("—"));
    QCOMPARE(fx.tuning()->rowCount(), 0);
    QVERIFY(fx.page()->copyText().isEmpty());
    QVERIFY(fx.page()->readoutText().isEmpty());
    QVERIFY(fx.page()->reportSections().isEmpty());
    QVERIFY(fx.panel.readoutText().isEmpty());
    QVERIFY(!child<QPushButton>(fx.panel, "copyResultsButton")->isEnabled());
    QVERIFY(fx.page()->m_overlayItems.isEmpty());
}

void TstUltimatePage::tuningIdealForm()
{
    Fx fx; // Ku = 3, Pu = 40: Ziegler-Nichols closed loop
    QTableWidget *t = fx.tuning();
    QCOMPARE(t->rowCount(), 3);
    QCOMPARE(t->columnCount(), 3);
    QCOMPARE(t->horizontalHeaderItem(0)->text(), QStringLiteral("Kp"));
    QCOMPARE(t->horizontalHeaderItem(1)->text(), QStringLiteral("Ti (s)"));
    QCOMPARE(t->horizontalHeaderItem(2)->text(), QStringLiteral("Td (s)"));
    QCOMPARE(t->verticalHeaderItem(0)->text(), QStringLiteral("P"));
    QCOMPARE(t->verticalHeaderItem(1)->text(), QStringLiteral("PI"));
    QCOMPARE(t->verticalHeaderItem(2)->text(), QStringLiteral("PID"));
    const double pu = *fx.page()->m_result.pu;
    const QList<TuningRow> rows = tuneUltimate(3.0, pu, UltimateRule::ZieglerNichols);
    QCOMPARE(cell(t, 0, 0), g4(*rows.at(0).kp));
    QCOMPARE(cell(t, 1, 0), g4(*rows.at(1).kp));
    QCOMPARE(cell(t, 1, 1), g4(*rows.at(1).ti));
    QCOMPARE(cell(t, 2, 0), g4(*rows.at(2).kp));
    QCOMPARE(cell(t, 2, 1), g4(*rows.at(2).ti));
    QCOMPARE(cell(t, 2, 2), g4(*rows.at(2).td));
    QCOMPARE(cell(t, 2, 0), QStringLiteral("1.8"));
    // Tooltips: the rule's formula, then the numbers.
    const QString tip = t->item(2, 0)->toolTip();
    QVERIFY2(tip.contains(QStringLiteral("Kp = 0.6 × Ku")), qPrintable(tip));
    QVERIFY2(tip.contains(QStringLiteral("Kp = 0.6 × 3 = 1.8 %/degC")) || tip.contains(QStringLiteral("= 1.8")),
             qPrintable(tip));
    QVERIFY(t->item(2, 1)->toolTip().contains(QStringLiteral("Ti = Pu / 2")));
    QVERIFY(t->item(2, 2)->toolTip().contains(QStringLiteral("Td = Pu / 8")));
    QVERIFY(!child<QLabel>(fx.panel, "ultimateTuningNote")->text().isEmpty());
    QVERIFY(child<QLabel>(fx.panel, "ultimateTuningNote")->text().startsWith(QStringLiteral("Ideal (ISA) form")));

    // Rule combo and minutes.
    auto *rule = child<QComboBox>(fx.panel, "ultimateRuleCombo");
    QSignalSpy changed(&fx.panel, &AnalysisPanel::settingsChanged);
    rule->setCurrentIndex(rule->findData(static_cast<int>(UltimateRule::TyreusLuyben)));
    QCOMPARE(changed.count(), 1);
    QVERIFY(fx.panel.settings().ultimate.rule == UltimateRule::TyreusLuyben);
    const QList<TuningRow> tl = tuneUltimate(3.0, pu, UltimateRule::TyreusLuyben);
    QCOMPARE(cell(t, 2, 0), g4(*tl.at(2).kp));
    fx.apply([](AnalysisSettings &a) { a.timeInMinutes = true; });
    QCOMPARE(t->horizontalHeaderItem(1)->text(), QStringLiteral("Ti (min)"));
    QCOMPARE(cell(t, 2, 1), g4(*tl.at(2).ti / 60.0));
}

void TstUltimatePage::tuningSeriesAndPb()
{
    Fx fx;
    QTableWidget *t = fx.tuning();
    const double pu = *fx.page()->m_result.pu;
    // Series: Ti = Pu / 2, Td = Pu / 8, r = 1 - 4 Td / Ti = 0.
    fx.apply([](AnalysisSettings &a) { a.controller.form = PidForm::Series; });
    QCOMPARE(t->horizontalHeaderItem(0)->text(), QStringLiteral("Kc'"));
    QCOMPARE(t->horizontalHeaderItem(1)->text(), QStringLiteral("Ti' (s)"));
    QCOMPARE(t->horizontalHeaderItem(2)->text(), QStringLiteral("Td' (s)"));
    QCOMPARE(cell(t, 2, 0), g4(1.8 * 0.5));
    QCOMPARE(cell(t, 2, 1), g4(pu / 2.0 * 0.5));
    QCOMPARE(cell(t, 2, 2), g4(pu / 2.0 * 0.5));
    QVERIFY(t->item(2, 0)->toolTip().contains(QStringLiteral("Kc' = Kp (1 + √r) / 2")));
    QVERIFY(t->item(2, 0)->toolTip().contains(QStringLiteral("Kp = 0.6 × Ku")));
    QVERIFY(child<QLabel>(fx.panel, "ultimateTuningNote")->text().contains(
        QStringLiteral("Converted from the ideal form.")));

    // Parallel.
    fx.apply([](AnalysisSettings &a) { a.controller.form = PidForm::Parallel; });
    QVERIFY(t->horizontalHeaderItem(1)->text().startsWith(QStringLiteral("Ki")));
    QCOMPARE(cell(t, 2, 1), g4(1.8 / (pu / 2.0)));
    QCOMPARE(cell(t, 2, 2), g4(1.8 * pu / 8.0));

    // PB without the ranges: the reason across the row; with them the PB.
    fx.apply([](AnalysisSettings &a) {
        a.controller.form = PidForm::Ideal;
        a.controller.gain = GainUnit::ProportionalBand;
    });
    QVERIFY2(cell(t, 2, 0).contains(QStringLiteral("proportional band needs")), qPrintable(cell(t, 2, 0)));
    QCOMPARE(t->columnSpan(2, 0), 3);
    fx.apply([](AnalysisSettings &a) {
        a.pvRangeMin = 0.0;
        a.pvRangeMax = 100.0;
        a.coRangeMin = 0.0;
        a.coRangeMax = 100.0;
    });
    QCOMPARE(t->horizontalHeaderItem(0)->text(), QStringLiteral("PB (%)"));
    QCOMPARE(cell(t, 2, 0), g4(100.0 / 1.8));
    QCOMPARE(t->columnCount(), 3); // PB is already the percent form: no Kp (%/%) column

    // Repeats per minute.
    fx.apply([](AnalysisSettings &a) {
        a.controller.gain = GainUnit::Gain;
        a.controller.integral = IntegralUnit::RepeatsPerMinute;
    });
    QCOMPARE(cell(t, 2, 2), g4(60.0 / (pu / 2.0)));
}

void TstUltimatePage::tuningNotDefinedRows()
{
    Fx fx;
    fx.apply([](AnalysisSettings &a) { a.ultimate.rule = UltimateRule::SomeOvershoot; });
    QTableWidget *t = fx.tuning();
    QCOMPARE(t->rowCount(), 3);
    QCOMPARE(cell(t, 0, 0), QStringLiteral("not defined"));
    QCOMPARE(cell(t, 1, 0), QStringLiteral("not defined"));
    QCOMPARE(t->columnSpan(0, 0), 3);
    QVERIFY(!cell(t, 2, 0).isEmpty() && cell(t, 2, 0) != QStringLiteral("not defined"));
    QVERIFY(t->item(0, 0)->toolTip().contains(QStringLiteral("gives no P setting")));
    // Series has no equivalent for Ti < 4 Td (Ti = Pu / 2, Td = Pu / 3).
    fx.apply([](AnalysisSettings &a) { a.controller.form = PidForm::Series; });
    QVERIFY2(cell(t, 2, 0).contains(QStringLiteral("No series equivalent")), qPrintable(cell(t, 2, 0)));
    QCOMPARE(t->columnSpan(2, 0), 3);
}

void TstUltimatePage::percentRows()
{
    Options o;
    o.relay = true;
    Fx fx(o);
    QCOMPARE(fx.tuning()->columnCount(), 3);
    fx.apply([](AnalysisSettings &a) {
        a.pvRangeMin = 0.0;
        a.pvRangeMax = 50.0;
        a.coRangeMin = 0.0;
        a.coRangeMax = 100.0;
    });
    const double ku = 4.0 * 10.0 / (kPi * 2.75);
    QTableWidget *t = fx.results();
    const int row = rowOf(t, QStringLiteral("Ku (%/%)"));
    QVERIFY(row > 0);
    QCOMPARE(cell(t, row, 1), g4(ku * 50.0 / 100.0) + QStringLiteral(" %/%"));
    QVERIFY(t->item(row, 1)->toolTip().contains(QStringLiteral("PV span / CO span")));
    // The tuning table gets the Kp (%/%) column.
    QTableWidget *tt = fx.tuning();
    QCOMPARE(tt->columnCount(), 4);
    QCOMPARE(tt->horizontalHeaderItem(1)->text(), QStringLiteral("Kp (%/%)"));
    const QList<TuningRow> rows = tuneUltimate(ku, *fx.page()->m_result.pu, UltimateRule::ZieglerNichols);
    QCOMPARE(cell(tt, 2, 1), g4(*rows.at(2).kp * 50.0 / 100.0));
}

void TstUltimatePage::gainInUseSpin()
{
    Fx fx;
    auto *ku = child<QDoubleSpinBox>(fx.panel, "kuSpin");
    QSignalSpy changed(&fx.panel, &AnalysisPanel::settingsChanged);
    QCOMPARE(ku->value(), 3.0);
    // The label follows the gain form.
    auto labelText = [&] {
        for (QLabel *l : fx.page()->findChildren<QLabel *>()) {
            if (l->text().startsWith(QStringLiteral("Gain in use")))
                return l->text();
        }
        return QString();
    };
    QCOMPARE(labelText(), QStringLiteral("Gain in use (Kp)"));

    ku->setValue(2.5);
    QCOMPARE(changed.count(), 1);
    QCOMPARE(fx.panel.settings().ultimate.kuTyped, 2.5);
    QCOMPARE(cell(fx.results(), rowOf(fx.results(), QStringLiteral("Ku")), 1), QStringLiteral("2.5 %/degC"));

    // PB: needs the ranges; the spin then types the PB.
    fx.apply([](AnalysisSettings &a) { a.controller.gain = GainUnit::ProportionalBand; });
    QVERIFY(!ku->isEnabled());
    QVERIFY(ku->toolTip().contains(QStringLiteral("proportional band")));
    fx.apply([](AnalysisSettings &a) {
        a.pvRangeMin = 0.0;
        a.pvRangeMax = 100.0;
        a.coRangeMin = 0.0;
        a.coRangeMax = 100.0;
    });
    QVERIFY(ku->isEnabled());
    QCOMPARE(labelText(), QStringLiteral("Gain in use (PB (%))"));
    QVERIFY(qAbs(ku->value() - 40.0) < 1e-6); // 100 / 2.5
    changed.clear();
    ku->setValue(50.0);
    QCOMPARE(changed.count(), 1);
    QVERIFY(qAbs(fx.panel.settings().ultimate.kuTyped - 2.0) < 1e-9);

    // Form: Parallel shows the same gain.
    fx.apply([](AnalysisSettings &a) {
        a.controller.gain = GainUnit::Gain;
        a.controller.form = PidForm::Parallel;
    });
    QCOMPARE(ku->value(), 2.0);
}

void TstUltimatePage::userEdits()
{
    Fx fx;
    QSignalSpy changed(&fx.panel, &AnalysisPanel::settingsChanged);
    auto *test = child<QComboBox>(fx.panel, "ultimateTestCombo");
    test->setCurrentIndex(1);
    QCOMPARE(changed.count(), 1);
    QVERIFY(fx.panel.settings().ultimate.test == UltimateTest::Relay);
    QVERIFY(child<QDoubleSpinBox>(fx.panel, "kuSpin")->isHidden());
    QVERIFY(!child<QDoubleSpinBox>(fx.panel, "relayAmplitudeSpin")->isHidden());
    QVERIFY(fx.results()->rowCount() > 0 && rowOf(fx.results(), QStringLiteral("Relay amplitude d")) >= 0);

    child<QDoubleSpinBox>(fx.panel, "relayAmplitudeSpin")->setValue(6.0);
    QCOMPARE(changed.count(), 2);
    QCOMPARE(fx.panel.settings().ultimate.relayAmplitude, 6.0);
    child<QDoubleSpinBox>(fx.panel, "relayHysteresisSpin")->setValue(0.5);
    QCOMPARE(changed.count(), 3);
    QCOMPARE(fx.panel.settings().ultimate.relayHysteresis, 0.5);
    QCOMPARE(child<QDoubleSpinBox>(fx.panel, "relayAmplitudeSpin")->suffix(), QStringLiteral(" %"));
    QCOMPARE(child<QDoubleSpinBox>(fx.panel, "relayHysteresisSpin")->suffix(), QStringLiteral(" degC"));

    // setSettings does not emit and updates the controls.
    fx.apply([](AnalysisSettings &a) {
        a.ultimate.test = UltimateTest::SustainedOscillation;
        a.ultimate.kuTyped = 4.0;
        a.ultimate.rule = UltimateRule::NoOvershoot;
    });
    QCOMPARE(changed.count(), 3);
    QCOMPARE(test->currentIndex(), 0);
    QCOMPARE(child<QDoubleSpinBox>(fx.panel, "kuSpin")->value(), 4.0);
    QCOMPARE(child<QComboBox>(fx.panel, "ultimateRuleCombo")->currentData().toInt(),
             static_cast<int>(UltimateRule::NoOvershoot));
}

void TstUltimatePage::overlays()
{
    Fx fx;
    auto *open = child<QToolButton>(fx.panel, "openLoopButton");
    auto *ult = child<QToolButton>(fx.panel, "ultimateButton");
    // Ultimate mode: maxima, minima and the Pu line with its label.
    QwtPlotCurve *maxima = findCurve(fx.plot, QStringLiteral("Maxima"));
    QwtPlotCurve *minima = findCurve(fx.plot, QStringLiteral("Minima"));
    QwtPlotCurve *pu = findCurve(fx.plot, QStringLiteral("Pu"));
    QVERIFY(maxima && minima && pu);
    QCOMPARE(maxima->dataSize(), size_t(5));
    QVERIFY(minima->dataSize() >= 4);
    QVERIFY(maxima->symbol());
    QCOMPARE(maxima->style(), QwtPlotCurve::NoCurve);
    QCOMPARE(pu->pen().style(), Qt::DashLine);
    QCOMPARE(pu->dataSize(), size_t(2));
    // from the first to the last maximum (t = 10 .. 170, 52.75)
    QCOMPARE(pu->sample(0).x(), 10.0);
    QCOMPARE(pu->sample(1).x(), 170.0);
    QVERIFY2(allMarkerLabels(fx.plot).contains(QStringLiteral("Pu = 40 s")),
             qPrintable(allMarkerLabels(fx.plot).join('|')));
    QCOMPARE(maxima->yAxis(), int(QwtPlot::yLeft));

    // Not attached in the other modes; back again in Ultimate.
    open->click();
    QVERIFY(!findCurve(fx.plot, QStringLiteral("Maxima")));
    QVERIFY(!findCurve(fx.plot, QStringLiteral("Minima")));
    QVERIFY(!findCurve(fx.plot, QStringLiteral("Pu")));
    QVERIFY(!allMarkerLabels(fx.plot).contains(QStringLiteral("Pu = 40 s")));
    QVERIFY(!fx.page()->overlaysShown());
    ult->click();
    QVERIFY(findCurve(fx.plot, QStringLiteral("Maxima")));
    QVERIFY(fx.page()->overlaysShown());

    // Moving a cursor rebuilds them; without a cursor there are none.
    fx.setCursors(5.0, 95.0);
    QVERIFY(findCurve(fx.plot, QStringLiteral("Maxima")));
    QCOMPARE(findCurve(fx.plot, QStringLiteral("Maxima"))->dataSize(), size_t(3));
    fx.plot.cursors()->clear();
    QVERIFY(!findCurve(fx.plot, QStringLiteral("Maxima")));
    fx.setCursors(0.0, 200.0);
    QVERIFY(findCurve(fx.plot, QStringLiteral("Maxima")));
    // An unplotted PV has none.
    fx.apply([](AnalysisSettings &) {});
    QList<Tag> tags = standardTags();
    tags[1].plotted = false;
    fx.panel.setTags(tags);
    QVERIFY(!findCurve(fx.plot, QStringLiteral("Maxima")));
    // Removed with the plot.
    fx.panel.setTags(standardTags());
    QVERIFY(findCurve(fx.plot, QStringLiteral("Maxima")));
    fx.panel.setPlot(nullptr);
    QVERIFY(!findCurve(fx.plot, QStringLiteral("Maxima")));
}

void TstUltimatePage::copyAndReadout()
{
    Options o;
    o.relay = true;
    Fx fx(o);
    const double ku = 4.0 * 10.0 / (kPi * 2.75);
    QCOMPARE(fx.page()->readoutText(),
             QStringLiteral("Ultimate test (relay): Ku = ") + g4(ku) + QStringLiteral(" %/degC, Pu = ")
                 + cell(fx.results(), rowOf(fx.results(), QStringLiteral("Pu")), 1)
                 + QStringLiteral(", 4 cycles, amplitude sustained"));
    QCOMPARE(fx.panel.readoutText(), fx.page()->readoutText());
    // With both ranges the Ku is in %/%.
    fx.apply([](AnalysisSettings &a) {
        a.pvRangeMin = 0.0;
        a.pvRangeMax = 50.0;
        a.coRangeMin = 0.0;
        a.coRangeMax = 100.0;
    });
    QVERIFY2(fx.page()->readoutText().contains(QStringLiteral("Ku = ") + g4(ku * 0.5) + QStringLiteral(" %/%, Pu = ")),
             qPrintable(fx.page()->readoutText()));
    fx.apply([](AnalysisSettings &a) { a.ultimate.test = UltimateTest::SustainedOscillation; });
    QVERIFY(fx.panel.readoutText().startsWith(QStringLiteral("Ultimate test (sustained oscillation): Ku = ")));

    // Copy results: the results and the tuning table (with the controller names), and the export
    // button is disabled with its tooltip.
    auto *copy = child<QPushButton>(fx.panel, "copyResultsButton");
    auto *exportButton = child<QPushButton>(fx.panel, "exportButton");
    QVERIFY(copy->isEnabled());
    QVERIFY(!exportButton->isEnabled());
    QVERIFY(exportButton->toolTip().contains(QStringLiteral("covers the open-loop results")));
    QGuiApplication::clipboard()->clear();
    copy->click();
    const QString text = QGuiApplication::clipboard()->text();
    QVERIFY2(text.startsWith(QStringLiteral("Quantity\tValue")), qPrintable(text));
    QVERIFY(text.contains(QStringLiteral("\r\nKu\t")));
    QVERIFY(text.contains(QStringLiteral("\r\nPu\t")));
    QVERIFY(text.contains(QStringLiteral("Controller\tKp\tKp (%/%)\tTi (s)\tTd (s)")));
    QVERIFY(text.contains(QStringLiteral("\r\nPID\t")));
    QVERIFY(!text.contains(QStringLiteral("Smith")));
    QVERIFY(!text.contains(QStringLiteral("Tag\t%\tTarget")));
    QVERIFY(!text.endsWith(QStringLiteral("\r\n\r\n")));
    // Open loop: the export is back.
    child<QToolButton>(fx.panel, "openLoopButton")->click();
    QVERIFY(exportButton->toolTip().isEmpty());
}

void TstUltimatePage::reportSections()
{
    Options o;
    o.relay = true;
    o.pvName = QStringLiteral("PV<1> & co");
    Fx fx(o);
    QVERIFY(fx.panel.areaName() == QStringLiteral("Ultimate test"));
    const QList<LabReportSection::Kind> kinds = fx.panel.availableReportKinds();
    using Kind = LabReportSection::Kind;
    QCOMPARE(kinds, (QList<Kind>{Kind::Settings, Kind::Results, Kind::Checks, Kind::Tuning}));
    const QList<LabReportSection> sections = fx.panel.reportSections();
    QCOMPARE(sections.size(), 4);
    QVERIFY(sections.at(0).kind == Kind::Settings);
    QVERIFY(sections.at(1).kind == Kind::Results);
    QVERIFY(sections.at(2).kind == Kind::Checks);
    QVERIFY(sections.at(3).kind == Kind::Tuning);
    for (const LabReportSection &s : sections) {
        QVERIFY(!s.title.isEmpty());
        QVERIFY(!s.html.isEmpty());
    }
    // Settings: escaped tag name, test, d and cursors.
    const QString settings = sections.at(0).html;
    QVERIFY2(settings.contains(QStringLiteral("PV&lt;1&gt; &amp; co [degC]")), qPrintable(settings));
    QVERIFY(!settings.contains(QStringLiteral("PV<1>")));
    QVERIFY(settings.contains(QStringLiteral("Relay test")));
    QVERIFY(settings.contains(QStringLiteral("From the CO (10 %)")));
    QVERIFY(settings.contains(QStringLiteral("C1 = 0.000 s")));
    // Results: the table.
    const QString results = sections.at(1).html;
    QVERIFY(results.startsWith(QStringLiteral("<table")));
    QVERIFY(results.contains(QStringLiteral("<th>Quantity</th>")));
    QVERIFY(results.contains(QStringLiteral("<td>Ku</td>")));
    QVERIFY(results.contains(QStringLiteral("4.63 %/degC")));
    // Checks: no warning here.
    QVERIFY(sections.at(2).html.contains(QStringLiteral("No problems found.")));
    // Tuning: the table in the chosen form with the controller names.
    const QString tuning = sections.at(3).html;
    QVERIFY(tuning.contains(QStringLiteral("Ziegler-Nichols (closed loop)")));
    QVERIFY(tuning.contains(QStringLiteral("<th>Ti (s)</th>")));
    QVERIFY(tuning.contains(QStringLiteral("<th>PID</th>")));
    fx.apply([](AnalysisSettings &a) { a.controller.form = PidForm::Parallel; });
    QVERIFY(fx.panel.reportSections().at(3).html.contains(QStringLiteral("<th>Ki (1/s)</th>")));
    // A warning becomes a list item.
    fx.setCursors(5.0, 60.0);
    const QList<LabReportSection> few = fx.panel.reportSections();
    QVERIFY(few.at(2).html.startsWith(QStringLiteral("<ul><li>Fewer than three")));

    // The other areas keep their own kinds.
    child<QToolButton>(fx.panel, "closedLoopButton")->click();
    QCOMPARE(fx.panel.areaName(), QStringLiteral("Closed loop"));
    QCOMPARE(fx.panel.availableReportKinds(),
             (QList<Kind>{Kind::Settings, Kind::Checks, Kind::Performance}));
    child<QToolButton>(fx.panel, "openLoopButton")->click();
    QCOMPARE(fx.panel.areaName(), QStringLiteral("Open loop"));
    QCOMPARE(fx.panel.availableReportKinds(),
             (QList<Kind>{Kind::Settings, Kind::Results, Kind::Checks, Kind::Tuning, Kind::Kept}));
}

QTEST_MAIN(TstUltimatePage)
#include "tst_ultimatepage.moc"
