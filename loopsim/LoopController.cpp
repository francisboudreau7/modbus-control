#include "LoopController.h"

#include <QTimer>

#include <algorithm>
#include <cmath>

namespace mbloop {

namespace {

constexpr double kMaxTickWallS = 0.5;
constexpr double kSpeeds[] = {1.0, 2.0, 5.0};

double nearestSpeed(double k)
{
    double best = kSpeeds[0];
    for (const double s : kSpeeds) {
        if (std::abs(s - k) < std::abs(best - k)) {
            best = s;
        }
    }
    return best;
}

} // namespace

LoopController::LoopController(quint32 seed, QObject *parent) : QObject(parent), m_model(seed)
{
    m_model.reset(LoopParams{}, 50.0);
    publish();
    m_timer = new QTimer(this);
    m_timer->setInterval(50);
    m_timer->setTimerType(Qt::PreciseTimer);
    connect(m_timer, &QTimer::timeout, this, [this] { tick(); });
    m_clock.start();
    m_timer->start();
}

LoopController::~LoopController()
{
    if (m_timer) {
        m_timer->stop();
    }
    m_server.stop();
}

bool LoopController::startServer(const QString &host, quint16 port, QString *error)
{
    const bool ok = m_server.start(host, port, error);
    if (ok) {
        publish();
    }
    return ok;
}

LoopServer &LoopController::server() { return m_server; }
const LoopModel &LoopController::model() const { return m_model; }

// 1.4.2 contract stubs (the refactor makes m_loop the running loop and model() a view of it).
ControlLoop &LoopController::loop()
{
    if (!m_loop)
        m_loop = std::make_unique<ControlLoop>(createProcess(ProcessKind::Level));
    return *m_loop;
}
const ControlLoop &LoopController::loop() const { return const_cast<LoopController *>(this)->loop(); }
ProcessKind LoopController::process() const { return ProcessKind::Level; }
void LoopController::setProcess(ProcessKind) {}
bool LoopController::setParam(const QString &, double) { return false; }
double LoopController::speedFactor() const { return m_speed; }

void LoopController::setSpeedFactor(double k)
{
    const double s = nearestSpeed(k);
    if (s == m_speed) {
        return;
    }
    m_speed = s;
    emit speedFactorChanged(m_speed);
}

bool LoopController::isPaused() const { return m_paused; }

void LoopController::setPaused(bool paused)
{
    if (paused == m_paused) {
        return;
    }
    m_paused = paused;
    m_lastNs = m_clock.nsecsElapsed(); // no catch-up of the time spent paused
    emit pausedChanged(m_paused);
}

void LoopController::setOut(double pct)
{
    applyClientWrites(); // an earlier client write must not overwrite this one on the next tick
    m_model.setOut(pct);
    publish();
}

void LoopController::setSp(double pct)
{
    applyClientWrites();
    m_model.setSp(pct);
    publish();
}

void LoopController::setPumpSpeed(double pct)
{
    LoopParams p = m_model.params();
    p.pumpSpeedPct = pct;
    m_model.setParams(p);
}

void LoopController::setHvOpening(double pct)
{
    LoopParams p = m_model.params();
    p.hvOpeningPct = pct;
    m_model.setParams(p);
}

void LoopController::setParams(const LoopParams &params) { m_model.setParams(params); }

Scenario LoopController::currentScenario() const
{
    Scenario s;
    s.params = m_model.params();
    s.speedFactor = m_speed;
    const LoopState &st = m_model.state();
    Scenario::State state;
    state.levelPct = 100.0 * st.levelM / loop101::kTankHeightM;
    // In Relay the switched OUT is bias +- d: save the bias, which is what a reload starts from.
    state.outPct = st.relayMode ? st.relayBiasPct : st.outPct;
    state.spPct = st.spPct;
    state.stemPct = st.stemPct;
    s.state = state;
    s.pid = m_model.pid();
    s.autoMode = st.autoMode;
    s.relayMode = st.relayMode;
    s.relay = m_model.relay();
    return s;
}

void LoopController::loadScenario(const Scenario &scenario)
{
    // Entering Auto: close OUT to clients first (see setAuto), then drop what they had recorded.
    if (scenario.autoMode || scenario.relayMode)
        m_server.setOutWritable(false);
    m_server.takeWrites(); // a client write not yet applied must not override the scenario
    applyScenario(m_model, scenario);
    updateOutWritable();
    setSpeedFactor(scenario.speedFactor);
    publish();
    emit stateChanged();
}

void LoopController::resetState()
{
    m_server.takeWrites(); // a client write not yet applied must not override the reset
    double out = 50.0;
    if (m_model.params().outletMode == OutletMode::Pump) {
        const double balance = LoopModel::balancingOutPct(m_model.params());
        if (!std::isnan(balance))
            out = std::clamp(balance, 0.0, 100.0);
    }
    m_model.reset(m_model.params(), out); // keeps the PID and relay settings, back to Manual
    m_server.setOutWritable(true);
    publish();
    emit stateChanged();
}

void LoopController::tickFor(double wallSeconds)
{
    applyClientWrites();
    if (!m_paused && wallSeconds > 0.0) {
        m_model.advance(wallSeconds * m_speed);
    }
    publish();
    emit stateChanged();
}

void LoopController::tick()
{
    // Nanosecond differences: QElapsedTimer::restart() returns whole milliseconds and drops the
    // remainder, which made the simulated clock run 1-2 % slow at the 50 ms tick.
    const qint64 now = m_clock.nsecsElapsed();
    const double wall = static_cast<double>(now - m_lastNs) / 1e9;
    m_lastNs = now;
    tickFor(std::min(wall, kMaxTickWallS));
}

void LoopController::applyClientWrites()
{
    const LoopServer::Writes w = m_server.takeWrites();
    if (w.outWritten && !m_model.isAuto()) {
        m_model.setOut(w.out);
    }
    if (w.spWritten) {
        m_model.setSp(w.sp);
    }
    // Relay settings first (a relay switch-on in the same batch then uses them).
    if (w.relayDWritten || w.relayHWritten) {
        RelaySettings r = m_model.relay();
        if (w.relayDWritten)
            r.dPct = static_cast<double>(w.relayD);
        if (w.relayHWritten)
            r.hPct = static_cast<double>(w.relayH);
        m_model.setRelay(r);
    }
    // Coil 0 = Manual: the same switch as the faceplate's A/M button (bumpless, OUT writable flag
    // and publishing included).
    if (w.modeWritten && w.manual == m_model.isAuto()) {
        setAuto(!w.manual);
    } else if (w.modeWritten && w.manual && m_model.isRelay()) {
        // Relay reads as Manual (1), but an explicit Manual write ends the test: OUT holds the
        // relay bias, like leaving the relay from the faceplate into Manual.
        setRelayOn(false);
    }
    // Coil 1 = relay test on/off. Applied after the A/M coil, so when both arrive in the same tick
    // the relay coil wins (Manual then relay on = relay on).
    if (w.relayWritten && w.relayOn != m_model.isRelay()) {
        setRelayOn(w.relayOn);
    }
}

void LoopController::publish()
{
    const LoopState &st = m_model.state();
    m_server.publish(static_cast<float>(st.pvPct), static_cast<float>(st.spPct), static_cast<float>(st.outPct));
    m_server.publishManual(!m_model.isAuto());
    m_server.publishRelay(m_model.isRelay(), static_cast<float>(m_model.relay().dPct),
                          static_cast<float>(m_model.relay().hPct));
}

void LoopController::updateOutWritable()
{
    m_server.setOutWritable(!m_model.isAuto() && !m_model.isRelay());
}

void LoopController::setAuto(bool on)
{
    // Order matters. Server thread: check "OUT writable" and record the write under one lock.
    // Entering Auto: close OUT first, so every later write is refused with an exception, then
    // apply what was recorded before the flip (still in Manual) and only then switch the model;
    // otherwise an acknowledged write could land after the switch and be dropped. Leaving Auto:
    // switch the model first, then reopen OUT.
    if (on)
        m_server.setOutWritable(false);
    applyClientWrites(); // a pending client write is applied (or refused) in the old mode
    m_model.setAuto(on);
    if (!on)
        updateOutWritable();
    publish();
    emit stateChanged();
}

void LoopController::setRelayOn(bool on)
{
    // Same ordering as setAuto: close OUT first when entering, reopen after when leaving.
    if (on)
        m_server.setOutWritable(false);
    applyClientWrites();
    m_model.setRelayOn(on);
    if (!on)
        updateOutWritable();
    publish();
    emit stateChanged();
}

void LoopController::setRelay(const RelaySettings &relay)
{
    m_model.setRelay(relay);
    publish();
    emit stateChanged();
}

void LoopController::setOutlet(OutletMode mode, double pumpLpm)
{
    LoopParams p = m_model.params();
    p.outletMode = mode;
    p.outletPumpLpm = pumpLpm;
    m_model.setParams(p);
    emit stateChanged();
}

void LoopController::setPid(const PidSettings &pid)
{
    m_model.setPid(pid);
    publish();
    emit stateChanged();
}

} // namespace mbloop
