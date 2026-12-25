#include "ControlLoop.h"
#include "LevelProcess.h"
#include "ProcessModel.h"
#include "Recorder.h"
#include "SampleBatch.h"
#include "StepAnalysis.h"
#include "StepWatch.h"

#include <QElapsedTimer>
#include <QtTest>

#include <algorithm>
#include <cmath>
#include <functional>
#include <random>

using namespace mb;

namespace {

constexpr TagId kPv = 1;
constexpr TagId kCo = 2;
constexpr double kStepAt = 40.0;
constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
constexpr double kPi = 3.14159265358979323846;

using Curve = std::function<double(double)>; ///< value at the time since the output step

void add(Recorder &recorder, double t, double pv, double co)
{
    SampleBatch b;
    b.t = t;
    const auto sample = [](TagId id, double v) {
        TagSample s;
        s.tagId = id;
        s.value = v;
        s.quality = std::isnan(v) ? Quality::Unknown : Quality::Good;
        return s;
    };
    b.samples = {sample(kPv, pv), sample(kCo, co)};
    recorder.append(b);
}

/// A recorded step test: output 40 -> 50 at kStepAt, PV = curve(t - kStepAt) plus Gaussian noise.
struct Test
{
    Curve pv;
    double duration = 100.0; ///< after the step
    double dt = 0.2;
    double sigma = 0.0;
    quint32 seed = 1;
    double quantum = 0.0;
    Curve co = [](double t) { return t < -1e-9 ? 40.0 : 50.0; };

    Recorder record() const
    {
        const int before = int(std::lround(kStepAt / dt));
        const int after = int(std::lround(duration / dt));
        Recorder recorder(before + after + 1);
        std::mt19937 rng(seed);
        std::normal_distribution<double> noise(0.0, 1.0);
        for (int i = -before; i <= after; ++i) {
            const double t = i * dt;
            double v = pv(t) + (sigma > 0.0 ? sigma * noise(rng) : 0.0);
            if (quantum > 0.0)
                v = std::round(v / quantum) * quantum;
            add(recorder, kStepAt + t, v, co(t));
        }
        return recorder;
    }
};

OutputStep standardStep(double dt)
{
    OutputStep s;
    s.before = 40.0;
    s.after = 50.0;
    s.time = kStepAt;
    s.lastBefore = kStepAt - dt;
    return s;
}

struct Outcome
{
    double done = kNan;     ///< time since the step of the first Settled / RampLongEnough
    double response = kNan; ///< time since the step
    StepPhase last = StepPhase::Waiting;
};

/// Calls watchStep() every `every` seconds after the step until it is done.
Outcome watch(const Recorder &recorder, const OutputStep &step, double duration, double every,
              ProcessType type = ProcessType::SelfRegulating)
{
    Outcome o;
    for (int i = 1; i * every <= duration + 1e-9; ++i) {
        const StepProgress p = watchStep(recorder, kPv, kCo, step, type, step.time + i * every);
        o.last = p.phase;
        if (!std::isnan(p.responseTime))
            o.response = p.responseTime - step.time;
        if (p.phase == StepPhase::Settled || p.phase == StepPhase::RampLongEnough) {
            o.done = i * every;
            break;
        }
    }
    return o;
}

Curve firstOrder(double gain, double deadTime, double tau)
{
    return [=](double t) {
        return t <= deadTime ? 20.0 : 20.0 + gain * (1.0 - std::exp(-(t - deadTime) / tau));
    };
}

/// Unit step response of wn^2 / (s^2 + 2 z wn s + wn^2), z < 1.
double underdamped(double t, double zeta, double wn)
{
    if (t <= 0.0)
        return 0.0;
    const double wd = wn * std::sqrt(1.0 - zeta * zeta);
    return 1.0 - std::exp(-zeta * wn * t) * (std::cos(wd * t) + zeta * wn / wd * std::sin(wd * t));
}

/// Two lags t1 != t2.
double overdamped(double t, double t1, double t2)
{
    if (t <= 0.0)
        return 0.0;
    return 1.0 - (t1 * std::exp(-t / t1) - t2 * std::exp(-t / t2)) / (t1 - t2);
}

/// Time after which the noise-free curve stays within 5 % of its final change.
double time95(const Curve &c, double base, double change, double duration)
{
    double last = 0.0;
    for (double t = 0.0; t <= duration; t += 0.01) {
        if (std::abs(c(t) - base - change) > 0.05 * std::abs(change))
            last = t;
    }
    return last;
}

} // namespace

