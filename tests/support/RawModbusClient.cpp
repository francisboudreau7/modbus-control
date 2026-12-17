#include "RawModbusClient.h"

#include <QElapsedTimer>
#include <QTcpSocket>

#include <cstdint>
#include <cstring>

namespace mbtest {

namespace {
void put16(QByteArray &out, quint16 v)
{
    out.append(static_cast<char>(v >> 8));
    out.append(static_cast<char>(v & 0xFF));
}
quint16 get16(const QByteArray &b, int at)
{
    return static_cast<quint16>((static_cast<quint8>(b[at]) << 8) | static_cast<quint8>(b[at + 1]));
}
} // namespace

RawModbusClient::RawModbusClient() = default;
RawModbusClient::~RawModbusClient() = default;

bool RawModbusClient::connectTo(const QString &host, quint16 port, int timeoutMs)
{
    close();
    m_socket = std::make_unique<QTcpSocket>();
    m_socket->connectToHost(host, port);
    return m_socket->waitForConnected(timeoutMs);
}

bool RawModbusClient::isConnected() const
{
    return m_socket && m_socket->state() == QAbstractSocket::ConnectedState;
}

void RawModbusClient::close()
{
    if (m_socket) {
        m_socket->abort();
        m_socket.reset();
    }
    m_buffer.clear();
}

bool RawModbusClient::sendRaw(const QByteArray &bytes, int timeoutMs)
{
    if (!isConnected())
        return false;
    if (m_socket->write(bytes) != bytes.size())
        return false;
    while (m_socket->bytesToWrite() > 0) {
        if (!m_socket->waitForBytesWritten(timeoutMs))
            return false;
    }
    return true;
}

bool RawModbusClient::fill(int bytes, int timeoutMs)
{
    QElapsedTimer t;
    t.start();
    while (m_buffer.size() < bytes) {
        if (!m_socket)
            return false;
        if (m_socket->bytesAvailable() > 0) {
            m_buffer.append(m_socket->readAll());
            continue;
        }
        const qint64 left = timeoutMs - t.elapsed();
        if (left <= 0 || m_socket->state() != QAbstractSocket::ConnectedState)
            return false;
        if (!m_socket->waitForReadyRead(static_cast<int>(left)))
            return m_buffer.size() >= bytes;
    }
    return true;
}

QByteArray RawModbusClient::readFrame(int timeoutMs)
{
    if (!fill(7, timeoutMs))
        return {};
    const int length = get16(m_buffer, 4);
    if (length == 0 || length > 260)
        return {};
    if (!fill(6 + length, timeoutMs))
        return {};
    QByteArray frame = m_buffer.left(6 + length);
    m_buffer.remove(0, 6 + length);
    return frame;
}

QByteArray RawModbusClient::readAvailable(int timeoutMs)
{
    if (m_socket) {
        if (m_socket->bytesAvailable() == 0 && timeoutMs > 0)
            m_socket->waitForReadyRead(timeoutMs);
        m_buffer.append(m_socket->readAll());
    }
    QByteArray out = m_buffer;
    m_buffer.clear();
    return out;
}

QByteArray RawModbusClient::request(const QByteArray &pdu, quint8 unit, int timeoutMs)
{
    ++m_tid;
    if (!sendRaw(frame(m_tid, unit, pdu), timeoutMs))
        return {};
    const QByteArray reply = readFrame(timeoutMs);
    if (reply.size() < 8 || get16(reply, 0) != m_tid)
        return {};
    return reply.mid(7);
}

QByteArray RawModbusClient::frame(quint16 tid, quint8 unit, const QByteArray &pdu, quint16 protocol)
{
    QByteArray out;
    put16(out, tid);
    put16(out, protocol);
    put16(out, static_cast<quint16>(pdu.size() + 1));
    out.append(static_cast<char>(unit));
    out.append(pdu);
    return out;
}

QByteArray RawModbusClient::readBits(quint8 fc, quint16 addr, quint16 count)
{
    QByteArray pdu(1, static_cast<char>(fc));
    put16(pdu, addr);
    put16(pdu, count);
    return pdu;
}

QByteArray RawModbusClient::readRegisters(quint8 fc, quint16 addr, quint16 count)
{
    return readBits(fc, addr, count);
}

QByteArray RawModbusClient::writeCoil(quint16 addr, bool on)
{
    QByteArray pdu(1, static_cast<char>(0x05));
    put16(pdu, addr);
    put16(pdu, on ? 0xFF00 : 0x0000);
    return pdu;
}

QByteArray RawModbusClient::writeRegister(quint16 addr, quint16 value)
{
    QByteArray pdu(1, static_cast<char>(0x06));
    put16(pdu, addr);
    put16(pdu, value);
    return pdu;
}

QByteArray RawModbusClient::writeCoils(quint16 addr, const QVector<bool> &bits)
{
    QByteArray pdu(1, static_cast<char>(0x0F));
    put16(pdu, addr);
    put16(pdu, static_cast<quint16>(bits.size()));
    const int nBytes = static_cast<int>((bits.size() + 7) / 8);
    pdu.append(static_cast<char>(nBytes));
    QByteArray data(nBytes, '\0');
    for (int i = 0; i < bits.size(); ++i) {
        if (bits[i])
            data[i / 8] = static_cast<char>(static_cast<quint8>(data[i / 8]) | (1u << (i % 8)));
    }
    pdu.append(data);
    return pdu;
}

QByteArray RawModbusClient::writeRegisters(quint16 addr, const QVector<quint16> &values)
{
    QByteArray pdu(1, static_cast<char>(0x10));
    put16(pdu, addr);
    put16(pdu, static_cast<quint16>(values.size()));
    pdu.append(static_cast<char>(values.size() * 2));
    for (quint16 v : values)
        put16(pdu, v);
    return pdu;
}

QVector<quint16> RawModbusClient::floatRegisters(float value)
{
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    return {static_cast<quint16>(bits >> 16), static_cast<quint16>(bits & 0xFFFFu)};
}

float RawModbusClient::registersToFloat(quint16 hi, quint16 lo)
{
    const std::uint32_t bits = (static_cast<std::uint32_t>(hi) << 16) | lo;
    float value = 0.0f;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

QVector<quint16> RawModbusClient::replyRegisters(const QByteArray &replyPdu)
{
    if (replyPdu.size() < 2)
        return {};
    const quint8 fc = static_cast<quint8>(replyPdu[0]);
    if ((fc != 0x03 && fc != 0x04))
        return {};
    const int n = static_cast<quint8>(replyPdu[1]);
    if (n % 2 != 0 || replyPdu.size() != 2 + n)
        return {};
    QVector<quint16> out;
    for (int i = 0; i < n; i += 2)
        out.append(get16(replyPdu, 2 + i));
    return out;
}

int RawModbusClient::exceptionCode(const QByteArray &replyPdu)
{
    if (replyPdu.size() == 2 && (static_cast<quint8>(replyPdu[0]) & 0x80))
        return static_cast<quint8>(replyPdu[1]);
    return 0;
}

} // namespace mbtest
