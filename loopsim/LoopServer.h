#pragma once

#include <QString>

#include <atomic>
#include <mutex>
#include <thread>

struct _modbus;
struct _modbus_mapping_t;

namespace mbloop {

/// LIC-101 register values shared between the Modbus thread and the model's thread.
struct RegulatorRegisters {
    float pv = 0.0f;  ///< written by the model
    float sp = 50.0f; ///< written by Modbus clients or the faceplate
    float out = 0.0f; ///< written by Modbus clients or the faceplate
};

/// LIC-101 as a Modbus TCP server on its own thread (libmodbus, one select() loop for the
/// listening socket and all clients, timeout 50 ms). Any unit id is answered. float32 values
/// in ABCD order (high word first). Register map (protocol addresses; the documentation shows
/// them 1-based like the ABB CM50 manual Rev. I):
/// - input registers 0-1 (FC04): PV;
/// - holding registers 0-1 (FC03 read, FC16 write): SP; holding registers 2-3: OUT;
///   holding registers 4-5: relay amplitude d (0..50 %), 6-7: relay hysteresis h (0..10 %).
/// - coil 1 (protocol address 1; FC01 read, FC05 write, FC15 with count 1): relay test on / off
///   (ON = LIC-101 in Relay). Shown 1-based in the docs: coil 2.
/// - v1.3.4: coil 0 (FC01 read, FC05 write; FC15 with count 1 at 0 accepted too): Auto/Manual,
///   OFF = Auto, ON = Manual (like the CM50). Shown 1-based in the docs: coil 1.
/// Rules, checked before libmodbus answers (replies built with modbus_reply_exception):
/// - FC04 must read exactly within [0, 1], starting at 0 (count 2); FC03 within [0, 7], starting
///   on a pair (even address) with an even count; FC16 likewise for writes. Anything else,
///   including FC06, FC02/23 and other addresses: exception 2 (illegal data address). Coils:
///   FC01 must read exactly one coil (address 0 or 1, count 1); FC05 / FC15 only coil 0 or 1,
///   count 1.
/// - FC16 values must be finite and within 0..100 (SP and OUT), 0..50 (d) and 0..10 (h):
///   otherwise exception 3 (illegal data value), nothing written.
/// - While setOutWritable(false) (LIC-101 in Auto or Relay), a write that includes OUT (holding
///   2-3) is refused with exception 3 and nothing is written (also not SP in the same request).
/// - A successful SP/OUT write updates the shared registers immediately (the model applies OUT on
///   its next tick through takeWrites()).
/// - v1.3.4: a coil 0 write is always accepted (also in Auto); it updates the published mode at
///   once and is reported by takeWrites() (modeWritten / manual); the controller switches the
///   regulator bumplessly as the faceplate's A/M button does and then calls publishManual() and
///   setOutWritable().
/// - The relay coil and the d / h registers are accepted in every mode; they are reported by
///   takeWrites() (relayWritten / relayOn, relayDWritten / relayD, relayHWritten / relayH) and
///   the controller applies them (LoopController::setRelayOn / setRelay).
/// Reads return the shared values at the time of the request.
class LoopServer
{
public:
    LoopServer();
    ~LoopServer(); ///< stops the thread and closes the sockets
    LoopServer(const LoopServer &) = delete;
    LoopServer &operator=(const LoopServer &) = delete;

    /// Listens on host:port (port 0 = any free port) and starts the server thread. False + error
    /// (e.g. "Port 1601 is already in use.") on failure.
    bool start(const QString &host, quint16 port, QString *error = nullptr);
    void stop();
    /// The port actually listened on; 0 when not started.
    quint16 port() const;
    /// The host passed to the successful start() (empty when not started).
    QString host() const;
    /// Number of connected clients.
    int clientCount() const;

    /// Model side: publishes PV (and, after a faceplate change, SP/OUT) for the next reads.
    void publish(float pv, float sp, float out);
    /// v1.3.4: publishes the regulator mode for coil 0 reads (true = Manual). Default false (Auto).
    void publishManual(bool manual);
    /// Publishes the relay test state (coil 1) and the relay d / h (holding registers 4-7).
    /// Defaults: off, 10, 0.5. A client write not yet taken wins over the published value.
    void publishRelay(bool on, float d, float h);
    /// Model side: SP and OUT written by clients since the last call (each nullopt-like flag
    /// false when not written), then clears them.
    struct Writes {
        bool spWritten = false;
        float sp = 0.0f;
        bool outWritten = false;
        float out = 0.0f;
        bool modeWritten = false; ///< v1.3.4: coil 0 written since the last call
        bool manual = false;      ///< v1.3.4: the value written (true = Manual)
        bool relayWritten = false; ///< coil 1 written since the last call
        bool relayOn = false;      ///< the value written (true = relay test on)
        bool relayDWritten = false; ///< holding registers 4-5 written
        float relayD = 0.0f;
        bool relayHWritten = false; ///< holding registers 6-7 written
        float relayH = 0.0f;
    };
    Writes takeWrites();
    /// False while LIC-101 is in Auto (see above). Default true.
    void setOutWritable(bool writable);

private:
    // Implementation-defined; T212 may change the private section freely.
    void run();
    mutable std::mutex m_mutex;
    RegulatorRegisters m_regs;
    Writes m_writes;
    std::atomic<bool> m_stop{false};
    bool m_outWritable = true; ///< guarded by m_mutex
    bool m_manual = false;     ///< coil 0 (true = Manual), guarded by m_mutex
    bool m_relayOn = false;    ///< coil 1, guarded by m_mutex
    float m_relayD = 10.0f;    ///< holding registers 4-5, guarded by m_mutex
    float m_relayH = 0.5f;     ///< holding registers 6-7, guarded by m_mutex
    std::atomic<int> m_clients{0};
    std::thread m_thread;
    _modbus *m_ctx = nullptr;
    _modbus_mapping_t *m_mapping = nullptr;
    int m_listenSocket = -1;
    quint16 m_port = 0;
    QString m_host;
};

} // namespace mbloop
