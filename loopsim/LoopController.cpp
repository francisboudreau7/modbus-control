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

LoopController::LoopController(quint32 seed, QObject *parent) : QObject(parent), m_seed(seed)
{
    auto level = std::make_unique<LoopModel>(seed);
    level->reset(LoopParams{}, 50.0);
    m_loop = std::move(level);
    configureDisturbances();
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

LoopModel *LoopController::levelModel() const
{
    return m_loop->kind() == ProcessKind::Level ? static_cast<LoopModel *>(m_loop.get()) : nullptr;
}

const LoopModel &LoopController::model() const
{
    Q_ASSERT(levelModel());
    return *static_cast<const LoopModel *>(m_loop.get());
}

ControlLoop &LoopController::loop() { return *m_loop; }
const ControlLoop &LoopController::loop() const { return *m_loop; }
ProcessKind LoopController::process() const { return m_loop->kind(); }

void LoopController::configureDisturbances()
{
    std::array<LoopServer::DisturbanceSlot, 3> slotList{};
    for (const ParamSpec &spec : m_loop->process().paramSpecs()) {
        if (spec.disturbanceSlot < 0 || spec.disturbanceSlot > 2)
            continue;
        LoopServer::DisturbanceSlot &slot = slotList[static_cast<size_t>(spec.disturbanceSlot)];
        slot.enabled = true;
        slot.min = static_cast<float>(spec.min);
        slot.max = static_cast<float>(spec.max);
    }
    m_server.setDisturbanceSlots(slotList);
}

void LoopController::setProcess(ProcessKind kind)
{
    if (kind == m_loop->kind())
        return;
    // Close the old loop's writable registers first, so no request validated against the old
    // loop is recorded after the writes are dropped.
    m_server.setOutWritable(false);
    m_server.setDisturbanceSlots({});
    m_server.takeWrites(); // a client write not yet applied belongs to the old loop
    if (kind == ProcessKind::Level) {
        auto level = std::make_unique<LoopModel>(m_seed);
        level->reset(LoopParams{}, 50.0);
        m_loop = std::move(level);
    } else {
        m_loop = std::make_unique<ControlLoop>(createProcess(kind, m_seed));
        m_loop->reset(50.0);
    }
    m_server.takeWrites();
    publish(); // before the new slots open: a client must not read the old loop's values in them
    configureDisturbances();
    updateOutWritable();
    emit processChanged();
    emit stateChanged();
}

bool LoopController::setParam(const QString &key, double value)
{
    applyClientWrites(); // an earlier client write must not overwrite this one on the next tick
    if (!m_loop->process().setParam(key, value))
        return false;
    publish();
    emit stateChanged();
    return true;
}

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
    m_loop->setOut(pct);
    publish();
}

void LoopController::setSp(double pct)
{
    applyClientWrites();
    m_loop->setSp(pct);
    publish();
}

void LoopController::setPumpSpeed(double pct)
{
    applyClientWrites(); // an earlier client write must not overwrite this one on the next tick
    if (LoopModel *level = levelModel()) {
        LoopParams p = level->params();
        p.pumpSpeedPct = pct;
        level->setParams(p);
        publish();
    }
}

void LoopController::setHvOpening(double pct)
{
    applyClientWrites(); // an earlier client write must not overwrite this one on the next tick
    if (LoopModel *level = levelModel()) {
        LoopParams p = level->params();
        p.hvOpeningPct = pct;
        level->setParams(p);
        publish();
    }
}

void LoopController::setParams(const LoopParams &params)
{
    applyClientWrites(); // an earlier client write must not overwrite this one on the next tick
    if (LoopModel *level = levelModel()) {
        level->setParams(params);
        publish();
    }
}

Scenario LoopController::currentScenario() const
{
    Scenario s;
    s.process = m_loop->kind();
    s.speedFactor = m_speed;
    Scenario::State state;
    if (const LoopModel *level = levelModel()) {
        s.params = level->params();
        state.levelPct = 100.0 * level->state().levelM / loop101::kTankHeightM;
    } else {
        for (const ParamSpec &spec : m_loop->process().paramSpecs())
            s.processSettings.insert(spec.key, m_loop->process().param(spec.key));
    }
    const Regulator &reg = m_loop->regulator();
    // In Relay the switched OUT is bias +- d: save the bias, which is what a reload starts from.
    state.outPct = reg.isRelay() ? reg.relayBiasPct() : reg.outPct();
    state.spPct = reg.spPct();
    state.stemPct = m_loop->stemPct();
    s.state = state;
    s.pid = reg.pid();
    s.autoMode = reg.isAuto();
    s.relayMode = reg.isRelay();
    s.relay = reg.relay();
    return s;
}

void LoopController::loadScenario(const Scenario &scenario)
{
    // Entering Auto: close OUT to clients first (see setAuto), then drop what they had recorded.
    if (scenario.autoMode || scenario.relayMode)
        m_server.setOutWritable(false);
    m_server.takeWrites(); // a client write not yet applied must not override the scenario
    if (scenario.process != m_loop->kind())
        setProcess(scenario.process);
    if (scenario.autoMode || scenario.relayMode)
        m_server.setOutWritable(false); // setProcess opened OUT again for the new Manual loop
    m_server.takeWrites();
    applyScenario(*m_loop, scenario);
    updateOutWritable();
    setSpeedFactor(scenario.speedFactor);
    publish();
    emit stateChanged();
}

