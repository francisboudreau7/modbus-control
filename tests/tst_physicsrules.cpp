// Physics rules for the three loops of the Loop Simulator (random settings and command
// sequences, seeded) and the level loop 101 compared with v1.4.1.
//
// Every random test prints its seed (mbtest::testSeed); replay a failure with MC_TEST_SEED=<n>.
// MC_TEST_LONG=1 runs more trials and the full setting ranges where the short run restricts them.

#include "LevelGoldenDriver.h"
#include "TestSupport.h"

#include "ControlLoop.h"
#include "FlowProcess.h"
#include "LevelProcess.h"
#include "ProcessModel.h"
#include "TemperatureProcess.h"

#include <QFile>
#include <QPair>
#include <QtTest>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <vector>

using namespace mbloop;
using mbtest::TestRandom;

namespace {

// Reports a broken rule at the call site and leaves the helper (which returns bool). `ctx` is a
// QString in scope that names the trial.
#define RULE(cond, msg)                                                                           \
    do {                                                                                          \
        if (!(cond)) {                                                                            \
            QTest::qFail(qPrintable(QStringLiteral("%1: %2").arg(ctx, QString(msg))), __FILE__,   \
                         __LINE__);                                                               \
            return false;                                                                         \
        }                                                                                         \
    } while (0)

constexpr double kDt = 0.010; // all three processes step by 10 ms

// One process flavour to test: a kind plus the choice setting that selects the flavour.
struct Variant
{
    const char *name;
    ProcessKind kind;
    const char *fixedKey; // choice setting pinned by the variant
    double fixedValue;
};

const Variant kVariants[] = {
    {"level, hand valve outlet", ProcessKind::Level, "outletMode", 0.0},
    {"level, pumped outlet", ProcessKind::Level, "outletMode", 1.0},
    {"flow, linear valve", ProcessKind::Flow, "valveCharacteristic", 0.0},
    {"flow, equal percentage valve", ProcessKind::Flow, "valveCharacteristic", 1.0},
    {"temperature, linear valve", ProcessKind::Temperature, "valveCharacteristic", 0.0},
    {"temperature, equal percentage valve", ProcessKind::Temperature, "valveCharacteristic", 1.0},
};
constexpr int kVariantCount = static_cast<int>(sizeof kVariants / sizeof kVariants[0]);

bool isPumpedLevel(const Variant &v) { return v.kind == ProcessKind::Level && v.fixedValue == 1.0; }

QString noiseKey(ProcessKind k)
{
    switch (k) {
    case ProcessKind::Level: return QStringLiteral("ltNoisePct");
    case ProcessKind::Flow: return QStringLiteral("ftNoisePct");
    case ProcessKind::Temperature: return QStringLiteral("ttNoisePct");
    }
    return {};
}

QString strokeKey(ProcessKind k)
{
    return k == ProcessKind::Level ? QStringLiteral("fcvStrokeS") : QStringLiteral("strokeS");
}

double endStop(TestRandom &rng) { return rng.chance(0.5) ? 0.0 : 100.0; }

double randomValue(const ParamSpec &spec, TestRandom &rng)
{
    if (!spec.choices.isEmpty())
        return rng.intIn(0, static_cast<int>(spec.choices.size()) - 1);
    const double r = rng.uniform(0.0, 1.0);
    if (r < 0.12)
        return spec.min;
    if (r < 0.24)
        return spec.max;
    return rng.uniform(spec.min, spec.max);
}

// New loop of the variant, default settings, reset at OUT 50 % (Manual).
std::unique_ptr<ControlLoop> makeLoop(const Variant &v, quint32 seed)
{
    auto loop = std::make_unique<ControlLoop>(createProcess(v.kind, seed));
    loop->process().setParam(QString::fromLatin1(v.fixedKey), v.fixedValue);
    loop->reset(50.0);
    return loop;
}

// Random value for every setting except the variant's choice, then a reset at a random OUT so the
// state starts at the steady state of the new settings.
void randomizeSettings(ControlLoop &loop, TestRandom &rng, const Variant &v, bool noise = true,
                       bool stiction = true)
{
    ProcessModel &p = loop.process();
    for (const ParamSpec &spec : p.paramSpecs()) {
        if (spec.key == QLatin1String(v.fixedKey))
            continue;
        double value = randomValue(spec, rng);
        if (!noise && spec.key == noiseKey(v.kind))
            value = 0.0;
        if (spec.key == QLatin1String("stictionPct") && (!stiction || rng.chance(0.5)))
            value = 0.0;
        p.setParam(spec.key, value);
    }
    loop.reset(rng.chance(0.2) ? endStop(rng) : rng.uniform(0.0, 100.0));
}

// Copies every setting, the PID and the relay settings (not the state).
void copySettings(const ControlLoop &from, ControlLoop &to)
{
    for (const ParamSpec &spec : from.process().paramSpecs())
        to.process().setParam(spec.key, from.process().param(spec.key));
    to.setPid(from.pid());
    to.setRelay(from.relay());
}

bool sameTrace(const std::vector<double> &a, const std::vector<double> &b, const QString &ctx)
{
    RULE(a.size() == b.size(), QStringLiteral("trace length %1 vs %2").arg(a.size()).arg(b.size()));
    for (std::size_t i = 0; i < a.size(); ++i)
        RULE(std::memcmp(&a[i], &b[i], sizeof(double)) == 0,
             QStringLiteral("trace differs at sample %1 (%2 vs %3)")
                 .arg(i).arg(a[i], 0, 'g', 17).arg(b[i], 0, 'g', 17));
    return true;
}

// Checks every process-data value (allocates; call it every so often, not every step).
bool checkStateValues(const ProcessModel &p, const QString &ctx)
{
    const QList<StateValue> values = p.stateValues();
    RULE(!values.isEmpty(), "no state values");
    QStringList keys;
    for (const StateValue &sv : values) {
        RULE(!sv.key.isEmpty() && !keys.contains(sv.key), QStringLiteral("key '%1' empty or twice").arg(sv.key));
        keys << sv.key;
        RULE(std::isfinite(sv.value), QStringLiteral("%1 = %2").arg(sv.key).arg(sv.value));
        if (sv.key.endsWith(QLatin1String("TempC")))
            RULE(sv.value >= 0.0 && sv.value <= 100.0, QStringLiteral("%1 = %2").arg(sv.key).arg(sv.value));
        else // every other value (levels, flows, pressures, heat, steam, delays, stem) is >= 0
            RULE(sv.value >= 0.0, QStringLiteral("%1 = %2").arg(sv.key).arg(sv.value));
    }
    return true;
}

// Per-step rules for one loop; feed it every step through steps().
class Checker
{
public:
    explicit Checker(const Variant &v) : m_v(v) {}

    // The loop jumped (reset, scenario load): do not compare the next step with the previous one.
    void invalidate() { m_prevValid = false; }
    std::vector<double> *trace = nullptr; ///< when set, receives a few values per step

