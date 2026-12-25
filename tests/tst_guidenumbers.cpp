// Numbers quoted in the Loop Simulator guides (English and French), measured on the simulator.
//
// One table (guideRows()): for each number the guides quote, the exact English text, the exact
// French text, how it is measured, the value and a tolerance that matches the guide's rounding.
// Every row is a separate row of three data-driven tests:
//   quotedInEnglish / quotedInFrench: the text is still in the guide (whitespace, line breaks and
//     NBSP normalised). A guide edit that changes a quoted number fails here: update the table
//     (and measure again) in the same change.
//   measured: the simulator still gives the number. A physics change fails here.
// Measurements step the models directly (no wall clock) and share their runs through caches.
// Numbers that are inputs (settings, register numbers, ranges) are not in the table.

#include "ClosedLoopAnalysis.h"
#include "ClosedLoopSim.h"
#include "ControlLoop.h"
#include "LoopMeasure.h"
#include "LoopModel.h"
#include "ProcessModel.h"
#include "Recorder.h"
#include "Scenario.h"
#include "StepAnalysis.h"
#include "TestSupport.h"
#include "Tuning.h"
#include "UltimateAnalysis.h"

#include <QDir>
#include <QFile>
#include <QMap>
#include <QSet>
#include <QtTest>

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <vector>

using namespace mbtest;

namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();

enum class Cmp { Near, AtLeast, AtMost };

struct Row
{
    QString id;
    QString en;               ///< the quoted English text
    QString fr;               ///< the quoted French text
    const char *how;          ///< how the number is measured
    Cmp cmp;
    double expected;          ///< the guide's number
    double tol;               ///< Near: |measured - expected| <= tol
    std::function<double()> measure;
};

QString U(const char *s) { return QString::fromUtf8(s); }

QString normalized(const QString &s) { return s.simplified(); }

QString readGuide(const QString &relativePath)
{
    QFile f(QDir(QStringLiteral(MC_DOCS_DIR)).filePath(relativePath));
    if (!f.open(QIODevice::ReadOnly)) {
        return {};
    }
    return normalized(QString::fromUtf8(f.readAll()));
}

// ===================================================================================
// Level loop 101
// ===================================================================================

struct LevelSteady
{
    double pv = 0.0;
    double levelM = 0.0;
    double qInLpm = 0.0;
    double qHvLpm = 0.0;
    double qFcvLpm = 0.0;
    double overflowLpm = 0.0;
};

/// Default settings, OUT 50 -> `out` at t = 0, 900 s, then the mean of 20 s.
const LevelSteady &levelSteady(int out)
{
    static QMap<int, LevelSteady> cache;
    const auto it = cache.constFind(out);
    if (it != cache.constEnd()) {
        return *it;
    }
    mbloop::LoopModel m(1);
    m.reset(mbloop::LoopParams{}, 50.0);
    m.setOut(out);
    m.advance(900.0);
    LevelSteady s;
    const int n = 200;
    for (int i = 0; i < n; ++i) {
        m.advance(0.1);
        const mbloop::LoopState &st = m.state();
        s.pv += st.pvPct / n;
        s.levelM += st.levelM / n;
        s.qInLpm += st.qIn * 60000.0 / n;
        s.qHvLpm += st.qHv * 60000.0 / n;
        s.qFcvLpm += st.qFcv * 60000.0 / n;
        s.overflowLpm += st.qOverflow * 60000.0 / n;
    }
    return *cache.insert(out, s);
}

/// T = 2 A h / Qhv at the steady state of OUT.
double levelTauS(int out)
{
    const LevelSteady &s = levelSteady(out);
    return 2.0 * mbloop::loop101::kTankAreaM2 * s.levelM / (s.qHvLpm / 60000.0);
}

const Model &levelSmith()
{
    static const Model m = modelOf(mbloop::LoopParams{}, ModelMethod::Smith);
    return m;
}
const Model &levelZero632()
{
    static const Model m = modelOf(mbloop::LoopParams{}, ModelMethod::ZeroTo632);
    return m;
}
const Model &levelZero632Early()
{
    static const Model m =
        modelOf(mbloop::LoopParams{}, ModelMethod::ZeroTo632, 50.0, 60.0, 0.5);
    return m;
}
const Model &levelSmith70()
{
    static const Model m = modelOf(mbloop::LoopParams{}, ModelMethod::Smith, 50.0, 70.0);
    return m;
}
const Model &levelSmith30()
{
    static const Model m = modelOf(mbloop::LoopParams{}, ModelMethod::Smith, 50.0, 30.0);
    return m;
}

/// Time after an OUT step 50 -> `outTo` until the PV stays within `band` (fraction of the change)
/// of its final value.
double levelSettleS(double outTo, double band)
{
    mbloop::LoopModel m(1);
    m.reset(mbloop::LoopParams{}, 50.0);
    m.advance(20.0);
    const double pv0 = m.pvPct();
    m.setOut(outTo);
    const double pv1 = levelSteady(int(outTo)).pv;
    double last = 0.0;
    for (int i = 1; i <= 4000; ++i) {
        m.advance(0.1);
        if (std::abs(m.pvPct() - pv1) > band * std::abs(pv1 - pv0)) {
            last = i * 0.1;
        }
    }
    return last;
}

struct Tuned
{
    double kp = 0.0;
    double ti = 0.0;
    double td = 0.0;
    StepPerf perf;
};

/// The PI row of `rule` on the Smith model of the level loop, closed on the simulator (SP 50 ->
/// 60 %, 400 s, settling band 2 % of the step).
const Tuned &levelTuned(mb::TuningRule rule)
{
    static QMap<int, Tuned> cache;
    const int key = int(rule);
    const auto it = cache.constFind(key);
    if (it != cache.constEnd()) {
        return *it;
    }
    const Model &m = levelSmith();
    const mb::TuningRow row = rowOf(mb::tune(m.K, m.L, m.T, rule, 0.0), mb::ControllerKind::PI);
    Tuned t;
    t.kp = row.kp.value_or(0.0);
    t.ti = row.ti.value_or(0.0);
    mbloop::LoopModel loop(1);
    loop.reset(mbloop::LoopParams{}, 50.0);
    loop.setSp(50.0);
    setAutoWith(loop, t.kp, t.ti, t.td);
    loop.advance(30.0);
    t.perf = setpointStepPerf(loop, 60.0, 400.0, 2.0);
    return *cache.insert(key, t);
}

/// What the Analysis panel predicts for a first-order model with dead time under a PI (SP step).
struct Predicted
{
    double overshootPct = 0.0;
    double settleS = kInf;
};

Predicted predictStep(double k, double l, double t, bool integrating, double kp, double ti,
                      double pv0, double co0, double spStep, double durationS)
{
    mb::SimulationSetup s;
    s.model.k = k;
    s.model.l = l;
    s.model.t = t;
    s.model.integrating = integrating;
    s.pid.kp = kp;
    s.pid.ti = ti;
    s.pv0 = pv0;
    s.co0 = co0;
    s.spStep = spStep;
    s.durationS = durationS;
    const mb::ClosedLoopSeries series = mb::simulateClosedLoop(s);
    mb::ClosedLoopSettings settings;
    settings.settlingBandPct = 2.0;
    const mb::ClosedLoopResult r =
        mb::analyzeClosedLoopSeries(series, 0.0, durationS, settings, 0.0, 100.0);
    Predicted p;
    p.overshootPct = r.overshootPct.value_or(0.0);
    p.settleS = r.settlingTime.value_or(kInf);
    return p;
}

Predicted predictLevel(mb::TuningRule rule)
{
    const Model &m = levelSmith();
    const Tuned &t = levelTuned(rule);
    return predictStep(m.K, m.L, m.T, false, t.kp, t.ti, 50.0, 50.0, 10.0, 300.0);
}

/// Level loop, P only: the gain at which the loop oscillates without decaying (bisection) and the
/// period there.
struct Ultimate
{
    double ku = 0.0;
    double periodS = 0.0;
};

double periodOf(const std::vector<double> &pv, double dt)
{
    double mean = 0.0;
    for (double v : pv) {
        mean += v;
    }
    mean /= static_cast<double>(pv.size());
    std::vector<double> ups;
    for (std::size_t i = 1; i < pv.size(); ++i) {
        if (pv[i - 1] < mean && pv[i] >= mean
            && (ups.empty() || static_cast<double>(i) * dt - ups.back() > 3.0)) {
            ups.push_back(static_cast<double>(i) * dt);
        }
    }
    return ups.size() >= 2 ? (ups.back() - ups.front()) / static_cast<double>(ups.size() - 1) : 0.0;
}

const Ultimate &levelPOnly()
{
    static const Ultimate u = [] {
        // SP 50 -> 51 kicks the loop at its operating point; the oscillation grows (or does not
        // decay) when the peak to peak of 100 s late in the run is at least 97 % of the one early.
        const auto trial = [](double kp, double *period) {
            mbloop::LoopModel m(1);
            m.reset(mbloop::LoopParams{}, 50.0);
            m.setSp(50.0);
            setAutoWith(m, kp, 0.0);
            m.setSp(51.0);
            m.advance(100.0);
            const auto window = [&m](double seconds, std::vector<double> *keep) {
                double lo = kInf;
                double hi = -kInf;
                for (int i = 0; i < int(seconds * 10.0); ++i) {
                    m.advance(0.1);
                    lo = std::min(lo, m.pvPct());
                    hi = std::max(hi, m.pvPct());
                    if (keep) {
                        keep->push_back(m.pvPct());
                    }
                }
                return hi - lo;
            };
            std::vector<double> early;
            const double first = window(150.0, &early); // 100 s .. 250 s
            m.advance(250.0);
            const double last = window(100.0, nullptr); // 500 s .. 600 s
            if (period) {
                *period = periodOf(early, 0.1);
            }
            return last >= 0.97 * first;
        };
        double lo = 4.0;
        double hi = 16.0;
        while (hi - lo > 0.05) {
            const double mid = 0.5 * (lo + hi);
            (trial(mid, nullptr) ? hi : lo) = mid;
        }
        Ultimate r;
        r.ku = hi;
        trial(hi, &r.periodS);
        return r;
    }();
    return u;
}

/// Relay test on LIC-101 (SP 52 % with the PV at 50 %, bias 50 %), then the Ultimate analysis of
/// 4 or more cycles (PV and OUT sampled every 0.1 s, cursors at 40 s and 140 s).
struct RelayRun
{
    mb::UltimateResult result;
    double pvMin = 0.0;
    double pvMax = 0.0;
};

RelayRun relayRun(double d, double h)
{
    mbloop::LoopModel m(1);
    m.reset(mbloop::LoopParams{}, 50.0);
    m.setSp(52.0);
    mbloop::RelaySettings relay;
    relay.dPct = d;
    relay.hPct = h;
    m.setRelay(relay);
    m.setRelayOn(true);
    mb::Recorder rec;
    RelayRun r;
    r.pvMin = kInf;
    r.pvMax = -kInf;
    const double t1 = 40.0;
    const double t2 = 140.0;
    for (int i = 0; i <= 1400; ++i) {
        const double t = i * 0.1;
        rec.append(batch(t, m.pvPct(), m.outPct()));
        if (t >= t1 && t <= t2) {
            r.pvMin = std::min(r.pvMin, m.pvPct());
            r.pvMax = std::max(r.pvMax, m.pvPct());
        }
        m.advance(0.1);
    }
    mb::UltimateSettings us;
    us.test = mb::UltimateTest::Relay;
    us.relayAmplitude = 0.0; // from the CO
    us.relayHysteresis = h;
    r.result = mb::analyzeUltimate(rec, kPv, kCo, t1, t2, us, 0.0, 100.0);
    return r;
}

