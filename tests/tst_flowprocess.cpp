// FlowProcess (flow loop 201) and FlowSchematic.
#include "ControlLoop.h"
#include "FlowProcess.h"
#include "FlowSchematic.h"
#include "LoopController.h"
#include "Scenario.h"

#include <QtTest>

#include <algorithm>
#include <cmath>

using namespace mbloop;

class TstFlowProcess : public QObject
{
    Q_OBJECT

private:
    static void run(ProcessModel &p, double seconds)
    {
        const int n = static_cast<int>(std::lround(seconds / p.stepS()));
        for (int i = 0; i < n; ++i)
            p.step();
    }

    /// Process without noise, reset at `out` and held there.
    static std::unique_ptr<FlowProcess> quiet(double out = 50.0)
    {
        auto p = std::make_unique<FlowProcess>(1);
        p->setParam(QStringLiteral("ftNoisePct"), 0.0);
        p->reset(out);
        return p;
    }

    static std::unique_ptr<FlowProcess> settled(double out, const FlowParams &base)
    {
        auto p = std::make_unique<FlowProcess>(1);
        p->setParams(base);
        p->reset(out);
        run(*p, 5.0);
        return p;
    }

    static PidSettings flowPid()
    {
        PidSettings pid;
        pid.kp = 0.3;
        pid.tiS = 1.0;
        pid.tdS = 0.0;
        pid.reverse = true;
        return pid;
    }

private slots:
    void steadyStateMatchesClosedForm()
    {
        for (double out : {0.0, 10.0, 30.0, 50.0, 70.0, 100.0}) {
            auto p = quiet(out);
            p->setCommand(0, out);
            run(*p, 6.0);
            QCOMPARE(p->state().steadyFlowLpm, FlowProcess::steadyFlowLpm(p->params(), out));
            QVERIFY2(std::abs(p->state().flowLpm - p->state().steadyFlowLpm) < 1e-6, qPrintable(QString::number(out)));
            QVERIFY(std::abs(p->measurementPct(0) - 100.0 * p->state().steadyFlowLpm / 200.0) < 1e-6);
            QCOMPARE(p->steadyPvPct(out), 100.0 * p->state().steadyFlowLpm / 200.0);
        }
    }

    void equationsAreConsistent()
    {
        // q = Cv f sqrt(dp_valve) with a constant Cv, and p_pump falls with flow (pump curve).
        FlowParams linear;
        linear.characteristic = ValveCharacteristic::Linear;
        double cvFirst = 0.0;
        for (double out : {20.0, 40.0, 60.0, 80.0, 100.0}) {
            auto p = settled(out, linear);
            const double q = p->state().flowLpm;
            const double cv = q / ((out / 100.0) * std::sqrt(p->state().valveDpBar));
            if (cvFirst == 0.0)
                cvFirst = cv;
            QVERIFY2(std::abs(cv - cvFirst) < 1e-6 * cvFirst, qPrintable(QString::number(out)));
            QVERIFY(p->state().pumpPressureBar >= p->state().valveDpBar);
        }
        auto shut = settled(0.0, FlowParams{});
        QVERIFY(shut->state().pumpPressureBar > 2.5); // shut-off head
        auto open = settled(100.0, FlowParams{});
        QVERIFY(open->state().pumpPressureBar < shut->state().pumpPressureBar);
        QVERIFY(open->state().pumpPressureBar > open->state().valveDpBar);
    }

    void sizingTargets()
    {
        const FlowParams d;
        const double q50 = FlowProcess::steadyFlowLpm(d, 50.0);
        const double q100 = FlowProcess::steadyFlowLpm(d, 100.0);
        QVERIFY2(q50 > 95.0 && q50 < 105.0, qPrintable(QString::number(q50)));
        QVERIFY2(q100 > 170.0 && q100 < 190.0, qPrintable(QString::number(q100)));
        QCOMPARE(FlowProcess::steadyFlowLpm(d, 0.0), 0.0);
        QVERIFY(FlowProcess::steadyFlowLpm(d, 30.0) < q50);
        QVERIFY(FlowProcess::steadyFlowLpm(d, 70.0) > q50);

        // Numbers quoted by the guide.
        FlowParams lin = d;
        lin.characteristic = ValveCharacteristic::Linear;
        for (double out : {30.0, 50.0, 70.0, 100.0}) {
            qInfo().noquote() << QStringLiteral("steady flow OUT %1 %: equal %2 L/min, linear %3 L/min")
                                     .arg(out, 0, 'f', 0)
                                     .arg(FlowProcess::steadyFlowLpm(d, out), 0, 'f', 1)
                                     .arg(FlowProcess::steadyFlowLpm(lin, out), 0, 'f', 1);
        }
    }

