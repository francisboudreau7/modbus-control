#pragma once

// Measurements on the Loop Simulator shared by tst_looptuning, tst_scenario and tst_guidenumbers:
// open-loop step tests (K, L, T), closed-loop runs, and the limit cycle of the sticky valve.
// Header only; pure computation on mbloop::ControlLoop / LoopModel, no wall clock, deterministic.

#include "ClosedLoopAnalysis.h"
#include "ControlLoop.h"
#include "LoopModel.h"
#include "ProcessModel.h"
#include "Recorder.h"
#include "SampleBatch.h"
#include "StepAnalysis.h"
#include "Tag.h"
#include "Tuning.h"

#include <QList>
#include <QMap>
#include <QString>

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <vector>

namespace mbtest {

using namespace mb;

inline constexpr TagId kPv = 1;
inline constexpr TagId kCo = 2;

inline constexpr double kSampleS = 0.2;
inline constexpr double kPreS = 40.0;   ///< settling time before recording
inline constexpr double kStepAtS = 60.0;
inline constexpr double kEndS = 300.0;

inline TagSample good(TagId id, double value)
{
    TagSample s;
    s.tagId = id;
    s.value = value;
    s.quality = Quality::Good;
    return s;
}

inline SampleBatch batch(double t, double pv, double co)
{
    SampleBatch b;
    b.t = t;
    b.samples = {good(kPv, pv), good(kCo, co)};
    return b;
}

struct OpenLoop
{
    Recorder recorder;
    AnalysisSettings settings;
    StepResult result;
};

/// Open-loop step test of the level loop: OUT outFrom -> outTo at t = 60 s (recorded from 40 s,
/// every 0.2 s), analysed between C1 = 60 s - c1BeforeS and the end with `method`.
inline OpenLoop recordOpenLoopStep(const mbloop::LoopParams &params, double outFrom, double outTo,
                                   ModelMethod method, double c1BeforeS = 10.0)
{
    OpenLoop r;
    mbloop::LoopModel m(1);
    m.reset(params, outFrom);
    m.advance(kPreS);
    const int n = int(std::lround((kStepAtS + kEndS - kPreS) / kSampleS));
    const int stepIndex = int(std::lround((kStepAtS - kPreS) / kSampleS));
    for (int i = 0; i <= n; ++i) {
        const double t = kPreS + i * kSampleS;
        double co = outFrom;
        if (i == stepIndex) {
            m.setOut(outTo);
            co = 0.5 * (outFrom + outTo); // the sample on the 50 % level: step time exactly 60 s
        } else if (i > stepIndex) {
            co = outTo;
        }
        r.recorder.append(batch(t, m.state().pvPct, co));
        m.advance(kSampleS);
    }
    r.settings.method = method;
    r.settings.pvTagId = kPv;
    r.settings.deltaCoTagId = kCo;
    r.result = analyzeStep(r.recorder, kPv, kStepAtS - c1BeforeS, kStepAtS + kEndS, r.settings);
    return r;
}

struct ClosedLoop
{
    double overshootPv = 0.0;    ///< peak (PV - SP) after the SP change, % of PV
    double overshootStep = 0.0;  ///< the same in % of the SP step
    double settleS = 0.0;        ///< last time (after the SP change) with |PV - SP| > 0.5
    double outMin = 100.0;
    double outMax = 0.0;
    double swing = 0.0;          ///< max - min of PV over the last 60 s
};

/// Closed loop on a fresh model: Auto at spFrom for 30 s, then SP -> spTo, `duration` seconds.
inline ClosedLoop closedLoop(const mbloop::LoopParams &params, double kp, double ti, double td,
                             double spFrom, double spTo, double duration)
{
    mbloop::LoopModel m(1);
    m.reset(params, spFrom);
    m.setSp(spFrom);
    mbloop::PidSettings pid;
    pid.kp = kp;
    pid.tiS = ti;
    pid.tdS = td;
    pid.reverse = true;
    m.setPid(pid);
    m.setAuto(true);
    m.advance(30.0);

    ClosedLoop c;
    m.setSp(spTo);
    double lo = std::numeric_limits<double>::infinity();
    double hi = -std::numeric_limits<double>::infinity();
    const int n = int(std::lround(duration / 0.1));
    const int lastWindow = int(std::lround((duration - 60.0) / 0.1));
    for (int i = 1; i <= n; ++i) {
        m.advance(0.1);
        const double pv = m.state().pvPct;
        const double t = i * 0.1;
        c.overshootPv = std::max(c.overshootPv, pv - spTo);
        if (std::abs(pv - spTo) > 0.5) {
            c.settleS = t;
        }
        c.outMin = std::min(c.outMin, m.state().outPct);
        c.outMax = std::max(c.outMax, m.state().outPct);
        if (i > lastWindow) {
            lo = std::min(lo, pv);
            hi = std::max(hi, pv);
        }
    }
    c.swing = hi - lo;
    c.overshootStep = c.overshootPv / (spTo - spFrom) * 100.0;
    return c;
}

inline TuningRow rowOf(const QList<TuningRow> &rows, ControllerKind kind)
{
    for (const TuningRow &r : rows) {
        if (r.kind == kind) {
            return r;
        }
    }
    return {};
}

inline ClosedLoop closedLoopRow(const mbloop::LoopParams &p, const TuningRow &row,
                                double duration = 400.0)
{
    return closedLoop(p, row.kp.value_or(0.0), row.ti.value_or(0.0), row.td.value_or(0.0), 50.0,
                      60.0, duration);
}

struct Model
{
    double K = 0.0;
    double L = 0.0;
    double T = 0.0;
};

inline Model modelOf(const mbloop::LoopParams &p, ModelMethod method, double outFrom = 50.0,
                     double outTo = 60.0, double c1BeforeS = 10.0)
{
    const OpenLoop o = recordOpenLoopStep(p, outFrom, outTo, method, c1BeforeS);
    Model m;
    if (o.result.valid && o.result.gain && o.result.deadTime && o.result.timeConstant) {
        m.K = *o.result.gain;
        m.L = *o.result.deadTime;
        m.T = *o.result.timeConstant;
    }
    return m;
}

inline bool near(double a, double b, double tol)
{
    return std::abs(a - b) <= tol;
}

// ---- Flow loop 201 and temperature loop 301 (ControlLoop + process model) ----

struct ProcessCase
{
    mbloop::ProcessKind kind;
    QMap<QString, double> settings; ///< ParamSpec key -> value, applied after createProcess
    double sampleS;                 ///< recording interval
    double stepAtS;                 ///< time of the OUT step
    double endS;                    ///< recording length after the step
    double closedS;                 ///< length of the closed-loop run after the SP step
    double scale;                   ///< engineering units per % of the transmitter range
};

inline const ProcessCase kFlowCase{mbloop::ProcessKind::Flow, {{QStringLiteral("ftNoisePct"), 0.0}},
                                   0.05, 10.0, 60.0, 120.0, 2.0};
inline const ProcessCase kTempCase{mbloop::ProcessKind::Temperature, {}, 0.5, 60.0, 900.0, 1500.0,
                                   1.0};

inline std::unique_ptr<mbloop::ControlLoop> makeLoop(const ProcessCase &c, double out)
{
    auto loop = std::make_unique<mbloop::ControlLoop>(mbloop::createProcess(c.kind, 1));
    for (auto it = c.settings.cbegin(); it != c.settings.cend(); ++it) {
        loop->process().setParam(it.key(), it.value());
    }
    loop->reset(out);
    return loop;
}

inline ProcessCase withSettings(ProcessCase c, const QMap<QString, double> &extra)
{
    for (auto it = extra.cbegin(); it != extra.cend(); ++it) {
        c.settings.insert(it.key(), it.value());
    }
    return c;
}

/// Open-loop OUT step outFrom -> outTo; PV recorded in % of the transmitter range.
inline Model processModelOf(const ProcessCase &c, double outFrom, double outTo, ModelMethod method,
                            const QMap<QString, double> &extra = {})
{
    const ProcessCase pc = withSettings(c, extra);
    auto loop = makeLoop(pc, outFrom);
    Recorder recorder;
    const int n = int(std::lround((pc.stepAtS + pc.endS) / pc.sampleS));
    const int stepIndex = int(std::lround(pc.stepAtS / pc.sampleS));
    for (int i = 0; i <= n; ++i) {
        double co = outFrom;
        if (i == stepIndex) {
            loop->setOut(outTo);
            co = 0.5 * (outFrom + outTo);
        } else if (i > stepIndex) {
            co = outTo;
        }
        recorder.append(batch(i * pc.sampleS, loop->pvPct(), co));
        loop->advance(pc.sampleS);
    }
    AnalysisSettings settings;
    settings.method = method;
    settings.pvTagId = kPv;
    settings.deltaCoTagId = kCo;
    const StepResult r = analyzeStep(recorder, kPv, pc.stepAtS - 5.0, pc.stepAtS + pc.endS, settings);
    Model m;
    if (r.valid && r.gain && r.deadTime && r.timeConstant) {
        m.K = *r.gain;
        m.L = *r.deadTime;
        m.T = *r.timeConstant;
    }
    return m;
}

/// Closed loop at the steady PV of OUT 50 %, then SP + step (% of range).
inline ClosedLoop processClosedLoop(const ProcessCase &c, double kp, double ti, double step)
{
    auto loop = makeLoop(c, 50.0);
    const double spFrom = loop->process().steadyPvPct(50.0);
    const double spTo = spFrom + step;
    loop->setSp(spFrom);
    mbloop::PidSettings pid;
    pid.kp = kp;
    pid.tiS = ti;
    pid.tdS = 0.0;
    pid.reverse = true;
    loop->setPid(pid);
    loop->setAuto(true);
    loop->advance(10.0);

    ClosedLoop r;
    loop->setSp(spTo);
    double lo = std::numeric_limits<double>::infinity();
    double hi = -std::numeric_limits<double>::infinity();
    const int n = int(std::lround(c.closedS / 0.1));
    const int lastWindow = int(std::lround((c.closedS - 0.1 * c.closedS) / 0.1));
    for (int i = 1; i <= n; ++i) {
        loop->advance(0.1);
        const double pv = loop->pvPct();
        r.overshootPv = std::max(r.overshootPv, pv - spTo);
        if (std::abs(pv - spTo) > 0.5) {
            r.settleS = i * 0.1;
        }
        r.outMin = std::min(r.outMin, loop->outPct());
        r.outMax = std::max(r.outMax, loop->outPct());
        if (i > lastWindow) {
            lo = std::min(lo, pv);
            hi = std::max(hi, pv);
        }
    }
    r.swing = hi - lo;
    r.overshootStep = r.overshootPv / step * 100.0;
    return r;
}

// ---- Steady states, step performance, limit cycles ----

/// Mean PV over `seconds` (samples every dt), advancing the loop.
inline double meanPv(mbloop::ControlLoop &loop, double seconds, double dt = 0.1)
{
    const int n = std::max(1, int(std::lround(seconds / dt)));
    double sum = 0.0;
    for (int i = 0; i < n; ++i) {
        loop.advance(dt);
        sum += loop.pvPct();
    }
    return sum / n;
}

/// Sets up a PID in Auto at the loop's present state (SP = the present SP).
inline void setAutoWith(mbloop::ControlLoop &loop, double kp, double ti, double td = 0.0)
{
    mbloop::PidSettings pid;
    pid.kp = kp;
    pid.tiS = ti;
    pid.tdS = td;
    pid.reverse = true;
    loop.setPid(pid);
    loop.setAuto(true);
}

/// The numbers of a setpoint step, as the Closed loop area of the Analysis panel gives them
/// (analyzeClosedLoopSeries on PV sampled every 0.1 s): `settleS` is infinity when not settled.
struct StepPerf
{
    double overshootPct = 0.0; ///< % of the SP step
    double settleS = std::numeric_limits<double>::infinity();
    double peakPv = 0.0;
    double outMin = 100.0;
    double outMax = 0.0;
    double outEnd = 0.0;
    double pvEnd = 0.0;
};

/// SP -> spTo on a loop already in Auto and steady at its present SP; `durationS` of 0.1 s samples,
/// settling band `bandPct` % of the step.
inline StepPerf setpointStepPerf(mbloop::ControlLoop &loop, double spTo, double durationS,
                                 double bandPct = 2.0)
{
    ClosedLoopSeries s;
    const double spFrom = loop.spPct();
    s.t << 0.0;
    s.pv << loop.pvPct();
    s.sp << spFrom;
    s.co << loop.outPct();
    loop.setSp(spTo);
    const int n = int(std::lround(durationS / 0.1));
    StepPerf p;
    p.peakPv = loop.pvPct();
    for (int i = 1; i <= n; ++i) {
        loop.advance(0.1);
        s.t << i * 0.1;
        s.pv << loop.pvPct();
        s.sp << spTo;
        s.co << loop.outPct();
        p.peakPv = std::max(p.peakPv, loop.pvPct());
        p.outMin = std::min(p.outMin, loop.outPct());
        p.outMax = std::max(p.outMax, loop.outPct());
    }
    ClosedLoopSettings settings;
    settings.test = ClosedLoopTest::SetpointStep;
    settings.settlingBandPct = bandPct;
    const ClosedLoopResult r = analyzeClosedLoopSeries(s, 0.0, durationS, settings, 0.0, 100.0);
    p.overshootPct = r.overshootPct.value_or(0.0);
    if (r.settlingTime) {
        p.settleS = *r.settlingTime;
    }
    p.outEnd = loop.outPct();
    p.pvEnd = loop.pvPct();
    return p;
}

/// Peak-to-peak and period of the limit cycle of a loop in Auto: the loop runs `skipS`, then is
/// observed for `durS` in steps of dt; the period is the mean time between upward crossings of SP
/// (crossings closer than 3 s count once).
struct LimitCycle
{
    double lo = 0.0;
    double hi = 0.0;
    double periodS = 0.0;
    int crossings = 0;
    double peakToPeak() const { return hi - lo; }
};

inline LimitCycle limitCycle(mbloop::ControlLoop &loop, double skipS, double durS, double dt = 0.1)
{
    loop.advance(skipS);
    LimitCycle c;
    c.lo = 1e9;
    c.hi = -1e9;
    std::vector<double> ups; // times PV crosses SP upward
    double prev = loop.pvPct() - loop.spPct();
    const int n = int(std::lround(durS / dt));
    for (int i = 0; i < n; ++i) {
        loop.advance(dt);
        const double e = loop.pvPct() - loop.spPct();
        c.lo = std::min(c.lo, loop.pvPct());
        c.hi = std::max(c.hi, loop.pvPct());
        if (prev < 0.0 && e >= 0.0 && (ups.empty() || i * dt - ups.back() > 3.0)) {
            ups.push_back(i * dt);
        }
        prev = e;
    }
    c.crossings = int(ups.size());
    if (ups.size() >= 2) {
        c.periodS = (ups.back() - ups.front()) / static_cast<double>(ups.size() - 1);
    }
    return c;
}

} // namespace mbtest
