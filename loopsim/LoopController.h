#pragma once

#include "ControlLoop.h"
#include "LoopModel.h"
#include "LoopServer.h"
#include "Scenario.h"

#include <QElapsedTimer>
#include <QObject>

#include <functional>
#include <memory>

class QTimer;

namespace mbloop {

/// Runs the current loop (1.4.2: level 101, flow 201 or temperature 301, one at a time): owns
/// the ControlLoop (a LoopModel for the level loop) and the LoopServer, and a 50 ms QTimer (wall clock).
/// Each tick: applies OUT/SP written by Modbus clients (LoopServer::takeWrites), advances the
/// model by the elapsed wall time (measured with QElapsedTimer, capped at 0.5 s) x the speed
/// factor (nothing while paused), publishes PV/SP/OUT to the server, and emits stateChanged().
/// Used by the window and by the --headless mode. Starts with reset(LoopParams{}, 50), running.
class LoopController : public QObject
{
    Q_OBJECT
public:
    explicit LoopController(quint32 seed = 1, QObject *parent = nullptr);
    ~LoopController() override;

    /// Starts the Modbus server (see LoopServer::start).
    bool startServer(const QString &host, quint16 port, QString *error = nullptr);
    LoopServer &server();
    /// The level loop. Only valid while process() == ProcessKind::Level (asserts otherwise);
    /// kept for the level-specific window code and tests.
    const LoopModel &model() const;

    /// 1.4.2: the running loop, whatever its process.
    ControlLoop &loop();
    const ControlLoop &loop() const;
    ProcessKind process() const;
    /// Replaces the running loop by a new loop of `kind` with its default settings, reset at
    /// OUT 50 % in Manual (regulator settings back to the defaults); keeps the speed factor and
    /// pause; sets the server's disturbance slots from the process's ParamSpecs and republishes
    /// every register; client writes not yet applied are discarded; emits processChanged() and
    /// stateChanged(). Nothing happens when `kind` is already running.
    void setProcess(ProcessKind kind);
    /// Sets a process setting by its ParamSpec key (window sliders and combos, scenario keys),
    /// publishes the disturbances and emits stateChanged(). False for an unknown key.
    bool setParam(const QString &key, double value);

    double speedFactor() const;    ///< 1, 2 or 5 (x1 = real time)
    void setSpeedFactor(double k); ///< other values are rounded to the nearest allowed one
    bool isPaused() const;
    void setPaused(bool paused);

    /// Faceplate / window actions (also published to the server at once).
    void setOut(double pct);
    void setSp(double pct);
    void setPumpSpeed(double pct);
    void setHvOpening(double pct);
    void setParams(const LoopParams &params);
    /// LIC-101 PID (v1.3.1): forwards to the model, and setAuto also calls
    /// LoopServer::setOutWritable(!on); publishes and emits stateChanged(). The published state
    /// includes the mode (coil 0, v1.3.4): a coil write by a client calls setAuto() on the next
    /// tick, so it behaves exactly like the faceplate's A/M button.
    void setAuto(bool on);
    void setPid(const PidSettings &pid);
    /// LIC-101 relay test: setRelayOn(true) takes bias = OUT (also from Auto), setRelayOn(false)
    /// returns to Manual with OUT = bias (LoopModel::setRelayOn); setAuto(true) ends the relay.
    /// OUT is closed to Modbus clients while Auto or Relay (setOutWritable). The state (coil 1)
    /// and the d / h settings (holding registers 4-7) are published to the server; a client write
    /// of coil 1 calls setRelayOn() on the next tick, d / h writes call setRelay().
    void setRelayOn(bool on);
    void setRelay(const RelaySettings &relay);
    /// Changes one relay setting (d or h); the other keeps its value, also one that a client wrote
    /// since the last tick.
    void setRelaySetting(double RelaySettings::*member, double value);
    /// Outlet device: Valve (HV-102) or Pump (P-102), and the pump flow in L/min.
    void setOutlet(OutletMode mode, double pumpLpm);

    /// Scenario of the current settings and state (state always present). 1.4.2: includes the
    /// process; for flow/temperature the settings go to Scenario::processSettings.
    Scenario currentScenario() const;
    /// applyScenario + speed factor; emits stateChanged(). Client writes not yet applied are
    /// discarded, so the scenario's SP/OUT win. 1.4.2: switches to the scenario's process first
    /// (setProcess) when it differs.
    void loadScenario(const Scenario &scenario);
    /// Back to the initial state with the current settings (any process: ControlLoop::reset(50);
    /// level loop as before: OUT = SP = 50 %; with a Pump outlet
    /// OUT = the balancing OUT, clamped, and SP = the starting level 50 %, so the level
    /// holds). Client writes not yet applied are discarded.
    void resetState();

    /// Test seam: advances by `wallSeconds` of wall time as one tick would (ignores the timer).
    void tickFor(double wallSeconds);

signals:
    void stateChanged();
    void processChanged(); ///< 1.4.2: setProcess (also through loadScenario) changed the process
    void pausedChanged(bool paused);
    void speedFactorChanged(double k);

private:
    // Implementation-defined; the private section may change freely.
    void tick();
    void applyClientWrites(); ///< Modbus writes -> model
    void publish();           ///< model -> Modbus registers
    void updateOutWritable(); ///< OUT is writable by clients in Manual only (not Auto, not Relay)
    LoopModel *levelModel() const; ///< the running loop as a LoopModel; nullptr unless Level
    void configureDisturbances();  ///< server disturbance slots from the process's ParamSpecs
    quint32 m_seed = 1;
    std::unique_ptr<ControlLoop> m_loop; ///< the running loop (a LoopModel for the level loop)
    LoopServer m_server;
    QTimer *m_timer = nullptr;
    QElapsedTimer m_clock;
    qint64 m_lastNs = 0; ///< m_clock reading at the previous tick
    double m_speed = 1.0;
    bool m_paused = false;
};

} // namespace mbloop
