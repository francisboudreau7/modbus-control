#include "Recorder.h"
#include "SampleBatch.h"
#include "StepAnalysis.h"
#include "Tag.h"
#include "Tuning.h"

#include <QtTest>

#include <algorithm>
#include <cmath>
#include <functional>
#include <random>

using namespace mb;

namespace {

constexpr TagId kPv = 1;
constexpr TagId kCo = 2;

TagSample good(TagId id, double value)
{
    TagSample s;
    s.tagId = id;
    s.value = value;
    s.quality = Quality::Good;
    return s;
}

SampleBatch batch(double t, QList<TagSample> samples)
{
    SampleBatch b;
    b.t = t;
    b.samples = std::move(samples);
    return b;
}

/// Recording every 0.1 s over [0, endS] with the PV (tag 1) and the CO (tag 2).
Recorder build(double endS, const std::function<double(double)> &pv,
               const std::function<double(double)> &co)
{
    Recorder rec;
    const int n = int(std::lround(endS * 10.0));
    for (int i = 0; i <= n; ++i) {
        const double t = i / 10.0;
        rec.append(batch(t, {good(kPv, pv(t)), good(kCo, co(t))}));
    }
    return rec;
}

/// CO 20 -> 30 at t = 20 s (the sample at 20 s already holds 30).
double coStep(double t)
{
    return t >= 20.0 ? 30.0 : 20.0;
}

/// CO 20 -> 30 at 20 s and back to 20 at 50 s.
double coPulse(double t)
{
    return (t >= 20.0 && t < 50.0) ? 30.0 : 20.0;
}

/// Ramp with dead time: level 40, slope `before` all along, plus `rate` per s from 20 s + L.
double tank(double t, double L, double rate, double before = 0.0)
{
    return 40.0 + before * (t - 20.0) + (t > 20.0 + L ? rate * (t - 20.0 - L) : 0.0);
}

/// Pulse response: ramp from 22 s to 52 s at 0.5 per s, then the PV holds.
double pulsePv(double t)
{
    const double run = std::min(t, 52.0) - 22.0;
    return 40.0 + (run > 0.0 ? 0.5 * run : 0.0);
}

AnalysisSettings withCo()
{
    AnalysisSettings s;
    s.deltaCoTagId = kCo;
    return s;
}

KeptResult kept(double pvAtStart, double deltaCo, double gain,
                ProcessType type = ProcessType::SelfRegulating, double deltaPv = 8.0)
{
    KeptResult k;
    k.label = QStringLiteral("k");
    k.processType = type;
    k.pvAtStart = pvAtStart;
    k.deltaCo = deltaCo;
    k.gain = gain;
    k.deltaPv = type == ProcessType::Integrating ? 0.0 : deltaPv;
    return k;
}

void verifyRow(const TuningRow &row, ControllerKind kind, double kp, std::optional<double> ti,
               std::optional<double> td)
{
    QVERIFY(row.kind == kind);
    QVERIFY(row.available);
    QVERIFY(row.kp.has_value());
    QVERIFY2(std::abs(*row.kp - kp) < 1e-9 * std::max(1.0, std::abs(kp)),
             qPrintable(QString::number(*row.kp)));
    QCOMPARE(row.ti.has_value(), ti.has_value());
    if (ti)
        QVERIFY(std::abs(*row.ti - *ti) < 1e-9);
    QCOMPARE(row.td.has_value(), td.has_value());
    if (td)
        QVERIFY(std::abs(*row.td - *td) < 1e-9);
}

} // namespace

class TstIntegrating : public QObject
{
    Q_OBJECT
private slots:
    void plainStepWithCoTag();
    void plainStepWithoutCoTag();
    void noDeltaCo();
    void cursorsInAnyOrder();
    void slopeBeforeTheStep();
    void pulseTest();
    void pulseWithLargerReturn();
    void coStepOverSeveralSamples();
    void coNoiseIsNotAStep();
    void noisyFlatPvDoesNotRamp();
    void negativeResponses();
    void parallelLines();
    void withNoise();
    void errors();
    void modelInTheLoop();
    void modelValue();

    void checkNoDeltaCoAndNoModel();
    void checkNegativeDeadTime();
    void checkLooksSelfRegulating();
    void checkRampBeforeStep();
    void checkFitPoor();
    void checksEmptyWhenInvalid();
    void checksInEnumOrder();

    void looksIntegratingOnRamp();
    void looksIntegratingNotOnSettlingFopdt();

    void keptGainVaries();
    void keptUpDownDiffer();
    void keptSeparatesProcessTypes();

    void tuneIntegratingZieglerNichols();
    void tuneIntegratingImcAndSimc();
    void tuneIntegratingCohenCoonUnavailable();
    void tuneIntegratingInvalid_data();
    void tuneIntegratingInvalid();
};

