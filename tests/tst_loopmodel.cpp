#include "ControlLoop.h"
#include "LevelProcess.h"
#include "LoopModel.h"
#include "Regulator.h"

#include <QtTest>

#include <cmath>
#include <limits>
#include <vector>

using namespace mbloop;
using namespace mbloop::loop101;

namespace {

/// Parameters with all the dynamics removed (exact, noise-free) unless a test turns them on.
LoopParams plain()
{
    LoopParams p;
    p.deadTimeS = 0.0;
    p.ltNoisePct = 0.0;
    p.ltDampingS = 0.0;
    p.fcvStrokeS = 0.0;
    return p;
}

} // namespace

class TstLoopModel : public QObject
{
    Q_OBJECT
private slots:
    void steadyLevel()
    {
        LoopParams p;
        QVERIFY(qAbs(LoopModel::steadyLevelM(p, 50) - 0.50) < 1e-3);
        QVERIFY(qAbs(LoopModel::steadyLevelM(p, 30) - 0.18) < 1e-3);
        QVERIFY(qAbs(LoopModel::steadyLevelM(p, 70) - 0.98) < 1e-3);
        p.pumpSpeedPct = 50.0; // half the flow -> a quarter of the level
        QVERIFY(qAbs(LoopModel::steadyLevelM(p, 50) - 0.125) < 1e-3);
        p = LoopParams{};
        p.hvOpeningPct = 0.0;
        QVERIFY(std::isinf(LoopModel::steadyLevelM(p, 50)));
        QCOMPARE(LoopModel::steadyLevelM(LoopParams{}, 0.0), 0.0);
        LoopParams q;
        q.pumpSpeedPct = 0.0;
        QCOMPARE(LoopModel::steadyLevelM(q, 50.0), 0.0);
    }

    void resetIsSteady()
    {
        LoopParams p = plain();
        LoopModel m;
        m.reset(p, 50.0);
        QVERIFY(qAbs(m.state().levelM - 0.5) < 1e-3);
        QVERIFY(qAbs(m.state().pvPct - 50.0) < 0.1);
        const double h0 = m.state().levelM;
        m.advance(600.0);
        QVERIFY(qAbs(m.state().levelM - h0) < 1e-4);
        QVERIFY(qAbs(m.state().pvPct - 50.0) < 0.1);
        QVERIFY(qAbs(m.state().timeS - 600.0) < 1e-6);
        QVERIFY(!m.state().overflowing);
    }

    void stepResponseTau()
    {
        LoopParams p = plain();
        LoopModel m;
        m.reset(p, 50.0);
        const double h0 = m.state().levelM;
        const double h1 = LoopModel::steadyLevelM(p, 60.0);
        // Linearised time constant tau = 2 A h / Qhv, taken at the mean of the two operating points.
        const double hMean = 0.5 * (h0 + h1);
        const double qMean = kHvCoefficient * 0.5 * std::sqrt(hMean);
        const double tau = 2.0 * kTankAreaM2 * hMean / qMean;

        m.setOut(60.0);
        const double target = h0 + 0.632 * (h1 - h0);
        double t632 = -1.0;
        for (int i = 0; i < 100000 && t632 < 0.0; ++i) {
            m.advance(0.1);
            if (m.state().levelM >= target)
                t632 = m.state().timeS;
        }
        qInfo() << "t63.2 =" << t632 << "expected tau =" << tau;
        QVERIFY(t632 > 0.0);
        QVERIFY(qAbs(t632 - tau) / tau < 0.10);

        m.advance(20.0 * tau);
        QVERIFY(qAbs(m.state().levelM - h1) < 5e-4);
    }

    void smallStepMatchesLinearTau()
    {
        // For a small step the response is the exponential with the operating-point tau.
        LoopParams p = plain();
        LoopModel m;
        m.reset(p, 50.0);
        const double h0 = m.state().levelM;
        const double h1 = LoopModel::steadyLevelM(p, 51.0);
        const double tau = 2.0 * kTankAreaM2 * h0 / (kHvCoefficient * 0.5 * std::sqrt(h0));
        m.setOut(51.0);
        const double target = h0 + 0.632 * (h1 - h0);
        double t632 = -1.0;
        for (int i = 0; i < 100000 && t632 < 0.0; ++i) {
            m.advance(0.1);
            if (m.state().levelM >= target)
                t632 = m.state().timeS;
        }
        QVERIFY(t632 > 0.0);
        QVERIFY(qAbs(t632 - tau) / tau < 0.03);
    }

    void deadTime()
    {
        LoopParams p = plain();
        p.deadTimeS = 5.0;
        LoopModel m;
        m.reset(p, 50.0);
        const double h0 = m.state().levelM;
        m.setOut(70.0);
        m.advance(4.9);
        QVERIFY(qAbs(m.state().levelM - h0) < 1e-9);
        QVERIFY(m.state().qFcv > m.state().qIn);
        m.advance(0.3);
        QVERIFY(m.state().levelM > h0 + 1e-6);
    }

    void deadTimeChangeKeepsHistory()
    {
        LoopParams p = plain();
        p.deadTimeS = 5.0;
        LoopModel m;
        m.reset(p, 50.0);
        m.setOut(70.0);
        m.advance(2.0);
        p.deadTimeS = 10.0; // longer: padded with the oldest value
        m.setParams(p);
        const double qOld = m.state().qIn;
        m.advance(0.5);
        QVERIFY(qAbs(m.state().qIn - qOld) < 1e-12);
        p.deadTimeS = 0.0;
        m.setParams(p);
        m.advance(0.01);
        QVERIFY(qAbs(m.state().qIn - m.state().qFcv) < 1e-15);
    }

