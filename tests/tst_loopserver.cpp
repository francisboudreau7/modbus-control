#include "LoopController.h"
#include "LoopServer.h"

#include <modbus.h>

#include <QElapsedTimer>
#include <QtTest>

#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>

using namespace mbloop;

namespace {

/// libmodbus client on 127.0.0.1:port.
class Client
{
public:
    explicit Client(quint16 port, int unit = 1)
    {
        m_ctx = modbus_new_tcp("127.0.0.1", port);
        if (!m_ctx)
            return;
        modbus_set_slave(m_ctx, unit);
        modbus_set_response_timeout(m_ctx, 2, 0);
        if (modbus_connect(m_ctx) == -1) {
            modbus_free(m_ctx);
            m_ctx = nullptr;
        }
    }
    ~Client()
    {
        if (m_ctx) {
            modbus_close(m_ctx);
            modbus_free(m_ctx);
        }
    }
    bool connected() const { return m_ctx != nullptr; }
    modbus_t *ctx() const { return m_ctx; }

    static float toFloat(const uint16_t *r)
    {
        const std::uint32_t bits = (std::uint32_t(r[0]) << 16) | r[1];
        float f = 0;
        std::memcpy(&f, &bits, sizeof(f));
        return f;
    }
    static void fromFloat(float f, uint16_t *r)
    {
        std::uint32_t bits = 0;
        std::memcpy(&bits, &f, sizeof(bits));
        r[0] = static_cast<uint16_t>(bits >> 16);
        r[1] = static_cast<uint16_t>(bits & 0xFFFF);
    }

    bool readPv(float *pv)
    {
        uint16_t r[2];
        if (modbus_read_input_registers(m_ctx, 0, 2, r) != 2)
            return false;
        *pv = toFloat(r);
        return true;
    }
    bool readSpOut(float *sp, float *out)
    {
        uint16_t r[4];
        if (modbus_read_registers(m_ctx, 0, 4, r) != 4)
            return false;
        *sp = toFloat(r);
        *out = toFloat(r + 2);
        return true;
    }
    int writeFloat(int address, float value)
    {
        uint16_t r[2];
        fromFloat(value, r);
        return modbus_write_registers(m_ctx, address, 2, r);
    }

private:
    modbus_t *m_ctx = nullptr;
};

constexpr int kIllegalAddress = EMBXILADD;
constexpr int kIllegalValue = EMBXILVAL;

} // namespace

class TstLoopServer : public QObject
{
    Q_OBJECT
private slots:
    void startAndPort();
    void startTwiceAndPortInUse();
    void readsPublishedValues();
    void writeOutAndSp();
    void writeBoth();
    void invalidRequests();
    void invalidValues();
    void unframedFunctionCodes();
    void resetAndScenarioDropPendingWrites();
    void anyUnitId();
    void clientCountFollowsConnections();
    void stopWithClientIsQuick();

    void controllerAdvancesByWallTimeAndSpeed();
    void controllerSpeedRounding();
    void controllerPauseStopsTime();
    void controllerModbusWritesReachModel();
    void controllerFaceplateSetPublishesAtOnce();
    void controllerCurrentScenarioAndReset();
    void autoModeRefusesOutWrites();
    void coilReadsAndWrites();
    void coilRefusals();
    void coilPublishKeepsPendingWrite();
    void controllerCoilSwitchesMode();
    void relayCoilReadsAndWrites();
    void relayRegistersReadsAndWrites();
    void relayRegistersRefusals();
    void controllerRelayViaModbus();
    void manualCoilEndsRelay();
    void pumpResetStartsAtLevel();
    void stemRegisters();
    void disturbanceRegisters();
    void disturbanceSlotsContiguous();
    void controllerDisturbanceWritesReachProcess();
    void controllerSetProcessConfiguresSlots();
};

void TstLoopServer::startAndPort()
{
    LoopServer server;
    QCOMPARE(server.port(), quint16(0));
    QString error;
    QVERIFY2(server.start(QStringLiteral("127.0.0.1"), 0, &error), qPrintable(error));
    QVERIFY(server.port() != 0);
    server.stop();
    QCOMPARE(server.port(), quint16(0));
    // restartable
    QVERIFY2(server.start(QStringLiteral("127.0.0.1"), 0, &error), qPrintable(error));
    Client c(server.port());
    QVERIFY(c.connected());
}

void TstLoopServer::startTwiceAndPortInUse()
{
    LoopServer a;
    QString error;
    QVERIFY(a.start(QStringLiteral("127.0.0.1"), 0, &error));
    QVERIFY(!a.start(QStringLiteral("127.0.0.1"), 0, &error));
    QVERIFY(!error.isEmpty());

    LoopServer b;
    error.clear();
    QVERIFY(!b.start(QStringLiteral("127.0.0.1"), a.port(), &error));
    QVERIFY(!error.isEmpty());
    QCOMPARE(b.port(), quint16(0));
}

void TstLoopServer::readsPublishedValues()
{
    LoopServer server;
    QVERIFY(server.start(QStringLiteral("127.0.0.1"), 0));
    server.publish(37.5f, 42.25f, 61.0f);
    Client c(server.port());
    QVERIFY(c.connected());
    float pv = 0, sp = 0, out = 0;
    QVERIFY(c.readPv(&pv));
    QCOMPARE(pv, 37.5f);
    QVERIFY(c.readSpOut(&sp, &out));
    QCOMPARE(sp, 42.25f);
    QCOMPARE(out, 61.0f);

    // raw word order: ABCD, high word first (37.5f = 0x42160000)
    uint16_t raw[2];
    QCOMPARE(modbus_read_input_registers(c.ctx(), 0, 2, raw), 2);
    QCOMPARE(int(raw[0]), 0x4216);
    QCOMPARE(int(raw[1]), 0x0000);

    // OUT alone and SP alone
    uint16_t r2[2];
    QCOMPARE(modbus_read_registers(c.ctx(), 2, 2, r2), 2);
    QCOMPARE(Client::toFloat(r2), 61.0f);
    QCOMPARE(modbus_read_registers(c.ctx(), 0, 2, r2), 2);
    QCOMPARE(Client::toFloat(r2), 42.25f);

    server.publish(10.0f, 20.0f, 30.0f);
    QVERIFY(c.readPv(&pv));
    QCOMPARE(pv, 10.0f);
    QVERIFY(c.readSpOut(&sp, &out));
    QCOMPARE(sp, 20.0f);
    QCOMPARE(out, 30.0f);
}

void TstLoopServer::writeOutAndSp()
{
    LoopServer server;
    QVERIFY(server.start(QStringLiteral("127.0.0.1"), 0));
    server.publish(50.0f, 50.0f, 50.0f);
    Client c(server.port());
    QVERIFY(c.connected());

    LoopServer::Writes w = server.takeWrites();
    QVERIFY(!w.spWritten && !w.outWritten);

    QCOMPARE(c.writeFloat(2, 72.5f), 2);
    w = server.takeWrites();
    QVERIFY(w.outWritten);
    QVERIFY(!w.spWritten);
    QCOMPARE(w.out, 72.5f);
    QVERIFY(!server.takeWrites().outWritten); // cleared

    float sp = 0, out = 0;
    QVERIFY(c.readSpOut(&sp, &out));
    QCOMPARE(out, 72.5f); // read back at once, before any publish
    QCOMPARE(sp, 50.0f);

    QCOMPARE(c.writeFloat(0, 33.0f), 2);
    w = server.takeWrites();
    QVERIFY(w.spWritten);
    QVERIFY(!w.outWritten);
    QCOMPARE(w.sp, 33.0f);
    QVERIFY(c.readSpOut(&sp, &out));
    QCOMPARE(sp, 33.0f);
    QCOMPARE(out, 72.5f);

    // boundaries are accepted
    QCOMPARE(c.writeFloat(2, 0.0f), 2);
    QCOMPARE(c.writeFloat(2, 100.0f), 2);
    QVERIFY(server.takeWrites().outWritten);
}