class TstStepWatch : public QObject
{
    Q_OBJECT

private slots:
    void firstOrderGrid();
    void slowProcess();
    void otherShapes_data();
    void otherShapes();
    void quantised();
    void singleJump();
    void noResponse();
    void missingData();
    void driftingBeforeStep();
    void outputMovedAgain();
    void movesAgainAfterSettled();
    void integrating();
    void steadyCheck();
    void outputStep();
    void simulatorLoops();
    void quickStartNumbers();
    void timePerCall();
};

void TstStepWatch::firstOrderGrid()
{
    double earliest = 1e9;      // fraction of the change covered
    double latest = 0.0;        // (time - dead time) / T, noise <= 2 %, T >= 10 polls
    double latestNoisy = 0.0;   // the same for 5 % noise
    double latestSamples = 0.0; // polls after the dead time, T < 10 polls
    QStringList failures;
    quint32 seed = 0;
    for (double tau : {0.5, 2.0, 5.0, 20.0, 60.0}) {
        for (double deadRatio : {0.0, 0.5, 2.0}) {
            for (double dt : {0.1, 0.2, 1.0}) {
                for (double noise : {0.0, 0.005, 0.02, 0.05}) {
                    ++seed;
                    const double dead = deadRatio * tau;
                    const double gain = seed % 2 ? 10.0 : -10.0;
                    Test test;
                    test.pv = firstOrder(gain, dead, tau);
                    test.dt = dt;
                    test.sigma = noise * 10.0;
                    test.seed = seed;
                    // A response faster than the polling cannot be judged within 8 T: the
                    // verdict needs some tens of samples after it.
                    const bool fast = tau < 10.0 * dt;
                    const double limit = dead + (fast ? std::max(8.0 * tau, 60.0 * dt) : 8.0 * tau);
                    test.duration = limit + 4.0 * tau + 60.0 * dt;
                    const double every = std::max({1.0, dt, tau / 20.0});
                    const Outcome o = watch(test.record(), standardStep(dt), test.duration, every);
                    const QString name = QStringLiteral("T %1 L %2 dt %3 noise %4: done at %5")
                                             .arg(tau).arg(dead).arg(dt).arg(noise).arg(o.done);
                    if (std::isnan(o.done)) {
                        if (noise <= 0.02)
                            failures << name;
                        continue;
                    }
                    const double covered = 1.0 - std::exp(-std::max(0.0, o.done - dead) / tau);
                    earliest = std::min(earliest, covered);
                    if (covered < 0.95)
                        failures << name;
                    const double after = (o.done - dead) / tau;
                    if (fast)
                        latestSamples = std::max(latestSamples, (o.done - dead) / dt);
                    else if (noise <= 0.02)
                        latest = std::max(latest, after);
                    else
                        latestNoisy = std::max(latestNoisy, after);
                    if (noise <= 0.02 && o.done > limit + every)
                        failures << name;
                }
            }
        }
    }
    qInfo("first order: earliest Settled at %.2f %% of the change; latest %.2f T + L (noise <= 2 %%), "
          "%.2f T + L (5 %%), %.0f polls + L (T < 10 polls)",
          100.0 * earliest, latest, latestNoisy, latestSamples);
    QVERIFY2(failures.isEmpty(), qPrintable(failures.join(QLatin1Char('\n'))));
}