    void stroke()
    {
        LoopParams p = plain();
        p.fcvStrokeS = 5.0;
        LoopModel m;
        m.reset(p, 0.0);
        m.setOut(100.0);
        m.advance(2.5);
        QVERIFY(qAbs(m.state().stemPct - 50.0) < 0.5);
        m.advance(2.5);
        QVERIFY(qAbs(m.state().stemPct - 100.0) < 0.5);
        m.advance(1.0);
        QCOMPARE(m.state().stemPct, 100.0);
        m.setOut(0.0);
        m.advance(5.1);
        QCOMPARE(m.state().stemPct, 0.0);
    }

    void overflow()
    {
        LoopParams p = plain();
        LoopModel m;
        m.reset(p, 100.0); // steady level 1.96 m -> clamped to the overflow
        QVERIFY(qAbs(m.state().levelM - kOverflowLevelM) < 1e-12);
        m.advance(0.05);
        QVERIFY(m.state().overflowing);
        m.advance(100.0);
        QVERIFY(qAbs(m.state().levelM - kOverflowLevelM) < 1e-9);
        QVERIFY(m.state().overflowing);
        const double expected = m.state().qIn - m.state().qHv;
        QVERIFY(qAbs(m.state().qOverflow - expected) < 1e-9);
        QVERIFY(m.state().qOverflow > 1e-4);

        // Drops back below the overflow when OUT is reduced.
        m.setOut(40.0);
        m.advance(300.0);
        QVERIFY(!m.state().overflowing);
        QVERIFY(m.state().levelM < kOverflowLevelM);
        QCOMPARE(m.state().qOverflow, 0.0);
    }

    void ltDamping()
    {
        LoopParams p = plain();
        p.ltDampingS = 5.0;
        LoopModel m;
        m.reset(p, 50.0);
        m.setOut(70.0);
        m.advance(20.0);
        const double truePct = m.state().levelM * 100.0;
        QVERIFY(truePct > 50.0);
        QVERIFY(m.state().pvPct < truePct);
        QVERIFY(m.state().pvPct > 50.0);
        // The lag converges to the true level in a steady state.
        LoopModel s;
        s.reset(p, 50.0);
        s.setLevelM(0.2);
        QVERIFY(qAbs(s.state().pvPct - 20.0) < 1e-9); // setLevelM sets the lag too
        s.setOut(0.0);
        s.setStemPct(0.0);
        s.setLevelM(0.0);
        QCOMPARE(s.state().pvPct, 0.0);
    }

    void ltNoise()
    {
        LoopParams p = plain();
        p.ltNoisePct = 0.2;
        LoopModel m(7);
        m.reset(p, 50.0);
        std::vector<double> pv;
        bool nonzero = false;
        double prev = m.state().pvPct;
        int changes = 0;
        for (int i = 0; i < 1000; ++i) {
            m.advance(kStepS);
            const double pct = m.state().levelM * 100.0;
            QVERIFY(qAbs(m.state().pvPct - pct) <= 0.2 + 1e-9);
            if (qAbs(m.state().pvPct - pct) > 1e-6)
                nonzero = true;
            if (m.state().pvPct != prev)
                ++changes;
            prev = m.state().pvPct;
        }
        QVERIFY(nonzero);
        QVERIFY(changes <= 101); // new value only every 100 ms of simulation time
        QVERIFY(changes >= 50);

        // Constant within each 100 ms window.
        LoopModel w(7);
        w.reset(p, 50.0);
        for (int k = 0; k < 20; ++k) {
            w.advance(kStepS);
            const double first = w.state().pvPct;
            for (int i = 1; i < 10; ++i) {
                w.advance(kStepS);
                if (i < 9)
                    QCOMPARE(w.state().pvPct, first);
            }
        }
    }

    void noiseSeed()
    {
        LoopParams p = plain();
        p.ltNoisePct = 1.0;
        LoopModel a(5), b(5), c(6);
        a.reset(p, 50.0);
        b.reset(p, 50.0);
        c.reset(p, 50.0);
        bool diff = false;
        for (int i = 0; i < 300; ++i) {
            a.advance(0.1);
            b.advance(0.1);
            c.advance(0.1);
            QCOMPARE(a.state().pvPct, b.state().pvPct);
            if (a.state().pvPct != c.state().pvPct)
                diff = true;
        }
        QVERIFY(diff);
    }

    void advanceCarry()
    {
        LoopParams p;
        p.ltNoisePct = 0.5;
        LoopModel a(3), b(3);
        a.reset(p, 40.0);
        b.reset(p, 40.0);
        a.setOut(60.0);
        b.setOut(60.0);
        a.advance(1.0);
        for (int i = 0; i < 100; ++i)
            b.advance(0.01);
        QCOMPARE(a.state().levelM, b.state().levelM);
        QCOMPARE(a.state().pvPct, b.state().pvPct);
        QCOMPARE(a.state().stemPct, b.state().stemPct);
        QCOMPARE(a.state().qIn, b.state().qIn);
        QCOMPARE(a.state().timeS, b.state().timeS);

        // Sub-step calls accumulate.
        LoopModel c(3), d(3);
        c.reset(p, 40.0);
        d.reset(p, 40.0);
        for (int i = 0; i < 10; ++i)
            c.advance(0.004);
        d.advance(0.04);
        QCOMPARE(c.state().timeS, d.state().timeS);
        QCOMPARE(c.state().levelM, d.state().levelM);
        c.advance(0.0);
        QCOMPARE(c.state().timeS, d.state().timeS);
    }

