#include "Frame.h"
#include "TestSupport.h"

#include <QtTest>

using namespace mb;

namespace {

QByteArray hex(const char *text)
{
    return QByteArray::fromHex(text);
}

/// A frame with a correct header around `pdu` (function code and data).
QByteArray frame(const char *pdu)
{
    const QByteArray body = hex(pdu);
    const int length = int(body.size()) + 1;
    QByteArray bytes = hex("00070000");
    bytes.append(char(length >> 8));
    bytes.append(char(length & 0xFF));
    bytes.append(char(1));
    return bytes + body;
}

/// "name=value" of the fields behind the five of the header.
QStringList body(const QList<FrameField> &fields)
{
    QStringList list;
    for (qsizetype i = 5; i < fields.size(); ++i)
        list << fields.at(i).name + QLatin1Char('=') + fields.at(i).value;
    return list;
}

QString uncovered(const QByteArray &bytes, const QList<FrameField> &fields)
{
    int next = 0;
    for (const FrameField &field : fields) {
        if (field.offset != next || field.length < 1 || field.name.isEmpty())
            return QStringLiteral("bad field at %1 in %2").arg(next).arg(hexText(bytes));
        next += field.length;
    }
    return next == bytes.size() ? QString() : QStringLiteral("not covered: ") + hexText(bytes);
}

FrameRecord record(const QByteArray &request, ModbusError error = ModbusError::None, int code = 0,
                   const QByteArray &reply = {}, const QString &message = {})
{
    FrameRecord r;
    r.request = request;
    r.reply = reply;
    r.result.error = error;
    r.result.exceptionCode = code;
    r.result.message = message;
    return r;
}

// Request and reply of every function code.
const char *const kExchanges[][2] = {
    {"0100000009", "01020901"},
    {"0200630003", "020105"},
    {"0300630002", "030442510000"},
    {"0400000001", "0402007d"},
    {"05000bff00", "05000bff00"},
    {"060063007d", "060063007d"},
    {"0f000000080109", "0f00000008"},
    {"1000630002044251 0000", "1000630002"},
};

} // namespace

class TstFrame : public QObject
{
    Q_OBJECT
private slots:
    void hex_()
    {
        QCOMPARE(hexText(hex("0001000000060103006300ff")),
                 QStringLiteral("00 01 00 00 00 06 01 03 00 63 00 FF"));
        QCOMPARE(hexText({}), QString());
    }

    void header()
    {
        const auto fields = decodeFrame(frame("0300630002"), false, {}, 1);
        const QList<FrameField> expected = {
            {0, 2, "Transaction", "7"},
            {2, 2, "Protocol", "0"},
            {4, 2, "Length", "6"},
            {6, 1, "Unit", "1"},
            {7, 1, "Function", "03 (read holding registers)"},
            {8, 2, "Address", "99 (HR 100)"},
            {10, 2, "Count", "2"},
        };
        QVERIFY(fields == expected);
    }

    void requests_data()
    {
        QTest::addColumn<QByteArray>("pdu");
        QTest::addColumn<QStringList>("fields");
        const auto row = [](const char *name, const char *pdu, const QStringList &fields) {
            QTest::newRow(name) << QByteArray(pdu) << fields;
        };
        row("fc1", "0100000009", {"Address=0 (CO 1)", "Count=9"});
        row("fc2", "0200630003", {"Address=99 (DI 100)", "Count=3"});
        row("fc4", "0400000001", {"Address=0 (IR 1)", "Count=1"});
        row("fc5on", "05000bff00", {"Address=11 (CO 12)", "Value=0xFF00 = ON"});
        row("fc5off", "05000b0000", {"Address=11 (CO 12)", "Value=0x0000 = OFF"});
        row("fc5odd", "05000b1234", {"Address=11 (CO 12)", "Value=0x1234"});
        row("fc6", "060063007d", {"Address=99 (HR 100)", "Value=0x007D = 125"});
        row("fc15", "0f0000000a020902",
            {"Address=0 (CO 1)", "Count=10", "Byte count=2", "CO 1-8=1 0 0 1 0 0 0 0", "CO 9-10=0 1"});
        row("fc16", "100063000204425100 00",
            {"Address=99 (HR 100)", "Count=2", "Byte count=4", "HR 100=0x4251 = 16977", "HR 101=0x0000 = 0"});
        row("fc16 extra data", "100063000103 0001 05",
            {"Address=99 (HR 100)", "Count=1", "Byte count=3", "HR 100=0x0001 = 1", "Unexpected bytes=05"});
        row("unknown", "2b0e01", {"Unexpected bytes=0E 01"});
    }