void TstLoopServer::writeBoth()
{
    LoopServer server;
    QVERIFY(server.start(QStringLiteral("127.0.0.1"), 0));
    Client c(server.port());
    QVERIFY(c.connected());
    uint16_t r[4];
    Client::fromFloat(11.0f, r);
    Client::fromFloat(22.0f, r + 2);
    QCOMPARE(modbus_write_registers(c.ctx(), 0, 4, r), 4);
    const LoopServer::Writes w = server.takeWrites();
    QVERIFY(w.spWritten && w.outWritten);
    QCOMPARE(w.sp, 11.0f);
    QCOMPARE(w.out, 22.0f);
}

void TstLoopServer::invalidRequests()
{
    LoopServer server;
    QVERIFY(server.start(QStringLiteral("127.0.0.1"), 0));
    server.publish(1.0f, 2.0f, 3.0f);
    Client c(server.port());
    QVERIFY(c.connected());

    uint16_t buf[8] = {};
    // FC04 count 1, or not starting at 0, or too many
    errno = 0;
    QCOMPARE(modbus_read_input_registers(c.ctx(), 0, 1, buf), -1);
    QCOMPARE(errno, kIllegalAddress);
    QCOMPARE(modbus_read_input_registers(c.ctx(), 1, 1, buf), -1);
    QCOMPARE(errno, kIllegalAddress);
    // 1.4.2: input registers 0-3 are served (PV + valve position); FC04 count 4 is valid now, so
    // the limits are beyond it, an odd start and an odd count
    QCOMPARE(modbus_read_input_registers(c.ctx(), 0, 6, buf), -1);
    QCOMPARE(errno, kIllegalAddress);
    QCOMPARE(modbus_read_input_registers(c.ctx(), 2, 4, buf), -1);
    QCOMPARE(errno, kIllegalAddress);
    QCOMPARE(modbus_read_input_registers(c.ctx(), 3, 1, buf), -1);
    QCOMPARE(errno, kIllegalAddress);
    QCOMPARE(modbus_read_input_registers(c.ctx(), 0, 3, buf), -1);
    QCOMPARE(errno, kIllegalAddress);
    // FC03 at 1, odd count, beyond the map, address 4
    QCOMPARE(modbus_read_registers(c.ctx(), 1, 2, buf), -1);
    QCOMPARE(errno, kIllegalAddress);
    QCOMPARE(modbus_read_registers(c.ctx(), 0, 1, buf), -1);
    QCOMPARE(errno, kIllegalAddress);
    QCOMPARE(modbus_read_registers(c.ctx(), 0, 3, buf), -1);
    QCOMPARE(errno, kIllegalAddress);
    QCOMPARE(modbus_read_registers(c.ctx(), 2, 8, buf), -1);
    QCOMPARE(errno, kIllegalAddress);
    QCOMPARE(modbus_read_registers(c.ctx(), 8, 2, buf), -1);
    QCOMPARE(errno, kIllegalAddress);
    QCOMPARE(modbus_read_registers(c.ctx(), 5, 2, buf), -1);
    QCOMPARE(errno, kIllegalAddress);
    // FC06
    QCOMPARE(modbus_write_register(c.ctx(), 2, 0x4000), -1);
    QCOMPARE(errno, kIllegalAddress);
    // FC16: one register, split, wrong address
    QCOMPARE(modbus_write_registers(c.ctx(), 2, 1, buf), -1);
    QCOMPARE(errno, kIllegalAddress);
    QCOMPARE(modbus_write_registers(c.ctx(), 1, 2, buf), -1);
    QCOMPARE(errno, kIllegalAddress);
    QCOMPARE(modbus_write_registers(c.ctx(), 8, 2, buf), -1);
    QCOMPARE(errno, kIllegalAddress);
    QCOMPARE(modbus_write_registers(c.ctx(), 5, 2, buf), -1);
    QCOMPARE(errno, kIllegalAddress);
    QCOMPARE(modbus_write_registers(c.ctx(), 6, 4, buf), -1); // beyond holding register 7
    QCOMPARE(errno, kIllegalAddress);
    // other function codes
    uint8_t bits[2];
    QCOMPARE(modbus_read_bits(c.ctx(), 0, 2, bits), -1);
    QCOMPARE(errno, kIllegalAddress);
    QCOMPARE(modbus_write_bit(c.ctx(), 2, 1), -1); // only coils 0 and 1 exist
    QCOMPARE(errno, kIllegalAddress);
    QCOMPARE(modbus_read_input_bits(c.ctx(), 0, 1, bits), -1); // no discrete inputs
    QCOMPARE(errno, kIllegalAddress);
    QCOMPARE(modbus_write_and_read_registers(c.ctx(), 0, 2, buf, 0, 2, buf + 4), -1);
    QCOMPARE(errno, kIllegalAddress);

    // nothing was written, the connection is still fine
    QVERIFY(!server.takeWrites().outWritten);
    float sp = 0, out = 0;
    QVERIFY(c.readSpOut(&sp, &out));
    QCOMPARE(sp, 2.0f);
    QCOMPARE(out, 3.0f);
}

void TstLoopServer::unframedFunctionCodes()
{
    LoopServer server;
    QVERIFY(server.start(QStringLiteral("127.0.0.1"), 0));
    server.publish(1.0f, 2.0f, 3.0f);
    Client c(server.port());
    QVERIFY(c.connected());

    // libmodbus does not know how long these are: the rest of the MBAP frame must be dropped.
    const uint8_t fc43[] = {1, 0x2B, 0x0E, 0x01, 0x00}; // read device identification
    const uint8_t fc08[] = {1, 0x08, 0x00, 0x00, 0xA5, 0x37, 0x12, 0x34}; // diagnostics, long data
    const struct { const uint8_t *req; int len; uint8_t fc; } cases[] = {
        {fc43, int(sizeof(fc43)), 0x2B}, {fc08, int(sizeof(fc08)), 0x08}};
    for (int round = 0; round < 2; ++round) {
        for (const auto &t : cases) {
            uint8_t rsp[MODBUS_TCP_MAX_ADU_LENGTH] = {};
            QVERIFY(modbus_send_raw_request(c.ctx(), t.req, t.len) > 0);
            const int rc = modbus_receive_confirmation(c.ctx(), rsp);
            QVERIFY2(rc >= 9 || rc == -1, "reply expected");
            if (rc >= 9) {
                QCOMPARE(int(rsp[7]), 0x80 | t.fc);
                QCOMPARE(int(rsp[8]), 2);
            } else {
                QCOMPARE(errno, kIllegalAddress); // libmodbus reports the exception as an error
            }
            // the connection is still in step: a normal read right after works
            float sp = 0, out = 0;
            QVERIFY(c.readSpOut(&sp, &out));
            QCOMPARE(sp, 2.0f);
            QCOMPARE(out, 3.0f);
        }
    }
    QCOMPARE(server.clientCount(), 1);
}

