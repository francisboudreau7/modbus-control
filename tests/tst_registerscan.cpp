#include "RegisterScan.h"
#include "TestSupport.h"

#include <QSet>
#include <QtTest>

using namespace mb;
using State = ScanCell::State;

namespace {

ModbusResult failure(ModbusError error, int code = 0)
{
    ModbusResult r;
    r.error = error;
    r.exceptionCode = code;
    return r;
}

/// A simulated device with the behaviours of the test server profiles.
struct FakeDevice {
    enum class Bad { Exception, Silent, Zeros };
    QSet<int> holes;
    QSet<int> pairs; ///< first register of each strict 32-bit pair
    int maxRead = 2000;
    Bad bad = Bad::Exception;
    int holeCode = 2;   ///< exception for a missing address
    int refuseAll = 0;  ///< exception for every request; 0 = none
    int loseAt = -1; ///< the connection is lost at this request (0 = the first)
    QList<std::pair<int, int>> log;

    static quint16 valueAt(int address) { return quint16(address * 7 + 1); }

    ModbusResult read(Area area, quint16 address, int count, QList<quint16> &out)
    {
        log.append({address, count});
        if (loseAt >= 0 && log.size() > loseAt)
            return failure(ModbusError::ConnectionLost);
        if (refuseAll != 0)
            return failure(ModbusError::Exception, refuseAll);
        if (count > maxRead)
            return failure(ModbusError::Exception, 3);
        bool hole = false;
        for (int a = address; a < address + count; ++a)
            hole = hole || holes.contains(a);
        if (hole && bad == Bad::Silent)
            return failure(ModbusError::Timeout);
        if (hole && bad == Bad::Exception)
            return failure(ModbusError::Exception, holeCode);
        if (pairs.contains(address - 1) || pairs.contains(address + count - 1))
            return failure(ModbusError::Exception, 2);
        for (int a = address; a < address + count; ++a) {
            const quint16 value = holes.contains(a) ? 0 : valueAt(a);
            out.append(isBitArea(area) ? quint16(a % 3 == 0) : value);
        }
        return {};
    }

    ScanResult scan(int start, int count, const ScanBudget &budget = {1000, 2},
                    Area area = Area::HoldingRegister)
    {
        log.clear();
        return scanRange(area, quint16(start), count,
                         [this](Area a, quint16 address, int n, QList<quint16> &out) {
                             return read(a, address, n, out);
                         },
                         budget);
    }
};

/// One letter per cell: V value, P pair only, R refused, N no reply, . not tried.
QString states(const ScanResult &result)
{
    QString text;
    for (const ScanCell &cell : result.cells)
        text += QLatin1Char(".VPRN"[int(cell.state)]);
    return text;
}

int countOf(const ScanResult &result, State state)
{
    int n = 0;
    for (const ScanCell &cell : result.cells)
        n += cell.state == state;
    return n;
}

} // namespace

class TstRegisterScan : public QObject
{
    Q_OBJECT
private slots:
    void notCompleteWhilePairsAreLeft()
    {
        const auto refuseSingles = [](Area, quint16, int count, QList<quint16> &out) {
            ModbusResult r;
            if (count == 2) {
                out = {1, 2};
                return r;
            }
            r.error = ModbusError::Exception;
            r.exceptionCode = 2;
            return r;
        };
        const ScanResult one = scanRange(Area::HoldingRegister, 0, 1, refuseSingles, {1, 2});
        QVERIFY(one.complete); // no neighbour inside the range: nothing left to try

        // 0-2: refused as a block, then as 0-1, 2, 0 and 1; the pair 1-2 is still to try.
        RegisterScan scan(Area::HoldingRegister, 0, 3, {5, 2});
        ModbusResult refused;
        refused.error = ModbusError::Exception;
        refused.exceptionCode = 2;
        for (int i = 0; i < 5; ++i) {
            QVERIFY(scan.next());
            scan.answer(refused, {});
        }
        QVERIFY(!scan.next()); // the budget is spent
        QCOMPARE(scan.decided(), 3);
        QCOMPARE(scan.result().complete, false);
    }