void TstStepWatch::slowProcess()
{
    struct Case { double deadRatio, dt, noise; };
    for (const Case c : {Case{0.0, 1.0, 0.0}, Case{0.5, 1.0, 0.02}, Case{2.0, 1.0, 0.05},
                         Case{0.0, 0.2, 0.005}}) {
        const double tau = 600.0;
        const double dead = c.deadRatio * tau;
        Test test;
        test.pv = firstOrder(10.0, dead, tau);
        test.dt = c.dt;
        test.sigma = c.noise * 10.0;
        test.duration = 8.0 * tau + dead;
        const Outcome o = watch(test.record(), standardStep(c.dt), test.duration, tau / 20.0);
        QVERIFY(!std::isnan(o.done));
        const double after = (o.done - dead) / tau;
        qInfo("T 600 s, L %g s, poll %g s, noise %g: Settled at %.2f T + L", dead, c.dt, c.noise, after);
        QVERIFY(after >= 3.0);
    }
}

void TstStepWatch::otherShapes_data()
{
    QTest::addColumn<int>("shape");
    QTest::addColumn<double>("parameter");
    QTest::newRow("overdamped 5 + 4 s") << 0 << 4.0;
    QTest::newRow("overdamped 20 + 2 s") << 1 << 2.0;
    QTest::newRow("overshoot 0.3") << 2 << 0.3;
    QTest::newRow("overshoot 0.5") << 2 << 0.5;
    QTest::newRow("overshoot 0.7") << 2 << 0.7;
    QTest::newRow("inverse response small") << 3 << 1.0;
    QTest::newRow("inverse response large") << 3 << 4.0;
}

void TstStepWatch::otherShapes()
{
    QFETCH(int, shape);
    QFETCH(double, parameter);
    const double dead = 3.0;
    Curve unit;
    if (shape == 0) {
        unit = [=](double t) { return overdamped(t - dead, 5.0, parameter); };
    } else if (shape == 1) {
        unit = [=](double t) { return overdamped(t - dead, 20.0, parameter); };
    } else if (shape == 2) {
        unit = [=](double t) { return underdamped(t - dead, parameter, 0.2); };
    } else {
        // (1 - a s) / (1 + 10 s)^2: first moves the wrong way.
        unit = [=](double t) {
            const double x = (t - dead) / 10.0;
            return x <= 0.0 ? 0.0 : 1.0 - (1.0 + x * (1.0 + parameter / 10.0)) * std::exp(-x);
        };
    }
    for (double noise : {0.0, 0.005, 0.02}) {
        for (double dt : {0.2, 1.0}) {
            Test test;
            test.pv = [unit](double t) { return 20.0 + 10.0 * unit(t); };
            test.sigma = noise * 10.0;
            test.dt = dt;
            test.duration = 300.0;
            const double t95 = time95(test.pv, 20.0, 10.0, test.duration);
            const Outcome o = watch(test.record(), standardStep(dt), test.duration, 1.0);
            qInfo("noise %g poll %g: within 5 %% for good after %.0f s, Settled at %.0f s", noise, dt,
                  t95, o.done);
            QVERIFY(!std::isnan(o.done));
            QVERIFY(o.done >= t95);
        }
    }
}

void TstStepWatch::quantised()
{
    for (double change : {10.0, -2.0}) {
        for (double tau : {5.0, 60.0, 600.0}) {
            Test test;
            test.pv = firstOrder(change, 4.0, tau);
            test.quantum = 0.1;
            test.duration = 10.0 * tau + 30.0;
            const Outcome o = watch(test.record(), standardStep(test.dt), test.duration,
                                    std::max(1.0, tau / 40.0));
            QVERIFY(!std::isnan(o.done));
            qInfo("quantum 0.1, change %g, T %g: Settled at %.2f T + L", change, tau,
                  (o.done - 4.0) / tau);
            QVERIFY(o.done >= 4.0 + 3.0 * tau);
            QVERIFY(o.done <= 4.0 + 8.0 * tau);
        }
    }
}