void TstLoopServer::invalidValues()
{
    LoopServer server;
    QVERIFY(server.start(QStringLiteral("127.0.0.1"), 0));
    server.publish(1.0f, 20.0f, 30.0f);
    Client c(server.port());
    QVERIFY(c.connected());

    const float bad[] = {150.0f, -0.5f, 100.01f, std::numeric_limits<float>::quiet_NaN(),
                         std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity()};
    for (const float v : bad) {
        errno = 0;
        QCOMPARE(c.writeFloat(2, v), -1);
        QCOMPARE(errno, kIllegalValue);
        QCOMPARE(c.writeFloat(0, v), -1);
        QCOMPARE(errno, kIllegalValue);
    }
    // one good and one bad value in one request: nothing is written
    uint16_t r[4];
    Client::fromFloat(55.0f, r);
    Client::fromFloat(150.0f, r + 2);
    QCOMPARE(modbus_write_registers(c.ctx(), 0, 4, r), -1);
    QCOMPARE(errno, kIllegalValue);

    const LoopServer::Writes w = server.takeWrites();
    QVERIFY(!w.spWritten && !w.outWritten);
    float sp = 0, out = 0;
    QVERIFY(c.readSpOut(&sp, &out));
    QCOMPARE(sp, 20.0f);
    QCOMPARE(out, 30.0f);
}

void TstLoopServer::anyUnitId()
{
    LoopServer server;
    QVERIFY(server.start(QStringLiteral("127.0.0.1"), 0));
    server.publish(12.0f, 13.0f, 14.0f);
    for (const int unit : {7, 1, 247, 255}) {
        Client c(server.port(), unit);
        QVERIFY(c.connected());
        float pv = 0;
        QVERIFY2(c.readPv(&pv), qPrintable(QStringLiteral("unit %1").arg(unit)));
        QCOMPARE(pv, 12.0f);
    }
}

void TstLoopServer::clientCountFollowsConnections()
{
    LoopServer server;
    QVERIFY(server.start(QStringLiteral("127.0.0.1"), 0));
    QCOMPARE(server.clientCount(), 0);
    {
        Client a(server.port());
        QVERIFY(a.connected());
        float pv = 0;
        QVERIFY(a.readPv(&pv));
        QCOMPARE(server.clientCount(), 1);
        {
            Client b(server.port());
            QVERIFY(b.connected());
            QVERIFY(b.readPv(&pv));
            QCOMPARE(server.clientCount(), 2);
        }
        QTRY_COMPARE_WITH_TIMEOUT(server.clientCount(), 1, 3000);
    }
    QTRY_COMPARE_WITH_TIMEOUT(server.clientCount(), 0, 3000);
}

void TstLoopServer::stopWithClientIsQuick()
{
    LoopServer server;
    QVERIFY(server.start(QStringLiteral("127.0.0.1"), 0));
    Client c(server.port());
    QVERIFY(c.connected());
    float pv = 0;
    QVERIFY(c.readPv(&pv));
    QElapsedTimer t;
    t.start();
    server.stop();
    QVERIFY2(t.elapsed() < 1000, qPrintable(QString::number(t.elapsed())));
    QCOMPARE(server.clientCount(), 0);
    QVERIFY(!c.readPv(&pv)); // connection is gone
}

// ---- LoopController ----

void TstLoopServer::controllerAdvancesByWallTimeAndSpeed()
{
    LoopController ctl;
    const double t0 = ctl.model().state().timeS;
    // process time = wall time x speed factor (x1 = real time)
    ctl.tickFor(0.2);
    QVERIFY(std::abs(ctl.model().state().timeS - t0 - 0.2) < 0.02);
    ctl.setSpeedFactor(2);
    ctl.tickFor(0.2);
    QVERIFY(std::abs(ctl.model().state().timeS - t0 - 0.6) < 0.02);
    ctl.setSpeedFactor(5);
    ctl.tickFor(0.1);
    QVERIFY(std::abs(ctl.model().state().timeS - t0 - 1.1) < 0.02);
}

void TstLoopServer::controllerSpeedRounding()
{
    LoopController ctl;
    QSignalSpy spy(&ctl, &LoopController::speedFactorChanged);
    QCOMPARE(ctl.speedFactor(), 1.0);
    ctl.setSpeedFactor(1.0);
    QCOMPARE(spy.count(), 0);
    ctl.setSpeedFactor(2.4);
    QCOMPARE(ctl.speedFactor(), 2.0);
    ctl.setSpeedFactor(4.0);
    QCOMPARE(ctl.speedFactor(), 5.0);
    ctl.setSpeedFactor(7.0);
    QCOMPARE(ctl.speedFactor(), 5.0);
    ctl.setSpeedFactor(10.0); // x10 no longer exists
    QCOMPARE(ctl.speedFactor(), 5.0);
    ctl.setSpeedFactor(100.0);
    QCOMPARE(ctl.speedFactor(), 5.0);
    ctl.setSpeedFactor(-3.0);
    QCOMPARE(ctl.speedFactor(), 1.0);
    QCOMPARE(spy.count(), 3); // 1->2, 2->5, 5->1
}

void TstLoopServer::controllerPauseStopsTime()
{
    LoopController ctl;
    QSignalSpy paused(&ctl, &LoopController::pausedChanged);
    QSignalSpy changed(&ctl, &LoopController::stateChanged);
    QVERIFY(!ctl.isPaused());
    ctl.setPaused(true);
    ctl.setPaused(true);
    QCOMPARE(paused.count(), 1);
    QVERIFY(ctl.isPaused());
    const double t0 = ctl.model().state().timeS;
    ctl.tickFor(1.0);
    QCOMPARE(ctl.model().state().timeS, t0);
    QCOMPARE(changed.count(), 1); // still published and signalled
    ctl.setPaused(false);
    QCOMPARE(paused.count(), 2);
    ctl.tickFor(1.0);
    QVERIFY(std::abs(ctl.model().state().timeS - t0 - 1.0) < 0.02);
}

void TstLoopServer::controllerModbusWritesReachModel()
{
    LoopController ctl;
    QString error;
    QVERIFY2(ctl.startServer(QStringLiteral("127.0.0.1"), 0, &error), qPrintable(error));
    Client c(ctl.server().port());
    QVERIFY(c.connected());

    QCOMPARE(c.writeFloat(2, 30.0f), 2);
    QCOMPARE(c.writeFloat(0, 65.0f), 2);
    ctl.tickFor(0.05);
    QCOMPARE(ctl.model().state().outPct, 30.0);
    QCOMPARE(ctl.model().state().spPct, 65.0);

    // PV published after the tick
    float pv = -1;
    QVERIFY(c.readPv(&pv));
    QCOMPARE(pv, static_cast<float>(ctl.model().state().pvPct));
    float sp = 0, out = 0;
    QVERIFY(c.readSpOut(&sp, &out));
    QCOMPARE(sp, 65.0f);
    QCOMPARE(out, 30.0f);

    // rejected writes never reach the model
    QCOMPARE(c.writeFloat(2, 150.0f), -1);
    ctl.tickFor(0.05);
    QCOMPARE(ctl.model().state().outPct, 30.0);
}

void TstLoopServer::controllerFaceplateSetPublishesAtOnce()
{
    LoopController ctl;
    QString error;
    QVERIFY2(ctl.startServer(QStringLiteral("127.0.0.1"), 0, &error), qPrintable(error));
    Client c(ctl.server().port());
    QVERIFY(c.connected());

    ctl.setOut(70.0);
    ctl.setSp(40.0);
    float sp = 0, out = 0;
    QVERIFY(c.readSpOut(&sp, &out)); // no tick in between
    QCOMPARE(out, 70.0f);
    QCOMPARE(sp, 40.0f);

    // a Modbus write that was not yet ticked does not overwrite a later faceplate change
    QCOMPARE(c.writeFloat(2, 10.0f), 2);
    ctl.setOut(80.0);
    ctl.tickFor(0.05);
    QCOMPARE(ctl.model().state().outPct, 80.0);
    QVERIFY(c.readSpOut(&sp, &out));
    QCOMPARE(out, 80.0f);

    ctl.setPumpSpeed(60.0);
    ctl.setHvOpening(25.0);
    QCOMPARE(ctl.model().params().pumpSpeedPct, 60.0);
    QCOMPARE(ctl.model().params().hvOpeningPct, 25.0);
}

