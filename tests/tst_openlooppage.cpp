#include "AnalysisCommon.h"
#include "LabReport.h"
#include "OpenLoopPage.h"
#include "PlotCursors.h"
#include "Recorder.h"
#include "SampleBatch.h"
#include "StepAnalysis.h"
#include "Tag.h"
#include "TrendPlot.h"
#include "Tuning.h"

#include <qwt_plot.h>
#include <qwt_plot_curve.h>
#include <qwt_plot_item.h>
#include <qwt_symbol.h>
#include <qwt_text.h>

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QTableWidget>
#include <QtTest>

#include <cmath>
#include <functional>
#include <memory>

using namespace mb;

namespace {

constexpr TagId kCo = 1;
constexpr TagId kPv = 2;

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
    return {makeTag(kCo, QStringLiteral("CO"), QStringLiteral("%"), QStringLiteral("#ff0000")),
            makeTag(kPv, QStringLiteral("PV"), QStringLiteral("m"), QStringLiteral("#0000ff"))};
}

void appendRow(Recorder &r, double t, double co, double pv)
{
    SampleBatch b;
    b.t = t;
    b.samples = {good(kCo, co), good(kPv, pv)};
    r.append(b);
}

/// CO 20 -> 30 at 20 s. The PV runs at `slopeBefore` and, from 23 s (dead time about 3 s), at
/// slopeBefore + 0.2 m/s (Kv = 0.02 m/s/%).
void appendRamp(Recorder &r, double slopeBefore)
{
    for (int i = 0; i <= 1000; ++i) {
        const double t = i * 0.1;
        const double co = i >= 200 ? 30.0 : 20.0;
        const double pv = 50.0 + slopeBefore * t + (t >= 23.0 ? 0.2 * (t - 23.0) : 0.0);
        appendRow(r, t, co, pv);
    }
}

/// Self-regulating step (K = 1, L = 1.5, T = 4): CO 20 -> 30 at 10 s.
void appendFopdt(Recorder &r)
{
    for (int i = 0; i <= 600; ++i) {
        const double t = i * 0.1;
        const double co = t >= 10.0 ? 30.0 : 20.0;
        const double pv = t < 11.5 ? 50.0 : 50.0 + 10.0 * (1.0 - std::exp(-(t - 11.5) / 4.0));
        appendRow(r, t, co, pv);
    }
}

QString cell(const QTableWidget *t, int row, int col)
{
    return t->item(row, col) ? t->item(row, col)->text() : QString();
}

int rowOf(const QTableWidget *t, const QString &label)
{
    for (int r = 0; r < t->rowCount(); ++r) {
        if (cell(t, r, 0) == label)
            return r;
    }
    return -1;
}

QStringList listTexts(const QListWidget *list)
{
    QStringList out;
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

enum class Data { Ramp, RampBefore, Fopdt };

/// Recorder + plot + Context + page; the user-edit hook recomputes like the panel does.
struct Fx {
    Recorder rec;
    TrendPlot plot;
    analysis::Context ctx;
    int edits = 0;
    std::unique_ptr<OpenLoopPage> page;

    explicit Fx(Data data = Data::Ramp, bool integrating = false)
    {
        double c1 = 10.0;
        double c2 = 80.0;
        switch (data) {
        case Data::Ramp:
            appendRamp(rec, 0.0);
            break;
        case Data::RampBefore:
            appendRamp(rec, 0.1);
            break;
        case Data::Fopdt:
            appendFopdt(rec);
            c1 = 9.0;
            c2 = 40.0;
            break;
        }
        const QList<Tag> tags = standardTags();
        plot.setRecorder(&rec);
        plot.setTags(tags);
        plot.refresh();
        plot.cursors()->setC1(c1);
        plot.cursors()->setC2(c2);
        ctx.tags = tags;
        ctx.recorder = &rec;
        ctx.plot = &plot;
        ctx.settings.pvTagId = kPv;
        ctx.settings.deltaCoTagId = kCo;
        ctx.settings.setpointTagIds = {kPv};
        if (integrating)
            ctx.settings.processType = ProcessType::Integrating;
        page = std::make_unique<OpenLoopPage>(&ctx, [this] {
            ++edits;
            compute();
        });
        page->syncFromSettings();
        compute();
    }

    void compute()
    {
        const double c1 = plot.cursors()->c1();
        const double c2 = plot.cursors()->c2();
        ctx.results = {analyzeStep(rec, kPv, c1, c2, ctx.settings)};
        ctx.integrating.reset();
        if (ctx.settings.processType == ProcessType::Integrating)
            ctx.integrating = analyzeIntegrating(rec, kPv, c1, c2, ctx.settings);
        page->recompute();
    }
    /// Changes the settings like setSettings() does, then syncs the page.
    void apply(const std::function<void(AnalysisSettings &)> &edit)
    {
        edit(ctx.settings);
        page->syncFromSettings();
        compute();
    }
    template<class T>
    T *child(const char *name) const
    {
        return page->findChild<T *>(QLatin1String(name));
    }
    QTableWidget *results() const { return child<QTableWidget>("resultsTable"); }
    QTableWidget *tuning() const { return child<QTableWidget>("tuningTable"); }
    QTableWidget *kept() const { return child<QTableWidget>("keptTable"); }
    QListWidget *checks() const { return child<QListWidget>("checksList"); }
    QPushButton *keepButton() const { return child<QPushButton>("keepButton"); }
    QPushButton *removeButton() const { return child<QPushButton>("removeKeptButton"); }
    void keep()
    {
        QVERIFY(keepButton()->isEnabled());
        keepButton()->click();
    }
};

QwtPlotCurve *curveTitled(TrendPlot &plot, const QString &title)
{
    const QwtPlotItemList items = plot.plot()->itemList(QwtPlotItem::Rtti_PlotCurve);
    for (QwtPlotItem *item : items) {
        if (item->title().text() == title)
            return static_cast<QwtPlotCurve *>(item);
    }
    return nullptr;
}

KeptResult keptResult(ProcessType type, double pv, double deltaCo, double gain)
{
    KeptResult k;
    k.label = QStringLiteral("Step");
    k.processType = type;
    k.pvAtStart = pv;
    k.deltaCo = deltaCo;
    k.gain = gain;
    k.deadTimeS = 2.0;
    k.timeConstantS = type == ProcessType::SelfRegulating ? 5.0 : 0.0;
    return k;
}

} // namespace