    void clamping()
    {
        LoopParams p;
        p.pumpSpeedPct = 150.0;
        p.hvOpeningPct = -5.0;
        p.deadTimeS = 99.0;
        p.ltNoisePct = 50.0;
        p.ltDampingS = 500.0;
        p.fcvStrokeS = 1000.0;
        LoopModel m;
        m.setParams(p);
        QCOMPARE(m.params().pumpSpeedPct, 100.0);
        QCOMPARE(m.params().hvOpeningPct, 0.0);
        QCOMPARE(m.params().deadTimeS, 30.0);
        QCOMPARE(m.params().ltNoisePct, 5.0);
        QCOMPARE(m.params().ltDampingS, 60.0);
        QCOMPARE(m.params().fcvStrokeS, 120.0);
        p.pumpSpeedPct = -1.0;
        p.deadTimeS = -2.0;
        m.setParams(p);
        QCOMPARE(m.params().pumpSpeedPct, 0.0);
        QCOMPARE(m.params().deadTimeS, 0.0);

        m.setOut(150.0);
        QCOMPARE(m.state().outPct, 100.0);
        m.setOut(-1.0);
        QCOMPARE(m.state().outPct, 0.0);
        m.setSp(120.0);
        QCOMPARE(m.state().spPct, 100.0);
        m.setSp(-3.0);
        QCOMPARE(m.state().spPct, 0.0);
        m.setStemPct(130.0);
        QCOMPARE(m.state().stemPct, 100.0);
        m.setStemPct(-1.0);
        QCOMPARE(m.state().stemPct, 0.0);
        m.setLevelM(5.0);
        QCOMPARE(m.state().levelM, kOverflowLevelM);
        m.setLevelM(-1.0);
        QCOMPARE(m.state().levelM, 0.0);
    }

    void hvClosedAndPumpOff()
    {
        // HV closed: nothing drains, the level only rises.
        LoopParams p = plain();
        p.hvOpeningPct = 0.0;
        LoopModel m;
        m.reset(p, 50.0);
        QCOMPARE(m.state().levelM, kOverflowLevelM); // steady state is infinite -> overflow level
        m.setLevelM(0.2);
        m.advance(10.0);
        QCOMPARE(m.state().qHv, 0.0);
        QVERIFY(m.state().levelM > 0.2);

        // Pump off: no inflow, the tank drains.
        LoopParams q = plain();
        q.pumpSpeedPct = 0.0;
        LoopModel n;
        n.reset(q, 50.0);
        n.setLevelM(0.5);
        n.advance(10.0);
        QCOMPARE(n.state().qFcv, 0.0);
        QCOMPARE(n.state().qIn, 0.0);
        QVERIFY(n.state().levelM < 0.5);
        n.advance(20000.0);
        QVERIFY(n.state().levelM >= 0.0);
        QVERIFY(n.state().levelM < 0.01);
    }

    void fillPipe()
    {
        LoopParams p = plain();
        p.deadTimeS = 3.0;
        LoopModel m;
        m.reset(p, 20.0);
        m.setOut(80.0);
        m.setStemPct(80.0);
        m.fillPipe();
        m.advance(0.01);
        QVERIFY(qAbs(m.state().qIn - m.state().qFcv) < 1e-15);
        QVERIFY(qAbs(m.state().qFcv - kFcvMaxFlowM3s * 0.8) < 1e-12);
    }

    // ---- LIC-101 PID (v1.3.1) -------------------------------------------------------------
    void pidSetpointStepSettles()
    {
        LoopParams p;
        p.ltNoisePct = 0.0;
        LoopModel m;
        m.reset(p, 50.0);
        m.setAuto(true);
        m.advance(60.0);
        QVERIFY(qAbs(m.state().pvPct - 50.0) < 0.1); // stays put at SP = PV
        m.setSp(60.0);
        const double t0 = m.state().timeS;
        double peak = 0.0, settledAt = -1.0;
        for (int i = 0; i < 6000; ++i) { // 600 s in 0.1 s
            m.advance(0.1);
            peak = std::max(peak, m.state().pvPct);
            const bool inBand = qAbs(m.state().pvPct - 60.0) <= 0.5;
            if (!inBand)
                settledAt = -1.0;
            else if (settledAt < 0.0)
                settledAt = m.state().timeS - t0;
        }
        qInfo("SP step 50->60: peak %.2f %%, enters +-0.5 %% band for good at %.1f s", peak, settledAt);
        QVERIFY(settledAt >= 0.0 && settledAt < 300.0);
        QVERIFY(peak < 66.0); // modest overshoot, no sustained oscillation
        QVERIFY(qAbs(m.state().pvPct - 60.0) < 0.1);
    }

    void pidProportionalOnlyOffset()
    {
        LoopParams p = plain();
        PidSettings pid;
        pid.tiS = 0.0;
        LoopModel m;
        m.reset(p, 50.0);
        m.setPid(pid);
        m.setAuto(true); // bias = OUT - Kp e = 50 (frozen, manual reset)
        m.advance(10.0);
        QVERIFY(qAbs(m.state().outPct - 50.0) < 0.1);
        m.setSp(60.0);
        m.advance(600.0);
        // theory: PV = 200 (OUT/100)^2, OUT = 50 + Kp (60 - PV), x = OUT/100: 200x^2 + 100x - 110 = 0
        const double x = (-100.0 + std::sqrt(10000.0 + 88000.0)) / 400.0;
        const double out = 100.0 * x, pv = 200.0 * x * x;
        QVERIFY(qAbs(m.state().outPct - out) < 0.2);
        QVERIFY(qAbs(m.state().pvPct - pv) < 0.2);
        // permanent offset = (OUT_ss - bias) / Kp
        QVERIFY(qAbs((m.state().spPct - m.state().pvPct) - (out - 50.0) / pid.kp) < 0.2);
        QVERIFY(m.state().spPct - m.state().pvPct > 2.0);
    }