void TstLoopServer::resetAndScenarioDropPendingWrites()
{
    LoopController ctl;
    QString error;
    QVERIFY2(ctl.startServer(QStringLiteral("127.0.0.1"), 0, &error), qPrintable(error));
    Client c(ctl.server().port());
    QVERIFY(c.connected());

    QCOMPARE(c.writeFloat(2, 10.0f), 2); // not ticked yet
    ctl.resetState();
    ctl.tickFor(0.05);
    QCOMPARE(ctl.model().state().outPct, 50.0);
    float sp = 0, out = 0;
    QVERIFY(c.readSpOut(&sp, &out));
    QCOMPARE(out, 50.0f);

    Scenario s;
    s.state = Scenario::State{};
    s.state->levelPct = 40.0;
    s.state->outPct = 20.0;
    s.state->spPct = 60.0;
    s.state->stemPct = 20.0;
    QCOMPARE(c.writeFloat(2, 90.0f), 2);
    QCOMPARE(c.writeFloat(0, 5.0f), 2);
    ctl.loadScenario(s);
    ctl.tickFor(0.05);
    QCOMPARE(ctl.model().state().outPct, 20.0);
    QCOMPARE(ctl.model().state().spPct, 60.0);
    QVERIFY(c.readSpOut(&sp, &out));
    QCOMPARE(out, 20.0f);
    QCOMPARE(sp, 60.0f);
}

void TstLoopServer::controllerCurrentScenarioAndReset()
{
    LoopController ctl;
    ctl.setOut(35.0);
    ctl.setSp(45.0);
    ctl.setPumpSpeed(80.0);
    ctl.setSpeedFactor(2);
    const Scenario s = ctl.currentScenario();
    QCOMPARE(s.params.pumpSpeedPct, 80.0);
    QCOMPARE(s.speedFactor, 2.0);
    QVERIFY(s.state.has_value());
    QCOMPARE(s.state->outPct, 35.0);
    QCOMPARE(s.state->spPct, 45.0);

    QSignalSpy changed(&ctl, &LoopController::stateChanged);
    ctl.resetState();
    QCOMPARE(changed.count(), 1);
    QCOMPARE(ctl.model().params().pumpSpeedPct, 80.0); // settings kept
    QCOMPARE(ctl.model().state().timeS, 0.0);
    QCOMPARE(ctl.speedFactor(), 2.0);

    Scenario other;
    other.speedFactor = 5.0;
    other.params.hvOpeningPct = 30.0;
    QSignalSpy speedSpy(&ctl, &LoopController::speedFactorChanged);
    ctl.loadScenario(other);
    QCOMPARE(ctl.speedFactor(), 5.0);
    QCOMPARE(speedSpy.count(), 1);
    QCOMPARE(changed.count(), 2);
}

void TstLoopServer::autoModeRefusesOutWrites()
{
    LoopController ctl;
    QString error;
    QVERIFY2(ctl.startServer(QStringLiteral("127.0.0.1"), 0, &error), qPrintable(error));
    Client c(ctl.server().port());
    QVERIFY(c.connected());

    ctl.setAuto(true);
    QVERIFY(ctl.model().isAuto());
    errno = 0;
    QCOMPARE(c.writeFloat(2, 80.0f), -1);
    QCOMPARE(errno, kIllegalValue);
    uint16_t r[4];
    Client::fromFloat(11.0f, r);
    Client::fromFloat(22.0f, r + 2);
    errno = 0;
    QCOMPARE(modbus_write_registers(c.ctx(), 0, 4, r), -1); // SP + OUT together: nothing written
    QCOMPARE(errno, kIllegalValue);
    const LoopServer::Writes w = ctl.server().takeWrites();
    QVERIFY(!w.outWritten && !w.spWritten);
    ctl.tickFor(0.05);
    QVERIFY(ctl.model().state().outPct != 80.0);
    QCOMPARE(ctl.model().state().spPct, 50.0);

    QCOMPARE(c.writeFloat(0, 63.0f), 2); // SP is still accepted
    ctl.tickFor(0.05);
    QCOMPARE(ctl.model().state().spPct, 63.0);

    ctl.setAuto(false);
    QCOMPARE(c.writeFloat(2, 35.0f), 2);
    ctl.tickFor(0.05);
    QCOMPARE(ctl.model().state().outPct, 35.0);

    // resetState goes back to Manual with OUT writable
    ctl.setAuto(true);
    ctl.resetState();
    QVERIFY(!ctl.model().isAuto());
    QCOMPARE(c.writeFloat(2, 20.0f), 2);
}

void TstLoopServer::coilReadsAndWrites()
{
    LoopServer server;
    QVERIFY(server.start(QStringLiteral("127.0.0.1"), 0));
    Client c(server.port());
    QVERIFY(c.connected());

    uint8_t bit = 7;
    QCOMPARE(modbus_read_bits(c.ctx(), 0, 1, &bit), 1); // default: Auto
    QCOMPARE(int(bit), 0);
    server.publishManual(true);
    QCOMPARE(modbus_read_bits(c.ctx(), 0, 1, &bit), 1);
    QCOMPARE(int(bit), 1);
    server.publishManual(false);
    QCOMPARE(modbus_read_bits(c.ctx(), 0, 1, &bit), 1);
    QCOMPARE(int(bit), 0);
    QVERIFY(!server.takeWrites().modeWritten);

    // FC05 ON: reads back at once and is reported once.
    QCOMPARE(modbus_write_bit(c.ctx(), 0, 1), 1);
    QCOMPARE(modbus_read_bits(c.ctx(), 0, 1, &bit), 1);
    QCOMPARE(int(bit), 1);
    LoopServer::Writes w = server.takeWrites();
    QVERIFY(w.modeWritten);
    QVERIFY(w.manual);
    QVERIFY(!w.spWritten && !w.outWritten);
    QVERIFY(!server.takeWrites().modeWritten);

    // FC05 OFF, then FC15 with one coil.
    QCOMPARE(modbus_write_bit(c.ctx(), 0, 0), 1);
    w = server.takeWrites();
    QVERIFY(w.modeWritten);
    QVERIFY(!w.manual);
    const uint8_t on = 1;
    QCOMPARE(modbus_write_bits(c.ctx(), 0, 1, &on), 1);
    QCOMPARE(modbus_read_bits(c.ctx(), 0, 1, &bit), 1);
    QCOMPARE(int(bit), 1);
    w = server.takeWrites();
    QVERIFY(w.modeWritten);
    QVERIFY(w.manual);

    // Accepted also while OUT is closed (Auto), and registers keep working.
    server.setOutWritable(false);
    QCOMPARE(modbus_write_bit(c.ctx(), 0, 0), 1);
    QVERIFY(server.takeWrites().modeWritten);
    float sp = 0, out = 0;
    QVERIFY(c.readSpOut(&sp, &out));
}

