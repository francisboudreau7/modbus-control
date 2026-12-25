// Regression test: the Loop Simulator's process model, the app's step analysis and the app's
// tuning rules run together, and the loop is closed with the tuned settings. Pins the numbers
// quoted by the Loop Simulator guide. Deterministic: LoopModel has a fixed seed, no wall clock.
#include "ControlLoop.h"
#include "LoopMeasure.h"
#include "LoopModel.h"
#include "ProcessModel.h"
#include "Recorder.h"
#include "SampleBatch.h"
#include "StepAnalysis.h"
#include "Tag.h"
#include "Tuning.h"

#include <QMap>
#include <QtTest>

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <utility>

using namespace mb;

using namespace mbtest;

class TstLoopTuning : public QObject
{
    Q_OBJECT

private slots:
    void defaultParamsMatchExample();
    void smithModel();
    void zeroTo632Model();
    void zieglerNicholsFromSmithSettles();
    void zieglerNicholsFromZeroTo632DoesNot();
    void imcFromSmithIsGentle();
    void simcFromSmith();
    void checkAppearsOnlyForFirstMovementMethod();
    void guideNumbers();
    void flowModelAndImcClosedLoop();
    void temperatureModelAndImcClosedLoop();
    void temperatureLowFlowDoublesTheGain();
    void exampleStartingPoints();
    void processGuideNumbers();
};

void TstLoopTuning::defaultParamsMatchExample()
{
    const mbloop::LoopParams p;
    QCOMPARE(p.pumpSpeedPct, 100.0);
    QCOMPARE(p.hvOpeningPct, 50.0);
    QCOMPARE(p.deadTimeS, 2.0);
    QCOMPARE(p.ltNoisePct, 0.05);
    QCOMPARE(p.ltDampingS, 2.0);
    QCOMPARE(p.fcvStrokeS, 5.0);
}

void TstLoopTuning::smithModel()
{
    const Model m = modelOf(mbloop::LoopParams{}, ModelMethod::Smith);
    QVERIFY(near(m.K, 2.2, 0.11));
    QVERIFY(near(m.L, 4.0, 0.5));
    QVERIFY(near(m.T, 32.5, 2.0));
}

void TstLoopTuning::zeroTo632Model()
{
    const Model z = modelOf(mbloop::LoopParams{}, ModelMethod::ZeroTo632);
    const Model s = modelOf(mbloop::LoopParams{}, ModelMethod::Smith);
    // L at the first movement depends on the noise at the cursor (0.25 s with C1 at 59.5 s,
    // 1.05 s at 55 s, 1.22 s at 50 s); the cursor is placed 10 s before the step.
    QVERIFY(near(z.L, 1.2, 0.4));
    QVERIFY(near(z.T, 35.3, 2.0));
    QVERIFY(s.L - z.L >= 1.5);
}

void TstLoopTuning::zieglerNicholsFromSmithSettles()
{
    const mbloop::LoopParams p;
    const Model m = modelOf(p, ModelMethod::Smith);
    const TuningRow pi = rowOf(tune(m.K, m.L, m.T, TuningRule::ZieglerNichols), ControllerKind::PI);
    QVERIFY(pi.available);
    QVERIFY(near(*pi.kp, 3.3, 0.4));
    QVERIFY(near(*pi.ti, 13.4, 2.0));
    const ClosedLoop c = closedLoopRow(p, pi);
    QVERIFY(c.settleS < 90.0);
    QVERIFY(c.swing < 0.5);
    QVERIFY(c.overshootPv > 2.0 && c.overshootPv < 9.0);
}

void TstLoopTuning::zieglerNicholsFromZeroTo632DoesNot()
{
    const mbloop::LoopParams p;
    const Model m = modelOf(p, ModelMethod::ZeroTo632);
    const TuningRow pi = rowOf(tune(m.K, m.L, m.T, TuningRule::ZieglerNichols), ControllerKind::PI);
    QVERIFY(pi.available);
    QVERIFY(*pi.kp > 6.0);
    const ClosedLoop c = closedLoopRow(p, pi);
    QVERIFY(c.swing > 5.0);
    QVERIFY(c.outMin <= 0.0);
    QVERIFY(c.outMax >= 100.0);
}

