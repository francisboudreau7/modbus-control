#include "ServerLoop.h"

#include "RequestLog.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <modbus.h>

#include <QSet>
#include <QTime>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <random>
#include <thread>
#include <vector>

namespace mbsim {

namespace {

using Clock = std::chrono::steady_clock;

#ifdef _WIN32
using NativeSocket = SOCKET;
#else
using NativeSocket = int;
#endif

constexpr int kMaxClients = 60; // select() on Windows is limited to FD_SETSIZE (64) sockets

NativeSocket native(int fd)
{
    return static_cast<NativeSocket>(fd);
}

void closeSocket(int fd)
{
#ifdef _WIN32
    ::closesocket(native(fd));
#else
    ::close(fd);
#endif
}

/// Reads and throws away `count` bytes from the socket, waiting at most ~250 ms in total for
/// them. False when they could not be read (peer closed, error or timeout).
bool discardBytes(int fd, int count)
{
    unsigned char buffer[260];
    int waitedMs = 0;
    while (count > 0) {
        fd_set readSet;
        FD_ZERO(&readSet);
        FD_SET(native(fd), &readSet);
        timeval timeout {};
        timeout.tv_usec = 50 * 1000;
        const int ready = ::select(fd + 1, &readSet, nullptr, nullptr, &timeout);
        if (ready < 0) {
            return false;
        }
        if (ready == 0) {
            waitedMs += 50;
            if (waitedMs >= 250) {
                return false;
            }
            continue;
        }
        const int n = ::recv(native(fd), reinterpret_cast<char *>(buffer),
                             std::min(count, static_cast<int>(sizeof(buffer))), 0);
        if (n <= 0) {
            return false;
        }
        count -= n;
    }
    return true;
}

unsigned be16(const unsigned char *p)
{
    return (unsigned(p[0]) << 8) | unsigned(p[1]);
}

/// Addresses first..first + count - 1 of one area, as touched by a request.
struct Access
{
    RegisterArea area = RegisterArea::Holding;
    unsigned first = 0;
    unsigned count = 0;
    bool write = false;
};

/// What a request that passed preflightException() reads and writes: up to two ranges.
/// `pdu` points after the function code.
int requestAccesses(unsigned fc, const unsigned char *pdu, int pduLen, Access (&out)[2])
{
    if (pduLen < 4) {
        return 0; // no address (report slave id)
    }
    const unsigned first = be16(pdu);
    const unsigned second = be16(pdu + 2);
    switch (fc) {
    case MODBUS_FC_READ_COILS:
        out[0] = {RegisterArea::Coil, first, second, false};
        return 1;
    case MODBUS_FC_READ_DISCRETE_INPUTS:
        out[0] = {RegisterArea::Discrete, first, second, false};
        return 1;
    case MODBUS_FC_READ_HOLDING_REGISTERS:
        out[0] = {RegisterArea::Holding, first, second, false};
        return 1;
    case MODBUS_FC_READ_INPUT_REGISTERS:
        out[0] = {RegisterArea::Input, first, second, false};
        return 1;
    case MODBUS_FC_WRITE_SINGLE_COIL:
        out[0] = {RegisterArea::Coil, first, 1, true};
        return 1;
    case MODBUS_FC_WRITE_SINGLE_REGISTER:
    case MODBUS_FC_MASK_WRITE_REGISTER:
        out[0] = {RegisterArea::Holding, first, 1, true};
        return 1;
    case MODBUS_FC_WRITE_MULTIPLE_COILS:
        out[0] = {RegisterArea::Coil, first, second, true};
        return 1;
    case MODBUS_FC_WRITE_MULTIPLE_REGISTERS:
        out[0] = {RegisterArea::Holding, first, second, true};
        return 1;
    case MODBUS_FC_WRITE_AND_READ_REGISTERS:
        if (pduLen < 8) {
            return 0;
        }
        out[0] = {RegisterArea::Holding, first, second, false};
        out[1] = {RegisterArea::Holding, be16(pdu + 4), be16(pdu + 6), true};
        return 2;
    default:
        return 0;
    }
}

unsigned areaSize(const ServerConfig &config, RegisterArea area)
{
    switch (area) {
    case RegisterArea::Holding:
        return unsigned(config.holdingCount);
    case RegisterArea::Input:
        return unsigned(config.inputCount);
    case RegisterArea::Coil:
        return unsigned(config.coilCount);
    case RegisterArea::Discrete:
        return unsigned(config.discreteCount);
    }
    return 0;
}

bool addressExists(const ServerConfig &config, RegisterArea area, unsigned address)
{
    return address < areaSize(config, area)
        && std::none_of(config.holes.cbegin(), config.holes.cend(), [area, address](const AddressHole &hole) {
               return hole.area == area && address >= hole.from && address <= hole.to;
           });
}

/// Why a range does not exist as a whole, or an empty string when it does.
QByteArray missingReason(const ServerConfig &config, const Access &access)
{
    const unsigned last = access.first + access.count - 1;
    const AddressHole *lowest = nullptr;
    for (const AddressHole &hole : config.holes) {
        if (hole.area == access.area && access.first <= hole.to && last >= hole.from
            && (!lowest || hole.from < lowest->from)) {
            lowest = &hole;
        }
    }
    if (lowest) {
        return "touches missing addresses " + QByteArray::number(lowest->from) + '-' + QByteArray::number(lowest->to);
    }
    const unsigned size = areaSize(config, access.area);
    if (last >= size) {
        return "goes past the last address (" + QByteArray::number(size - 1) + ')';
    }
    return {};
}

/// Answers a request that touches missing addresses as if they held 0 / OFF: libmodbus replies
/// from a temporary mapping of just the requested addresses, then what was written to existing
/// addresses is copied back. `query` is changed. False when the reply could not be sent.
bool replyWithZeros(modbus_t *ctx, unsigned char *query, int length, const Access *accesses, int count,
                    const ServerConfig &config, modbus_mapping_t *real)
{
    const RegisterArea area = accesses[0].area;
    unsigned lo = accesses[0].first;
    unsigned hi = accesses[0].first + accesses[0].count; // one past the last
    for (int i = 1; i < count; ++i) {
        lo = std::min(lo, accesses[i].first);
        hi = std::max(hi, accesses[i].first + accesses[i].count);
    }
    const unsigned size = hi - lo;
    auto sizeIn = [area, size](RegisterArea a) { return a == area ? size : 0u; };
    auto startIn = [area, lo](RegisterArea a) { return a == area ? lo : 0u; };
    modbus_mapping_t *part = modbus_mapping_new_start_address(
        startIn(RegisterArea::Coil), sizeIn(RegisterArea::Coil), startIn(RegisterArea::Discrete),
        sizeIn(RegisterArea::Discrete), startIn(RegisterArea::Holding), sizeIn(RegisterArea::Holding),
        startIn(RegisterArea::Input), sizeIn(RegisterArea::Input));
    if (!part) {
        return false;
    }

    auto copy = [area](modbus_mapping_t *from, unsigned fromIndex, modbus_mapping_t *to, unsigned toIndex) {
        switch (area) {
        case RegisterArea::Holding:
            to->tab_registers[toIndex] = from->tab_registers[fromIndex];
            break;
        case RegisterArea::Input:
            to->tab_input_registers[toIndex] = from->tab_input_registers[fromIndex];
            break;
        case RegisterArea::Coil:
            to->tab_bits[toIndex] = from->tab_bits[fromIndex];
            break;
        case RegisterArea::Discrete:
            to->tab_input_bits[toIndex] = from->tab_input_bits[fromIndex];
            break;
        }
    };
    for (unsigned address = lo; address < hi; ++address) {
        if (addressExists(config, area, address)) {
            copy(real, address, part, address - lo);
        }
    }

    // FC23 writes before it reads: a value sent to a missing address must not be read back.
    const int hl = modbus_get_header_length(ctx);
    if (query[hl] == MODBUS_FC_WRITE_AND_READ_REGISTERS) {
        const Access &write = accesses[1];
        unsigned char *data = query + hl + 10;
        for (unsigned i = 0; i < write.count; ++i) {
            if (!addressExists(config, area, write.first + i)) {
                data[2 * i] = 0;
                data[2 * i + 1] = 0;
            }
        }
    }

    const bool sent = modbus_reply(ctx, query, length, part) != -1;
    for (int i = 0; i < count; ++i) {
        if (!accesses[i].write) {
            continue;
        }
        for (unsigned address = accesses[i].first; address < accesses[i].first + accesses[i].count; ++address) {
            if (addressExists(config, area, address)) {
                copy(part, address - lo, real, address);
            }
        }
    }
    modbus_mapping_free(part);
    return sent;
}

/// Exception that a request must get without libmodbus' help (0 = let libmodbus answer). For an
/// illegal number of values and for an unknown function libmodbus replies only after sleeping its
/// 500 ms response timeout and flushing the socket (it blocks this single-threaded server and
/// drops the client's next requests), so these are answered here. `pdu` points after the function
/// code, `pduLen` bytes.
int preflightException(unsigned fc, const unsigned char *pdu, int pduLen)
{
    switch (fc) {
    case MODBUS_FC_READ_COILS:
    case MODBUS_FC_READ_DISCRETE_INPUTS: {
        const unsigned count = pduLen >= 4 ? be16(pdu + 2) : 0;
        return (count < 1 || count > MODBUS_MAX_READ_BITS) ? MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE : 0;
    }
    case MODBUS_FC_READ_HOLDING_REGISTERS:
    case MODBUS_FC_READ_INPUT_REGISTERS: {
        const unsigned count = pduLen >= 4 ? be16(pdu + 2) : 0;
        return (count < 1 || count > MODBUS_MAX_READ_REGISTERS) ? MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE : 0;
    }
    case MODBUS_FC_WRITE_MULTIPLE_COILS: {
        const unsigned count = pduLen >= 5 ? be16(pdu + 2) : 0;
        const unsigned bytes = pduLen >= 5 ? pdu[4] : 0;
        return (count < 1 || count > MODBUS_MAX_WRITE_BITS || bytes * 8 < count) ? MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE : 0;
    }
    case MODBUS_FC_WRITE_MULTIPLE_REGISTERS: {
        const unsigned count = pduLen >= 5 ? be16(pdu + 2) : 0;
        const unsigned bytes = pduLen >= 5 ? pdu[4] : 0;
        return (count < 1 || count > MODBUS_MAX_WRITE_REGISTERS || bytes != count * 2) ? MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE : 0;
    }
    case MODBUS_FC_WRITE_AND_READ_REGISTERS: {
        if (pduLen < 9) {
            return MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
        }
        const unsigned readCount = be16(pdu + 2);
        const unsigned writeCount = be16(pdu + 6);
        const unsigned bytes = pdu[8];
        return (writeCount < 1 || writeCount > MODBUS_MAX_WR_WRITE_REGISTERS || readCount < 1
                || readCount > MODBUS_MAX_WR_READ_REGISTERS || bytes != writeCount * 2)
            ? MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE
            : 0;
    }
    case MODBUS_FC_WRITE_SINGLE_COIL:
    case MODBUS_FC_WRITE_SINGLE_REGISTER:
    case MODBUS_FC_MASK_WRITE_REGISTER:
    case MODBUS_FC_REPORT_SLAVE_ID:
        return 0;
    default:
        return MODBUS_EXCEPTION_ILLEGAL_FUNCTION;
    }
}

/// True when registers [first, first + count) contain exactly one register of a 32-bit pair
/// (a pair is p and p + 1 for each p in `pairStarts`).
bool splitsPair(const QSet<unsigned> &pairStarts, unsigned first, unsigned count)
{
    if (count == 0) {
        return false;
    }
    const unsigned last = first + count - 1;
    // The pair (first - 1, first) starts before the range; the pair (last, last + 1) ends after it.
    return (first > 0 && pairStarts.contains(first - 1)) || pairStarts.contains(last);
}

/// strict32Bit check for one request: `pdu` points after the function code. Covers FC03, FC04,
/// FC06 and FC16; other function codes are never refused.
bool splitsRequest(unsigned fc, const unsigned char *pdu, int pduLen, const QSet<unsigned> &holdingPairs,
                   const QSet<unsigned> &inputPairs)
{
    switch (fc) {
    case MODBUS_FC_READ_HOLDING_REGISTERS:
        return pduLen >= 4 && splitsPair(holdingPairs, be16(pdu), be16(pdu + 2));
    case MODBUS_FC_READ_INPUT_REGISTERS:
        return pduLen >= 4 && splitsPair(inputPairs, be16(pdu), be16(pdu + 2));
    case MODBUS_FC_WRITE_SINGLE_REGISTER:
        return pduLen >= 4 && splitsPair(holdingPairs, be16(pdu), 1);
    case MODBUS_FC_WRITE_MULTIPLE_REGISTERS:
        return pduLen >= 4 && splitsPair(holdingPairs, be16(pdu), be16(pdu + 2));
    default:
        return false;
    }
}

} // namespace

ServerLoop::ServerLoop(const ServerConfig &config)
    : m_config(config)
{
}

ServerLoop::~ServerLoop()
{
    shutdown();
}

quint16 ServerLoop::boundPort() const
{
    return m_boundPort;
}

void ServerLoop::shutdown()
{
    for (const int fd : std::as_const(m_clients)) {
        closeSocket(fd);
    }
    m_clients.clear();
    if (m_listenSocket != -1) {
        closeSocket(m_listenSocket);
        m_listenSocket = -1;
    }
    if (m_ctx) {
        modbus_free(m_ctx);
        m_ctx = nullptr;
    }
    if (m_mapping) {
        modbus_mapping_free(m_mapping);
        m_mapping = nullptr;
    }
    m_boundPort = 0;
}

bool ServerLoop::start(QString *error)
{
    auto fail = [this, error](const QString &message) {
        if (error) {
            *error = message;
        }
        shutdown();
        return false;
    };

    if (m_ctx) {
        return fail(QStringLiteral("server already started"));
    }

    // libmodbus calls WSAStartup itself (in modbus_tcp_listen / modbus_tcp_accept).
    const QByteArray host = m_config.host.toLatin1();
    const bool anyHost = host.isEmpty() || host == "0.0.0.0";
    m_ctx = modbus_new_tcp(anyHost ? nullptr : host.constData(), m_config.port);
    if (!m_ctx) {
        return fail(QStringLiteral("modbus_new_tcp failed: %1").arg(QString::fromLocal8Bit(modbus_strerror(errno))));
    }
    if (modbus_set_slave(m_ctx, m_config.unitId) == -1) {
        return fail(QStringLiteral("invalid unit id %1: %2")
                        .arg(m_config.unitId)
                        .arg(QString::fromLocal8Bit(modbus_strerror(errno))));
    }

    m_mapping = modbus_mapping_new_start_address(0, m_config.coilCount, 0, m_config.discreteCount, 0,
                                                 m_config.holdingCount, 0, m_config.inputCount);
    if (!m_mapping) {
        return fail(QStringLiteral("cannot allocate register mapping: %1")
                        .arg(QString::fromLocal8Bit(modbus_strerror(errno))));
    }

    // Initial holding values; the config parser has checked that they fit holdingCount.
    m_holdingPairs.clear();
    m_inputPairs.clear();
    for (const HoldingValue &entry : std::as_const(m_config.holdingValues)) {
        quint16 regs[2] = {0, 0};
        encodeRegisters(entry.value, entry.format, entry.byteOrder, regs);
        m_mapping->tab_registers[entry.address] = regs[0];
        if (registerCount(entry.format) == 2) {
            m_mapping->tab_registers[entry.address + 1] = regs[1];
            m_holdingPairs.insert(entry.address);
        }
    }
    for (const quint16 coil : std::as_const(m_config.coilsOn)) {
        m_mapping->tab_bits[coil] = 1;
    }
    for (const SignalBinding &binding : std::as_const(m_config.signalBindings)) {
        if (registerCount(binding.format) == 2) {
            m_inputPairs.insert(binding.inputAddress);
        }
    }
    for (const quint16 address : std::as_const(m_config.holdingPairs)) {
        m_holdingPairs.insert(address);
    }
    for (const quint16 address : std::as_const(m_config.inputPairs)) {
        m_inputPairs.insert(address);
    }

#ifdef _WIN32
    // libmodbus sets SO_REUSEADDR, which on Windows lets a second process bind the same
    // port silently. Probe with an exclusive bind first so "port in use" is reported.
    if (m_config.port != 0) {
        WSADATA wsaData;
        if (WSAStartup(MAKEWORD(2, 2), &wsaData) == 0) {
            const SOCKET probe = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            if (probe != INVALID_SOCKET) {
                const BOOL exclusive = TRUE;
                ::setsockopt(probe, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char *>(&exclusive),
                             sizeof(exclusive));
                sockaddr_in probeAddr {};
                probeAddr.sin_family = AF_INET;
                probeAddr.sin_port = htons(m_config.port);
                bool addrOk = true;
                if (anyHost) {
                    probeAddr.sin_addr.s_addr = htonl(INADDR_ANY);
                } else {
                    addrOk = ::inet_pton(AF_INET, host.constData(), &probeAddr.sin_addr) == 1;
                }
                const bool inUse = addrOk
                    && ::bind(probe, reinterpret_cast<sockaddr *>(&probeAddr), sizeof(probeAddr)) == SOCKET_ERROR
                    && WSAGetLastError() == WSAEADDRINUSE;
                ::closesocket(probe);
                if (inUse) {
                    WSACleanup();
                    return fail(QStringLiteral("cannot listen on %1:%2: port already in use")
                                    .arg(m_config.host)
                                    .arg(m_config.port));
                }
            }
            WSACleanup();
        }
    }
#endif

    m_listenSocket = modbus_tcp_listen(m_ctx, 16);
    if (m_listenSocket == -1) {
        return fail(QStringLiteral("cannot listen on %1:%2 (port in use or invalid address?): %3")
                        .arg(m_config.host)
                        .arg(m_config.port)
                        .arg(QString::fromLocal8Bit(modbus_strerror(errno))));
    }

    sockaddr_in addr {};
    socklen_t len = sizeof(addr);
    if (::getsockname(native(m_listenSocket), reinterpret_cast<sockaddr *>(&addr), &len) != 0) {
        return fail(QStringLiteral("getsockname failed"));
    }
    m_boundPort = ntohs(addr.sin_port);

    m_generators.clear();
    quint32 seed = 1;
    for (const SignalBinding &binding : std::as_const(m_config.signalBindings)) {
        m_generators.append(SignalGenerator(binding.params, seed++));
    }
    return true;
}

void ServerLoop::tick(double t, double dt)
{
    for (qsizetype i = 0; i < m_generators.size(); ++i) {
        const SignalBinding &binding = m_config.signalBindings.at(i);
        quint16 input = 0;
        if (binding.params.kind == SignalKind::Lag) {
            input = m_mapping->tab_registers[binding.params.sourceAddress];
        }
        const double value = m_generators[i].nextValue(t, dt, input);

        quint16 regs[2] = {0, 0};
        if (binding.params.kind == SignalKind::Counter && binding.format == RegisterFormat::Int16) {
            // The counter is a raw uint16 that wraps at 65535; the int16 encoding would clamp it at 32767.
            regs[0] = static_cast<quint16>(value);
        } else {
            encodeRegisters(value, binding.format, binding.byteOrder, regs);
        }
        m_mapping->tab_input_registers[binding.inputAddress] = regs[0];
        if (registerCount(binding.format) == 2) {
            m_mapping->tab_input_registers[binding.inputAddress + 1] = regs[1];
        }
    }

    for (const BitBinding &binding : std::as_const(m_config.bitBindings)) {
        bool on = false;
        if (binding.kind == BitBinding::Kind::Echo) {
            on = m_mapping->tab_bits[binding.coil] != 0;
        } else {
            on = std::fmod(t, binding.periodS) < binding.periodS / 2.0;
        }
        m_mapping->tab_input_bits[binding.discreteAddress] = on ? 1 : 0;
    }
}

void ServerLoop::closeClient(int fd, const char *why)
{
    closeSocket(fd);
    m_clients.removeOne(fd);
    if (m_config.verbose) {
        std::printf("[%d] disconnected (%s)\n", fd, why);
        std::fflush(stdout);
    }
}

void ServerLoop::logRequest(int fd, const unsigned char *query, int length)
{
    const int hl = modbus_get_header_length(m_ctx);
    if (length < hl + 1) {
        return;
    }
    const unsigned unit = query[hl - 1];
    const unsigned fc = query[hl];
    const unsigned char *pdu = query + hl + 1; // after function code
    const int pduLen = length - hl - 1;
    const QByteArray stamp = QTime::currentTime().toString(QStringLiteral("HH:mm:ss.zzz")).toLatin1();
    std::printf("%s %s\n", stamp.constData(), describeRequest(fd, unit, fc, pdu, pduLen).c_str());

    // A client that writes a 32-bit value as two FC06 requests: decode a consecutive pair together.
    if (fc == MODBUS_FC_WRITE_SINGLE_REGISTER && pduLen >= 4) {
        const unsigned addr = (unsigned(pdu[0]) << 8) | pdu[1];
        const quint16 value = quint16((unsigned(pdu[2]) << 8) | pdu[3]);
        const auto last = m_lastSingleWrite.constFind(fd);
        if (last != m_lastSingleWrite.constEnd() && addr == last->first + 1) {
            std::printf("%s [%d]   FC06 pair addr=%u-%u values=0x%04X,0x%04X | %s\n", stamp.constData(), fd,
                        last->first, addr, unsigned(last->second), unsigned(value),
                        describe32(last->second, value).c_str());
            m_lastSingleWrite.remove(fd);
        } else {
            m_lastSingleWrite.insert(fd, {addr, value});
        }
    } else if (isWriteFunction(fc)) {
        m_lastSingleWrite.remove(fd);
    }
    std::fflush(stdout);
}

int ServerLoop::run(const std::atomic<bool> &stop)
{
    if (!m_ctx || !m_mapping || m_listenSocket == -1) {
        return 1;
    }

    std::mt19937 rng(static_cast<std::mt19937::result_type>(Clock::now().time_since_epoch().count()));
    std::uniform_real_distribution<double> uniform(0.0, 100.0);

    const auto tickPeriod = std::chrono::milliseconds(std::max(1, m_config.tickMs));
    const auto startTime = Clock::now();
    auto lastTick = startTime;
    tick(0.0, 0.0);
    auto nextTick = startTime + tickPeriod;

    std::vector<unsigned char> query(MODBUS_TCP_MAX_ADU_LENGTH);

    while (!stop.load()) {
        auto now = Clock::now();
        if (now >= nextTick) {
            const double t = std::chrono::duration<double>(now - startTime).count();
            const double dt = std::chrono::duration<double>(now - lastTick).count();
            tick(t, dt);
            lastTick = now;
            nextTick = now + tickPeriod;
        }

        fd_set readSet;
        FD_ZERO(&readSet);
        FD_SET(native(m_listenSocket), &readSet);
        int maxFd = m_listenSocket;
        for (const int fd : std::as_const(m_clients)) {
            FD_SET(native(fd), &readSet);
            maxFd = std::max(maxFd, fd);
        }

        now = Clock::now();
        auto wait = nextTick > now ? std::chrono::duration_cast<std::chrono::microseconds>(nextTick - now)
                                   : std::chrono::microseconds(0);
        wait = std::min<std::chrono::microseconds>(wait, tickPeriod);
        timeval timeout {};
        timeout.tv_sec = static_cast<long>(wait.count() / 1000000);
        timeout.tv_usec = static_cast<long>(wait.count() % 1000000);

        const int ready = ::select(maxFd + 1, &readSet, nullptr, nullptr, &timeout);
        if (ready <= 0) {
            continue; // timeout (tick due) or interrupted
        }

        if (FD_ISSET(native(m_listenSocket), &readSet)) {
            int listenSocket = m_listenSocket;
            const int fd = modbus_tcp_accept(m_ctx, &listenSocket);
            if (fd >= 0) {
                if (m_clients.size() >= kMaxClients) {
                    closeSocket(fd);
                } else {
                    m_clients.append(fd);
                    if (m_config.verbose) {
                        std::printf("[%d] connected\n", fd);
                        std::fflush(stdout);
                    }
                }
            }
        }

        const QList<int> clients = m_clients; // copy: closeClient mutates the list
        for (const int fd : clients) {
            if (!FD_ISSET(native(fd), &readSet)) {
                continue;
            }
            modbus_set_socket(m_ctx, fd);
            const int rc = modbus_receive(m_ctx, query.data());
            if (rc == -1) {
                closeClient(fd, "closed or error");
                continue;
            }
            if (rc == 0) {
                continue; // request for another unit id
            }

            // Frame hygiene. libmodbus frames a request by its function code and ignores the MBAP
            // length, and echoes the protocol id and answers codes >= 0x80 with a normal-looking
            // function code: only protocol id 0 and real function codes are accepted, and the bytes
            // of the request that libmodbus did not consume are dropped (else they would be parsed
            // as the next request).
            const int frameHeader = modbus_get_header_length(m_ctx);
            if (rc > frameHeader) {
                const unsigned frameFc = query[static_cast<size_t>(frameHeader)];
                const int mbapLength = (int(query[4]) << 8) | int(query[5]);
                const int expected = 6 + mbapLength;
                if (query[2] != 0 || query[3] != 0) {
                    closeClient(fd, "protocol id is not 0");
                    continue;
                }
                if (frameFc >= 0x80) {
                    closeClient(fd, "function code with the exception bit set");
                    continue;
                }
                if (mbapLength < 2 || expected > MODBUS_TCP_MAX_ADU_LENGTH || expected < rc) {
                    closeClient(fd, "invalid MBAP length");
                    continue;
                }
                if (expected > rc && !discardBytes(fd, expected - rc)) {
                    closeClient(fd, "incomplete request");
                    continue;
                }
            }
            if (m_config.verbose
                || (m_config.logWrites && rc > modbus_get_header_length(m_ctx)
                    && isWriteFunction(query[modbus_get_header_length(m_ctx)]))) {
                logRequest(fd, query.data(), rc);
            }
            if (m_config.delayMs > 0) {
                const auto until = Clock::now() + std::chrono::milliseconds(m_config.delayMs);
                while (!stop.load()) {
                    const auto remaining = until - Clock::now();
                    if (remaining <= Clock::duration::zero()) {
                        break;
                    }
                    std::this_thread::sleep_for(std::min<Clock::duration>(std::chrono::milliseconds(20), remaining));
                }
            }
            if (m_config.dropPercent > 0 && uniform(rng) < m_config.dropPercent) {
                closeClient(fd, "fault injection: dropped");
                continue;
            }
            const int hl = modbus_get_header_length(m_ctx);
            // Order of the checks: malformed request and count limits (exception 3), then addresses,
            // then split 32-bit values.
            Access accesses[2];
            int accessCount = 0;
            if (rc > hl) {
                const unsigned fc = query[static_cast<size_t>(hl)];
                const unsigned char *pdu = query.data() + hl + 1;
                const int exception = preflightException(fc, pdu, rc - hl - 1);
                if (exception != 0) {
                    if (modbus_reply_exception(m_ctx, query.data(), static_cast<unsigned>(exception)) == -1) {
                        closeClient(fd, "reply failed");
                    }
                    continue;
                }
                accessCount = requestAccesses(fc, pdu, rc - hl - 1, accesses);
            }

            // Reads longer than the device allows. Only the first range of a request is a read.
            if (accessCount > 0 && !accesses[0].write) {
                const bool bits = accesses[0].area == RegisterArea::Coil || accesses[0].area == RegisterArea::Discrete;
                const int limit = bits ? m_config.maxReadBits : m_config.maxReadRegisters;
                if (accesses[0].count > unsigned(limit)) {
                    std::printf("[%d]   refused: illegal data value (exception 3), longer than %s (%d)\n", fd,
                                bits ? "maxReadBits" : "maxReadRegisters", limit);
                    std::fflush(stdout);
                    if (modbus_reply_exception(m_ctx, query.data(), MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE) == -1) {
                        closeClient(fd, "reply failed");
                    }
                    continue;
                }
            }

            // Missing addresses. Without holes and in exception mode libmodbus refuses what goes
            // past the end of an area by itself.
            bool zeros = false;
            if (!m_config.holes.isEmpty() || m_config.badAddress != BadAddress::Exception) {
                QByteArray reason;
                for (int i = 0; i < accessCount && reason.isEmpty(); ++i) {
                    reason = missingReason(m_config, accesses[i]);
                }
                if (!reason.isEmpty()) {
                    // A coil value that is neither ON nor OFF is malformed, wherever it goes.
                    if (query[static_cast<size_t>(hl)] == MODBUS_FC_WRITE_SINGLE_COIL
                        && be16(query.data() + hl + 3) != 0xFF00u && be16(query.data() + hl + 3) != 0) {
                        if (modbus_reply_exception(m_ctx, query.data(), MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE) == -1) {
                            closeClient(fd, "reply failed");
                        }
                        continue;
                    }
                    if (m_config.badAddress == BadAddress::Silent) {
                        std::printf("[%d]   refused: silent: no reply, %s\n", fd, reason.constData());
                        std::fflush(stdout);
                        continue;
                    }
                    if (m_config.badAddress == BadAddress::Exception) {
                        std::printf("[%d]   refused: illegal data address (exception 2), %s\n", fd,
                                    reason.constData());
                        std::fflush(stdout);
                        if (modbus_reply_exception(m_ctx, query.data(), MODBUS_EXCEPTION_ILLEGAL_DATA_ADDRESS)
                            == -1) {
                            closeClient(fd, "reply failed");
                        }
                        continue;
                    }
                    zeros = true;
                }
            }

            if (m_config.strict32Bit && rc > hl
                && splitsRequest(query[hl], query.data() + hl + 1, rc - hl - 1, m_holdingPairs, m_inputPairs)) {
                // Refused requests are always noted, even without -v or --log-writes.
                std::printf("[%d]   refused: illegal data address (exception 2), splits a 32-bit value\n", fd);
                std::fflush(stdout);
                if (modbus_reply_exception(m_ctx, query.data(), MODBUS_EXCEPTION_ILLEGAL_DATA_ADDRESS) == -1) {
                    closeClient(fd, "reply failed");
                }
                continue;
            }
            if (zeros) {
                if (!replyWithZeros(m_ctx, query.data(), rc, accesses, accessCount, m_config, m_mapping)) {
                    closeClient(fd, "reply failed");
                }
                continue;
            }
            if (modbus_reply(m_ctx, query.data(), rc, m_mapping) == -1) {
                closeClient(fd, "reply failed");
            }
        }
    }

    shutdown();
    return 0;
}

} // namespace mbsim
