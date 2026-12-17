// TemperatureProcess (temperature loop 301): physics, settings, scenario round trip, schematic.
#include "ControlLoop.h"
#include "LoopController.h"
#include "Scenario.h"
#include "TemperatureProcess.h"
#include "TemperatureSchematic.h"

#include <QtTest>

#include <cmath>
#include <memory>

using namespace mbloop;

namespace {

void run(TemperatureProcess &p, double seconds)
{
    const int n = static_cast<int>(std::lround(seconds / p.stepS()));
    for (int i = 0; i < n; ++i)
        p.step();
}

/// Default settings without noise.
TemperatureParams quiet()
{
    TemperatureParams d;
    d.ttNoisePct = 0.0;
    return d;
}

struct StepFit {
    double gain = 0.0;  ///< dPV% / dOUT%
    double deadS = 0.0; ///< apparent dead time L
    double tauS = 0.0;  ///< apparent time constant T
};

/// OUT 50 -> 60 %, noise 0: the 28.3 % and 63.2 % points of the PV give L and T.
StepFit fitStep(TemperatureParams params, double out0 = 50.0, double out1 = 60.0)
{
    params.ttNoisePct = 0.0;
    TemperatureProcess p;
    p.setParams(params);
    p.reset(out0);
    const double pv0 = p.measurementPct(0);
    const double pv1 = p.steadyPvPct(out1);
    p.setCommand(0, out1);
    double t28 = -1.0;
    double t63 = -1.0;
    for (int i = 0; i < 200000 && t63 < 0.0; ++i) {
        p.step();
        const double f = (p.measurementPct(0) - pv0) / (pv1 - pv0);
        if (t28 < 0.0 && f >= 0.283)
            t28 = p.timeS();
        if (t63 < 0.0 && f >= 0.632)
            t63 = p.timeS();
    }
    StepFit fit;
    fit.gain = (pv1 - pv0) / (out1 - out0);
    fit.tauS = 1.5 * (t63 - t28);
    fit.deadS = t63 - fit.tauS;
    return fit;
}

} // namespace

class TstTemperatureProcess : public QObject
{
    Q_OBJECT

private slots:
    void steadyEnergyBalance()
    {
        // 0.0175 kg/s/bar x 0.5 x 3 bar x 2.2 MJ/kg = 57.75 kW into 20 L/min (1395.3 W/K): +41.39 K.
        const TemperatureParams d = quiet();
        QVERIFY(qAbs(TemperatureProcess::steadyTempC(d, 50.0) - 56.388) < 0.01);
        QCOMPARE(TemperatureProcess::steadyTempC(d, 0.0), 15.0);
        // The reset state is at that steady state and stays there.
        TemperatureProcess p;
        p.setParams(d);
        p.reset(50.0);
        QVERIFY(qAbs(p.state().tankTempC - 56.388) < 0.01);
        QCOMPARE(p.state().coilHeatKw, p.state().steamHeatKw);
        QVERIFY(qAbs(p.state().steamHeatKw - 57.75) < 1e-6);
        run(p, 120.0);
        QVERIFY(qAbs(p.state().tankTempC - 56.388) < 0.01);
        QVERIFY(qAbs(p.measurementPct(0) - 56.388) < 0.01);
    }

    void sizingTargets()
    {
        const TemperatureParams d = quiet();
        const double t50 = TemperatureProcess::steadyTempC(d, 50.0);
        const double t100 = TemperatureProcess::steadyTempC(d, 100.0);
        QVERIFY2(t50 >= 55.0 && t50 <= 60.0, qPrintable(QString::number(t50)));
        QVERIFY2(t100 >= 90.0 && t100 < 99.0, qPrintable(QString::number(t100)));
        TemperatureProcess p;
        p.setParams(d);
        p.reset(100.0);
        QVERIFY(!p.state().boiling);
        for (double out : {30.0, 50.0, 70.0, 100.0}) {
            TemperatureParams e = d;
            const double lin = TemperatureProcess::steadyTempC(e, out);
            e.characteristic = ValveCharacteristic::EqualPercentage;
            const double eq = TemperatureProcess::steadyTempC(e, out);
            qInfo("steady at OUT %3.0f %%: linear %.1f, equal %% %.1f degC", out, lin, eq);
        }
        for (double flow : {10.0, 20.0, 40.0}) {
            TemperatureParams e = d;
            e.throughFlowLpm = flow;
            qInfo("steady at %2.0f L/min: OUT 30 %% %.1f, 50 %% %.1f, 70 %% %.1f, 100 %% %.1f degC", flow,
                  TemperatureProcess::steadyTempC(e, 30.0), TemperatureProcess::steadyTempC(e, 50.0),
                  TemperatureProcess::steadyTempC(e, 70.0), TemperatureProcess::steadyTempC(e, 100.0));
        }
    }

