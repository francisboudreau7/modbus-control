#include "Recorder.h"
#include "SampleBatch.h"
#include "Tag.h"
#include "Tuning.h"
#include "UltimateAnalysis.h"

#include <QtTest>

#include <cmath>
#include <functional>

using namespace mb;

namespace {

constexpr TagId kPv = 1;
constexpr TagId kCo = 2;
constexpr double kPi = 3.14159265358979323846;

bool near(double a, double b, double tol)
{
    return std::abs(a - b) <= tol;
}

bool nearRel(double a, double b, double rel)
{
    return std::abs(a - b) <= rel * std::abs(b);
}

TagSample good(TagId id, double value)
{
    TagSample s;
    s.tagId = id;
    s.value = value;
    s.quality = Quality::Good;
    return s;
}

using Fn = std::function<double(double)>;

/// Fills `rec` with rows every dt from 0 to tEnd (inclusive); coFn == nullptr: no CO tag.
void fill(Recorder &rec, double dt, double tEnd, const Fn &pvFn, const Fn &coFn = nullptr)
{
    const qsizetype n = qsizetype(std::llround(tEnd / dt));
    for (qsizetype i = 0; i <= n; ++i) {
        const double t = double(i) * dt;
        SampleBatch b;
        b.t = t;
        b.samples.append(good(kPv, pvFn(t)));
        if (coFn) {
            b.samples.append(good(kCo, coFn(t)));
        }
        rec.append(b);
    }
}

double lcg(quint32 &seed) // uniform in [-1, 1)
{
    seed = seed * 1664525u + 1013904223u;
    return double(seed >> 8) / double(1u << 23) - 1.0;
}

UltimateSettings sustained(double ku = 3.0)
{
    UltimateSettings s;
    s.test = UltimateTest::SustainedOscillation;
    s.kuTyped = ku;
    return s;
}

UltimateSettings relay(double d = 0.0, double hyst = 0.0)
{
    UltimateSettings s;
    s.test = UltimateTest::Relay;
    s.relayAmplitude = d;
    s.relayHysteresis = hyst;
    return s;
}

Fn sine(double mean, double amp, double period, double phase = 0.5)
{
    return [=](double t) { return mean + amp * std::sin(2.0 * kPi * t / period + phase); };
}

bool has(const UltimateResult &r, UltimateCheck c)
{
    return r.checks.contains(c);
}

/// Ultimate gain and period of K e^{-Ls} / (T s + 1) under P-only control: the phase crossover
/// atan(w T) + w L = pi, Ku = sqrt(1 + (w T)^2) / K, Pu = 2 pi / w.
void exactUltimate(double K, double L, double T, double &Ku, double &Pu)
{
    double lo = 1e-6;
    double hi = 100.0;
    for (int i = 0; i < 200; ++i) {
        const double w = 0.5 * (lo + hi);
        if (std::atan(w * T) + w * L < kPi) {
            lo = w;
        } else {
            hi = w;
        }
    }
    const double w = 0.5 * (lo + hi);
    Ku = std::sqrt(1.0 + w * T * w * T) / K;
    Pu = 2.0 * kPi / w;
}

} // namespace

class TstUltimate : public QObject
{
    Q_OBJECT
private slots:
    void sustainedSine()
    {
        Recorder rec;
        fill(rec, 0.05, 100.0, sine(5.0, 2.0, 10.0));
        const auto r = analyzeUltimate(rec, kPv, 0, 0.0, 100.0, sustained(3.0), 0.0, 100.0);
        QVERIFY2(r.valid, qPrintable(r.error));
        QVERIFY(r.error.isEmpty());
        QCOMPARE(r.cycles, 9);
        QCOMPARE(r.maxTimes.size(), 10);
        QVERIFY(r.pu && near(*r.pu, 10.0, 0.06));
        QVERIFY(r.amplitude && near(*r.amplitude, 2.0, 0.03));
        QVERIFY(r.amplitudeRatio && near(*r.amplitudeRatio, 1.0, 0.01));
        QCOMPARE(r.trend, AmplitudeTrend::Sustained);
        QVERIFY(r.ku && *r.ku == 3.0);
        QVERIFY(!r.relayAmplitude);
        QVERIFY(!r.outMin && !r.outMax);
        QVERIFY2(r.checks.isEmpty(), "a clean sustained oscillation has no checks");
        for (qsizetype i = 0; i < r.maxTimes.size(); ++i) {
            QVERIFY(near(r.maxValues[i], 7.0, 0.01));
        }
        for (qsizetype i = 0; i < r.minTimes.size(); ++i) {
            QVERIFY(near(r.minValues[i], 3.0, 0.01));
        }
    }