    void pidZeroTiBumpless()
    {
        LoopParams p = plain();
        PidSettings pid;
        pid.tiS = 0.0;
        LoopModel m;
        m.reset(p, 50.0);
        m.setSp(57.0);
        m.setOut(40.0);
        m.advance(1.0);
        m.setPid(pid);
        m.setAuto(true);
        QCOMPARE(m.state().outPct, 40.0);
        m.advance(0.1); // first PID execution: still no jump
        QVERIFY(qAbs(m.state().outPct - 40.0) < 0.5);

        // Ti 30 -> 0 while in Auto does not jump OUT either.
        LoopModel n;
        n.reset(p, 50.0);
        n.setSp(57.0);
        n.setOut(40.0);
        n.advance(1.0);
        n.setAuto(true);
        n.advance(20.0);
        const double o = n.state().outPct;
        PidSettings z = n.pid();
        z.tiS = 0.0;
        n.setPid(z);
        QCOMPARE(n.state().outPct, o);
        n.advance(0.1);
        QVERIFY(qAbs(n.state().outPct - o) < 0.5);
    }

    void pidBumplessEntryAndKpChange()
    {
        LoopParams p;
        p.ltNoisePct = 0.0;
        LoopModel m;
        m.reset(p, 50.0);
        m.setSp(57.0); // error 7 %
        m.setOut(40.0);
        m.advance(5.0);
        const double before = m.state().outPct;
        QCOMPARE(before, 40.0);
        m.setAuto(true);
        QVERIFY(m.isAuto() && m.state().autoMode);
        QCOMPARE(m.state().outPct, before); // not touched at that instant
        m.advance(0.1);                     // first PID execution
        QVERIFY(qAbs(m.state().outPct - before) < 0.2);
        m.advance(10.0);
        const double o1 = m.state().outPct;
        PidSettings pid = m.pid();
        pid.kp = 4.0;
        m.setPid(pid);
        QCOMPARE(m.state().outPct, o1);
        m.advance(0.1);
        QVERIFY(qAbs(m.state().outPct - o1) < 0.5); // only the natural change over 0.1 s
    }

    void pidAntiWindup()
    {
        LoopParams p;
        p.ltNoisePct = 0.0;
        p.pumpSpeedPct = 50.0; // the level cannot get above about 25 %: OUT saturates
        LoopModel m;
        m.reset(p, 50.0);
        PidSettings pid;
        pid.kp = 2.0;
        m.setPid(pid);
        m.setAuto(true);
        m.setSp(100.0);
        m.advance(200.0);
        QVERIFY(m.state().outPct > 99.0); // saturated (P alone is about 150 %)
        m.setSp(10.0);
        const double t0 = m.state().timeS;
        double leftAt = -1.0;
        for (int i = 0; i < 600 && leftAt < 0.0; ++i) {
            m.advance(0.1);
            if (m.state().outPct < 90.0)
                leftAt = m.state().timeS - t0;
        }
        QVERIFY(leftAt >= 0.0);
        QVERIFY(leftAt < 1.0); // within a few PID periods
    }

    void pidDirectActionRunsAway()
    {
        LoopParams p;
        p.ltNoisePct = 0.0;
        LoopModel m;
        m.reset(p, 50.0);
        PidSettings pid;
        pid.reverse = false;
        m.setPid(pid);
        m.setAuto(true);
        m.setSp(70.0); // SP above PV: direct action closes the valve
        m.advance(60.0);
        QCOMPARE(m.state().outPct, 0.0);
        QVERIFY(m.state().pvPct < 45.0);
    }

    void pidNoDerivativeKickOnSetpoint()
    {
        PidSettings pid;
        pid.kp = 2.0;
        pid.tiS = 30.0;
        pid.tdS = 10.0;
        LoopModel m;
        m.reset(plain(), 50.0);
        m.setPid(pid);
        m.setAuto(true);
        m.advance(0.2); // SP = PV: OUT stays at 50
        const double o0 = m.state().outPct;
        m.setSp(55.0);
        m.advance(0.1); // one PID execution after the step; PV hardly moved
        QVERIFY(qAbs((m.state().outPct - o0) - 2.0 * 5.0) < 0.2); // Kp * dSP only
    }

    void dampingFiltersNoise()
    {
        // v1.3.2: the noise enters before the transmitter damping, so the damping smooths it.
        LoopParams p = plain();
        p.ltNoisePct = 0.2;
        p.ltDampingS = 2.0;
        LoopModel m(11);
        m.reset(p, 50.0);
        m.advance(20.0);
        double maxDev = 0.0;
        for (int i = 0; i < 3000; ++i) {
            m.advance(kStepS);
            maxDev = std::max(maxDev, qAbs(m.state().pvPct - m.state().levelM * 100.0));
        }
        QVERIFY2(maxDev < 0.08, qPrintable(QString::number(maxDev))); // undamped: up to 0.2
    }

    void derivativeCalmWithDefaultTransmitter()
    {
        // Default LT-101 (noise 0.05 %, damping 2 s) and an aggressive PID with derivative:
        // at steady state OUT must not chatter (the derivative sees the damped reading).
        LoopModel m(5);
        m.reset(LoopParams{}, 50.0);
        PidSettings pid;
        pid.kp = 2.8;
        pid.tiS = 15.0;
        pid.tdS = 5.0;
        m.setPid(pid);
        m.setAuto(true);
        m.advance(300.0);
        double lo = 100.0, hi = 0.0;
        for (int i = 0; i < 600; ++i) { // 60 s
            m.advance(0.1);
            lo = std::min(lo, m.state().outPct);
            hi = std::max(hi, m.state().outPct);
        }
        QVERIFY2(hi - lo < 1.0, qPrintable(QStringLiteral("OUT swing %1 %").arg(hi - lo)));
    }