    // Records settings that bound later values (lowest inlet temperature, highest possible flow).
    void observe(const ControlLoop &loop)
    {
        if (auto *t = dynamic_cast<const TemperatureProcess *>(&loop.process()))
            m_lowTempC = std::min(m_lowTempC, t->params().inletTempC);
        if (auto *f = dynamic_cast<const FlowProcess *>(&loop.process()))
            m_maxFlowLpm = std::max(m_maxFlowLpm, FlowProcess::steadyFlowLpm(f->params(), 100.0));
    }

    // `n` steps of 10 ms, checking after each.
    bool steps(ControlLoop &loop, int n, const QString &ctx)
    {
        for (int i = 0; i < n; ++i) {
            loop.advance(kDt);
            observe(loop);
            if (!check(loop, ctx))
                return false;
            if (++m_count % 100 == 0 && !checkStateValues(loop.process(), ctx))
                return false;
        }
        return true;
    }

    bool check(ControlLoop &loop, const QString &ctx)
    {
        ProcessModel &p = loop.process();
        const double pv = p.measurementPct(0);
        const double stem = p.stemPct(0);
        const double cmd = p.command(0);
        const double out = loop.outPct();
        const double sp = loop.spPct();
        RULE(std::isfinite(pv) && std::isfinite(stem) && std::isfinite(cmd) && std::isfinite(out)
                 && std::isfinite(sp) && std::isfinite(p.timeS()),
             QStringLiteral("not finite: pv %1 stem %2 cmd %3 out %4 sp %5").arg(pv).arg(stem).arg(cmd).arg(out).arg(sp));
        RULE(pv >= 0.0 && pv <= 100.0, QStringLiteral("PV %1 outside 0..100").arg(pv));
        RULE(stem >= 0.0 && stem <= 100.0, QStringLiteral("stem %1 outside 0..100").arg(stem));
        RULE(out >= 0.0 && out <= 100.0, QStringLiteral("OUT %1 outside 0..100").arg(out));
        RULE(sp >= 0.0 && sp <= 100.0, QStringLiteral("SP %1 outside 0..100").arg(sp));
        RULE(cmd == out, QStringLiteral("actuator command %1 differs from OUT %2").arg(cmd).arg(out));

        const double t = p.timeS();
        const bool consecutive = m_prevValid && std::abs(t - m_prevTime - kDt) < 1e-9;
        double primary = 0.0;

        // Typed access to the process (a dynamic_cast per kind, once per step).
        auto *lv = dynamic_cast<LevelProcess *>(&p);
        auto *fl = dynamic_cast<FlowProcess *>(&p);
        auto *tp = dynamic_cast<TemperatureProcess *>(&p);
        const double stroke = lv ? lv->params().fcvStrokeS : fl ? fl->params().strokeS : tp->params().strokeS;
        const bool sticky = fl && fl->params().stictionPct > 0.0;

        // Stem: never faster than the stroke rate; without stiction it never overshoots the command.
        if (consecutive && stroke > 0.0)
            RULE(std::abs(stem - m_prevStem) <= 100.0 / stroke * kDt * (1.0 + 1e-9) + 1e-12,
                 QStringLiteral("stem moved %1 in one step, stroke %2 s").arg(stem - m_prevStem).arg(stroke));
        if (consecutive && !sticky) {
            const double toCmd = cmd - m_prevStem;
            const double moved = stem - m_prevStem;
            RULE(moved * toCmd >= -1e-12 && std::abs(moved) <= std::abs(toCmd) + 1e-9,
                 QStringLiteral("stem %1 -> %2 with command %3").arg(m_prevStem).arg(stem).arg(cmd));
        }

        if (lv) {
            const LoopState s = lv->physicalState();
            RULE(std::isfinite(s.levelM) && std::isfinite(s.qFcv) && std::isfinite(s.qIn) && std::isfinite(s.qHv)
                     && std::isfinite(s.qOverflow) && std::isfinite(s.pumpPressureBar),
                 "level state not finite");
            RULE(s.levelM >= 0.0 && s.levelM <= loop101::kOverflowLevelM, QStringLiteral("level %1 m").arg(s.levelM));
            RULE(s.qFcv >= 0.0 && s.qIn >= 0.0 && s.qHv >= 0.0 && s.qOverflow >= 0.0,
                 QStringLiteral("negative flow: fcv %1 in %2 out %3 overflow %4").arg(s.qFcv).arg(s.qIn).arg(s.qHv).arg(s.qOverflow));
            RULE(s.qFcv <= loop101::kFcvMaxFlowM3s * (1.0 + 1e-12), "FCV flow above its maximum");
            RULE(s.pumpPressureBar >= 0.0 && s.pumpPressureBar <= loop101::kPumpMaxPressureBar * (1.0 + 1e-12),
                 "pump pressure");
            RULE(s.overflowing == (s.qOverflow > 0.0), "overflow flag");
            if (s.overflowing)
                RULE(s.levelM == loop101::kOverflowLevelM, "overflowing below the overflow pipe");
            RULE(std::abs(s.pvPct - pv) < 1e-12, "PV differs from the process state");
            // Mass balance of the step (not when the level was clamped at 0).
            if (consecutive && s.levelM > 0.0) {
                const double lhs = loop101::kTankAreaM2 * (s.levelM - m_prevLevelM) / kDt;
                const double rhs = s.qIn - s.qHv - s.qOverflow;
                RULE(std::abs(lhs - rhs) < 1e-9, QStringLiteral("level mass balance: %1 vs %2").arg(lhs).arg(rhs));
            }
            m_prevLevelM = s.levelM;
            primary = s.levelM;
        } else if (fl) {
            const FlowState &s = fl->state();
            RULE(std::isfinite(s.flowLpm) && std::isfinite(s.steadyFlowLpm) && std::isfinite(s.pumpPressureBar)
                     && std::isfinite(s.valveDpBar),
                 "flow state not finite");
            RULE(s.flowLpm >= 0.0 && s.steadyFlowLpm >= 0.0, QStringLiteral("negative flow %1 / %2").arg(s.flowLpm).arg(s.steadyFlowLpm));
            RULE(s.flowLpm <= m_maxFlowLpm + 1e-9, QStringLiteral("flow %1 above any steady flow %2").arg(s.flowLpm).arg(m_maxFlowLpm));
            RULE(s.pumpPressureBar >= 0.0 && s.pumpPressureBar <= 3.0 + 1e-12, "pump pressure");
            RULE(s.valveDpBar >= 0.0 && s.valveDpBar <= s.pumpPressureBar + 1e-12, "valve pressure drop");
            RULE(std::abs(s.stemPct - stem) < 1e-12 && std::abs(s.commandPct - cmd) < 1e-12, "state differs from accessors");
            if (consecutive) {
                // The flow follows q* through the exact first-order lag.
                const double expect = m_prevFlow + (s.steadyFlowLpm - m_prevFlow) * (1.0 - std::exp(-kDt / loop201::kFluidTauS));
                RULE(std::abs(s.flowLpm - expect) < 1e-9 * (1.0 + std::abs(expect)),
                     QStringLiteral("flow lag: %1 vs %2").arg(s.flowLpm).arg(expect));
            }
            m_prevFlow = s.flowLpm;
            primary = s.flowLpm;
        } else if (tp) {
            const TemperatureState &s = tp->state();
            const TemperatureParams &prm = tp->params();
            RULE(std::isfinite(s.tankTempC) && std::isfinite(s.sensorTempC) && std::isfinite(s.steamFlowKgH)
                     && std::isfinite(s.steamHeatKw) && std::isfinite(s.coilHeatKw) && std::isfinite(s.pipeDelayS),
                 "temperature state not finite");
            // Between the lowest inlet temperature ever applied and boiling (the model clamps the
            // tank at 100 degC and flags it as boiling; it never cools below the inlet).
            RULE(s.tankTempC >= m_lowTempC - 1e-9 && s.tankTempC <= loop301::kBoilingC,
                 QStringLiteral("tank %1 degC outside %2..100").arg(s.tankTempC).arg(m_lowTempC));
            RULE(s.sensorTempC >= m_lowTempC - 1e-9 && s.sensorTempC <= loop301::kBoilingC, "sensor temperature");
            RULE(!s.boiling || s.tankTempC == loop301::kBoilingC, "boiling flag without 100 degC");
            RULE(s.steamFlowKgH >= 0.0 && s.steamHeatKw >= 0.0 && s.coilHeatKw >= 0.0, "negative steam or heat");
            RULE(s.steamHeatKw <= 240.0 && s.coilHeatKw <= 240.0, "heat above the maximum (6 bar, valve open)");
            RULE(s.pipeDelayS >= 7.5 - 1e-9 && s.pipeDelayS <= 60.0 + 1e-9, QStringLiteral("pipe delay %1").arg(s.pipeDelayS));
            RULE(std::abs(s.pvPct - pv) < 1e-12, "PV differs from the process state");
            if (consecutive && s.tankTempC > 0.0 && s.tankTempC < loop301::kBoilingC && !s.boiling) {
                // Energy balance of the explicit Euler step: V c dT = (F c (Ti - T) + Qc) dt.
                const double flowKgS = prm.throughFlowLpm / 60.0;
                const double expect = m_prevTank + (flowKgS * (prm.inletTempC - m_prevTank)
                                                    + s.coilHeatKw * 1000.0 / loop301::kWaterCpJkgK)
                                                       / loop301::kTankVolumeL * kDt;
                RULE(std::abs(s.tankTempC - expect) < 1e-9, QStringLiteral("energy balance: %1 vs %2").arg(s.tankTempC).arg(expect));
            }
            m_prevTank = s.tankTempC;
            primary = s.tankTempC;
        }

        if (trace) {
            trace->push_back(pv);
            trace->push_back(stem);
            trace->push_back(out);
            trace->push_back(t);
            trace->push_back(primary);
        }
        m_prevValid = true;
        m_prevTime = t;
        m_prevStem = stem;
        return true;
    }

private:
    Variant m_v;
    bool m_prevValid = false;
    double m_prevTime = 0.0;
    double m_prevStem = 0.0;
    double m_prevLevelM = 0.0;
    double m_prevFlow = 0.0;
    double m_prevTank = 0.0;
    double m_lowTempC = 1000.0;
    double m_maxFlowLpm = 0.0;
    long long m_count = 0;
};

struct ScriptOptions
{
    int actions = 20;
    bool allowNoise = true;     ///< setParam may raise the transmitter noise
    bool allowReset = true;
    bool reasonablePid = false; ///< PID within a sensible tuning (else any value in the ranges)
    bool startAuto = false;     ///< enter Auto with a sensible PI first
};

// Random command sequence: OUT / SP steps (also out of range), ramps, end-stop commands, mode
// changes (Auto, Relay, Manual), PID and relay settings, setParam changes of any setting (the
// disturbances among them), stem loads and resets, each followed by a random hold time, checking
// every step.
bool runScript(ControlLoop &loop, TestRandom &rng, const Variant &v, Checker &ck, const ScriptOptions &opt,
               const QString &ctx)
{
    ProcessModel &p = loop.process();
    const QList<ParamSpec> specs = p.paramSpecs();
    const auto setPid = [&]() {
        PidSettings pid;
        if (opt.reasonablePid) {
            pid.kp = rng.uniform(0.05, 3.0);
            pid.tiS = rng.uniform(3.0, 300.0);
            pid.tdS = rng.chance(0.3) ? rng.uniform(0.0, 10.0) : 0.0;
        } else {
            pid.kp = rng.chance(0.1) ? (rng.chance(0.5) ? 0.0 : 100.0) : rng.uniform(0.0, 100.0);
            pid.tiS = rng.chance(0.15) ? 0.0 : rng.uniform(0.0, 3600.0);
            pid.tdS = rng.chance(0.4) ? 0.0 : rng.uniform(0.0, 600.0);
        }
        pid.reverse = rng.chance(0.85);
        loop.setPid(pid);
    };
    if (opt.startAuto) {
        setPid();
        loop.setSp(rng.uniform(0.0, 100.0));
        loop.setAuto(true);
        ck.observe(loop);
    }
    for (int a = 0; a < opt.actions; ++a) {
        switch (rng.intIn(0, 11)) {
        case 0:
        case 1:
            loop.setOut(rng.chance(0.3) ? endStop(rng) : rng.uniform(-5.0, 105.0));
            break;
        case 2:
            loop.setSp(rng.uniform(-5.0, 105.0));
            break;
        case 3:
            loop.setAuto(opt.startAuto ? rng.chance(0.85) : rng.chance(0.6));
            break;
        case 4:
            if (!opt.startAuto)
                loop.setRelayOn(rng.chance(0.4));
            break;
        case 5:
            setPid();
            break;
        case 6: {
            RelaySettings r;
            r.dPct = rng.uniform(0.0, 50.0);
            r.hPct = rng.uniform(0.0, 10.0);
            loop.setRelay(r);
            break;
        }
        case 7:
        case 8: {
            const ParamSpec &spec = specs[static_cast<std::size_t>(rng.intIn(0, static_cast<int>(specs.size()) - 1))];
            if (spec.key == QLatin1String(v.fixedKey))
                break;
            double value = randomValue(spec, rng);
            if (!opt.allowNoise && spec.key == noiseKey(v.kind))
                value = 0.0;
            p.setParam(spec.key, value);
            break;
        }
        case 9: {
            // Ramp of OUT (Manual) or SP (Auto, Relay) in 10 slices of 0.5 s.
            const bool rampSp = loop.isAuto() || loop.isRelay();
            const double from = rampSp ? loop.spPct() : loop.outPct();
            const double to = rng.uniform(0.0, 100.0);
            for (int i = 1; i <= 10; ++i) {
                const double x = from + (to - from) * i / 10.0;
                if (rampSp)
                    loop.setSp(x);
                else
                    loop.setOut(x);
                if (!ck.steps(loop, 50, ctx))
                    return false;
            }
            break;
        }
        case 10:
            p.setStemPct(0, rng.uniform(-5.0, 105.0));
            ck.invalidate();
            break;
        default:
            if (opt.allowReset) {
                loop.reset(rng.uniform(0.0, 100.0));
                ck.invalidate();
            }
            break;
        }
        ck.observe(loop);
        const int n = rng.chance(0.5) ? rng.intIn(1, 100) : rng.intIn(100, 3000);
        if (!ck.steps(loop, n, ctx))
            return false;
    }
    return true;
}

// PV and every process-data value (stem, flows, temperatures, heat ...) of the loop.
std::vector<double> snapshot(const ControlLoop &loop)
{
    std::vector<double> v{loop.pvPct(), loop.stemPct()};
    for (const StateValue &sv : loop.process().stateValues())
        v.push_back(sv.value);
    return v;
}

// Advances in chunks of 10 s until neither the PV nor any process-data value moves by 1e-8 per chunk
// (after minS), at most maxS. Looking at all values, not the PV alone, keeps a plateau of the PV
// (boiling clamp, dead time) from passing for a steady state. True when settled.
bool settle(ControlLoop &loop, double minS, double maxS)
{
    double elapsed = 0.0;
    std::vector<double> last = snapshot(loop);
    int quiet = 0;
    while (elapsed < maxS) {
        loop.advance(10.0);
        elapsed += 10.0;
        const std::vector<double> now = snapshot(loop);
        bool still = elapsed >= minS && now.size() == last.size();
        for (std::size_t i = 0; still && i < now.size(); ++i)
            still = std::abs(now[i] - last[i]) < 1e-8;
        quiet = still ? quiet + 1 : 0;
        last = now;
        if (quiet >= 3)
            return true;
    }
    return false;
}

void toManual(ControlLoop &loop)
{
    if (loop.isRelay())
        loop.setRelayOn(false);
    if (loop.isAuto())
        loop.setAuto(false);
}

} // namespace