class TstOpenLoopPage : public QObject
{
    Q_OBJECT
private slots:
    void processTypeSwitch();
    void integratingResults();
    void integratingKvPercent();
    void integratingNoResult();
    void modelCurve();
    void integratingTuning();
    void cohenCoonNotDefined();
    void integratingChecks();
    void looksIntegrating();
    void rampBeforeStep();
    void keepRenameRemove();
    void keptPlotVisibility();
    void keptChecks();
    void copyWithoutResult();
    void integratingReadout();
    void keepLimit();
    void keepIntegrating();
    void copyText();
    void reportSectionsOpenLoop();
    void reportSectionsIntegrating();
    void reportEscapes();
};

void TstOpenLoopPage::processTypeSwitch()
{
    Fx fx(Data::Fopdt);
    auto *combo = fx.child<QComboBox>("processTypeCombo");
    QVERIFY(combo);
    QCOMPARE(combo->count(), 2);
    QCOMPARE(combo->currentData().toInt(), int(ProcessType::SelfRegulating));
    const char *hiddenWhenIntegrating[] = {"methodCombo", "fromSpin", "toSpin", "compareRow"};
    for (const char *name : hiddenWhenIntegrating)
        QVERIFY2(!fx.child<QWidget>(name)->isHidden(), name);
    QCOMPARE(rowOf(fx.results(), QStringLiteral("K")), 4);

    combo->setCurrentIndex(1);
    QCOMPARE(fx.ctx.settings.processType, ProcessType::Integrating);
    QCOMPARE(fx.edits, 1);
    for (const char *name : hiddenWhenIntegrating)
        QVERIFY2(fx.child<QWidget>(name)->isHidden(), name);
    QVERIFY(fx.child<QWidget>("tangentT632Check")->isHidden());
    QVERIFY(fx.child<QWidget>("compareTable")->isHidden());
    QVERIFY(fx.results()->rowCount() > 0);
    QCOMPARE(rowOf(fx.results(), QStringLiteral("K")), -1);
    QVERIFY(rowOf(fx.results(), QStringLiteral("Kv")) >= 0);

    combo->setCurrentIndex(0);
    QCOMPARE(fx.ctx.settings.processType, ProcessType::SelfRegulating);
    QCOMPARE(fx.edits, 2);
    for (const char *name : hiddenWhenIntegrating)
        QVERIFY2(!fx.child<QWidget>(name)->isHidden(), name);

    // A settings load shows the saved type without calling the hook.
    fx.apply([](AnalysisSettings &s) { s.processType = ProcessType::Integrating; });
    QCOMPARE(combo->currentData().toInt(), int(ProcessType::Integrating));
    QCOMPARE(fx.edits, 2);
    QVERIFY(fx.child<QWidget>("methodCombo")->isHidden());
}

void TstOpenLoopPage::integratingResults()
{
    Fx fx(Data::Ramp, true);
    QVERIFY(fx.ctx.integrating && fx.ctx.integrating->valid);
    const IntegratingResult &ir = *fx.ctx.integrating;
    QVERIFY(ir.kv && ir.deadTime);
    QVERIFY(std::abs(*ir.kv - 0.02) < 1e-4);
    QVERIFY(std::abs(*ir.deadTime - 3.05) < 0.1);

    QTableWidget *t = fx.results();
    QStringList labels;
    for (int r = 0; r < t->rowCount(); ++r)
        labels << cell(t, r, 0);
    QCOMPARE(labels, (QStringList{QStringLiteral("Slope before"), QStringLiteral("Slope after"),
                                  QStringLiteral(u"ΔCO"), QStringLiteral("Kv"), QStringLiteral("L"),
                                  QStringLiteral("Fit error")}));
    QCOMPARE(cell(t, 0, 1), QStringLiteral("%1 m/s").arg(QString::number(ir.slopeBefore, 'g', 4)));
    QCOMPARE(cell(t, 1, 1), QStringLiteral("%1 m/s").arg(QString::number(ir.slopeAfter, 'g', 4)));
    QCOMPARE(cell(t, 2, 1), QStringLiteral("10 %"));
    QCOMPARE(cell(t, 3, 1), QStringLiteral("%1 m/s/%").arg(QString::number(*ir.kv, 'g', 4)));
    QCOMPARE(cell(t, 4, 1), QStringLiteral("%1 s").arg(QString::number(*ir.deadTime, 'g', 4)));
    QVERIFY(cell(t, 5, 1).contains(QStringLiteral("Good")));

    const QString kvTip = t->item(3, 1)->toolTip();
    QVERIFY(kvTip.contains(QStringLiteral(u"Kv = (slope after − slope before) / ΔCO")));
    QVERIFY(kvTip.contains(QStringLiteral("= 0.02 m/s/%")));
    const QString lTip = t->item(4, 1)->toolTip();
    QVERIFY(lTip.contains(QStringLiteral(
        u"L = time where the after line meets the before line − step time")));
    QVERIFY(lTip.contains(QString::number(ir.stepTime, 'g', 4)));
    QVERIFY(t->item(1, 1)->toolTip().contains(QStringLiteral("40 %")));
    QVERIFY(t->item(5, 1)->toolTip().contains(QStringLiteral("Good")));
}