const RelayRun &relayDefault()
{
    static const RelayRun r = relayRun(10.0, 0.5);
    return r;
}

/// Closed loop at the PI row of an ultimate-tuning rule (Ku, Pu of the default relay test).
StepPerf levelUltimateTuned(mb::UltimateRule rule, double *kp, double *ti)
{
    const RelayRun &r = relayDefault();
    const mb::TuningRow row = rowOf(mb::tuneUltimate(*r.result.ku, *r.result.pu, rule),
                                    mb::ControllerKind::PI);
    mbloop::LoopModel loop(1);
    loop.reset(mbloop::LoopParams{}, 50.0);
    loop.setSp(50.0);
    setAutoWith(loop, row.kp.value_or(0.0), row.ti.value_or(0.0));
    loop.advance(30.0);
    if (kp) {
        *kp = row.kp.value_or(0.0);
    }
    if (ti) {
        *ti = row.ti.value_or(0.0);
    }
    return setpointStepPerf(loop, 60.0, 400.0, 2.0);
}

/// Auto with the Kp and Ti typed as the guide's table gives them, SP 50 -> 60 %.
const StepPerf &levelTyped(double kp, double ti)
{
    static QMap<int, StepPerf> cache;
    const int key = int(kp * 100.0) * 10000 + int(ti * 10.0);
    const auto it = cache.constFind(key);
    if (it != cache.constEnd()) {
        return *it;
    }
    mbloop::LoopModel loop(1);
    loop.reset(mbloop::LoopParams{}, 50.0);
    loop.setSp(50.0);
    setAutoWith(loop, kp, ti);
    loop.advance(30.0);
    return *cache.insert(key, setpointStepPerf(loop, 60.0, 400.0, 2.0));
}

/// Default tuning (Kp 1, Ti 30 s): SP 50 -> 60 %, the band of 5 % of the step is 0.5 %.
const StepPerf &levelDefaultPid()
{
    static const StepPerf p = [] {
        mbloop::LoopModel loop(1);
        loop.reset(mbloop::LoopParams{}, 50.0);
        loop.setSp(50.0);
        setAutoWith(loop, 1.0, 30.0);
        loop.advance(30.0);
        return setpointStepPerf(loop, 60.0, 400.0, 5.0);
    }();
    return p;
}

/// Auto at SP 60 % with Kp 1, Ti 30 s; OUT at the steady state, then HV-102 50 -> 60 %.
struct LevelLoad
{
    double outBefore = 0.0;
    double outAfter = 0.0;
};

const LevelLoad &levelLoad()
{
    static const LevelLoad l = [] {
        mbloop::LoopModel loop(1);
        loop.reset(mbloop::LoopParams{}, 50.0);
        loop.setSp(60.0);
        setAutoWith(loop, 1.0, 30.0);
        loop.advance(800.0);
        LevelLoad r;
        for (int i = 0; i < 200; ++i) {
            loop.advance(0.1);
            r.outBefore += loop.outPct() / 200.0;
        }
        mbloop::LoopParams p = loop.params();
        p.hvOpeningPct = 60.0;
        loop.setParams(p);
        loop.advance(800.0);
        for (int i = 0; i < 200; ++i) {
            loop.advance(0.1);
            r.outAfter += loop.outPct() / 200.0;
        }
        return r;
    }();
    return l;
}

/// HV-102 50 -> 60 % in Manual at OUT 50: the level settles lower.
double levelAfterBiggerOutlet()
{
    mbloop::LoopModel m(1);
    m.reset(mbloop::LoopParams{}, 50.0);
    mbloop::LoopParams p = m.params();
    p.hvOpeningPct = 60.0;
    m.setParams(p);
    m.advance(900.0);
    return meanPv(m, 20.0);
}

/// The PI of the Smith IMC row with Td = L / 2 and no transmitter damping: OUT peak to peak.
double levelDerivativeChatter()
{
    mbloop::LoopParams p;
    p.ltDampingS = 0.0;
    mbloop::LoopModel m(1);
    m.reset(p, 50.0);
    m.setSp(50.0);
    const Model &sm = levelSmith();
    setAutoWith(m, 1.9, 32.0, sm.L / 2.0);
    m.advance(60.0);
    double lo = kInf;
    double hi = -kInf;
    for (int i = 0; i < 600; ++i) {
        m.advance(0.1);
        lo = std::min(lo, m.outPct());
        hi = std::max(hi, m.outPct());
    }
    return hi - lo;
}

/// From the 0 % / 63.2 % model (C1 10 s before the step), the PI of Ziegler-Nichols.
double levelZeroZnKp()
{
    const Model &z = levelZero632();
    return *rowOf(mb::tune(z.K, z.L, z.T, mb::TuningRule::ZieglerNichols), mb::ControllerKind::PI).kp;
}

double levelZeroZnOutRange()
{
    const Model &z = levelZero632();
    const mb::TuningRow row =
        rowOf(mb::tune(z.K, z.L, z.T, mb::TuningRule::ZieglerNichols), mb::ControllerKind::PI);
    const ClosedLoop c = closedLoopRow(mbloop::LoopParams{}, row);
    return c.outMax - c.outMin;
}

// ---- time of the stroke, the pipe, overflow ----

double strokeTimeS(double from, double to)
{
    mbloop::LoopModel m(1);
    m.reset(mbloop::LoopParams{}, from);
    m.advance(5.0);
    m.setOut(to);
    for (int i = 1; i <= 2000; ++i) {
        m.advance(0.01);
        if (std::abs(m.stemPct() - to) < 1e-6) {
            return i * 0.01;
        }
    }
    return kInf;
}

double pipeDelayS()
{
    mbloop::LoopModel m(1);
    m.reset(mbloop::LoopParams{}, 50.0);
    m.advance(5.0);
    const double q0 = m.state().qFcv;
    const double qin0 = m.state().qIn;
    m.setOut(60.0);
    double tFcv = -1.0;
    for (int i = 1; i <= 1000; ++i) {
        m.advance(0.01);
        if (tFcv < 0.0 && m.state().qFcv > q0 + 1e-12) {
            tFcv = i * 0.01;
        }
        if (m.state().qIn > qin0 + 1e-12) {
            return i * 0.01 - tFcv;
        }
    }
    return kInf;
}

double overflowThresholdOutPct()
{
    double lo = 50.0;
    double hi = 100.0;
    const mbloop::LoopParams p;
    for (int i = 0; i < 40; ++i) {
        const double mid = 0.5 * (lo + hi);
        (mbloop::LoopModel::steadyLevelM(p, mid) > mbloop::loop101::kOverflowLevelM ? hi : lo) = mid;
    }
    return lo;
}

// ===================================================================================
// Noise of the three transmitters (damping 0): amplitude and the time between new values
// ===================================================================================

struct NoiseStat
{
    double amplitude = 0.0;
    double periodS = 0.0;
};

NoiseStat noiseStat(mbloop::ControlLoop &loop, double seconds = 60.0, double dt = 0.01)
{
    const int n = int(std::lround(seconds / dt));
    std::vector<double> pv;
    pv.reserve(std::size_t(n));
    for (int i = 0; i < n; ++i) {
        loop.advance(dt);
        pv.push_back(loop.pvPct());
    }
    const auto mm = std::minmax_element(pv.begin(), pv.end());
    int changes = 0;
    for (std::size_t i = 1; i < pv.size(); ++i) {
        if (std::abs(pv[i] - pv[i - 1]) > 1e-6) {
            ++changes;
        }
    }
    NoiseStat s;
    s.amplitude = 0.5 * (*mm.second - *mm.first);
    s.periodS = changes > 0 ? seconds / changes : kInf;
    return s;
}

NoiseStat levelNoise()
{
    static const NoiseStat s = [] {
        mbloop::LoopParams p;
        p.ltDampingS = 0.0;
        mbloop::LoopModel m(1);
        m.reset(p, 50.0);
        m.advance(5.0);
        return noiseStat(m);
    }();
    return s;
}

NoiseStat flowNoise()
{
    static const NoiseStat s = [] {
        auto loop = makeLoop(withSettings(kFlowCase, {{QStringLiteral("ftNoisePct"), 1.0},
                                                      {QStringLiteral("ftDampingS"), 0.0}}),
                             50.0);
        loop->advance(5.0);
        return noiseStat(*loop);
    }();
    return s;
}

NoiseStat tempNoise()
{
    static const NoiseStat s = [] {
        auto loop = makeLoop(withSettings(kTempCase, {{QStringLiteral("ttNoisePct"), 0.05},
                                                      {QStringLiteral("thermowellS"), 0.0}}),
                             50.0);
        loop->advance(5.0);
        return noiseStat(*loop);
    }();
    return s;
}

// ===================================================================================
// Pumped outlet (integrating level)
// ===================================================================================

mbloop::LoopParams pumpParams()
{
    mbloop::LoopParams p;
    p.outletMode = mbloop::OutletMode::Pump;
    p.outletPumpLpm = 150.0;
    return p;
}

double pumpHoldLevelPct()
{
    mbloop::LoopModel m(1);
    m.reset(pumpParams(), 50.0);
    m.advance(120.0);
    return meanPv(m, 20.0);
}

/// The pulse test of the guide: OUT 50 -> 60 % at 20 s, back to 50 % at 50 s, analysed from 10 s to
/// 65 s as an integrating process.
const mb::IntegratingResult &pumpPulse()
{
    static const mb::IntegratingResult r = [] {
        mbloop::LoopModel m(1);
        m.reset(pumpParams(), 50.0);
        mb::Recorder rec;
        const double stepAt = 20.0;
        const double backAt = 50.0;
        double co = 50.0;
        for (int i = 0; i <= 330; ++i) {
            const double t = i * 0.2;
            if (std::abs(t - stepAt) < 1e-6) {
                m.setOut(60.0);
                co = 55.0; // the sample on the 50 % level
            } else if (t > stepAt && t < backAt - 1e-6) {
                co = 60.0;
            } else if (std::abs(t - backAt) < 1e-6) {
                m.setOut(50.0);
                co = 55.0;
            } else if (t > backAt) {
                co = 50.0;
            }
            rec.append(batch(t, m.pvPct(), co));
            m.advance(0.2);
        }
        mb::AnalysisSettings s;
        s.pvTagId = kPv;
        s.deltaCoTagId = kCo;
        s.processType = mb::ProcessType::Integrating;
        return mb::analyzeIntegrating(rec, kPv, 10.0, 65.0, s);
    }();
    return r;
}

/// An OUT step 50 -> 60 % that is not undone: time until the level reaches the overflow (99 %).
double pumpStepToOverflowS()
{
    mbloop::LoopModel m(1);
    m.reset(pumpParams(), 50.0);
    m.advance(10.0);
    m.setOut(60.0);
    for (int i = 1; i <= 2000; ++i) {
        m.advance(0.1);
        if (m.state().levelM >= mbloop::loop101::kOverflowLevelM - 1e-9) {
            return i * 0.1;
        }
    }
    return kInf;
}

struct PumpTuned
{
    double kp = 0.0;
    double ti = 0.0;
    Predicted predicted;
    StepPerf measured;
};

const PumpTuned &pumpTuned(mb::TuningRule rule, double lambda)
{
    static QMap<int, PumpTuned> cache;
    const int key = int(rule) * 1000 + int(lambda);
    const auto it = cache.constFind(key);
    if (it != cache.constEnd()) {
        return *it;
    }
    const mb::IntegratingResult &p = pumpPulse();
    const mb::TuningRow row = rowOf(mb::tuneIntegrating(*p.kv, *p.deadTime, rule, lambda),
                                    mb::ControllerKind::PI);
    PumpTuned t;
    t.kp = row.kp.value_or(0.0);
    t.ti = row.ti.value_or(0.0);
    t.predicted = predictStep(*p.kv, *p.deadTime, 1.0, true, t.kp, t.ti, 50.0, 50.0, 10.0, 300.0);
    mbloop::LoopModel loop(1);
    loop.reset(pumpParams(), 50.0);
    loop.setSp(50.0);
    setAutoWith(loop, t.kp, t.ti);
    loop.advance(20.0);
    t.measured = setpointStepPerf(loop, 60.0, 300.0, 2.0);
    return *cache.insert(key, t);
}

