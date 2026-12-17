#pragma once

#include "ProcessModel.h"
#include "Regulator.h"

#include <memory>

namespace mbloop {

/// Regulator execution period (simulation time), the same for every loop.
inline constexpr double kRegulatorPeriodS = 0.100;

/// How the regulators are wired to the process. 1.4.2 has Single only: regulator 0 reads
/// measurement 0 and drives actuator 0. Reserved for the control strategies (not in the enum yet,
/// so nothing can select them): cascade (master OUT -> slave remote SP), feedforward (a signal
/// added to OUT) and split range (one OUT -> two actuators).
enum class StrategyKind { Single };

/// A running loop: one process, its regulator(s) and the strategy that wires them. Pure
/// computation (no Qt event loop), deterministic for a given seed.
///
/// advance(seconds) runs process steps of process().stepS(). In Auto and Relay the regulator(s)
/// execute once per kRegulatorPeriodS of simulation time (before every kRegulatorPeriodS /
/// stepS()-th step, counted from entering Auto or Relay) on the current measurement, and their
/// OUT becomes the actuator command. The remainder below one step is
/// carried to the next call, so many small calls equal one big call. (Loop 101: identical to
/// LoopModel 1.4.1, which ran the PID every 10 steps of 10 ms on the PV after the step.)
///
/// LoopModel (the level loop, LoopModel.h) derives from ControlLoop with a level process and
/// keeps its own level-specific API for the existing code and tests.
class ControlLoop
{
public:
    explicit ControlLoop(std::unique_ptr<ProcessModel> process);
    virtual ~ControlLoop();
    ControlLoop(const ControlLoop &) = delete;
    ControlLoop &operator=(const ControlLoop &) = delete;

    ProcessModel &process();
    const ProcessModel &process() const;
    ProcessKind kind() const; ///< process().kind()
    StrategyKind strategy() const;

    /// Number of regulators (1 in 1.4.2) and access by index (0 = the main regulator).
    int regulatorCount() const;
    Regulator &regulator(int index = 0);
    const Regulator &regulator(int index = 0) const;

    /// Process reset(outPct), regulator 0 reset to Manual with OUT = outPct and
    /// SP = process().resetSpPct(outPct), carry and regulator phase cleared.
    void reset(double outPct = 50.0);
    void advance(double seconds);
    double timeS() const;

    /// Convenience for regulator 0 / measurement 0 / actuator 0 (faceplate, server).
    double pvPct() const;   ///< process().measurementPct(0)
    double spPct() const;
    double outPct() const;
    double stemPct() const; ///< process().stemPct(0)
    /// OUT in Manual: sets the regulator OUT and the actuator command at once (ignored in Auto /
    /// Relay). SP: stored (clamped 0..100).
    void setOut(double pct);
    void setSp(double pct);
    void setAuto(bool on);   ///< bumpless with the current PV
    bool isAuto() const;
    void setRelayOn(bool on);
    bool isRelay() const;
    void setPid(const PidSettings &pid);
    const PidSettings &pid() const;
    void setRelay(const RelaySettings &relay);
    const RelaySettings &relay() const;

protected:
    // Implementation-defined; the protected/private sections may change freely.
    std::unique_ptr<ProcessModel> m_process;
    Regulator m_regulator;
    double m_carryS = 0.0;
    int m_sinceRegSteps = 0; ///< process steps since the regulator last ran (counted in Auto / Relay)

    /// Applies the regulator's OUT as the actuator command.
    void applyOut();
};

} // namespace mbloop
