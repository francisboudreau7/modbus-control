// Register scans and the frame signal of PollWorker, with the worker on its own thread, against a
// scripted device (FakeModbusDevice) and the test server with the device profiles.

#include "FakeModbusDevice.h"
#include "MetaTypes.h"
#include "PollWorker.h"
#include "ServerConfig.h"
#include "ServerLoop.h"

#include <QThread>
#include <QtTest>

#include <atomic>
#include <cstring>
#include <memory>
#include <mutex>
#include <thread>

using namespace mb;
using mbtest::FakeModbusDevice;
using mbtest::FakeReply;

namespace {

int word(const QByteArray &bytes, int at)
{
    return (quint8(bytes.at(at)) << 8) | quint8(bytes.at(at + 1));
}

/// Registers 0..limit-1 hold their address; a read that goes further gets exception 2, so that a
/// scan of a long range takes many requests. Every reply waits `delayMs`.
FakeModbusDevice::Responder sparseDevice(int delayMs, int limit = 20)
{
    return [delayMs, limit](const QByteArray &request) {
        FakeReply reply;
        reply.delayMs = delayMs;
        const int function = quint8(request.at(7));
        if (function == 3 && word(request, 8) + word(request, 10) > limit) {
            reply.bytes = request.left(4) + QByteArray::fromHex("0003") + request.mid(6, 1)
                          + QByteArray::fromHex("8302");
        } else {
            reply.bytes = FakeModbusDevice::validReply(request, [](int address) { return quint16(address); });
        }
        return reply;
    };
}

class ProfileServer
{
public:
    explicit ProfileServer(const QString &profile)
    {
        QString error;
        auto config = mbsim::loadServerConfig(QStringLiteral(MC_SERVER_PROFILES_DIR "/") + profile, &error);
        if (!config) {
            qWarning("%s", qPrintable(error));
            return;
        }
        config->port = 0;
        m_server = std::make_unique<mbsim::ServerLoop>(*config);
        if (!m_server->start(&error)) {
            qWarning("%s", qPrintable(error));
            return;
        }
        m_port = m_server->boundPort();
        m_thread = std::thread([this] { m_server->run(m_stop); });
    }
    ~ProfileServer()
    {
        m_stop = true;
        if (m_thread.joinable())
            m_thread.join();
    }
    quint16 port() const { return m_port; }

private:
    std::unique_ptr<mbsim::ServerLoop> m_server;
    std::atomic<bool> m_stop{false};
    std::thread m_thread;
    quint16 m_port = 0;
};

struct Finished {
    quint64 id = 0;
    ScanResult result;
};

/// PollWorker on its own thread; its signals are recorded on the test thread, in order.
class Harness : public QObject
{
public:
    Harness()
    {
        worker = new PollWorker;
        worker->moveToThread(&m_thread);
        connect(&m_thread, &QThread::finished, worker, &QObject::deleteLater);
        connect(worker, &PollWorker::stateChanged, this, [this](ConnectionState s, const QString &) {
            state = s;
            events << toString(s);
        });
        connect(worker, &PollWorker::samplesReady, this, [this](const SampleBatch &b) { batches << b; });
        connect(worker, &PollWorker::writeFinished, this, [this](quint64 id, const ModbusResult &r) {
            writes.insert(id, r);
        });
        connect(worker, &PollWorker::readFinished, this,
                [this](quint64 id, const ModbusResult &r, const QList<quint16> &) { reads.insert(id, r); });
        connect(worker, &PollWorker::scanProgress, this, [this](quint64 id, int decided, int total) {
            progress[id] << decided;
            totals[id] = total;
        });
        connect(worker, &PollWorker::scanFinished, this, [this](quint64 id, const ScanResult &r) {
            finished << Finished{id, r};
            events << QStringLiteral("scan %1").arg(id);
        });
        connect(worker, &PollWorker::framesReady, this, [this](const QList<FrameRecord> &list) {
            frames << list;
            ++frameSignals;
            events << QStringLiteral("frames");
        });
        m_thread.start();
    }

    ~Harness() override
    {
        m_thread.quit();
        m_thread.wait(5000);
    }