    void gainFallsAtHighFlow()
    {
        FlowParams lin;
        lin.characteristic = ValveCharacteristic::Linear;
        auto gain = [&lin](double y) {
            return (FlowProcess::steadyFlowLpm(lin, y + 1.0) - FlowProcess::steadyFlowLpm(lin, y - 1.0)) / 2.0;
        };
        QVERIFY(gain(80.0) < gain(40.0));
        QVERIFY(gain(80.0) > 0.0);
        // Equal percentage: the flow still rises with the opening.
        const FlowParams ep;
        QVERIFY(FlowProcess::steadyFlowLpm(ep, 60.0) > FlowProcess::steadyFlowLpm(ep, 50.0));
    }

    void characteristicsDiffer()
    {
        const FlowParams ep;
        FlowParams lin;
        lin.characteristic = ValveCharacteristic::Linear;
        const double a = FlowProcess::steadyFlowLpm(ep, 30.0);
        const double b = FlowProcess::steadyFlowLpm(lin, 30.0);
        QVERIFY2(std::abs(a - b) > 20.0, qPrintable(QStringLiteral("%1 %2").arg(a).arg(b)));
        QCOMPARE(FlowProcess::steadyFlowLpm(ep, 0.0), 0.0);
        QCOMPARE(FlowProcess::steadyFlowLpm(lin, 0.0), 0.0);
    }

    void pumpAndHandValveLowerTheFlow()
    {
        const FlowParams d;
        const double full = FlowProcess::steadyFlowLpm(d, 70.0);
        FlowParams slow = d;
        slow.pumpSpeedPct = 60.0;
        QVERIFY(FlowProcess::steadyFlowLpm(slow, 70.0) < full);
        slow.pumpSpeedPct = 0.0;
        QCOMPARE(FlowProcess::steadyFlowLpm(slow, 70.0), 0.0);
        FlowParams hv = d;
        hv.hvOpeningPct = 30.0;
        QVERIFY(FlowProcess::steadyFlowLpm(hv, 70.0) < full);
        hv.hvOpeningPct = 0.0;
        QCOMPARE(FlowProcess::steadyFlowLpm(hv, 70.0), 0.0);

        // In the running process: the flow decays to zero when the pump stops.
        auto p = quiet(70.0);
        QVERIFY(p->state().flowLpm > 100.0);
        QVERIFY(p->setParam(QStringLiteral("pumpSpeedPct"), 0.0));
        run(*p, 10.0);
        QVERIFY(p->state().flowLpm < 1e-3);
        QVERIFY(p->measurementPct(0) < 0.01);
    }

    void stepResponse()
    {
        auto p = quiet(50.0);
        const double v0 = p->measurementPct(0);
        const double v1 = 100.0 * FlowProcess::steadyFlowLpm(p->params(), 60.0) / 200.0;
        p->setCommand(0, 60.0);
        double t63 = -1.0;
        double tDead = -1.0;
        for (int i = 0; i < 3000; ++i) {
            p->step();
            const double frac = (p->measurementPct(0) - v0) / (v1 - v0);
            if (tDead < 0.0 && frac > 0.02)
                tDead = p->timeS();
            if (frac >= 0.632) {
                t63 = p->timeS();
                break;
            }
        }
        qInfo().noquote() << QStringLiteral("step 50->60: PV starts moving at %1 s, 63 %% at %2 s")
                                 .arg(tDead, 0, 'f', 2)
                                 .arg(t63, 0, 'f', 2);
        QVERIFY(t63 > 1.0 && t63 < 2.0);
        run(*p, 15.0);
        QVERIFY(std::abs(p->measurementPct(0) - v1) < 0.01);
    }