    void cancelled()
    {
        RegisterScan scan(Area::HoldingRegister, 0, 10, {});
        scan.cancel();
        QVERIFY(!scan.next());
        QVERIFY(scan.result().cancelled);
        QVERIFY(!scan.result().complete);
        QCOMPARE(scan.result().cells.size(), 10);
    }

    void chunks()
    {
        FakeDevice device;
        const ScanResult result = device.scan(100, 300);
        QCOMPARE(device.log, (QList<std::pair<int, int>>{{100, 125}, {225, 125}, {350, 50}}));
        QCOMPARE(result.requests, 3);
        QCOMPARE(result.learnedMaxCount, 0);
        QVERIFY(result.complete && result.error.ok() && !result.cancelled);
        QCOMPARE(result.cells.at(5).value, FakeDevice::valueAt(105));
        QCOMPARE(countOf(result, State::Value), 300);
    }

    // (a) several holes, exception 2, at most 64 registers per read.
    void sparseWithReadLimit()
    {
        FakeDevice device;
        device.maxRead = 64;
        ScanResult result = device.scan(0, 200);
        // 125 refused, then 62, 62, 62, 14.
        QCOMPARE(result.requests, 5);
        QCOMPARE(result.learnedMaxCount, 62);
        QCOMPARE(countOf(result, State::Value), 200);

        device.maxRead = 2000;
        device.holes = {5};
        result = device.scan(0, 8);
        QCOMPARE(states(result), QStringLiteral("VVVVVRVV"));
        QCOMPARE(result.cells.at(5).exceptionCode, 2);
        // 0-7, 0-3, 4-7, 4-5, 6-7, 4, 5; both neighbours are readable alone, so no pair.
        QCOMPARE(result.requests, 7);

        device.maxRead = 64;
        device.holes.clear();
        for (int a : {10, 11, 12, 70, 150, 151, 199})
            device.holes.insert(a);
        result = device.scan(0, 200, {200, 2});
        QVERIFY(result.complete);
        QCOMPARE(countOf(result, State::Refused), 7);
        QCOMPARE(countOf(result, State::Value), 193);
        for (int a = 0; a < 200; ++a)
            QCOMPARE(result.cells.at(a).state == State::Refused, device.holes.contains(a));
        QCOMPARE(result.requests, int(device.log.size()));
        QVERIFY(result.requests < 80);
    }

    // (b) strict 32-bit pairs.
    void strictPairs()
    {
        FakeDevice device;
        device.pairs = {0, 4, 6, 10};
        ScanResult result = device.scan(0, 12);
        QCOMPARE(result.requests, 1); // whole pairs only

        device.holes = {8};
        result = device.scan(0, 12);
        QVERIFY(result.complete);
        QCOMPARE(states(result).at(8), QLatin1Char('R'));
        for (int a : {0, 1, 4, 5, 6, 7, 10, 11}) {
            QVERIFY(result.cells.at(a).state == State::Value || result.cells.at(a).state == State::PairOnly);
            QCOMPARE(result.cells.at(a).value, FakeDevice::valueAt(a));
        }
        QCOMPARE(countOf(result, State::Refused), 1);

        // The read limit cuts a pair: 0-3 (too long), 0-1, 2-3, 0, 1, 2, the pair 1-2, then 3.
        device.holes.clear();
        device.pairs = {1};
        device.maxRead = 2;
        result = device.scan(0, 4);
        QCOMPARE(states(result), QStringLiteral("VPPV"));
        QCOMPARE(result.requests, 8);
        QCOMPARE(device.log.at(6), (std::pair<int, int>{1, 2}));

        // A pair cut by the range stays refused.
        device.maxRead = 2000;
        device.pairs = {9};
        result = device.scan(10, 4);
        QCOMPARE(states(result), QStringLiteral("RVVV"));
    }