    void cursorOrderAndSubWindow()
    {
        Recorder rec;
        fill(rec, 0.05, 200.0, sine(5.0, 2.0, 10.0));
        const auto a = analyzeUltimate(rec, kPv, 0, 150.0, 50.0, sustained(), 0.0, 100.0);
        const auto b = analyzeUltimate(rec, kPv, 0, 50.0, 150.0, sustained(), 0.0, 100.0);
        QVERIFY(a.valid && b.valid);
        QCOMPARE(a.t1, 50.0);
        QCOMPARE(a.t2, 150.0);
        QCOMPARE(a.cycles, b.cycles);
        QVERIFY(a.cycles >= 8);
        QVERIFY(*a.pu == *b.pu);
        QVERIFY(a.maxTimes.first() >= 50.0 && a.maxTimes.last() <= 150.0);
    }

    void sustainedKuMustBePositive()
    {
        Recorder rec;
        fill(rec, 0.05, 100.0, sine(5.0, 2.0, 10.0));
        for (double ku : {0.0, -2.0, std::numeric_limits<double>::quiet_NaN()}) {
            const auto r = analyzeUltimate(rec, kPv, 0, 0.0, 100.0, sustained(ku), 0.0, 100.0);
            QVERIFY(r.valid);
            QVERIFY(!r.ku);
            QVERIFY(r.pu);
        }
    }

    void growingOscillation()
    {
        Recorder rec;
        fill(rec, 0.05, 60.0, [](double t) {
            return 5.0 + std::exp(0.03 * t) * 0.5 * std::sin(2.0 * kPi * t / 10.0 + 0.5);
        });
        const auto r = analyzeUltimate(rec, kPv, 0, 0.0, 60.0, sustained(), 0.0, 100.0);
        QVERIFY2(r.valid, qPrintable(r.error));
        QCOMPARE(r.trend, AmplitudeTrend::Growing);
        QVERIFY(r.amplitudeRatio && *r.amplitudeRatio > 1.15);
        QVERIFY(has(r, UltimateCheck::AmplitudeNotConstant));
    }

    void decayingOscillation()
    {
        Recorder rec;
        fill(rec, 0.05, 60.0, [](double t) {
            return 5.0 + std::exp(-0.02 * t) * 2.0 * std::sin(2.0 * kPi * t / 10.0 + 0.5);
        });
        const auto r = analyzeUltimate(rec, kPv, 0, 0.0, 60.0, sustained(), 0.0, 100.0);
        QVERIFY2(r.valid, qPrintable(r.error));
        QCOMPARE(r.trend, AmplitudeTrend::Decaying);
        QVERIFY(r.amplitudeRatio && *r.amplitudeRatio < 0.85);
        QVERIFY(has(r, UltimateCheck::AmplitudeNotConstant));
    }

    void decayingOverManyCycles()
    {
        // Twelve cycles decaying to under a tenth of the first swing: every cycle is still found
        // (the noise estimate does not grow with the oscillation).
        Recorder rec;
        fill(rec, 0.05, 120.0, [](double t) {
            return 5.0 + std::exp(-0.02 * t) * 2.0 * std::sin(2.0 * kPi * t / 10.0 + 0.5);
        });
        const auto r = analyzeUltimate(rec, kPv, 0, 0.0, 120.0, sustained(), 0.0, 100.0);
        QVERIFY2(r.valid, qPrintable(r.error));
        QCOMPARE(r.cycles, 11);
        QVERIFY(r.pu && near(*r.pu, 10.0, 0.1));
        QCOMPARE(r.trend, AmplitudeTrend::Decaying);
        QVERIFY(r.amplitudeRatio && *r.amplitudeRatio < 0.2);
        // Growing over many cycles likewise.
        Recorder up;
        fill(up, 0.05, 120.0, [](double t) {
            return 5.0 + std::exp(0.02 * (t - 120.0)) * 2.0 * std::sin(2.0 * kPi * t / 10.0 + 0.5);
        });
        const auto g = analyzeUltimate(up, kPv, 0, 0.0, 120.0, sustained(), 0.0, 100.0);
        QVERIFY2(g.valid, qPrintable(g.error));
        QCOMPARE(g.cycles, 11);
        QCOMPARE(g.trend, AmplitudeTrend::Growing);
    }

