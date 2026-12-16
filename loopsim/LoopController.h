#pragma once

#include "LoopModel.h"
#include "LoopServer.h"
#include "Scenario.h"

#include <QElapsedTimer>
#include <QObject>

#include <functional>

class QTimer;

namespace mbloop {

/// Runs level loop 101: owns the LoopModel and the LoopServer, and a 50 ms QTimer (wall clock).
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
    const LoopModel &model() const;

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
    /// Outlet device: Valve (HV-102) or Pump (P-102), and the pump flow in L/min.
    void setOutlet(OutletMode mode, double pumpLpm);

    /// Scenario of the current settings and state (state always present).
    Scenario currentScenario() const;
    /// applyScenario + speed factor; emits stateChanged(). Client writes not yet applied are
    /// discarded, so the scenario's SP/OUT win.
    void loadScenario(const Scenario &scenario);
    /// Back to the initial state with the current settings (OUT = SP = 50 %; with a Pump outlet
    /// OUT = the balancing OUT, clamped, and SP = the starting level 50 %, so the level
    /// holds). Client writes not yet applied are discarded.
    void resetState();

    /// Test seam: advances by `wallSeconds` of wall time as one tick would (ignores the timer).
    void tickFor(double wallSeconds);

signals:
    void stateChanged();
    void pausedChanged(bool paused);
    void speedFactorChanged(double k);

private:
    // Implementation-defined; T212 may change the private section freely.
    void tick();
    void applyClientWrites(); ///< Modbus writes -> model
    void publish();           ///< model -> Modbus registers
    void updateOutWritable(); ///< OUT is writable by clients in Manual only (not Auto, not Relay)
    LoopModel m_model;
    LoopServer m_server;
    QTimer *m_timer = nullptr;
    QElapsedTimer m_clock;
    qint64 m_lastNs = 0; ///< m_clock reading at the previous tick
    double m_speed = 1.0;
    bool m_paused = false;
};

} // namespace mbloop