void TstIntegrating::plainStepWithCoTag()
{
    const Recorder rec = build(100.0, [](double t) { return tank(t, 2.0, 0.5); }, coStep);
    const IntegratingResult r = analyzeIntegrating(rec, kPv, 10.0, 80.0, withCo());
    QVERIFY2(r.valid, qPrintable(r.error));
    QVERIFY(!r.pulse);
    QVERIFY(std::isnan(r.pulseEnd));
    QCOMPARE(r.tagId, kPv);
    QCOMPARE(r.t1, 10.0);
    QCOMPARE(r.t2, 80.0);
    QVERIFY(std::abs(r.stepTime - 20.0) < 1e-9);
    QVERIFY(std::abs(r.slopeBefore) < 1e-9);
    QVERIFY(std::abs(r.slopeAfter - 0.5) < 1e-9);
    QVERIFY(std::abs(r.levelAtStep - 40.0) < 1e-9);
    QVERIFY(r.deltaCo.has_value());
    QVERIFY(std::abs(*r.deltaCo - 10.0) < 1e-9);
    QVERIFY(r.kv.has_value());
    QVERIFY(std::abs(*r.kv - 0.05) < 1e-9);
    QVERIFY(r.deadTime.has_value());
    QVERIFY(std::abs(*r.deadTime - 2.0) < 1e-6);
    QVERIFY(r.fitRms.has_value() && *r.fitRms < 1e-6);
    QVERIFY(r.fitRmsPercent.has_value() && *r.fitRmsPercent < 1e-6);
    // The after line passes through the ramp.
    QVERIFY(std::abs(r.afterValue - (40.0 + 0.5 * (r.afterTime - 22.0))) < 1e-9);
    QVERIFY(checkIntegrating(rec, r).isEmpty());
}

void TstIntegrating::plainStepWithoutCoTag()
{
    // No CO tag: the step is at C1 and the CO step is typed.
    const Recorder rec = build(100.0, [](double t) { return tank(t, 2.0, 0.5); }, coStep);
    AnalysisSettings s;
    s.manualDeltaCo = 10.0;
    const IntegratingResult r = analyzeIntegrating(rec, kPv, 20.0, 80.0, s);
    QVERIFY2(r.valid, qPrintable(r.error));
    QCOMPARE(r.stepTime, 20.0);
    QCOMPARE(r.slopeBefore, 0.0); // fewer than 3 samples before the step
    QVERIFY(std::abs(r.levelAtStep - 40.0) < 1e-9);
    QVERIFY(r.kv.has_value() && std::abs(*r.kv - 0.05) < 1e-9);
    QVERIFY(r.deadTime.has_value() && std::abs(*r.deadTime - 2.0) < 1e-6);
    QVERIFY(!r.pulse);
    // A CO tag id that is not recorded behaves like no CO tag and no manual delta CO.
    AnalysisSettings missing;
    missing.deltaCoTagId = 77;
    missing.manualDeltaCo = 10.0;
    const IntegratingResult m = analyzeIntegrating(rec, kPv, 20.0, 80.0, missing);
    QVERIFY(m.valid);
    QCOMPARE(m.stepTime, 20.0);
    QVERIFY(!m.deltaCo.has_value());
    // The CO tag may not be the PV itself.
    AnalysisSettings same;
    same.deltaCoTagId = kPv;
    QVERIFY(!analyzeIntegrating(rec, kPv, 20.0, 80.0, same).deltaCo.has_value());
}

void TstIntegrating::noDeltaCo()
{
    const Recorder rec = build(100.0, [](double t) { return tank(t, 2.0, 0.5); }, coStep);
    const IntegratingResult r = analyzeIntegrating(rec, kPv, 20.0, 80.0, AnalysisSettings{});
    QVERIFY(r.valid);
    QVERIFY(!r.deltaCo.has_value());
    QVERIFY(!r.kv.has_value());
    QVERIFY(r.deadTime.has_value());
    QVERIFY(checkIntegrating(rec, r).contains(IntegratingCheck::NoDeltaCo));
}

void TstIntegrating::cursorsInAnyOrder()
{
    const Recorder rec = build(100.0, [](double t) { return tank(t, 2.0, 0.5); }, coStep);
    const IntegratingResult a = analyzeIntegrating(rec, kPv, 10.0, 80.0, withCo());
    const IntegratingResult b = analyzeIntegrating(rec, kPv, 80.0, 10.0, withCo());
    QVERIFY(b.valid);
    QCOMPARE(b.t1, 10.0);
    QCOMPARE(b.t2, 80.0);
    QCOMPARE(b.slopeAfter, a.slopeAfter);
    QCOMPARE(*b.deadTime, *a.deadTime);
}

void TstIntegrating::slopeBeforeTheStep()
{
    // The PV drifts at 0.1 per s before the step; the ramp adds 0.5 per s after the dead time.
    const Recorder rec = build(100.0, [](double t) { return tank(t, 2.0, 0.5, 0.1); }, coStep);
    const IntegratingResult r = analyzeIntegrating(rec, kPv, 10.0, 80.0, withCo());
    QVERIFY2(r.valid, qPrintable(r.error));
    QVERIFY(std::abs(r.slopeBefore - 0.1) < 1e-9);
    QVERIFY(std::abs(r.slopeAfter - 0.6) < 1e-9);
    QVERIFY(std::abs(r.levelAtStep - 40.0) < 1e-9);
    QVERIFY(r.kv.has_value() && std::abs(*r.kv - 0.05) < 1e-9); // (0.6 - 0.1) / 10
    QVERIFY(r.deadTime.has_value() && std::abs(*r.deadTime - 2.0) < 1e-6);
    QVERIFY(r.fitRms.has_value() && *r.fitRms < 1e-6);
    QVERIFY(checkIntegrating(rec, r).contains(IntegratingCheck::RampBeforeStep));
}