void TstStepWatch::singleJump()
{
    // A process far faster than the polling: one change, then constant. Believed after a while.
    Test jump;
    jump.pv = [](double t) { return t < 2.0 - 1e-9 ? 20.0 : 30.0; };
    jump.duration = 120.0;
    const Outcome o = watch(jump.record(), standardStep(jump.dt), jump.duration, 1.0);
    QVERIFY(o.done >= 60.0 && o.done <= 75.0);

    // The first step of a quantised signal looks the same, until the next one comes.
    for (double change : {0.5, 1.0, 2.0}) {
        for (double tau : {600.0, 2000.0}) {
            Test test;
            test.pv = firstOrder(change, 4.0, tau);
            test.quantum = 0.1;
            test.dt = 1.0;
            test.duration = 3.0 * tau;
            const Outcome q = watch(test.record(), standardStep(test.dt), test.duration, tau / 40.0);
            QVERIFY(std::isnan(q.done) || q.done >= 4.0 + 3.0 * tau);
        }
    }
}

void TstStepWatch::noResponse()
{
    for (double sigma : {0.0, 0.2}) {
        for (quint32 seed = 1; seed <= 5; ++seed) {
            Test test;
            test.pv = [](double) { return 20.0; };
            test.sigma = sigma;
            test.seed = seed;
            test.duration = 600.0;
            const Recorder recorder = test.record();
            const OutputStep step = standardStep(test.dt);
            for (int t = 1; t <= 600; t += 7) {
                const StepProgress p = watchStep(recorder, kPv, kCo, step,
                                                 ProcessType::SelfRegulating, kStepAt + t);
                QCOMPARE(p.phase, t < 60 ? StepPhase::Waiting : StepPhase::NoResponse);
                QCOMPARE(p.elapsed, double(t));
                QVERIFY(std::isnan(p.responseTime));
                QVERIFY(std::isnan(p.suggestedC2));
            }
            const Outcome integrator = watch(recorder, step, 600.0, 20.0, ProcessType::Integrating);
            QCOMPARE(integrator.last, StepPhase::NoResponse);
        }
    }
}

void TstStepWatch::missingData()
{
    const OutputStep step = standardStep(0.2);
    // NaN gaps of a few polls do not change the verdict.
    Test gaps;
    const Curve clean = firstOrder(10.0, 2.0, 10.0);
    gaps.pv = [clean](double t) {
        return std::fmod(std::abs(t), 7.0) < 1.0 ? kNan : clean(t);
    };
    gaps.duration = 120.0;
    const Outcome o = watch(gaps.record(), step, gaps.duration, 1.0);
    QVERIFY(o.done >= 32.0 && o.done <= 82.0);

    // A PV that stops arriving is never judged.
    Test lost;
    lost.pv = [clean](double t) { return t > 20.0 ? kNan : clean(t); };
    lost.duration = 200.0;
    const Outcome l = watch(lost.record(), step, lost.duration, 1.0);
    QVERIFY(std::isnan(l.done));
    QCOMPARE(l.last, StepPhase::Responding);

    // A tag that was never recorded.
    Test ok;
    ok.pv = clean;
    const Recorder recorder = ok.record();
    const StepProgress p = watchStep(recorder, 99, kCo, step, ProcessType::SelfRegulating,
                                     kStepAt + 90.0);
    QCOMPARE(p.phase, StepPhase::NoResponse);
    QCOMPARE(checkSteady(recorder, 99, kCo, kStepAt).state, SteadyState::NotEnoughData);
    QVERIFY(!findOutputStep(recorder, 99, 0.0, 1.0));
}

void TstStepWatch::driftingBeforeStep()
{
    for (double drift : {0.01, -0.01}) {
        for (double sigma : {0.0, 0.05}) {
            Test test;
            const Curve clean = firstOrder(10.0, 5.0, 10.0);
            test.pv = [clean, drift](double t) { return clean(t) + drift * t; };
            test.sigma = sigma;
            test.duration = 150.0;
            const Outcome o = watch(test.record(), standardStep(test.dt), test.duration, 1.0);
            qInfo("drift %g/s, noise %g: response %.1f s, Settled at %.0f s", drift, sigma,
                  o.response, o.done);
            QVERIFY(o.response >= 5.0 && o.response < 10.0);
            QVERIFY(o.done >= 35.0 && o.done <= 85.0);
        }
    }
}