    void gainFallsWithFlow()
    {
        TemperatureParams d = quiet();
        auto gain = [](const TemperatureParams &p) {
            return (TemperatureProcess::steadyTempC(p, 60.0) - TemperatureProcess::steadyTempC(p, 40.0)) / 20.0;
        };
        const double g20 = gain(d);
        d.throughFlowLpm = 40.0;
        const double g40 = gain(d);
        QVERIFY(g40 < g20);
        QVERIFY(qAbs(g40 - g20 / 2.0) < 1e-9);
    }

    void characteristicsDiffer()
    {
        TemperatureParams d = quiet();
        const double lin = TemperatureProcess::steadyTempC(d, 30.0);
        d.characteristic = ValveCharacteristic::EqualPercentage;
        const double eq = TemperatureProcess::steadyTempC(d, 30.0);
        QVERIFY(lin - eq > 5.0);
        QCOMPARE(TemperatureProcess::steadyTempC(d, 0.0), d.inletTempC); // tight shut-off
    }

    void noSteamPressure()
    {
        TemperatureParams d = quiet();
        d.steamPressureBar = 0.0;
        QCOMPARE(TemperatureProcess::steadyTempC(d, 100.0), d.inletTempC);
        TemperatureProcess p;
        p.setParams(d);
        p.reset(100.0);
        QCOMPARE(p.state().steamFlowKgH, 0.0);
        QCOMPARE(p.state().coilHeatKw, 0.0);
        run(p, 60.0);
        QVERIFY(qAbs(p.state().tankTempC - d.inletTempC) < 1e-9);
    }

    void boilingClamp()
    {
        TemperatureParams d = quiet();
        d.throughFlowLpm = 5.0;
        d.steamPressureBar = 6.0;
        QCOMPARE(TemperatureProcess::steadyTempC(d, 100.0), 100.0);
        TemperatureProcess p;
        p.setParams(d);
        p.reset(100.0);
        QVERIFY(p.state().boiling);
        QCOMPARE(p.state().tankTempC, 100.0);
        run(p, 30.0);
        QVERIFY(p.state().boiling);
        QVERIFY(p.state().tankTempC <= 100.0);
        QVERIFY(p.measurementPct(0) <= 100.0);
        // Closing the valve ends the boiling.
        p.setCommand(0, 0.0);
        run(p, 600.0);
        QVERIFY(!p.state().boiling);
        QVERIFY(p.state().tankTempC < 100.0);
    }

    void pipeDelay()
    {
        for (double flow : {20.0, 10.0}) {
            TemperatureParams d = quiet();
            d.throughFlowLpm = flow;
            d.coilLagS = 0.0;
            d.thermowellS = 0.0;
            d.strokeS = 0.0;
            TemperatureProcess p;
            p.setParams(d);
            p.reset(50.0);
            QVERIFY(qAbs(p.state().pipeDelayS - 300.0 / flow) < 1e-9);
            const double pv0 = p.measurementPct(0);
            p.setCommand(0, 60.0);
            double moved = -1.0;
            for (int i = 0; i < 100000; ++i) {
                p.step();
                if (qAbs(p.measurementPct(0) - pv0) > 1e-9) {
                    moved = p.timeS();
                    break;
                }
            }
            QVERIFY2(qAbs(moved - 300.0 / flow) < 0.05, qPrintable(QString::number(moved)));
        }
    }

    void pipeDelayFollowsFlow()
    {
        // A flow change shortens the delay of the water already in the pipe.
        TemperatureParams d = quiet();
        d.coilLagS = 0.0;
        d.thermowellS = 0.0;
        d.strokeS = 0.0;
        d.throughFlowLpm = 10.0;
        TemperatureProcess p;
        p.setParams(d);
        p.reset(50.0);
        const double pv0 = p.measurementPct(0);
        p.setCommand(0, 60.0);
        run(p, 5.0);
        p.setParam(QStringLiteral("throughFlowLpm"), 40.0);
        double moved = -1.0;
        for (int i = 0; i < 100000; ++i) {
            p.step();
            if (qAbs(p.measurementPct(0) - pv0) > 1e-3) {
                moved = p.timeS();
                break;
            }
        }
        // The water sent at t = 0 left after 5 s at 10 L/min (0.83 L) and 4.17 L more at 40 L/min.
        QVERIFY2(moved > 5.0 && moved < 5.0 + 4.17 / (40.0 / 60.0) + 1.0, qPrintable(QString::number(moved)));
    }