void TstIntegrating::pulseTest()
{
    const Recorder rec = build(100.0, pulsePv, coPulse);
    const IntegratingResult r = analyzeIntegrating(rec, kPv, 10.0, 90.0, withCo());
    QVERIFY2(r.valid, qPrintable(r.error));
    QVERIFY(r.pulse);
    QVERIFY(std::abs(r.stepTime - 20.0) < 1e-9);
    QVERIFY(std::abs(r.pulseEnd - 50.0) < 1e-9);
    QVERIFY(r.deltaCo.has_value() && std::abs(*r.deltaCo - 10.0) < 1e-9);
    QVERIFY(std::abs(r.slopeAfter - 0.5) < 1e-9); // measured on [38, 50]
    QVERIFY(r.kv.has_value() && std::abs(*r.kv - 0.05) < 1e-9);
    QVERIFY(r.deadTime.has_value() && std::abs(*r.deadTime - 2.0) < 1e-6);
    QVERIFY(r.fitRms.has_value() && *r.fitRms < 1e-6);
    // After the pulse the model PV holds the value reached at pulseEnd + L (and the before slope).
    QVERIFY(std::abs(integratingModelValue(r, 51.0) - pulsePv(51.0)) < 1e-6);
    QVERIFY(std::abs(integratingModelValue(r, 52.0) - 55.0) < 1e-6);
    QVERIFY(std::abs(integratingModelValue(r, 90.0) - 55.0) < 1e-6);
    // A second CO move that does not bring the CO back is not a pulse.
    const Recorder twoSteps = build(100.0, [](double t) { return tank(t, 2.0, 0.5); },
                                    [](double t) { return t < 20.0 ? 20.0 : (t < 60.0 ? 30.0 : 35.0); });
    const IntegratingResult s = analyzeIntegrating(twoSteps, kPv, 10.0, 90.0, withCo());
    QVERIFY(s.valid);
    QVERIFY(!s.pulse);
    QVERIFY(std::abs(s.stepTime - 20.0) < 1e-9);
    QVERIFY(std::abs(*s.deltaCo - 10.0) < 1e-9);
    // A return to within 20 % of the first jump still counts as a pulse ...
    const Recorder nearly = build(100.0, pulsePv, [](double t) {
        return (t >= 20.0 && t < 50.0) ? 30.0 : (t < 20.0 ? 20.0 : 21.5);
    });
    QVERIFY(analyzeIntegrating(nearly, kPv, 10.0, 90.0, withCo()).pulse);
    // ... but not when it ends 30 % off.
    const Recorder notQuite = build(100.0, pulsePv, [](double t) {
        return (t >= 20.0 && t < 50.0) ? 30.0 : (t < 20.0 ? 20.0 : 23.0);
    });
    QVERIFY(!analyzeIntegrating(notQuite, kPv, 10.0, 90.0, withCo()).pulse);
}

void TstIntegrating::pulseWithLargerReturn()
{
    // The CO comes back a little past its start (18.5): the return edge (-11.5) is larger than the
    // first (+10), but the step is still the first edge and the pulse is recognised.
    const Recorder rec = build(100.0, pulsePv, [](double t) {
        return (t >= 20.0 && t < 50.0) ? 30.0 : (t < 20.0 ? 20.0 : 18.5);
    });
    const IntegratingResult r = analyzeIntegrating(rec, kPv, 10.0, 90.0, withCo());
    QVERIFY2(r.valid, qPrintable(r.error));
    QVERIFY(r.pulse);
    QVERIFY(std::abs(r.stepTime - 20.0) < 1e-9);
    QVERIFY(std::abs(r.pulseEnd - 50.0) < 1e-9);
    QVERIFY(std::abs(*r.deltaCo - 10.0) < 1e-9);
    QVERIFY(std::abs(*r.kv - 0.05) < 1e-9);
    QVERIFY(std::abs(*r.deadTime - 2.0) < 1e-6);
}

void TstIntegrating::coStepOverSeveralSamples()
{
    // A rate-limited CO: 20 -> 30 in five moves of 2 (20.0 .. 20.4 s). ΔCO is the whole move.
    const auto ramp = [](double t) {
        if (t < 19.95)
            return 20.0;
        const int k = int(std::lround((t - 20.0) * 10.0)) + 1;
        return 20.0 + 2.0 * std::min(k, 5);
    };
    const Recorder rec = build(100.0, [](double t) { return tank(t, 2.0, 0.5); }, ramp);
    const IntegratingResult r = analyzeIntegrating(rec, kPv, 10.0, 80.0, withCo());
    QVERIFY2(r.valid, qPrintable(r.error));
    QVERIFY(std::abs(r.stepTime - 20.0) < 1e-9);
    QVERIFY2(std::abs(*r.deltaCo - 10.0) < 1e-9, qPrintable(QString::number(*r.deltaCo)));
    QVERIFY(std::abs(*r.kv - 0.05) < 1e-9);
    // A step caught mid-transition by the poll: 20, 25, 30.
    const Recorder mid = build(100.0, [](double t) { return tank(t, 2.0, 0.5); }, [](double t) {
        return t < 19.95 ? 20.0 : (t < 20.05 ? 25.0 : 30.0);
    });
    const IntegratingResult m = analyzeIntegrating(mid, kPv, 10.0, 80.0, withCo());
    QVERIFY2(m.valid, qPrintable(m.error));
    QVERIFY(std::abs(*m.deltaCo - 10.0) < 1e-9);
    QVERIFY(std::abs(*m.kv - 0.05) < 1e-9);
}