void TstLoopServer::coilRefusals()
{
    LoopServer server;
    QVERIFY(server.start(QStringLiteral("127.0.0.1"), 0));
    Client c(server.port());
    QVERIFY(c.connected());

    uint8_t bits[4] = {};
    const uint8_t two[2] = {1, 1};
    errno = 0;
    QCOMPARE(modbus_read_bits(c.ctx(), 0, 2, bits), -1);
    QCOMPARE(errno, kIllegalAddress);
    QCOMPARE(modbus_read_bits(c.ctx(), 2, 1, bits), -1);
    QCOMPARE(errno, kIllegalAddress);
    QCOMPARE(modbus_read_bits(c.ctx(), 1, 2, bits), -1);
    QCOMPARE(errno, kIllegalAddress);
    QCOMPARE(modbus_write_bit(c.ctx(), 2, 1), -1);
    QCOMPARE(errno, kIllegalAddress);
    QCOMPARE(modbus_write_bits(c.ctx(), 0, 2, two), -1);
    QCOMPARE(errno, kIllegalAddress);
    QCOMPARE(modbus_write_bits(c.ctx(), 2, 1, two), -1);
    QCOMPARE(errno, kIllegalAddress);
    QCOMPARE(modbus_read_input_bits(c.ctx(), 0, 1, bits), -1);
    QCOMPARE(errno, kIllegalAddress);

    // FC05 with a value other than 0xFF00 / 0x0000: illegal data value.
    const uint8_t badValue[] = {1, 0x05, 0x00, 0x00, 0x12, 0x34};
    uint8_t rsp[MODBUS_TCP_MAX_ADU_LENGTH] = {};
    QVERIFY(modbus_send_raw_request(c.ctx(), badValue, int(sizeof(badValue))) > 0);
    errno = 0;
    const int rc = modbus_receive_confirmation(c.ctx(), rsp);
    if (rc >= 9) {
        QCOMPARE(int(rsp[7]), 0x85);
        QCOMPARE(int(rsp[8]), 3);
    } else {
        QCOMPARE(rc, -1);
        QCOMPARE(errno, kIllegalValue); // libmodbus reports the exception as an error
    }

    QVERIFY(!server.takeWrites().modeWritten);
    uint8_t bit = 9;
    QCOMPARE(modbus_read_bits(c.ctx(), 0, 1, &bit), 1); // still in step
    QCOMPARE(int(bit), 0);
}

void TstLoopServer::coilPublishKeepsPendingWrite()
{
    // A client write not yet taken by the model wins over the model's older mode.
    LoopServer server;
    QVERIFY(server.start(QStringLiteral("127.0.0.1"), 0));
    Client c(server.port());
    QVERIFY(c.connected());
    QCOMPARE(modbus_write_bit(c.ctx(), 0, 1), 1);
    server.publishManual(false);
    uint8_t bit = 0;
    QCOMPARE(modbus_read_bits(c.ctx(), 0, 1, &bit), 1);
    QCOMPARE(int(bit), 1);
    QVERIFY(server.takeWrites().modeWritten);
    server.publishManual(false);
    QCOMPARE(modbus_read_bits(c.ctx(), 0, 1, &bit), 1);
    QCOMPARE(int(bit), 0);
}

void TstLoopServer::controllerCoilSwitchesMode()
{
    LoopController ctl;
    QString error;
    QVERIFY2(ctl.startServer(QStringLiteral("127.0.0.1"), 0, &error), qPrintable(error));
    Client c(ctl.server().port());
    QVERIFY(c.connected());

    // Starts in Manual: the coil reads ON.
    QVERIFY(!ctl.model().isAuto());
    uint8_t bit = 0;
    QCOMPARE(modbus_read_bits(c.ctx(), 0, 1, &bit), 1);
    QCOMPARE(int(bit), 1);

    // Coil OFF = Auto, bumplessly (OUT stays where it was), and OUT closes to clients.
    QCOMPARE(c.writeFloat(2, 40.0f), 2);
    ctl.tickFor(0.05);
    QCOMPARE(ctl.model().state().outPct, 40.0);
    QSignalSpy changed(&ctl, &LoopController::stateChanged);
    QCOMPARE(modbus_write_bit(c.ctx(), 0, 0), 1);
    ctl.tickFor(0.05);
    QVERIFY(ctl.model().isAuto());
    QVERIFY(changed.count() >= 1);
    QVERIFY(std::abs(ctl.model().state().outPct - 40.0) < 1.0);
    QCOMPARE(modbus_read_bits(c.ctx(), 0, 1, &bit), 1);
    QCOMPARE(int(bit), 0);
    errno = 0;
    QCOMPARE(c.writeFloat(2, 80.0f), -1);
    QCOMPARE(errno, kIllegalValue);

    // Writing the mode already in force changes nothing.
    QCOMPARE(modbus_write_bit(c.ctx(), 0, 0), 1);
    ctl.tickFor(0.05);
    QVERIFY(ctl.model().isAuto());

    // The faceplate's A/M button (setAuto) is published too.
    ctl.setAuto(false);
    QCOMPARE(modbus_read_bits(c.ctx(), 0, 1, &bit), 1);
    QCOMPARE(int(bit), 1);
    QCOMPARE(c.writeFloat(2, 30.0f), 2); // OUT writable again
    ctl.tickFor(0.05);
    QCOMPARE(ctl.model().state().outPct, 30.0);
    ctl.setAuto(true);
    QCOMPARE(modbus_read_bits(c.ctx(), 0, 1, &bit), 1);
    QCOMPARE(int(bit), 0);

    // Coil ON = Manual again, through FC15.
    const uint8_t on = 1;
    QCOMPARE(modbus_write_bits(c.ctx(), 0, 1, &on), 1);
    ctl.tickFor(0.05);
    QVERIFY(!ctl.model().isAuto());
    QCOMPARE(c.writeFloat(2, 20.0f), 2);

    // A reset goes back to Manual and the coil follows.
    ctl.setAuto(true);
    ctl.resetState();
    QCOMPARE(modbus_read_bits(c.ctx(), 0, 1, &bit), 1);
    QCOMPARE(int(bit), 1);
}

void TstLoopServer::relayCoilReadsAndWrites()
{
    LoopServer server;
    QVERIFY(server.start(QStringLiteral("127.0.0.1"), 0));
    Client c(server.port());
    QVERIFY(c.connected());

    uint8_t bit = 7;
    QCOMPARE(modbus_read_bits(c.ctx(), 1, 1, &bit), 1); // default: off
    QCOMPARE(int(bit), 0);
    server.publishRelay(true, 10.0f, 0.5f);
    QCOMPARE(modbus_read_bits(c.ctx(), 1, 1, &bit), 1);
    QCOMPARE(int(bit), 1);
    server.publishRelay(false, 10.0f, 0.5f);
    QVERIFY(!server.takeWrites().relayWritten);

    // FC05 ON: reads back at once, reported once, coil 0 unaffected.
    QCOMPARE(modbus_write_bit(c.ctx(), 1, 1), 1);
    QCOMPARE(modbus_read_bits(c.ctx(), 1, 1, &bit), 1);
    QCOMPARE(int(bit), 1);
    QCOMPARE(modbus_read_bits(c.ctx(), 0, 1, &bit), 1);
    QCOMPARE(int(bit), 0);
    LoopServer::Writes w = server.takeWrites();
    QVERIFY(w.relayWritten);
    QVERIFY(w.relayOn);
    QVERIFY(!w.modeWritten && !w.spWritten && !w.outWritten);
    QVERIFY(!server.takeWrites().relayWritten);

    // A pending client write wins over the model's older value.
    server.publishRelay(false, 10.0f, 0.5f);
    QCOMPARE(modbus_write_bit(c.ctx(), 1, 0), 1);
    server.publishRelay(true, 10.0f, 0.5f);
    QCOMPARE(modbus_read_bits(c.ctx(), 1, 1, &bit), 1);
    QCOMPARE(int(bit), 0);
    QVERIFY(!server.takeWrites().relayOn);

    // FC15 with one coil.
    const uint8_t on = 1;
    QCOMPARE(modbus_write_bits(c.ctx(), 1, 1, &on), 1);
    w = server.takeWrites();
    QVERIFY(w.relayWritten && w.relayOn);

    // Accepted also while OUT is closed.
    server.setOutWritable(false);
    QCOMPARE(modbus_write_bit(c.ctx(), 1, 0), 1);
    QVERIFY(server.takeWrites().relayWritten);
}

