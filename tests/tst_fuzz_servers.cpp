// Random and malformed Modbus TCP requests into the Loop Simulator's server (LoopServer) and the
// test server (ServerLoop), black box over raw sockets.

#include "LoopServer.h"
#include "RawModbusClient.h"
#include "ServerConfig.h"
#include "ServerLoop.h"
#include "TestSupport.h"

#include <QtTest>

#include <atomic>
#include <thread>

using mbtest::RawModbusClient;

class TstFuzzServers : public QObject
{
    Q_OBJECT
private slots:
    void helpersReachBothServers();
};

void TstFuzzServers::helpersReachBothServers()
{
    // The raw client gets a valid answer from both servers (checks the test helpers).
    mbloop::LoopServer loop;
    QString error;
    QVERIFY2(loop.start(QStringLiteral("127.0.0.1"), 0, &error), qPrintable(error));
    RawModbusClient a;
    QVERIFY(a.connectTo(QStringLiteral("127.0.0.1"), loop.port()));
    QCOMPARE(RawModbusClient::replyRegisters(a.request(RawModbusClient::readRegisters(0x04, 0, 2))).size(), 2);
    QCOMPARE(RawModbusClient::exceptionCode(a.request(RawModbusClient::readRegisters(0x04, 1000, 2))), 2);

    mbsim::ServerConfig config;
    config.port = 0;
    mbsim::ServerLoop server(config);
    QVERIFY2(server.start(&error), qPrintable(error));
    std::atomic<bool> stop{false};
    std::thread thread([&] { server.run(stop); });
    RawModbusClient b;
    QVERIFY(b.connectTo(QStringLiteral("127.0.0.1"), server.boundPort()));
    QCOMPARE(RawModbusClient::replyRegisters(b.request(RawModbusClient::readRegisters(0x03, 0, 10))).size(), 10);
    b.close();
    stop = true;
    thread.join();
}

QTEST_GUILESS_MAIN(TstFuzzServers)
#include "tst_fuzz_servers.moc"