    // The order of the requests: chunks, halves, and a pair as soon as both neighbours are known.
    void pairOrder()
    {
        FakeDevice device;
        device.pairs = {0, 2};
        device.holes = {4};
        const ScanResult result = device.scan(0, 5);
        QCOMPARE(states(result), QStringLiteral("VVPPR"));
        // The pair 3-4 is not asked for again: it was refused as a block.
        QCOMPARE(device.log, (QList<std::pair<int, int>>{{0, 5}, {0, 3}, {3, 2}, {0, 2}, {2, 1},
                                                          {3, 1}, {2, 2}, {4, 1}}));
    }

    // (c) holes that never answer.
    void silentHoles()
    {
        FakeDevice device;
        device.bad = FakeDevice::Bad::Silent;
        device.holes = {130};
        ScanResult result = device.scan(0, 300);
        QCOMPARE(result.requests, 3); // a timeout is not split
        QCOMPARE(result.timeouts, 1);
        QCOMPARE(countOf(result, State::NoReply), 125);
        QCOMPARE(countOf(result, State::Value), 175);
        QVERIFY(result.complete && result.error.ok());

        device.holes = {10, 130};
        result = device.scan(0, 300);
        QCOMPARE(result.requests, 2);
        QCOMPARE(result.timeouts, 2);
        QCOMPARE(countOf(result, State::NotTried), 50);
        QVERIFY(!result.complete);
    }

    // (d) missing addresses read as 0.
    void zeros()
    {
        FakeDevice device;
        device.bad = FakeDevice::Bad::Zeros;
        device.holes = {3, 4};
        const ScanResult result = device.scan(0, 250);
        QCOMPARE(result.requests, 2);
        QCOMPARE(countOf(result, State::Value), 250);
        QCOMPARE(result.cells.at(3).value, quint16(0));
    }

    void bits()
    {
        FakeDevice device;
        ScanResult result = device.scan(0, 4500, {}, Area::Coil);
        QCOMPARE(result.requests, 3);
        QCOMPARE(result.cells.at(3).value, quint16(1));
        QCOMPARE(result.cells.at(4).value, quint16(0));

        device.holes = {1};
        result = device.scan(0, 4, {}, Area::DiscreteInput);
        QCOMPARE(states(result), QStringLiteral("VRVV"));
        QCOMPARE(result.requests, 5); // 0-3, 0-1, 2-3, 0, 1; never a pair
    }

    void budget()
    {
        FakeDevice device;
        device.holes = {0, 200, 400};
        // The chunks come first: an overview before anything is split.
        ScanResult result = device.scan(0, 500, {4, 2});
        QCOMPARE(result.requests, 4);
        QCOMPARE(device.log, (QList<std::pair<int, int>>{{0, 125}, {125, 125}, {250, 125}, {375, 125}}));
        QCOMPARE(countOf(result, State::Value), 125);
        QCOMPARE(countOf(result, State::NotTried), 375);
        QVERIFY(!result.complete && !result.cancelled && result.error.ok());

        result = device.scan(0, 500, {0, 2});
        QCOMPARE(result.requests, 0);
        QVERIFY(device.log.isEmpty() && !result.complete);
    }

    // Exceptions that do not depend on the address: no hundreds of useless requests.
    void refusedWhateverTheAddress()
    {
        FakeDevice device;
        device.refuseAll = 1; // the device does not know this function
        ScanResult result = device.scan(0, 2000, {}, Area::InputRegister);
        QCOMPARE(result.requests, 16);
        QVERIFY(result.complete);
        QCOMPARE(countOf(result, State::Refused), 2000);
        QCOMPARE(result.cells.at(1999).exceptionCode, 1);

        device.refuseAll = 11; // a gateway: the device behind it does not answer
        result = device.scan(0, 2000);
        QCOMPARE(result.requests, 2);
        QCOMPARE(result.timeouts, 2);
        QVERIFY(!result.complete);
        QCOMPARE(countOf(result, State::Refused), 250);
        QCOMPARE(result.cells.at(0).exceptionCode, 11);
        QCOMPARE(result.cells.at(250).exceptionCode, 0);

        // Everything is missing: the budget ends first, but the reason is known.
        device.refuseAll = 2;
        result = device.scan(0, 2000);
        QCOMPARE(countOf(result, State::NotTried), 2000);
        for (const ScanCell &cell : result.cells)
            QCOMPARE(cell.exceptionCode, 2);
    }