/// Auto at SP 50 % with the integrating IMC PI; the outlet pump flow 150 -> 165 L/min.
struct PumpLoad
{
    double dip = 0.0;        ///< max SP - PV
    double dipTimeS = 0.0;
    double settleS = kInf;   ///< 2 % of the dip
    double outEnd = 0.0;
    double predictedDip = 0.0;
};

const PumpLoad &pumpLoad(double lambda)
{
    static QMap<int, PumpLoad> cache;
    const int key = int(lambda);
    const auto it = cache.constFind(key);
    if (it != cache.constEnd()) {
        return *it;
    }
    const mb::IntegratingResult &p = pumpPulse();
    const mb::TuningRow row =
        rowOf(mb::tuneIntegrating(*p.kv, *p.deadTime, mb::TuningRule::ImcLambda, lambda),
              mb::ControllerKind::PI);
    mbloop::LoopModel loop(1);
    loop.reset(pumpParams(), 50.0);
    loop.setSp(50.0);
    setAutoWith(loop, *row.kp, *row.ti);
    loop.advance(60.0);
    mb::ClosedLoopSeries s;
    s.t << 0.0;
    s.pv << loop.pvPct();
    s.sp << 50.0;
    s.co << loop.outPct();
    mbloop::LoopParams params = loop.params();
    params.outletPumpLpm = 165.0;
    loop.setParams(params);
    for (int i = 1; i <= 2000; ++i) {
        loop.advance(0.1);
        s.t << i * 0.1;
        s.pv << loop.pvPct();
        s.sp << 50.0;
        s.co << loop.outPct();
    }
    mb::ClosedLoopSettings settings;
    settings.test = mb::ClosedLoopTest::Disturbance;
    settings.settlingBandPct = 2.0;
    const mb::ClosedLoopResult r = mb::analyzeClosedLoopSeries(s, 0.0, 200.0, settings, 0.0, 100.0);
    PumpLoad l;
    l.dip = r.maxDeviation.value_or(0.0);
    l.dipTimeS = r.maxDeviationTime.value_or(0.0);
    l.settleS = r.settlingTime.value_or(kInf);
    l.outEnd = loop.outPct();
    // the Analysis panel's prediction for a load step of -5 (1 % of OUT is 3 L/min)
    mb::SimulationSetup setup;
    setup.model.k = *p.kv;
    setup.model.l = *p.deadTime;
    setup.model.integrating = true;
    setup.pid.kp = *row.kp;
    setup.pid.ti = *row.ti;
    setup.pv0 = 50.0;
    setup.co0 = 50.0;
    setup.test = mb::ClosedLoopTest::Disturbance;
    setup.loadStep = -5.0;
    setup.durationS = 200.0;
    const mb::ClosedLoopSeries ps = mb::simulateClosedLoop(setup);
    const mb::ClosedLoopResult pr = mb::analyzeClosedLoopSeries(ps, 0.0, 200.0, settings, 0.0, 100.0);
    l.predictedDip = std::abs(pr.maxDeviation.value_or(0.0));
    return *cache.insert(key, l);
}

// ===================================================================================
// Flow loop 201
// ===================================================================================

double flowSteadyLpm(double out, bool linear)
{
    auto loop = makeLoop(withSettings(kFlowCase, {{QStringLiteral("valveCharacteristic"),
                                                   linear ? 0.0 : 1.0}}),
                         50.0);
    loop->setOut(out);
    loop->advance(30.0);
    return meanPv(*loop, 10.0) * kFlowCase.scale;
}

const Model &flowSmith()
{
    static const Model m = processModelOf(kFlowCase, 50.0, 60.0, ModelMethod::Smith);
    return m;
}

/// Time from the OUT step 50 -> 60 % until the flow has made 63.2 % of its change.
double flowT632S()
{
    auto loop = makeLoop(kFlowCase, 50.0);
    loop->advance(5.0);
    const double pv0 = loop->process().steadyPvPct(50.0);
    const double pv1 = loop->process().steadyPvPct(60.0);
    loop->setOut(60.0);
    for (int i = 1; i <= 3000; ++i) {
        loop->advance(0.01);
        if (loop->pvPct() >= pv0 + 0.632 * (pv1 - pv0)) {
            return i * 0.01;
        }
    }
    return kInf;
}

const Tuned &flowTuned(mb::TuningRule rule)
{
    static QMap<int, Tuned> cache;
    const int key = int(rule);
    const auto it = cache.constFind(key);
    if (it != cache.constEnd()) {
        return *it;
    }
    const Model &m = flowSmith();
    const mb::TuningRow row = rowOf(mb::tune(m.K, m.L, m.T, rule, 0.0), mb::ControllerKind::PI);
    Tuned t;
    t.kp = row.kp.value_or(0.0);
    t.ti = row.ti.value_or(0.0);
    auto loop = makeLoop(kFlowCase, 50.0);
    const double sp = loop->process().steadyPvPct(50.0);
    loop->setSp(sp);
    setAutoWith(*loop, t.kp, t.ti);
    loop->advance(10.0);
    t.perf = setpointStepPerf(*loop, sp + 10.0, 120.0, 2.0);
    return *cache.insert(key, t);
}

/// The sticky-valve example scenario with Ti = `ti`: limit cycle after 120 s, over 300 s.
LimitCycle stickyCycle(double ti)
{
    QString error;
    const std::optional<mbloop::Scenario> s = mbloop::loadScenario(
        QDir(QStringLiteral(MC_EXAMPLES_DIR)).filePath("flow201-sticky-valve.mbloop"), &error);
    if (!s) {
        qWarning("sticky scenario: %s", qPrintable(error));
        return {};
    }
    mbloop::ControlLoop loop(mbloop::createProcess(s->process, 1));
    mbloop::applyScenario(loop, *s);
    mbloop::PidSettings pid = loop.pid();
    pid.tiS = ti;
    loop.setPid(pid);
    return limitCycle(loop, 120.0, 300.0);
}

const LimitCycle &sticky(double ti)
{
    static QMap<int, LimitCycle> cache;
    const int key = int(ti);
    const auto it = cache.constFind(key);
    if (it != cache.constEnd()) {
        return *it;
    }
    return *cache.insert(key, stickyCycle(ti));
}

/// With the stiction at 0 the PI settles: |mean PV - SP| over the last 60 s.
double stickyOffNoCycle()
{
    QString error;
    const std::optional<mbloop::Scenario> s = mbloop::loadScenario(
        QDir(QStringLiteral(MC_EXAMPLES_DIR)).filePath("flow201-sticky-valve.mbloop"), &error);
    if (!s) {
        return kInf;
    }
    mbloop::ControlLoop loop(mbloop::createProcess(s->process, 1));
    mbloop::applyScenario(loop, *s);
    loop.process().setParam(QStringLiteral("stictionPct"), 0.0);
    loop.advance(200.0);
    const double mean = meanPv(loop, 60.0);
    return std::abs(mean - loop.spPct());
}

// ===================================================================================
// Temperature loop 301
// ===================================================================================

ProcessCase tempCase(const QMap<QString, double> &extra = {})
{
    return withSettings(kTempCase, extra);
}

double stateValue(const mbloop::ControlLoop &loop, const char *key)
{
    for (const mbloop::StateValue &v : loop.process().stateValues()) {
        if (v.key == QLatin1String(key)) {
            return v.value;
        }
    }
    return std::numeric_limits<double>::quiet_NaN();
}

/// Steady temperature (deg C, noise off) from the simulation started at the steady state of OUT and
/// run for 300 s (it must hold it).
double tempSteadyC(double out, double flowLpm, bool linear)
{
    auto loop = makeLoop(tempCase({{QStringLiteral("ttNoisePct"), 0.0},
                                   {QStringLiteral("throughFlowLpm"), flowLpm},
                                   {QStringLiteral("valveCharacteristic"), linear ? 0.0 : 1.0}}),
                         out);
    loop->advance(300.0);
    return meanPv(*loop, 20.0);
}

const Model &tempSmith()
{
    static const Model m = processModelOf(kTempCase, 50.0, 60.0, ModelMethod::Smith);
    return m;
}
const Model &tempLowSmith()
{
    static const Model m = processModelOf(kTempCase, 30.0, 40.0, ModelMethod::Smith,
                                          {{QStringLiteral("throughFlowLpm"), 10.0}});
    return m;
}
const Model &tempNormalSmith3040()
{
    static const Model m = processModelOf(kTempCase, 30.0, 40.0, ModelMethod::Smith);
    return m;
}

const Tuned &tempTuned(mb::TuningRule rule)
{
    static QMap<int, Tuned> cache;
    const int key = int(rule);
    const auto it = cache.constFind(key);
    if (it != cache.constEnd()) {
        return *it;
    }
    const Model &m = tempSmith();
    const mb::TuningRow row = rowOf(mb::tune(m.K, m.L, m.T, rule, 0.0), mb::ControllerKind::PI);
    Tuned t;
    t.kp = row.kp.value_or(0.0);
    t.ti = row.ti.value_or(0.0);
    auto loop = makeLoop(kTempCase, 50.0);
    const double sp = loop->process().steadyPvPct(50.0);
    loop->setSp(sp);
    setAutoWith(*loop, t.kp, t.ti);
    loop->advance(10.0);
    t.perf = setpointStepPerf(*loop, sp + 10.0, 1500.0, 2.0);
    return *cache.insert(key, t);
}

/// IMC tuning of the 20 L/min step (Kp 1.49, Ti 128 s) at `flowLpm`, SP step +10 deg C from the
/// steady state of OUT `out`.
StepPerf tempFixedTuning(double flowLpm, double out)
{
    auto loop = makeLoop(tempCase({{QStringLiteral("throughFlowLpm"), flowLpm}}), out);
    const double sp = loop->process().steadyPvPct(out);
    loop->setSp(sp);
    setAutoWith(*loop, 1.49, 128.0);
    loop->advance(10.0);
    return setpointStepPerf(*loop, sp + 10.0, 1500.0, 2.0);
}

/// Open-loop step with the coil lag, the thermowell lag, the stroke and the noise at 0: the first
/// movement of the PV (pipe dead time) and the time to 63.2 % of the change, from the step.
struct TempLags
{
    double firstMoveS = 0.0;
    double t632S = 0.0;
};

TempLags tempLags(double flowLpm, double outFrom, double outTo)
{
    auto loop = makeLoop(tempCase({{QStringLiteral("ttNoisePct"), 0.0},
                                   {QStringLiteral("coilLagS"), 0.0},
                                   {QStringLiteral("thermowellS"), 0.0},
                                   {QStringLiteral("strokeS"), 0.0},
                                   {QStringLiteral("throughFlowLpm"), flowLpm}}),
                         outFrom);
    loop->advance(20.0);
    const double pv0 = loop->pvPct();
    const double pv1 = loop->process().steadyPvPct(outTo);
    loop->setOut(outTo);
    TempLags r;
    bool moved = false;
    for (int i = 1; i <= 60000; ++i) {
        loop->advance(0.01);
        const double pv = loop->pvPct();
        if (!moved && std::abs(pv - pv0) > 1e-6) {
            moved = true;
            r.firstMoveS = i * 0.01;
        }
        if (pv >= pv0 + 0.632 * (pv1 - pv0)) {
            r.t632S = i * 0.01;
            break;
        }
    }
    return r;
}