    void deadTimeDelaysThePv()
    {
        auto p = quiet(50.0);
        p->setParam(QStringLiteral("deadTimeS"), 1.0);
        p->setParam(QStringLiteral("ftDampingS"), 0.0);
        p->setParam(QStringLiteral("strokeS"), 0.0);
        const double v0 = p->measurementPct(0);
        p->setCommand(0, 70.0);
        run(*p, 0.95);
        QVERIFY(std::abs(p->measurementPct(0) - v0) < 1e-6);
        QVERIFY(p->state().flowLpm > FlowProcess::steadyFlowLpm(p->params(), 50.0) + 10.0); // the flow already moved
        run(*p, 0.7);
        QVERIFY(p->measurementPct(0) > v0 + 3.0);
        // Shortening the dead time keeps the buffer consistent.
        p->setParam(QStringLiteral("deadTimeS"), 0.0);
        p->step();
        QVERIFY(std::isfinite(p->measurementPct(0)));
    }

    void noiseWithinSetting()
    {
        FlowProcess p(3);
        p.setParam(QStringLiteral("ftNoisePct"), 2.0);
        p.setParam(QStringLiteral("ftDampingS"), 0.0);
        p.setParam(QStringLiteral("deadTimeS"), 0.0);
        p.reset(50.0);
        const double center = p.steadyPvPct(50.0);
        double lo = 1e9;
        double hi = -1e9;
        for (int i = 0; i < 5000; ++i) {
            p.step();
            lo = std::min(lo, p.measurementPct(0));
            hi = std::max(hi, p.measurementPct(0));
        }
        QVERIFY(hi <= center + 2.0 + 1e-9);
        QVERIFY(lo >= center - 2.0 - 1e-9);
        QVERIFY(hi - lo > 2.0); // it does use the amplitude
    }

    void deterministicForASeed()
    {
        auto trace = [](quint32 seed) {
            FlowProcess p(seed);
            p.reset(50.0);
            QList<double> v;
            for (int i = 0; i < 500; ++i) {
                p.step();
                v << p.measurementPct(0);
            }
            return v;
        };
        QCOMPARE(trace(7), trace(7));
        QVERIFY(trace(7) != trace(8));
    }

    void resetState()
    {
        FlowProcess p(1);
        p.setCommand(0, 90.0);
        run(p, 2.0);
        p.reset(30.0);
        QCOMPARE(p.timeS(), 0.0);
        QCOMPARE(p.command(0), 30.0);
        QCOMPARE(p.stemPct(0), 30.0);
        QCOMPARE(p.state().flowLpm, FlowProcess::steadyFlowLpm(p.params(), 30.0));
        QCOMPARE(p.measurementPct(0), p.steadyPvPct(30.0));
        QCOMPARE(p.resetSpPct(30.0), p.measurementPct(0));
        QCOMPARE(p.stepS(), 0.010);
        p.setStemPct(0, 120.0);
        QCOMPARE(p.stemPct(0), 100.0);
        p.setCommand(0, -4.0);
        QCOMPARE(p.command(0), 0.0);
    }