class TstPhysicsRules : public QObject
{
    Q_OBJECT
private slots:
    void levelLoopMatchesVersion141();
    void settingsRangesAndClamping();
    void invariantsUnderRandomCommands();
    void invariantsInAutoAndExtremePid();
    void valveReachesEndStops();
    void stictionDeadBand();
    void steadyStateIgnoresHistory();
    void steadyStateMonotoneInOut();
    void higherOutNeverLowersTheProcess();
    void deterministicAndResetEqualsFresh();
    void smallAdvanceCallsEqualOneBigCall();
};

void TstPhysicsRules::levelLoopMatchesVersion141()
{
    // tests/data/level101-golden-1.4.1.csv was written by LevelGoldenDriver.h built against the
    // v1.4.1 sources; the level loop must give the same trajectories today.
    QFile file(QStringLiteral(MC_TEST_DATA_DIR "/level101-golden-1.4.1.csv"));
    QVERIFY2(file.open(QIODevice::ReadOnly), qPrintable(file.fileName()));
    const QList<QByteArray> golden = file.readAll().split('\n');
    const QList<QByteArray> now = mbtest::levelGoldenCsv().split('\n');
    QCOMPARE(now.size(), golden.size());
    QCOMPARE(now.value(0), golden.value(0));
    for (qsizetype i = 1; i < golden.size(); ++i) {
        const QList<QByteArray> g = golden[i].trimmed().split(',');
        const QList<QByteArray> n = now[i].trimmed().split(',');
        QCOMPARE(n.size(), g.size());
        for (qsizetype c = 0; c < g.size(); ++c) {
            const double gv = g[c].toDouble();
            const double nv = n[c].toDouble();
            const double tol = 1e-9 * std::max(1.0, std::abs(gv));
            QVERIFY2(std::abs(gv - nv) <= tol,
                     qPrintable(QStringLiteral("row %1 column %2: 1.4.1 %3, now %4")
                                    .arg(i).arg(QString::fromLatin1(golden[0].split(',').value(c)))
                                    .arg(QString::fromLatin1(g[c]), QString::fromLatin1(n[c]))));
        }
    }
}