void TstStepWatch::outputMovedAgain()
{
    Test test;
    test.pv = firstOrder(10.0, 2.0, 10.0);
    test.duration = 100.0;
    const OutputStep step = standardStep(test.dt);
    for (double extra : {1.5, -1.5, 0.5, -0.5}) {
        test.co = [extra](double t) { return t < -1e-9 ? 40.0 : t < 20.0 - 1e-9 ? 50.0 : 50.0 + extra; };
        const Recorder recorder = test.record();
        const StepProgress p = watchStep(recorder, kPv, kCo, step, ProcessType::SelfRegulating,
                                         kStepAt + 60.0);
        if (std::abs(extra) > 1.0) {
            QCOMPARE(p.phase, StepPhase::OutputChanged);
            QVERIFY(std::abs(p.suggestedC2 - (kStepAt + 19.8)) < 1e-6);
        } else {
            QCOMPARE(p.phase, StepPhase::Settled);
            QCOMPARE(p.suggestedC2, kStepAt + 60.0);
        }
    }
    // An edge caught half way is part of the step, not a second change.
    test.co = [](double t) { return t < -1e-9 ? 40.0 : t < 0.1 ? 45.0 : 50.0; };
    const Recorder recorder = test.record();
    const auto found = findOutputStep(recorder, kCo, kStepAt - 5.0, 1.0);
    QVERIFY(found);
    QCOMPARE(found->after, 50.0);
    QCOMPARE(watchStep(recorder, kPv, kCo, *found, ProcessType::SelfRegulating, kStepAt + 60.0).phase,
             StepPhase::Settled);
}

void TstStepWatch::movesAgainAfterSettled()
{
    Test test;
    const Curve clean = firstOrder(10.0, 2.0, 5.0);
    test.pv = [clean](double t) { return clean(t) + (t > 60.0 ? 0.2 * (t - 60.0) : 0.0); };
    test.sigma = 0.02;
    test.duration = 100.0;
    const Recorder recorder = test.record();
    const OutputStep step = standardStep(test.dt);
    QCOMPARE(watchStep(recorder, kPv, kCo, step, ProcessType::SelfRegulating, kStepAt + 55.0).phase,
             StepPhase::Settled);
    QCOMPARE(watchStep(recorder, kPv, kCo, step, ProcessType::SelfRegulating, kStepAt + 75.0).phase,
             StepPhase::Responding);
}

void TstStepWatch::integrating()
{
    for (double slope : {0.5, -0.05}) {
        for (double sigma : {0.0, 0.05, 0.2}) {
            for (double drift : {0.0, 0.02}) {
                const double dead = 5.0;
                const double lag = 2.0;
                Test test;
                test.pv = [=](double t) {
                    const double x = t - dead;
                    const double ramp = x <= 0.0 ? 0.0 : x - lag * (1.0 - std::exp(-x / lag));
                    return 20.0 + drift * t + slope * ramp;
                };
                test.sigma = sigma;
                test.duration = 300.0;
                const Outcome o = watch(test.record(), standardStep(test.dt), test.duration, 1.0,
                                        ProcessType::Integrating);
                qInfo("ramp %g/s, noise %g, drift %g: response %.1f s, long enough at %.0f s", slope,
                      sigma, drift, o.response, o.done);
                QVERIFY(!std::isnan(o.done));
                QVERIFY(o.done >= o.response + 10.0);
                QVERIFY(o.done >= 3.0 * o.response);
                QVERIFY(o.done <= 150.0);
            }
        }
    }
    // A response that levels off quickly is never a ramp while it bends.
    Test test;
    test.pv = firstOrder(10.0, 2.0, 30.0);
    test.duration = 80.0;
    const Outcome o = watch(test.record(), standardStep(test.dt), test.duration, 1.0,
                            ProcessType::Integrating);
    QVERIFY(std::isnan(o.done));
}