    void pidDerivativeStillSettles()
    {
        LoopParams p;
        p.ltNoisePct = 0.0;
        PidSettings pid;
        pid.tdS = 5.0;
        LoopModel m;
        m.reset(p, 50.0);
        m.setPid(pid);
        m.setAuto(true);
        m.setSp(60.0);
        m.advance(400.0);
        QVERIFY(qAbs(m.state().pvPct - 60.0) < 0.5);
    }

    void pidSetOutIgnoredInAutoAndResetReturnsToManual()
    {
        LoopModel m;
        m.reset(plain(), 50.0);
        PidSettings pid;
        pid.kp = 3.0;
        pid.tiS = 12.0;
        pid.reverse = false;
        m.setPid(pid);
        m.setAuto(true);
        m.setOut(10.0);
        QCOMPARE(m.state().outPct, 50.0);
        m.reset(plain(), 50.0);
        QVERIFY(!m.isAuto() && !m.state().autoMode);
        QVERIFY(m.pid() == pid); // settings are kept
        m.setOut(10.0);
        QCOMPARE(m.state().outPct, 10.0);
        m.advance(5.0);
        QCOMPARE(m.state().outPct, 10.0); // Manual: the PID does not run
    }

    void pidSettingsClamped()
    {
        LoopModel m;
        PidSettings pid;
        pid.kp = 500.0;
        pid.tiS = -3.0;
        pid.tdS = 9999.0;
        m.setPid(pid);
        QCOMPARE(m.pid().kp, 100.0);
        QCOMPARE(m.pid().tiS, 0.0);
        QCOMPARE(m.pid().tdS, 600.0);
    }

    // ---- Pumped outlet (integrating level) -------------------------------------------------
    void pumpOutletRampIsConstant()
    {
        LoopParams p = plain();
        p.outletMode = OutletMode::Pump;
        p.outletPumpLpm = 150.0;
        LoopModel m;
        m.reset(p, 60.0); // OUT 60 % -> 180 L/min in, 150 out
        QVERIFY(std::isnan(LoopModel::steadyLevelM(p, 60.0)));
        QCOMPARE(m.state().levelM, 0.5); // no steady level: starts at half the tank
        const double qIn = kFcvMaxFlowM3s * 0.6;
        const double qPump = 150.0 / 60000.0;
        const double rate = (qIn - qPump) / kTankAreaM2; // m/s
        m.advance(10.0);
        QVERIFY(qAbs(m.state().levelM - (0.5 + rate * 10.0)) < 1e-6);
        QVERIFY(qAbs(m.state().qHv - qPump) < 1e-12);
        const double h1 = m.state().levelM;
        m.advance(20.0); // same slope later: independent of the level
        QVERIFY(qAbs((m.state().levelM - h1) - rate * 20.0) < 1e-6);
        QVERIFY(qAbs(m.state().qHv - qPump) < 1e-12);
    }

    void pumpOutletBalancedHoldsLevel()
    {
        LoopParams p = plain();
        p.outletMode = OutletMode::Pump;
        p.outletPumpLpm = 150.0;
        QVERIFY(qAbs(LoopModel::balancingOutPct(p) - 50.0) < 1e-9);
        p.pumpSpeedPct = 50.0; // half the FCV flow: needs OUT 100 % for 150 L/min
        QVERIFY(qAbs(LoopModel::balancingOutPct(p) - 100.0) < 1e-9);
        p.pumpSpeedPct = 100.0;
        LoopModel m;
        m.reset(p, LoopModel::balancingOutPct(p));
        m.advance(300.0);
        QVERIFY(qAbs(m.state().levelM - 0.5) < 1e-9);
        // Valve mode: the flow of HV-102 at half level.
        LoopParams v = plain();
        QVERIFY(qAbs(LoopModel::balancingOutPct(v) - 50.0) < 1e-2);
        LoopParams z = plain();
        z.pumpSpeedPct = 0.0;
        QVERIFY(std::isnan(LoopModel::balancingOutPct(z)));
    }

    void pumpOutletResetShowsPumpFlowAndSpAtLevel()
    {
        LoopParams p = plain();
        p.outletMode = OutletMode::Pump;
        p.outletPumpLpm = 90.0;
        LoopModel m;
        m.reset(p, LoopModel::balancingOutPct(p));
        QVERIFY(qAbs(m.state().outPct - 30.0) < 1e-6);
        QCOMPARE(m.state().spPct, 50.0);
        QVERIFY(qAbs(m.state().pvPct - 50.0) < 1e-6);
        QVERIFY(qAbs(m.state().qHv - 90.0 / 60000.0) < 1e-12);
    }

    void pumpOutletEmptyingStepCapsOutflow()
    {
        LoopParams p = plain();
        p.outletMode = OutletMode::Pump;
        p.outletPumpLpm = 200.0;
        LoopModel m;
        m.reset(p, 20.0);
        for (int i = 0; i < 20000 && m.state().levelM > 0.0; ++i) {
            const double before = m.state().levelM;
            m.advance(kStepS);
            const double avail = m.state().qIn + before * kTankAreaM2 / kStepS;
            QVERIFY(m.state().qHv <= avail + 1e-12);
            // mass balance
            QVERIFY(qAbs((m.state().levelM - before) * kTankAreaM2 / kStepS
                         - (m.state().qIn - m.state().qHv)) < 1e-9);
        }
        QCOMPARE(m.state().levelM, 0.0);
    }