    void stepResponse()
    {
        const StepFit f20 = fitStep(quiet());
        TemperatureParams d10 = quiet();
        d10.throughFlowLpm = 10.0;
        const StepFit f10 = fitStep(d10, 30.0, 40.0);
        qInfo("step OUT 50 -> 60 at 20 L/min K=%.3f L=%.1f s T=%.1f s; 10 L/min (OUT 30 -> 40) K=%.3f L=%.1f s T=%.1f s",
              f20.gain, f20.deadS, f20.tauS, f10.gain, f10.deadS, f10.tauS);
        QVERIFY(f20.deadS > 30.0 && f20.deadS < 70.0);
        QVERIFY(f20.tauS > 60.0 && f20.tauS < 250.0);
        QVERIFY(f10.deadS > f20.deadS);
        QVERIFY(f10.gain > f20.gain);
        // Settles within a few minutes: 98 % after 5 time constants at the latest.
        TemperatureProcess p;
        p.setParams(quiet());
        p.reset(50.0);
        const double pv0 = p.measurementPct(0);
        const double pv1 = p.steadyPvPct(60.0);
        p.setCommand(0, 60.0);
        run(p, 600.0);
        QVERIFY((p.measurementPct(0) - pv0) / (pv1 - pv0) > 0.97);
    }

    void noiseWithinSetting()
    {
        TemperatureParams d;
        d.ttNoisePct = 0.5;
        TemperatureProcess p(7);
        p.setParams(d);
        p.reset(50.0);
        const double steady = p.steadyPvPct(50.0);
        double maxDev = 0.0;
        double minDev = 0.0;
        for (int i = 0; i < 60000; ++i) {
            p.step();
            const double dev = p.measurementPct(0) - steady;
            maxDev = std::max(maxDev, dev);
            minDev = std::min(minDev, dev);
        }
        QVERIFY(maxDev <= 0.5 + 1e-9 && minDev >= -0.5 - 1e-9);
        QVERIFY(maxDev > 0.05 || minDev < -0.05);
        // Deterministic for a seed.
        TemperatureProcess a(3);
        TemperatureProcess b(3);
        a.setParam(QStringLiteral("ttNoisePct"), 1.0);
        b.setParam(QStringLiteral("ttNoisePct"), 1.0);
        run(a, 20.0);
        run(b, 20.0);
        QCOMPARE(a.measurementPct(0), b.measurementPct(0));
    }

    void inletStepMovesSteadyState()
    {
        TemperatureParams d = quiet();
        TemperatureProcess p;
        p.setParams(d);
        p.reset(50.0);
        const double t0 = p.state().tankTempC;
        p.setParam(QStringLiteral("inletTempC"), 25.0);
        run(p, 1500.0);
        QVERIFY(qAbs(p.state().tankTempC - (t0 + 10.0)) < 0.01);
        QCOMPARE(p.state().inletTempC, 25.0);
        d.inletTempC = 25.0;
        QVERIFY(qAbs(TemperatureProcess::steadyTempC(d, 50.0) - (t0 + 10.0)) < 1e-9);
    }

    void closedLoopPi()
    {
        // IMC (lambda method) PI from the open-loop step fit.
        const StepFit f = fitStep(quiet());
        const double lambda = std::max(f.deadS, f.tauS / 3.0);
        PidSettings pid;
        pid.kp = f.tauS / (f.gain * (lambda + f.deadS));
        pid.tiS = f.tauS;
        pid.tdS = 0.0;
        pid.reverse = true;
        qInfo("IMC PI: Kp=%.2f Ti=%.0f s (K=%.3f L=%.1f T=%.1f lambda=%.1f)", pid.kp, pid.tiS, f.gain,
              f.deadS, f.tauS, lambda);

        ControlLoop loop(std::make_unique<TemperatureProcess>(2));
        loop.reset(50.0);
        const double sp0 = loop.spPct();
        QVERIFY(qAbs(sp0 - 56.388) < 0.01);
        loop.setPid(pid);
        loop.setAuto(true);
        loop.advance(300.0);
        QVERIFY(qAbs(loop.pvPct() - sp0) < 0.5);
        const double sp1 = sp0 + 10.0;
        loop.setSp(sp1);
        double peak = loop.pvPct();
        for (int i = 0; i < 4000; ++i) {
            loop.advance(0.5);
            peak = std::max(peak, loop.pvPct());
        }
        const double overshoot = (peak - sp1) / (sp1 - sp0) * 100.0;
        qInfo("closed loop: peak %.2f, overshoot %.1f %%, final %.2f (SP %.2f)", peak, overshoot,
              loop.pvPct(), sp1);
        QVERIFY(overshoot < 15.0);
        QVERIFY(qAbs(loop.pvPct() - sp1) < 0.5);
    }