    void requests()
    {
        QFETCH(QByteArray, pdu);
        QFETCH(QStringList, fields);
        const QByteArray bytes = frame(pdu.constData());
        const auto decoded = decodeFrame(bytes, false, {}, 1);
        QCOMPARE(body(decoded), fields);
        QCOMPARE(uncovered(bytes, decoded), QString());
    }

    void replies()
    {
        const auto decode = [](const char *reply, const char *request, int base = 1) {
            return body(decodeFrame(frame(reply), true, request ? frame(request) : QByteArray(), base));
        };
        QCOMPARE(decode("030442510000", "0300630002"),
                 QStringList({"Byte count=4", "HR 100=0x4251 = 16977", "HR 101=0x0000 = 0"}));
        QCOMPARE(decode("0402007d", "0400000001", 0),
                 QStringList({"Byte count=2", "IR 0=0x007D = 125"}));
        QCOMPARE(decode("01020901", "0100000009"),
                 QStringList({"Byte count=2", "CO 1-8=1 0 0 1 0 0 0 0", "CO 9=1"}));
        QCOMPARE(decode("020105", "0200630003"), QStringList({"Byte count=1", "DI 100-102=1 0 1"}));
        QCOMPARE(decode("05000bff00", "05000bff00"),
                 QStringList({"Address=11 (CO 12)", "Value=0xFF00 = ON"}));
        QCOMPARE(decode("060063007d", nullptr),
                 QStringList({"Address=99 (HR 100)", "Value=0x007D = 125"}));
        QCOMPARE(decode("0f00000008", nullptr), QStringList({"Address=0 (CO 1)", "Count=8"}));
        QCOMPARE(decode("1000630002", nullptr), QStringList({"Address=99 (HR 100)", "Count=2"}));
        // Without a request, or with one that is malformed or of another function.
        const QStringList unnamed = {"Byte count=2", "Register 1=0x007D = 125"};
        QCOMPARE(decode("0302007d", nullptr), unnamed);
        QCOMPARE(decode("0302007d", "03006300"), unnamed);
        QCOMPARE(decode("0302007d", "0400630001"), unnamed);
        QCOMPARE(decode("010105", nullptr), QStringList({"Byte count=1", "Bits 1-8=1 0 1 0 0 0 0 0"}));
        // More data than was asked for.
        QCOMPARE(decode("030400010002", "0300630001"),
                 QStringList({"Byte count=4", "HR 100=0x0001 = 1", "Unexpected bytes=00 02"}));
    }

    void exceptions()
    {
        const auto fields = decodeFrame(frame("8302"), true, frame("0300630002"), 1);
        QCOMPARE(body(fields), QStringList({"Exception=02 (illegal data address)"}));
        QCOMPARE(fields.at(4).value, QStringLiteral("0x83 (exception, read holding registers)"));
        QCOMPARE(body(decodeFrame(frame("900b"), true, {}, 1)),
                 QStringList({"Exception=11 (target device failed to respond)"}));
        QCOMPARE(body(decodeFrame(frame("8363"), true, {}, 1)),
                 QStringList({"Exception=99 (unknown exception code)"}));
    }

    void lengths()
    {
        // Bytes behind the announced end.
        const QByteArray extra = frame("0300630002") + hex("aabb");
        QCOMPARE(body(decodeFrame(extra, false, {}, 1)),
                 QStringList({"Address=99 (HR 100)", "Count=2", "Unexpected bytes=AA BB"}));
        // An announced end inside the header.
        const auto fields = decodeFrame(hex("000100000000010300"), false, {}, 1);
        QCOMPARE(fields.size(), 4);
        QCOMPARE(fields.last().value, QStringLiteral("01 03 00"));
        QVERIFY(decodeFrame({}, true, {}, 1).isEmpty());
    }

    void everyByteOnce()
    {
        mbtest::TestRandom random(mbtest::testSeed(20250101, "frame coverage"));
        const auto check = [&](const QByteArray &bytes, const QByteArray &request) {
            for (const bool isReply : {false, true})
                QCOMPARE(uncovered(bytes, decodeFrame(bytes, isReply, request, random.intIn(0, 1))),
                         QString());
        };
        for (const auto &exchange : kExchanges) {
            const QByteArray request = frame(exchange[0]);
            for (const QByteArray &whole : {request, frame(exchange[1]), frame("8302")}) {
                for (int length = 0; length <= whole.size(); ++length) {
                    check(whole.left(length), request);
                    check(whole, request.left(length));
                    // A header that announces the shortened length.
                    if (length >= 7) {
                        QByteArray shortened = whole.left(length);
                        shortened[5] = char(length - 6);
                        check(shortened, request);
                    }
                }
            }
        }
        const int functions[] = {0, 1, 2, 3, 4, 5, 6, 15, 16, 43, 0x83, 0x90};
        for (int i = 0; i < mbtest::scaled(1500, 30000); ++i) {
            QByteArray bytes = random.bytes(random.intIn(0, 24));
            if (bytes.size() > 7 && random.chance(0.8)) {
                bytes[2] = bytes[3] = bytes[4] = 0;
                bytes[5] = char(random.chance(0.7) ? bytes.size() - 6 : random.intIn(0, 24));
                bytes[7] = char(random.pick(functions));
            }
            check(bytes, random.chance(0.5) ? frame(kExchanges[random.intIn(0, 7)][0]) : random.bytes(14));
            const FrameRecord r = record(bytes, ModbusError::Other);
            QVERIFY(!frameSummary(r, 1).isEmpty());
            touches(r, Area::HoldingRegister, 0, 65536);
        }
    }