void TstOpenLoopPage::integratingKvPercent()
{
    Fx fx(Data::Ramp, true);
    fx.apply([](AnalysisSettings &s) {
        s.pvRangeMin = 0.0;
        s.pvRangeMax = 200.0;
    });
    QTableWidget *t = fx.results();
    const int row = rowOf(t, QStringLiteral("Kv (%/s/%)"));
    QCOMPARE(row, 4);
    // Kv x CO span / PV span = 0.02 x 100 / 200
    QVERIFY2(cell(t, row, 1).startsWith(QStringLiteral("0.01")), qPrintable(cell(t, row, 1)));
    QVERIFY(cell(t, row, 1).endsWith(QStringLiteral("%/s/%")));
    QVERIFY(t->item(row, 1)->toolTip().contains(QStringLiteral("CO span / PV span")));
    // The Kp (%/%) column of the tuning table follows the ranges.
    QCOMPARE(fx.tuning()->columnCount(), 4);
}

void TstOpenLoopPage::integratingNoResult()
{
    Fx fx(Data::Ramp, true);
    fx.ctx.integrating.reset(); // the panel has not computed it
    fx.page->recompute();
    QTableWidget *t = fx.results();
    QCOMPARE(t->rowCount(), 6);
    for (int r = 0; r < t->rowCount(); ++r)
        QCOMPARE(cell(t, r, 1), analysis::kDash);
    QCOMPARE(fx.tuning()->rowCount(), 0);
    QVERIFY(fx.checks()->isHidden());
    QVERIFY(!fx.keepButton()->isEnabled());
    QVERIFY(fx.page->reportSections().isEmpty());
    QVERIFY(fx.page->readoutText().isEmpty());
    fx.ctx.settings.showModel = true;
    fx.page->rebuildOverlays();
    QVERIFY(!curveTitled(fx.plot, QStringLiteral("PV model")));
}

void TstOpenLoopPage::modelCurve()
{
    Fx fx(Data::Ramp, true);
    fx.apply([](AnalysisSettings &s) { s.showModel = true; });
    fx.page->rebuildOverlays();
    QwtPlotCurve *model = curveTitled(fx.plot, QStringLiteral("PV model"));
    QVERIFY(model);
    QCOMPARE(model->dataSize(), size_t(401)); // 400 points plus the end of the dead time
    const IntegratingResult &ir = *fx.ctx.integrating;
    QCOMPARE(model->sample(0).x(), ir.t1);
    QCOMPARE(model->sample(int(model->dataSize()) - 1).x(), ir.t2);
    for (size_t i = 0; i < model->dataSize(); i += 37) {
        const QPointF p = model->sample(int(i));
        QVERIFY(std::abs(p.y() - integratingModelValue(ir, p.x())) < 1e-9);
    }
    // The ramp goes through (23 s, 50) and (60 s, 57.4), as the data does.
    QVERIFY(std::abs(integratingModelValue(ir, 60.0) - 57.4) < 0.1);
    QCOMPARE(model->pen().style(), Qt::DashLine);
    QCOMPARE(model->pen().color(), QColor(QStringLiteral("#202020")));
    QwtPlotCurve *pv = curveTitled(fx.plot, QStringLiteral("PV [m]"));
    const double base = pv ? pv->pen().widthF() : 1.5;
    QCOMPARE(model->pen().widthF(), base + 1.0);
    QVERIFY(!model->testItemAttribute(QwtPlotItem::Legend));

    // Hidden with showModel off, and removed when the overlays are hidden.
    fx.apply([](AnalysisSettings &s) { s.showModel = false; });
    fx.page->rebuildOverlays();
    QVERIFY(!curveTitled(fx.plot, QStringLiteral("PV model")));
    fx.apply([](AnalysisSettings &s) { s.showModel = true; });
    fx.page->rebuildOverlays();
    QVERIFY(curveTitled(fx.plot, QStringLiteral("PV model")));
    fx.page->setOverlaysShown(false);
    QVERIFY(!curveTitled(fx.plot, QStringLiteral("PV model")));
    fx.page->setOverlaysShown(true);
    QVERIFY(curveTitled(fx.plot, QStringLiteral("PV model")));
}