    void pumpOutletEmptiesAndClampsAtZero()
    {
        LoopParams p = plain();
        p.outletMode = OutletMode::Pump;
        p.outletPumpLpm = 200.0;
        LoopModel m;
        m.reset(p, 20.0); // 60 L/min in, 200 out: drains
        m.advance(600.0);
        QCOMPARE(m.state().levelM, 0.0);
        // At level 0 the pump gives only what comes in.
        QVERIFY(qAbs(m.state().qHv - m.state().qIn) < 1e-12);
        QVERIFY(m.state().qHv < 200.0 / 60000.0);
        QVERIFY(m.state().pvPct >= 0.0);
        // The tank fills again once the inflow exceeds the pump.
        m.setOut(100.0);
        m.advance(60.0);
        QVERIFY(m.state().levelM > 0.0);
    }

    void pumpOutletFillsToOverflow()
    {
        LoopParams p = plain();
        p.outletMode = OutletMode::Pump;
        p.outletPumpLpm = 0.0;
        LoopModel m;
        m.reset(p, 100.0);
        m.advance(300.0);
        QVERIFY(m.state().overflowing);
        QCOMPARE(m.state().levelM, kOverflowLevelM);
        // Pump flow equals the inflow minus the overflow.
        QVERIFY(qAbs(m.state().qOverflow - m.state().qIn) < 1e-9);
    }

    void pumpOutletIgnoresHvAndClampsFlow()
    {
        LoopParams p = plain();
        p.outletMode = OutletMode::Pump;
        p.outletPumpLpm = 500.0; // clamped to 300
        p.hvOpeningPct = 0.0;
        LoopModel m;
        m.reset(p, 50.0);
        QCOMPARE(m.params().outletPumpLpm, 300.0);
        m.setParams(p);
        p.outletPumpLpm = -5.0;
        m.setParams(p);
        QCOMPARE(m.params().outletPumpLpm, 0.0);
        QVERIFY(LoopParams{} == LoopParams{});
        QCOMPARE(LoopParams{}.outletPumpLpm, 150.0);
        QVERIFY(LoopParams{}.outletMode == OutletMode::Valve);
    }

    // ---- Relay test ---------------------------------------------------------------------------
    void relayReverseSwitchesWithHysteresis()
    {
        LoopParams p = plain();
        LoopModel m;
        m.reset(p, 40.0);
        m.setSp(50.0);
        m.setRelay(RelaySettings{.dPct = 10.0, .hPct = 2.0});
        m.setRelayOn(true);
        QVERIFY(m.isRelay() && !m.isAuto());
        QCOMPARE(m.state().relayBiasPct, 40.0);
        QCOMPARE(m.state().outPct, 40.0); // unchanged until PV leaves the band
        m.advance(0.2);
        // PV about 40 %, far below SP - h: OUT = bias + d
        QVERIFY(m.state().pvPct < 48.0);
        QCOMPARE(m.state().outPct, 50.0);
        // Raise PV into the band: OUT stays.
        m.setLevelM(0.49);
        m.advance(0.2);
        QCOMPARE(m.state().outPct, 50.0);
        // Above SP + h: OUT = bias - d.
        m.setLevelM(0.53);
        m.advance(0.2);
        QCOMPARE(m.state().outPct, 30.0);
        // Back in the band: stays at bias - d.
        m.setLevelM(0.51);
        m.advance(0.2);
        QCOMPARE(m.state().outPct, 30.0);
        // Below SP - h again.
        m.setLevelM(0.47);
        m.advance(0.2);
        QCOMPARE(m.state().outPct, 50.0);
    }

    void relayDirectActionSwapsSides()
    {
        LoopParams p = plain();
        LoopModel m;
        m.reset(p, 40.0);
        m.setSp(50.0);
        PidSettings pid;
        pid.reverse = false;
        m.setPid(pid);
        m.setRelay(RelaySettings{.dPct = 10.0, .hPct = 1.0});
        m.setRelayOn(true);
        m.setLevelM(0.30); // PV low -> Direct: OUT down
        m.advance(0.2);
        QCOMPARE(m.state().outPct, 30.0);
        m.setLevelM(0.70); // PV high -> OUT up
        m.advance(0.2);
        QCOMPARE(m.state().outPct, 50.0);
    }

    void relayLeavingReturnsToManualWithBias()
    {
        LoopModel m;
        m.reset(plain(), 40.0);
        m.setSp(90.0);
        m.setRelay(RelaySettings{.dPct = 15.0, .hPct = 0.5});
        m.setRelayOn(true);
        m.advance(0.3);
        QCOMPARE(m.state().outPct, 55.0);
        m.setOut(10.0); // ignored in Relay
        QCOMPARE(m.state().outPct, 55.0);
        m.setRelayOn(false);
        QVERIFY(!m.isRelay());
        QVERIFY(!m.isAuto());
        QCOMPARE(m.state().outPct, 40.0);
        m.setOut(20.0); // writable again
        QCOMPARE(m.state().outPct, 20.0);
    }

    void relayClampsOutAndSettings()
    {
        LoopModel m;
        m.reset(plain(), 95.0);
        m.setSp(100.0);
        m.setRelay(RelaySettings{.dPct = 80.0, .hPct = 50.0}); // clamped to 50 and 10
        QCOMPARE(m.relay().dPct, 50.0);
        QCOMPARE(m.relay().hPct, 10.0);
        m.setRelay(RelaySettings{.dPct = -1.0, .hPct = -1.0});
        QCOMPARE(m.relay().dPct, 0.0);
        QCOMPARE(m.relay().hPct, 0.0);
        QCOMPARE(RelaySettings{}.dPct, 10.0);
        QCOMPARE(RelaySettings{}.hPct, 0.5);
        m.setRelay(RelaySettings{.dPct = 20.0, .hPct = 0.5});
        m.setRelayOn(true);
        m.advance(0.3);
        QCOMPARE(m.state().outPct, 100.0); // 95 + 20 clamped
    }

