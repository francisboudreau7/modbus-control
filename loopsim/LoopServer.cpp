#include "LoopServer.h"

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

#include <QByteArray>
#include <QCoreApplication>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace mbloop {

namespace {

#ifdef _WIN32
using NativeSocket = SOCKET;
#else
using NativeSocket = int;
#endif

constexpr int kMaxClients = 60;  // select() on Windows is limited to FD_SETSIZE (64) sockets
constexpr int kHoldingBase = 8;  // SP (0-1), OUT (2-3), relay d (4-5), relay h (6-7)
constexpr int kHoldingMax = 14;  // + three disturbance slots (8-13)
constexpr int kInputCount = 4;   // PV (0-1), valve position (2-3)
constexpr int kCoilCount = 2;    // coil 0: Auto (OFF) / Manual (ON); coil 1: relay test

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

/// float32 ABCD: high word first.
void encodeFloat(float value, quint16 *regs)
{
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    regs[0] = static_cast<quint16>(bits >> 16);
    regs[1] = static_cast<quint16>(bits & 0xFFFFu);
}

float decodeFloat(const unsigned char *bytes)
{
    const std::uint32_t bits = (std::uint32_t(bytes[0]) << 24) | (std::uint32_t(bytes[1]) << 16)
        | (std::uint32_t(bytes[2]) << 8) | std::uint32_t(bytes[3]);
    float value = 0.0f;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

bool validPair(unsigned address, unsigned count, unsigned registers)
{
    return address % 2 == 0 && count >= 2 && count % 2 == 0 && address + count <= registers;
}

/// What a request is checked against (a snapshot of the configuration, taken under the lock).
struct Config {
    unsigned holdingCount = kHoldingBase; ///< holding registers served: 8 + 2 per enabled slot
    std::array<LoopServer::DisturbanceSlot, 3> slotList{};
    unsigned generation = 0; ///< LoopServer's slot configuration this snapshot was taken from
};

/// Result of checking one request before libmodbus answers it.
struct Verdict {
    int exception = 0; ///< 0 = ok, else a Modbus exception code to send
    bool spWrite = false;
    float sp = 0.0f;
    bool outWrite = false;
    float out = 0.0f;
    bool modeWrite = false;
    bool manual = false;
    bool relayWrite = false;
    bool relayOn = false;
    bool dWrite = false;
    float d = 0.0f;
    bool hWrite = false;
    float h = 0.0f;
    std::array<bool, 3> distWrite{};
    std::array<float, 3> dist{};
};

/// `pdu` points after the function code, `pduLen` bytes.
Verdict checkRequest(unsigned fc, const unsigned char *pdu, int pduLen, const Config &config)
{
    Verdict v;
    switch (fc) {
    case MODBUS_FC_READ_INPUT_REGISTERS:
        if (pduLen < 4) {
            v.exception = MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
        } else if (!validPair(be16(pdu), be16(pdu + 2), kInputCount)) {
            v.exception = MODBUS_EXCEPTION_ILLEGAL_DATA_ADDRESS;
        }
        break;
    case MODBUS_FC_READ_COILS:
        if (pduLen < 4) {
            v.exception = MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
        } else if (be16(pdu) >= unsigned(kCoilCount) || be16(pdu + 2) != 1) {
            v.exception = MODBUS_EXCEPTION_ILLEGAL_DATA_ADDRESS;
        }
        break;
    case MODBUS_FC_WRITE_SINGLE_COIL:
        if (pduLen < 4) {
            v.exception = MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
        } else if (be16(pdu) >= unsigned(kCoilCount)) {
            v.exception = MODBUS_EXCEPTION_ILLEGAL_DATA_ADDRESS;
        } else if (be16(pdu + 2) != 0xFF00u && be16(pdu + 2) != 0u) {
            v.exception = MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
        } else if (be16(pdu) == 0) {
            v.modeWrite = true;
            v.manual = be16(pdu + 2) == 0xFF00u;
        } else {
            v.relayWrite = true;
            v.relayOn = be16(pdu + 2) == 0xFF00u;
        }
        break;
    case MODBUS_FC_WRITE_MULTIPLE_COILS:
        if (pduLen < 4) {
            v.exception = MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
        } else if (be16(pdu) >= unsigned(kCoilCount) || be16(pdu + 2) != 1) {
            v.exception = MODBUS_EXCEPTION_ILLEGAL_DATA_ADDRESS;
        } else if (pduLen < 6 || pdu[4] != 1) {
            v.exception = MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
        } else if (be16(pdu) == 0) {
            v.modeWrite = true;
            v.manual = (pdu[5] & 1u) != 0;
        } else {
            v.relayWrite = true;
            v.relayOn = (pdu[5] & 1u) != 0;
        }
        break;
    case MODBUS_FC_READ_HOLDING_REGISTERS:
        if (pduLen < 4) {
            v.exception = MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
        } else if (!validPair(be16(pdu), be16(pdu + 2), config.holdingCount)) {
            v.exception = MODBUS_EXCEPTION_ILLEGAL_DATA_ADDRESS;
        }
        break;
    case MODBUS_FC_WRITE_MULTIPLE_REGISTERS: {
        if (pduLen < 4) {
            v.exception = MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
            break;
        }
        const unsigned address = be16(pdu);
        const unsigned count = be16(pdu + 2);
        if (!validPair(address, count, config.holdingCount)) {
            v.exception = MODBUS_EXCEPTION_ILLEGAL_DATA_ADDRESS;
            break;
        }
        if (pduLen < 5 || unsigned(pdu[4]) != count * 2 || pduLen < 5 + int(count) * 2) {
            v.exception = MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
            break;
        }
        const unsigned char *data = pdu + 5;
        for (unsigned i = 0; i < count / 2; ++i) {
            const float value = decodeFloat(data + i * 4);
            const unsigned reg = address + i * 2;
            if (reg >= unsigned(kHoldingBase)) {
                const unsigned slot = (reg - kHoldingBase) / 2;
                const LoopServer::DisturbanceSlot &ds = config.slotList[slot];
                if (!std::isfinite(value) || value < ds.min || value > ds.max) {
                    v.exception = MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
                    return v;
                }
                v.distWrite[slot] = true;
                v.dist[slot] = value;
                continue;
            }
            const float limit = reg == 4 ? 50.0f : (reg == 6 ? 10.0f : 100.0f);
            if (!std::isfinite(value) || value < 0.0f || value > limit) {
                v.exception = MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE;
                return v;
            }
            if (reg == 0) {
                v.spWrite = true;
                v.sp = value;
            } else if (reg == 2) {
                v.outWrite = true;
                v.out = value;
            } else if (reg == 4) {
                v.dWrite = true;
                v.d = value;
            } else {
                v.hWrite = true;
                v.h = value;
            }
        }
        break;
    }
    default:
        v.exception = MODBUS_EXCEPTION_ILLEGAL_DATA_ADDRESS;
        break;
    }
    return v;
}

} // namespace

LoopServer::LoopServer() = default;

LoopServer::~LoopServer()
{
    stop();
}

bool LoopServer::start(const QString &host, quint16 port, QString *error)
{
    auto fail = [this, error](const QString &message) {
        if (error) {
            *error = message;
        }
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
        m_port = 0;
        return false;
    };

    if (m_thread.joinable() || m_ctx) {
        if (error) {
            *error = QCoreApplication::translate("mbloop::LoopServer", "The Modbus server is already running.");
        }
        return false;
    }

    const QByteArray hostBytes = host.toLatin1();
    const bool anyHost = hostBytes.isEmpty() || hostBytes == "0.0.0.0";
    m_ctx = modbus_new_tcp(anyHost ? nullptr : hostBytes.constData(), port);
    if (!m_ctx) {
        return fail(QCoreApplication::translate("mbloop::LoopServer", "Cannot create the Modbus server on %1:%2: %3")
                        .arg(host)
                        .arg(port)
                        .arg(QString::fromLocal8Bit(modbus_strerror(errno))));
    }
    m_mapping = modbus_mapping_new_start_address(0, kCoilCount, 0, 0, 0, kHoldingMax, 0, kInputCount);
    if (!m_mapping) {
        return fail(QCoreApplication::translate("mbloop::LoopServer", "Cannot allocate the register mapping."));
    }

#ifdef _WIN32
    // libmodbus sets SO_REUSEADDR, which on Windows lets a second process bind the same port
    // silently. Probe with an exclusive bind first so "port in use" is reported.
    if (port != 0) {
        WSADATA wsaData;
        if (WSAStartup(MAKEWORD(2, 2), &wsaData) == 0) {
            const SOCKET probe = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            if (probe != INVALID_SOCKET) {
                const BOOL exclusive = TRUE;
                ::setsockopt(probe, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char *>(&exclusive),
                             sizeof(exclusive));
                sockaddr_in probeAddr {};
                probeAddr.sin_family = AF_INET;
                probeAddr.sin_port = htons(port);
                bool addrOk = true;
                if (anyHost) {
                    probeAddr.sin_addr.s_addr = htonl(INADDR_ANY);
                } else {
                    addrOk = ::inet_pton(AF_INET, hostBytes.constData(), &probeAddr.sin_addr) == 1;
                }
                int bindError = 0;
                if (addrOk
                    && ::bind(probe, reinterpret_cast<sockaddr *>(&probeAddr), sizeof(probeAddr)) == SOCKET_ERROR) {
                    bindError = WSAGetLastError();
                }
                ::closesocket(probe);
                // WSAEACCES: the port is held by another process with exclusive rights, or is in
                // an excluded (reserved) range.
                if (bindError == WSAEADDRINUSE) {
                    WSACleanup();
                    return fail(QCoreApplication::translate("mbloop::LoopServer", "Port %1 is already in use.").arg(port));
                }
                if (bindError == WSAEACCES) {
                    WSACleanup();
                    return fail(QCoreApplication::translate("mbloop::LoopServer", "Port %1 is already in use or reserved.").arg(port));
                }
            }
            WSACleanup();
        }
    }
#endif

    m_listenSocket = modbus_tcp_listen(m_ctx, 16);
    if (m_listenSocket == -1) {
        return fail(QCoreApplication::translate("mbloop::LoopServer", "Cannot listen on %1:%2 (port in use or invalid address?): %3")
                        .arg(host)
                        .arg(port)
                        .arg(QString::fromLocal8Bit(modbus_strerror(errno))));
    }

    sockaddr_in addr {};
    socklen_t len = sizeof(addr);
    if (::getsockname(native(m_listenSocket), reinterpret_cast<sockaddr *>(&addr), &len) != 0) {
        return fail(QCoreApplication::translate("mbloop::LoopServer", "getsockname failed."));
    }
    m_port = ntohs(addr.sin_port);
    m_host = host;

    m_stop = false;
    m_clients = 0;
    m_thread = std::thread([this] { run(); });
    return true;
}

void LoopServer::stop()
{
    m_stop = true;
    if (m_thread.joinable()) {
        m_thread.join();
    }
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
    m_clients = 0;
    m_port = 0;
    m_host.clear();
}

quint16 LoopServer::port() const
{
    return m_port;
}

QString LoopServer::host() const
{
    return m_host;
}

int LoopServer::clientCount() const
{
    return m_clients;
}

void LoopServer::publishManual(bool manual)
{
    std::lock_guard lock(m_mutex);
    // A client write not yet taken by the model wins over the model's older value.
    if (!m_writes.modeWritten) {
        m_manual = manual;
    }
}

void LoopServer::publishStem(float stemPct)
{
    std::lock_guard lock(m_mutex);
    m_stem = stemPct;
}

void LoopServer::setDisturbanceSlots(const std::array<DisturbanceSlot, 3> &slotList)
{
    std::lock_guard lock(m_mutex);
    m_slots = slotList;
    ++m_configGeneration;
    // The enabled slots must be contiguous from slot 0: the first disabled one ends the map.
    int enabled = 0;
    while (enabled < 3 && m_slots[static_cast<size_t>(enabled)].enabled)
        ++enabled;
    m_holdingCount = kHoldingBase + 2 * enabled;
}

void LoopServer::publishDisturbances(const std::array<float, 3> &values)
{
    std::lock_guard lock(m_mutex);
    for (size_t i = 0; i < 3; ++i) {
        // A client write not yet taken by the model wins over the model's older value.
        if (!m_writes.disturbanceWritten[i])
            m_dist[i] = values[i];
    }
}

void LoopServer::publishRelay(bool on, float d, float h)
{
    std::lock_guard lock(m_mutex);
    if (!m_writes.relayWritten)
        m_relayOn = on;
    if (!m_writes.relayDWritten)
        m_relayD = d;
    if (!m_writes.relayHWritten)
        m_relayH = h;
}

void LoopServer::publish(float pv, float sp, float out)
{
    std::lock_guard lock(m_mutex);
    m_regs.pv = pv;
    // A client write not yet taken by the model wins over the model's older value.
    if (!m_writes.spWritten) {
        m_regs.sp = sp;
    }
    if (!m_writes.outWritten) {
        m_regs.out = out;
    }
}

LoopServer::Writes LoopServer::takeWrites()
{
    std::lock_guard lock(m_mutex);
    const Writes w = m_writes;
    m_writes = {};
    return w;
}

void LoopServer::run()
{
    std::vector<unsigned char> query(MODBUS_TCP_MAX_ADU_LENGTH);
    std::vector<int> clients;

    auto closeClient = [&](int fd) {
        closeSocket(fd);
        clients.erase(std::remove(clients.begin(), clients.end(), fd), clients.end());
        m_clients = static_cast<int>(clients.size());
    };

    while (!m_stop.load()) {
        fd_set readSet;
        FD_ZERO(&readSet);
        FD_SET(native(m_listenSocket), &readSet);
        int maxFd = m_listenSocket;
        for (const int fd : clients) {
            FD_SET(native(fd), &readSet);
            maxFd = std::max(maxFd, fd);
        }
        timeval timeout {};
        timeout.tv_sec = 0;
        timeout.tv_usec = 50 * 1000;

        const int ready = ::select(maxFd + 1, &readSet, nullptr, nullptr, &timeout);
        if (ready <= 0) {
            continue; // timeout or interrupted: look at m_stop
        }

        if (FD_ISSET(native(m_listenSocket), &readSet)) {
            int listenSocket = m_listenSocket;
            const int fd = modbus_tcp_accept(m_ctx, &listenSocket);
            if (fd >= 0) {
                if (static_cast<int>(clients.size()) >= kMaxClients) {
                    closeSocket(fd);
                } else {
                    clients.push_back(fd);
                    m_clients = static_cast<int>(clients.size());
                }
            }
        }

        const std::vector<int> snapshot = clients; // closeClient mutates the list
        for (const int fd : snapshot) {
            if (!FD_ISSET(native(fd), &readSet)) {
                continue;
            }
            modbus_set_socket(m_ctx, fd);
            const int rc = modbus_receive(m_ctx, query.data());
            if (rc == -1) {
                closeClient(fd);
                continue;
            }
            const int hl = modbus_get_header_length(m_ctx);
            if (rc <= hl) {
                continue;
            }
            // Only protocol id 0 is Modbus; libmodbus would echo any other id in its reply.
            if (be16(query.data() + 2) != 0) {
                closeClient(fd);
                continue;
            }
            // A function code with the exception bit set is not a request, and libmodbus' exception
            // reply for it would carry function (code + 0x80) & 0xFF, a normal-looking code: close.
            if (query[static_cast<size_t>(hl)] >= 0x80) {
                closeClient(fd);
                continue;
            }
            // libmodbus frames a request by its function code and ignores the MBAP length field,
            // so for an unknown/unframed function (FC43, FC08...) bytes of the request are left in
            // the socket and would be parsed as the next request. Drop them, or give up the client
            // when the length field is invalid.
            {
                const int mbapLength = static_cast<int>(be16(query.data() + 4));
                const int expected = 6 + mbapLength;
                if (mbapLength < 2 || expected > MODBUS_TCP_MAX_ADU_LENGTH || expected < rc) {
                    closeClient(fd);
                    continue;
                }
                if (expected > rc && !discardBytes(fd, expected - rc)) {
                    closeClient(fd);
                    continue;
                }
            }
            Config config;
            {
                std::lock_guard lock(m_mutex);
                config.holdingCount = static_cast<unsigned>(m_holdingCount);
                config.slotList = m_slots;
                config.generation = m_configGeneration;
            }
            Verdict verdict = checkRequest(query[static_cast<size_t>(hl)], query.data() + hl + 1,
                                           rc - hl - 1, config);
            if (verdict.exception != 0) {
                if (modbus_reply_exception(m_ctx, query.data(), static_cast<unsigned>(verdict.exception)) == -1) {
                    closeClient(fd);
                }
                continue;
            }

            bool refusedInAuto = false;
            int staleException = 0;
            {
                // Record a validated write before replying: once the client has its answer, the
                // model must already see the write (takeWrites), and later reads must return it.
                // Then bring the mapping up to date with the shared registers for libmodbus.
                // The OUT-writable check is made under the same lock as the record: the
                // controller flips the flag under this mutex and then drains the recorded writes,
                // so a write is either recorded before the flip (and applied) or refused, never
                // acknowledged and then lost.
                std::lock_guard lock(m_mutex);
                if (config.generation != m_configGeneration) {
                    // The slots changed (loop switch) since the request was checked: check it
                    // again against the new ones, so an old loop's write never reaches the new loop.
                    config.holdingCount = static_cast<unsigned>(m_holdingCount);
                    config.slotList = m_slots;
                    config.generation = m_configGeneration;
                    verdict = checkRequest(query[static_cast<size_t>(hl)], query.data() + hl + 1,
                                           rc - hl - 1, config);
                }
                staleException = verdict.exception;
                refusedInAuto = staleException == 0 && verdict.outWrite && !m_outWritable;
                if (staleException == 0 && !refusedInAuto) {
                    if (verdict.spWrite) {
                        m_regs.sp = verdict.sp;
                        m_writes.spWritten = true;
                        m_writes.sp = verdict.sp;
                    }
                    if (verdict.outWrite) {
                        m_regs.out = verdict.out;
                        m_writes.outWritten = true;
                        m_writes.out = verdict.out;
                    }
                    if (verdict.modeWrite) {
                        // Always accepted, also in Auto; the controller switches the regulator.
                        m_manual = verdict.manual;
                        m_writes.modeWritten = true;
                        m_writes.manual = verdict.manual;
                    }
                    if (verdict.relayWrite) {
                        m_relayOn = verdict.relayOn;
                        m_writes.relayWritten = true;
                        m_writes.relayOn = verdict.relayOn;
                    }
                    if (verdict.dWrite) {
                        m_relayD = verdict.d;
                        m_writes.relayDWritten = true;
                        m_writes.relayD = verdict.d;
                    }
                    if (verdict.hWrite) {
                        m_relayH = verdict.h;
                        m_writes.relayHWritten = true;
                        m_writes.relayH = verdict.h;
                    }
                    for (size_t i = 0; i < 3; ++i) {
                        if (verdict.distWrite[i]) {
                            m_dist[i] = verdict.dist[i];
                            m_writes.disturbanceWritten[i] = true;
                            m_writes.disturbance[i] = verdict.dist[i];
                        }
                        encodeFloat(m_dist[i], m_mapping->tab_registers + kHoldingBase + 2 * i);
                    }
                    encodeFloat(m_stem, m_mapping->tab_input_registers + 2);
                    m_mapping->tab_bits[0] = m_manual ? 1 : 0;
                    m_mapping->tab_bits[1] = m_relayOn ? 1 : 0;
                    encodeFloat(m_relayD, m_mapping->tab_registers + 4);
                    encodeFloat(m_relayH, m_mapping->tab_registers + 6);
                    encodeFloat(m_regs.pv, m_mapping->tab_input_registers);
                    encodeFloat(m_regs.sp, m_mapping->tab_registers);
                    encodeFloat(m_regs.out, m_mapping->tab_registers + 2);
                }
            }
            if (staleException != 0) {
                if (modbus_reply_exception(m_ctx, query.data(), static_cast<unsigned>(staleException)) == -1) {
                    closeClient(fd);
                }
                continue;
            }
            if (refusedInAuto) {
                // Auto: OUT is the PID's. Nothing was written (the SP part of a combined write neither).
                if (modbus_reply_exception(m_ctx, query.data(), MODBUS_EXCEPTION_ILLEGAL_DATA_VALUE) == -1) {
                    closeClient(fd);
                }
                continue;
            }
            if (modbus_reply(m_ctx, query.data(), rc, m_mapping) == -1) {
                closeClient(fd);
                continue;
            }
        }
    }

    for (const int fd : clients) {
        closeSocket(fd);
    }
    m_clients = 0;
}

void LoopServer::setOutWritable(bool writable)
{
    std::lock_guard lock(m_mutex); // serialises with the check-and-record of a write
    m_outWritable = writable;
}

} // namespace mbloop