// Every ParamSpec is consistent with param() / setParam(); settings clamp to their range, a choice
// rounds to an index, unknown keys are refused; the transmitter and actuator lists are as documented.
void TstPhysicsRules::settingsRangesAndClamping()
{
    const quint64 base = mbtest::testSeed(0x5E771A6, "settingsRangesAndClamping");
    for (int vi = 0; vi < kVariantCount; ++vi) {
        const Variant &v = kVariants[vi];
        TestRandom rng(base + static_cast<quint64>(vi));
        auto process = createProcess(v.kind, 1);
        QCOMPARE(process->kind(), v.kind);
        QCOMPARE(process->measurements().size(), 1);
        QCOMPARE(process->actuators().size(), 1);
        QVERIFY(process->measurements()[0].rangeHi > process->measurements()[0].rangeLo);
        QVERIFY(process->stepS() > 0.0);
        QVERIFY2(std::abs(std::round(0.100 / process->stepS()) * process->stepS() - 0.100) < 1e-12,
                 "stepS must divide the regulator period");
        QVERIFY(!process->setParam(QStringLiteral("noSuchSetting"), 1.0));
        QVERIFY(std::isnan(process->param(QStringLiteral("noSuchSetting"))));
        QStringList keys;
        for (const ParamSpec &spec : process->paramSpecs()) {
            QVERIFY2(!keys.contains(spec.key), qPrintable(spec.key));
            keys << spec.key;
            QVERIFY(spec.min <= spec.defaultValue && spec.defaultValue <= spec.max);
            QVERIFY(spec.max > spec.min);
            QVERIFY2(process->param(spec.key) == spec.defaultValue, qPrintable(spec.key + " default"));
            if (!spec.choices.isEmpty()) {
                QCOMPARE(spec.min, 0.0);
                QCOMPARE(spec.max, static_cast<double>(spec.choices.size() - 1));
            }
            const int draws = mbtest::scaled(20, 200);
            for (int i = 0; i < draws; ++i) {
                const double value = randomValue(spec, rng);
                QVERIFY(process->setParam(spec.key, value));
                const double got = process->param(spec.key);
                QVERIFY2(std::abs(got - value) < 1e-12, qPrintable(spec.key));
                QVERIFY(got >= spec.min && got <= spec.max);
            }
            // Out of range, infinite and NaN values never leave the range.
            for (const double bad : {-1e9, 1e9, spec.min - 1.0, spec.max + 1.0,
                                     std::numeric_limits<double>::infinity(),
                                     -std::numeric_limits<double>::infinity(),
                                     std::numeric_limits<double>::quiet_NaN()}) {
                QVERIFY(process->setParam(spec.key, bad));
                const double got = process->param(spec.key);
                QVERIFY2(std::isfinite(got) && got >= spec.min && got <= spec.max,
                         qPrintable(QStringLiteral("%1 after %2: %3").arg(spec.key).arg(bad).arg(got)));
                if (!spec.choices.isEmpty())
                    QCOMPARE(got, std::round(got));
            }
            if (!spec.choices.isEmpty()) {
                process->setParam(spec.key, 0.4);
                QCOMPARE(process->param(spec.key), 0.0);
                process->setParam(spec.key, 0.6);
                QCOMPARE(process->param(spec.key), 1.0);
            }
        }
        // Commands clamp too, also NaN.
        for (const double bad : {-50.0, 150.0, std::numeric_limits<double>::quiet_NaN()}) {
            process->setCommand(0, bad);
            const double c = process->command(0);
            QVERIFY2(std::isfinite(c) && c >= 0.0 && c <= 100.0, qPrintable(QString::number(bad)));
            process->setStemPct(0, bad);
            const double s = process->stemPct(0);
            QVERIFY2(std::isfinite(s) && s >= 0.0 && s <= 100.0, qPrintable(QString::number(bad)));
        }
        process->reset(std::numeric_limits<double>::quiet_NaN());
        QVERIFY(std::isfinite(process->measurementPct(0)));
    }
}