    void stictionDeadBand()
    {
        auto p = quiet(50.0);
        QVERIFY(p->setParam(QStringLiteral("stictionPct"), 2.0));
        p->setCommand(0, 51.0);
        run(*p, 5.0);
        QCOMPARE(p->stemPct(0), 50.0); // 1 % is inside the dead band
        p->setCommand(0, 53.0);
        p->step();
        QVERIFY(std::abs(p->stemPct(0) - 50.5) < 1e-9); // the slip moves at the stroke rate (0.5 %/step)
        run(*p, 0.1);
        QVERIFY(std::abs(p->stemPct(0) - 52.0) < 1e-9); // and stops at the command minus b / 2
        p->setCommand(0, 52.5);
        run(*p, 1.0);
        QVERIFY(std::abs(p->stemPct(0) - 52.0) < 1e-9);
        p->setCommand(0, 49.0);
        run(*p, 0.1);
        QVERIFY(std::abs(p->stemPct(0) - 50.0) < 1e-9); // the other way: command plus b / 2

        // A slow valve stays slow with stiction, and an end-stop command shuts it.
        p->setParam(QStringLiteral("stictionPct"), 0.1);
        p->setParam(QStringLiteral("strokeS"), 30.0);
        p->setCommand(0, 100.0);
        run(*p, 1.0);
        QVERIFY(p->stemPct(0) < 54.0);
        p->setParam(QStringLiteral("stictionPct"), 5.0);
        p->setParam(QStringLiteral("strokeS"), 0.0);
        p->setCommand(0, 0.0);
        p->step();
        QCOMPARE(p->stemPct(0), 0.0);
        // also from inside the dead band, at both end stops
        p->setStemPct(0, 1.5);
        p->setCommand(0, 0.0);
        p->step();
        QCOMPARE(p->stemPct(0), 0.0);
        p->setStemPct(0, 98.5);
        p->setCommand(0, 100.0);
        p->step();
        QCOMPARE(p->stemPct(0), 100.0);
        // a command just inside the range near the stop still sticks
        p->setStemPct(0, 1.5);
        p->setCommand(0, 0.5);
        p->step();
        QCOMPARE(p->stemPct(0), 1.5);

        // Without stiction the stem follows at the stroke rate (100 % / 2 s).
        auto q = quiet(50.0);
        q->setCommand(0, 60.0);
        q->step();
        QVERIFY(std::abs(q->stemPct(0) - 50.5) < 1e-9);
        run(*q, 0.04); // 5 steps in all: 5 * 0.5 %
        QVERIFY(std::abs(q->stemPct(0) - 52.5) < 1e-6);
        run(*q, 1.0);
        QCOMPARE(q->stemPct(0), 60.0);
        q->setParam(QStringLiteral("strokeS"), 0.0);
        q->setCommand(0, 80.0);
        q->step();
        QCOMPARE(q->stemPct(0), 80.0);
    }

    void piLoopSettlesWithoutStiction()
    {
        auto process = std::make_unique<FlowProcess>(1);
        process->setParam(QStringLiteral("ftNoisePct"), 0.0);
        ControlLoop loop(std::move(process));
        loop.reset(50.0);
        loop.setPid(flowPid());
        loop.setAuto(true);
        loop.setSp(65.0);
        loop.advance(40.0);
        QVERIFY2(std::abs(loop.pvPct() - 65.0) < 0.1, qPrintable(QString::number(loop.pvPct())));
        loop.setSp(30.0);
        loop.advance(40.0);
        QVERIFY2(std::abs(loop.pvPct() - 30.0) < 0.1, qPrintable(QString::number(loop.pvPct())));
    }

    void stictionMakesALimitCycle()
    {
        auto process = std::make_unique<FlowProcess>(1);
        process->setParam(QStringLiteral("ftNoisePct"), 0.0);
        process->setParam(QStringLiteral("stictionPct"), 2.0);
        ControlLoop loop(std::move(process));
        loop.reset(50.0);
        loop.setPid(flowPid());
        loop.setAuto(true);
        loop.setSp(55.0);
        loop.advance(120.0);
        double lo = 1e9;
        double hi = -1e9;
        double lastUp = -1.0;
        double periodSum = 0.0;
        int periods = 0;
        double prev = loop.pvPct();
        for (int i = 0; i < 1800; ++i) { // 180 s in 0.1 s steps
            loop.advance(0.1);
            const double v = loop.pvPct();
            lo = std::min(lo, v);
            hi = std::max(hi, v);
            if (prev < 55.0 && v >= 55.0) {
                const double t = loop.timeS();
                if (lastUp >= 0.0) {
                    periodSum += t - lastUp;
                    ++periods;
                }
                lastUp = t;
            }
            prev = v;
        }
        qInfo().noquote() << QStringLiteral("limit cycle b=2 %, PI Kp 0.3 Ti 1 s: PV %1..%2 % (peak to peak %3), period %4 s")
                                 .arg(lo, 0, 'f', 2)
                                 .arg(hi, 0, 'f', 2)
                                 .arg(hi - lo, 0, 'f', 2)
                                 .arg(periods ? periodSum / periods : 0.0, 0, 'f', 1);
        QVERIFY2(hi - lo > 1.0, qPrintable(QString::number(hi - lo)));
        QVERIFY(periods >= 2);
    }