    void amplitudeWithinTolerance()
    {
        // 10 % growth over the window stays "sustained".
        Recorder rec;
        fill(rec, 0.05, 100.0, [](double t) {
            return 5.0 + (1.0 + 0.001 * t) * 2.0 * std::sin(2.0 * kPi * t / 10.0 + 0.5);
        });
        const auto r = analyzeUltimate(rec, kPv, 0, 0.0, 100.0, sustained(), 0.0, 100.0);
        QVERIFY(r.valid);
        QCOMPARE(r.trend, AmplitudeTrend::Sustained);
        QVERIFY(!has(r, UltimateCheck::AmplitudeNotConstant));
    }

    void noisySine()
    {
        Recorder rec;
        quint32 seed = 4242u;
        const Fn base = sine(5.0, 2.0, 10.0);
        fill(rec, 0.05, 100.0, [&](double t) { return base(t) + 0.1 * lcg(seed); });
        const auto r = analyzeUltimate(rec, kPv, 0, 0.0, 100.0, sustained(), 0.0, 100.0);
        QVERIFY2(r.valid, qPrintable(r.error));
        QCOMPARE(r.cycles, 9);
        QVERIFY(r.pu && near(*r.pu, 10.0, 0.2));
        QVERIFY(r.amplitude && near(*r.amplitude, 2.0, 0.15));
        QCOMPARE(r.trend, AmplitudeTrend::Sustained);
    }

    void asymmetricWave()
    {
        // High for 30 % of a 10 s period, low for 70 %, smoothed by a 0.3 s lag.
        Recorder rec;
        double y = 0.0;
        const double dt = 0.05;
        const double alpha = 1.0 - std::exp(-dt / 0.3);
        qsizetype i = 0;
        fill(rec, dt, 100.0, [&](double t) {
            const double u = std::fmod(t + 2.0, 10.0) < 3.0 ? 10.0 : 0.0;
            if (i++ > 0) {
                y += alpha * (u - y);
            }
            return y;
        });
        const auto r = analyzeUltimate(rec, kPv, 0, 0.0, 100.0, sustained(), 0.0, 100.0);
        QVERIFY2(r.valid, qPrintable(r.error));
        QVERIFY(r.cycles >= 8);
        QVERIFY(r.pu && near(*r.pu, 10.0, 0.1));
        QVERIFY(has(r, UltimateCheck::Asymmetric));
        QCOMPARE(r.trend, AmplitudeTrend::Sustained);
    }

    void symmetricSineIsNotAsymmetric()
    {
        Recorder rec;
        fill(rec, 0.05, 100.0, sine(5.0, 2.0, 10.0));
        const auto r = analyzeUltimate(rec, kPv, 0, 0.0, 100.0, sustained(), 0.0, 100.0);
        QVERIFY(!has(r, UltimateCheck::Asymmetric));
    }

    void fewCycles()
    {
        Recorder rec;
        fill(rec, 0.05, 30.0, sine(5.0, 2.0, 10.0));
        const auto r = analyzeUltimate(rec, kPv, 0, 0.0, 30.0, sustained(), 0.0, 100.0);
        QVERIFY2(r.valid, qPrintable(r.error));
        QCOMPARE(r.cycles, 2);
        QVERIFY(has(r, UltimateCheck::FewCycles));
        QVERIFY(r.pu && near(*r.pu, 10.0, 0.1));
    }