// Random settings and random command sequences: every value finite and inside its bounds at every
// step, the step-by-step balances (level mass, tank energy, flow lag) and the stem rate limit hold.
void TstPhysicsRules::invariantsUnderRandomCommands()
{
    const quint64 base = mbtest::testSeed(0x1A7A41, "invariantsUnderRandomCommands");
    const int trials = mbtest::scaled(8, 80);
    for (int vi = 0; vi < kVariantCount; ++vi) {
        const Variant &v = kVariants[vi];
        for (int t = 0; t < trials; ++t) {
            TestRandom rng(base + static_cast<quint64>(vi * 100000 + t));
            const QString ctx = QStringLiteral("%1, trial %2, seed %3").arg(QString::fromLatin1(v.name)).arg(t).arg(rng.seed());
            auto loop = makeLoop(v, static_cast<quint32>(rng.intIn(1, 1 << 30)));
            randomizeSettings(*loop, rng, v);
            Checker ck(v);
            ck.observe(*loop);
            QVERIFY(ck.check(*loop, ctx));
            ScriptOptions opt;
            opt.actions = 25;
            if (!runScript(*loop, rng, v, ck, opt, ctx))
                return;
        }
    }
}

// Auto and Relay with random settings: no NaN, OUT / PV / stem stay in 0..100 for a sensible PID
// and also for any PID value in the ranges (kp up to 100, Td up to 600 s, Ti 0), where there is no
// stability requirement.
void TstPhysicsRules::invariantsInAutoAndExtremePid()
{
    const quint64 base = mbtest::testSeed(0xA070, "invariantsInAutoAndExtremePid");
    const int trials = mbtest::scaled(5, 60);
    for (int vi = 0; vi < kVariantCount; ++vi) {
        const Variant &v = kVariants[vi];
        for (int t = 0; t < trials; ++t) {
            for (const bool sensible : {true, false}) {
                TestRandom rng(base + static_cast<quint64>(vi * 100000 + t * 2 + (sensible ? 1 : 0)));
                const QString ctx = QStringLiteral("%1, %2 PID, trial %3, seed %4")
                                        .arg(QString::fromLatin1(v.name), QString::fromLatin1(sensible ? "sensible" : "any"),
                                             QString::number(t), QString::number(rng.seed()));
                auto loop = makeLoop(v, static_cast<quint32>(rng.intIn(1, 1 << 30)));
                randomizeSettings(*loop, rng, v);
                Checker ck(v);
                ck.observe(*loop);
                ScriptOptions opt;
                opt.actions = 20;
                opt.startAuto = true;
                opt.reasonablePid = sensible;
                if (!runScript(*loop, rng, v, ck, opt, ctx))
                    return;
            }
        }
    }
}

// A command of 0 / 100 % held for the stroke time brings the stem exactly to 0 / 100 %, whatever
// the stroke time (0 = instant), the starting position, the stiction and the characteristic.
void TstPhysicsRules::valveReachesEndStops()
{
    const quint64 base = mbtest::testSeed(0xE4D5, "valveReachesEndStops");
    const int trials = mbtest::scaled(6, 150);
    for (int vi = 0; vi < kVariantCount; ++vi) {
        const Variant &v = kVariants[vi];
        for (int t = 0; t < trials; ++t) {
            TestRandom rng(base + static_cast<quint64>(vi * 100000 + t));
            const QString ctx = QStringLiteral("%1, trial %2, seed %3").arg(QString::fromLatin1(v.name)).arg(t).arg(rng.seed());
            auto loop = makeLoop(v, 7);
            randomizeSettings(*loop, rng, v);
            ProcessModel &p = loop->process();
            double strokeMax = 0.0;
            for (const ParamSpec &s : p.paramSpecs())
                if (s.key == strokeKey(v.kind))
                    strokeMax = s.max;
            QVERIFY(strokeMax > 0.0);
            const double picks[] = {0.0, strokeMax, rng.uniform(0.0, strokeMax), rng.uniform(0.0, 3.0)};
            p.setParam(strokeKey(v.kind), rng.pick(picks));
            const double stroke = p.param(strokeKey(v.kind));
            const double stiction = v.kind == ProcessKind::Flow ? p.param(QStringLiteral("stictionPct")) : 0.0;
            Checker ck(v);
            ck.observe(*loop);
            const int hold = static_cast<int>(std::ceil((stroke + 1.0) / kDt));

            // Wander a little (also with the stem loaded to a random place), then command the end stops.
            for (int leg = 0; leg < 4; ++leg) {
                if (rng.chance(0.5)) {
                    p.setStemPct(0, rng.uniform(0.0, 100.0));
                    ck.invalidate();
                }
                loop->setOut(rng.uniform(0.0, 100.0));
                if (!ck.steps(*loop, rng.intIn(1, 500), ctx))
                    return;
                const double end = endStop(rng);
                loop->setOut(end);
                if (!ck.steps(*loop, hold, ctx))
                    return;
                QVERIFY2(p.stemPct(0) == end,
                         qPrintable(QStringLiteral("%1: stem %2 after OUT %3 held %4 s (stroke %5 s, stiction %6 %%)")
                                        .arg(ctx).arg(p.stemPct(0), 0, 'g', 17).arg(end).arg(stroke + 1.0).arg(stroke).arg(stiction)));
                // Held: it stays.
                if (!ck.steps(*loop, 100, ctx))
                    return;
                QCOMPARE(p.stemPct(0), end);
            }
            // The two stops back to back, from one to the other.
            loop->setOut(100.0);
            QVERIFY(ck.steps(*loop, hold, ctx));
            QCOMPARE(p.stemPct(0), 100.0);
            loop->setOut(0.0);
            QVERIFY(ck.steps(*loop, hold, ctx));
            QCOMPARE(p.stemPct(0), 0.0);
        }
    }
}