void TstLoopServer::relayRegistersReadsAndWrites()
{
    LoopServer server;
    QVERIFY(server.start(QStringLiteral("127.0.0.1"), 0));
    server.publish(1.0f, 2.0f, 3.0f);
    Client c(server.port());
    QVERIFY(c.connected());

    // Defaults d = 10, h = 0.5; the whole map reads in one request.
    uint16_t r[8] = {};
    QCOMPARE(modbus_read_registers(c.ctx(), 0, 8, r), 8);
    QCOMPARE(Client::toFloat(r), 2.0f);
    QCOMPARE(Client::toFloat(r + 2), 3.0f);
    QCOMPARE(Client::toFloat(r + 4), 10.0f);
    QCOMPARE(Client::toFloat(r + 6), 0.5f);
    server.publishRelay(false, 20.0f, 1.5f);
    QCOMPARE(modbus_read_registers(c.ctx(), 4, 4, r), 4);
    QCOMPARE(Client::toFloat(r), 20.0f);
    QCOMPARE(Client::toFloat(r + 2), 1.5f);
    QCOMPARE(modbus_read_registers(c.ctx(), 6, 2, r), 2);
    QCOMPARE(Client::toFloat(r), 1.5f);

    // d alone, then h alone.
    QCOMPARE(c.writeFloat(4, 15.0f), 2);
    LoopServer::Writes w = server.takeWrites();
    QVERIFY(w.relayDWritten && !w.relayHWritten && !w.spWritten && !w.outWritten);
    QCOMPARE(w.relayD, 15.0f);
    QCOMPARE(c.writeFloat(6, 2.0f), 2);
    w = server.takeWrites();
    QVERIFY(!w.relayDWritten && w.relayHWritten);
    QCOMPARE(w.relayH, 2.0f);
    // Bounds are inclusive.
    QCOMPARE(c.writeFloat(4, 50.0f), 2);
    QCOMPARE(c.writeFloat(6, 10.0f), 2);
    QCOMPARE(c.writeFloat(4, 0.0f), 2);
    server.takeWrites();

    // A pending write wins over a published value.
    QCOMPARE(c.writeFloat(4, 25.0f), 2);
    server.publishRelay(false, 5.0f, 0.5f);
    QCOMPARE(modbus_read_registers(c.ctx(), 4, 2, r), 2);
    QCOMPARE(Client::toFloat(r), 25.0f);
    server.takeWrites();

    // All four floats in one FC16.
    uint16_t all[8];
    Client::fromFloat(11.0f, all);
    Client::fromFloat(12.0f, all + 2);
    Client::fromFloat(13.0f, all + 4);
    Client::fromFloat(4.0f, all + 6);
    QCOMPARE(modbus_write_registers(c.ctx(), 0, 8, all), 8);
    w = server.takeWrites();
    QVERIFY(w.spWritten && w.outWritten && w.relayDWritten && w.relayHWritten);
    QCOMPARE(w.sp, 11.0f);
    QCOMPARE(w.out, 12.0f);
    QCOMPARE(w.relayD, 13.0f);
    QCOMPARE(w.relayH, 4.0f);
    QCOMPARE(modbus_read_registers(c.ctx(), 0, 8, r), 8);
    QCOMPARE(Client::toFloat(r + 6), 4.0f);
}

void TstLoopServer::relayRegistersRefusals()
{
    LoopServer server;
    QVERIFY(server.start(QStringLiteral("127.0.0.1"), 0));
    server.publish(1.0f, 2.0f, 3.0f);
    Client c(server.port());
    QVERIFY(c.connected());

    errno = 0;
    QCOMPARE(c.writeFloat(4, 50.5f), -1); // d above 50
    QCOMPARE(errno, kIllegalValue);
    QCOMPARE(c.writeFloat(4, -1.0f), -1);
    QCOMPARE(errno, kIllegalValue);
    QCOMPARE(c.writeFloat(6, 10.5f), -1); // h above 10
    QCOMPARE(errno, kIllegalValue);
    QCOMPARE(c.writeFloat(6, std::numeric_limits<float>::quiet_NaN()), -1);
    QCOMPARE(errno, kIllegalValue);
    QCOMPARE(c.writeFloat(6, std::numeric_limits<float>::infinity()), -1);
    QCOMPARE(errno, kIllegalValue);
    // One bad value in a combined write refuses all of it.
    uint16_t combo[4];
    Client::fromFloat(30.0f, combo);
    Client::fromFloat(60.0f, combo + 2); // OUT 30 fine, d 60 not
    QCOMPARE(modbus_write_registers(c.ctx(), 2, 4, combo), -1);
    QCOMPARE(errno, kIllegalValue);
    uint16_t three[6];
    Client::fromFloat(30.0f, three);
    Client::fromFloat(30.0f, three + 2);
    Client::fromFloat(60.0f, three + 4);
    QCOMPARE(modbus_write_registers(c.ctx(), 0, 6, three), -1);
    QCOMPARE(errno, kIllegalValue);
    const LoopServer::Writes w = server.takeWrites();
    QVERIFY(!w.spWritten && !w.outWritten && !w.relayDWritten && !w.relayHWritten);

    // OUT refused while closed (Relay or Auto), d and h still accepted.
    server.setOutWritable(false);
    QCOMPARE(c.writeFloat(2, 40.0f), -1);
    QCOMPARE(errno, kIllegalValue);
    QCOMPARE(c.writeFloat(4, 20.0f), 2);
    QCOMPARE(c.writeFloat(6, 1.0f), 2);
    uint16_t spOut[4];
    Client::fromFloat(55.0f, spOut);
    Client::fromFloat(45.0f, spOut + 2);
    QCOMPARE(modbus_write_registers(c.ctx(), 0, 4, spOut), -1); // includes OUT: nothing written
    const LoopServer::Writes w2 = server.takeWrites();
    QVERIFY(w2.relayDWritten && w2.relayHWritten && !w2.spWritten && !w2.outWritten);
    // Odd addresses and counts are illegal addresses; FC06 on a relay register too.
    uint16_t buf[8] = {};
    QCOMPARE(modbus_read_registers(c.ctx(), 4, 3, buf), -1);
    QCOMPARE(errno, kIllegalAddress);
    QCOMPARE(modbus_read_registers(c.ctx(), 7, 2, buf), -1);
    QCOMPARE(errno, kIllegalAddress);
    QCOMPARE(modbus_write_register(c.ctx(), 4, 0x4000), -1);
    QCOMPARE(errno, kIllegalAddress);
}

