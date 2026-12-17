// Thread stress on the client: polling, writes, reconnects.
//
// A PollWorker on its own thread talks to a small in-process libmodbus server (that can drop its
// clients, stall, stop and restart on the same port and logs every write it receives) while the
// main thread changes the tag list, the poll settings and the connection at random and issues
// writes and one-off reads. Invariants: every batch holds exactly the tags of the list active when
// it was produced (so no sample for a removed tag), timestamps never go backwards within a time
// base, a Good sample has the value the server holds, every write and read is answered exactly
// once, and a write's outcome matches what the server saw.

#include "PollWorker.h"
#include "ServerConfig.h"
#include "ServerLoop.h"
#include "TestSupport.h"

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

#include <QElapsedTimer>
#include <QThread>
#include <QtTest>

#include <algorithm>
#include <atomic>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

using namespace mb;
using mbtest::TestRandom;

namespace {

#ifdef _WIN32
using NativeSocket = SOCKET;
#else
using NativeSocket = int;
#endif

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

/// What the server saw of one write request (FC06 / FC16 with an id in the value).
struct WriteRecord {
    int fc = 0;
    int address = 0;
    quint32 id = 0;
    bool applied = false;
};

/// Static register map: input register i = 1000 + i, holding register i = 2000 + i, coil i = (i % 3
/// == 0), discrete input i = (i % 2 == 1). Holding registers 190-191 refuse reads and writes with
/// exception 2. Can drop its clients, stall (read requests, never answer) and restart on the same
/// port.
class StressServer
{
public:
    ~StressServer() { stop(); }

    /// Listens on 127.0.0.1:port (0 = any); retries a bind that fails for up to `retryMs`.
    bool start(quint16 port, int retryMs = 0)
    {
        QElapsedTimer t;
        t.start();
        for (;;) {
            if (tryStart(port))
                return true;
            cleanup();
            if (t.elapsed() >= retryMs)
                return false;
            QThread::msleep(100);
        }
    }

    void stop()
    {
        m_stop = true;
        if (m_thread.joinable())
            m_thread.join();
        cleanup();
    }

    bool running() const { return m_ctx != nullptr; }
    quint16 port() const { return m_port; }
    void dropClients() { m_drop = true; }
    void setStall(bool on) { m_stall = on; }

    QList<WriteRecord> records()
    {
        std::lock_guard lock(m_mutex);
        return m_records;
    }

private:
    bool tryStart(quint16 port)
    {
        m_ctx = modbus_new_tcp("127.0.0.1", port);
        if (!m_ctx)
            return false;
        m_mapping = modbus_mapping_new(64, 64, 200, 200);
        if (!m_mapping)
            return false;
        for (int i = 0; i < 64; ++i) {
            m_mapping->tab_bits[i] = i % 3 == 0 ? 1 : 0;
            m_mapping->tab_input_bits[i] = i % 2 == 1 ? 1 : 0;
        }
        for (int i = 0; i < 200; ++i) {
            m_mapping->tab_registers[i] = static_cast<uint16_t>(2000 + i);
            m_mapping->tab_input_registers[i] = static_cast<uint16_t>(1000 + i);
        }
        m_listen = modbus_tcp_listen(m_ctx, 8);
        if (m_listen == -1)
            return false;
        sockaddr_in addr {};
        socklen_t len = sizeof(addr);
        if (::getsockname(native(m_listen), reinterpret_cast<sockaddr *>(&addr), &len) != 0)
            return false;
        m_port = ntohs(addr.sin_port);
        m_stop = false;
        m_drop = false;
        m_thread = std::thread([this] { run(); });
        return true;
    }

    void cleanup()
    {
        if (m_listen != -1) {
            closeSocket(m_listen);
            m_listen = -1;
        }
        if (m_ctx) {
            modbus_free(m_ctx);
            m_ctx = nullptr;
        }
        if (m_mapping) {
            modbus_mapping_free(m_mapping);
            m_mapping = nullptr;
        }
    }