// Stiction of the flow valve (documented in FlowProcess.h): a command within the dead band of the
// stem does not move it; a command beyond it makes the stem slip to the command minus b / 2 on the
// side it came from and stick there.
void TstPhysicsRules::stictionDeadBand()
{
    const quint64 base = mbtest::testSeed(0x571C, "stictionDeadBand");
    const int trials = mbtest::scaled(40, 400);
    for (int t = 0; t < trials; ++t) {
        TestRandom rng(base + static_cast<quint64>(t));
        const QString ctx = QStringLiteral("trial %1, seed %2").arg(t).arg(rng.seed());
        const Variant &v = kVariants[rng.chance(0.5) ? 2 : 3];
        auto loop = makeLoop(v, 3);
        ProcessModel &p = loop->process();
        const double b = rng.uniform(0.2, 5.0);
        p.setParam(QStringLiteral("stictionPct"), b);
        p.setParam(QStringLiteral("strokeS"), rng.uniform(0.0, 10.0));
        p.setParam(QStringLiteral("ftNoisePct"), 0.0);
        const double s0 = rng.uniform(15.0, 85.0);
        loop->reset(s0);
        Checker ck(v);
        ck.observe(*loop);

        // Inside the dead band: nothing moves.
        loop->setOut(s0 + rng.uniform(-0.99, 0.99) * b);
        QVERIFY(ck.steps(*loop, 1500, ctx));
        QVERIFY2(p.stemPct(0) == s0, qPrintable(QStringLiteral("%1: stem moved to %2 from %3 (b %4)").arg(ctx).arg(p.stemPct(0)).arg(s0).arg(b)));

        // Beyond it: slips to the command minus b / 2 (toward the move) and sticks.
        const double dir = rng.chance(0.5) ? 1.0 : -1.0;
        const double cmd = s0 + dir * rng.uniform(1.05, 3.0) * b;
        if (cmd <= 0.0 || cmd >= 100.0)
            continue;
        loop->setOut(cmd);
        QVERIFY(ck.steps(*loop, 2500, ctx));
        const double expect = cmd - dir * 0.5 * b;
        QVERIFY2(std::abs(p.stemPct(0) - expect) < 1e-6,
                 qPrintable(QStringLiteral("%1: stem %2, expected %3 (cmd %4, b %5)").arg(ctx).arg(p.stemPct(0)).arg(expect).arg(cmd).arg(b)));
    }
}

// Steady state depends on the settings and OUT only: two different histories (random commands, mode
// changes and settings changes) that end with the same settings (noise 0, stiction 0) and the same
// OUT settle to the same PV, and that PV is steadyPvPct (as far as the model has a single steady
// state).
//
// By design the short run keeps the settle time reasonable: HV-102 is 0 or at least 10 % (slower
// drains have time constants of many minutes) and the through-flow of the temperature loop at least
// 12 L/min; MC_TEST_LONG=1 uses the full ranges. With the outlet closed and no inflow (HV-102 shut
// and FCV-101 shut or pump stopped) the level simply stays where it is, so there is no steady
// level to compare (steadyPvPct says 0) and the case is not drawn.
void TstPhysicsRules::steadyStateIgnoresHistory()
{
    const quint64 base = mbtest::testSeed(0x57EAD7, "steadyStateIgnoresHistory");
    const int trials = mbtest::scaled(3, 40);
    for (int vi = 0; vi < kVariantCount; ++vi) {
        const Variant &v = kVariants[vi];
        if (isPumpedLevel(v))
            continue; // integrating process: no steady state
        for (int t = 0; t < trials; ++t) {
            TestRandom rng(base + static_cast<quint64>(vi * 100000 + t));
            const QString ctx = QStringLiteral("%1, trial %2, seed %3").arg(QString::fromLatin1(v.name)).arg(t).arg(rng.seed());

            // Target settings.
            auto probe = makeLoop(v, 1);
            QList<QPair<QString, double>> settings;
            for (const ParamSpec &spec : probe->process().paramSpecs()) {
                if (spec.key == QLatin1String(v.fixedKey))
                    continue;
                double value = randomValue(spec, rng);
                if (spec.key == noiseKey(v.kind) || spec.key == QLatin1String("stictionPct"))
                    value = 0.0;
                if (!mbtest::longMode()) {
                    if (spec.key == QLatin1String("hvOpeningPct"))
                        value = rng.chance(0.1) ? 0.0 : std::max(value, 10.0);
                    if (spec.key == QLatin1String("throughFlowLpm"))
                        value = std::max(value, 12.0);
                }
                settings.append({spec.key, value});
            }
            double outPct = rng.chance(0.15) ? endStop(rng) : rng.uniform(0.0, 100.0);
            if (v.kind == ProcessKind::Level) {
                double hv = 1.0;
                for (const auto &kv : settings)
                    if (kv.first == QLatin1String("hvOpeningPct"))
                        hv = kv.second;
                if (hv == 0.0) {
                    outPct = std::max(outPct, 5.0);
                    for (auto &kv : settings)
                        if (kv.first == QLatin1String("pumpSpeedPct"))
                            kv.second = std::max(kv.second, 10.0);
                }
            }

            double settledPv[2] = {0.0, 0.0};
            for (int h = 0; h < 2; ++h) {
                auto loop = makeLoop(v, static_cast<quint32>(100 + h));
                randomizeSettings(*loop, rng, v);
                Checker ck(v);
                ck.observe(*loop);
                ScriptOptions opt;
                opt.actions = 8;
                if (!runScript(*loop, rng, v, ck, opt, ctx))
                    return;
                for (const auto &kv : settings)
                    loop->process().setParam(kv.first, kv.second);
                toManual(*loop);
                loop->setOut(outPct);
                // The PV stays flat for the stroke time and the transport delay (dead time; the pipe of the
                // temperature loop, at most 60 s), so wait for those before looking for a standstill.
                const double dead = v.kind == ProcessKind::Temperature ? 60.0 : loop->process().param(QStringLiteral("deadTimeS"));
                const double minS = loop->process().param(strokeKey(v.kind)) + dead + 1.0;
                const double maxS = mbtest::longMode() ? 30000.0 : 8000.0; // 5 L/min: time constant 8 min plus the lags
                QVERIFY2(settle(*loop, minS, maxS), qPrintable(ctx + ": did not settle in " + QString::number(maxS) + " s"));
                settledPv[h] = loop->pvPct();
                const double steady = loop->process().steadyPvPct(outPct);
                QVERIFY2(!std::isnan(steady), qPrintable(ctx + ": steadyPvPct is NaN"));
                // Level: a closed outlet fills the tank to the overflow pipe (steadyPvPct says infinity,
                // or a level above the pipe): the PV settles at the pipe.
                const double expect = std::min(steady, v.kind == ProcessKind::Level ? 100.0 * loop101::kOverflowLevelM : 100.0);
                QVERIFY2(std::abs(settledPv[h] - expect) < 1e-3,
                         qPrintable(QStringLiteral("%1: history %2 settled at PV %3, steadyPvPct says %4 (OUT %5)")
                                        .arg(ctx).arg(h).arg(settledPv[h], 0, 'g', 12).arg(expect, 0, 'g', 12).arg(outPct)));
            }
            QVERIFY2(std::abs(settledPv[0] - settledPv[1]) < 1e-3,
                     qPrintable(QStringLiteral("%1: histories settle at %2 and %3").arg(ctx).arg(settledPv[0]).arg(settledPv[1])));
        }
    }
}