    void paramSpecs()
    {
        TemperatureProcess p;
        const QList<ParamSpec> specs = p.paramSpecs();
        QStringList keys;
        for (const ParamSpec &s : specs)
            keys << s.key;
        QCOMPARE(keys, (QStringList{"inletTempC", "throughFlowLpm", "steamPressureBar", "valveCharacteristic",
                                    "strokeS", "coilLagS", "thermowellS", "ttNoisePct"}));
        auto spec = [&specs](const QString &k) {
            for (const ParamSpec &s : specs)
                if (s.key == k)
                    return s;
            return ParamSpec{};
        };
        const ParamSpec inlet = spec("inletTempC");
        QCOMPARE(inlet.min, 0.0);
        QCOMPARE(inlet.max, 50.0);
        QCOMPARE(inlet.defaultValue, 15.0);
        QCOMPARE(inlet.disturbanceSlot, 0);
        QVERIFY(inlet.inWindow);
        QCOMPARE(inlet.decimals, 1);
        QCOMPARE(inlet.unit, QString::fromUtf8("\xC2\xB0" "C"));
        const ParamSpec flow = spec("throughFlowLpm");
        QCOMPARE(flow.min, 5.0);
        QCOMPARE(flow.max, 40.0);
        QCOMPARE(flow.disturbanceSlot, 1);
        const ParamSpec steam = spec("steamPressureBar");
        QCOMPARE(steam.max, 6.0);
        QCOMPARE(steam.disturbanceSlot, 2);
        const ParamSpec ch = spec("valveCharacteristic");
        QCOMPARE(ch.choices.size(), 2);
        QCOMPARE(ch.disturbanceSlot, -1);
        QVERIFY(ch.inWindow);
        for (const QString &k : {QStringLiteral("strokeS"), QStringLiteral("coilLagS"),
                                 QStringLiteral("thermowellS"), QStringLiteral("ttNoisePct")}) {
            QVERIFY(!spec(k).inWindow);
            QCOMPARE(spec(k).disturbanceSlot, -1);
        }
        QCOMPARE(spec("strokeS").max, 60.0);
        QCOMPARE(spec("coilLagS").max, 120.0);
        QCOMPARE(spec("thermowellS").max, 60.0);
        QCOMPARE(spec("ttNoisePct").max, 5.0);
        for (const ParamSpec &s : specs) {
            QCOMPARE(p.param(s.key), s.defaultValue);
            QVERIFY(s.min <= s.defaultValue && s.defaultValue <= s.max);
        }
        QVERIFY(std::isnan(p.param("nope")));
        QVERIFY(!p.setParam("nope", 1.0));

        QCOMPARE(p.title(), "Temperature loop 301");
        QCOMPARE(p.measurements().size(), 1);
        QCOMPARE(p.measurements().at(0).tag, QStringLiteral("TT-301"));
        QCOMPARE(p.actuators().at(0).tag, QStringLiteral("TV-301"));
        QVERIFY(p.actuators().at(0).failClosed);

        const QStringList stateKeys{"tankTempC", "sensorTempC", "steamFlowKgH", "steamHeatKw",
                                    "coilHeatKw", "pipeDelayS", "inletTempC"};
        QStringList got;
        for (const StateValue &v : p.stateValues())
            got << v.key;
        QCOMPARE(got, stateKeys);
    }