    template<typename F> void post(F f)
    {
        QMetaObject::invokeMethod(worker, [w = worker, f] { f(w); }, Qt::QueuedConnection);
    }
    void connectTo(quint16 port, int pollMs = 100, int timeoutMs = 2000)
    {
        ConnectionSettings s;
        s.port = port;
        s.pollPeriodMs = pollMs;
        s.timeoutMs = timeoutMs;
        post([s](PollWorker *w) { w->connectTo(s); });
    }
    void disconnectFrom() { post([](PollWorker *w) { w->disconnectFrom(); }); }
    void pollTags(int count)
    {
        QList<Tag> tags;
        for (int i = 0; i < count; ++i) {
            Tag t;
            t.id = TagId(i + 1);
            t.address = quint16(i);
            t.type = ValueType::UInt16;
            tags << t;
        }
        post([tags](PollWorker *w) { w->setTags(tags); });
    }
    void scan(quint64 id, Area area, int start, int count, ScanBudget budget = {100000, 100})
    {
        post([=](PollWorker *w) { w->scanRegisters(id, area, quint16(start), count, budget); });
    }
    void cancel(quint64 id) { post([id](PollWorker *w) { w->cancelScan(id); }); }

    int finishedCount(quint64 id) const
    {
        int n = 0;
        for (const Finished &f : finished)
            n += f.id == id;
        return n;
    }
    ScanResult resultOf(quint64 id) const
    {
        for (const Finished &f : finished)
            if (f.id == id)
                return f.result;
        return {};
    }
    int framesOf(FrameOrigin origin) const
    {
        int n = 0;
        for (const FrameRecord &f : frames)
            n += f.origin == origin;
        return n;
    }
    /// Waits for every signal the worker has sent so far.
    void sync()
    {
        QMetaObject::invokeMethod(worker, [] {}, Qt::BlockingQueuedConnection);
        QCoreApplication::sendPostedEvents(this);
    }

    PollWorker *worker = nullptr;
    ConnectionState state = ConnectionState::Disconnected;
    QStringList events;
    QList<SampleBatch> batches;
    QHash<quint64, ModbusResult> writes;
    QHash<quint64, ModbusResult> reads;
    QHash<quint64, QList<int>> progress;
    QHash<quint64, int> totals;
    QList<Finished> finished;
    QList<FrameRecord> frames;
    int frameSignals = 0;

private:
    QThread m_thread;
};

#define WAIT_CONNECTED(h) QTRY_VERIFY_WITH_TIMEOUT((h).state == ConnectionState::Connected, 5000)
#define WAIT_SCAN(h, id) QTRY_VERIFY_WITH_TIMEOUT((h).finishedCount(id) > 0, 10000)

int knownCells(const ScanResult &result)
{
    int n = 0;
    for (const ScanCell &cell : result.cells)
        n += cell.state != ScanCell::State::NotTried;
    return n;
}

/// Every address of start..start+count-1 is Value or PairOnly when `exists`, else Refused.
bool matches(const ScanResult &result, const std::function<bool(int)> &exists)
{
    for (int i = 0; i < result.cells.size(); ++i) {
        const ScanCell::State state = result.cells.at(i).state;
        const bool read = state == ScanCell::State::Value || state == ScanCell::State::PairOnly;
        const bool ok = exists(result.start + i) ? read : state == ScanCell::State::Refused;
        if (!ok) {
            qWarning("address %d has state %d", result.start + i, int(state));
            return false;
        }
    }
    return true;
}

float floatAt(const ScanResult &result, int address)
{
    const int i = address - result.start;
    const quint32 bits = (quint32(result.cells.at(i).value) << 16) | result.cells.at(i + 1).value;
    float f;
    std::memcpy(&f, &bits, sizeof f);
    return f;
}

double meanIntervalMs(const QList<SampleBatch> &batches, qsizetype from)
{
    return (batches.last().t - batches.at(from).t) * 1000.0 / double(batches.size() - 1 - from);
}

} // namespace