    void paramSpecs()
    {
        FlowProcess p;
        const QList<ParamSpec> specs = p.paramSpecs();
        QStringList keys;
        for (const ParamSpec &s : specs)
            keys << s.key;
        QCOMPARE(keys, (QStringList{"pumpSpeedPct", "hvOpeningPct", "valveCharacteristic", "stictionPct",
                                    "strokeS", "deadTimeS", "ftNoisePct", "ftDampingS"}));
        auto spec = [&specs](const QString &k) {
            for (const ParamSpec &s : specs)
                if (s.key == k)
                    return s;
            return ParamSpec{};
        };
        QCOMPARE(spec("pumpSpeedPct").disturbanceSlot, 0);
        QCOMPARE(spec("hvOpeningPct").disturbanceSlot, 1);
        QVERIFY(spec("pumpSpeedPct").inWindow && spec("hvOpeningPct").inWindow);
        QCOMPARE(spec("valveCharacteristic").choices.size(), 2);
        QVERIFY(spec("valveCharacteristic").inWindow);
        QCOMPARE(spec("valveCharacteristic").defaultValue, 1.0);
        QVERIFY(spec("stictionPct").inWindow);
        QCOMPARE(spec("stictionPct").max, 5.0);
        QCOMPARE(spec("stictionPct").decimals, 1);
        QCOMPARE(spec("strokeS").max, 30.0);
        QCOMPARE(spec("deadTimeS").max, 5.0);
        QCOMPARE(spec("ftNoisePct").max, 5.0);
        QCOMPARE(spec("ftDampingS").max, 10.0);
        for (const QString &k : {QStringLiteral("strokeS"), QStringLiteral("deadTimeS"),
                                 QStringLiteral("ftNoisePct"), QStringLiteral("ftDampingS")}) {
            QVERIFY(!spec(k).inWindow);
            QCOMPARE(spec(k).disturbanceSlot, -1);
        }
        for (const ParamSpec &s : specs) {
            QCOMPARE(p.param(s.key), s.defaultValue);
            QVERIFY(s.min < s.max);
            QVERIFY(std::strlen(s.label) > 0);
        }
        QCOMPARE(p.measurements().size(), 1);
        QCOMPARE(p.measurements().first().tag, QStringLiteral("FT-201"));
        QCOMPARE(p.measurements().first().rangeHi, 200.0);
        QCOMPARE(p.actuators().first().tag, QStringLiteral("FCV-201"));
        QCOMPARE(p.regulatorTag(), QStringLiteral("FIC-201"));
        QCOMPARE(p.kind(), ProcessKind::Flow);
        QVERIFY(std::isnan(p.param(QStringLiteral("nope"))));

        QStringList stateKeys;
        for (const StateValue &v : p.stateValues())
            stateKeys << v.key;
        QCOMPARE(stateKeys, (QStringList{"flowLpm", "steadyFlowLpm", "pumpPressureBar", "valveDpBar", "stemPct"}));
    }

    void setParamClamps()
    {
        FlowProcess p;
        QVERIFY(p.setParam(QStringLiteral("stictionPct"), 9.0));
        QCOMPARE(p.param(QStringLiteral("stictionPct")), 5.0);
        QVERIFY(p.setParam(QStringLiteral("pumpSpeedPct"), -10.0));
        QCOMPARE(p.param(QStringLiteral("pumpSpeedPct")), 0.0);
        QVERIFY(p.setParam(QStringLiteral("deadTimeS"), 99.0));
        QCOMPARE(p.param(QStringLiteral("deadTimeS")), 5.0);
        QVERIFY(p.setParam(QStringLiteral("ftDampingS"), 99.0));
        QCOMPARE(p.param(QStringLiteral("ftDampingS")), 10.0);
        QVERIFY(p.setParam(QStringLiteral("valveCharacteristic"), 0.2));
        QCOMPARE(p.param(QStringLiteral("valveCharacteristic")), 0.0);
        QVERIFY(p.params().characteristic == ValveCharacteristic::Linear);
        QVERIFY(p.setParam(QStringLiteral("valveCharacteristic"), 7.0));
        QCOMPARE(p.param(QStringLiteral("valveCharacteristic")), 1.0);
        QVERIFY(!p.setParam(QStringLiteral("nope"), 1.0));
        FlowParams wild;
        wild.ftNoisePct = 50.0;
        wild.strokeS = -1.0;
        p.setParams(wild);
        QCOMPARE(p.params().ftNoisePct, 5.0);
        QCOMPARE(p.params().strokeS, 0.0);
    }