void TstIntegrating::coNoiseIsNotAStep()
{
    // C1 after the real step: the CO readback only has noise, so there is no step and no ΔCO.
    std::mt19937 gen(3);
    std::normal_distribution<double> noise(0.0, 0.05);
    Recorder rec;
    for (int i = 0; i <= 1000; ++i) {
        const double t = i / 10.0;
        rec.append(batch(t, {good(kPv, tank(t, 2.0, 0.5)), good(kCo, 30.0 + noise(gen))}));
    }
    const IntegratingResult r = analyzeIntegrating(rec, kPv, 30.0, 80.0, withCo());
    QVERIFY(!r.deltaCo.has_value());
    QVERIFY(!r.kv.has_value());
    QVERIFY(std::abs(r.stepTime - 30.0) < 1e-9);
    // A real step with the same noise is still found.
    Recorder stepped;
    std::mt19937 gen2(3);
    for (int i = 0; i <= 1000; ++i) {
        const double t = i / 10.0;
        stepped.append(batch(t, {good(kPv, tank(t, 2.0, 0.5)), good(kCo, coStep(t) + noise(gen2))}));
    }
    const IntegratingResult s = analyzeIntegrating(stepped, kPv, 10.0, 80.0, withCo());
    QVERIFY2(s.valid, qPrintable(s.error));
    QVERIFY(std::abs(s.stepTime - 20.0) < 1e-9);
    QVERIFY(std::abs(*s.deltaCo - 10.0) < 0.3);
}

void TstIntegrating::noisyFlatPvDoesNotRamp()
{
    std::mt19937 gen(11);
    std::normal_distribution<double> noise(0.0, 0.05);
    Recorder rec;
    for (int i = 0; i <= 1000; ++i) {
        const double t = i / 10.0;
        rec.append(batch(t, {good(kPv, 40.0 + noise(gen)), good(kCo, coStep(t))}));
    }
    const IntegratingResult r = analyzeIntegrating(rec, kPv, 10.0, 80.0, withCo());
    QVERIFY(!r.valid);
    QCOMPARE(r.error, QStringLiteral("The PV does not ramp after the step"));
}

void TstIntegrating::negativeResponses()
{
    // CO down, PV ramps down: Kv > 0.
    const Recorder down = build(100.0, [](double t) { return tank(t, 2.0, -0.5); },
                                [](double t) { return t >= 20.0 ? 10.0 : 20.0; });
    const IntegratingResult d = analyzeIntegrating(down, kPv, 10.0, 80.0, withCo());
    QVERIFY2(d.valid, qPrintable(d.error));
    QVERIFY(std::abs(*d.deltaCo + 10.0) < 1e-9);
    QVERIFY(std::abs(d.slopeAfter + 0.5) < 1e-9);
    QVERIFY(std::abs(*d.kv - 0.05) < 1e-9);
    QVERIFY(std::abs(*d.deadTime - 2.0) < 1e-6);
    // CO up, PV ramps down: Kv < 0 and the tuning gets a negative Kp.
    const Recorder neg = build(100.0, [](double t) { return tank(t, 2.0, -0.5); }, coStep);
    const IntegratingResult n = analyzeIntegrating(neg, kPv, 10.0, 80.0, withCo());
    QVERIFY(n.valid);
    QVERIFY(std::abs(*n.kv + 0.05) < 1e-9);
    const QList<TuningRow> rows = tuneIntegrating(*n.kv, *n.deadTime, TuningRule::ZieglerNichols);
    QCOMPARE(rows.size(), 3);
    QVERIFY(*rows[0].kp < 0.0);
}

void TstIntegrating::parallelLines()
{
    // The same slope before and after: valid, but no dead time.
    const Recorder rec = build(100.0, [](double t) { return 40.0 + 0.3 * (t - 20.0); }, coStep);
    const IntegratingResult r = analyzeIntegrating(rec, kPv, 10.0, 80.0, withCo());
    QVERIFY2(r.valid, qPrintable(r.error));
    QVERIFY(!r.deadTime.has_value());
    QVERIFY(!r.fitRms.has_value());
    QVERIFY(!r.fitRmsPercent.has_value());
    QVERIFY(std::isnan(integratingModelValue(r, 50.0)));
    QVERIFY(r.kv.has_value() && std::abs(*r.kv) < 1e-9);
    const QList<IntegratingCheck> checks = checkIntegrating(rec, r);
    QVERIFY(checks.contains(IntegratingCheck::NoModel));
    QVERIFY(!checks.contains(IntegratingCheck::LooksSelfRegulating));
}

void TstIntegrating::withNoise()
{
    std::mt19937 gen(7);
    std::normal_distribution<double> noise(0.0, 0.05);
    Recorder rec;
    for (int i = 0; i <= 1000; ++i) {
        const double t = i / 10.0;
        rec.append(batch(t, {good(kPv, tank(t, 2.0, 0.5) + noise(gen)), good(kCo, coStep(t))}));
    }
    const IntegratingResult r = analyzeIntegrating(rec, kPv, 10.0, 80.0, withCo());
    QVERIFY2(r.valid, qPrintable(r.error));
    QVERIFY(std::abs(*r.kv - 0.05) < 0.05 * 0.02);
    QVERIFY(std::abs(*r.deadTime - 2.0) < 0.2);
    QVERIFY(r.fitRms.has_value() && std::abs(*r.fitRms - 0.05) < 0.02);
    QVERIFY(r.fitRmsPercent.has_value() && *r.fitRmsPercent < 3.0);
    QVERIFY(checkIntegrating(rec, r).isEmpty());
}