void TstLoopTuning::imcFromSmithIsGentle()
{
    const mbloop::LoopParams p;
    const Model m = modelOf(p, ModelMethod::Smith);
    const TuningRow pi = rowOf(tune(m.K, m.L, m.T, TuningRule::ImcLambda, 0.0), ControllerKind::PI);
    QVERIFY(pi.available);
    QVERIFY(near(*pi.kp, 1.8, 0.3));
    QVERIFY(near(*pi.ti, 32.5, 2.0));
    const ClosedLoop c = closedLoopRow(p, pi);
    QVERIFY(c.overshootPv < 2.0);
    QVERIFY(c.settleS < 40.0);
}

void TstLoopTuning::simcFromSmith()
{
    const mbloop::LoopParams p;
    const Model m = modelOf(p, ModelMethod::Smith);
    const TuningRow pi = rowOf(tune(m.K, m.L, m.T, TuningRule::Simc, 0.0), ControllerKind::PI);
    QVERIFY(pi.available);
    QVERIFY(near(*pi.kp, 1.86, 0.3));
    QVERIFY(near(*pi.ti, 31.8, 2.0));
    const ClosedLoop c = closedLoopRow(p, pi);
    QVERIFY(c.overshootPv < 2.0);
    QVERIFY(c.settleS < 40.0);
    QVERIFY(c.swing < 0.5);
}

void TstLoopTuning::checkAppearsOnlyForFirstMovementMethod()
{
    const mbloop::LoopParams p;
    {
        OpenLoop o = recordOpenLoopStep(p, 50.0, 60.0, ModelMethod::ZeroTo632);
        o.settings.tuningRule = TuningRule::ZieglerNichols;
        const QList<StepCheck> checks = checkStep(o.recorder, o.result, o.settings);
        QVERIFY(checks.contains(StepCheck::DeadTimeFromFirstMove));
    }
    {
        OpenLoop o = recordOpenLoopStep(p, 50.0, 60.0, ModelMethod::Smith);
        o.settings.tuningRule = TuningRule::ZieglerNichols;
        const QList<StepCheck> checks = checkStep(o.recorder, o.result, o.settings);
        QVERIFY(!checks.contains(StepCheck::DeadTimeFromFirstMove));
    }
}

void TstLoopTuning::guideNumbers()
{
    const mbloop::LoopParams p;
    QStringList lines;
    lines << "Loop Simulator guide numbers (default loop, OUT 50 -> 60 %, SP 50 -> 60 %)";
    lines << "Model            K      L (s)  T (s)";
    const struct { ModelMethod m; const char *name; } methods[] = {
        {ModelMethod::ZeroTo632, "0 % / 63.2 %"},
        {ModelMethod::Smith, "Smith"},
        {ModelMethod::Sundaresan, "Sundaresan"},
    };
    for (const auto &me : methods) {
        const Model m = modelOf(p, me.m);
        lines << QStringLiteral("%1 %2 %3 %4")
                     .arg(QString::fromLatin1(me.name), -16)
                     .arg(m.K, 6, 'f', 3)
                     .arg(m.L, 6, 'f', 2)
                     .arg(m.T, 6, 'f', 2);
    }
    const Model s = modelOf(p, ModelMethod::Smith);
    lines << "Smith model, closed loop SP 50 -> 60 (400 s):";
    lines << "Rule             Kp      Ti (s)  Td (s)  overshoot %PV  overshoot %step  settle (s)";
    const struct { TuningRule r; ControllerKind k; const char *name; } rows[] = {
        {TuningRule::ZieglerNichols, ControllerKind::P, "ZN P"},
        {TuningRule::ZieglerNichols, ControllerKind::PI, "ZN PI"},
        {TuningRule::ZieglerNichols, ControllerKind::PID, "ZN PID"},
        {TuningRule::CohenCoon, ControllerKind::PI, "Cohen-Coon PI"},
        {TuningRule::ImcLambda, ControllerKind::PI, "IMC PI"},
        {TuningRule::Simc, ControllerKind::PI, "SIMC PI"},
    };
    for (const auto &ro : rows) {
        const TuningRow row = rowOf(tune(s.K, s.L, s.T, ro.r, 0.0), ro.k);
        if (!row.available) {
            continue;
        }
        const ClosedLoop c = closedLoopRow(p, row);
        lines << QStringLiteral("%1 %2 %3 %4 %5 %6 %7")
                     .arg(QString::fromLatin1(ro.name), -16)
                     .arg(row.kp.value_or(0.0), 6, 'f', 2)
                     .arg(row.ti.value_or(0.0), 7, 'f', 1)
                     .arg(row.td.value_or(0.0), 6, 'f', 1)
                     .arg(c.overshootPv, 13, 'f', 2)
                     .arg(c.overshootStep, 15, 'f', 1)
                     .arg(c.settleS, 10, 'f', 1);
    }
    qInfo().noquote() << "\n" + lines.join('\n');
}