/// Time after the OUT step 50 -> 60 % (20 L/min, no noise) until the PV stays within 1 % of the
/// change of its final value.
double tempSettleS()
{
    auto loop = makeLoop(tempCase({{QStringLiteral("ttNoisePct"), 0.0}}), 50.0);
    loop->advance(20.0);
    const double pv0 = loop->pvPct();
    const double pv1 = loop->process().steadyPvPct(60.0);
    loop->setOut(60.0);
    double last = 0.0;
    for (int i = 1; i <= 20000; ++i) { // 2000 s
        loop->advance(0.1);
        if (std::abs(loop->pvPct() - pv1) > 0.01 * std::abs(pv1 - pv0)) {
            last = i * 0.1;
        }
    }
    return last;
}

double tempSteamAtFullOpening(const char *key)
{
    auto loop = makeLoop(tempCase({{QStringLiteral("ttNoisePct"), 0.0}}), 100.0);
    loop->advance(60.0);
    return stateValue(*loop, key);
}

// ===================================================================================
// The table
// ===================================================================================

class Rows
{
public:
    void add(const char *id, const char *en, const char *fr, double expected, double tol,
             const char *how, std::function<double()> fn, Cmp cmp = Cmp::Near)
    {
        m_rows.push_back(Row{U(id), U(en), U(fr), how, cmp, expected, tol, std::move(fn)});
    }
    const std::vector<Row> &rows() const { return m_rows; }

private:
    std::vector<Row> m_rows;
};

void addLevelRows(Rows &t)
{
    // ---- settled levels and flows ----
    struct Settled
    {
        int out;
        const char *line;
        double inflow;
        double level;
    };
    const Settled settled[] = {{30, "| 30 % | 90 L/min | 18 % |", 90.0, 18.0},
                               {50, "| 50 % | 150 L/min | 50 % |", 150.0, 50.0},
                               {60, "| 60 % | 180 L/min | 72 % |", 180.0, 72.0},
                               {70, "| 70 % | 210 L/min | 98 % |", 210.0, 98.0}};
    for (const Settled &s : settled) {
        const int out = s.out;
        const QByteArray a = "level.settled." + QByteArray::number(out) + ".level";
        const QByteArray b = "level.settled." + QByteArray::number(out) + ".inflow";
        t.add(a.constData(), s.line, s.line, s.level, 0.6,
              "default loop, OUT 50 -> OUT, 900 s, mean PV of 20 s",
              [out] { return levelSteady(out).pv; });
        t.add(b.constData(), s.line, s.line, s.inflow, 0.6, "same run: Qin in L/min",
              [out] { return levelSteady(out).qInLpm; });
    }
    t.add("level.settled.overflow",
          "| above about 70 % | | 99 % and water leaves through the overflow |",
          "| plus d'environ 70 % | | 99 % et l'eau sort par le trop-plein |", 99.0, 0.1,
          "OUT 80 %: PV after 900 s", [] { return levelSteady(80).pv; });
    t.add("level.overflow.threshold", "| above about 70 % |", "| plus d'environ 70 % |", 70.4, 0.6,
          "OUT at which the steady level reaches the overflow (bisection on steadyLevelM)",
          [] { return overflowThresholdOutPct(); });
    t.add("level.overflow.max", "The level cannot go above 99 %.",
          "Le niveau ne peut pas dépasser 99 %.", 99.0, 0.01,
          "OUT 100 %: the true level after 900 s, in %",
          [] { return 100.0 * levelSteady(100).levelM; });
    t.add("level.overflow.pvStays", "The level rises to 99 % and stays there.",
          "Le niveau monte à 99 % et y reste.", 99.0, 0.1, "OUT 80 %: PV after 900 s",
          [] { return levelSteady(80).pv; });
    t.add("level.step.pvRises72", "The PV rises to about 72 %.", "PV monte à environ 72 %.", 72.0,
          0.6, "OUT 50 -> 60: PV after 900 s", [] { return levelSteady(60).pv; });

    // ---- gains ----
    t.add("level.gain.30to50", "about 1.6 %/% between 30 and 50 %", "environ 1.6 %/% entre 30 et 50 %",
          1.6, 0.05, "(PV at OUT 50 - PV at OUT 30) / 20",
          [] { return (levelSteady(50).pv - levelSteady(30).pv) / 20.0; });
    t.add("level.gain.50to60", "2.2 %/% between 50 and 60 %", "2.2 %/% entre 50 et 60 %", 2.2, 0.05,
          "(PV at OUT 60 - PV at OUT 50) / 10",
          [] { return (levelSteady(60).pv - levelSteady(50).pv) / 10.0; });
    t.add("level.gain.50to70", "2.4 %/% between 50 and 70 %", "2.4 %/% entre 50 et 70 %", 2.4, 0.05,
          "(PV at OUT 70 - PV at OUT 50) / 20",
          [] { return (levelSteady(70).pv - levelSteady(50).pv) / 20.0; });

    // ---- time constant ----
    t.add("level.tau.50", "about 28 s at a level of 50 %", "environ 28 s à un niveau de 50 %", 28.0,
          1.0, "2 A h / Qhv at the steady state of OUT 50", [] { return levelTauS(50); });
    t.add("level.tau.18", "about 17 s at a level of 18 %", "environ 17 s à un niveau de 18 %", 17.0,
          1.0, "2 A h / Qhv at the steady state of OUT 30", [] { return levelTauS(30); });
    t.add("level.tau.72", "about 34 s at 72 %", "environ 34 s à 72 %", 34.0, 1.0,
          "2 A h / Qhv at the steady state of OUT 60", [] { return levelTauS(60); });
    t.add("level.settleTime", "a step settles in about 2.5 minutes, in real time",
          "un échelon se stabilise en environ 2.5 minutes, en temps réel", 150.0, 20.0,
          "OUT 50 -> 60: time until PV stays within 1 % of the change of its final value",
          [] { return levelSettleS(60.0, 0.01); });

    // ---- physics constants measured on the model ----
    t.add("level.fcv.maxFlow", "(300 L/min at full opening and full speed)",
          "(300 L/min à pleine ouverture et pleine vitesse)", 300.0, 0.5,
          "OUT 100 %, pump 100 %: flow through FCV-101", [] { return levelSteady(100).qFcvLpm; });
    t.add("level.fcv.stroke", "moves toward OUT at most 100 % per 5 s (full stroke time)",
          "va vers OUT d'au plus 100 % par 5 s (temps de course complète)", 5.0, 0.05,
          "OUT 0 -> 100: time for the stem to arrive", [] { return strokeTimeS(0.0, 100.0); });
    t.add("level.fcv.stroke10", "(a 10 % move takes 0.5 s)", "(un déplacement de 10 % prend 0.5 s)",
          0.5, 0.02, "OUT 50 -> 60: time for the stem to arrive",
          [] { return strokeTimeS(50.0, 60.0); });
    t.add("level.pipe.deadTime", "It adds a pure dead time of 2 s.",
          "Elle ajoute un temps mort pur de 2 s.", 2.0, 0.02,
          "OUT 50 -> 60: time between the first change of Qfcv and of Qin", [] { return pipeDelayS(); });
    t.add("level.noise.amplitude", "It has 2 s damping and a noise of ±0.05 %",
          "Il a un amortissement de 2 s et un bruit de ±0.05 %", 0.05, 0.005,
          "damping 0, steady level, 60 s every 10 ms: (max - min) / 2 of PV",
          [] { return levelNoise().amplitude; });
    t.add("level.noise.period", "(a new value every 0.1 s of simulation time)",
          "(une nouvelle valeur toutes les 0.1 s de temps simulé)", 0.1, 0.005,
          "same run: duration / number of changes of PV", [] { return levelNoise().periodS; });

    // ---- step test K, L, T ----
    t.add("level.step.K", "**K** (about 2.2 %/%)", "**K** (environ 2.2 %/%)", 2.2, 0.11,
          "OUT 50 -> 60, Smith, C1 10 s before the step", [] { return levelSmith().K; });
    t.add("level.step.L", "With the default method, Smith, L is about 4 s.",
          "Avec la méthode par défaut, Smith, L vaut environ 4 s.", 4.0, 0.5,
          "same", [] { return levelSmith().L; });
    t.add("level.step.T", "**T**: about 32 to 33 s with Smith.", "**T** : environ 32 à 33 s avec Smith.",
          32.5, 1.5, "same", [] { return levelSmith().T; });
    t.add("level.step.zero632.L10", "it is 1.2 s with C1 10 s before the step",
          "1.2 s avec C1 10 s avant l'échelon", 1.2, 0.4,
          "OUT 50 -> 60, 0 % / 63.2 % model, C1 10 s before", [] { return levelZero632().L; });
    t.add("level.step.zero632.L05", "and 0.25 s with C1 0.5 s before it",
          "0.25 s avec C1 0.5 s avant", 0.25, 0.2, "same with C1 0.5 s before",
          [] { return levelZero632Early().L; });
    t.add("level.step.zero632.T", "T is about 35 s.", "T vaut environ 35 s.", 35.3, 2.0,
          "0 % / 63.2 % model, C1 10 s before", [] { return levelZero632().T; });
    t.add("level.step.zero632.range", "L becomes much shorter (between about 0.3 and 1.2 s)",
          "L devient beaucoup plus court (entre environ 0.3 et 1.2 s)", 1.2, 0.4,
          "upper end of the range: C1 10 s before (the lower end is the C1 0.5 s row)",
          [] { return levelZero632().L; });
    t.add("level.step.K70", "(2.4 against 2.2 %/%)", "(2.4 contre 2.2 %/%)", 2.4, 0.12,
          "OUT 50 -> 70, Smith", [] { return levelSmith70().K; });
    t.add("level.step.T70larger", "Step from 50 to 70 % and T is larger than for 50 to 60 %",
          "Un échelon de 50 à 70 % donne un T plus grand que de 50 à 60 %", 0.5, 0.0,
          "T (OUT 50 -> 70) - T (OUT 50 -> 60), Smith", [] { return levelSmith70().T - levelSmith().T; },
          Cmp::AtLeast);
    t.add("level.step.smaller30", "Step from 50 to 30 % and both are smaller.",
          "Un échelon de 50 à 30 % donne des valeurs plus petites.", -0.01, 0.0,
          "the larger of K and T differences, OUT 50 -> 30 minus 50 -> 60, Smith",
          [] {
              return std::max(levelSmith30().K - levelSmith().K, levelSmith30().T - levelSmith().T);
          },
          Cmp::AtMost);
    t.add("level.load.hv60", "the level falls to about 35 %", "le niveau descend à environ 35 %",
          35.0, 1.0, "Manual OUT 50, HV-102 50 -> 60 %: PV after 900 s", [] { return levelAfterBiggerOutlet(); });

    // ---- closed loop: the default tuning ----
    t.add("level.closed.default.overshoot", "PV rises to 60 % with no overshoot",
          "PV monte à 60 % sans dépassement", 0.5, 0.0,
          "Kp 1, Ti 30, SP 50 -> 60: overshoot in % of the step", [] { return levelDefaultPid().overshootPct; },
          Cmp::AtMost);
    t.add("level.closed.default.settle", "after about 30 s", "après environ 30 s", 30.0, 8.0,
          "same: time until |PV - SP| stays within 0.5 % (5 % of the step)",
          [] { return levelDefaultPid().settleS; });
    t.add("level.closed.default.outJump", "OUT first jumps by Kp × 10 % = 10 %, to 60 %",
          "OUT saute d'abord de Kp × 10 % = 10 %, à 60 %", 60.0, 1.5, "same: the largest OUT",
          [] { return levelDefaultPid().outMax; });
    t.add("level.closed.default.outEnd", "settles at about 55 %", "se stabilise à environ 55 %", 55.0,
          1.0, "same: OUT after 400 s", [] { return levelDefaultPid().outEnd; });
    t.add("level.closed.znPeak", "(it peaks near 66 %)", "(elle culmine près de 66 %)", 66.0, 2.0,
          "Ziegler-Nichols PI from Smith, SP 50 -> 60: the highest PV",
          [] { return levelTuned(mb::TuningRule::ZieglerNichols).perf.peakPv; });
    t.add("level.closed.loadOutBefore", "OUT ends at about 66 %, against about 55 % before.",
          "OUT finit à environ 66 %, contre environ 55 % avant.", 55.0, 1.0,
          "Auto, Kp 1, Ti 30, SP 60: OUT before the HV-102 move",
          [] { return levelLoad().outBefore; });
    t.add("level.closed.loadOutAfter", "OUT ends at about 66 %, against about 55 % before.",
          "OUT finit à environ 66 %, contre environ 55 % avant.", 66.0, 1.0,
          "same: OUT 800 s after HV-102 50 -> 60 %", [] { return levelLoad().outAfter; });
    t.add("level.closed.loadStep", "a bigger outlet acts like 11 % less OUT",
          "une vidange plus grande agit comme une OUT plus basse de 11 %", 11.0, 1.0,
          "OUT after - OUT before, same runs",
          [] { return levelLoad().outAfter - levelLoad().outBefore; });
    t.add("level.closed.derivativeNoise", "OUT chatters by several %", "OUT oscille de plusieurs %",
          2.0, 0.0, "damping 0, Kp 1.9, Ti 32, Td L/2: OUT peak to peak over 60 s",
          [] { return levelDerivativeChatter(); }, Cmp::AtLeast);

    // ---- closed loop: the tuning table (settling band 2 %) ----
    struct TuneRow
    {
        const char *key;
        mb::TuningRule rule;
        const char *en;
        const char *fr;
        double kp, ti, overshoot, settle;
    };
    const TuneRow tuneRows[] = {
        {"imc", mb::TuningRule::ImcLambda,
         "| IMC / lambda, λ = Auto (= L) | PI | 1.9 | 32 s | about 5 % | about 27 s |",
         "| IMC / lambda, λ = Auto (= L) | PI | 1.9 | 32 s | environ 5 % | environ 27 s |", 1.9, 32.0,
         5.0, 27.0},
        {"simc", mb::TuningRule::Simc,
         "| SIMC, λ = Auto (= L) | PI | 1.9 | 32 s | about 6 % | about 27 s |",
         "| SIMC, λ = Auto (= L) | PI | 1.9 | 32 s | environ 6 % | environ 27 s |", 1.9, 32.0, 6.0,
         27.0},
        {"zn", mb::TuningRule::ZieglerNichols,
         "| Ziegler-Nichols | PI | 3.4 | 13 s | about 60 % | about 52 s |",
         "| Ziegler-Nichols | PI | 3.4 | 13 s | environ 60 % | environ 52 s |", 3.4, 13.0, 60.0, 52.0},
        {"cc", mb::TuningRule::CohenCoon,
         "| Cohen-Coon | PI | 3.4 | 10.5 s | about 73 % | about 65 s |",
         "| Cohen-Coon | PI | 3.4 | 10.5 s | environ 73 % | environ 65 s |", 3.4, 10.5, 73.0, 65.0}};
    for (const TuneRow &r : tuneRows) {
        const mb::TuningRule rule = r.rule;
        const QByteArray k = QByteArray("level.tuning.") + r.key;
        const QByteArray kpId = k + ".kp";
        const QByteArray tiId = k + ".ti";
        const QByteArray osId = k + ".overshoot";
        const QByteArray stId = k + ".settle";
        t.add(kpId.constData(), r.en, r.fr, r.kp, 0.15, "Smith model of the OUT 50 -> 60 step, PI row",
              [rule] { return levelTuned(rule).kp; });
        t.add(tiId.constData(), r.en, r.fr, r.ti, 1.0, "same", [rule] { return levelTuned(rule).ti; });
        t.add(osId.constData(), r.en, r.fr, r.overshoot, std::max(2.0, 0.12 * r.overshoot),
              "closed on the simulator, SP 50 -> 60, overshoot in % of the step",
              [rule] { return levelTuned(rule).perf.overshootPct; });
        t.add(stId.constData(), r.en, r.fr, r.settle, std::max(3.0, 0.15 * r.settle),
              "same: settling time, band 2 % of the step",
              [rule] { return levelTuned(rule).perf.settleS; });
    }
    t.add("level.tuning.zeroKp12", "Ziegler-Nichols then gives a Kp of about 12 or more",
          "Ziegler-Nichols donne alors un Kp d'environ 12 ou plus", 11.5, 0.0,
          "Ziegler-Nichols PI from the 0 % / 63.2 % model (C1 10 s before)",
          [] { return levelZeroZnKp(); }, Cmp::AtLeast);
    t.add("level.tuning.zeroSwing", "OUT swings between 0 and 100 %", "OUT oscille entre 0 et 100 %",
          99.9, 0.0, "same tuning closed on the simulator: OUT max - OUT min",
          [] { return levelZeroZnOutRange(); }, Cmp::AtLeast);
    t.add("level.tuning.pOnlyLimit", "The limit of this loop with P only is about Kp 8.5",
          "La limite de cette boucle avec P seulement est d'environ Kp 8.5", 8.5, 0.2,
          "P only, SP 50 -> 51: smallest Kp whose oscillation does not decay (bisection)",
          [] { return levelPOnly().ku; });

    // ---- predictions ----
    t.add("level.predict.imc.overshoot",
          "| IMC / lambda, λ = Auto (= L) | PI | about 4.7 % | about 24.5 s |",
          "| IMC / lambda, λ = Auto (= L) | PI | environ 4.7 % | environ 24.5 s |", 4.7, 0.6,
          "the Analysis panel's simulation of the measured Smith model, IMC PI",
          [] { return predictLevel(mb::TuningRule::ImcLambda).overshootPct; });
    t.add("level.predict.imc.settle",
          "| IMC / lambda, λ = Auto (= L) | PI | about 4.7 % | about 24.5 s |",
          "| IMC / lambda, λ = Auto (= L) | PI | environ 4.7 % | environ 24.5 s |", 24.5, 2.5,
          "same", [] { return predictLevel(mb::TuningRule::ImcLambda).settleS; });
    t.add("level.predict.zn.overshoot", "| Ziegler-Nichols | PI | about 70 % | about 59 s |",
          "| Ziegler-Nichols | PI | environ 70 % | environ 59 s |", 70.0, 6.0, "same, Ziegler-Nichols PI",
          [] { return predictLevel(mb::TuningRule::ZieglerNichols).overshootPct; });
    t.add("level.predict.zn.settle", "| Ziegler-Nichols | PI | about 70 % | about 59 s |",
          "| Ziegler-Nichols | PI | environ 70 % | environ 59 s |", 59.0, 6.0, "same",
          [] { return predictLevel(mb::TuningRule::ZieglerNichols).settleS; });
}