void TstIntegrating::errors()
{
    const Recorder rec = build(100.0, [](double t) { return tank(t, 2.0, 0.5); }, coStep);
    IntegratingResult r = analyzeIntegrating(rec, kPv, kNaN, 80.0, withCo());
    QVERIFY(!r.valid);
    QCOMPARE(r.error, QStringLiteral("Place both cursors"));
    r = analyzeIntegrating(rec, kPv, 10.0, kNaN, withCo());
    QCOMPARE(r.error, QStringLiteral("Place both cursors"));

    r = analyzeIntegrating(Recorder{}, kPv, 10.0, 80.0, withCo());
    QVERIFY(!r.valid);
    QCOMPARE(r.error, QStringLiteral("No data at C1"));
    r = analyzeIntegrating(rec, 9, 10.0, 80.0, withCo()); // a tag that was never recorded
    QCOMPARE(r.error, QStringLiteral("No data at C1"));
    QCOMPARE(r.t1, 10.0);
    QCOMPARE(r.t2, 80.0);

    // Only a few samples after the step.
    r = analyzeIntegrating(rec, kPv, 19.0, 20.2, withCo());
    QVERIFY(!r.valid);
    QCOMPARE(r.error, QStringLiteral("Not enough data after the step to measure the ramp"));
    // The end of the range at the step time.
    r = analyzeIntegrating(rec, kPv, 10.0, 20.0, withCo());
    QCOMPARE(r.error, QStringLiteral("Not enough data after the step to measure the ramp"));

    // A flat PV does not ramp.
    const Recorder flat = build(100.0, [](double) { return 40.0; }, coStep);
    r = analyzeIntegrating(flat, kPv, 10.0, 80.0, withCo());
    QVERIFY(!r.valid);
    QCOMPARE(r.error, QStringLiteral("The PV does not ramp after the step"));
    QVERIFY(checkIntegrating(flat, r).isEmpty());
}

void TstIntegrating::modelInTheLoop()
{
    // Integrating tank dy/dt = Kv (u(t - L) - u0), simulated with the CO step in the recorder.
    constexpr double kKv = 0.03;
    constexpr double kDelay = 3.0;
    constexpr double dt = 0.1;
    Recorder rec;
    double y = 12.0;
    for (int i = 0; i <= 1200; ++i) {
        const double t = i * dt;
        rec.append(batch(t, {good(kPv, y), good(kCo, coStep(t))}));
        y += dt * kKv * (coStep(t - kDelay) - 20.0);
    }
    const IntegratingResult r = analyzeIntegrating(rec, kPv, 12.0, 100.0, withCo());
    QVERIFY2(r.valid, qPrintable(r.error));
    QVERIFY(std::abs(*r.kv - kKv) < 0.05 * kKv);
    QVERIFY(std::abs(*r.deadTime - kDelay) < 0.05 * kDelay);
    QVERIFY(checkIntegrating(rec, r).isEmpty());

    // The same with a step down: the PV falls.
    Recorder falling;
    y = 80.0;
    for (int i = 0; i <= 1200; ++i) {
        const double t = i * dt;
        const double co = t >= 20.0 ? 10.0 : 20.0;
        falling.append(batch(t, {good(kPv, y), good(kCo, co)}));
        y += dt * kKv * ((t - kDelay >= 20.0 ? 10.0 : 20.0) - 20.0);
    }
    const IntegratingResult f = analyzeIntegrating(falling, kPv, 12.0, 100.0, withCo());
    QVERIFY(f.valid);
    QVERIFY(std::abs(*f.kv - kKv) < 0.05 * kKv);
    QVERIFY(std::abs(*f.deadTime - kDelay) < 0.05 * kDelay);
}

void TstIntegrating::modelValue()
{
    const Recorder rec = build(100.0, [](double t) { return tank(t, 2.0, 0.5, 0.1); }, coStep);
    const IntegratingResult r = analyzeIntegrating(rec, kPv, 10.0, 80.0, withCo());
    QVERIFY(r.valid);
    QVERIFY(std::abs(integratingModelValue(r, 15.0) - 39.5) < 1e-6); // before line
    QVERIFY(std::abs(integratingModelValue(r, 22.0) - 40.2) < 1e-6); // the ramp starts
    QVERIFY(std::abs(integratingModelValue(r, 42.0) - (40.0 + 0.1 * 22.0 + 0.5 * 20.0)) < 1e-6);
    // Invalid or without dead time: NaN.
    QVERIFY(std::isnan(integratingModelValue(IntegratingResult{}, 10.0)));
    IntegratingResult noL = r;
    noL.deadTime.reset();
    QVERIFY(std::isnan(integratingModelValue(noL, 30.0)));
}

void TstIntegrating::checkNoDeltaCoAndNoModel()
{
    IntegratingResult r;
    r.valid = true;
    r.t1 = 0.0;
    r.t2 = 10.0;
    r.stepTime = 2.0;
    r.slopeAfter = 1.0;
    r.deltaCo.reset();
    r.deadTime.reset();
    const Recorder empty;
    const QList<IntegratingCheck> checks = checkIntegrating(empty, r);
    QCOMPARE(checks, (QList<IntegratingCheck>{IntegratingCheck::NoDeltaCo, IntegratingCheck::NoModel}));
}