    void relayAutoInteraction()
    {
        LoopModel m;
        m.reset(plain(), 40.0);
        m.setAuto(true);
        m.setRelayOn(true); // from Auto: leaves Auto, bias = OUT
        QVERIFY(m.isRelay() && !m.isAuto());
        QCOMPARE(m.state().relayBiasPct, 40.0);
        m.advance(0.3);
        const double out = m.state().outPct;
        QVERIFY(out != 40.0);
        m.setAuto(true); // ends the relay first: Manual with bias, then Auto bumpless
        QVERIFY(m.isAuto() && !m.isRelay());
        QCOMPARE(m.state().outPct, 40.0);
        m.setRelayOn(true);
        m.reset(plain(), 50.0); // a reset ends the relay
        QVERIFY(!m.isRelay() && !m.isAuto());
    }

    void relayOscillatesAroundSetpoint()
    {
        // Closed loop on the real process: a limit cycle around SP with period of tens of seconds.
        LoopParams p;
        p.ltNoisePct = 0.0;
        LoopModel m;
        m.reset(p, 50.0);
        m.setSp(50.0);
        m.setLevelM(0.40);
        m.setRelay(RelaySettings{.dPct = 10.0, .hPct = 0.5});
        m.setRelayOn(true);
        int switches = 0;
        double last = m.state().outPct;
        for (int i = 0; i < 6000; ++i) { // 600 s in 0.1 s
            m.advance(0.1);
            if (m.state().outPct != last) {
                ++switches;
                last = m.state().outPct;
            }
        }
        QVERIFY2(switches >= 4, qPrintable(QString::number(switches)));
        QVERIFY(m.state().outPct == 60.0 || m.state().outPct == 40.0);
    }

    // --- 1.4.2: the regulator alone, the control loop, the level process
    void regulatorBumplessAuto()
    {
        Regulator r;
        r.reset(40.0, 50.0);
        r.setPid(PidSettings{.kp = 2.0, .tiS = 10.0, .tdS = 0.0, .reverse = true}, 45.0);
        QCOMPARE(r.mode(), RegulatorMode::Manual);
        r.setAuto(true, 45.0);
        QCOMPARE(r.mode(), RegulatorMode::Auto);
        QCOMPARE(r.outPct(), 40.0); // no jump at the transfer
        r.execute(45.0, 0.1);       // e = 5: P = 10, I = 30 + 2 / 10 * 5 * 0.1
        QVERIFY(qAbs(r.outPct() - 40.1) < 1e-9);
        // leaving Auto keeps OUT, and OUT can be set again
        r.setAuto(false, 45.0);
        QCOMPARE(r.outPct(), r.outPct());
        QVERIFY(qAbs(r.outPct() - 40.1) < 1e-9);
        r.setOut(10.0);
        QCOMPARE(r.outPct(), 10.0);
        // setOut is ignored in Auto
        r.setAuto(true, 45.0);
        r.setOut(80.0);
        QCOMPARE(r.outPct(), 10.0);
        // changing Kp in Auto does not make OUT jump
        r.setPid(PidSettings{.kp = 5.0, .tiS = 10.0, .tdS = 0.0, .reverse = true}, 45.0);
        QCOMPARE(r.outPct(), 10.0);
        // Cascade is not available yet
        QVERIFY(!r.setMode(RegulatorMode::Cascade, 45.0));
        QCOMPARE(r.mode(), RegulatorMode::Auto);
        QVERIFY(r.setMode(RegulatorMode::Manual, 45.0));
        QCOMPARE(r.mode(), RegulatorMode::Manual);
    }

    void regulatorAntiWindup()
    {
        Regulator r;
        r.reset(50.0, 100.0);
        r.setPid(PidSettings{.kp = 1.0, .tiS = 1.0, .tdS = 0.0, .reverse = true}, 0.0);
        r.setAuto(true, 0.0);
        for (int i = 0; i < 1000; ++i) // 100 s saturated at 100 %
            r.execute(0.0, 0.1);
        QCOMPARE(r.outPct(), 100.0);
        r.setSp(0.0); // e = 0: a wound-up integral would hold OUT at 100 for a long time
        r.execute(0.0, 0.1);
        QVERIFY2(r.outPct() <= 1.0, qPrintable(QString::number(r.outPct())));
    }

    void regulatorRelay()
    {
        Regulator r;
        r.reset(50.0, 50.0);
        r.setRelay(RelaySettings{.dPct = 10.0, .hPct = 0.5});
        r.setRelayOn(true, 50.0);
        QVERIFY(r.isRelay());
        QCOMPARE(r.relayBiasPct(), 50.0);
        r.execute(40.0, 0.1); // PV below SP - h: OUT = bias + d
        QCOMPARE(r.outPct(), 60.0);
        r.execute(50.2, 0.1); // inside the band: unchanged
        QCOMPARE(r.outPct(), 60.0);
        r.execute(51.0, 0.1); // above SP + h
        QCOMPARE(r.outPct(), 40.0);
        r.setOut(70.0); // ignored in Relay
        QCOMPARE(r.outPct(), 40.0);
        // Direct action swaps the two
        r.setPid(PidSettings{.kp = 1.0, .tiS = 30.0, .tdS = 0.0, .reverse = false}, 51.0);
        r.execute(40.0, 0.1);
        QCOMPARE(r.outPct(), 40.0);
        r.execute(60.0, 0.1);
        QCOMPARE(r.outPct(), 60.0);
        // settings are clamped
        r.setRelay(RelaySettings{.dPct = 99.0, .hPct = 99.0});
        QCOMPARE(r.relay().dPct, 50.0);
        QCOMPARE(r.relay().hPct, 10.0);
        // Auto ends the relay (OUT = bias) and takes over bumplessly
        r.setAuto(true, 50.0);
        QVERIFY(r.isAuto() && !r.isRelay());
        QCOMPARE(r.outPct(), 50.0);
        // setRelayOn(false) from Relay returns to Manual with OUT = bias
        r.setAuto(false, 50.0);
        r.setOut(30.0);
        r.setRelayOn(true, 50.0);
        r.execute(10.0, 0.1);
        r.setRelayOn(false, 50.0);
        QCOMPARE(r.mode(), RegulatorMode::Manual);
        QCOMPARE(r.outPct(), 30.0);
    }