// More OUT never gives less flow (flow loop), less temperature (temperature loop) or a lower level
// (level loop, hand valve) at steady state, for fixed settings; steadyPvPct is also inside the
// physical bounds (above the inlet temperature, at most boiling; NaN with the pumped outlet).
void TstPhysicsRules::steadyStateMonotoneInOut()
{
    const quint64 base = mbtest::testSeed(0x30A0, "steadyStateMonotoneInOut");
    const int trials = mbtest::scaled(30, 600);
    for (int vi = 0; vi < kVariantCount; ++vi) {
        const Variant &v = kVariants[vi];
        for (int t = 0; t < trials; ++t) {
            TestRandom rng(base + static_cast<quint64>(vi * 100000 + t));
            const QString ctx = QStringLiteral("%1, trial %2, seed %3").arg(QString::fromLatin1(v.name)).arg(t).arg(rng.seed());
            auto loop = makeLoop(v, 1);
            randomizeSettings(*loop, rng, v);
            ProcessModel &p = loop->process();
            if (isPumpedLevel(v)) {
                QVERIFY2(std::isnan(p.steadyPvPct(rng.uniform(0.0, 100.0))), qPrintable(ctx));
                continue;
            }
            double prev = -1.0;
            for (int i = 0; i <= 50; ++i) {
                const double out = i == 50 ? 100.0 : i * 2.0;
                const double s = p.steadyPvPct(out);
                QVERIFY2(!std::isnan(s) && s >= 0.0, qPrintable(QStringLiteral("%1: steadyPvPct(%2) = %3").arg(ctx).arg(out).arg(s)));
                QVERIFY2(s >= prev - 1e-9, qPrintable(QStringLiteral("%1: steadyPvPct falls from %2 to %3 at OUT %4").arg(ctx).arg(prev).arg(s).arg(out)));
                if (v.kind == ProcessKind::Temperature) {
                    QVERIFY2(s >= p.param(QStringLiteral("inletTempC")) - 1e-9 && s <= 100.0 + 1e-9, qPrintable(QStringLiteral("%1: %2").arg(ctx).arg(s)));
                } else if (v.kind == ProcessKind::Flow) {
                    QVERIFY2(s <= 100.0, qPrintable(QStringLiteral("%1: %2 %% of range").arg(ctx).arg(s)));
                }
                prev = s;
            }
            if (v.kind == ProcessKind::Flow) {
                QCOMPARE(p.steadyPvPct(0.0), 0.0); // tight shut-off, whatever the characteristic
                const FlowParams fp = static_cast<FlowProcess &>(p).params();
                QVERIFY(std::abs(p.steadyPvPct(37.0) - 100.0 * FlowProcess::steadyFlowLpm(fp, 37.0) / loop201::kFtRangeLpm) < 1e-9);
            }
        }
    }
}

// Dynamic monotonicity: two identical processes (same seed, noise included) fed the same random
// settings changes but with pointwise higher OUT in one never show a lower PV, stem or primary
// state (flow, tank temperature, level) at any step. Without stiction (sticky valves are not
// monotone by design). The level uses a 1e-4 % tolerance: with the tank nearly empty the explicit
// Euler drain overshoots to 0 (clamped), which is not monotone within ~2e-5 %.
void TstPhysicsRules::higherOutNeverLowersTheProcess()
{
    const quint64 base = mbtest::testSeed(0xD0A1, "higherOutNeverLowersTheProcess");
    const int trials = mbtest::scaled(6, 100);
    for (int vi = 0; vi < kVariantCount; ++vi) {
        const Variant &v = kVariants[vi];
        for (int t = 0; t < trials; ++t) {
            TestRandom rng(base + static_cast<quint64>(vi * 100000 + t));
            const QString ctx = QStringLiteral("%1, trial %2, seed %3").arg(QString::fromLatin1(v.name)).arg(t).arg(rng.seed());
            const quint32 seed = static_cast<quint32>(rng.intIn(1, 1 << 30));
            auto lo = makeLoop(v, seed);
            auto hi = makeLoop(v, seed);
            randomizeSettings(*lo, rng, v, true, false);
            copySettings(*lo, *hi);
            const double out0 = rng.uniform(0.0, 100.0);
            lo->reset(out0);
            hi->reset(out0);
            const QList<ParamSpec> specs = lo->process().paramSpecs();
            const double pvTol = v.kind == ProcessKind::Level ? 1e-4 : 1e-9;
            for (int seg = 0; seg < 12; ++seg) {
                const double b = rng.chance(0.2) ? endStop(rng) : rng.uniform(0.0, 100.0);
                lo->setOut(b);
                hi->setOut(b + (rng.chance(0.2) ? 0.0 : rng.uniform(0.0, 100.0)));
                if (rng.chance(0.5)) {
                    const ParamSpec &spec = specs[static_cast<std::size_t>(rng.intIn(0, static_cast<int>(specs.size()) - 1))];
                    if (spec.key != QLatin1String(v.fixedKey) && spec.key != QLatin1String("stictionPct")) {
                        const double value = randomValue(spec, rng);
                        lo->process().setParam(spec.key, value);
                        hi->process().setParam(spec.key, value);
                    }
                }
                const int n = rng.intIn(50, 2500);
                for (int i = 0; i < n; ++i) {
                    lo->advance(kDt);
                    hi->advance(kDt);
                    if (!(hi->pvPct() >= lo->pvPct() - pvTol && hi->stemPct() >= lo->stemPct() - 1e-12))
                        QFAIL(qPrintable(QStringLiteral("%1: segment %2 step %3: PV %4 / stem %5 with OUT %6 below PV %7 / stem %8 with OUT %9")
                                             .arg(ctx).arg(seg).arg(i).arg(hi->pvPct()).arg(hi->stemPct()).arg(hi->outPct())
                                             .arg(lo->pvPct()).arg(lo->stemPct()).arg(lo->outPct())));
                }
                if (v.kind == ProcessKind::Level) {
                    QVERIFY2(static_cast<LevelProcess &>(hi->process()).physicalState().levelM
                                 >= static_cast<LevelProcess &>(lo->process()).physicalState().levelM - 1e-6,
                             qPrintable(ctx + ": level order"));
                } else if (v.kind == ProcessKind::Flow) {
                    QVERIFY2(static_cast<FlowProcess &>(hi->process()).state().flowLpm
                                 >= static_cast<FlowProcess &>(lo->process()).state().flowLpm - 1e-9,
                             qPrintable(ctx + ": flow order"));
                } else {
                    QVERIFY2(static_cast<TemperatureProcess &>(hi->process()).state().tankTempC
                                 >= static_cast<TemperatureProcess &>(lo->process()).state().tankTempC - 1e-9,
                             qPrintable(ctx + ": temperature order"));
                }
            }
        }
    }
}

