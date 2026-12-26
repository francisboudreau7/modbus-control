#include "ModbusConnection.h"

#include "Frame.h"

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QElapsedTimer>
#include <QStringList>

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <system_error>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#else
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#endif

#include <modbus.h>

namespace mb {

namespace {

/// modbus_strerror() text; the libmodbus-specific codes are translated, the rest (C runtime
/// strerror) is shown as the system gives it.
QString libmodbusText(int err)
{
    switch (err) {
    case EMBXILFUN: return QCoreApplication::translate("mb::ModbusConnection", "Illegal function");
    case EMBXILADD: return QCoreApplication::translate("mb::ModbusConnection", "Illegal data address");
    case EMBXILVAL: return QCoreApplication::translate("mb::ModbusConnection", "Illegal data value");
    case EMBXSFAIL: return QCoreApplication::translate("mb::ModbusConnection", "Slave device or server failure");
    case EMBXACK: return QCoreApplication::translate("mb::ModbusConnection", "Acknowledge");
    case EMBXSBUSY: return QCoreApplication::translate("mb::ModbusConnection", "Slave device or server is busy");
    case EMBXNACK: return QCoreApplication::translate("mb::ModbusConnection", "Negative acknowledge");
    case EMBXMEMPAR: return QCoreApplication::translate("mb::ModbusConnection", "Memory parity error");
    case EMBXGPATH: return QCoreApplication::translate("mb::ModbusConnection", "Gateway path unavailable");
    case EMBXGTAR: return QCoreApplication::translate("mb::ModbusConnection", "Target device failed to respond");
    case EMBBADCRC: return QCoreApplication::translate("mb::ModbusConnection", "Invalid CRC");
    case EMBBADDATA: return QCoreApplication::translate("mb::ModbusConnection", "Invalid data");
    case EMBBADEXC: return QCoreApplication::translate("mb::ModbusConnection", "Invalid exception code");
    case EMBMDATA: return QCoreApplication::translate("mb::ModbusConnection", "Too many data");
    case EMBBADSLAVE: return QCoreApplication::translate("mb::ModbusConnection", "Response not from requested slave");
    default: return QString::fromLocal8Bit(modbus_strerror(err));
    }
}

ModbusResult makeResult(ModbusError error, const QString &message, int exceptionCode = 0)
{
    ModbusResult r;
    r.error = error;
    r.exceptionCode = exceptionCode;
    r.message = message;
    return r;
}

ModbusResult notConnected()
{
    return makeResult(ModbusError::NotConnected, QCoreApplication::translate("mb::ModbusConnection", "Not connected"));
}

ModbusResult invalidArgument(const QString &what)
{
    return makeResult(ModbusError::InvalidArgument, what);
}

/// libmodbus 3.2.0 on Windows does NOT translate Winsock failures (send/recv/select errors) to
/// errno: errno stays stale and only WSAGetLastError() is meaningful. So both are cleared before
/// each libmodbus call and both are captured immediately after a failure.
void clearErrors()
{
    errno = 0;
#ifdef _WIN32
    WSASetLastError(0);
#endif
}

struct LastError
{
    int err;
    int wsa;
};

LastError captureError()
{
    LastError e{errno, 0};
#ifdef _WIN32
    e.wsa = WSAGetLastError();
#endif
    return e;
}

/// Maps a libmodbus failure (captured right after the failing call) to a ModbusResult.
ModbusResult mapError(LastError last)
{
    int err = last.err;
    const int wsa = last.wsa;
#ifdef _WIN32
    // errno untouched by libmodbus: the Winsock error is the truth.
    if (err == 0 && wsa != 0) {
        const QString wtext = QString::fromLocal8Bit(
            std::system_category().message(wsa).c_str());
        switch (wsa) {
        case WSAETIMEDOUT:
            return makeResult(ModbusError::Timeout, wtext);
        case WSAECONNRESET: case WSAECONNABORTED: case WSAENOTCONN: case WSAENOTSOCK:
        case WSAESHUTDOWN: case WSAENETRESET: case WSAENETDOWN: case WSAECONNREFUSED:
        case WSAENETUNREACH: case WSAEHOSTUNREACH:
            return makeResult(ModbusError::ConnectionLost, wtext);
        default:
            return makeResult(ModbusError::Other, wtext);
        }
    }
#else
    Q_UNUSED(wsa)
#endif
    const QString text = libmodbusText(err);
    if (err >= EMBXILFUN && err <= EMBXGTAR) {
        const int code = err - MODBUS_ENOBASE;
        return makeResult(ModbusError::Exception,
                          
                          //: %1 = Modbus exception code number, %2 = its description
                          QCoreApplication::translate("mb::ModbusConnection", "Modbus exception %1: %2").arg(code).arg(text), code);
    }

    if (err == ETIMEDOUT)
        return makeResult(ModbusError::Timeout, text);
    if (err == ECONNRESET || err == ECONNABORTED || err == EPIPE || err == EBADF
        || err == ENOTCONN || err == ECONNREFUSED) {
        return makeResult(ModbusError::ConnectionLost, text);
    }
#ifdef _WIN32
    if (err == WSAETIMEDOUT)
        return makeResult(ModbusError::Timeout, text);
    if (err == WSAECONNRESET || err == WSAECONNABORTED || err == WSAENOTCONN
        || err == WSAENOTSOCK || err == WSAESHUTDOWN || err == WSAENETRESET
        || err == WSAENETDOWN || err == WSAECONNREFUSED) {
        return makeResult(ModbusError::ConnectionLost, text);
    }
#endif
    return makeResult(ModbusError::Other, text);
}

// --- Modbus TCP frames --------------------------------------------------------------------
// A frame is the MBAP header (transaction id, protocol id 0, length, unit id) and the PDU
// (function code and data). The length counts the unit id and the PDU.

constexpr int kLengthEnd = 6;      ///< bytes up to and including the length field
constexpr int kFunctionEnd = 8;    ///< bytes up to and including the function code
constexpr int kMaxFrame = kFunctionEnd + 1 + 255; ///< a read reply with the largest byte count
constexpr int kMaxLateReplies = 32; ///< replies to earlier requests skipped in one exchange
constexpr int kMaxGarbage = 1024;  ///< bytes of a broken reply kept for the frame record

quint16 word(const char *at)
{
    return static_cast<quint16>((static_cast<quint8>(at[0]) << 8) | static_cast<quint8>(at[1]));
}

void appendWord(QByteArray &out, int value)
{
    out.append(static_cast<char>((value >> 8) & 0xFF));
    out.append(static_cast<char>(value & 0xFF));
}

/// Function code and the two 16-bit fields that start every request.
QByteArray requestPdu(int function, int first, int second)
{
    QByteArray pdu;
    pdu.append(static_cast<char>(function));
    appendWord(pdu, first);
    appendWord(pdu, second);
    return pdu;
}

// --- Socket I/O ---------------------------------------------------------------------------
// The socket is the one libmodbus connected; it is non-blocking.

#ifdef _WIN32
SOCKET nativeSocket(int fd)
{
    return static_cast<SOCKET>(fd);
}

bool wouldBlock()
{
    return WSAGetLastError() == WSAEWOULDBLOCK;
}

bool interrupted()
{
    return false;
}

constexpr int kSendFlags = 0;
#else
int nativeSocket(int fd)
{
    return fd;
}

bool wouldBlock()
{
    return errno == EAGAIN || errno == EWOULDBLOCK;
}

bool interrupted()
{
    return errno == EINTR;
}

#ifdef MSG_NOSIGNAL
constexpr int kSendFlags = MSG_NOSIGNAL;
#else
constexpr int kSendFlags = 0;
#endif
#endif

/// Waits until the socket can be read (or written). 1 = ready, 0 = the deadline passed (a ready
/// socket is still reported after it), -1 = error (see captureError()).
int waitForSocket(int fd, bool forWriting, const QDeadlineTimer &deadline)
{
    for (;;) {
        const qint64 us = (std::max<qint64>(deadline.remainingTimeNSecs(), 0) + 999) / 1000;
        timeval tv{};
        tv.tv_sec = static_cast<decltype(tv.tv_sec)>(us / 1000000);
        tv.tv_usec = static_cast<decltype(tv.tv_usec)>(us % 1000000);
        fd_set set;
        FD_ZERO(&set);
        FD_SET(nativeSocket(fd), &set);
        const int rc = ::select(fd + 1, forWriting ? nullptr : &set, forWriting ? &set : nullptr, nullptr, &tv);
        if (rc > 0)
            return 1;
        if (rc == 0) {
            // select() can return some milliseconds early (the clock tick of Windows).
            if (deadline.hasExpired())
                return 0;
            continue;
        }
        if (!interrupted())
            return -1;
    }
}

/// Sends the whole of `data`; `sent` counts the bytes that left, also when it fails.
ModbusResult sendBytes(int fd, const QByteArray &data, int timeoutMs, int &sent)
{
    sent = 0;
    const QDeadlineTimer deadline(timeoutMs, Qt::PreciseTimer);
    while (sent < data.size()) {
        clearErrors();
        const auto rc = ::send(nativeSocket(fd), data.constData() + sent,
                               static_cast<int>(data.size()) - sent, kSendFlags);
        if (rc > 0) {
            sent += static_cast<int>(rc);
            continue;
        }
        if (rc == -1 && interrupted())
            continue;
        if (rc == -1 && wouldBlock()) {
            const int ready = waitForSocket(fd, true, deadline);
            if (ready > 0)
                continue;
            return mapError(ready == 0 ? LastError{ETIMEDOUT, 0} : captureError());
        }
        return mapError(captureError());
    }
    return {};
}

/// Waits for input and reads 1..max bytes; returns how many, or 0 with `failure` set.
int receiveSome(int fd, char *to, int max, const QDeadlineTimer &deadline, ModbusResult &failure)
{
    for (;;) {
        clearErrors();
        const int ready = waitForSocket(fd, false, deadline);
        if (ready <= 0) {
            failure = mapError(ready == 0 ? LastError{ETIMEDOUT, 0} : captureError());
            return 0;
        }
        const auto rc = ::recv(nativeSocket(fd), to, max, 0);
        if (rc > 0)
            return static_cast<int>(rc);
        if (rc == -1 && (wouldBlock() || interrupted()))
            continue;
        // 0 = the other side closed the connection.
        failure = mapError(rc == 0 ? LastError{ECONNRESET, 0} : captureError());
        return 0;
    }
}

/// Appends the input that is already there (not waiting for more).
void takePendingInput(int fd, QByteArray &out)
{
    const QDeadlineTimer now(0);
    ModbusResult ignored;
    char buffer[kMaxFrame];
    while (out.size() < kMaxGarbage) {
        const int n = receiveSome(fd, buffer, static_cast<int>(sizeof(buffer)), now, ignored);
        if (n == 0)
            return;
        out.append(buffer, n);
    }
}

ModbusResult malformed(const QString &reason)
{
    return makeResult(ModbusError::Other,
                      //: %1 = what is wrong with the reply
                      QCoreApplication::translate("mb::ModbusConnection", "Malformed reply: %1").arg(reason));
}

ModbusResult wrongByteCount()
{
    return malformed(QCoreApplication::translate("mb::ModbusConnection", "wrong byte count"));
}

/// Byte count of the right reply to a read request (its PDU).
int expectedByteCount(const QByteArray &request)
{
    const int count = word(request.constData() + 3);
    const bool bits = static_cast<quint8>(request.at(0)) <= MODBUS_FC_READ_DISCRETE_INPUTS;
    return bits ? (count + 7) / 8 : 2 * count;
}

/// Checks the reply PDU against the request PDU (both with the function code first). Ok, the
/// device's exception, or a malformed reply.
ModbusResult checkPdu(const QByteArray &request, const QByteArray &reply)
{
    const int function = static_cast<quint8>(request.at(0));
    const int got = static_cast<quint8>(reply.at(0));
    const auto wrongLength = [] {
        return malformed(QCoreApplication::translate("mb::ModbusConnection", "wrong length"));
    };

    if (got == (function | 0x80)) {
        if (reply.size() != 2)
            return wrongLength();
        const int code = static_cast<quint8>(reply.at(1));
        // The same errno values libmodbus uses, so that the result reads the same.
        return mapError({code < MODBUS_EXCEPTION_MAX ? MODBUS_ENOBASE + code : EMBBADEXC, 0});
    }
    if (got != function)
        return malformed(QCoreApplication::translate("mb::ModbusConnection", "wrong function code"));

    if (function <= MODBUS_FC_READ_INPUT_REGISTERS) {
        const int bytes = expectedByteCount(request);
        if (reply.size() < 2)
            return wrongLength();
        if (static_cast<quint8>(reply.at(1)) != bytes)
            return wrongByteCount();
        if (reply.size() != 2 + bytes)
            return wrongLength();
        return {};
    }

    // Writes: function, address, then the value (FC05/06) or the count (FC15/16) echoed.
    if (reply.size() != 5)
        return wrongLength();
    if (std::memcmp(reply.constData(), request.constData(), 5) != 0) {
        return malformed(
            QCoreApplication::translate("mb::ModbusConnection", "the echo does not match the request"));
    }
    return {};
}

/// What came back for one request.
struct Received {
    QByteArray bytes;       ///< what belongs to the request, or the broken bytes
    bool complete = false;  ///< a whole reply frame arrived
    bool garbled = false;   ///< a bad reply: take the rest of the input with it
    int skipped = 0;        ///< replies with another transaction id that came meanwhile
};

/// Size of a reply frame, from its first `have` bytes: more than `have` while it is not all there
/// (or not yet known), 0 for a function code this client never uses. The length field of the
/// header is not used: some simple devices fill it in wrongly.
int replySize(const char *frame, int have)
{
    if (have < kFunctionEnd)
        return kFunctionEnd;
    const int function = static_cast<quint8>(frame[kFunctionEnd - 1]);
    if (function & 0x80)
        return kFunctionEnd + 1; // the exception code
    switch (function) {
    case MODBUS_FC_READ_COILS:
    case MODBUS_FC_READ_DISCRETE_INPUTS:
    case MODBUS_FC_READ_HOLDING_REGISTERS:
    case MODBUS_FC_READ_INPUT_REGISTERS:
        return kFunctionEnd + 1 + (have > kFunctionEnd ? static_cast<quint8>(frame[kFunctionEnd]) : 0);
    case MODBUS_FC_WRITE_SINGLE_COIL:
    case MODBUS_FC_WRITE_SINGLE_REGISTER:
    case MODBUS_FC_WRITE_MULTIPLE_COILS:
    case MODBUS_FC_WRITE_MULTIPLE_REGISTERS:
        return kFunctionEnd + 4; // address, and value or count
    default:
        return 0;
    }
}

/// Receives and checks the reply to `request` (a whole frame). The first byte must come within
/// `timeoutMs` from now, and then each further piece within `timeoutMs` of the one before.
ModbusResult receiveReply(int fd, const QByteArray &request, int timeoutMs, Received &received,
                          QByteArray &replyPdu)
{
    const QDeadlineTimer replyDeadline(timeoutMs, Qt::PreciseTimer);
    const quint16 transactionId = word(request.constData());
    const QByteArray requestPart = request.mid(kLengthEnd + 1);
    char frame[kMaxFrame];

    for (int late = 0; late <= kMaxLateReplies; ++late) {
        received.skipped = late;
        int have = 0;
        int need = kLengthEnd;
        const auto broken = [&](const ModbusResult &why) {
            received.bytes = QByteArray(frame, have);
            received.garbled = true;
            return why;
        };
        while (have < need) {
            const QDeadlineTimer deadline =
                have == 0 ? replyDeadline : QDeadlineTimer(timeoutMs, Qt::PreciseTimer);
            ModbusResult failure;
            const int n = receiveSome(fd, frame + have, need - have, deadline, failure);
            if (n == 0) {
                const bool ours = have > 0 && (have < 2 || word(frame) == transactionId);
                if (failure.error == ModbusError::Timeout) {
                    // The whole announced frame is there, but it is too short for its function.
                    if (ours && have > kLengthEnd && have == kLengthEnd + word(frame + 4)) {
                        return broken(malformed(
                            QCoreApplication::translate("mb::ModbusConnection", "wrong length")));
                    }
                    if (have == 0 && late > 0) {
                        failure.message = QCoreApplication::translate(
                            "mb::ModbusConnection", "Only replies with another transaction id came");
                    }
                }
                // Keep a partial reply, unless it is seen to answer another request.
                if (ours)
                    received.bytes = QByteArray(frame, have);
                return failure;
            }
            have += n;
            if (have < need)
                continue;
            if (need == kLengthEnd && word(frame + 2) != 0) {
                return broken(malformed(
                    QCoreApplication::translate("mb::ModbusConnection", "wrong protocol id")));
            }
            const int size = replySize(frame, have);
            if (size == 0) {
                return broken(malformed(
                    QCoreApplication::translate("mb::ModbusConnection", "wrong function code")));
            }
            // Not worth waiting for data that is not what was asked for.
            if (have == kFunctionEnd + 1 && word(frame) == transactionId
                && frame[kFunctionEnd - 1] == requestPart.at(0) && size > have
                && size - have != expectedByteCount(requestPart)) {
                return broken(wrongByteCount());
            }
            need = std::max(need, size);
        }
        if (word(frame) != transactionId)
            continue; // the late answer to an earlier request

        received.bytes = QByteArray(frame, need);
        received.complete = true;
        // The unit id is not checked: some devices always answer with their own, and the
        // transaction id already tells which request this answers.
        replyPdu = received.bytes.mid(kLengthEnd + 1);
        const ModbusResult result = checkPdu(requestPart, replyPdu);
        received.garbled = !result.ok() && result.error != ModbusError::Exception;
        return result;
    }
    ModbusResult timeout = mapError({ETIMEDOUT, 0});
    timeout.message = QCoreApplication::translate("mb::ModbusConnection",
                                                  "Only replies with another transaction id came");
    return timeout;
}

/// Parses a dotted-quad IPv4 literal; returns false if invalid.
bool isIPv4Literal(const QString &s)
{
    const QStringList parts = s.split(QLatin1Char('.'));
    if (parts.size() != 4)
        return false;
    for (const QString &p : parts) {
        if (p.isEmpty() || p.size() > 3)
            return false;
        for (const QChar c : p) {
            if (c < QLatin1Char('0') || c > QLatin1Char('9'))
                return false;
        }
        if (p.toInt() > 255)
            return false;
    }
    return true;
}

bool rangeOk(quint16 address, int count)
{
    return count >= 1 && static_cast<int>(address) + count <= 65536;
}

} // namespace

ModbusConnection::~ModbusConnection()
{
    close();
}

void ModbusConnection::close()
{
    if (m_ctx) {
        modbus_close(m_ctx);
        modbus_free(m_ctx);
        m_ctx = nullptr;
    }
}

void ModbusConnection::setFrameObserver(FrameObserver observer)
{
    m_observer = std::move(observer);
}

void ModbusConnection::setOrigin(FrameOrigin origin)
{
    m_origin = origin;
}

void ModbusConnection::flush()
{
    if (m_ctx)
        modbus_flush(m_ctx);
}

ModbusResult ModbusConnection::open(const ConnectionSettings &settings)
{
    close();

    const QString host = settings.host.trimmed();
    if (host.isEmpty())
        return invalidArgument(QCoreApplication::translate("mb::ModbusConnection", "Host must not be empty"));
    if (settings.port < 1) // quint16: 0 is the only invalid value
        return invalidArgument(QCoreApplication::translate("mb::ModbusConnection", "Port must be 1..65535"));
    if (!((settings.unitId >= 0 && settings.unitId <= 247) || settings.unitId == 255))
        return invalidArgument(QCoreApplication::translate("mb::ModbusConnection", "Unit id must be 0..247 or 255"));
    if (settings.timeoutMs < 1)
        return invalidArgument(QCoreApplication::translate("mb::ModbusConnection", "Timeout must be at least 1 ms"));

    // libmodbus only accepts IPv4 literals (inet_pton); name resolution would need QtNetwork.
    QString ip = host;
    if (ip.compare(QLatin1String("localhost"), Qt::CaseInsensitive) == 0)
        ip = QStringLiteral("127.0.0.1");
    if (!isIPv4Literal(ip)) {
        return invalidArgument(
            QCoreApplication::translate("mb::ModbusConnection", "Host must be an IPv4 address (e.g. 192.168.1.10) or 'localhost'"));
    }

    const QByteArray ipBytes = ip.toLatin1();
    modbus_t *ctx = modbus_new_tcp(ipBytes.constData(), settings.port);
    if (!ctx) {
        return makeResult(ModbusError::ConnectFailed,
                          libmodbusText(errno));
    }

    const uint32_t sec = static_cast<uint32_t>(settings.timeoutMs / 1000);
    const uint32_t usec = static_cast<uint32_t>(settings.timeoutMs % 1000) * 1000u;
    const bool configured = modbus_set_slave(ctx, settings.unitId) == 0
        && modbus_set_response_timeout(ctx, sec, usec) == 0
        && modbus_set_byte_timeout(ctx, sec, usec) == 0
        && modbus_set_error_recovery(ctx, MODBUS_ERROR_RECOVERY_NONE) == 0;
    if (!configured) {
        const int err = errno;
        modbus_free(ctx);
        return makeResult(ModbusError::InvalidArgument,
                          libmodbusText(err));
    }

    clearErrors();
    if (modbus_connect(ctx) == -1) {
        const LastError last = captureError();
        QString text = mapError(last).message;
        modbus_free(ctx);
        return makeResult(ModbusError::ConnectFailed, text);
    }

    m_ctx = ctx;
    m_unitId = settings.unitId;
    m_timeoutMs = settings.timeoutMs;
    return {};
}

ModbusResult ModbusConnection::exchange(const QByteArray &pdu, QByteArray &replyPdu)
{
    const int fd = modbus_get_socket(m_ctx);
    // Anything still unread belongs to an earlier request: discard it.
    modbus_flush(m_ctx);

    QByteArray request;
    request.reserve(kLengthEnd + 1 + pdu.size());
    appendWord(request, ++m_transactionId);
    appendWord(request, 0); // protocol id
    appendWord(request, static_cast<int>(pdu.size()) + 1);
    request.append(static_cast<char>(m_unitId));
    request.append(pdu);

    const bool observed = static_cast<bool>(m_observer);
    const QDateTime sentAt = observed ? QDateTime::currentDateTime() : QDateTime();
    QElapsedTimer clock;
    clock.start();

    int sent = 0;
    Received received;
    ModbusResult result = sendBytes(fd, request, m_timeoutMs, sent);
    if (result.ok())
        result = receiveReply(fd, request, m_timeoutMs, received, replyPdu);
    const double elapsedMs = static_cast<double>(clock.nsecsElapsed()) / 1.0e6;

    if (received.garbled) {
        // The next request must start clean; the record shows what else had arrived.
        if (observed)
            takePendingInput(fd, received.bytes);
        modbus_flush(m_ctx);
    }

    if (sent == 0)
        return result;
    ++m_seq;
    if (observed) {
        FrameRecord record;
        record.seq = m_seq;
        record.sentAt = sentAt;
        record.origin = m_origin;
        record.request = request.left(sent);
        record.reply = received.bytes;
        record.replyMs = received.complete ? elapsedMs : -1.0;
        record.result = result;
        record.skippedReplies = received.skipped;
        m_observer(record);
    }
    return result;
}

ModbusResult ModbusConnection::readRegisters(Area area, quint16 address, quint16 count,
                                             QList<quint16> &out)
{
    if (!m_ctx)
        return notConnected();
    if (isBitArea(area) || count == 0 || count > MODBUS_MAX_READ_REGISTERS || !rangeOk(address, count))
        return invalidArgument(QCoreApplication::translate("mb::ModbusConnection", "Invalid register count or address range"));

    const int function = area == Area::InputRegister ? MODBUS_FC_READ_INPUT_REGISTERS
                                                     : MODBUS_FC_READ_HOLDING_REGISTERS;
    QByteArray reply;
    const ModbusResult result = exchange(requestPdu(function, address, count), reply);
    if (!result.ok())
        return result;

    QList<quint16> buf(count);
    for (int i = 0; i < count; ++i)
        buf[i] = word(reply.constData() + 2 + 2 * i);
    out = std::move(buf);
    return {};
}

ModbusResult ModbusConnection::readBits(Area area, quint16 address, quint16 count, QList<quint16> &out)
{
    if (!m_ctx)
        return notConnected();
    if (!isBitArea(area) || count == 0 || count > MODBUS_MAX_READ_BITS || !rangeOk(address, count))
        return invalidArgument(QCoreApplication::translate("mb::ModbusConnection", "Invalid bit count or address range"));

    const int function = area == Area::DiscreteInput ? MODBUS_FC_READ_DISCRETE_INPUTS : MODBUS_FC_READ_COILS;
    QByteArray reply;
    const ModbusResult result = exchange(requestPdu(function, address, count), reply);
    if (!result.ok())
        return result;

    // Eight bits per byte, the lowest address in the lowest bit.
    QList<quint16> buf(count);
    for (int i = 0; i < count; ++i)
        buf[i] = static_cast<quint16>((static_cast<quint8>(reply.at(2 + i / 8)) >> (i % 8)) & 1);
    out = std::move(buf);
    return {};
}

ModbusResult ModbusConnection::writeCoil(quint16 address, bool on)
{
    if (!m_ctx)
        return notConnected();
    QByteArray reply;
    return exchange(requestPdu(MODBUS_FC_WRITE_SINGLE_COIL, address, on ? 0xFF00 : 0), reply);
}

ModbusResult ModbusConnection::writeCoils(quint16 address, const QList<quint16> &values)
{
    if (!m_ctx)
        return notConnected();
    const int n = static_cast<int>(values.size());
    if (n < 1 || n > MODBUS_MAX_WRITE_BITS || !rangeOk(address, n))
        return invalidArgument(QCoreApplication::translate("mb::ModbusConnection", "Invalid coil count or address range"));
    QByteArray bits((n + 7) / 8, '\0');
    for (int i = 0; i < n; ++i) {
        if (values.at(i) != 0)
            bits[i / 8] = static_cast<char>(static_cast<quint8>(bits.at(i / 8)) | (1u << (i % 8)));
    }
    QByteArray pdu = requestPdu(MODBUS_FC_WRITE_MULTIPLE_COILS, address, n);
    pdu.append(static_cast<char>(bits.size()));
    pdu.append(bits);
    QByteArray reply;
    return exchange(pdu, reply);
}

ModbusResult ModbusConnection::writeSingle(quint16 address, quint16 value)
{
    if (!m_ctx)
        return notConnected();
    QByteArray reply;
    return exchange(requestPdu(MODBUS_FC_WRITE_SINGLE_REGISTER, address, value), reply);
}

ModbusResult ModbusConnection::writeMultiple(quint16 address, const QList<quint16> &values)
{
    if (!m_ctx)
        return notConnected();
    const int n = static_cast<int>(values.size());
    if (n < 1 || n > MODBUS_MAX_WRITE_REGISTERS || !rangeOk(address, n))
        return invalidArgument(QCoreApplication::translate("mb::ModbusConnection", "Invalid register count or address range"));
    QByteArray pdu = requestPdu(MODBUS_FC_WRITE_MULTIPLE_REGISTERS, address, n);
    pdu.append(static_cast<char>(2 * n));
    for (const quint16 v : values)
        appendWord(pdu, v);
    QByteArray reply;
    return exchange(pdu, reply);
}

} // namespace mb