void TstLoopTuning::flowModelAndImcClosedLoop()
{
    const Model m = processModelOf(kFlowCase, 50.0, 60.0, ModelMethod::Smith);
    qInfo() << "flow Smith K L T" << m.K << m.L << m.T;
    QVERIFY(near(m.K, 1.36, 0.1));
    QVERIFY(near(m.L, 0.48, 0.15));
    QVERIFY(near(m.T, 0.66, 0.15));
    const TuningRow pi = rowOf(tune(m.K, m.L, m.T, TuningRule::ImcLambda, 0.0), ControllerKind::PI);
    QVERIFY(pi.available);
    const ClosedLoop c = processClosedLoop(kFlowCase, *pi.kp, *pi.ti, 10.0);
    qInfo() << "flow IMC PI" << *pi.kp << *pi.ti << "overshoot%step" << c.overshootStep << "settle"
            << c.settleS << "swing" << c.swing;
    QVERIFY(c.overshootStep < 10.0);
    QVERIFY(c.settleS < 30.0);
    QVERIFY(c.swing < 0.5);
}

void TstLoopTuning::temperatureModelAndImcClosedLoop()
{
    const Model m = processModelOf(kTempCase, 50.0, 60.0, ModelMethod::Smith);
    qInfo() << "temperature Smith K L T" << m.K << m.L << m.T;
    QVERIFY(near(m.K, 0.83, 0.05));
    QVERIFY(near(m.L, 52.0, 8.0));
    QVERIFY(near(m.T, 128.0, 15.0));
    const TuningRow pi = rowOf(tune(m.K, m.L, m.T, TuningRule::ImcLambda, 0.0), ControllerKind::PI);
    QVERIFY(pi.available);
    QVERIFY(near(*pi.kp, 1.49, 0.3));
    QVERIFY(near(*pi.ti, 128.0, 15.0));
    const ClosedLoop c = processClosedLoop(kTempCase, *pi.kp, *pi.ti, 10.0);
    qInfo() << "temperature IMC PI" << *pi.kp << *pi.ti << "overshoot%step" << c.overshootStep
            << "settle" << c.settleS << "swing" << c.swing;
    QVERIFY(c.overshootStep < 15.0);
    QVERIFY(c.settleS < 900.0);
    QVERIFY(c.swing < 0.5);
}

void TstLoopTuning::temperatureLowFlowDoublesTheGain()
{
    // OUT 30 -> 40 %: at 10 L/min OUT 50 -> 60 % would drive the PV past the top of its range.
    const Model normal = processModelOf(kTempCase, 30.0, 40.0, ModelMethod::Smith);
    const Model low = processModelOf(kTempCase, 30.0, 40.0, ModelMethod::Smith,
                                     {{QStringLiteral("throughFlowLpm"), 10.0}});
    qInfo() << "temperature 20 L/min, OUT 30->40, Smith K L T" << normal.K << normal.L << normal.T;
    qInfo() << "temperature 10 L/min, OUT 30->40, Smith K L T" << low.K << low.L << low.T;
    QVERIFY(near(low.K / normal.K, 2.0, 0.2));
    QVERIFY(low.L > normal.L);
    QVERIFY(low.T > 1.5 * normal.T);
}