    void relayTypedAmplitude()
    {
        Recorder rec;
        fill(rec, 0.05, 100.0, sine(5.0, 2.0, 10.0));
        const auto r = analyzeUltimate(rec, kPv, 0, 0.0, 100.0, relay(5.0), 0.0, 100.0);
        QVERIFY2(r.valid, qPrintable(r.error));
        QVERIFY(r.relayAmplitude && *r.relayAmplitude == 5.0);
        QVERIFY(r.ku && near(*r.ku, 4.0 * 5.0 / (kPi * 2.0), 0.02));
        QVERIFY(!has(r, UltimateCheck::NoOutput));
    }

    void relayHysteresis()
    {
        Recorder rec;
        fill(rec, 0.05, 100.0, sine(5.0, 2.0, 10.0));
        const auto r = analyzeUltimate(rec, kPv, 0, 0.0, 100.0, relay(3.0, 0.5), 0.0, 100.0);
        QVERIFY(r.valid && r.ku);
        QVERIFY(near(*r.ku, 4.0 * 3.0 / (kPi * std::sqrt(4.0 - 0.25)), 0.02));
        // Hysteresis not smaller than a: plain formula.
        const auto big = analyzeUltimate(rec, kPv, 0, 0.0, 100.0, relay(3.0, 2.5), 0.0, 100.0);
        QVERIFY(big.ku && near(*big.ku, 4.0 * 3.0 / (kPi * 2.0), 0.02));
        QVERIFY(has(big, UltimateCheck::HysteresisLarge));
        QVERIFY(!has(r, UltimateCheck::HysteresisLarge));
        // Negative hysteresis is ignored.
        const auto neg = analyzeUltimate(rec, kPv, 0, 0.0, 100.0, relay(3.0, -1.0), 0.0, 100.0);
        QVERIFY(neg.ku && near(*neg.ku, 4.0 * 3.0 / (kPi * 2.0), 0.02));
        QVERIFY(!has(neg, UltimateCheck::HysteresisLarge));
        // Sustained oscillation: the hysteresis is not used.
        UltimateSettings so = sustained();
        so.relayHysteresis = 2.5;
        QVERIFY(!has(analyzeUltimate(rec, kPv, 0, 0.0, 100.0, so, 0.0, 100.0),
                     UltimateCheck::HysteresisLarge));
    }

    void relayMeasuredAmplitude()
    {
        Recorder rec;
        const Fn co = [](double t) { return std::fmod(t, 10.0) < 5.0 ? 60.0 : 40.0; };
        fill(rec, 0.05, 100.0, sine(5.0, 2.0, 10.0), co);
        const auto r = analyzeUltimate(rec, kPv, kCo, 0.0, 100.0, relay(0.0), 0.0, 100.0);
        QVERIFY2(r.valid, qPrintable(r.error));
        QVERIFY(r.outMin && near(*r.outMin, 40.0, 1e-9));
        QVERIFY(r.outMax && near(*r.outMax, 60.0, 1e-9));
        QVERIFY(r.relayAmplitude && near(*r.relayAmplitude, 10.0, 1e-9));
        QVERIFY(r.ku && near(*r.ku, 4.0 * 10.0 / (kPi * 2.0), 0.03));
        QVERIFY(!has(r, UltimateCheck::OutputSaturated));
        QVERIFY(!has(r, UltimateCheck::NoOutput));
        // A typed amplitude wins over the measured one.
        const auto typed = analyzeUltimate(rec, kPv, kCo, 0.0, 100.0, relay(4.0), 0.0, 100.0);
        QVERIFY(typed.relayAmplitude && *typed.relayAmplitude == 4.0);
        QVERIFY(typed.outMin && typed.outMax);
    }

    void relayNoOutput()
    {
        Recorder rec;
        fill(rec, 0.05, 100.0, sine(5.0, 2.0, 10.0));
        const auto r = analyzeUltimate(rec, kPv, 0, 0.0, 100.0, relay(0.0), 0.0, 100.0);
        QVERIFY(r.valid);
        QVERIFY(!r.ku);
        QVERIFY(!r.relayAmplitude);
        QVERIFY(r.pu);
        QVERIFY(has(r, UltimateCheck::NoOutput));
        // A constant CO does not give an amplitude either.
        Recorder flat;
        fill(flat, 0.05, 100.0, sine(5.0, 2.0, 10.0), [](double) { return 50.0; });
        const auto f = analyzeUltimate(flat, kPv, kCo, 0.0, 100.0, relay(0.0), 0.0, 100.0);
        QVERIFY(!f.ku);
        QVERIFY(has(f, UltimateCheck::NoOutput));
    }