// Same seed and same commands give a bit-identical trajectory; reset() gives the trajectory of a
// freshly created process with the same seed and settings (noise 0: reset does not restart the
// noise generator, so with noise on a reset process draws different noise than a new one; the rest
// of the state must be fully cleared).
void TstPhysicsRules::deterministicAndResetEqualsFresh()
{
    const quint64 base = mbtest::testSeed(0xDE7E4, "deterministicAndResetEqualsFresh");
    const int trials = mbtest::scaled(3, 60);
    for (int vi = 0; vi < kVariantCount; ++vi) {
        const Variant &v = kVariants[vi];
        for (int t = 0; t < trials; ++t) {
            const quint64 trialSeed = base + static_cast<quint64>(vi * 100000 + t);
            const QString ctx = QStringLiteral("%1, trial %2, seed %3").arg(QString::fromLatin1(v.name)).arg(t).arg(trialSeed);
            const quint32 seed = static_cast<quint32>(trialSeed * 2654435761u);

            // Determinism (noise on).
            std::vector<double> trace[2];
            for (int run = 0; run < 2; ++run) {
                TestRandom rng(trialSeed);
                auto loop = makeLoop(v, seed);
                randomizeSettings(*loop, rng, v);
                Checker ck(v);
                ck.trace = &trace[run];
                ck.observe(*loop);
                ScriptOptions opt;
                opt.actions = 15;
                if (!runScript(*loop, rng, v, ck, opt, ctx))
                    return;
            }
            QVERIFY(!trace[0].empty());
            if (!sameTrace(trace[0], trace[1], ctx + " (determinism)"))
                return;

            // Reset equals fresh (noise 0).
            std::vector<double> after[2];
            TestRandom rng(trialSeed ^ 0x5555);
            auto used = makeLoop(v, seed);
            randomizeSettings(*used, rng, v, true);
            Checker warm(v);
            warm.observe(*used);
            ScriptOptions opt;
            opt.actions = 12;
            if (!runScript(*used, rng, v, warm, opt, ctx))
                return;
            used->process().setParam(noiseKey(v.kind), 0.0);
            const double out = rng.uniform(0.0, 100.0);
            toManual(*used);
            used->reset(out);

            auto fresh = makeLoop(v, seed);
            copySettings(*used, *fresh);
            fresh->reset(out);
            QCOMPARE(fresh->outPct(), used->outPct());
            QCOMPARE(fresh->spPct(), used->spPct());
            QCOMPARE(fresh->pvPct(), used->pvPct());
            QCOMPARE(fresh->process().timeS(), 0.0);
            QCOMPARE(used->process().timeS(), 0.0);

            const quint64 scriptSeed = rng.engine()();
            ScriptOptions opt2;
            opt2.actions = 15;
            opt2.allowNoise = false;
            ControlLoop *loops[2] = {used.get(), fresh.get()};
            for (int run = 0; run < 2; ++run) {
                TestRandom r2(scriptSeed);
                Checker ck(v);
                ck.trace = &after[run];
                ck.observe(*loops[run]);
                if (!runScript(*loops[run], r2, v, ck, opt2, ctx))
                    return;
            }
            QVERIFY(!after[0].empty());
            if (!sameTrace(after[0], after[1], ctx + " (reset vs fresh)"))
                return;
        }
    }
}

// advance() with many small calls equals one big call (the carry below one step), in Auto too.
void TstPhysicsRules::smallAdvanceCallsEqualOneBigCall()
{
    const quint64 base = mbtest::testSeed(0xADFA, "smallAdvanceCallsEqualOneBigCall");
    const int trials = mbtest::scaled(6, 60);
    for (int vi = 0; vi < kVariantCount; ++vi) {
        const Variant &v = kVariants[vi];
        for (int t = 0; t < trials; ++t) {
            const quint64 trialSeed = base + static_cast<quint64>(vi * 100000 + t);
            const QString ctx = QStringLiteral("%1, trial %2, seed %3").arg(QString::fromLatin1(v.name)).arg(t).arg(trialSeed);
            TestRandom rng(trialSeed);
            const quint32 seed = static_cast<quint32>(rng.intIn(1, 1 << 30));
            auto a = makeLoop(v, seed);
            randomizeSettings(*a, rng, v);
            auto b = makeLoop(v, seed);
            copySettings(*a, *b);
            const double out0 = a->outPct();
            a->reset(out0);
            b->reset(out0);
            PidSettings pid;
            pid.kp = rng.uniform(0.1, 3.0);
            pid.tiS = rng.uniform(3.0, 100.0);
            pid.tdS = rng.chance(0.5) ? rng.uniform(0.0, 5.0) : 0.0;
            const double sp = rng.uniform(0.0, 100.0);
            for (ControlLoop *l : {a.get(), b.get()}) {
                l->setPid(pid);
                l->setSp(sp);
                l->setAuto(true);
            }
            const int totalSteps = rng.intIn(100, 6000);
            a->advance(totalSteps * kDt);
            int doneMs = 0;
            const int totalMs = totalSteps * 10;
            while (doneMs < totalMs) {
                const int ms = std::min(totalMs - doneMs, rng.chance(0.3) ? rng.intIn(1, 9) : rng.intIn(1, 2500));
                b->advance(ms / 1000.0);
                doneMs += ms;
            }
            QVERIFY2(a->process().timeS() == b->process().timeS(),
                     qPrintable(QStringLiteral("%1: time %2 vs %3").arg(ctx).arg(a->process().timeS()).arg(b->process().timeS())));
            QVERIFY2(a->pvPct() == b->pvPct() && a->outPct() == b->outPct() && a->stemPct() == b->stemPct(),
                     qPrintable(QStringLiteral("%1: PV %2 vs %3, OUT %4 vs %5").arg(ctx).arg(a->pvPct()).arg(b->pvPct()).arg(a->outPct()).arg(b->outPct())));
        }
    }
}

QTEST_GUILESS_MAIN(TstPhysicsRules)
#include "tst_physicsrules.moc"