    void scenarioRoundTrip()
    {
        FlowProcess p;
        Scenario sc;
        sc.process = ProcessKind::Flow;
        for (const ParamSpec &s : p.paramSpecs())
            sc.processSettings.insert(s.key, s.defaultValue);
        sc.processSettings[QStringLiteral("pumpSpeedPct")] = 80.0;
        sc.processSettings[QStringLiteral("hvOpeningPct")] = 70.0;
        sc.processSettings[QStringLiteral("valveCharacteristic")] = 0.0;
        sc.processSettings[QStringLiteral("stictionPct")] = 1.5;
        sc.processSettings[QStringLiteral("strokeS")] = 3.0;
        sc.processSettings[QStringLiteral("deadTimeS")] = 0.5;
        sc.processSettings[QStringLiteral("ftNoisePct")] = 0.5;
        sc.processSettings[QStringLiteral("ftDampingS")] = 1.0;
        sc.pid = flowPid();
        const QByteArray json = scenarioToJson(sc);
        QVERIFY(json.contains("\"process\": \"flow\""));
        QString err;
        const auto back = scenarioFromJson(json, &err);
        QVERIFY2(back.has_value(), qPrintable(err));
        QCOMPARE(back->process, ProcessKind::Flow);
        QCOMPARE(back->processSettings, sc.processSettings);
        QVERIFY(*back == sc);

        // Applied to a loop: the settings reach the process.
        ControlLoop loop(createProcess(ProcessKind::Flow, 1));
        applyScenario(loop, *back);
        QCOMPARE(loop.process().param(QStringLiteral("stictionPct")), 1.5);
        QCOMPARE(loop.process().param(QStringLiteral("valveCharacteristic")), 0.0);
        QCOMPARE(loop.process().param(QStringLiteral("pumpSpeedPct")), 80.0);
    }

    void schematicFillsItsLabels()
    {
        LoopController c;
        c.setProcess(ProcessKind::Flow);
        FlowSchematic s;
        s.refresh(c);
        const QString text = s.labelText(QStringLiteral("ft-value"));
        QVERIFY(text.contains("L/min") && text.contains("mA"));
        const double pv = c.loop().pvPct();
        QCOMPARE(text, QStringLiteral("%1 L/min  %2 mA")
                           .arg(pv * 2.0, 0, 'f', 1)
                           .arg(4.0 + 16.0 * pv / 100.0, 0, 'f', 2));
        QVERIFY(s.labelText(QStringLiteral("fic-value")).startsWith("PV "));
        QVERIFY(s.labelText(QStringLiteral("fic-value")).contains("SP "));
        QVERIFY(s.labelText(QStringLiteral("fic-value")).contains("OUT 50.0 %"));
        QCOMPARE(s.labelText(QStringLiteral("fcv-value")), QStringLiteral("OUT 50.0 %  12.00 mA"));
        QCOMPARE(s.labelText(QStringLiteral("fcv-position")), QStringLiteral("Position 50.0 %"));
        QCOMPARE(s.labelText(QStringLiteral("hv-value")), QStringLiteral("100 % open"));
        QVERIFY(s.labelText(QStringLiteral("pump-value")).startsWith("100 %"));
        QVERIFY(s.labelText(QStringLiteral("pump-value")).contains("bar"));

        c.setParam(QStringLiteral("hvOpeningPct"), 40.0);
        s.refresh(c);
        QCOMPARE(s.labelText(QStringLiteral("hv-value")), QStringLiteral("40 % open"));

        // Process data: hidden by default.
        QVERIFY(!s.processDataVisible());
        QVERIFY(s.labelText(QStringLiteral("process-data")).isEmpty());
        s.setProcessDataVisible(true);
        QVERIFY(s.processDataVisible());
        const QString data = s.labelText(QStringLiteral("process-data"));
        QVERIFY2(data.contains("Flow:") && data.contains("L/min") && data.contains("bar"), qPrintable(data));
        QCOMPARE(data.count('\n'), 4);
        s.setProcessDataVisible(false);
        QVERIFY(s.labelText(QStringLiteral("process-data")).isEmpty());
        QVERIFY(s.view() != nullptr);

        // A controller running another process is ignored.
        FlowSchematic other;
        LoopController level;
        other.refresh(level);
        QVERIFY(other.labelText(QStringLiteral("ft-value")).isEmpty());
    }
};

QTEST_MAIN(TstFlowProcess)
#include "tst_flowprocess.moc"