    void outputSaturated()
    {
        Recorder rec;
        const Fn co = [](double t) { return std::fmod(t, 10.0) < 5.0 ? 100.0 : 0.0; };
        fill(rec, 0.05, 100.0, sine(5.0, 2.0, 10.0), co);
        const auto r = analyzeUltimate(rec, kPv, kCo, 0.0, 100.0, relay(0.0), 0.0, 100.0);
        QVERIFY(r.valid);
        QVERIFY(has(r, UltimateCheck::OutputSaturated));
        QVERIFY(r.ku); // still computed (d = 50)
        QVERIFY(near(*r.relayAmplitude, 50.0, 1e-9));
        // Within 0.1 % of the span counts, 0.2 % does not.
        Recorder near100;
        fill(near100, 0.05, 100.0, sine(5.0, 2.0, 10.0),
             [](double t) { return std::fmod(t, 10.0) < 5.0 ? 99.95 : 30.0; });
        QVERIFY(has(analyzeUltimate(near100, kPv, kCo, 0.0, 100.0, relay(1.0), 0.0, 100.0),
                    UltimateCheck::OutputSaturated));
        Recorder far100;
        fill(far100, 0.05, 100.0, sine(5.0, 2.0, 10.0),
             [](double t) { return std::fmod(t, 10.0) < 5.0 ? 99.8 : 30.0; });
        QVERIFY(!has(analyzeUltimate(far100, kPv, kCo, 0.0, 100.0, relay(1.0), 0.0, 100.0),
                     UltimateCheck::OutputSaturated));
    }

    void checksInEnumOrder()
    {
        Recorder rec;
        fill(rec, 0.05, 30.0, [](double t) {
            return 5.0 + std::exp(0.05 * t) * 0.5 * std::sin(2.0 * kPi * t / 10.0 + 0.5);
        }, [](double t) { return std::fmod(t, 10.0) < 5.0 ? 100.0 : 0.0; });
        const auto r = analyzeUltimate(rec, kPv, kCo, 0.0, 30.0, relay(0.0), 0.0, 100.0);
        QVERIFY(r.valid);
        QVERIFY(has(r, UltimateCheck::FewCycles));
        QVERIFY(has(r, UltimateCheck::AmplitudeNotConstant));
        QVERIFY(has(r, UltimateCheck::OutputSaturated));
        QVERIFY(std::is_sorted(r.checks.begin(), r.checks.end()));
    }

    void invalidInputs()
    {
        Recorder rec;
        fill(rec, 0.05, 100.0, sine(5.0, 2.0, 10.0));
        const double nan = std::numeric_limits<double>::quiet_NaN();
        auto r = analyzeUltimate(rec, kPv, 0, nan, 50.0, sustained(), 0.0, 100.0);
        QVERIFY(!r.valid);
        QCOMPARE(r.error, QStringLiteral("Place both cursors"));
        r = analyzeUltimate(rec, kPv, 0, 10.0, nan, sustained(), 0.0, 100.0);
        QVERIFY(!r.valid);
        QCOMPARE(r.error, QStringLiteral("Place both cursors"));

        r = analyzeUltimate(rec, kPv, 0, 500.0, 600.0, sustained(), 0.0, 100.0);
        QVERIFY(!r.valid);
        QCOMPARE(r.error, QStringLiteral("No data between the cursors"));
        r = analyzeUltimate(Recorder(), kPv, 0, 0.0, 10.0, sustained(), 0.0, 100.0);
        QCOMPARE(r.error, QStringLiteral("No data between the cursors"));
        // Unknown PV tag: no values.
        r = analyzeUltimate(rec, 77, 0, 0.0, 100.0, sustained(), 0.0, 100.0);
        QCOMPARE(r.error, QStringLiteral("No data between the cursors"));
        // A single row.
        r = analyzeUltimate(rec, kPv, 0, 1.0, 1.01, sustained(), 0.0, 100.0);
        QVERIFY(!r.valid);

        // Constant, ramp and a single hump: no oscillation.
        Recorder flat;
        fill(flat, 0.05, 50.0, [](double) { return 5.0; });
        r = analyzeUltimate(flat, kPv, 0, 0.0, 50.0, sustained(), 0.0, 100.0);
        QVERIFY(!r.valid);
        QCOMPARE(r.error, QStringLiteral("No oscillation found between the cursors"));
        Recorder ramp;
        fill(ramp, 0.05, 50.0, [](double t) { return 0.1 * t; });
        r = analyzeUltimate(ramp, kPv, 0, 0.0, 50.0, sustained(), 0.0, 100.0);
        QCOMPARE(r.error, QStringLiteral("No oscillation found between the cursors"));
        Recorder hump;
        fill(hump, 0.05, 50.0, [](double t) { return std::sin(kPi * t / 50.0); });
        r = analyzeUltimate(hump, kPv, 0, 0.0, 50.0, sustained(), 0.0, 100.0);
        QVERIFY(!r.valid);
        QCOMPARE(r.error, QStringLiteral("No oscillation found between the cursors"));
        QVERIFY(!r.pu && !r.ku);
        QCOMPARE(r.test, UltimateTest::SustainedOscillation);
    }