void TstOpenLoopPage::integratingTuning()
{
    Fx fx(Data::Ramp, true);
    const IntegratingResult &ir = *fx.ctx.integrating;
    QTableWidget *t = fx.tuning();
    QCOMPARE(t->rowCount(), 3);
    QCOMPARE(t->columnCount(), 3);
    const QList<TuningRow> expected = tuneIntegrating(*ir.kv, *ir.deadTime, TuningRule::ZieglerNichols);
    QCOMPARE(cell(t, 0, 0), QString::number(*expected[0].kp, 'g', 4));
    QCOMPARE(cell(t, 1, 0), QString::number(*expected[1].kp, 'g', 4));
    QCOMPARE(cell(t, 1, 1), QString::number(*expected[1].ti, 'g', 4));
    QCOMPARE(cell(t, 2, 2), QString::number(*expected[2].td, 'g', 4));
    const QString tip = t->item(1, 0)->toolTip();
    QVERIFY(tip.contains(QStringLiteral("0.9 / (Kv × L)")));
    QVERIFY(tip.contains(QStringLiteral("0.9 / (0.02")));
    // The controller form changes the numbers, as for the self-regulating table.
    fx.apply([](AnalysisSettings &s) {
        s.tuningRule = TuningRule::Simc;
        s.timeInMinutes = true;
    });
    const QList<TuningRow> simc = tuneIntegrating(*ir.kv, *ir.deadTime, TuningRule::Simc);
    QCOMPARE(cell(fx.tuning(), 1, 0), QString::number(*simc[1].kp, 'g', 4));
    QCOMPARE(cell(fx.tuning(), 1, 1), QString::number(*simc[1].ti / 60.0, 'g', 4));
    QVERIFY(fx.tuning()->item(1, 1)->toolTip().contains(QStringLiteral("4 × (λ + L)")));
    // PID is not available for SIMC.
    QCOMPARE(cell(fx.tuning(), 2, 0), QStringLiteral("not defined"));
}

void TstOpenLoopPage::cohenCoonNotDefined()
{
    Fx fx(Data::Ramp, true);
    fx.apply([](AnalysisSettings &s) { s.tuningRule = TuningRule::CohenCoon; });
    QTableWidget *t = fx.tuning();
    QCOMPARE(t->rowCount(), 3);
    for (int r = 0; r < 3; ++r) {
        QCOMPARE(cell(t, r, 0), QStringLiteral("not defined for an integrating process"));
        QCOMPARE(t->columnSpan(r, 0), t->columnCount());
    }
}

void TstOpenLoopPage::integratingChecks()
{
    {
        Fx fx(Data::Ramp, true);
        QVERIFY(fx.checks()->isHidden());
        QCOMPARE(fx.checks()->count(), 0);
        // No CO tag and no typed ΔCO: Kv can't be computed.
        fx.apply([](AnalysisSettings &s) { s.deltaCoTagId = 0; });
        QVERIFY(!fx.checks()->isHidden());
        QCOMPARE(listTexts(fx.checks()),
                 (QStringList{QStringLiteral("Kv can't be computed: choose the controller output "
                                             "(CO) or type ΔCO in step 1.")}));
        QCOMPARE(cell(fx.results(), 3, 1), analysis::kDash);
        QCOMPARE(fx.tuning()->rowCount(), 0);
        fx.apply([](AnalysisSettings &s) { s.manualDeltaCo = 10.0; });
        QVERIFY(fx.checks()->isHidden());
        QCOMPARE(cell(fx.results(), 2, 1), QStringLiteral("10"));
    }
    {
        // A CO tag that never moves between the cursors.
        Fx fx(Data::Ramp, true);
        fx.plot.cursors()->setC1(30.0);
        fx.plot.cursors()->setC2(80.0);
        fx.compute();
        QVERIFY(anyContains(listTexts(fx.checks()),
                            QStringLiteral("does not change between the cursors: Kv can't be "
                                           "computed")));
    }
    {
        // A settling response analysed as an integrating one.
        Fx fx(Data::Fopdt, true);
        QVERIFY2(anyContains(listTexts(fx.checks()),
                             QStringLiteral("The PV levels off after the step: is this a "
                                            "self-regulating process? Choose Self-regulating in "
                                            "Process type.")),
                 qPrintable(listTexts(fx.checks()).join('|')));
    }
    {
        // The CO-moved-by-itself check is for the self-regulating page only: a pulse test moves
        // the CO on purpose.
        Fx fx(Data::Ramp, true);
        QVERIFY(!anyContains(listTexts(fx.checks()), QStringLiteral("loop looks closed")));
    }
}

void TstOpenLoopPage::looksIntegrating()
{
    Fx fx(Data::Ramp);
    const QStringList texts = listTexts(fx.checks());
    QVERIFY2(anyContains(texts, QStringLiteral("The PV is still ramping at C2: is this an "
                                               "integrating process? Choose Integrating in "
                                               "Process type.")),
             qPrintable(texts.join('|')));
    QVERIFY(anyContains(texts, QStringLiteral("The PV is still moving at C2")));
    // A settling response does not show it.
    Fx settled(Data::Fopdt);
    QVERIFY(!anyContains(listTexts(settled.checks()), QStringLiteral("still ramping")));
}

void TstOpenLoopPage::rampBeforeStep()
{
    Fx fx(Data::RampBefore, true);
    QVERIFY(anyContains(listTexts(fx.checks()),
                        QStringLiteral("The PV was already ramping before the step: the model "
                                       "takes it into account, but a balanced start gives a "
                                       "better Kv.")));
    // The model takes the slope before into account: Kv is still 0.02.
    QVERIFY(std::abs(*fx.ctx.integrating->kv - 0.02) < 1e-3);
    QVERIFY(std::abs(fx.ctx.integrating->slopeBefore - 0.1) < 1e-3);
}

