#pragma once

// Raw Modbus TCP client for tests: sends any bytes (valid or not) and reads replies, without
// libmodbus. Blocking (QTcpSocket waitFor*), no event loop needed; create and use it in one
// thread (several clients in several threads are fine).

#include <QByteArray>
#include <QString>
#include <QVector>

#include <memory>

class QTcpSocket;

namespace mbtest {

class RawModbusClient
{
public:
    RawModbusClient();
    ~RawModbusClient();
    RawModbusClient(const RawModbusClient &) = delete;
    RawModbusClient &operator=(const RawModbusClient &) = delete;

    bool connectTo(const QString &host, quint16 port, int timeoutMs = 2000);
    bool isConnected() const;
    void close();

    /// Writes the bytes as they are (no framing). False when not connected or the write failed.
    bool sendRaw(const QByteArray &bytes, int timeoutMs = 2000);
    /// Reads one reply frame: the 7-byte MBAP header, then the length it announces. Returns the
    /// whole frame (MBAP included); empty on timeout, close or an announced length of 0 / > 260.
    QByteArray readFrame(int timeoutMs = 2000);
    /// Bytes already received and not yet consumed by readFrame (waits up to timeoutMs for more).
    QByteArray readAvailable(int timeoutMs = 0);

    /// Frames `pdu` (next transaction id, protocol 0, the unit id), sends it and returns the reply
    /// PDU (function code first, MBAP stripped). Empty on timeout/close or when the reply's
    /// transaction id differs from the request's.
    QByteArray request(const QByteArray &pdu, quint8 unit = 1, int timeoutMs = 2000);
    /// Transaction id of the last request() (incremented per request, from 1).
    quint16 lastTransactionId() const { return m_tid; }

    // Frame and PDU builders (zero-based addresses, big-endian like Modbus).
    static QByteArray frame(quint16 tid, quint8 unit, const QByteArray &pdu, quint16 protocol = 0);
    static QByteArray readBits(quint8 fc, quint16 addr, quint16 count);      ///< FC01 / FC02
    static QByteArray readRegisters(quint8 fc, quint16 addr, quint16 count); ///< FC03 / FC04
    static QByteArray writeCoil(quint16 addr, bool on);                      ///< FC05
    static QByteArray writeRegister(quint16 addr, quint16 value);            ///< FC06
    static QByteArray writeCoils(quint16 addr, const QVector<bool> &bits);   ///< FC15
    static QByteArray writeRegisters(quint16 addr, const QVector<quint16> &values); ///< FC16
    /// A float32 as two registers, high word first (the order of the loop simulator).
    static QVector<quint16> floatRegisters(float value);
    /// Decodes two registers (high word first) to a float.
    static float registersToFloat(quint16 hi, quint16 lo);
    /// Registers of an FC03/FC04 reply PDU (empty when it is an exception or malformed).
    static QVector<quint16> replyRegisters(const QByteArray &replyPdu);
    /// Exception code of a reply PDU (function code | 0x80), else 0.
    static int exceptionCode(const QByteArray &replyPdu);

private:
    std::unique_ptr<QTcpSocket> m_socket;
    QByteArray m_buffer;
    quint16 m_tid = 0;
    bool fill(int bytes, int timeoutMs);
};

} // namespace mbtest