void addIntegratingRows(Rows &t)
{
    t.add("pump.balance", "OUT = 50 % holds the level", "OUT = 50 % maintient le niveau", 50.0, 0.05,
          "OUT that balances the outlet pump (150 L/min, pump 100 %)",
          [] { return mbloop::LoopModel::balancingOutPct(pumpParams()); });
    t.add("pump.holds", "the level holds at 50 % and does not move",
          "le niveau reste à 50 % et ne bouge pas", 50.0, 0.3,
          "pumped outlet at OUT 50: PV after 120 s", [] { return pumpHoldLevelPct(); });
    t.add("pump.pulse.slopeBefore", "| Slope before | 0 %/s |", "| Slope before | 0 %/s |", 0.0, 0.02,
          "pulse OUT 50 -> 60 -> 50: least-squares slope before the step",
          [] { return pumpPulse().slopeBefore; });
    t.add("pump.pulse.slopeAfter", "| Slope after | 0.71 %/s |", "| Slope after | 0.71 %/s |", 0.71, 0.02,
          "same: slope after the step", [] { return pumpPulse().slopeAfter; });
    t.add("pump.pulse.deltaCo", "| ΔCO | 10 % |", "| ΔCO | 10 % |", 10.0, 0.1, "same: ΔCO",
          [] { return pumpPulse().deltaCo.value_or(0.0); });
    t.add("pump.pulse.kv", "| Kv | 0.071 %/s/% |", "| Kv | 0.071 %/s/% |", 0.071, 0.002, "same: Kv",
          [] { return pumpPulse().kv.value_or(0.0); });
    t.add("pump.pulse.L", "| L | 4.2 s |", "| L | 4.2 s |", 4.2, 0.4, "same: L",
          [] { return pumpPulse().deadTime.value_or(0.0); });
    t.add("pump.pulse.fit", "| Fit error | Good (below 1 %) |", "| Fit error | Good (sous 1 %) |", 1.0,
          0.0, "same: RMS of the fit in % of the PV change", [] { return pumpPulse().fitRmsPercent.value_or(kInf); },
          Cmp::AtMost);
    t.add("pump.pulse.startsRising", "The level starts to rise after about 4 s",
          "Le niveau se met à monter après environ 4 s", 4.2, 0.6, "same: L",
          [] { return pumpPulse().deadTime.value_or(0.0); });
    t.add("pump.step.toOverflow", "run the level up to the overflow in about 70 s",
          "ferait monter le niveau jusqu'au trop-plein en environ 70 s", 70.0, 6.0,
          "OUT 50 -> 60 not undone: time until the level reaches 99 %",
          [] { return pumpStepToOverflowS(); });

    struct PumpRow
    {
        const char *key;
        mb::TuningRule rule;
        double lambda;
        const char *en;
        const char *fr;
        double kp, ti, predOs, predSettle, measOs, measSettle;
    };
    const PumpRow rows[] = {
        {"imc", mb::TuningRule::ImcLambda, 0.0,
         "| IMC / lambda, λ = Auto (= L) | 2.5 | 12.7 s | 83 % overshoot, 65 s | 71 % overshoot, 57 s |",
         "| IMC / lambda, λ = Auto (= L) | 2.5 | 12.7 s | 83 % de dépassement, 65 s | 71 % de dépassement, 57 s |",
         2.5, 12.7, 83.0, 65.0, 71.0, 57.0},
        {"imc13", mb::TuningRule::ImcLambda, 13.0,
         "| IMC / lambda, λ = 13 s | 1.5 | 30 s | 29 %, 76 s | 29 %, 76 s |",
         "| IMC / lambda, λ = 13 s | 1.5 | 30 s | 29 %, 76 s | 29 %, 76 s |", 1.5, 30.0, 29.0, 76.0,
         29.0, 76.0},
        {"simc", mb::TuningRule::Simc, 0.0,
         "| SIMC, λ = Auto (= L) | 1.7 | 34 s | 28 %, 83 s | 27 %, 86 s |",
         "| SIMC, λ = Auto (= L) | 1.7 | 34 s | 28 %, 83 s | 27 %, 86 s |", 1.7, 34.0, 28.0, 83.0, 27.0,
         86.0},
        {"zn", mb::TuningRule::ZieglerNichols, 0.0,
         "| Ziegler-Nichols | 3.0 | 14 s | 95 %, 90 s | 75 %, 60 s |",
         "| Ziegler-Nichols | 3.0 | 14 s | 95 %, 90 s | 75 %, 60 s |", 3.0, 14.0, 95.0, 90.0, 75.0,
         60.0}};
    for (const PumpRow &r : rows) {
        const mb::TuningRule rule = r.rule;
        const double lambda = r.lambda;
        const QByteArray k = QByteArray("pump.tuning.") + r.key;
        const QByteArray ids[6] = {k + ".kp", k + ".ti", k + ".predOs", k + ".predSettle",
                                   k + ".measOs", k + ".measSettle"};
        t.add(ids[0].constData(), r.en, r.fr, r.kp, 0.15, "tuneIntegrating on the measured Kv and L",
              [rule, lambda] { return pumpTuned(rule, lambda).kp; });
        t.add(ids[1].constData(), r.en, r.fr, r.ti, std::max(0.5, 0.04 * r.ti), "same",
              [rule, lambda] { return pumpTuned(rule, lambda).ti; });
        t.add(ids[2].constData(), r.en, r.fr, r.predOs, std::max(3.0, 0.1 * r.predOs),
              "the Analysis panel's simulation of the integrating model, overshoot",
              [rule, lambda] { return pumpTuned(rule, lambda).predicted.overshootPct; });
        t.add(ids[3].constData(), r.en, r.fr, r.predSettle, std::max(5.0, 0.1 * r.predSettle),
              "same: settling time, band 2 %",
              [rule, lambda] { return pumpTuned(rule, lambda).predicted.settleS; });
        t.add(ids[4].constData(), r.en, r.fr, r.measOs, std::max(3.0, 0.1 * r.measOs),
              "Auto on the pumped-outlet simulator, SP 50 -> 60: overshoot",
              [rule, lambda] { return pumpTuned(rule, lambda).measured.overshootPct; });
        t.add(ids[5].constData(), r.en, r.fr, r.measSettle, std::max(5.0, 0.1 * r.measSettle),
              "same: settling time, band 2 %",
              [rule, lambda] { return pumpTuned(rule, lambda).measured.settleS; });
    }

    // ---- load disturbance (outlet pump flow 150 -> 165 L/min) ----
    const char *dipEn = "PV dips by about 2 % after about 11 s, and comes back to SP within about 60 s";
    const char *dipFr = "PV baisse d'environ 2 % après environ 11 s, et revient à SP en environ 60 s";
    t.add("pump.load.dip", dipEn, dipFr, 2.0, 0.5,
          "IMC integrating PI, lambda = L, Auto at SP 50, pump flow 150 -> 165: largest SP - PV",
          [] { return pumpLoad(0.0).dip; });
    t.add("pump.load.dipTime", dipEn, dipFr, 11.0, 3.0, "same: time of the largest deviation",
          [] { return pumpLoad(0.0).dipTimeS; });
    t.add("pump.load.settle", dipEn, dipFr, 60.0, 15.0, "same: settling time, band 2 % of the dip",
          [] { return pumpLoad(0.0).settleS; });
    t.add("pump.load.outEnd", "OUT ends at 55 % (165 L/min needs 55 %)",
          "OUT finit à 55 % (165 L/min demande 55 %)", 55.0, 0.5, "same: OUT after 200 s",
          [] { return pumpLoad(0.0).outEnd; });
    t.add("pump.load.predicted", "the prediction gives a dip of about 2.4 %",
          "la prédiction donne un creux d'environ 2.4 %", 2.4, 0.4,
          "the Analysis panel's simulation, load step -5, same tuning",
          [] { return pumpLoad(0.0).predictedDip; });
    const char *dip13En = "the dip is larger (about 3 %) and the recovery slower (about 85 s)";
    const char *dip13Fr = "le creux est plus grand (environ 3 %) et le retour plus lent (environ 85 s)";
    t.add("pump.load13.dip", dip13En, dip13Fr, 3.0, 0.6, "same with lambda = 13 s: largest SP - PV",
          [] { return pumpLoad(13.0).dip; });
    t.add("pump.load13.settle", dip13En, dip13Fr, 85.0, 20.0, "same: settling time, band 2 % of the dip",
          [] { return pumpLoad(13.0).settleS; });
}