    void setParamClamps()
    {
        TemperatureProcess p;
        QVERIFY(p.setParam("inletTempC", 99.0));
        QCOMPARE(p.param("inletTempC"), 50.0);
        QVERIFY(p.setParam("throughFlowLpm", 1.0));
        QCOMPARE(p.param("throughFlowLpm"), 5.0);
        QVERIFY(p.setParam("steamPressureBar", 9.0));
        QCOMPARE(p.param("steamPressureBar"), 6.0);
        QVERIFY(p.setParam("valveCharacteristic", 0.7));
        QCOMPARE(p.param("valveCharacteristic"), 1.0);
        QCOMPARE(int(p.params().characteristic), int(ValveCharacteristic::EqualPercentage));
        QVERIFY(p.setParam("valveCharacteristic", -3.0));
        QCOMPARE(p.param("valveCharacteristic"), 0.0);
        QVERIFY(p.setParam("strokeS", 500.0));
        QCOMPARE(p.param("strokeS"), 60.0);
        QVERIFY(p.setParam("coilLagS", -1.0));
        QCOMPARE(p.param("coilLagS"), 0.0);
        QVERIFY(p.setParam("thermowellS", 100.0));
        QCOMPARE(p.param("thermowellS"), 60.0);
        QVERIFY(p.setParam("ttNoisePct", 50.0));
        QCOMPARE(p.param("ttNoisePct"), 5.0);
        // setParams clamps too and keeps the state.
        TemperatureParams bad;
        bad.throughFlowLpm = 100.0;
        const double t = p.state().tankTempC;
        p.setParams(bad);
        QCOMPARE(p.params().throughFlowLpm, 40.0);
        QCOMPARE(p.state().tankTempC, t);
        p.setStemPct(0, 150.0);
        QCOMPARE(p.stemPct(0), 100.0);
        p.setCommand(0, -5.0);
        QCOMPARE(p.command(0), 0.0);
    }

    void scenarioRoundTrip()
    {
        Scenario sc;
        sc.process = ProcessKind::Temperature;
        sc.processSettings = {{"inletTempC", 22.5},       {"throughFlowLpm", 12.5},
                              {"steamPressureBar", 4.5},  {"valveCharacteristic", 1.0},
                              {"strokeS", 8.0},           {"coilLagS", 45.0},
                              {"thermowellS", 15.0},      {"ttNoisePct", 0.25}};
        sc.state = Scenario::State{};
        sc.state->outPct = 40.0;
        sc.state->spPct = 45.0;
        sc.state->stemPct = 40.0;
        const QByteArray json = scenarioToJson(sc);
        QString err;
        const auto back = scenarioFromJson(json, &err);
        QVERIFY2(back.has_value(), qPrintable(err));
        QCOMPARE(back->process, ProcessKind::Temperature);
        QCOMPARE(back->processSettings, sc.processSettings);
        QVERIFY(back->state.has_value());
        QCOMPARE(back->state->outPct, 40.0);

        ControlLoop loop(std::make_unique<TemperatureProcess>());
        applyScenario(loop, *back);
        auto &proc = static_cast<TemperatureProcess &>(loop.process());
        QCOMPARE(proc.params().inletTempC, 22.5);
        QCOMPARE(proc.params().throughFlowLpm, 12.5);
        QCOMPARE(int(proc.params().characteristic), int(ValveCharacteristic::EqualPercentage));
        QCOMPARE(proc.params().coilLagS, 45.0);
    }

    void schematic()
    {
        LoopController c;
        c.setProcess(ProcessKind::Temperature);
        TemperatureSchematic s;
        s.refresh(c);
        for (const char *name : {"tank-value", "tt-value", "tic-value", "tv-value", "tv-position",
                                 "steam-value", "inlet-value"})
            QVERIFY2(!s.labelText(QString::fromLatin1(name)).isEmpty(), name);
        const QString deg = QString::fromUtf8("\xC2\xB0" "C");
        QVERIFY2(s.labelText("tank-value").contains(deg), qPrintable(s.labelText("tank-value")));
        QVERIFY(s.labelText("tt-value").contains("mA"));
        QVERIFY(s.labelText("tic-value").startsWith("PV "));
        QVERIFY(s.labelText("tv-value").contains("OUT"));
        QVERIFY(s.labelText("steam-value").contains("bar"));
        QVERIFY(s.labelText("inlet-value").contains("L/min"));
        QVERIFY(s.labelText("boiling").isEmpty());

        // Process data: hidden by default, listed when shown.
        QVERIFY(!s.processDataVisible());
        QVERIFY(s.labelText("process-data").isEmpty());
        s.setProcessDataVisible(true);
        QVERIFY(s.processDataVisible());
        QVERIFY(s.labelText("process-data").contains("Pipe delay"));
        s.setProcessDataVisible(false);
        QVERIFY(s.labelText("process-data").isEmpty());

        // Boiling label.
        c.setParam("throughFlowLpm", 5.0);
        c.setParam("steamPressureBar", 6.0);
        c.setOut(100.0);
        c.loop().advance(60.0);
        s.refresh(c);
        QVERIFY(!s.labelText("boiling").isEmpty());

        // A controller running another process is ignored.
        LoopController level;
        TemperatureSchematic other;
        other.refresh(level);
        QVERIFY(other.labelText("tank-value").isEmpty());
    }
};

QTEST_MAIN(TstTemperatureProcess)
#include "tst_temperatureprocess.moc"