    void nanRowsAreSkipped()
    {
        Recorder rec;
        const Fn f = sine(5.0, 2.0, 10.0);
        const double nan = std::numeric_limits<double>::quiet_NaN();
        qsizetype i = 0;
        fill(rec, 0.05, 100.0, [&](double t) { return (i++ % 7 == 3) ? nan : f(t); });
        const auto r = analyzeUltimate(rec, kPv, 0, 0.0, 100.0, sustained(), 0.0, 100.0);
        QVERIFY2(r.valid, qPrintable(r.error));
        QCOMPARE(r.cycles, 9);
        QVERIFY(near(*r.pu, 10.0, 0.1));
    }

    void relayLoopFopdt()
    {
        const double K = 2.0;
        const double L = 2.0;
        const double T = 20.0;
        const double dt = 0.05;
        const double d = 10.0;
        const int delay = int(std::lround(L / dt));
        QList<double> uHist(delay, 0.0);
        const double alpha = 1.0 - std::exp(-dt / T);
        double y = 1.0; // kick
        Recorder rec;
        qsizetype step = 0;
        fill(rec, dt, 500.0, [&](double) {
            const double out = y;
            const double u = y > 0.0 ? -d : d; // ideal relay, setpoint 0, reverse feedback
            uHist.append(u);
            const double uDelayed = uHist[step];
            y += alpha * (K * uDelayed - y);
            ++step;
            return out;
        });
        const auto r = analyzeUltimate(rec, kPv, 0, 200.0, 500.0, relay(d), 0.0, 100.0);
        QVERIFY2(r.valid, qPrintable(r.error));
        QVERIFY(r.cycles >= 20);
        QCOMPARE(r.trend, AmplitudeTrend::Sustained);
        double Ku = 0.0;
        double Pu = 0.0;
        exactUltimate(K, L, T, Ku, Pu);
        // The describing function uses the first harmonic of the PV, but the peak amplitude a of
        // this nearly triangular PV is larger (a triangle: first harmonic = 8 / pi^2 a), so the
        // relay Ku is a known ~20 % low for a lag-dominant process: accept 25 %.
        QVERIFY2(r.ku && nearRel(*r.ku, Ku, 0.25),
                 qPrintable(QStringLiteral("Ku %1 vs %2").arg(r.ku.value_or(-1)).arg(Ku)));
        QVERIFY2(r.pu && nearRel(*r.pu, Pu, 0.10),
                 qPrintable(QStringLiteral("Pu %1 vs %2").arg(r.pu.value_or(-1)).arg(Pu)));
        QVERIFY(!has(r, UltimateCheck::FewCycles));
        // The tuning rules then follow.
        const auto rows = tuneUltimate(*r.ku, *r.pu, UltimateRule::ZieglerNichols);
        QCOMPARE(rows.size(), 3);
        QVERIFY(rows[1].kp && nearRel(*rows[1].kp, 0.45 * Ku, 0.25));
    }