class TstPollScan : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase() { registerMetaTypes(); }

    void cm50Profile()
    {
        ProfileServer server(QStringLiteral("cm50-like.json"));
        QVERIFY(server.port() != 0);
        Harness h;
        h.connectTo(server.port());
        WAIT_CONNECTED(h);

        h.scan(1, Area::HoldingRegister, 6500, 200);
        WAIT_SCAN(h, 1);
        const ScanResult holding = h.resultOf(1);
        QVERIFY(holding.error.ok());
        QVERIFY(holding.complete);
        QVERIFY(matches(holding, [](int a) { return (a >= 6590 && a <= 6593) || (a >= 6638 && a <= 6641); }));
        QCOMPARE(floatAt(holding, 6590), 80.0f);
        QCOMPARE(floatAt(holding, 6592), 10.0f);
        QCOMPARE(floatAt(holding, 6638), 50.0f);
        QCOMPARE(floatAt(holding, 6640), 65.0f);

        h.scan(2, Area::InputRegister, 0, 20);
        h.scan(3, Area::InputRegister, 3990, 20); // refused: a scan is running
        WAIT_SCAN(h, 2);
        h.scan(4, Area::InputRegister, 3990, 30);
        WAIT_SCAN(h, 4);
        h.scan(5, Area::InputRegister, 5000, 30);
        WAIT_SCAN(h, 5);
        QVERIFY(h.resultOf(3).error.error == ModbusError::InvalidArgument);
        QVERIFY(matches(h.resultOf(2), [](int a) { return a < 4; }));
        QVERIFY(matches(h.resultOf(4), [](int a) { return a == 4000 || a == 4001; }));
        QVERIFY(matches(h.resultOf(5), [](int a) { return a >= 5008 && a <= 5013; }));
        QCOMPARE(floatAt(h.resultOf(5), 5010), 50.0f);
        qInfo("cm50-like requests: HR 6500+200 %d, IR 0+20 %d, IR 3990+30 %d, IR 5000+30 %d",
              holding.requests, h.resultOf(2).requests, h.resultOf(4).requests, h.resultOf(5).requests);
        for (quint64 id = 1; id <= 5; ++id)
            QCOMPARE(h.finishedCount(id), 1);
    }

    void sparsePlcProfile()
    {
        ProfileServer server(QStringLiteral("sparse-plc.json"));
        QVERIFY(server.port() != 0);
        Harness h;
        h.connectTo(server.port());
        WAIT_CONNECTED(h);
        h.scan(1, Area::HoldingRegister, 0, 200);
        WAIT_SCAN(h, 1);
        h.scan(2, Area::InputRegister, 0, 120);
        WAIT_SCAN(h, 2);
        h.scan(3, Area::Coil, 0, 64);
        WAIT_SCAN(h, 3);
        h.scan(4, Area::DiscreteInput, 0, 64);
        WAIT_SCAN(h, 4);

        QVERIFY(matches(h.resultOf(1), [](int a) {
            return a < 10 || (a >= 40 && a <= 45) || (a >= 100 && a < 180);
        }));
        QVERIFY(matches(h.resultOf(2), [](int a) { return a < 8 || (a >= 16 && a < 100); }));
        QVERIFY(matches(h.resultOf(3), [](int a) { return a < 8 || (a >= 16 && a < 24); }));
        QVERIFY(matches(h.resultOf(4), [](int a) { return a < 4 || (a >= 16 && a < 24); }));
        QVERIFY(h.resultOf(1).complete);
        QVERIFY(h.resultOf(1).learnedMaxCount > 0 && h.resultOf(1).learnedMaxCount <= 64);
        QCOMPARE(h.resultOf(1).cells.at(100).value, quint16(1000));
        qInfo("sparse-plc requests: HR %d, IR %d, coils %d, DI %d", h.resultOf(1).requests,
              h.resultOf(2).requests, h.resultOf(3).requests, h.resultOf(4).requests);
    }

    void silentDeviceProfile()
    {
        ProfileServer server(QStringLiteral("silent-device.json"));
        QVERIFY(server.port() != 0);
        Harness h;
        h.connectTo(server.port(), 100, 150);
        WAIT_CONNECTED(h);
        h.scan(1, Area::HoldingRegister, 0, 6);
        WAIT_SCAN(h, 1);
        h.scan(2, Area::HoldingRegister, 6, 26, {200, 2});
        WAIT_SCAN(h, 2);
        h.scan(3, Area::HoldingRegister, 32, 4);
        WAIT_SCAN(h, 3);

        QVERIFY(matches(h.resultOf(1), [](int) { return true; }));
        QCOMPARE(h.resultOf(1).cells.at(0).value, quint16(600));
        for (const ScanCell &cell : h.resultOf(2).cells)
            QVERIFY(cell.state == ScanCell::State::NoReply);
        QCOMPARE(h.resultOf(2).timeouts, 1);
        QVERIFY(h.resultOf(2).error.ok());
        QVERIFY(matches(h.resultOf(3), [](int) { return true; }));
        QVERIFY(h.state == ConnectionState::Connected);
        qInfo("silent-device requests: %d, %d, %d", h.resultOf(1).requests, h.resultOf(2).requests,
              h.resultOf(3).requests);
    }

    void zerosDeviceProfile()
    {
        ProfileServer server(QStringLiteral("zeros-device.json"));
        QVERIFY(server.port() != 0);
        Harness h;
        h.connectTo(server.port());
        WAIT_CONNECTED(h);
        h.scan(1, Area::HoldingRegister, 0, 100);
        WAIT_SCAN(h, 1);
        QVERIFY(h.resultOf(1).complete);
        QVERIFY(matches(h.resultOf(1), [](int) { return true; }));
        QCOMPARE(h.resultOf(1).cells.at(0).value, quint16(750));
        QCOMPARE(h.resultOf(1).cells.at(50).value, quint16(0));
        QCOMPARE(floatAt(h.resultOf(1), 20), 55.5f);
        qInfo("zeros-device requests: %d", h.resultOf(1).requests);
    }

    void endsThatNeedNoRequest()
    {
        FakeModbusDevice device;
        QVERIFY(device.start());
        Harness h;
        h.scan(1, Area::HoldingRegister, 0, 10);
        h.sync();
        QCOMPARE(h.finishedCount(1), 1);
        QVERIFY(h.resultOf(1).error.error == ModbusError::NotConnected);

        h.connectTo(device.port());
        WAIT_CONNECTED(h);
        h.scan(2, Area::HoldingRegister, 0, 0);
        h.scan(3, Area::HoldingRegister, 65535, 2);
        h.scan(4, Area::Coil, 0, 8001);
        h.scan(5, Area::HoldingRegister, 0, 10, {0, 2});
        h.sync();
        for (quint64 id = 2; id <= 4; ++id) {
            QCOMPARE(h.finishedCount(id), 1);
            QVERIFY(h.resultOf(id).error.error == ModbusError::InvalidArgument);
        }
        QCOMPARE(h.finishedCount(5), 1);
        QVERIFY(h.resultOf(5).error.ok());
        QVERIFY(!h.resultOf(5).complete);
        QCOMPARE(device.requestCount(), 0);
    }

    void cancelAndSecondScan()
    {
        FakeModbusDevice device;
        device.setResponder(sparseDevice(2));
        QVERIFY(device.start());
        Harness h;
        h.connectTo(device.port());
        WAIT_CONNECTED(h);
        h.scan(1, Area::HoldingRegister, 0, 2000);
        h.scan(2, Area::HoldingRegister, 0, 10);
        h.cancel(2);
        h.cancel(99);
        QTRY_VERIFY_WITH_TIMEOUT(h.progress.value(1).size() >= 2, 5000);
        QCOMPARE(h.finishedCount(2), 1);
        QVERIFY(h.resultOf(2).error.error == ModbusError::InvalidArgument);
        QCOMPARE(h.finishedCount(1), 0);
        h.cancel(1);
        h.cancel(1);
        h.sync();
        QCOMPARE(h.finishedCount(1), 1);
        const ScanResult result = h.resultOf(1);
        QVERIFY(result.cancelled);
        QVERIFY(result.error.ok());
        QVERIFY(!result.complete);
        QVERIFY(knownCells(result) >= h.progress.value(1).last());
        const int sent = device.requestCount();
        QTest::qWait(50);
        QCOMPARE(device.requestCount(), sent);
    }

    void pollingGoesOnAndWritesAreAnswered()
    {
        FakeModbusDevice device;
        device.setResponder(sparseDevice(3));
        QVERIFY(device.start());
        Harness h;
        h.pollTags(2);
        h.connectTo(device.port());
        QTRY_VERIFY_WITH_TIMEOUT(h.batches.size() >= 6, 5000);
        const double before = meanIntervalMs(h.batches, 1);

        const qsizetype first = h.batches.size();
        QElapsedTimer scanning;
        scanning.start();
        h.scan(1, Area::HoldingRegister, 0, 2000);
        QTRY_VERIFY_WITH_TIMEOUT(h.batches.size() >= first + 5, 5000);

        QElapsedTimer answer;
        answer.start();
        h.post([](PollWorker *w) { w->writeRegisters(10, 1, {5}); });
        h.post([](PollWorker *w) { w->readRegisters(11, Area::HoldingRegister, 0, 3); });
        QTRY_VERIFY_WITH_TIMEOUT(h.writes.contains(10) && h.reads.contains(11), 5000);
        QVERIFY2(answer.elapsed() < 1000, qPrintable(QString::number(answer.elapsed())));
        QVERIFY(h.writes.value(10).ok());
        QVERIFY(h.reads.value(11).ok());

        QTRY_VERIFY_WITH_TIMEOUT(h.batches.size() >= first + 12, 5000);
        const double during = meanIntervalMs(h.batches, first);
        QCOMPARE(h.finishedCount(1), 0);
        h.cancel(1);
        h.sync();
        const qint64 elapsed = scanning.elapsed();

        qInfo("poll interval: %.1f ms without scan, %.1f ms with one; %d scan requests in %lld ms",
              before, during, h.resultOf(1).requests, static_cast<long long>(elapsed));
        QVERIFY(during > 80 && during < 140);
        // Far more than one request per cycle: the free time is used.
        QVERIFY(h.resultOf(1).requests > 3 * (h.batches.size() - first));
        for (qsizetype i = first; i < h.batches.size(); ++i)
            QVERIFY(h.batches.at(i).samples.at(0).quality == Quality::Good);

        const QList<int> progress = h.progress.value(1);
        QVERIFY(progress.size() >= 2);
        QVERIFY2(progress.size() <= elapsed / 100 + 1, qPrintable(QString::number(progress.size())));
        QVERIFY(std::is_sorted(progress.begin(), progress.end()));
        QCOMPARE(h.totals.value(1), 2000);
    }

    void scanAdvancesWhenCyclesLeaveNoTime_data()
    {
        QTest::addColumn<int>("delayMs");
        QTest::newRow("cycle longer than the period") << 130;
        QTest::newRow("no room for a second request") << 70;
    }

    void scanAdvancesWhenCyclesLeaveNoTime()
    {
        QFETCH(int, delayMs);
        FakeModbusDevice device;
        device.setResponder(sparseDevice(delayMs));
        QVERIFY(device.start());
        Harness h;
        h.pollTags(1);
        h.connectTo(device.port());
        QTRY_VERIFY_WITH_TIMEOUT(!h.batches.isEmpty(), 5000);
        h.scan(1, Area::HoldingRegister, 0, 2000);
        const qsizetype first = h.batches.size();
        QTRY_VERIFY_WITH_TIMEOUT(h.batches.size() >= first + 5, 8000);
        h.cancel(1);
        h.sync();
        const qsizetype cycles = h.batches.size() - first;
        const int requests = h.resultOf(1).requests;
        qInfo("reply %d ms: %d scan requests in %lld cycles, interval %.1f ms", delayMs, requests,
              static_cast<long long>(cycles), meanIntervalMs(h.batches, first));
        // One request after each cycle.
        QVERIFY(requests >= cycles - 2);
        QVERIFY(requests <= cycles + 2);
    }

    void framesAreCompleteAndGrouped()
    {
        FakeModbusDevice device;
        device.setResponder(sparseDevice(2));
        QVERIFY(device.start());
        Harness h;
        h.pollTags(1);
        QElapsedTimer total;
        total.start();
        h.connectTo(device.port());
        WAIT_CONNECTED(h);
        h.scan(1, Area::HoldingRegister, 0, 500, {150, 2});
        h.post([](PollWorker *w) { w->writeRegisters(10, 1, {5}); });
        h.post([](PollWorker *w) { w->readRegisters(11, Area::HoldingRegister, 0, 3); });
        WAIT_SCAN(h, 1);
        // Right after a request, before the frame timer: the disconnect must send what is left.
        h.post([](PollWorker *w) {
            w->readRegisters(12, Area::HoldingRegister, 0, 1);
            QTimer::singleShot(0, w, &PollWorker::disconnectFrom);
        });
        QTRY_VERIFY_WITH_TIMEOUT(h.state == ConnectionState::Disconnected, 5000);
        const qint64 elapsed = total.elapsed();

        QCOMPARE(h.frames.size(), qsizetype(device.requestCount()));
        for (qsizetype i = 0; i < h.frames.size(); ++i)
            QCOMPARE(h.frames.at(i).seq, quint64(i + 1));
        QCOMPARE(h.framesOf(FrameOrigin::Write), 1);
        QCOMPARE(h.framesOf(FrameOrigin::Read), 2);
        QCOMPARE(h.framesOf(FrameOrigin::Explore), h.resultOf(1).requests);
        QVERIFY(h.framesOf(FrameOrigin::Poll) > 0);
        QVERIFY2(h.frameSignals <= elapsed / 90 + 2, qPrintable(QString::number(h.frameSignals)));
        QVERIFY(h.events.lastIndexOf(QStringLiteral("frames"))
                < h.events.lastIndexOf(toString(ConnectionState::Disconnected)));
    }

    void disconnectAndReconnectEndTheScan()
    {
        FakeModbusDevice device;
        device.setResponder(sparseDevice(2, 200));
        QVERIFY(device.start());
        Harness h;
        h.connectTo(device.port());
        WAIT_CONNECTED(h);

        h.scan(1, Area::HoldingRegister, 0, 2000);
        QTRY_VERIFY_WITH_TIMEOUT(!h.progress.value(1).isEmpty(), 5000);
        h.connectTo(device.port());
        h.sync();
        QCOMPARE(h.finishedCount(1), 1);
        QVERIFY(h.resultOf(1).error.error == ModbusError::NotConnected);
        QVERIFY(knownCells(h.resultOf(1)) > 0);
        QVERIFY(h.events.indexOf(QStringLiteral("frames")) < h.events.indexOf(QStringLiteral("scan 1")));

        h.scan(2, Area::HoldingRegister, 0, 2000);
        QTRY_VERIFY_WITH_TIMEOUT(!h.progress.value(2).isEmpty(), 5000);
        h.disconnectFrom();
        h.disconnectFrom();
        h.sync();
        QCOMPARE(h.finishedCount(2), 1);
        QVERIFY(h.resultOf(2).error.error == ModbusError::NotConnected);
        QVERIFY(knownCells(h.resultOf(2)) > 0);
        QCOMPARE(h.finishedCount(1), 1);
    }

    void lostConnectionEndsTheScan()
    {
        FakeModbusDevice device;
        auto count = std::make_shared<int>(0);
        device.setResponder([count, inner = sparseDevice(1, 200)](const QByteArray &request) {
            if (++*count < 30)
                return inner(request);
            FakeReply reply;
            reply.closeAfter = true;
            return reply;
        });
        QVERIFY(device.start());
        Harness h;
        h.connectTo(device.port());
        WAIT_CONNECTED(h);
        h.scan(1, Area::HoldingRegister, 0, 2000);
        QTRY_VERIFY_WITH_TIMEOUT(h.events.contains(toString(ConnectionState::Reconnecting)), 5000);
        QCOMPARE(h.finishedCount(1), 1);
        QVERIFY(h.resultOf(1).error.error == ModbusError::ConnectionLost);
        QVERIFY(knownCells(h.resultOf(1)) > 0);
        QCOMPARE(h.frames.size(), qsizetype(30));
        const qsizetype scanAt = h.events.indexOf(QStringLiteral("scan 1"));
        QVERIFY(h.events.lastIndexOf(QStringLiteral("frames")) < scanAt);
        QVERIFY(scanAt < h.events.indexOf(toString(ConnectionState::Reconnecting)));
        h.disconnectFrom();
        h.sync();
        QCOMPARE(h.finishedCount(1), 1);
    }

    void aReceiverMayStartTheNextScan()
    {
        FakeModbusDevice device;
        device.setResponder(sparseDevice(0));
        QVERIFY(device.start());
        Harness h;
        // In the worker's thread, inside the emit of scanFinished.
        connect(h.worker, &PollWorker::scanFinished, h.worker,
                [w = h.worker](quint64 id, const ScanResult &) {
                    if (id < 4)
                        w->scanRegisters(id + 1, Area::HoldingRegister, 0, 10, {});
                },
                Qt::DirectConnection);
        h.connectTo(device.port());
        WAIT_CONNECTED(h);
        h.scan(1, Area::HoldingRegister, 0, 10);
        WAIT_SCAN(h, 4);
        for (quint64 id = 1; id <= 4; ++id) {
            QCOMPARE(h.finishedCount(id), 1);
            QVERIFY(h.resultOf(id).complete);
        }

        // Started from the end that a disconnect causes: refused, as not connected.
        h.scan(3, Area::HoldingRegister, 0, 2000);
        h.disconnectFrom();
        h.sync();
        QCOMPARE(h.finishedCount(3), 2);
        QCOMPARE(h.finishedCount(4), 2);
        QVERIFY(h.finished.last().result.error.error == ModbusError::NotConnected);
    }

    void destroyedWhileScanning()
    {
        FakeModbusDevice device;
        device.setResponder(sparseDevice(2));
        QVERIFY(device.start());
        auto h = std::make_unique<Harness>();
        h->connectTo(device.port());
        WAIT_CONNECTED(*h);
        h->scan(1, Area::HoldingRegister, 0, 2000);
        QTRY_VERIFY_WITH_TIMEOUT(!h->progress.value(1).isEmpty(), 5000);
        h.reset();
    }
};

QTEST_GUILESS_MAIN(TstPollScan)
#include "tst_pollscan.moc"