void TstLoopTuning::exampleStartingPoints()
{
    // The steady PV (% of range) each shipped scenario starts from.
    {
        ProcessCase c = kFlowCase;
        c.settings.insert(QStringLiteral("valveCharacteristic"), 0.0);
        qInfo() << "flow linear valve, steady PV at OUT 30:" << makeLoop(c, 30.0)->process().steadyPvPct(30.0);
        c = kFlowCase;
        qInfo() << "flow equal-% steady PV at OUT 50:" << makeLoop(c, 50.0)->process().steadyPvPct(50.0);
    }
    ProcessCase t = kTempCase;
    t.settings.insert(QStringLiteral("throughFlowLpm"), 10.0);
    qInfo() << "temperature 10 L/min, steady PV at OUT 30:" << makeLoop(t, 30.0)->process().steadyPvPct(30.0);
    t = kTempCase;
    qInfo() << "temperature default, steady PV at OUT 50:" << makeLoop(t, 50.0)->process().steadyPvPct(50.0);
    t.settings.insert(QStringLiteral("inletTempC"), 5.0);
    qInfo() << "temperature inlet 5, steady PV at OUT 50:" << makeLoop(t, 50.0)->process().steadyPvPct(50.0);
}

void TstLoopTuning::processGuideNumbers()
{
    QStringList lines;
    lines << "Flow 201 / temperature 301 guide numbers (PV in % of range; OUT 50 -> 60 %, SP +10 %)";
    lines << "Process     Method          K      L (s)   T (s)  K (eng/%)";
    const struct { const ProcessCase *c; const char *name; } cases[] = {
        {&kFlowCase, "flow 201"}, {&kTempCase, "temp 301"}};
    for (const auto &pc : cases) {
        for (const auto &me : {std::pair{ModelMethod::ZeroTo632, "0 % / 63.2 %"},
                               std::pair{ModelMethod::Smith, "Smith"},
                               std::pair{ModelMethod::Sundaresan, "Sundaresan"}}) {
            const Model m = processModelOf(*pc.c, 50.0, 60.0, me.first);
            lines << QStringLiteral("%1 %2 %3 %4 %5 %6")
                         .arg(QString::fromLatin1(pc.name), -11)
                         .arg(QString::fromLatin1(me.second), -15)
                         .arg(m.K, 6, 'f', 3)
                         .arg(m.L, 7, 'f', 2)
                         .arg(m.T, 7, 'f', 2)
                         .arg(m.K * pc.c->scale, 9, 'f', 3);
        }
        const Model s = processModelOf(*pc.c, 50.0, 60.0, ModelMethod::Smith);
        lines << "Smith model, closed loop SP +10 %:";
        const struct { TuningRule r; ControllerKind k; const char *name; } rows[] = {
            {TuningRule::ZieglerNichols, ControllerKind::PI, "ZN PI"},
            {TuningRule::CohenCoon, ControllerKind::PI, "Cohen-Coon PI"},
            {TuningRule::ImcLambda, ControllerKind::PI, "IMC PI"},
            {TuningRule::Simc, ControllerKind::PI, "SIMC PI"},
        };
        for (const auto &ro : rows) {
            const TuningRow row = rowOf(tune(s.K, s.L, s.T, ro.r, 0.0), ro.k);
            if (!row.available) {
                continue;
            }
            const ClosedLoop c = processClosedLoop(*pc.c, row.kp.value_or(0.0), row.ti.value_or(0.0), 10.0);
            lines << QStringLiteral("%1 %2 Kp %3 Ti %4 s: overshoot %5 % of step, settle %6 s, "
                                    "OUT %7..%8")
                         .arg(QString::fromLatin1(pc.name), -9)
                         .arg(QString::fromLatin1(ro.name), -14)
                         .arg(row.kp.value_or(0.0), 6, 'f', 2)
                         .arg(row.ti.value_or(0.0), 7, 'f', 1)
                         .arg(c.overshootStep, 5, 'f', 1)
                         .arg(c.settleS, 6, 'f', 1)
                         .arg(c.outMin, 5, 'f', 1)
                         .arg(c.outMax, 5, 'f', 1);
        }
    }
    qInfo().noquote() << "\n" + lines.join('\n');
}

QTEST_GUILESS_MAIN(TstLoopTuning)
#include "tst_looptuning.moc"