void TstOpenLoopPage::keepRenameRemove()
{
    Fx fx(Data::Fopdt);
    QVERIFY(fx.keepButton()->isEnabled());
    QCOMPARE(fx.kept()->rowCount(), 0);
    QCOMPARE(fx.kept()->columnCount(), 8);

    fx.keep();
    QCOMPARE(fx.edits, 1);
    QCOMPARE(fx.ctx.settings.keptResults.size(), 1);
    const KeptResult k = fx.ctx.settings.keptResults.first();
    QCOMPARE(k.label, QStringLiteral("Step 1"));
    QCOMPARE(k.processType, ProcessType::SelfRegulating);
    QVERIFY(k.method == ModelMethod::Smith);
    QCOMPARE(k.c1, 9.0);
    QCOMPARE(k.c2, 40.0);
    QVERIFY(std::abs(k.pvAtStart - 50.0) < 0.01);
    QCOMPARE(k.deltaCo, 10.0);
    QVERIFY(std::abs(k.gain - 1.0) < 0.02);
    QVERIFY(std::abs(k.deadTimeS - 1.5) < 0.1);
    QVERIFY(std::abs(k.timeConstantS - 4.0) < 0.2);
    QVERIFY(k.fitPercent.has_value());
    QCOMPARE(fx.kept()->rowCount(), 1);
    QCOMPARE(cell(fx.kept(), 0, 0), QStringLiteral("Step 1"));
    QCOMPARE(cell(fx.kept(), 0, 1), QStringLiteral("Self-regulating"));
    QCOMPARE(cell(fx.kept(), 0, 3), QStringLiteral("10 %"));
    QVERIFY(cell(fx.kept(), 0, 4).endsWith(QStringLiteral("m/%")));
    QVERIFY(fx.kept()->item(0, 0)->flags() & Qt::ItemIsEditable);
    QVERIFY(!(fx.kept()->item(0, 4)->flags() & Qt::ItemIsEditable));

    fx.keep();
    QCOMPARE(cell(fx.kept(), 1, 0), QStringLiteral("Step 2"));

    // Rename: the setting follows, the hook is called, the table is not rebuilt under the editor.
    const int editsBefore = fx.edits;
    fx.kept()->item(0, 0)->setText(QStringLiteral("  Hot  "));
    QCOMPARE(fx.ctx.settings.keptResults.at(0).label, QStringLiteral("Hot"));
    QCOMPARE(fx.edits, editsBefore + 1);
    QCOMPARE(cell(fx.kept(), 0, 0), QStringLiteral("Hot"));
    // An empty label is not accepted.
    fx.kept()->item(0, 0)->setText(QString());
    QCOMPARE(fx.ctx.settings.keptResults.at(0).label, QStringLiteral("Hot"));
    QCOMPARE(cell(fx.kept(), 0, 0), QStringLiteral("Hot"));

    // N = 1 + the largest N in use: "Step 2" is the largest.
    fx.keep();
    QCOMPARE(cell(fx.kept(), 2, 0), QStringLiteral("Step 3"));

    // Remove the selected row.
    QVERIFY(!fx.removeButton()->isEnabled());
    fx.kept()->selectRow(1);
    QVERIFY(fx.removeButton()->isEnabled());
    const int before = fx.edits;
    fx.removeButton()->click();
    QCOMPARE(fx.edits, before + 1);
    QCOMPARE(fx.ctx.settings.keptResults.size(), 2);
    QCOMPARE(fx.kept()->rowCount(), 2);
    QCOMPARE(cell(fx.kept(), 0, 0), QStringLiteral("Hot"));
    QCOMPARE(cell(fx.kept(), 1, 0), QStringLiteral("Step 3"));
    QVERIFY(!fx.removeButton()->isEnabled());

    // Loaded results show up after syncFromSettings().
    fx.ctx.settings.keptResults.clear();
    fx.page->syncFromSettings();
    QCOMPARE(fx.kept()->rowCount(), 0);
}

