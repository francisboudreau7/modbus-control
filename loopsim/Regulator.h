#pragma once

namespace mbloop {

/// Regulator PID settings (ideal ISA form u = Kp (e + 1/Ti integral(e dt) + Td de/dt)).
struct PidSettings {
    double kp = 1.0;      ///< proportional gain, 0..100 (% OUT per % error)
    double tiS = 30.0;    ///< integral time, 0..3600 s (0 = no integral action)
    double tdS = 0.0;     ///< derivative time, 0..600 s (0 = no derivative action)
    bool reverse = true;  ///< Reverse: e = SP - PV (PV up -> OUT down); Direct: e = PV - SP
    friend bool operator==(const PidSettings &, const PidSettings &) = default;
};

/// Relay test settings (relay feedback / "bang-bang with hysteresis" test, used to find the
/// critical gain and period of a loop). OUT = bias + d when PV is below SP - h, bias - d when PV
/// is above SP + h, unchanged in between (Reverse action; Direct action swaps the two).
struct RelaySettings {
    double dPct = 10.0; ///< relay amplitude d, 0..50 % OUT
    double hPct = 0.5;  ///< hysteresis h (half band around SP), 0..10 % PV
    friend bool operator==(const RelaySettings &, const RelaySettings &) = default;
};

/// Regulator modes. Cascade (remote setpoint from a master regulator) is reserved for the
/// control strategies: setMode(Cascade) is refused until then.
enum class RegulatorMode { Manual, Auto, Relay, Cascade };

/// One panel regulator (LIC-101, FIC-201, TIC-301): PID, relay test and Auto/Manual, with PV,
/// SP and OUT in %. The equations and transfer rules are exactly those of level loop 101 before
/// the refactor (LoopModel 1.4.1), so loop 101 behaves identically:
/// - execute(pv, dt) is called every kRegulatorPeriodS of simulation time with the transmitter
///   output (noise included). Manual: nothing. Auto: e = SP - PV (reverse) or PV - SP (direct);
///   P = Kp e; I += Kp / Ti e dt (Ti 0: I is a constant bias set at the bumpless transfer, no
///   integration) with conditional integration (anti-windup): I is not integrated when OUT is at
///   0 or 100 and e would push it further; D = -Kp Td dPVf/dt for reverse (+ for direct) on a
///   filtered PV (first-order filter, time constant Td / 10, exact discretisation; Td 0: D = 0):
///   derivative on PV, so SP changes do not kick; OUT = clamp(P + I + D, 0, 100).
///   Relay: Reverse action: PV < SP - h -> OUT = bias + d, PV > SP + h -> OUT = bias - d, in
///   between unchanged; Direct swaps the two; OUT clamped 0..100.
/// - setAuto(true, pv): bumpless: I = OUT - P - D for the current values, PV filter = pv; leaving
///   Auto keeps OUT. setAuto(true) while in Relay first ends the relay (Manual, OUT = bias).
///   setAuto(false) does not affect Relay.
/// - setRelayOn(true, pv) takes bias = the current OUT (leaving Auto if needed: OUT stays);
///   setRelayOn(false) returns to Manual with OUT = bias.
/// - setPid(pid, pv): clamped to the ranges; in Auto I is adjusted so OUT does not jump.
/// - setOut() is ignored in Auto and Relay (the server and the faceplate refuse it before).
/// - track(outPct) (reserved for cascade: the master follows the slave) sets OUT and keeps the
///   regulator bumpless; unused in 1.4.2.
class Regulator
{
public:
    Regulator() = default;

    /// Manual, OUT = outPct, SP = spPct (clamped 0..100), I and filters cleared.
    void reset(double outPct, double spPct);

    void execute(double pvPct, double dtS);

    RegulatorMode mode() const;
    /// Manual / Auto / Relay as setAuto / setRelayOn; Cascade returns false (not available yet).
    bool setMode(RegulatorMode mode, double pvPct);
    void setAuto(bool on, double pvPct);
    bool isAuto() const;
    void setRelayOn(bool on, double pvPct);
    bool isRelay() const;
    double relayBiasPct() const; ///< OUT when the relay was switched on (meaningful in Relay)

    void setOut(double pct);
    double outPct() const;
    void setSp(double pct);
    double spPct() const;
    void track(double outPct);

    void setPid(const PidSettings &pid, double pvPct);
    const PidSettings &pid() const;
    void setRelay(const RelaySettings &relay); ///< clamped to the ranges
    const RelaySettings &relay() const;

private:
    // Implementation-defined; the private section may change freely.
    PidSettings m_pid;
    RelaySettings m_relay;
    RegulatorMode m_mode = RegulatorMode::Manual;
    double m_out = 50.0;
    double m_sp = 50.0;
    double m_bias = 0.0;
    double m_integral = 0.0;
    double m_pvFilt = 0.0;
    double m_dPv = 0.0;

    double pidError(double pvPct) const;
    double pidD() const;
    void runPid(double pvPct, double dt);
    void runRelay(double pvPct);
};

} // namespace mbloop