void addRelayRows(Rows &t)
{
    const char *swingEn = "with a period of about 19 s and a swing of PV from about 49.4 to 54.2 %";
    const char *swingFr = "avec une période d'environ 19 s et une excursion de PV d'environ 49.4 à 54.2 %";
    t.add("relay.period", swingEn, swingFr, 19.0, 1.5,
          "relay d 10, h 0.5, SP 52, bias 50: Pu between 40 s and 140 s",
          [] { return relayDefault().result.pu.value_or(0.0); });
    t.add("relay.pvMin", swingEn, swingFr, 49.4, 0.4, "same: lowest PV between 40 s and 140 s",
          [] { return relayDefault().pvMin; });
    t.add("relay.pvMax", swingEn, swingFr, 54.2, 0.4, "same: highest PV",
          [] { return relayDefault().pvMax; });
    t.add("relay.amplitude", "| Amplitude a | 2.4 % |", "| Amplitude a | 2.4 % |", 2.4, 0.15,
          "same: a of the Ultimate analysis", [] { return relayDefault().result.amplitude.value_or(0.0); });
    t.add("relay.d", "| Relay amplitude d | 10 % |", "| Relay amplitude d | 10 % |", 10.0, 0.1,
          "same: d measured from the CO", [] { return relayDefault().result.relayAmplitude.value_or(0.0); });
    t.add("relay.pu", "| Pu | 19 s |", "| Pu | 19 s |", 19.0, 1.5, "same",
          [] { return relayDefault().result.pu.value_or(0.0); });
    t.add("relay.ku", "| Ku | 5.4 %/% |", "| Ku | 5.4 %/% |", 5.4, 0.4, "same, h 0.5",
          [] { return relayDefault().result.ku.value_or(0.0); });
    t.add("relay.cycles", "| Cycles | 4 or more |", "| Cycles | 4 ou plus |", 4.0, 0.0, "same",
          [] { return double(relayDefault().result.cycles); }, Cmp::AtLeast);
    t.add("relay.kuLow", "Here it is lower, about a third",
          "Ici, elle l'est davantage, d'environ un tiers", 0.33, 0.07,
          "1 - Ku (relay) / Ku (P only, bisection)",
          [] { return 1.0 - relayDefault().result.ku.value_or(0.0) / levelPOnly().ku; });
    t.add("relay.pOnlyKu", "steadily at about Kp 8.5, with a period of about 14 s",
          "vers Kp 8.5, avec une période d'environ 14 s", 8.5, 0.2,
          "P only, SP 50 -> 51: smallest Kp whose oscillation does not decay", [] { return levelPOnly().ku; });
    t.add("relay.pOnlyPeriod", "steadily at about Kp 8.5, with a period of about 14 s",
          "vers Kp 8.5, avec une période d'environ 14 s", 14.0, 1.5, "same: period at that gain",
          [] { return levelPOnly().periodS; });

    // closed loop with the ultimate-test rules
    const char *znEn = "| Ziegler-Nichols (closed loop) | 2.4 | 16 s | 35 % overshoot, settles in 29 s |";
    const char *znFr =
        "| Ziegler-Nichols (closed loop) | 2.4 | 16 s | 35 % de dépassement, stabilisation en 29 s |";
    const char *tlEn = "| Tyreus-Luyben | 1.7 | 42 s | no overshoot, settles in 68 s |";
    const char *tlFr = "| Tyreus-Luyben | 1.7 | 42 s | pas de dépassement, stabilisation en 68 s |";
    t.add("relay.zn.kp", znEn, znFr, 2.4, 0.2, "tuneUltimate on the measured Ku and Pu, PI", [] {
        double kp = 0.0;
        levelUltimateTuned(mb::UltimateRule::ZieglerNichols, &kp, nullptr);
        return kp;
    });
    t.add("relay.zn.ti", znEn, znFr, 16.0, 1.5, "same", [] {
        double ti = 0.0;
        levelUltimateTuned(mb::UltimateRule::ZieglerNichols, nullptr, &ti);
        return ti;
    });
    t.add("relay.zn.overshoot", znEn, znFr, 35.0, 6.0,
          "Auto on the simulator with the Kp and Ti of the table, SP 50 -> 60: overshoot in % of the step",
          [] { return levelTyped(2.4, 16.0).overshootPct; });
    t.add("relay.zn.settle", znEn, znFr, 29.0, 5.0, "same: settling time, band 2 %",
          [] { return levelTyped(2.4, 16.0).settleS; });
    t.add("relay.tl.kp", tlEn, tlFr, 1.7, 0.15, "tuneUltimate on the measured Ku and Pu, PI", [] {
        double kp = 0.0;
        levelUltimateTuned(mb::UltimateRule::TyreusLuyben, &kp, nullptr);
        return kp;
    });
    t.add("relay.tl.ti", tlEn, tlFr, 42.0, 3.0, "same", [] {
        double ti = 0.0;
        levelUltimateTuned(mb::UltimateRule::TyreusLuyben, nullptr, &ti);
        return ti;
    });
    t.add("relay.tl.overshoot", tlEn, tlFr, 1.0, 0.0,
          "same with the Kp and Ti of the table: overshoot in % of the step",
          [] { return levelTyped(1.7, 42.0).overshootPct; },
          Cmp::AtMost);
    t.add("relay.tl.settle", tlEn, tlFr, 68.0, 7.0, "same: settling time, band 2 %",
          [] { return levelTyped(1.7, 42.0).settleS; });

    // PID rows of the two rules
    struct PidRow
    {
        const char *key;
        mb::UltimateRule rule;
        const char *en;
        const char *fr;
        double kp, ti, td;
    };
    const PidRow pids[] = {
        {"zn", mb::UltimateRule::ZieglerNichols, "Ziegler-Nichols 3.2, 9.5 s and 2.4 s",
         "Ziegler-Nichols, 3.2, 9.5 s et 2.4 s", 3.2, 9.5, 2.4},
        {"tl", mb::UltimateRule::TyreusLuyben, "Tyreus-Luyben 2.5, 42 s and 3.0 s",
         "Tyreus-Luyben, 2.5, 42 s et 3.0 s", 2.5, 42.0, 3.0}};
    for (const PidRow &r : pids) {
        const mb::UltimateRule rule = r.rule;
        const auto row = [rule] {
            const RelayRun &run = relayDefault();
            return rowOf(mb::tuneUltimate(*run.result.ku, *run.result.pu, rule), mb::ControllerKind::PID);
        };
        const QByteArray k = QByteArray("relay.pid.") + r.key;
        const QByteArray kpId = k + ".kp";
        const QByteArray tiId = k + ".ti";
        const QByteArray tdId = k + ".td";
        t.add(kpId.constData(), r.en, r.fr, r.kp, 0.25, "tuneUltimate on the measured Ku and Pu, PID Kp",
              [row] { return row().kp.value_or(0.0); });
        t.add(tiId.constData(), r.en, r.fr, r.ti, std::max(1.0, 0.06 * r.ti), "same, Ti",
              [row] { return row().ti.value_or(0.0); });
        t.add(tdId.constData(), r.en, r.fr, r.td, 0.35, "same, Td", [row] { return row().td.value_or(0.0); });
    }

    t.add("relay.d5.amplitudeHalf", "the amplitude falls to about half",
          "l'amplitude tombe à environ la moitié", 0.5, 0.1,
          "relay d 5, h 0.25: a / a (d 10, h 0.5)",
          [] { return relayRun(5.0, 0.25).result.amplitude.value_or(0.0) / relayDefault().result.amplitude.value_or(1.0); });
    t.add("relay.d5.ku", "comes out about the same (about 5.9 %/%)",
          "sort à peu près pareil (environ 5.9 %/%)", 5.9, 0.5, "relay d 5, h 0.25: Ku",
          [] { return relayRun(5.0, 0.25).result.ku.value_or(0.0); });
    t.add("relay.h0.ku", "Ku comes out higher (about 6.6 %/%)", "Ku sort plus haut (environ 6.6 %/%)",
          6.6, 0.5, "relay d 10, h 0: Ku", [] { return relayRun(10.0, 0.0).result.ku.value_or(0.0); });
}