void TstLoopServer::controllerRelayViaModbus()
{
    LoopController ctl;
    QString error;
    QVERIFY2(ctl.startServer(QStringLiteral("127.0.0.1"), 0, &error), qPrintable(error));
    Client c(ctl.server().port());
    QVERIFY(c.connected());
    uint8_t bit = 7;
    uint16_t r[2];

    // The model's relay settings are published.
    QCOMPARE(modbus_read_registers(c.ctx(), 4, 2, r), 2);
    QCOMPARE(Client::toFloat(r), 10.0f);
    QCOMPARE(modbus_read_registers(c.ctx(), 6, 2, r), 2);
    QCOMPARE(Client::toFloat(r), 0.5f);
    QCOMPARE(modbus_read_bits(c.ctx(), 1, 1, &bit), 1);
    QCOMPARE(int(bit), 0);

    // d and h from a client reach the model.
    QCOMPARE(c.writeFloat(4, 20.0f), 2);
    QCOMPARE(c.writeFloat(6, 2.0f), 2);
    ctl.tickFor(0.05);
    QCOMPARE(ctl.model().relay().dPct, 20.0);
    QCOMPARE(ctl.model().relay().hPct, 2.0);

    // Relay on from a client: bias = OUT, OUT closed to clients, mode stays Manual.
    QCOMPARE(c.writeFloat(2, 35.0f), 2);
    ctl.tickFor(0.05);
    QCOMPARE(modbus_write_bit(c.ctx(), 1, 1), 1);
    ctl.tickFor(0.05);
    QVERIFY(ctl.model().isRelay());
    QVERIFY(!ctl.model().isAuto());
    QCOMPARE(ctl.model().state().relayBiasPct, 35.0);
    QCOMPARE(modbus_read_bits(c.ctx(), 1, 1, &bit), 1);
    QCOMPARE(int(bit), 1);
    errno = 0;
    QCOMPARE(c.writeFloat(2, 80.0f), -1);
    QCOMPARE(errno, kIllegalValue);
    QCOMPARE(c.writeFloat(0, 60.0f), 2); // SP still writable
    ctl.tickFor(0.05);
    QCOMPARE(ctl.model().state().spPct, 60.0);

    // Relay off from a client: back to Manual with OUT = bias, OUT writable again.
    QCOMPARE(modbus_write_bit(c.ctx(), 1, 0), 1);
    ctl.tickFor(0.05);
    QVERIFY(!ctl.model().isRelay());
    QCOMPARE(ctl.model().state().outPct, 35.0);
    QCOMPARE(c.writeFloat(2, 45.0f), 2);
    ctl.tickFor(0.05);
    QCOMPARE(ctl.model().state().outPct, 45.0);

    // The faceplate's switch is published and closes OUT as well.
    ctl.setRelayOn(true);
    QCOMPARE(modbus_read_bits(c.ctx(), 1, 1, &bit), 1);
    QCOMPARE(int(bit), 1);
    QCOMPARE(c.writeFloat(2, 10.0f), -1);
    // Auto from the A/M coil ends the relay (OUT stays closed).
    QCOMPARE(modbus_write_bit(c.ctx(), 0, 0), 1);
    ctl.tickFor(0.05);
    QVERIFY(ctl.model().isAuto());
    QVERIFY(!ctl.model().isRelay());
    QCOMPARE(modbus_read_bits(c.ctx(), 1, 1, &bit), 1);
    QCOMPARE(int(bit), 0);
    QCOMPARE(c.writeFloat(2, 10.0f), -1);
    // A reset goes back to Manual, OUT open.
    ctl.setRelayOn(true);
    QVERIFY(ctl.model().isRelay());
    ctl.resetState();
    QVERIFY(!ctl.model().isRelay());
    QCOMPARE(c.writeFloat(2, 10.0f), 2);
}

void TstLoopServer::manualCoilEndsRelay()
{
    LoopController ctl;
    QString error;
    QVERIFY2(ctl.startServer(QStringLiteral("127.0.0.1"), 0, &error), qPrintable(error));
    Client c(ctl.server().port());
    QVERIFY(c.connected());
    ctl.setOut(35.0);
    ctl.setRelayOn(true);
    for (int i = 0; i < 200 && ctl.model().state().outPct == 35.0; ++i)
        ctl.tickFor(0.05);
    QVERIFY(ctl.model().isRelay());
    uint8_t bit = 0;
    QCOMPARE(modbus_read_bits(c.ctx(), 0, 1, &bit), 1);
    QCOMPARE(int(bit), 1); // reads Manual in Relay
    QCOMPARE(modbus_write_bit(c.ctx(), 0, 1), 1); // Manual explicitly
    ctl.tickFor(0.05);
    QVERIFY(!ctl.model().isRelay());
    QVERIFY(!ctl.model().isAuto());
    QCOMPARE(ctl.model().state().outPct, 35.0); // held at the relay bias
    QCOMPARE(modbus_read_bits(c.ctx(), 1, 1, &bit), 1);
    QCOMPARE(int(bit), 0);
    QCOMPARE(c.writeFloat(2, 45.0f), 2); // OUT writable again
}

void TstLoopServer::pumpResetStartsAtLevel()
{
    LoopController ctl;
    LoopParams p = ctl.model().params();
    p.outletMode = OutletMode::Pump;
    p.outletPumpLpm = 90.0;
    ctl.setParams(p);
    ctl.resetState();
    const LoopState &st = ctl.model().state();
    QVERIFY(qAbs(st.outPct - 30.0) < 1e-6);
    QCOMPARE(st.spPct, 50.0);
    QVERIFY(qAbs(st.pvPct - 50.0) < 1e-6);
    ctl.setAuto(true);
    ctl.tickFor(30.0);
    QVERIFY(qAbs(ctl.model().state().pvPct - 50.0) < 1.0);
    // A scenario's own SP is still restored.
    Scenario s = ctl.currentScenario();
    s.state->spPct = 62.0;
    ctl.loadScenario(s);
    QCOMPARE(ctl.model().state().spPct, 62.0);
}

void TstLoopServer::stemRegisters()
{
    LoopServer server;
    QVERIFY(server.start(QStringLiteral("127.0.0.1"), 0));
    server.publish(12.5f, 2.0f, 3.0f);
    server.publishStem(37.25f);
    Client c(server.port());
    QVERIFY(c.connected());
    uint16_t r[4] = {};
    QCOMPARE(modbus_read_input_registers(c.ctx(), 2, 2, r), 2);
    QCOMPARE(Client::toFloat(r), 37.25f);
    QCOMPARE(modbus_read_input_registers(c.ctx(), 0, 4, r), 4); // PV + valve position
    QCOMPARE(Client::toFloat(r), 12.5f);
    QCOMPARE(Client::toFloat(r + 2), 37.25f);
    float pv = 0;
    QVERIFY(c.readPv(&pv));
    QCOMPARE(pv, 12.5f);
    // no disturbance slot enabled: the holding map is the 1.4.1 one
    errno = 0;
    QCOMPARE(modbus_read_registers(c.ctx(), 8, 2, r), -1);
    QCOMPARE(errno, kIllegalAddress);
}

