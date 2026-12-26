#pragma once

#include "Tag.h"

#include <QList>
#include <QMetaType>
#include <QString>

#include <functional>

struct _modbus; // libmodbus context (modbus_t), kept out of this header

namespace mb {

struct FrameRecord;         // Frame.h
enum class FrameOrigin : quint8;

/// Connection parameters; also persisted in the project file.
struct ConnectionSettings {
    QString host = QStringLiteral("127.0.0.1");
    quint16 port = 502;
    int unitId = 1;          ///< 0..247 (255 accepted for TCP)
    int timeoutMs = 1000;    ///< response timeout
    int pollPeriodMs = 500;  ///< >= 100

    friend bool operator==(const ConnectionSettings &, const ConnectionSettings &) = default;
};

enum class ModbusError : quint8 {
    None,
    NotConnected,    ///< operation attempted while not open
    ConnectFailed,   ///< TCP connect failed
    Timeout,         ///< no response within timeoutMs
    Exception,       ///< Modbus exception response; see ModbusResult::exceptionCode
    ConnectionLost,  ///< socket error / reset; caller should close and reconnect
    InvalidArgument, ///< e.g. count 0 or > protocol limit
    Other,
};

struct ModbusResult {
    ModbusError error = ModbusError::None;
    int exceptionCode = 0; ///< 1..11 when error == Exception (e.g. 2 = illegal data address)
    QString message;       ///< human-readable, from modbus_strerror where applicable

    bool ok() const { return error == ModbusError::None; }
};

/// Thin RAII wrapper around one libmodbus TCP context. Not thread-safe: use from one
/// thread only (PollWorker's thread). Protocol limits: read count 1..125, write
/// multiple count 1..123; bits (v1.3.4): read count 1..2000, write multiple count 1..1968.
/// A reply that is not a correct answer to the request (another function, a wrong length or byte
/// count, a write echoed with other values) gives ModbusError::Other with a message that starts with
/// "Malformed reply: ", and never a value. A reply with another transaction id is the late answer to
/// an earlier request: it is skipped. Some simple devices do not follow the standard closely: a reply
/// with another unit id or with a wrong length field in its header is accepted (its size is known
/// from its function code).
class ModbusConnection
{
public:
    ModbusConnection() = default;
    ~ModbusConnection();
    ModbusConnection(const ModbusConnection &) = delete;
    ModbusConnection &operator=(const ModbusConnection &) = delete;

    /// Closes any open context, then creates, configures (unit id, timeout) and connects.
    ModbusResult open(const ConnectionSettings &settings);
    void close();
    /// Discards pending input (modbus_flush); call after a Timeout so a late reply is not read as
    /// the answer to the next request. No-op when closed.
    void flush();
    bool isOpen() const { return m_ctx != nullptr; }

    /// FC03 for HoldingRegister, FC04 for InputRegister. On success `out` holds `count` values.
    /// A bit area gives InvalidArgument (use readBits).
    ModbusResult readRegisters(Area area, quint16 address, quint16 count, QList<quint16> &out);
    /// v1.3.4: FC01 for Coil, FC02 for DiscreteInput. On success `out` holds `count` values,
    /// each 0 or 1. A register area gives InvalidArgument (use readRegisters).
    ModbusResult readBits(Area area, quint16 address, quint16 count, QList<quint16> &out);
    /// v1.3.4: FC05 (write single coil): ON when `on`.
    ModbusResult writeCoil(quint16 address, bool on);
    /// v1.3.4: FC15 (write multiple coils); a value != 0 is ON.
    ModbusResult writeCoils(quint16 address, const QList<quint16> &values);
    /// FC06.
    ModbusResult writeSingle(quint16 address, quint16 value);
    /// FC16.
    ModbusResult writeMultiple(quint16 address, const QList<quint16> &values);

    using FrameObserver = std::function<void(const FrameRecord &record)>;
    /// Called after every exchange with the bytes sent and received (also failed ones; not for
    /// requests refused before anything was sent), on the thread that made the request and
    /// before the read or write function returns. Kept by close() and open(). Empty = none.
    void setFrameObserver(FrameObserver observer);
    /// FrameRecord::origin of the exchanges from now on; Poll at first.
    void setOrigin(FrameOrigin origin);

private:
    /// Sends the request `pdu` (function code and data) in a Modbus TCP frame, receives and checks
    /// the reply and tells the observer. On success `replyPdu` holds the reply's PDU.
    ModbusResult exchange(const QByteArray &pdu, QByteArray &replyPdu);

    _modbus *m_ctx = nullptr; ///< creates, connects and closes the socket; the frames are ours
    FrameObserver m_observer;
    FrameOrigin m_origin{};
    int m_unitId = 1;                ///< of the open connection
    int m_timeoutMs = 1000;          ///< of the open connection
    quint16 m_transactionId = 0;     ///< of the last request sent
    quint64 m_seq = 0;               ///< exchanges so far
    friend struct ModbusConnectionTestAccess; ///< unit tests: reach the transaction id wrap-around
};

} // namespace mb

Q_DECLARE_METATYPE(mb::ConnectionSettings)
Q_DECLARE_METATYPE(mb::ModbusResult)