void TstIntegrating::checkNegativeDeadTime()
{
    // The PV jumps with the step: the lines meet before the step time.
    const Recorder rec = build(100.0, [](double t) { return t > 20.0 ? 41.0 + 0.5 * (t - 20.0) : 40.0; },
                               coStep);
    const IntegratingResult r = analyzeIntegrating(rec, kPv, 10.0, 80.0, withCo());
    QVERIFY2(r.valid, qPrintable(r.error));
    QVERIFY(std::abs(*r.deadTime + 2.0) < 1e-6);
    QVERIFY(checkIntegrating(rec, r).contains(IntegratingCheck::NegativeDeadTime));
}

void TstIntegrating::checkLooksSelfRegulating()
{
    // A first-order response (T = 8 s, rise 20) levels off.
    const auto fopdt = [](double t, double sign) {
        return 10.0 + sign * (t > 21.5 ? 20.0 * (1.0 - std::exp(-(t - 21.5) / 8.0)) : 0.0);
    };
    const Recorder settling = build(100.0, [&](double t) { return fopdt(t, 1.0); }, coStep);
    const IntegratingResult r = analyzeIntegrating(settling, kPv, 10.0, 80.0, withCo());
    QVERIFY2(r.valid, qPrintable(r.error));
    QVERIFY(checkIntegrating(settling, r).contains(IntegratingCheck::LooksSelfRegulating));

    // A true ramp does not.
    const Recorder ramp = build(100.0, [](double t) { return tank(t, 2.0, 0.5); }, coStep);
    QVERIFY(!checkIntegrating(ramp, analyzeIntegrating(ramp, kPv, 10.0, 80.0, withCo()))
                 .contains(IntegratingCheck::LooksSelfRegulating));

    // A pulse is never checked (the PV levels off by construction).
    const Recorder pulse = build(100.0, pulsePv, coPulse);
    const IntegratingResult p = analyzeIntegrating(pulse, kPv, 10.0, 90.0, withCo());
    QVERIFY(p.pulse);
    QVERIFY(!checkIntegrating(pulse, p).contains(IntegratingCheck::LooksSelfRegulating));

    // A falling response is judged in its own direction.
    const Recorder falling = build(100.0, [&](double t) { return fopdt(t, -1.0); }, coStep);
    QVERIFY(checkIntegrating(falling, analyzeIntegrating(falling, kPv, 10.0, 80.0, withCo()))
                .contains(IntegratingCheck::LooksSelfRegulating));
}

void TstIntegrating::checkRampBeforeStep()
{
    const Recorder drifting = build(100.0, [](double t) { return tank(t, 2.0, 0.5, 0.1); }, coStep);
    QVERIFY(checkIntegrating(drifting, analyzeIntegrating(drifting, kPv, 10.0, 80.0, withCo()))
                .contains(IntegratingCheck::RampBeforeStep));
    // A small drift (0.04 before against 0.54 after) is not reported.
    const Recorder small = build(100.0, [](double t) { return tank(t, 2.0, 0.5, 0.04); }, coStep);
    QVERIFY(!checkIntegrating(small, analyzeIntegrating(small, kPv, 10.0, 80.0, withCo()))
                 .contains(IntegratingCheck::RampBeforeStep));
}

void TstIntegrating::checkFitPoor()
{
    // A first-order response levelling off is badly described by a ramp with dead time.
    const Recorder rec = build(
        100.0, [](double t) { return 10.0 + (t > 21.5 ? 20.0 * (1.0 - std::exp(-(t - 21.5) / 8.0)) : 0.0); },
        coStep);
    const IntegratingResult r = analyzeIntegrating(rec, kPv, 10.0, 80.0, withCo());
    QVERIFY2(r.valid, qPrintable(r.error));
    QVERIFY(r.fitRmsPercent.has_value());
    QVERIFY2(fitQuality(*r.fitRmsPercent) == FitQuality::Poor, qPrintable(QString::number(*r.fitRmsPercent)));
    QVERIFY(checkIntegrating(rec, r).contains(IntegratingCheck::FitPoor));
}

void TstIntegrating::checksEmptyWhenInvalid()
{
    const Recorder rec = build(100.0, [](double t) { return tank(t, 2.0, 0.5); }, coStep);
    QVERIFY(checkIntegrating(rec, IntegratingResult{}).isEmpty());
}

void TstIntegrating::checksInEnumOrder()
{
    IntegratingResult r;
    r.valid = true;
    r.t1 = 0.0;
    r.t2 = 100.0;
    r.stepTime = 20.0;
    r.slopeBefore = 0.2;
    r.slopeAfter = 1.0;
    r.deadTime = -1.0;
    r.fitRmsPercent = 20.0;
    const Recorder empty;
    QCOMPARE(checkIntegrating(empty, r),
             (QList<IntegratingCheck>{IntegratingCheck::NoDeltaCo, IntegratingCheck::NegativeDeadTime,
                                      IntegratingCheck::RampBeforeStep, IntegratingCheck::FitPoor}));
}