void TstStepWatch::steadyCheck()
{
    const auto record = [](double dt, double duration, double sigma, double drift, quint32 seed,
                           double coChangeAt = -1.0) {
        Recorder recorder;
        std::mt19937 rng(seed);
        std::normal_distribution<double> noise(0.0, 1.0);
        for (int i = 0; i * dt <= duration + 1e-9; ++i) {
            const double t = i * dt;
            add(recorder, t, 50.0 + drift * t + (sigma > 0.0 ? sigma * noise(rng) : 0.0),
                coChangeAt >= 0.0 && t >= coChangeAt - 1e-9 ? 60.0 : 40.0);
        }
        return recorder;
    };

    int falseAlarms = 0;
    int missed = 0;
    const int seeds = 400;
    for (int seed = 1; seed <= seeds; ++seed) {
        falseAlarms += checkSteady(record(0.1, 30.0, 0.5, 0.0, seed), kPv, kCo, 30.0).state
                       != SteadyState::Steady;
        missed += checkSteady(record(0.1, 30.0, 0.5, 2.5 / 30.0, seed), kPv, kCo, 30.0).state
                  != SteadyState::Moving;
    }
    qInfo("checkSteady: %d false alarms and %d missed drifts in %d", falseAlarms, missed, seeds);
    QVERIFY(falseAlarms <= seeds / 100);
    QCOMPARE(missed, 0);

    const SteadyCheck constant = checkSteady(record(1.0, 40.0, 0.0, 0.0, 1), kPv, kCo, 40.0);
    QCOMPARE(constant.state, SteadyState::Steady);
    QCOMPARE(constant.noise, 0.0);
    QCOMPARE(constant.level, 50.0);
    QCOMPARE(constant.seconds, 30.0);
    const SteadyCheck moving = checkSteady(record(1.0, 40.0, 0.0, 0.1, 1), kPv, kCo, 40.0);
    QCOMPARE(moving.state, SteadyState::Moving);
    QVERIFY(std::abs(moving.drift - 3.0) < 1e-9);

    // Too little: time, samples, or time since the output changed.
    QCOMPARE(checkSteady(record(0.1, 9.0, 0.0, 0.0, 1), kPv, kCo, 9.0).state,
             SteadyState::NotEnoughData);
    QCOMPARE(checkSteady(record(2.0, 16.0, 0.0, 0.0, 1), kPv, kCo, 16.0).state,
             SteadyState::NotEnoughData);
    QCOMPARE(checkSteady(Recorder(), kPv, kCo, 10.0).state, SteadyState::NotEnoughData);
    const Recorder changed = record(0.2, 60.0, 0.0, 0.0, 1, 45.0);
    QCOMPARE(checkSteady(changed, kPv, kCo, 50.0).state, SteadyState::NotEnoughData);
    const SteadyCheck later = checkSteady(changed, kPv, kCo, 57.0);
    QCOMPARE(later.state, SteadyState::Steady);
    QVERIFY(std::abs(later.seconds - 12.0) < 1e-6);
}