void LoopController::resetState()
{
    m_server.takeWrites(); // a client write not yet applied must not override the reset
    if (LoopModel *level = levelModel()) {
        double out = 50.0;
        if (level->params().outletMode == OutletMode::Pump) {
            const double balance = LoopModel::balancingOutPct(level->params());
            if (!std::isnan(balance))
                out = std::clamp(balance, 0.0, 100.0);
        }
        level->reset(level->params(), out); // keeps the PID and relay settings, back to Manual
    } else {
        m_loop->reset(50.0);
    }
    m_server.setOutWritable(true);
    publish();
    emit stateChanged();
}

void LoopController::tickFor(double wallSeconds)
{
    applyClientWrites();
    if (!m_paused && wallSeconds > 0.0) {
        m_loop->advance(wallSeconds * m_speed);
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
    if (w.outWritten && !m_loop->isAuto()) {
        m_loop->setOut(w.out);
    }
    if (w.spWritten) {
        m_loop->setSp(w.sp);
    }
    // Disturbances: the process setting behind each slot (the window's sliders follow through
    // stateChanged()).
    for (size_t slot = 0; slot < w.disturbanceWritten.size(); ++slot) {
        if (!w.disturbanceWritten[slot])
            continue;
        for (const ParamSpec &spec : m_loop->process().paramSpecs()) {
            if (spec.disturbanceSlot == static_cast<int>(slot)) {
                m_loop->process().setParam(spec.key, static_cast<double>(w.disturbance[slot]));
                break;
            }
        }
    }
    // Relay settings first (a relay switch-on in the same batch then uses them).
    if (w.relayDWritten || w.relayHWritten) {
        RelaySettings r = m_loop->relay();
        if (w.relayDWritten)
            r.dPct = static_cast<double>(w.relayD);
        if (w.relayHWritten)
            r.hPct = static_cast<double>(w.relayH);
        m_loop->setRelay(r);
    }
    // Coil 0 = Manual: the same switch as the faceplate's A/M button (bumpless, OUT writable flag
    // and publishing included).
    if (w.modeWritten && w.manual == m_loop->isAuto()) {
        setAuto(!w.manual);
    } else if (w.modeWritten && w.manual && m_loop->isRelay()) {
        // Relay reads as Manual (1), but an explicit Manual write ends the test: OUT holds the
        // relay bias, like leaving the relay from the faceplate into Manual.
        setRelayOn(false);
    }
    // Coil 1 = relay test on/off. Applied after the A/M coil, so when both arrive in the same tick
    // the relay coil wins (Manual then relay on = relay on).
    if (w.relayWritten && w.relayOn != m_loop->isRelay()) {
        setRelayOn(w.relayOn);
    }
}

void LoopController::publish()
{
    m_server.publish(static_cast<float>(m_loop->pvPct()), static_cast<float>(m_loop->spPct()),
                     static_cast<float>(m_loop->outPct()));
    m_server.publishStem(static_cast<float>(m_loop->stemPct()));
    m_server.publishManual(!m_loop->isAuto());
    m_server.publishRelay(m_loop->isRelay(), static_cast<float>(m_loop->relay().dPct),
                          static_cast<float>(m_loop->relay().hPct));
    std::array<float, 3> disturbances{};
    for (const ParamSpec &spec : m_loop->process().paramSpecs()) {
        if (spec.disturbanceSlot >= 0 && spec.disturbanceSlot <= 2)
            disturbances[static_cast<size_t>(spec.disturbanceSlot)]
                = static_cast<float>(m_loop->process().param(spec.key));
    }
    m_server.publishDisturbances(disturbances);
}

void LoopController::updateOutWritable()
{
    m_server.setOutWritable(!m_loop->isAuto() && !m_loop->isRelay());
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
    m_loop->setAuto(on);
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
    m_loop->setRelayOn(on);
    if (!on)
        updateOutWritable();
    publish();
    emit stateChanged();
}

void LoopController::setRelay(const RelaySettings &relay)
{
    applyClientWrites(); // an earlier client write must not overwrite this one on the next tick
    m_loop->setRelay(relay);
    publish();
    emit stateChanged();
}

void LoopController::setRelaySetting(double RelaySettings::*member, double value)
{
    applyClientWrites(); // before the copy: it must hold a value a client just wrote
    RelaySettings relay = m_loop->relay();
    relay.*member = value;
    setRelay(relay);
}

void LoopController::setOutlet(OutletMode mode, double pumpLpm)
{
    applyClientWrites(); // an earlier client write must not overwrite this one on the next tick
    LoopModel *level = levelModel();
    if (!level)
        return;
    LoopParams p = level->params();
    p.outletMode = mode;
    p.outletPumpLpm = pumpLpm;
    level->setParams(p);
    publish();
    emit stateChanged();
}

void LoopController::setPid(const PidSettings &pid)
{
    m_loop->setPid(pid);
    publish();
    emit stateChanged();
}

} // namespace mbloop