    void run()
    {
        std::vector<unsigned char> query(MODBUS_TCP_MAX_ADU_LENGTH);
        std::vector<int> clients;
        auto drop = [&](int fd) {
            closeSocket(fd);
            clients.erase(std::remove(clients.begin(), clients.end(), fd), clients.end());
        };
        while (!m_stop.load()) {
            if (m_drop.exchange(false)) {
                for (const int fd : clients)
                    closeSocket(fd);
                clients.clear();
            }
            fd_set readSet;
            FD_ZERO(&readSet);
            FD_SET(native(m_listen), &readSet);
            int maxFd = m_listen;
            for (const int fd : clients) {
                FD_SET(native(fd), &readSet);
                maxFd = std::max(maxFd, fd);
            }
            timeval timeout {};
            timeout.tv_usec = 5 * 1000;
            if (::select(maxFd + 1, &readSet, nullptr, nullptr, &timeout) <= 0)
                continue;
            if (FD_ISSET(native(m_listen), &readSet)) {
                int listenSocket = m_listen;
                const int fd = modbus_tcp_accept(m_ctx, &listenSocket);
                if (fd >= 0)
                    clients.push_back(fd);
            }
            const std::vector<int> snapshot = clients;
            for (const int fd : snapshot) {
                if (!FD_ISSET(native(fd), &readSet))
                    continue;
                modbus_set_socket(m_ctx, fd);
                const int rc = modbus_receive(m_ctx, query.data());
                if (rc == -1) {
                    drop(fd);
                    continue;
                }
                const int hl = modbus_get_header_length(m_ctx);
                if (rc <= hl)
                    continue;
                if (!handle(query.data(), hl, rc))
                    drop(fd);
            }
        }
        for (const int fd : clients)
            closeSocket(fd);
    }

    /// False when the client must be dropped.
    bool handle(unsigned char *query, int hl, int rc)
    {
        const int fc = query[hl];
        const int address = (query[hl + 1] << 8) | query[hl + 2];
        const int field = (query[hl + 3] << 8) | query[hl + 4]; // count, or the value of FC05 / FC06
        int count = field;
        if (fc == 5 || fc == 6)
            count = 1;
        const bool refused = (fc == 3 || fc == 6 || fc == 16) && address <= 191 && address + count > 190;
        const bool isRegisterWrite = fc == 6 || fc == 16;
        const bool stalled = m_stall.load();
        if (isRegisterWrite) {
            WriteRecord rec;
            rec.fc = fc;
            rec.address = address;
            if (fc == 6) {
                rec.id = static_cast<quint32>(field);
            } else if (count == 2 && rc >= hl + 9) {
                rec.id = (static_cast<quint32>(query[hl + 6]) << 24) | (static_cast<quint32>(query[hl + 7]) << 16)
                    | (static_cast<quint32>(query[hl + 8]) << 8) | query[hl + 9];
            }
            rec.applied = !refused && !stalled;
            std::lock_guard lock(m_mutex);
            m_records.append(rec);
        }
        if (stalled)
            return true; // read it, say nothing
        if (refused)
            return modbus_reply_exception(m_ctx, query, MODBUS_EXCEPTION_ILLEGAL_DATA_ADDRESS) != -1;
        return modbus_reply(m_ctx, query, rc, m_mapping) != -1;
    }