void TstIntegrating::looksIntegratingOnRamp()
{
    // PV flat at 10, then a ramp of 1 per s from 11.5 s: the self-regulating analysis sees a step
    // that never settles.
    const auto co = [](double t) { return t >= 10.0 ? 30.0 : 20.0; };
    const Recorder rec = build(60.0, [](double t) { return t > 11.5 ? 10.0 + (t - 11.5) : 10.0; }, co);
    AnalysisSettings s = withCo();
    const StepResult r = analyzeStep(rec, kPv, 9.0, 40.0, s);
    QVERIFY(r.valid);
    const QList<StepCheck> checks = checkStep(rec, r, s);
    QVERIFY(checks.contains(StepCheck::NotSettled));
    QVERIFY(checks.contains(StepCheck::LooksIntegrating));
    QCOMPARE(checks.last(), StepCheck::LooksIntegrating); // enum order: after every other check
    // Not when the process type is already Integrating, nor from the overload without settings.
    s.processType = ProcessType::Integrating;
    QVERIFY(!checkStep(rec, r, s).contains(StepCheck::LooksIntegrating));
    QVERIFY(!checkStep(rec, r).contains(StepCheck::LooksIntegrating));
    // Smoothing does not hide it.
    s.processType = ProcessType::SelfRegulating;
    s.smoothingS = 1.0;
    QVERIFY(checkStep(rec, analyzeStep(rec, kPv, 9.0, 40.0, s), s).contains(StepCheck::LooksIntegrating));
    // A falling ramp too.
    const Recorder down = build(60.0, [](double t) { return t > 11.5 ? 50.0 - (t - 11.5) : 50.0; }, co);
    const StepResult d = analyzeStep(down, kPv, 9.0, 40.0, withCo());
    QVERIFY(checkStep(down, d, withCo()).contains(StepCheck::LooksIntegrating));
}

void TstIntegrating::looksIntegratingNotOnSettlingFopdt()
{
    const AnalysisSettings s = withCo();
    const auto fopdt = [](double t, double T) {
        return 10.0 + (t > 11.5 ? 20.0 * (1.0 - std::exp(-(t - 11.5) / T)) : 0.0);
    };
    const auto co = [](double t) { return t >= 10.0 ? 30.0 : 20.0; };
    // Settled response: no LooksIntegrating.
    const Recorder fast = build(60.0, [&](double t) { return fopdt(t, 4.0); }, co);
    const StepResult f = analyzeStep(fast, kPv, 9.0, 40.0, s);
    QVERIFY(!checkStep(fast, f, s).contains(StepCheck::LooksIntegrating));
    // A slow response that is still rising at C2 but clearly slowing down.
    const Recorder slow = build(60.0, [&](double t) { return fopdt(t, 30.0); }, co);
    const StepResult sl = analyzeStep(slow, kPv, 9.0, 40.0, s);
    const QList<StepCheck> checks = checkStep(slow, sl, s);
    QVERIFY(checks.contains(StepCheck::NotSettled));
    QVERIFY(!checks.contains(StepCheck::LooksIntegrating));
}

void TstIntegrating::keptGainVaries()
{
    QVERIFY(checkKept({}).isEmpty());
    QVERIFY(checkKept({kept(20, 5, 1.0)}).isEmpty());
    // Exactly 20 % apart: not more than 20 %.
    QVERIFY(checkKept({kept(20, 5, 1.0), kept(50, 5, 1.2)}).isEmpty());
    QCOMPARE(checkKept({kept(20, 5, 1.0), kept(50, 5, 1.3)}), (QList<KeptCheck>{KeptCheck::GainVaries}));
    // Three results: the extremes count.
    QCOMPARE(checkKept({kept(20, 5, 1.0), kept(50, 5, 1.05), kept(80, 5, 1.5)}),
             (QList<KeptCheck>{KeptCheck::GainVaries}));
    QCOMPARE(checkKept({kept(20, 5, -1.0), kept(50, 5, -1.5)}), (QList<KeptCheck>{KeptCheck::GainVaries}));
    // Magnitudes are compared.
    QVERIFY(checkKept({kept(20, 5, 1.0), kept(50, 5, -1.1)}).isEmpty());
}

void TstIntegrating::keptUpDownDiffer()
{
    // Up and down at nearly the same operating point (span of all kept: 80, so 8 allowed).
    const KeptResult far = kept(100.0, 5.0, 1.0);
    QCOMPARE(checkKept({kept(20, 5, 1.0), kept(21, -5, 0.7), far}),
             (QList<KeptCheck>{KeptCheck::GainVaries, KeptCheck::UpDownDiffer}));
    // Gains within 20 % of the larger: nothing about up/down.
    QVERIFY(checkKept({kept(20, 5, 1.0), kept(21, -5, 0.85), far}).isEmpty());
    // Too far apart (more than 10 % of the span of 80).
    const QList<KeptCheck> apart = checkKept({kept(20, 5, 1.0), kept(40, -5, 0.7), far});
    QVERIFY(!apart.contains(KeptCheck::UpDownDiffer));
    QVERIFY(apart.contains(KeptCheck::GainVaries));
    // Two steps at the same operating point: the span is 0, every up/down pair is compared.
    QCOMPARE(checkKept({kept(20, 5, 1.0), kept(20, -5, 0.7)}),
             (QList<KeptCheck>{KeptCheck::GainVaries, KeptCheck::UpDownDiffer}));
    // Two steps up are not an up/down pair.
    QVERIFY(!checkKept({kept(20, 5, 1.0), kept(20, 5, 0.7)}).contains(KeptCheck::UpDownDiffer));
    // The pair need not be adjacent in the list.
    QVERIFY(checkKept({kept(20, 5, 1.0), far, kept(20, 5, 1.0), kept(20, -5, 0.5)})
                .contains(KeptCheck::UpDownDiffer));
}

void TstIntegrating::keptSeparatesProcessTypes()
{
    // Different process types are never compared.
    QVERIFY(checkKept({kept(20, 5, 1.0), kept(20, 5, 0.01, ProcessType::Integrating)}).isEmpty());
    QVERIFY(checkKept({kept(20, 5, 1.0), kept(20, -5, 0.1, ProcessType::Integrating)}).isEmpty());
    // Integrating results compare among themselves.
    QCOMPARE(checkKept({kept(20, 5, 0.04, ProcessType::Integrating),
                        kept(20, -5, 0.02, ProcessType::Integrating)}),
             (QList<KeptCheck>{KeptCheck::GainVaries, KeptCheck::UpDownDiffer}));
}