void addFlowRows(Rows &t)
{
    struct Steady
    {
        int out;
        const char *line;
        double eqp;
        double lin;
    };
    const Steady steady[] = {{30, "| 30 % | 52 L/min | 149 L/min |", 52.0, 149.0},
                             {50, "| 50 % | 100 L/min | 169 L/min |", 100.0, 169.0},
                             {70, "| 70 % | 150 L/min | 176 L/min |", 150.0, 176.0},
                             {100, "| 100 % | 180 L/min | 180 L/min |", 180.0, 180.0}};
    for (const Steady &s : steady) {
        const int out = s.out;
        const QByteArray a = "flow.steady." + QByteArray::number(out) + ".eqp";
        const QByteArray b = "flow.steady." + QByteArray::number(out) + ".linear";
        t.add(a.constData(), s.line, s.line, s.eqp, 0.6,
              "default flow loop, OUT 50 -> OUT, 30 s, mean of 10 s, no noise (L/min)",
              [out] { return flowSteadyLpm(out, false); });
        t.add(b.constData(), s.line, s.line, s.lin, 0.6, "same with the linear valve",
              [out] { return flowSteadyLpm(out, true); });
    }
    t.add("flow.steady.50.about100", "OUT 50 % gives about 100 L/min",
          "OUT 50 % donne environ 100 L/min", 100.0, 1.0, "same", [] { return flowSteadyLpm(50, false); });
    t.add("flow.steady.100.range", "100 % about 170 to 190 L/min", "OUT 100 % environ 170 à 190 L/min",
          180.0, 10.0, "same", [] { return flowSteadyLpm(100, false); });
    t.add("flow.linear.30", "flow 149 L/min", "débit 149 L/min", 149.0, 0.6,
          "linear valve, OUT 30: the flow", [] { return flowSteadyLpm(30, true); });
    t.add("flow.eqp.30", "the steady flow is 52 L/min at 30 % and 100 L/min at 50 %",
          "le débit stable est de 52 L/min à 30 % et de 100 L/min à 50 %", 52.0, 0.6,
          "equal percentage valve, OUT 30", [] { return flowSteadyLpm(30, false); });
    t.add("flow.eqp.50", "the steady flow is 52 L/min at 30 % and 100 L/min at 50 %",
          "le débit stable est de 52 L/min à 30 % et de 100 L/min à 50 %", 100.0, 0.6,
          "equal percentage valve, OUT 50", [] { return flowSteadyLpm(50, false); });
    t.add("flow.timeConstant", "A step's time constant is about 1 to 2 s",
          "Une constante de temps d'échelon est d'environ 1 à 2 s", 1.5, 0.5,
          "OUT 50 -> 60: time from the step to 63.2 % of the flow change", [] { return flowT632S(); });
    const char *noiseEn = "a uniform random value of ±1 % of the range (a new value every 0.05 s)";
    const char *noiseFr =
        "valeur aléatoire uniforme de ±1 % de l'étendue (une nouvelle valeur toutes les 0.05 s)";
    t.add("flow.noise.amplitude", noiseEn, noiseFr, 1.0, 0.05,
          "damping 0, 60 s every 10 ms: (max - min) / 2 of PV", [] { return flowNoise().amplitude; });
    t.add("flow.noise.period", noiseEn, noiseFr, 0.05, 0.003, "same: duration / number of changes of PV",
          [] { return flowNoise().periodS; });

    // ---- step test ----
    t.add("flow.step.K", "K about 1.4 %/%", "K d'environ 1.4 %/%", 1.36, 0.1,
          "OUT 50 -> 60, Smith, noise 0", [] { return flowSmith().K; });
    t.add("flow.step.Klpm", "(2.7 L/min for each % of OUT)", "(2.7 L/min pour chaque % de OUT)", 2.7,
          0.2, "K in % of 200 L/min times 2", [] { return flowSmith().K * kFlowCase.scale; });
    t.add("flow.step.L", "L about 0.5 s", "L d'environ 0.5 s", 0.48, 0.15, "same",
          [] { return flowSmith().L; });
    t.add("flow.step.T", "T about 0.7 s", "T d'environ 0.7 s", 0.66, 0.15, "same",
          [] { return flowSmith().T; });

    struct TuneRow
    {
        const char *key;
        mb::TuningRule rule;
        const char *line;
        double kp, ti;
    };
    const TuneRow rows[] = {
        {"imc", mb::TuningRule::ImcLambda, "| IMC / lambda, λ = Auto (= L) | PI | 0.50 | 0.66 s |", 0.50, 0.66},
        {"zn", mb::TuningRule::ZieglerNichols, "| Ziegler-Nichols | PI | 0.91 | 1.6 s |", 0.91, 1.6},
        {"cc", mb::TuningRule::CohenCoon, "| Cohen-Coon | PI | 0.97 | 0.7 s |", 0.97, 0.7}};
    for (const TuneRow &r : rows) {
        const mb::TuningRule rule = r.rule;
        const QByteArray kpId = QByteArray("flow.tuning.") + r.key + ".kp";
        const QByteArray tiId = QByteArray("flow.tuning.") + r.key + ".ti";
        t.add(kpId.constData(), r.line, r.line, r.kp, 0.08, "Smith model of the OUT 50 -> 60 step, PI row",
              [rule] { return flowTuned(rule).kp; });
        t.add(tiId.constData(), r.line, r.line, r.ti, 0.15, "same", [rule] { return flowTuned(rule).ti; });
    }
    t.add("flow.closed.imc.overshoot", "IMC about 3.7 % and 2.5 s", "IMC 3.7 % et 2.5 s", 3.7, 1.5,
          "closed on the simulator, SP +10 % of the range: overshoot in % of the step",
          [] { return flowTuned(mb::TuningRule::ImcLambda).perf.overshootPct; });
    t.add("flow.closed.imc.settle", "IMC about 3.7 % and 2.5 s", "IMC 3.7 % et 2.5 s", 2.5, 0.5,
          "same: settling time, band 2 %", [] { return flowTuned(mb::TuningRule::ImcLambda).perf.settleS; });
    t.add("flow.closed.zn.overshoot", "Ziegler-Nichols no overshoot and 7.1 s",
          "Ziegler-Nichols pas de dépassement et 7.1 s", 1.0, 0.0, "same, Ziegler-Nichols PI",
          [] { return flowTuned(mb::TuningRule::ZieglerNichols).perf.overshootPct; }, Cmp::AtMost);
    t.add("flow.closed.zn.settle", "Ziegler-Nichols no overshoot and 7.1 s",
          "Ziegler-Nichols pas de dépassement et 7.1 s", 7.1, 0.8, "same: settling time, band 2 %",
          [] { return flowTuned(mb::TuningRule::ZieglerNichols).perf.settleS; });
    t.add("flow.closed.cc.overshoot", "Cohen-Coon about 44 %", "Cohen-Coon environ 44 %", 44.0, 8.0,
          "same, Cohen-Coon PI", [] { return flowTuned(mb::TuningRule::CohenCoon).perf.overshootPct; });

    // ---- sticky valve ----
    const char *stickyEn = "PV cycles around SP by about 2.2 % of the range";
    const char *stickyFr = "PV oscille autour de SP d'environ 2.2 % de l'étendue";
    t.add("flow.sticky.pp", stickyEn, stickyFr, 2.2, 0.4,
          "sticky-valve example, Ti 1 s: peak to peak of PV over 300 s after 120 s",
          [] { return sticky(1.0).peakToPeak(); });
    t.add("flow.sticky.ppLpm", "(about 4.5 L/min peak to peak)", "(environ 4.5 L/min de crête à crête)",
          4.5, 0.8, "same, times 2 (range 200 L/min)", [] { return sticky(1.0).peakToPeak() * 2.0; });
    t.add("flow.sticky.period", "with a period of about 28 s", "avec une période d'environ 28 s", 28.0,
          3.0, "same: mean time between upward crossings of SP", [] { return sticky(1.0).periodS; });
    t.add("flow.sticky.period52", "the period grows to about 52 s", "la période passe à environ 52 s",
          52.0, 6.0, "same with Ti 2 s", [] { return sticky(2.0).periodS; });
    t.add("flow.sticky.off", "PV settles on SP", "PV se stabilise sur SP", 0.3, 0.0,
          "stiction 0: |mean PV - SP| over 60 s after 200 s", [] { return stickyOffNoCycle(); },
          Cmp::AtMost);
}