    // Exception 1 for a missing address, once something was read, is split like the others.
    void illegalFunctionForAMissingAddress()
    {
        FakeDevice device;
        device.holes = {130};
        device.holeCode = 1;
        const ScanResult result = device.scan(0, 200);
        QCOMPARE(countOf(result, State::Value), 199);
        QCOMPARE(countOf(result, State::Refused), 1);
    }

    // A device that says 3 for a missing address is not taken for one with a short read limit.
    void illegalValueForAMissingAddress()
    {
        FakeDevice device;
        device.holes = {0};
        device.holeCode = 3;
        ScanResult result = device.scan(0, 100);
        QVERIFY(result.complete);
        QCOMPARE(countOf(result, State::Value), 99);
        QCOMPARE(result.cells.at(0).exceptionCode, 3);
        QCOMPARE(result.learnedMaxCount, 0);
        QCOMPARE(result.requests, 8); // 100, 50, 25, 12, 6, 3, 1, then 1-99 at once

        device.holes = {0, 60};
        result = device.scan(0, 100);
        QVERIFY(result.complete);
        QCOMPARE(countOf(result, State::Value), 98);
        QCOMPARE(result.learnedMaxCount, 0);
        QVERIFY2(result.requests < 30, QByteArray::number(result.requests));
    }

    void stepByStep()
    {
        RegisterScan scan(Area::HoldingRegister, 0, 300, {});
        scan.answer({}, {}); // nothing was asked for
        const auto first = scan.next();
        QVERIFY(first);
        QCOMPARE(scan.next()->address, first->address);
        QCOMPARE(scan.next()->count, 125);
        QCOMPARE(scan.decided(), 0);
        scan.answer({}, QList<quint16>(125, 4));
        QCOMPARE(scan.decided(), 125);

        RegisterScan moved = std::move(scan);
        QVERIFY(moved.next());
        moved.cancel();
        moved.answer({}, QList<quint16>(125, 4));
        QVERIFY(!moved.next());
        const ScanResult result = moved.result();
        QVERIFY(result.cancelled && !result.complete);
        QCOMPARE(result.requests, 1);
        QCOMPARE(countOf(result, State::Value), 125);
    }

    void connectionLost()
    {
        FakeDevice device;
        device.loseAt = 1;
        const ScanResult result = device.scan(0, 300);
        QCOMPARE(result.requests, 2);
        QVERIFY(result.error.error == ModbusError::ConnectionLost);
        QCOMPARE(countOf(result, State::Value), 125);
        QCOMPARE(countOf(result, State::NotTried), 175);
        QVERIFY(!result.complete);
    }

    void otherErrors()
    {
        const ScanResult result = scanRange(
            Area::HoldingRegister, 0, 2,
            [](Area, quint16, int, QList<quint16> &) { return failure(ModbusError::Other); }, {});
        QCOMPARE(states(result), QStringLiteral("RR"));
        QCOMPARE(result.cells.at(0).exceptionCode, 0);
    }