void TstIntegrating::tuneIntegratingZieglerNichols()
{
    const double Kv = 0.05;
    const double L = 2.0;
    const QList<TuningRow> rows = tuneIntegrating(Kv, L, TuningRule::ZieglerNichols);
    QCOMPARE(rows.size(), 3);
    verifyRow(rows[0], ControllerKind::P, 1.0 / (Kv * L), std::nullopt, std::nullopt);
    verifyRow(rows[1], ControllerKind::PI, 0.9 / (Kv * L), L / 0.3, std::nullopt);
    verifyRow(rows[2], ControllerKind::PID, 1.2 / (Kv * L), 2.0 * L, 0.5 * L);
    // Lambda does not matter; a negative Kv gives a negative Kp with the same times.
    QVERIFY(tuneIntegrating(Kv, L, TuningRule::ZieglerNichols, 7.0) == rows);
    const QList<TuningRow> neg = tuneIntegrating(-Kv, L, TuningRule::ZieglerNichols);
    QCOMPARE(neg.size(), 3);
    verifyRow(neg[1], ControllerKind::PI, -0.9 / (Kv * L), L / 0.3, std::nullopt);
}

void TstIntegrating::tuneIntegratingImcAndSimc()
{
    const double Kv = 0.05;
    const double L = 2.0;
    // IMC: lambda = L by default.
    QList<TuningRow> imc = tuneIntegrating(Kv, L, TuningRule::ImcLambda);
    QCOMPARE(imc.size(), 3);
    verifyRow(imc[0], ControllerKind::P, 1.0 / (Kv * (L + L)), std::nullopt, std::nullopt);
    verifyRow(imc[1], ControllerKind::PI, (2.0 * L + L) / (Kv * (L + L) * (L + L)), 3.0 * L, std::nullopt);
    QVERIFY(!imc[2].available);
    QVERIFY(!imc[2].kp.has_value() && !imc[2].ti.has_value() && !imc[2].td.has_value());
    QVERIFY(imc[2].kind == ControllerKind::PID);
    // lambda = 1 s.
    imc = tuneIntegrating(Kv, L, TuningRule::ImcLambda, 1.0);
    verifyRow(imc[0], ControllerKind::P, 1.0 / (Kv * 3.0), std::nullopt, std::nullopt);
    verifyRow(imc[1], ControllerKind::PI, (2.0 + L) / (Kv * 9.0), 2.0 + L, std::nullopt);
    // SIMC.
    QList<TuningRow> simc = tuneIntegrating(Kv, L, TuningRule::Simc);
    QCOMPARE(simc.size(), 3);
    verifyRow(simc[0], ControllerKind::P, 1.0 / (Kv * 4.0), std::nullopt, std::nullopt);
    verifyRow(simc[1], ControllerKind::PI, 1.0 / (Kv * 4.0), 16.0, std::nullopt);
    QVERIFY(!simc[2].available);
    simc = tuneIntegrating(Kv, L, TuningRule::Simc, 1.0);
    verifyRow(simc[1], ControllerKind::PI, 1.0 / (Kv * 3.0), 12.0, std::nullopt);
    // Negative Kv.
    simc = tuneIntegrating(-Kv, L, TuningRule::Simc);
    verifyRow(simc[0], ControllerKind::P, -1.0 / (Kv * 4.0), std::nullopt, std::nullopt);
}

void TstIntegrating::tuneIntegratingCohenCoonUnavailable()
{
    const QList<TuningRow> rows = tuneIntegrating(0.05, 2.0, TuningRule::CohenCoon);
    QCOMPARE(rows.size(), 3);
    const ControllerKind kinds[] = {ControllerKind::P, ControllerKind::PI, ControllerKind::PID};
    for (int i = 0; i < 3; ++i) {
        QVERIFY(rows[i].kind == kinds[i]);
        QVERIFY(!rows[i].available);
        QVERIFY(!rows[i].kp.has_value());
        QVERIFY(!rows[i].ti.has_value());
        QVERIFY(!rows[i].td.has_value());
    }
}

void TstIntegrating::tuneIntegratingInvalid_data()
{
    QTest::addColumn<double>("kv");
    QTest::addColumn<double>("l");
    const double inf = std::numeric_limits<double>::infinity();
    QTest::newRow("zeroKv") << 0.0 << 2.0;
    QTest::newRow("nanKv") << kNaN << 2.0;
    QTest::newRow("infKv") << inf << 2.0;
    QTest::newRow("zeroL") << 0.05 << 0.0;
    QTest::newRow("negativeL") << 0.05 << -1.0;
    QTest::newRow("nanL") << 0.05 << kNaN;
    QTest::newRow("infL") << 0.05 << inf;
}

void TstIntegrating::tuneIntegratingInvalid()
{
    QFETCH(double, kv);
    QFETCH(double, l);
    for (const TuningRule rule : {TuningRule::ZieglerNichols, TuningRule::CohenCoon, TuningRule::ImcLambda,
                                  TuningRule::Simc}) {
        QVERIFY(tuneIntegrating(kv, l, rule).isEmpty());
    }
}

QTEST_GUILESS_MAIN(TstIntegrating)
#include "tst_integrating.moc"