void addTempRows(Rows &t)
{
    struct Line
    {
        int out;
        const char *line;
        double lin;
        double eqp;
    };
    const Line lines[] = {{30, "| 30 % | 39.8 °C | 20.4 °C |", 39.8, 20.4},
                          {50, "| 50 % | 56.4 °C | 26.7 °C |", 56.4, 26.7},
                          {70, "| 70 % | 72.9 °C | 40.6 °C |", 72.9, 40.6},
                          {100, "| 100 % | 97.8 °C | 97.8 °C |", 97.8, 97.8}};
    for (const Line &l : lines) {
        const int out = l.out;
        const QByteArray a = "temp.steady." + QByteArray::number(out) + ".linear";
        const QByteArray b = "temp.steady." + QByteArray::number(out) + ".eqp";
        t.add(a.constData(), l.line, l.line, l.lin, 0.06,
              "20 L/min, inlet 15, steam 3 bar, noise 0: the simulation started at the steady "
              "state of OUT and run 300 s (mean of 20 s)",
              [out] { return tempSteadyC(out, 20.0, true); });
        t.add(b.constData(), l.line, l.line, l.eqp, 0.06, "same with the equal percentage valve",
              [out] { return tempSteadyC(out, 20.0, false); });
    }
    t.add("temp.full.heats", "heats 20 L/min by 82.8 K", "chauffe 20 L/min de 82.8 K", 82.8, 0.1,
          "OUT 100 %, 20 L/min: steady temperature - 15", [] { return tempSteadyC(100, 20.0, true) - 15.0; });

    struct Flow
    {
        int out;
        const char *en;
        const char *fr;
        double v10, v20, v40;
        bool boil10;
    };
    const Flow flows[] = {
        {30, "| 30 % | 64.7 °C | 39.8 °C | 27.4 °C |", "| 30 % | 64.7 °C | 39.8 °C | 27.4 °C |", 64.7, 39.8, 27.4, false},
        {50, "| 50 % | 97.8 °C | 56.4 °C | 35.7 °C |", "| 50 % | 97.8 °C | 56.4 °C | 35.7 °C |", 97.8, 56.4, 35.7, false},
        {70, "| 70 % | boiling | 72.9 °C | 44.0 °C |", "| 70 % | ébullition | 72.9 °C | 44.0 °C |", 100.0, 72.9, 44.0, true},
        {100, "| 100 % | boiling | 97.8 °C | 56.4 °C |", "| 100 % | ébullition | 97.8 °C | 56.4 °C |", 100.0, 97.8, 56.4, true}};
    for (const Flow &f : flows) {
        const int out = f.out;
        const QByteArray a = "temp.flow." + QByteArray::number(out) + ".f10";
        const QByteArray b = "temp.flow." + QByteArray::number(out) + ".f20";
        const QByteArray c = "temp.flow." + QByteArray::number(out) + ".f40";
        t.add(a.constData(), f.en, f.fr, f.v10, f.boil10 ? 0.01 : 0.06,
              f.boil10 ? "10 L/min, linear valve: the PV is held at 100 deg C (boiling)"
                       : "10 L/min, linear valve, noise 0",
              [out] { return tempSteadyC(out, 10.0, true); });
        t.add(b.constData(), f.en, f.fr, f.v20, 0.06, "20 L/min, linear valve, noise 0",
              [out] { return tempSteadyC(out, 20.0, true); });
        t.add(c.constData(), f.en, f.fr, f.v40, 0.06, "40 L/min, linear valve, noise 0",
              [out] { return tempSteadyC(out, 40.0, true); });
    }
    t.add("temp.steam.flow", "At 3 bar and full opening: 189 kg/h", "À 3 bar et pleine ouverture : 189 kg/h",
          189.0, 0.6, "OUT 100 %, 3 bar: the steam flow of the process data",
          [] { return tempSteamAtFullOpening("steamFlowKgH"); });
    t.add("temp.steam.heat", "At 3 bar and full opening: 115.5 kW",
          "À 3 bar et pleine ouverture : 115.5 kW", 115.5, 0.3, "same: the steam heat",
          [] { return tempSteamAtFullOpening("steamHeatKw"); });
    t.add("temp.pipe.20", "15 s at 20 L/min, 30 s at 10 L/min", "15 s à 20 L/min, 30 s à 10 L/min",
          15.0, 0.2, "coil lag, thermowell lag, stroke, noise 0: OUT 50 -> 60, first movement of PV",
          [] { return tempLags(20.0, 50.0, 60.0).firstMoveS; });
    t.add("temp.pipe.10", "15 s at 20 L/min, 30 s at 10 L/min", "15 s à 20 L/min, 30 s à 10 L/min",
          30.0, 0.2, "same at 10 L/min, OUT 30 -> 40", [] { return tempLags(10.0, 30.0, 40.0).firstMoveS; });
    t.add("temp.tank.tau", "2 minutes at 20 L/min", "2 minutes à 20 L/min", 120.0, 3.0,
          "same as the first row: time from the first movement to 63.2 % of the change",
          [] {
              const TempLags l = tempLags(20.0, 50.0, 60.0);
              return l.t632S - l.firstMoveS;
          });
    const char *tnEn = "Noise of ±0.05 % (a new value every 0.1 s, before the lag)";
    const char *tnFr = "Bruit de ±0.05 % (une nouvelle valeur toutes les 0.1 s, avant le retard)";
    t.add("temp.noise.amplitude", tnEn, tnFr, 0.05, 0.005,
          "thermowell lag 0, 60 s every 10 ms: (max - min) / 2 of PV", [] { return tempNoise().amplitude; });
    t.add("temp.noise.period", tnEn, tnFr, 0.1, 0.005, "same: duration / number of changes of PV",
          [] { return tempNoise().periodS; });
    t.add("temp.settleTime", "a step settles in about 10 minutes of process time",
          "se stabilise en une dizaine de minutes de temps procédé", 600.0, 60.0,
          "OUT 50 -> 60, 20 L/min, noise 0: time until PV stays within 1 % of the change",
          [] { return tempSettleS(); });

    // ---- step response ----
    const char *sEn = "K 0.83 %/%, L 52 s and T 127 s";
    const char *sFr = "K 0.83 %/%, L 52 s et T 127 s";
    t.add("temp.step.K", sEn, sFr, 0.83, 0.05, "OUT 50 -> 60, 20 L/min, Smith", [] { return tempSmith().K; });
    t.add("temp.step.L", sEn, sFr, 52.0, 6.0, "same", [] { return tempSmith().L; });
    t.add("temp.step.T", sEn, sFr, 127.0, 10.0, "same", [] { return tempSmith().T; });
    const char *lEn = "gives K 1.60 %/%, L 72 s and T 227 s";
    const char *lFr = "donne K 1.60 %/%, L 72 s et T 227 s";
    t.add("temp.low.K", lEn, lFr, 1.60, 0.08, "OUT 30 -> 40, 10 L/min, Smith", [] { return tempLowSmith().K; });
    t.add("temp.low.L", lEn, lFr, 72.0, 8.0, "same", [] { return tempLowSmith().L; });
    t.add("temp.low.T", lEn, lFr, 227.0, 20.0, "same", [] { return tempLowSmith().T; });
    const char *sameEn = "At 20 L/min the same step gave K 0.83 %/%, L 52 s and T 127 s";
    const char *sameFr = "À 20 L/min, le même échelon donnait K 0.83 %/%, L 52 s et T 127 s";
    t.add("temp.low.sameStepK", sameEn, sameFr, 0.83, 0.05, "OUT 30 -> 40, 20 L/min, Smith: K",
          [] { return tempNormalSmith3040().K; });
    t.add("temp.low.sameStepL", sameEn, sameFr, 52.0, 6.0, "same: L", [] { return tempNormalSmith3040().L; });
    t.add("temp.low.sameStepT", sameEn, sameFr, 127.0, 10.0, "same: T", [] { return tempNormalSmith3040().T; });

    // ---- tuning and closed loop ----
    struct Rule
    {
        const char *key;
        mb::TuningRule rule;
        const char *tuneEn;
        const char *tuneFr;
        double kp, ti;
        const char *closedEn;
        const char *closedFr;
        double overshoot, settle;
    };
    const Rule rules[] = {
        {"imc", mb::TuningRule::ImcLambda, "Kp 1.49, Ti 127 s", "Kp 1.49, Ti 127 s", 1.49, 127.0,
         "IMC 5 % overshoot and 348 s to settle", "IMC 5 % de dépassement et 348 s", 5.0, 348.0},
        {"zn", mb::TuningRule::ZieglerNichols, "Ziegler-Nichols, Kp 2.67, Ti 173 s",
         "Ziegler-Nichols, Kp 2.67, Ti 173 s", 2.67, 173.0, "Ziegler-Nichols 17 % and 403 s",
         "Ziegler-Nichols 17 % et 403 s", 17.0, 403.0},
        {"cc", mb::TuningRule::CohenCoon, "Cohen-Coon, Kp 2.78, Ti 94 s", "Cohen-Coon, Kp 2.78, Ti 94 s",
         2.78, 94.0, "Cohen-Coon 45 % and 664 s", "Cohen-Coon 45 % et 664 s", 45.0, 664.0}};
    for (const Rule &r : rules) {
        const mb::TuningRule rule = r.rule;
        const QByteArray k = QByteArray("temp.tuning.") + r.key;
        const QByteArray ids[4] = {k + ".kp", k + ".ti", k + ".overshoot", k + ".settle"};
        t.add(ids[0].constData(), r.tuneEn, r.tuneFr, r.kp, 0.15, "Smith model of the OUT 50 -> 60 step, PI row",
              [rule] { return tempTuned(rule).kp; });
        t.add(ids[1].constData(), r.tuneEn, r.tuneFr, r.ti, 10.0, "same", [rule] { return tempTuned(rule).ti; });
        t.add(ids[2].constData(), r.closedEn, r.closedFr, r.overshoot, std::max(3.0, 0.12 * r.overshoot),
              "closed on the simulator, SP + 10 deg C: overshoot in % of the step",
              [rule] { return tempTuned(rule).perf.overshootPct; });
        t.add(ids[3].constData(), r.closedEn, r.closedFr, r.settle, 0.1 * r.settle,
              "same: settling time (process time), band 2 %", [rule] { return tempTuned(rule).perf.settleS; });
    }
    t.add("temp.low.overshootLarger", "The overshoot is larger than the 5 % measured at 20 L/min.",
          "Le dépassement est plus grand que les 5 % mesurés à 20 L/min.", 0.5, 0.0,
          "Kp 1.49, Ti 128, SP +10 deg C: overshoot at 10 L/min (from OUT 30) minus at 20 L/min (from OUT 50)",
          [] { return tempFixedTuning(10.0, 30.0).overshootPct - tempFixedTuning(20.0, 50.0).overshootPct; },
          Cmp::AtLeast);
}

const std::vector<Row> &guideRows()
{
    static const std::vector<Row> rows = [] {
        Rows t;
        addLevelRows(t);
        addIntegratingRows(t);
        addRelayRows(t);
        addFlowRows(t);
        addTempRows(t);
        return t.rows();
    }();
    return rows;
}

} // namespace

class TstGuidenumbers : public QObject
{
    Q_OBJECT

private slots:
    void tableIsSane();
    void quotedInEnglish_data() { rowData(); }
    void quotedInEnglish();
    void quotedInFrench_data() { rowData(); }
    void quotedInFrench();
    void measured_data() { rowData(); }
    void measured();

private:
    static void rowData()
    {
        QTest::addColumn<int>("row");
        const std::vector<Row> &rows = guideRows();
        for (std::size_t i = 0; i < rows.size(); ++i) {
            QTest::newRow(qPrintable(rows[i].id)) << int(i);
        }
    }
};

void TstGuidenumbers::tableIsSane()
{
    const std::vector<Row> &rows = guideRows();
    QVERIFY(rows.size() > 100);
    QSet<QString> ids;
    for (const Row &r : rows) {
        QVERIFY2(!ids.contains(r.id), qPrintable("duplicate id " + r.id));
        ids.insert(r.id);
        QVERIFY2(!r.en.isEmpty() && !r.fr.isEmpty(), qPrintable("empty quote in " + r.id));
        QVERIFY2(r.en == normalized(r.en) && r.fr == normalized(r.fr),
                 qPrintable("quote not normalised in " + r.id));
        QVERIFY2(r.measure != nullptr, qPrintable("no measurement for " + r.id));
    }
    QVERIFY2(!readGuide(QStringLiteral("LOOP_SIMULATOR.md")).isEmpty(), "English guide not readable");
    QVERIFY2(!readGuide(QStringLiteral("fr/SIMULATEUR_DE_BOUCLE.md")).isEmpty(),
             "French guide not readable");
}

void TstGuidenumbers::quotedInEnglish()
{
    QFETCH(int, row);
    static const QString guide = readGuide(QStringLiteral("LOOP_SIMULATOR.md"));
    const Row &r = guideRows()[std::size_t(row)];
    QVERIFY2(guide.contains(r.en),
             qPrintable(QStringLiteral("%1: the English guide no longer contains: %2 (update the "
                                       "table and measure again)").arg(r.id, r.en)));
}

void TstGuidenumbers::quotedInFrench()
{
    QFETCH(int, row);
    static const QString guide = readGuide(QStringLiteral("fr/SIMULATEUR_DE_BOUCLE.md"));
    const Row &r = guideRows()[std::size_t(row)];
    QVERIFY2(guide.contains(r.fr),
             qPrintable(QStringLiteral("%1: the French guide no longer contains: %2 (update the "
                                       "table and measure again)").arg(r.id, r.fr)));
}

void TstGuidenumbers::measured()
{
    QFETCH(int, row);
    const Row &r = guideRows()[std::size_t(row)];
    const double v = r.measure();
    const char *op = r.cmp == Cmp::Near ? "+/-" : (r.cmp == Cmp::AtLeast ? ">=" : "<=");
    qInfo("%-34s measured %10.4f   guide %s %.4g %s  [%s]", qPrintable(r.id), v, op, r.expected,
          r.cmp == Cmp::Near ? qPrintable(QString::number(r.tol)) : "", r.how);
    const QString msg = QStringLiteral("%1: measured %2, the guide says %3 (%4 %5). Measurement: %6. "
                                       "Quoted: %7")
                            .arg(r.id)
                            .arg(v)
                            .arg(r.expected)
                            .arg(QString::fromLatin1(op))
                            .arg(r.tol)
                            .arg(QString::fromLatin1(r.how), r.en);
    QVERIFY2(std::isfinite(v), qPrintable(msg));
    switch (r.cmp) {
    case Cmp::Near:
        QVERIFY2(std::abs(v - r.expected) <= r.tol, qPrintable(msg));
        break;
    case Cmp::AtLeast:
        QVERIFY2(v >= r.expected, qPrintable(msg));
        break;
    case Cmp::AtMost:
        QVERIFY2(v <= r.expected, qPrintable(msg));
        break;
    }
}

QTEST_GUILESS_MAIN(TstGuidenumbers)
#include "tst_guidenumbers.moc"