void TstStepWatch::outputStep()
{
    const auto record = [](const QList<double> &co) {
        Recorder recorder;
        for (int i = 0; i < co.size(); ++i)
            add(recorder, i, 0.0, co[i]);
        return recorder;
    };
    // A single-sample spike is ignored; the real step behind it is found.
    auto step = findOutputStep(record({40, 40, 70, 40, 40, 50, 50}), kCo, 1.0, 1.0);
    QVERIFY(step);
    QCOMPARE(step->before, 40.0);
    QCOMPARE(step->after, 50.0);
    QCOMPARE(step->lastBefore, 4.0);
    QCOMPARE(step->time, 5.0);

    // The newest sample alone counts only when asked for.
    const Recorder newest = record({40, 40, 50});
    QVERIFY(!findOutputStep(newest, kCo, 1.0, 1.0));
    step = findOutputStep(newest, kCo, 1.0, 1.0, false);
    QVERIFY(step);
    QCOMPARE(step->time, 2.0);

    // Two-poll ramp, NaN samples, changes under the minimum, a downward step.
    step = findOutputStep(record({40, 40, 45, 50, 50}), kCo, 1.0, 1.0);
    QVERIFY(step);
    QCOMPARE(step->time, 2.0);
    QCOMPARE(step->after, 50.0);
    step = findOutputStep(record({40, kNan, kNan, 30, kNan, 30}), kCo, 2.0, 1.0);
    QVERIFY(step);
    QCOMPARE(step->before, 40.0);
    QCOMPARE(step->lastBefore, 0.0);
    QCOMPARE(step->time, 3.0);
    QVERIFY(!findOutputStep(record({40, 40.5, 40.5, 40.5}), kCo, 0.0, 1.0));
    QVERIFY(findOutputStep(record({0.2, 0.3, 0.3}), kCo, 0.0, 0.1));
    // Nothing recorded at or before `since`.
    QVERIFY(!findOutputStep(record({40, 50, 50}), kCo, -1.0, 1.0));
}

void TstStepWatch::simulatorLoops()
{
    struct Case {
        const char *name;
        mbloop::ProcessKind kind;
        bool pumped;
        double to;
        double dt;
        double length; ///< after the step
    };
    const Case cases[] = {
        {"level 101", mbloop::ProcessKind::Level, false, 60.0, 0.2, 400.0},
        {"level 101, step down", mbloop::ProcessKind::Level, false, 40.0, 1.0, 400.0},
        {"flow 201", mbloop::ProcessKind::Flow, false, 60.0, 0.2, 60.0},
        {"temperature 301", mbloop::ProcessKind::Temperature, false, 60.0, 1.0, 1800.0},
        {"level 101 pumped", mbloop::ProcessKind::Level, true, 55.0, 0.2, 90.0},
        {"level 101 pumped, down", mbloop::ProcessKind::Level, true, 45.0, 1.0, 90.0},
    };
    qInfo("%-24s %6s %9s %9s %9s", "loop (process seconds)", "poll", "response", "95 %", "done");
    for (const Case &c : cases) {
        mbloop::ControlLoop loop(mbloop::createProcess(c.kind, 1));
        if (c.pumped)
            loop.process().setParam(QStringLiteral("outletMode"), 1.0);
        loop.reset(50.0);
        // Lets the lags and the noise settle before recording (the pumped tank is balanced).
        loop.advance(c.kind == mbloop::ProcessKind::Temperature ? 120.0 : 20.0);
        Recorder recorder;
        QList<double> pv;
        const int before = int(std::lround(kStepAt / c.dt));
        const int after = int(std::lround(c.length / c.dt));
        for (int i = -before; i <= after; ++i) {
            if (i == 0)
                loop.setOut(c.to);
            add(recorder, kStepAt + i * c.dt, loop.pvPct(), loop.outPct());
            if (i >= 0)
                pv.append(loop.pvPct());
            loop.advance(c.dt);
        }
        const auto step = findOutputStep(recorder, kCo, kStepAt - 10.0, 1.0);
        QVERIFY(step);
        QVERIFY(std::abs(step->time - kStepAt) < 1e-6);
        QCOMPARE(checkSteady(recorder, kPv, kCo, kStepAt - c.dt).state, SteadyState::Steady);
        const Outcome o = watch(recorder, *step, c.length, 1.0,
                                c.pumped ? ProcessType::Integrating : ProcessType::SelfRegulating);
        QVERIFY(!std::isnan(o.done));
        double t95 = kNan;
        if (c.pumped) {
            const double level = pv.at(int(std::lround(o.done / c.dt)));
            QVERIFY2(level > 5.0 && level < 95.0, c.name);
        } else {
            const double base = loop.process().steadyPvPct(50.0);
            const double final = loop.process().steadyPvPct(c.to);
            for (int i = 0; i < pv.size(); ++i) {
                if (std::abs(pv[i] - base) >= 0.95 * std::abs(final - base)) {
                    t95 = i * c.dt;
                    break;
                }
            }
            QVERIFY2(o.done >= t95, c.name);
            QVERIFY2(o.done <= 3.0 * t95, c.name);
        }
        qInfo("%-24s %6.1f %9.1f %9.1f %9.0f", c.name, c.dt, o.response, t95, o.done);
    }
}