void TstOpenLoopPage::keptPlotVisibility()
{
    Fx fx(Data::Fopdt);
    auto *plot = fx.child<QwtPlot>("keptPlot");
    QVERIFY(plot);
    QVERIFY(plot->isHidden());
    fx.keep();
    QVERIFY(plot->isHidden());
    fx.keep();
    QVERIFY(!plot->isHidden());
    fx.kept()->selectRow(0);
    fx.removeButton()->click();
    QVERIFY(plot->isHidden());

    // Filled symbols for steps up, hollow for steps down.
    fx.apply([](AnalysisSettings &s) {
        s.keptResults = {keptResult(ProcessType::SelfRegulating, 30.0, 10.0, 1.0),
                         keptResult(ProcessType::SelfRegulating, 50.0, -10.0, 1.1),
                         keptResult(ProcessType::SelfRegulating, 70.0, 10.0, 1.2)};
    });
    QVERIFY(!plot->isHidden());
    const QwtPlotItemList items = plot->itemList(QwtPlotItem::Rtti_PlotCurve);
    QCOMPARE(items.size(), 2);
    int filled = 0;
    int hollow = 0;
    for (QwtPlotItem *item : items) {
        auto *c = static_cast<QwtPlotCurve *>(item);
        QCOMPARE(c->style(), QwtPlotCurve::NoCurve);
        QVERIFY(c->symbol());
        if (c->symbol()->brush().style() == Qt::NoBrush) {
            ++hollow;
            QCOMPARE(c->dataSize(), size_t(1));
            QCOMPARE(c->sample(0), QPointF(50.0, 1.1));
        } else {
            ++filled;
            QCOMPARE(c->dataSize(), size_t(2));
        }
    }
    QCOMPARE(filled, 1);
    QCOMPARE(hollow, 1);
    QCOMPARE(plot->axisTitle(QwtPlot::yLeft).text(), QStringLiteral("K (m/%)"));

    // K and Kv do not share an axis: only the current process type is plotted.
    fx.apply([](AnalysisSettings &s) {
        s.keptResults = {keptResult(ProcessType::SelfRegulating, 30.0, 10.0, 1.0),
                         keptResult(ProcessType::SelfRegulating, 50.0, 10.0, 1.1),
                         keptResult(ProcessType::Integrating, 40.0, 10.0, 0.02)};
    });
    QVERIFY(!plot->isHidden());
    int points = 0;
    for (QwtPlotItem *item : plot->itemList(QwtPlotItem::Rtti_PlotCurve))
        points += int(static_cast<QwtPlotCurve *>(item)->dataSize());
    QCOMPARE(points, 2);
    QCOMPARE(fx.kept()->rowCount(), 3); // the table shows all of them
    fx.apply([](AnalysisSettings &s) { s.processType = ProcessType::Integrating; });
    QVERIFY(plot->isHidden()); // one integrating result only
    QCOMPARE(plot->axisTitle(QwtPlot::yLeft).text(), QStringLiteral("Kv (m/s/%)"));
    QCOMPARE(fx.kept()->rowCount(), 3);
    fx.apply([](AnalysisSettings &s) {
        s.keptResults.append(keptResult(ProcessType::Integrating, 60.0, 10.0, 0.03));
    });
    QVERIFY(!plot->isHidden());
    points = 0;
    for (QwtPlotItem *item : plot->itemList(QwtPlotItem::Rtti_PlotCurve))
        points += int(static_cast<QwtPlotCurve *>(item)->dataSize());
    QCOMPARE(points, 2);
}

void TstOpenLoopPage::keptChecks()
{
    Fx fx(Data::Fopdt);
    auto *list = fx.child<QListWidget>("keptChecksList");
    QVERIFY(list);
    QVERIFY(list->isHidden());
    // Gains differ by more than 20 %: not linear.
    fx.apply([](AnalysisSettings &s) {
        s.keptResults = {keptResult(ProcessType::SelfRegulating, 30.0, 10.0, 1.0),
                         keptResult(ProcessType::SelfRegulating, 70.0, 10.0, 1.5)};
    });
    QVERIFY(!list->isHidden());
    QCOMPARE(listTexts(list),
             (QStringList{QStringLiteral("K varies by more than 20 % with the operating point: "
                                         "the process is not linear. Tune at the operating point "
                                         "with the highest K (the safest).")}));
    // Steps up and down at the same operating point with different gains: hysteresis.
    fx.apply([](AnalysisSettings &s) {
        s.keptResults = {keptResult(ProcessType::SelfRegulating, 50.0, 10.0, 1.0),
                         keptResult(ProcessType::SelfRegulating, 50.0, -10.0, 1.5)};
    });
    QVERIFY(anyContains(listTexts(list),
                        QStringLiteral("Steps up and down give different gains: valve hysteresis "
                                       "or stiction?")));
    // All integrating: the sentence says Kv.
    fx.apply([](AnalysisSettings &s) {
        s.keptResults = {keptResult(ProcessType::Integrating, 30.0, 10.0, 0.02),
                         keptResult(ProcessType::Integrating, 70.0, 10.0, 0.03)};
    });
    QVERIFY(anyContains(listTexts(list), QStringLiteral("Kv varies by more than 20 %")));
    // Mixed types: the sentence names the gain whose group varies.
    fx.apply([](AnalysisSettings &s) {
        s.keptResults = {keptResult(ProcessType::SelfRegulating, 30.0, 10.0, 1.0),
                         keptResult(ProcessType::SelfRegulating, 70.0, 10.0, 1.5),
                         keptResult(ProcessType::Integrating, 40.0, 10.0, 0.02)};
    });
    QVERIFY(anyContains(listTexts(list), QStringLiteral("K varies by more than 20 %")));
    QVERIFY(!anyContains(listTexts(list), QStringLiteral("Kv varies")));
    fx.apply([](AnalysisSettings &s) {
        s.keptResults = {keptResult(ProcessType::SelfRegulating, 30.0, 10.0, 1.0),
                         keptResult(ProcessType::Integrating, 30.0, 10.0, 0.02),
                         keptResult(ProcessType::Integrating, 70.0, 10.0, 0.03)};
    });
    QVERIFY(anyContains(listTexts(list), QStringLiteral("Kv varies by more than 20 %")));
    QVERIFY(!anyContains(listTexts(list), QStringLiteral("K varies")));
    fx.apply([](AnalysisSettings &s) {
        s.keptResults = {keptResult(ProcessType::SelfRegulating, 30.0, 10.0, 1.0),
                         keptResult(ProcessType::SelfRegulating, 70.0, 10.0, 1.5),
                         keptResult(ProcessType::Integrating, 30.0, 10.0, 0.02),
                         keptResult(ProcessType::Integrating, 70.0, 10.0, 0.03)};
    });
    QVERIFY(anyContains(listTexts(list), QStringLiteral("Kv varies by more than 20 %")));
    QVERIFY(anyContains(listTexts(list), QStringLiteral("K varies by more than 20 %")));
    // One result: no check.
    fx.apply([](AnalysisSettings &s) { s.keptResults.resize(1); });
    QVERIFY(list->isHidden());
}