    void ranges()
    {
        FakeDevice device;
        const auto invalid = [&](int start, int count, Area area) {
            const ScanResult result = device.scan(start, count, {}, area);
            return result.error.error == ModbusError::InvalidArgument && !result.complete
                   && result.requests == 0 && device.log.isEmpty();
        };
        QVERIFY(invalid(0, 0, Area::HoldingRegister));
        QVERIFY(invalid(0, -1, Area::HoldingRegister));
        QVERIFY(invalid(0, 2001, Area::HoldingRegister));
        QVERIFY(invalid(0, 8001, Area::Coil));
        QVERIFY(invalid(65535, 2, Area::InputRegister));
        QVERIFY(device.scan(0, 2000).complete);
        QVERIFY(device.scan(0, 8000, {}, Area::Coil).complete);
        QCOMPARE(states(device.scan(65535, 1)), QStringLiteral("V"));
        QCOMPARE(states(device.scan(65530, 6)), QStringLiteral("VVVVVV"));
        device.holes = {65535};
        QCOMPARE(states(device.scan(65534, 2)), QStringLiteral("VR"));
        QCOMPARE(states(device.scan(65535, 1)), QStringLiteral("R"));
    }

    void randomMaps()
    {
        mbtest::TestRandom random(mbtest::testSeed(20250102, "register scan maps"));
        for (int run = 0; run < mbtest::scaled(1000, 20000); ++run) {
            FakeDevice device;
            device.bad = FakeDevice::Bad(random.intIn(0, 2));
            device.maxRead = random.chance(0.5) ? 2000 : random.intIn(2, 70);
            const bool bits = random.chance(0.2);
            const Area area = bits ? Area::Coil : Area::HoldingRegister;
            const int start = random.chance(0.1) ? 65536 - 80 : random.intIn(0, 50);
            const int count = random.intIn(1, 80);
            const double holeChance = random.pick({0.0, 0.05, 0.3, 1.0});
            for (int a = std::max(0, start - 2); a < start + count + 2; ++a) {
                if (random.chance(holeChance))
                    device.holes.insert(a);
            }
            for (int a = std::max(0, start - 1); !bits && a < start + count; a += 1 + random.intIn(0, 3)) {
                if (!device.holes.contains(a) && !device.holes.contains(a + 1) && random.chance(0.4)) {
                    device.pairs.insert(a);
                    ++a;
                }
            }
            const bool large = random.chance(0.5);
            const ScanBudget budget = large ? ScanBudget{100000, 100000}
                                            : ScanBudget{random.intIn(0, 30), random.intIn(1, 3)};
            const ScanResult result = device.scan(start, count, budget, area);
            const QByteArray context = QByteArray("run ") + QByteArray::number(run) + " "
                                       + states(result).toLatin1();
            QVERIFY2(result.requests <= budget.maxRequests && result.requests == device.log.size(), context);
            QVERIFY2(result.timeouts <= budget.maxTimeouts, context);
            QVERIFY2(!result.complete || countOf(result, State::NotTried) == 0, context);
            QVERIFY2(!large || result.complete, context);
            for (int i = 0; i < count; ++i) {
                const ScanCell &cell = result.cells.at(i);
                const int a = start + i;
                const bool hole = device.holes.contains(a);
                if (cell.state == State::Value || cell.state == State::PairOnly) {
                    QVERIFY2(!hole || device.bad == FakeDevice::Bad::Zeros, context);
                    const quint16 expected = bits ? quint16(a % 3 == 0)
                                             : hole ? quint16(0)
                                                    : FakeDevice::valueAt(a);
                    QVERIFY2(cell.value == expected, context);
                }
                if (!large || device.bad == FakeDevice::Bad::Silent)
                    continue;
                // With a large budget the result is the map.
                const bool cut = (device.pairs.contains(a) && i == count - 1)
                                 || (device.pairs.contains(a - 1) && i == 0);
                if ((hole && device.bad == FakeDevice::Bad::Exception) || cut)
                    QVERIFY2(cell.state == State::Refused, context);
                else
                    QVERIFY2(cell.state == State::Value || cell.state == State::PairOnly, context);
            }
        }
    }
};

QTEST_APPLESS_MAIN(TstRegisterScan)
#include "tst_registerscan.moc"