void TstLoopServer::disturbanceRegisters()
{
    LoopServer server;
    QVERIFY(server.start(QStringLiteral("127.0.0.1"), 0));
    std::array<LoopServer::DisturbanceSlot, 3> slotList{};
    slotList[0] = {true, 0.0f, 100.0f};
    slotList[1] = {true, 5.0f, 40.0f};
    server.setDisturbanceSlots(slotList);
    server.publishDisturbances({10.0f, 20.0f, 30.0f});
    Client c(server.port());
    QVERIFY(c.connected());
    uint16_t r[16] = {};
    QCOMPARE(modbus_read_registers(c.ctx(), 8, 2, r), 2);
    QCOMPARE(Client::toFloat(r), 10.0f);
    QCOMPARE(modbus_read_registers(c.ctx(), 8, 4, r), 4);
    QCOMPARE(Client::toFloat(r + 2), 20.0f);
    QCOMPARE(modbus_read_registers(c.ctx(), 0, 12, r), 12); // SP .. slot 1 in one request
    QCOMPARE(Client::toFloat(r + 10), 20.0f);
    // the disabled slot 2 is an illegal address, also inside a longer read
    errno = 0;
    QCOMPARE(modbus_read_registers(c.ctx(), 12, 2, r), -1);
    QCOMPARE(errno, kIllegalAddress);
    QCOMPARE(modbus_read_registers(c.ctx(), 0, 14, r), -1);
    QCOMPARE(errno, kIllegalAddress);
    QCOMPARE(c.writeFloat(12, 10.0f), -1);
    QCOMPARE(errno, kIllegalAddress);

    // write: accepted inside the slot's range, reported by takeWrites, visible to reads at once
    QCOMPARE(c.writeFloat(10, 12.5f), 2);
    LoopServer::Writes w = server.takeWrites();
    QVERIFY(w.disturbanceWritten[1]);
    QVERIFY(!w.disturbanceWritten[0]);
    QCOMPARE(w.disturbance[1], 12.5f);
    QCOMPARE(modbus_read_registers(c.ctx(), 10, 2, r), 2);
    QCOMPARE(Client::toFloat(r), 12.5f);
    QVERIFY(!server.takeWrites().disturbanceWritten[1]);
    // outside the range (slot 1: 5..40), not finite: exception 3, nothing recorded
    errno = 0;
    QCOMPARE(c.writeFloat(10, 41.0f), -1);
    QCOMPARE(errno, kIllegalValue);
    QCOMPARE(c.writeFloat(10, 4.0f), -1);
    QCOMPARE(errno, kIllegalValue);
    QCOMPARE(c.writeFloat(8, std::numeric_limits<float>::quiet_NaN()), -1);
    QCOMPARE(errno, kIllegalValue);
    QVERIFY(!server.takeWrites().disturbanceWritten[0]);
    // a write not yet taken wins over the published value
    QCOMPARE(c.writeFloat(8, 77.0f), 2);
    server.publishDisturbances({1.0f, 2.0f, 3.0f});
    QCOMPARE(modbus_read_registers(c.ctx(), 8, 4, r), 4);
    QCOMPARE(Client::toFloat(r), 77.0f);
    QCOMPARE(Client::toFloat(r + 2), 2.0f);
    server.takeWrites();
    // always writable: also while OUT is closed (Auto / Relay)
    server.setOutWritable(false);
    QCOMPARE(c.writeFloat(8, 33.0f), 2);
    QCOMPARE(server.takeWrites().disturbance[0], 33.0f);
    // ... but a request that includes OUT is still refused as a whole
    uint16_t both[6] = {};
    Client::fromFloat(50.0f, both);
    Client::fromFloat(40.0f, both + 2);
    Client::fromFloat(60.0f, both + 4);
    errno = 0;
    QCOMPARE(modbus_write_registers(c.ctx(), 0, 6, both), -1);
    QCOMPARE(errno, kIllegalValue);
    QVERIFY(!server.takeWrites().spWritten);
    // SP alone is still accepted while OUT is closed
    QCOMPARE(modbus_write_registers(c.ctx(), 0, 2, both), 2);
    server.takeWrites();
}

void TstLoopServer::disturbanceSlotsContiguous()
{
    LoopServer server;
    QVERIFY(server.start(QStringLiteral("127.0.0.1"), 0));
    std::array<LoopServer::DisturbanceSlot, 3> slotList{};
    slotList[0] = {true, 0.0f, 100.0f};
    slotList[2] = {true, 0.0f, 100.0f}; // slot 1 disabled: the map ends after slot 0
    server.setDisturbanceSlots(slotList);
    server.publishDisturbances({10.0f, 20.0f, 30.0f});
    Client c(server.port());
    QVERIFY(c.connected());
    uint16_t r[4] = {};
    QCOMPARE(modbus_read_registers(c.ctx(), 8, 2, r), 2);
    errno = 0;
    QCOMPARE(modbus_read_registers(c.ctx(), 10, 2, r), -1);
    QCOMPARE(errno, kIllegalAddress);
    QCOMPARE(modbus_read_registers(c.ctx(), 12, 2, r), -1);
    QCOMPARE(errno, kIllegalAddress);
    // all three enabled
    slotList[1] = {true, 0.0f, 100.0f};
    server.setDisturbanceSlots(slotList);
    QCOMPARE(modbus_read_registers(c.ctx(), 12, 2, r), 2);
    // none: back to the 1.4.1 map
    server.setDisturbanceSlots({});
    QCOMPARE(modbus_read_registers(c.ctx(), 8, 2, r), -1);
    QCOMPARE(errno, kIllegalAddress);
}

void TstLoopServer::controllerDisturbanceWritesReachProcess()
{
    LoopController ctl; // level loop: slot 0 P-101 speed, 1 HV-102 opening, 2 P-102 flow (0..300)
    QString error;
    QVERIFY2(ctl.startServer(QStringLiteral("127.0.0.1"), 0, &error), qPrintable(error));
    Client c(ctl.server().port());
    QVERIFY(c.connected());
    ctl.setAuto(true); // OUT closed, the disturbances stay open
    int changes = 0;
    QObject::connect(&ctl, &LoopController::stateChanged, &ctl, [&changes] { ++changes; });
    QCOMPARE(c.writeFloat(8, 60.0f), 2);
    QCOMPARE(c.writeFloat(10, 30.0f), 2);
    QCOMPARE(c.writeFloat(12, 200.0f), 2);
    ctl.tickFor(0.05);
    QVERIFY(changes > 0); // the window's sliders follow stateChanged
    QCOMPARE(ctl.model().params().pumpSpeedPct, 60.0);
    QCOMPARE(ctl.model().params().hvOpeningPct, 30.0);
    QCOMPARE(ctl.model().params().outletPumpLpm, 200.0);
    uint16_t r[6] = {};
    QCOMPARE(modbus_read_registers(c.ctx(), 8, 6, r), 6);
    QCOMPARE(Client::toFloat(r), 60.0f);
    QCOMPARE(Client::toFloat(r + 4), 200.0f);
    QCOMPARE(c.writeFloat(12, 301.0f), -1); // the slot's range is the ParamSpec's
    // the faceplate/window side is published too
    ctl.setPumpSpeed(80.0);
    QCOMPARE(modbus_read_registers(c.ctx(), 8, 2, r), 2);
    QCOMPARE(Client::toFloat(r), 80.0f);
    // valve position
    ctl.setAuto(false);
    ctl.setOut(100.0);
    ctl.tickFor(2.0);
    uint16_t ir[4] = {};
    QCOMPARE(modbus_read_input_registers(c.ctx(), 0, 4, ir), 4);
    QCOMPARE(Client::toFloat(ir + 2), static_cast<float>(ctl.loop().stemPct()));
    QVERIFY(Client::toFloat(ir + 2) > 50.0f);
}

void TstLoopServer::controllerSetProcessConfiguresSlots()
{
    LoopController ctl;
    QString error;
    QVERIFY2(ctl.startServer(QStringLiteral("127.0.0.1"), 0, &error), qPrintable(error));
    Client c(ctl.server().port());
    QVERIFY(c.connected());
    uint16_t r[2] = {};
    QCOMPARE(modbus_read_registers(c.ctx(), 8, 2, r), 2);
    QSignalSpy changed(&ctl, &LoopController::processChanged);
    ctl.setProcess(ProcessKind::Flow);
    QCOMPARE(changed.count(), 1);
    QCOMPARE(ctl.process(), ProcessKind::Flow);
    // the slotList follow the process's ParamSpecs: the stub processes have none yet, so only check
    // that the map matches what the specs ask for
    int enabled = 0;
    for (const ParamSpec &spec : ctl.loop().process().paramSpecs()) {
        if (spec.disturbanceSlot >= 0)
            ++enabled;
    }
    errno = 0;
    const int rc = modbus_read_registers(c.ctx(), 8, 2, r);
    QCOMPARE(rc == 2, enabled > 0);
    ctl.setProcess(ProcessKind::Level);
    QCOMPARE(modbus_read_registers(c.ctx(), 8, 6, r), 6);
    ctl.setProcess(ProcessKind::Level); // already running: nothing
    QCOMPARE(changed.count(), 2);
}

QTEST_GUILESS_MAIN(TstLoopServer)
#include "tst_loopserver.moc"