void TstOpenLoopPage::copyWithoutResult()
{
    Fx fx(Data::Fopdt);
    fx.apply([](AnalysisSettings &s) {
        s.keptResults = {keptResult(ProcessType::SelfRegulating, 30.0, 10.0, 1.0)};
    });
    QVERIFY(fx.page->copyText().contains(QStringLiteral("Controller")));
    fx.ctx.results.clear();
    fx.page->recompute();
    const QString text = fx.page->copyText();
    QVERIFY(!text.isEmpty());
    QVERIFY(text.contains(QStringLiteral("Step")));
    QVERIFY(!text.contains(QStringLiteral("Controller")));
    fx.apply([](AnalysisSettings &s) { s.keptResults.clear(); });
    fx.ctx.results.clear();
    fx.page->recompute();
    QVERIFY(fx.page->copyText().isEmpty());
}

void TstOpenLoopPage::integratingReadout()
{
    // An invalid integrating result gives no readout and no blank text.
    Fx fx(Data::Ramp, true);
    QVERIFY(!fx.page->readoutText().isEmpty());
    QVERIFY(!fx.page->readoutText().startsWith(u'\n'));
    fx.ctx.integrating = IntegratingResult{};
    fx.page->recompute();
    QVERIFY(fx.page->readoutText().isEmpty());
}

void TstOpenLoopPage::keepLimit()
{
    Fx fx(Data::Fopdt);
    fx.apply([](AnalysisSettings &s) {
        for (int i = 0; i < kMaxKeptResults - 1; ++i)
            s.keptResults.append(keptResult(ProcessType::SelfRegulating, 50.0, 10.0, 1.0));
    });
    QVERIFY(fx.keepButton()->isEnabled());
    fx.keep();
    QCOMPARE(fx.ctx.settings.keptResults.size(), kMaxKeptResults);
    QVERIFY(!fx.keepButton()->isEnabled());
    QVERIFY(fx.keepButton()->toolTip().contains(QString::number(kMaxKeptResults)));
    QVERIFY(fx.kept()->height() > 0);

    // Without a valid result the button is disabled and says why.
    Fx none(Data::Fopdt);
    none.ctx.results.clear();
    none.page->recompute();
    QVERIFY(!none.keepButton()->isEnabled());
    QVERIFY(none.keepButton()->toolTip().contains(QStringLiteral("Needs a valid result")));
    // A result without T (a crossing is missing) can't be kept either.
    none.ctx.results = {StepResult{}};
    none.page->recompute();
    QVERIFY(!none.keepButton()->isEnabled());
}

void TstOpenLoopPage::keepIntegrating()
{
    Fx fx(Data::Ramp, true);
    QVERIFY(fx.keepButton()->isEnabled());
    fx.keep();
    QCOMPARE(fx.ctx.settings.keptResults.size(), 1);
    const KeptResult k = fx.ctx.settings.keptResults.first();
    const IntegratingResult &ir = *fx.ctx.integrating;
    QCOMPARE(k.label, QStringLiteral("Step 1"));
    QCOMPARE(k.processType, ProcessType::Integrating);
    QCOMPARE(k.gain, *ir.kv);
    QCOMPARE(k.deadTimeS, *ir.deadTime);
    QCOMPARE(k.deltaCo, 10.0);
    QCOMPARE(k.deltaPv, 0.0);
    QCOMPARE(k.timeConstantS, 0.0);
    QCOMPARE(k.pvAtStart, ir.levelAtStep);
    QCOMPARE(k.c1, 10.0);
    QCOMPARE(k.c2, 80.0);
    QCOMPARE(cell(fx.kept(), 0, 1), QStringLiteral("Integrating"));
    QCOMPARE(cell(fx.kept(), 0, 6), analysis::kDash); // no T
    QVERIFY(cell(fx.kept(), 0, 4).endsWith(QStringLiteral("m/s/%")));
    // The same data kept as self-regulating is a different type.
    fx.apply([](AnalysisSettings &s) { s.processType = ProcessType::SelfRegulating; });
    QCOMPARE(fx.kept()->rowCount(), 1); // kept results are saved with the project
}

void TstOpenLoopPage::copyText()
{
    Fx fx(Data::Fopdt);
    const QString without = fx.page->copyText();
    QVERIFY(!without.contains(QStringLiteral("Step 1")));
    fx.keep();
    const QString with = fx.page->copyText();
    QVERIFY(with.startsWith(without));
    QVERIFY(with.contains(QStringLiteral("Label\tType\tPV at start")));
    QVERIFY(with.contains(QStringLiteral("Step 1\tSelf-regulating\t")));

    Fx integ(Data::Ramp, true);
    const QString text = integ.page->copyText();
    QVERIFY(text.contains(QStringLiteral("Kv\t")));
    QVERIFY(text.contains(QStringLiteral("Slope before\t")));
    QVERIFY(text.contains(QStringLiteral("Controller\t")));
    QVERIFY(integ.page->readoutText().contains(QStringLiteral("Kv = ")));
}