/// The table of docs/QUICK_START.md (and the French one): the level loop, OUT from 50 to 60 %, read
/// every 100 ms, with C1 and C2 where the guided step test puts them.
void TstStepWatch::quickStartNumbers()
{
    mbloop::ControlLoop loop(mbloop::createProcess(mbloop::ProcessKind::Level, 1));
    loop.reset(50.0);
    loop.advance(20.0);
    Recorder recorder;
    const double dt = 0.1;
    for (int i = -int(kStepAt / dt); i <= int(400.0 / dt); ++i) {
        if (i == 0)
            loop.setOut(60.0);
        add(recorder, kStepAt + i * dt, loop.pvPct(), loop.outPct());
        loop.advance(dt);
    }
    const auto step = findOutputStep(recorder, kCo, kStepAt - 10.0, 5.0);
    QVERIFY(step);
    double c2 = kNan;
    double settledAfter = kNan;
    for (double t = kStepAt + 1.0; t < kStepAt + 400.0 && std::isnan(c2); t += 1.0) {
        const StepProgress p = watchStep(recorder, kPv, kCo, *step, ProcessType::SelfRegulating, t);
        if (p.phase == StepPhase::Settled) {
            c2 = p.suggestedC2;
            settledAfter = t - kStepAt;
        }
    }
    QVERIFY(std::isfinite(c2));
    AnalysisSettings settings;
    settings.pvTagId = kPv;
    settings.deltaCoTagId = kCo;
    const StepResult r = analyzeStep(recorder, kPv, step->lastBefore, c2, settings);
    QVERIFY(r.valid && r.gain && r.deadTime && r.timeConstant);
    qInfo("settled after %.0f s, PV %.1f -> %.1f, K %.2f, L %.1f, T %.1f", settledAfter, r.y0,
          r.y100, *r.gain, *r.deadTime, *r.timeConstant);
    QVERIFY(settledAfter >= 110.0 && settledAfter <= 190.0); // "after 2 to 3 minutes"
    QVERIFY(std::abs(r.y100 - 72.0) < 1.0);
    QVERIFY(std::abs(*r.gain - 2.2) < 0.1);
    QVERIFY(std::abs(*r.deadTime - 4.0) < 1.0);
    QVERIFY(std::abs(*r.timeConstant - 32.0) < 3.0);
}

void TstStepWatch::timePerCall()
{
    // A full recording (72 000 rows), the step near its start: the longest a call can take.
    Test test;
    test.pv = firstOrder(10.0, 60.0, 900.0);
    test.sigma = 0.05;
    test.dt = 0.1;
    test.duration = 7159.9;
    const Recorder recorder = test.record();
    QCOMPARE(recorder.size(), 72000);
    const OutputStep step = standardStep(test.dt);
    for (ProcessType type : {ProcessType::SelfRegulating, ProcessType::Integrating}) {
        // The fastest of several calls: the others include time taken by other programs.
        double ms = std::numeric_limits<double>::infinity();
        for (int i = 0; i < 10; ++i) {
            QElapsedTimer timer;
            timer.start();
            watchStep(recorder, kPv, kCo, step, type, kStepAt + test.duration);
            ms = std::min(ms, double(timer.nsecsElapsed()) / 1e6);
        }
        qInfo("watchStep over 72 000 rows: %.1f ms per call", ms);
        QVERIFY(ms < 20.0);
    }
}

QTEST_GUILESS_MAIN(TstStepWatch)
#include "tst_stepwatch.moc"