    void summaries()
    {
        const auto text = [](const char *pdu) { return frameSummary(record(frame(pdu)), 1); };
        QCOMPARE(text("030063000a"), QStringLiteral("FC03 read HR 100-109"));
        QCOMPARE(text("0400000001"), QStringLiteral("FC04 read IR 1"));
        QCOMPARE(text("0100000009"), QStringLiteral("FC01 read CO 1-9"));
        QCOMPARE(text("0200000002"), QStringLiteral("FC02 read DI 1-2"));
        QCOMPARE(text("05000bff00"), QStringLiteral("FC05 write CO 12 = ON"));
        QCOMPARE(text("060063007d"), QStringLiteral("FC06 write HR 100 = 125"));
        QCOMPARE(text("0f000000080109"), QStringLiteral("FC15 write CO 1-8"));
        QCOMPARE(text("10006300020442510000"), QStringLiteral("FC16 write HR 100-101"));
        QCOMPARE(text("2b0e01"), QStringLiteral("FC43 request"));
        QCOMPARE(frameSummary(record(hex("0001")), 1), QStringLiteral("Incomplete request"));
    }

    void failures()
    {
        const QByteArray request = frame("0300630001");
        const QString start = QStringLiteral("FC03 read HR 100 \u00B7 ");
        QCOMPARE(frameSummary(record(request, ModbusError::Exception, 2, frame("8302")), 1),
                 start + QStringLiteral("exception 02: illegal data address"));
        QCOMPARE(frameSummary(record(request, ModbusError::Timeout, 0, {}, "timed out"), 1),
                 start + QStringLiteral("no reply"));
        FrameRecord foreign = record(request, ModbusError::Timeout, 0, {}, "timed out");
        foreign.skippedReplies = 2;
        QCOMPARE(frameSummary(foreign, 1),
                 start + QStringLiteral("only replies with another transaction id"));
        QCOMPARE(frameSummary(record(request, ModbusError::ConnectionLost, 0, {}, "reset"), 1),
                 start + QStringLiteral("reset"));
        QCOMPARE(frameSummary(record(request, ModbusError::Other, 0, hex("00"), "Malformed reply: x"), 1),
                 start + QStringLiteral("Malformed reply: x"));
    }

    void writes()
    {
        for (const auto &exchange : kExchanges) {
            const QByteArray request = frame(exchange[0]);
            const int function = quint8(request.at(7));
            QCOMPARE(isWriteRequest(record(request)), function == 5 || function == 6 || function >= 15);
        }
        QVERIFY(!isWriteRequest(record(hex("0001"))));
    }

    void touching()
    {
        const FrameRecord read = record(frame("030063000a")); // HR protocol 99..108
        QVERIFY(touches(read, Area::HoldingRegister, 99, 1));
        QVERIFY(touches(read, Area::HoldingRegister, 108, 5));
        QVERIFY(touches(read, Area::HoldingRegister, 90, 10));
        QVERIFY(!touches(read, Area::HoldingRegister, 90, 9));
        QVERIFY(!touches(read, Area::HoldingRegister, 109, 5));
        QVERIFY(!touches(read, Area::HoldingRegister, 100, 0));
        QVERIFY(!touches(read, Area::InputRegister, 99, 1));
        QVERIFY(touches(record(frame("05000bff00")), Area::Coil, 11, 1));
        QVERIFY(touches(record(frame("10006300020442510000")), Area::HoldingRegister, 100, 1));
        QVERIFY(!touches(record(frame("1000630002")), Area::HoldingRegister, 99, 1)); // no data
        QVERIFY(!touches(record(frame("2b0e01")), Area::HoldingRegister, 0, 65536));
    }
};

QTEST_APPLESS_MAIN(TstFrame)
#include "tst_frame.moc"