    void exactUltimateReference()
    {
        double Ku = 0.0;
        double Pu = 0.0;
        exactUltimate(2.0, 2.0, 20.0, Ku, Pu);
        QVERIFY(Ku > 7.5 && Ku < 9.0);
        QVERIFY(Pu > 7.0 && Pu < 8.5);
    }

    void ruleRows()
    {
        const double Ku = 6.0;
        const double Pu = 12.0;
        auto zn = tuneUltimate(Ku, Pu, UltimateRule::ZieglerNichols);
        QCOMPARE(zn.size(), 3);
        QVERIFY(zn[0].kind == ControllerKind::P);
        QVERIFY(zn[1].kind == ControllerKind::PI);
        QVERIFY(zn[2].kind == ControllerKind::PID);
        QVERIFY(zn[0].available && near(*zn[0].kp, 3.0, 1e-12) && !zn[0].ti && !zn[0].td);
        QVERIFY(zn[1].available && near(*zn[1].kp, 2.7, 1e-12) && near(*zn[1].ti, 10.0, 1e-12)
                && !zn[1].td);
        QVERIFY(zn[2].available && near(*zn[2].kp, 3.6, 1e-12) && near(*zn[2].ti, 6.0, 1e-12)
                && near(*zn[2].td, 1.5, 1e-12));

        auto tl = tuneUltimate(Ku, Pu, UltimateRule::TyreusLuyben);
        QCOMPARE(tl.size(), 3);
        QVERIFY(!tl[0].available && !tl[0].kp && !tl[0].ti && !tl[0].td);
        QVERIFY(tl[1].available && near(*tl[1].kp, Ku / 3.2, 1e-12) && near(*tl[1].ti, 26.4, 1e-12)
                && !tl[1].td);
        QVERIFY(tl[2].available && near(*tl[2].kp, Ku / 2.2, 1e-12) && near(*tl[2].ti, 26.4, 1e-12)
                && near(*tl[2].td, Pu / 6.3, 1e-12));

        auto so = tuneUltimate(Ku, Pu, UltimateRule::SomeOvershoot);
        QCOMPARE(so.size(), 3);
        QVERIFY(!so[0].available && !so[1].available);
        QVERIFY(!so[0].kp && !so[1].kp && !so[1].ti);
        QVERIFY(so[2].available && near(*so[2].kp, 1.98, 1e-12) && near(*so[2].ti, 6.0, 1e-12)
                && near(*so[2].td, 4.0, 1e-12));

        auto no = tuneUltimate(Ku, Pu, UltimateRule::NoOvershoot);
        QCOMPARE(no.size(), 3);
        QVERIFY(!no[0].available && !no[1].available);
        QVERIFY(no[2].available && near(*no[2].kp, 1.2, 1e-12) && near(*no[2].ti, 6.0, 1e-12)
                && near(*no[2].td, 4.0, 1e-12));
    }

    void ruleInvalidInputs()
    {
        const double nan = std::numeric_limits<double>::quiet_NaN();
        const double inf = std::numeric_limits<double>::infinity();
        for (auto rule : {UltimateRule::ZieglerNichols, UltimateRule::TyreusLuyben,
                          UltimateRule::SomeOvershoot, UltimateRule::NoOvershoot}) {
            QVERIFY(tuneUltimate(0.0, 10.0, rule).isEmpty());
            QVERIFY(tuneUltimate(-1.0, 10.0, rule).isEmpty());
            QVERIFY(tuneUltimate(1.0, 0.0, rule).isEmpty());
            QVERIFY(tuneUltimate(1.0, -3.0, rule).isEmpty());
            QVERIFY(tuneUltimate(nan, 10.0, rule).isEmpty());
            QVERIFY(tuneUltimate(1.0, nan, rule).isEmpty());
            QVERIFY(tuneUltimate(inf, 10.0, rule).isEmpty());
            QVERIFY(tuneUltimate(1.0, inf, rule).isEmpty());
            QVERIFY(!toString(rule).isEmpty());
        }
        QCOMPARE(toString(UltimateRule::ZieglerNichols), QStringLiteral("Ziegler-Nichols (closed loop)"));
    }
};

QTEST_MAIN(TstUltimate)
#include "tst_ultimate.moc"