    void controlLoopCarryAndEquivalence()
    {
        // many small advances equal one big one, in Manual and in Auto
        for (const bool autoMode : {false, true}) {
            ControlLoop a(createProcess(ProcessKind::Level, 7));
            ControlLoop b(createProcess(ProcessKind::Level, 7));
            for (ControlLoop *l : {&a, &b}) {
                l->reset(50.0);
                l->setPid(PidSettings{.kp = 2.0, .tiS = 20.0, .tdS = 1.0, .reverse = true});
                l->setSp(60.0);
                l->setAuto(autoMode);
            }
            a.advance(30.0);
            for (int i = 0; i < 6000; ++i)
                b.advance(0.005);
            QCOMPARE(a.timeS(), b.timeS());
            QCOMPARE(a.pvPct(), b.pvPct());
            QCOMPARE(a.outPct(), b.outPct());
            QCOMPARE(a.stemPct(), b.stemPct());
        }
        // advance(0) and negative values do nothing
        ControlLoop c(createProcess(ProcessKind::Level));
        c.advance(0.0);
        c.advance(-1.0);
        QCOMPARE(c.timeS(), 0.0);
        // a remainder below one step is kept: 0.004 s three times = 1 step
        c.advance(0.004);
        c.advance(0.004);
        QCOMPARE(c.timeS(), 0.0);
        c.advance(0.004);
        QVERIFY(qAbs(c.timeS() - 0.01) < 1e-12);
    }

    void loopModelIsAControlLoopOnLevelProcess()
    {
        LoopModel m(3);
        ControlLoop c(std::make_unique<LevelProcess>(3));
        const LoopParams p;
        m.reset(p, 50.0);
        static_cast<LevelProcess &>(c.process()).setParams(p);
        c.reset(50.0);
        for (ControlLoop *l : {static_cast<ControlLoop *>(&m), &c}) {
            l->setPid(PidSettings{.kp = 3.0, .tiS = 25.0, .tdS = 2.0, .reverse = true});
            l->setSp(65.0);
            l->setAuto(true);
            l->advance(120.0);
        }
        QCOMPARE(m.pvPct(), c.pvPct());
        QCOMPARE(m.outPct(), c.outPct());
        QCOMPARE(m.state().levelM, static_cast<LevelProcess &>(c.process()).physicalState().levelM);
        QVERIFY(m.state().autoMode);
        QCOMPARE(m.state().outPct, m.outPct());
        QCOMPARE(m.state().spPct, 65.0);
    }

    void levelProcessSpecs()
    {
        LevelProcess lp;
        const QList<ParamSpec> specs = lp.paramSpecs();
        QStringList keys;
        for (const ParamSpec &sp : specs)
            keys << sp.key;
        QVERIFY(keys.contains("pumpSpeedPct") && keys.contains("hvOpeningPct") && keys.contains("outletPumpLpm"));
        QVERIFY(keys.contains("outletMode") && keys.contains("deadTimeS") && keys.contains("ltNoisePct"));
        QVERIFY(keys.contains("ltDampingS") && keys.contains("fcvStrokeS"));
        for (const ParamSpec &sp : specs) {
            QVERIFY2(sp.min < sp.max, qPrintable(sp.key));
            QVERIFY(sp.defaultValue >= sp.min && sp.defaultValue <= sp.max);
            QCOMPARE(lp.param(sp.key), sp.defaultValue);
            if (sp.disturbanceSlot >= 0)
                QVERIFY(sp.inWindow);
        }
        // the slots and their object names
        auto find = [&specs](const QString &key) {
            for (const ParamSpec &sp : specs)
                if (sp.key == key)
                    return sp;
            return ParamSpec{};
        };
        QCOMPARE(find("pumpSpeedPct").disturbanceSlot, 0);
        QCOMPARE(find("hvOpeningPct").disturbanceSlot, 1);
        QCOMPARE(find("outletPumpLpm").disturbanceSlot, 2);
        QCOMPARE(find("outletPumpLpm").max, 300.0);
        QCOMPARE(find("pumpSpeedPct").objectName, QString("pumpSlider"));
        QCOMPARE(find("outletMode").choices.size(), 2);
        QVERIFY(!find("outletMode").inWindow);
        // setParam clamps, rounds a choice, refuses an unknown key
        QVERIFY(lp.setParam("pumpSpeedPct", 150.0));
        QCOMPARE(lp.param("pumpSpeedPct"), 100.0);
        QVERIFY(lp.setParam("outletMode", 0.7));
        QCOMPARE(lp.params().outletMode, OutletMode::Pump);
        QVERIFY(!lp.setParam("nope", 1.0));
        QVERIFY(std::isnan(lp.param("nope")));
        QCOMPARE(lp.measurements().size(), 1);
        QCOMPARE(lp.measurements().first().tag, QString("LT-101"));
        QCOMPARE(lp.actuators().first().tag, QString("FCV-101"));
        QCOMPARE(lp.regulatorTag(), QString("LIC-101"));
        // steady PV: 100 h / H
        lp.setParams(LoopParams{});
        QVERIFY(qAbs(lp.steadyPvPct(50.0) - 50.0) < 0.1);
        lp.setParam("outletMode", 1.0);
        QVERIFY(std::isnan(lp.steadyPvPct(50.0)));
    }
};

QTEST_MAIN(TstLoopModel)
#include "tst_loopmodel.moc"