    std::mutex m_mutex;
    QList<WriteRecord> m_records;
    std::atomic<bool> m_stop{false};
    std::atomic<bool> m_drop{false};
    std::atomic<bool> m_stall{false};
    std::thread m_thread;
    _modbus *m_ctx = nullptr;
    _modbus_mapping_t *m_mapping = nullptr;
    int m_listen = -1;
    quint16 m_port = 0;
};

ConnectionSettings settingsFor(quint16 port, int timeoutMs = 300, int period = 100)
{
    ConnectionSettings s;
    s.host = QStringLiteral("127.0.0.1");
    s.port = port;
    s.unitId = 1;
    s.timeoutMs = timeoutMs;
    s.pollPeriodMs = period;
    return s;
}

Tag makeTag(TagId id, Area area, quint16 address, ValueType type)
{
    Tag t;
    t.id = id;
    t.name = QStringLiteral("tag%1").arg(id);
    t.area = area;
    t.address = address;
    t.type = type;
    t.writable = area == Area::HoldingRegister;
    return t;
}

/// The tag pool and what a Good sample of each tag must read (-1: no fixed value).
struct PoolTag {
    Tag tag;
    qint64 raw = -1;
    bool neverGood = false;
};

const QList<PoolTag> &tagPool()
{
    static const QList<PoolTag> pool = [] {
        QList<PoolTag> p;
        auto add = [&p](Tag t, qint64 raw, bool neverGood = false) { p.append({t, raw, neverGood}); };
        add(makeTag(1, Area::InputRegister, 5, ValueType::UInt16), 1005);
        add(makeTag(2, Area::InputRegister, 6, ValueType::UInt16), 1006);
        add(makeTag(3, Area::InputRegister, 10, ValueType::UInt32), (1010ll << 16) | 1011);
        add(makeTag(4, Area::InputRegister, 20, ValueType::UInt32), (1020ll << 16) | 1021);
        add(makeTag(5, Area::HoldingRegister, 30, ValueType::UInt16), 2030);
        add(makeTag(6, Area::Coil, 3, ValueType::Bool), 1);
        add(makeTag(7, Area::DiscreteInput, 5, ValueType::Bool), 1);
        add(makeTag(8, Area::HoldingRegister, 100, ValueType::UInt16), -1); // written by the test
        add(makeTag(9, Area::InputRegister, 150, ValueType::UInt16), 1150);
        add(makeTag(10, Area::HoldingRegister, 190, ValueType::UInt16), -1, true); // server refuses
        add(makeTag(11, Area::HoldingRegister, 188, ValueType::UInt32), (2188ll << 16) | 2189);
        add(makeTag(12, Area::Coil, 4, ValueType::Bool), 0);
        add(makeTag(13, Area::DiscreteInput, 4, ValueType::Bool), 0);
        return p;
    }();
    return pool;
}

QList<Tag> randomTagList(TestRandom &rng)
{
    QList<Tag> list;
    const int mode = rng.intIn(0, 9);
    if (mode == 0)
        return list; // empty list
    for (const PoolTag &p : tagPool())
        if (mode == 1 || rng.chance(0.45))
            list.append(p.tag);
    // shuffle so that block planning sees any order
    std::shuffle(list.begin(), list.end(), rng.engine());
    return list;
}

struct ReadRecord {
    ModbusResult result;
    QList<quint16> values;
    Area area = Area::InputRegister;
    quint16 address = 0;
    int count = 0;
};

/// PollWorker on its own thread; every signal is recorded and checked on the main thread.
class Harness : public QObject
{
    Q_OBJECT
public:
    Harness()
    {
        m_worker = new PollWorker;
        m_worker->moveToThread(&m_thread);
        connect(&m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
        connect(m_worker, &PollWorker::stateChanged, this,
                [this](ConnectionState s, const QString &) { states.append(s); });
        connect(m_worker, &PollWorker::timeBaseReset, this, [this](const QDateTime &) {
            m_lastT = -1.0;
            ++timeBases;
        });
        connect(m_worker, &PollWorker::samplesReady, this, [this](const SampleBatch &b) { onBatch(b); });
        connect(m_worker, &PollWorker::writeFinished, this, [this](quint64 id, const ModbusResult &r) {
            if (writes.contains(id))
                error(QStringLiteral("write %1 reported twice").arg(id));
            writes.insert(id, r);
        });
        connect(m_worker, &PollWorker::readFinished, this,
                [this](quint64 id, const ModbusResult &r, const QList<quint16> &v) {
                    if (reads.contains(id)) {
                        error(QStringLiteral("read %1 reported twice").arg(id));
                        return;
                    }
                    ReadRecord rec = m_readRequests.value(id);
                    rec.result = r;
                    rec.values = v;
                    reads.insert(id, rec);
                    checkRead(id, rec);
                });
        m_wall.start();
        m_thread.start();
    }

    ~Harness() override
    {
        QMetaObject::invokeMethod(m_worker, &PollWorker::disconnectFrom, Qt::BlockingQueuedConnection);
        m_thread.quit();
        if (!m_thread.wait(10000))
            qFatal("PollWorker thread did not finish");
    }

    void connectTo(const ConnectionSettings &s)
    {
        QMetaObject::invokeMethod(m_worker, [w = m_worker, s] { w->connectTo(s); }, Qt::QueuedConnection);
    }
    void disconnectFrom()
    {
        QMetaObject::invokeMethod(m_worker, &PollWorker::disconnectFrom, Qt::QueuedConnection);
    }
    void resetTimeBase()
    {
        QMetaObject::invokeMethod(m_worker, &PollWorker::resetTimeBase, Qt::QueuedConnection);
    }
    void setAddressBase(int base)
    {
        QMetaObject::invokeMethod(m_worker, [w = m_worker, base] { w->setAddressBase(base); }, Qt::QueuedConnection);
    }
    /// Replaces the tag list; a marker posted from the worker thread right after the change tells
    /// the main thread from which batch on the new list is in force.
    void setTags(const QList<Tag> &tags)
    {
        QMetaObject::invokeMethod(
            m_worker,
            [this, w = m_worker, tags] {
                w->setTags(tags);
                QMetaObject::invokeMethod(this, [this, tags] {
                    m_current.clear();
                    for (const Tag &t : tags)
                        m_current.insert(t.id);
                    m_currentCount = tags.size();
                }, Qt::QueuedConnection);
            },
            Qt::QueuedConnection);
    }
    /// A write of the kind the id selects (see writeKind). Ids must be unique.
    void write(quint64 id, int kind)
    {
        quint16 address = 0;
        QList<quint16> values;
        switch (kind) {
        case 0: // FC06
            address = static_cast<quint16>(80 + id % 10);
            values = {static_cast<quint16>(id)};
            break;
        case 1: // FC16
            address = static_cast<quint16>(100 + 2 * (id % 40));
            values = {static_cast<quint16>(id >> 16), static_cast<quint16>(id & 0xFFFF)};
            break;
        default: // FC16 the server refuses
            address = 190;
            values = {static_cast<quint16>(id >> 16), static_cast<quint16>(id & 0xFFFF)};
            break;
        }
        kinds.insert(id, kind);
        QMetaObject::invokeMethod(
            m_worker, [w = m_worker, id, address, values] { w->writeRegisters(id, address, values); },
            Qt::QueuedConnection);
    }
    void writeCoil(quint64 id, quint16 address, bool on)
    {
        kinds.insert(id, 3);
        QMetaObject::invokeMethod(
            m_worker, [w = m_worker, id, address, on] { w->writeCoils(id, address, {static_cast<quint16>(on)}); },
            Qt::QueuedConnection);
    }
    void read(quint64 id, Area area, quint16 address, int count)
    {
        m_readRequests.insert(id, {{}, {}, area, address, count});
        QMetaObject::invokeMethod(
            m_worker, [w = m_worker, id, area, address, count] { w->readRegisters(id, area, address, count); },
            Qt::QueuedConnection);
    }

    ConnectionState lastState() const { return states.isEmpty() ? ConnectionState::Disconnected : states.last(); }

    bool waitFor(const std::function<bool()> &pred, int timeoutMs)
    {
        QElapsedTimer t;
        t.start();
        while (!pred()) {
            if (t.elapsed() > timeoutMs)
                return false;
            QTest::qWait(5);
        }
        return true;
    }

    QStringList errors;
    QList<ConnectionState> states;
    QHash<quint64, ModbusResult> writes;
    QHash<quint64, int> kinds; ///< 0 FC06, 1 FC16, 2 refused FC16, 3 coil
    QHash<quint64, ReadRecord> reads;
    long batches = 0;
    long goodSamples = 0;
    long nonGoodSamples = 0;
    long timeBases = 0;
    long batchesSinceMark = 0; ///< batches checked since resetCounters()
    long goodSinceMark = 0;
    bool allGoodSinceMark = true; ///< every sample but "never good" ones was Good since resetCounters()
    void resetCounters()
    {
        batchesSinceMark = 0;
        goodSinceMark = 0;
        allGoodSinceMark = true;
    }
    QVector<double> arrival; ///< wall clock (ms) of each batch, for spacing checks

    void error(const QString &text)
    {
        if (errors.size() < 20)
            errors << text;
    }

private:
    void onBatch(const SampleBatch &b)
    {
        ++batches;
        ++batchesSinceMark;
        arrival.append(static_cast<double>(m_wall.nsecsElapsed()) / 1e6);
        if (b.t < 0.0 || (m_lastT >= 0.0 && b.t < m_lastT))
            error(QStringLiteral("batch time %1 after %2 (time base %3)").arg(b.t).arg(m_lastT).arg(timeBases));
        m_lastT = std::max(m_lastT, b.t);
        QSet<TagId> seen;
        for (const TagSample &s : b.samples) {
            if (!m_current.contains(s.tagId))
                error(QStringLiteral("sample for tag %1 which is not in the current list").arg(s.tagId));
            if (seen.contains(s.tagId))
                error(QStringLiteral("tag %1 twice in one batch").arg(s.tagId));
            seen.insert(s.tagId);
            const PoolTag *pt = nullptr;
            for (const PoolTag &p : tagPool())
                if (p.tag.id == s.tagId)
                    pt = &p;
            if (!pt) { // a tag of the test's own: only count
                if (s.quality == Quality::Good) {
                    ++goodSamples;
                    ++goodSinceMark;
                }
                continue;
            }
            if (s.quality == Quality::Good) {
                ++goodSamples;
                ++goodSinceMark;
                if (pt->neverGood)
                    error(QStringLiteral("tag %1 reads Good but the server refuses its address").arg(s.tagId));
                if (pt->raw >= 0 && static_cast<qint64>(s.raw) != pt->raw)
                    error(QStringLiteral("tag %1 raw %2, expected %3").arg(s.tagId).arg(s.raw).arg(pt->raw));
            } else {
                ++nonGoodSamples;
                if (!pt->neverGood)
                    allGoodSinceMark = false;
            }
        }
        if (seen.size() != m_currentCount || seen != m_current)
            error(QStringLiteral("batch has %1 tags, the list has %2").arg(seen.size()).arg(m_currentCount));
    }

    void checkRead(quint64 id, const ReadRecord &rec)
    {
        if (!rec.result.ok()) {
            if (!rec.values.isEmpty())
                error(QStringLiteral("failed read %1 returned values").arg(id));
            return;
        }
        if (rec.values.size() != rec.count) {
            error(QStringLiteral("read %1 returned %2 values, asked %3").arg(id).arg(rec.values.size()).arg(rec.count));
            return;
        }
        if (rec.area == Area::InputRegister) {
            for (int i = 0; i < rec.count; ++i)
                if (rec.values[i] != 1000 + rec.address + i)
                    error(QStringLiteral("read %1: input register %2 = %3").arg(id).arg(rec.address + i).arg(rec.values[i]));
        }
    }

    QThread m_thread;
    PollWorker *m_worker = nullptr;
    QSet<TagId> m_current;
    int m_currentCount = 0;
    double m_lastT = -1.0;
    QElapsedTimer m_wall;
    QHash<quint64, ReadRecord> m_readRequests;
};

/// Checks every write outcome against what the server saw. Returns an error text per problem.
QStringList checkWriteAccounting(Harness &h, StressServer &srv)
{
    QStringList problems;
    QHash<quint32, QList<WriteRecord>> byId;
    for (const WriteRecord &r : srv.records())
        byId[r.id].append(r);
    for (auto it = h.writes.cbegin(); it != h.writes.cend(); ++it) {
        const quint64 id = it.key();
        const ModbusResult &res = it.value();
        const int kind = h.kinds.value(id, -1);
        if (kind == 3)
            continue; // coil writes carry no id
        const QList<WriteRecord> recs = byId.value(static_cast<quint32>(id));
        if (recs.size() > 1)
            problems << QStringLiteral("write %1 reached the server %2 times").arg(id).arg(recs.size());
        const bool seen = !recs.isEmpty();
        const bool applied = seen && recs.first().applied;
        if (res.ok()) {
            if (!applied)
                problems << QStringLiteral("write %1 reported OK but the server did not apply it").arg(id);
            if (kind == 2)
                problems << QStringLiteral("refused write %1 reported OK").arg(id);
        } else if (res.error == ModbusError::Exception) {
            if (!seen || applied)
                problems << QStringLiteral("write %1 reported an exception but the server saw it %2").arg(id).arg(seen ? "applied" : "never");
            if (kind == 2 && res.exceptionCode != 2)
                problems << QStringLiteral("refused write %1 got exception %2").arg(id).arg(res.exceptionCode);
        } else if (res.error == ModbusError::NotConnected || res.error == ModbusError::ConnectFailed
                   || res.error == ModbusError::InvalidArgument) {
            if (seen)
                problems << QStringLiteral("write %1 failed as %2 but the server received it").arg(id).arg(static_cast<int>(res.error));
        } else {
            // Timeout / ConnectionLost / Other: the outcome is unknown, the server may have seen it
            // (and, with a lost reply, applied it).
        }
        if (kind == 2 && seen && applied)
            problems << QStringLiteral("refused write %1 was applied").arg(id);
    }
    return problems;
}

} // namespace

class TstStressClient : public QObject
{
    Q_OBJECT
private slots:
    void mixedChurn();
    void connectDisconnectLoop();
    void workerLifecycle();
    void serverRestartSamePort();
    void pollRateChanges();
};

void TstStressClient::mixedChurn()
{
    const std::uint64_t seed = mbtest::testSeed(391101, "mixedChurn");
    TestRandom rng(seed);
    mbtest::Watchdog wd(mbtest::scaled(5, 40) + 60.0, QStringLiteral("mixedChurn"));

    StressServer srv;
    QVERIFY(srv.start(0));
    const quint16 port = srv.port();
    Harness h;
    h.setTags(randomTagList(rng));
    h.connectTo(settingsFor(port));

    quint64 nextId = 1;
    quint64 nextReadId = 1;
    long issuedWrites = 0;
    long issuedReads = 0;
    bool serverUp = true;
    bool stalled = false;
    bool calmStarted = false;
    QElapsedTimer total;
    total.start();
    const int durationMs = mbtest::scaled(3500, 40000);
    while (total.elapsed() < durationMs && h.errors.isEmpty()) {
        double r = rng.uniform(0.0, 1.0);
        // The second half has no connection changes or server stops, so that polls complete.
        const bool chaos = total.elapsed() < durationMs / 2;
        if (!chaos && !calmStarted) {
            calmStarted = true;
            srv.setStall(false);
            stalled = false;
            if (!serverUp)
                serverUp = srv.start(port, 3000);
            h.connectTo(settingsFor(port));
        }
        if (!chaos && ((r >= 0.18 && r < 0.28) || (r >= 0.43 && r < 0.56)))
            r = 0.9;
        if (r < 0.18) {
            h.setTags(randomTagList(rng));
        } else if (r < 0.24) {
            static const int periods[] = {100, 120, 200, 350};
            static const int timeouts[] = {150, 300, 600};
            h.connectTo(settingsFor(port, rng.pick(timeouts), rng.pick(periods)));
        } else if (r < 0.28) {
            h.disconnectFrom();
        } else if (r < 0.32) {
            h.resetTimeBase();
        } else if (r < 0.37) {
            h.setAddressBase(rng.intIn(0, 1));
        } else if (r < 0.43) {
            if (serverUp)
                srv.dropClients();
        } else if (r < 0.46) {
            if (serverUp) {
                srv.stop();
                serverUp = false;
            }
        } else if (r < 0.52) {
            if (!serverUp)
                serverUp = srv.start(port, 3000);
        } else if (r < 0.56) {
            stalled = !stalled;
            srv.setStall(stalled);
        } else if (r < 0.80) {
            const int n = rng.intIn(1, 5);
            for (int i = 0; i < n; ++i) {
                const int kind = rng.intIn(0, 3);
                const quint64 id = nextId++;
                if (kind == 3)
                    h.writeCoil(id, static_cast<quint16>(20 + id % 10), rng.chance(0.5));
                else
                    h.write(id, kind);
                ++issuedWrites;
            }
        } else if (r < 0.90) {
            const quint64 id = nextReadId++;
            const Area areas[] = {Area::InputRegister, Area::HoldingRegister, Area::Coil, Area::DiscreteInput};
            const Area area = rng.pick(areas);
            const int count = isBitArea(area) ? rng.intIn(1, 30) : rng.intIn(1, 20);
            h.read(id, area, static_cast<quint16>(rng.intIn(0, 150)), count);
            ++issuedReads;
        }
        QTest::qWait(rng.chance(0.6) ? rng.intIn(1, 25) : rng.intIn(60, 220));
    }
    QVERIFY2(h.errors.isEmpty(), qUtf8Printable(h.errors.join(QLatin1String("; "))));

    // Settle: server up and answering, normal settings, the full tag list. Everything issued must
    // be answered, and polling must work again.
    srv.setStall(false);
    if (!serverUp)
        QVERIFY2(srv.start(port, 10000), "cannot rebind the server port");
    h.setTags([] { QList<Tag> l; for (const PoolTag &p : tagPool()) l.append(p.tag); return l; }());
    h.connectTo(settingsFor(port));
    QVERIFY2(h.waitFor([&] { return h.lastState() == ConnectionState::Connected; }, 15000), "no reconnect after the churn");
    QVERIFY2(h.waitFor([&] {
        return h.writes.size() == issuedWrites && h.reads.size() == issuedReads;
    }, 15000), qUtf8Printable(QStringLiteral("answers missing: %1 of %2 writes, %3 of %4 reads")
                                  .arg(h.writes.size()).arg(issuedWrites).arg(h.reads.size()).arg(issuedReads)));
    QTest::qWait(300); // a late duplicate answer would show up now
    QCOMPARE(h.writes.size(), static_cast<int>(issuedWrites));
    QCOMPARE(h.reads.size(), static_cast<int>(issuedReads));

    // Quiet phase: all tags Good (except the refused one), values right.
    h.resetCounters();
    QVERIFY2(h.waitFor([&] { return h.batchesSinceMark >= 4; }, 8000), "no batches after the churn");
    h.resetCounters();
    QVERIFY(h.waitFor([&] { return h.batchesSinceMark >= 3; }, 8000));
    QVERIFY2(h.allGoodSinceMark, "tags not Good although the server answers");
    QVERIFY2(h.errors.isEmpty(), qUtf8Printable(h.errors.join(QLatin1String("; "))));

    const QStringList problems = checkWriteAccounting(h, srv);
    QVERIFY2(problems.isEmpty(), qUtf8Printable(problems.mid(0, 10).join(QLatin1String("; "))));

    long okWrites = 0;
    for (const ModbusResult &res : std::as_const(h.writes))
        okWrites += res.ok();
    qInfo("mixedChurn: %ld writes (%ld ok), %ld one-off reads, %ld batches (%ld good samples, %ld others), %ld time bases",
          issuedWrites, okWrites, issuedReads, h.batches, h.goodSamples, h.nonGoodSamples, h.timeBases);
    QVERIFY2(h.goodSamples > 50, "too few good samples: the test did not exercise polling");
}

void TstStressClient::connectDisconnectLoop()
{
    const std::uint64_t seed = mbtest::testSeed(391102, "connectDisconnectLoop");
    TestRandom rng(seed);
    mbtest::Watchdog wd(60, QStringLiteral("connectDisconnectLoop"));
    StressServer srv;
    QVERIFY(srv.start(0));
    {
        Harness h;
        QList<Tag> all;
        for (const PoolTag &p : tagPool())
            all.append(p.tag);
        h.setTags(all);
        quint64 id = 1;
        const int rounds = mbtest::scaled(30, 400);
        for (int i = 0; i < rounds && h.errors.isEmpty(); ++i) {
            h.connectTo(settingsFor(srv.port(), 300, 100));
            if (rng.chance(0.3))
                h.connectTo(settingsFor(srv.port(), 300, 100)); // connect twice in a row
            QTest::qWait(rng.intIn(0, 40));
            if (rng.chance(0.5))
                h.write(id++, rng.intIn(0, 2));
            h.disconnectFrom();
            if (rng.chance(0.3))
                h.write(id++, rng.intIn(0, 2)); // after the disconnect: fails
            QTest::qWait(rng.intIn(0, 15));
        }
        QVERIFY2(h.errors.isEmpty(), qUtf8Printable(h.errors.join(QLatin1String("; "))));
        h.disconnectFrom();
        QVERIFY(h.waitFor([&] { return h.lastState() == ConnectionState::Disconnected && h.writes.size() == static_cast<int>(id - 1); }, 10000));
        // Polling has stopped: no batch after the disconnect.
        QTest::qWait(300);
        const long before = h.batches;
        QTest::qWait(500);
        QCOMPARE(h.batches, before);
        // Writes while disconnected fail without reaching the server.
        const quint64 late = id++;
        h.write(late, 0);
        QVERIFY(h.waitFor([&] { return h.writes.contains(late); }, 5000));
        QCOMPARE(h.writes.value(late).error, ModbusError::NotConnected);
        // And the worker still connects after all that.
        h.connectTo(settingsFor(srv.port(), 300, 100));
        QVERIFY(h.waitFor([&] { return h.lastState() == ConnectionState::Connected; }, 5000));
        h.resetCounters();
        QVERIFY(h.waitFor([&] { return h.batchesSinceMark >= 3; }, 5000));
        QVERIFY(h.allGoodSinceMark);
        const QStringList problems = checkWriteAccounting(h, srv);
        QVERIFY2(problems.isEmpty(), qUtf8Printable(problems.mid(0, 10).join(QLatin1String("; "))));
        QVERIFY2(h.errors.isEmpty(), qUtf8Printable(h.errors.join(QLatin1String("; "))));
    }
}

void TstStressClient::workerLifecycle()
{
    // Workers created, connected and destroyed while connecting, polling or with the server gone.
    const std::uint64_t seed = mbtest::testSeed(391103, "workerLifecycle");
    TestRandom rng(seed);
    mbtest::Watchdog wd(60, QStringLiteral("workerLifecycle"));
    StressServer srv;
    QVERIFY(srv.start(0));
    const quint16 port = srv.port();
    for (int i = 0; i < mbtest::scaled(12, 100); ++i) {
        if (i % 5 == 4) {
            srv.stop();
        } else if (!srv.running()) {
            QVERIFY(srv.start(port, 5000));
        }
        Harness h;
        h.setTags(randomTagList(rng));
        h.connectTo(settingsFor(port, 200, 100));
        if (rng.chance(0.5))
            h.write(1, rng.intIn(0, 2));
        if (rng.chance(0.3))
            h.read(1, Area::InputRegister, 0, 3);
        QTest::qWait(rng.intIn(0, 150));
        QVERIFY2(h.errors.isEmpty(), qUtf8Printable(h.errors.join(QLatin1String("; "))));
        // ~Harness: disconnect on the worker thread, join the thread
    }
}

void TstStressClient::serverRestartSamePort()
{
    // The real test server (ServerLoop) stopped and started again on its port while polling and
    // writing: the client reconnects by itself and the writes made after that reach the server.
    mbtest::Watchdog wd(90, QStringLiteral("serverRestartSamePort"));
    mbsim::ServerConfig config;
    config.port = 0;
    config.tickMs = 20;
    std::atomic<bool> stopFlag{false};
    std::unique_ptr<mbsim::ServerLoop> server;
    std::thread thread;
    auto startServer = [&](quint16 port, int retryMs) {
        QElapsedTimer t;
        t.start();
        for (;;) {
            config.port = port;
            server = std::make_unique<mbsim::ServerLoop>(config);
            QString error;
            if (server->start(&error)) {
                stopFlag = false;
                thread = std::thread([&] { server->run(stopFlag); });
                return true;
            }
            server.reset();
            if (t.elapsed() >= retryMs)
                return false;
            QThread::msleep(100);
        }
    };
    auto stopServer = [&] {
        stopFlag = true;
        if (thread.joinable())
            thread.join();
        server.reset();
    };
    struct Guard {
        std::function<void()> f;
        ~Guard() { f(); }
    } guard{stopServer};

    QVERIFY(startServer(0, 0));
    const quint16 port = server->boundPort();
    Harness h;
    h.setTags({makeTag(101, Area::InputRegister, 20, ValueType::Float32), makeTag(102, Area::HoldingRegister, 110, ValueType::Float32),
               makeTag(103, Area::InputRegister, 0, ValueType::Int16)});
    h.connectTo(settingsFor(port, 300, 100));
    QVERIFY(h.waitFor([&] { return h.lastState() == ConnectionState::Connected; }, 5000));

    quint64 nextId = 1;
    const int cycles = mbtest::scaled(2, 8);
    for (int c = 0; c < cycles; ++c) {
        h.resetCounters();
        QVERIFY2(h.waitFor([&] { return h.goodSinceMark >= 6; }, 5000), "no good samples while the server is up");
        stopServer();
        // writes while the server is gone: answered once, none succeeds
        QVector<quint64> down;
        for (int i = 0; i < 4; ++i) {
            down << nextId;
            h.write(nextId++, 0);
            QTest::qWait(30);
        }
        QVERIFY2(h.waitFor([&] { return h.lastState() == ConnectionState::Reconnecting; }, 5000), "no Reconnecting state");
        QTest::qWait(150);
        for (const quint64 id : down) {
            QVERIFY2(h.writes.contains(id), "write while the server was down was not answered");
            QVERIFY2(!h.writes.value(id).ok(), "write while the server was down succeeded");
        }
        QVERIFY2(startServer(port, 10000), "cannot rebind the server port");
        QVERIFY2(h.waitFor([&] { return h.lastState() == ConnectionState::Connected; }, 20000), "client did not reconnect");
        h.resetCounters();
        QVERIFY2(h.waitFor([&] { return h.goodSinceMark >= 6; }, 5000), "no good samples after the restart");
        // A write after the reconnect is applied: read it back.
        const quint64 wid = nextId++;
        h.write(wid, 0); // FC06 at 80 + id % 10, value id
        QVERIFY(h.waitFor([&] { return h.writes.contains(wid); }, 5000));
        QVERIFY2(h.writes.value(wid).ok(), qUtf8Printable(h.writes.value(wid).message));
        const quint64 rid = 1000 + static_cast<quint64>(c);
        h.read(rid, Area::HoldingRegister, static_cast<quint16>(80 + wid % 10), 1);
        QVERIFY(h.waitFor([&] { return h.reads.contains(rid); }, 5000));
        QVERIFY2(h.reads.value(rid).result.ok(), "read back failed");
        QCOMPARE(h.reads.value(rid).values.value(0), static_cast<quint16>(wid));
        QVERIFY2(h.errors.isEmpty(), qUtf8Printable(h.errors.join(QLatin1String("; "))));
    }
}

void TstStressClient::pollRateChanges()
{
    // Changing the poll period while connected takes effect, batches never come faster than the
    // period asks for (loose bounds: the test machine may be busy).
    mbtest::Watchdog wd(60, QStringLiteral("pollRateChanges"));
    StressServer srv;
    QVERIFY(srv.start(0));
    Harness h;
    h.setTags({tagPool()[0].tag, tagPool()[4].tag});
    const int periods[] = {100, 250};
    for (const int period : periods) {
        h.connectTo(settingsFor(srv.port(), 500, period));
        QVERIFY(h.waitFor([&] { return h.lastState() == ConnectionState::Connected; }, 5000));
        QTest::qWait(period * 2); // let the new period settle
        const int n = 5;
        h.resetCounters();
        h.arrival.clear();
        QVERIFY(h.waitFor([&] { return h.batchesSinceMark >= n; }, 10000));
        const double span = h.arrival.last() - h.arrival.first();
        const double mean = span / (h.arrival.size() - 1);
        QVERIFY2(mean >= period * 0.7, qUtf8Printable(QStringLiteral("mean spacing %1 ms for a period of %2 ms").arg(mean).arg(period)));
        QVERIFY2(mean <= period * 2.5 + 100, qUtf8Printable(QStringLiteral("mean spacing %1 ms for a period of %2 ms").arg(mean).arg(period)));
    }
    QVERIFY2(h.errors.isEmpty(), qUtf8Printable(h.errors.join(QLatin1String("; "))));
}

QTEST_GUILESS_MAIN(TstStressClient)
#include "tst_stress_client.moc"