void TstOpenLoopPage::reportSectionsOpenLoop()
{
    Fx fx(Data::Fopdt);
    QList<LabReportSection> s = fx.page->reportSections();
    QList<LabReportSection::Kind> kinds;
    for (const LabReportSection &sec : s)
        kinds << sec.kind;
    QCOMPARE(kinds, (QList<LabReportSection::Kind>{LabReportSection::Kind::Settings,
                                                   LabReportSection::Kind::Results,
                                                   LabReportSection::Kind::Checks,
                                                   LabReportSection::Kind::Tuning}));
    QVERIFY(s[0].html.contains(QStringLiteral("Self-regulating")));
    QVERIFY(s[0].html.contains(QStringLiteral("PV [m]")));
    QVERIFY(s[0].html.contains(QStringLiteral("C1 = 9.000 s, C2 = 40.000 s")));
    QVERIFY(s[0].html.contains(QStringLiteral("<table border=\"1\" cellspacing=\"0\" cellpadding=\"3\">")));
    QVERIFY(s[1].html.contains(QStringLiteral("<th>Quantity</th><th>Value</th>")));
    QVERIFY(s[1].html.contains(QStringLiteral("<td>K</td>")));
    QVERIFY(s[1].html.contains(QStringLiteral("<td align=\"right\">1 m/%</td>"))
            || s[1].html.contains(QStringLiteral("m/%</td>")));
    QVERIFY(s[2].html.contains(QStringLiteral("<p>")) || s[2].html.contains(QStringLiteral("<ul>")));
    QVERIFY(s[3].html.contains(QStringLiteral("<th>Controller</th>")));
    QVERIFY(s[3].html.contains(QStringLiteral("<th>PID</th>")));
    QVERIFY(s[3].html.contains(QStringLiteral("Ideal (ISA) form")));
    QVERIFY(s[3].html.contains(QStringLiteral("Ziegler-Nichols")));

    // Kept results add the Kept section last.
    fx.keep();
    s = fx.page->reportSections();
    QCOMPARE(s.size(), 5);
    QCOMPARE(s.last().kind, LabReportSection::Kind::Kept);
    QVERIFY(s.last().html.contains(QStringLiteral("<td>Step 1</td>")));
    QVERIFY(s.last().html.contains(QStringLiteral("<th>Label</th>")));

    // Checks are a bullet list.
    fx.apply([](AnalysisSettings &st) { st.deltaCoTagId = 0; });
    s = fx.page->reportSections();
    QVERIFY(s[2].html.startsWith(QStringLiteral("<ul>")));
    QVERIFY(s[2].html.contains(QStringLiteral("<li>K can&#39;t be computed")
                               ) || s[2].html.contains(QStringLiteral("<li>K can't be computed")));
}

void TstOpenLoopPage::reportSectionsIntegrating()
{
    Fx fx(Data::Ramp, true);
    const QList<LabReportSection> s = fx.page->reportSections();
    QCOMPARE(s.size(), 4);
    QVERIFY(s[0].html.contains(QStringLiteral("Integrating")));
    QVERIFY(s[0].html.contains(QStringLiteral("Ramp with dead time")));
    QVERIFY(s[1].html.contains(QStringLiteral("<td>Kv</td>")));
    QVERIFY(s[1].html.contains(QStringLiteral("Slope after")));
    QVERIFY(s[1].html.contains(QStringLiteral("m/s/%")));
    QVERIFY(s[3].html.contains(QStringLiteral("<th>Controller</th>")));
    // Cohen-Coon rows span the table with the reason.
    fx.apply([](AnalysisSettings &st) { st.tuningRule = TuningRule::CohenCoon; });
    const QList<LabReportSection> cc = fx.page->reportSections();
    QVERIFY(cc.last().html.contains(QStringLiteral("colspan=\"")));
    QVERIFY(cc.last().html.contains(QStringLiteral("not defined for an integrating process")));
}

void TstOpenLoopPage::reportEscapes()
{
    Fx fx(Data::Fopdt);
    fx.keep();
    fx.kept()->item(0, 0)->setText(QStringLiteral("A<b>&\"C\""));
    const QList<LabReportSection> s = fx.page->reportSections();
    QCOMPARE(s.last().kind, LabReportSection::Kind::Kept);
    QVERIFY(!s.last().html.contains(QStringLiteral("<b>")));
    QVERIFY(s.last().html.contains(QStringLiteral("A&lt;b&gt;&amp;&quot;C&quot;")));
    // A kept result without a current result still gives its section.
    Fx kept(Data::Fopdt);
    kept.apply([](AnalysisSettings &st) {
        st.keptResults = {keptResult(ProcessType::SelfRegulating, 50.0, 10.0, 1.0)};
    });
    kept.plot.cursors()->setC1(55.0);
    kept.plot.cursors()->setC2(56.0);
    kept.compute();
    const QList<LabReportSection> only = kept.page->reportSections();
    QVERIFY(!only.isEmpty());
    QCOMPARE(only.last().kind, LabReportSection::Kind::Kept);
}

QTEST_MAIN(TstOpenLoopPage)
#include "tst_openlooppage.moc"
