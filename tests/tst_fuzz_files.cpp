// Mutated project, scenario, server-config and session files: byte flips, truncation, wrong JSON
// types, huge numbers, NaN strings, deep nesting, duplicated and missing keys, damaged recording
// data.
//
// Checks: a loader returns a value or a non-empty error (never crashes or hangs); a session that
// is refused leaves the current one untouched; a valid file round-trips unchanged; a value that
// was loaded can be saved and loaded again and stays the same.

#include "ProjectIO.h"
#include "Recorder.h"
#include "Scenario.h"
#include "ServerConfig.h"
#include "SessionIO.h"
#include "TestSettings.h"
#include "TestSupport.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtEndian>
#include <QtTest>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

using mbtest::TestRandom;

using namespace mb;

namespace {

struct SeedFile {
    QString name;
    QByteArray bytes;
};

QByteArray readFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

QList<SeedFile> examples(const QString &suffix)
{
    QList<SeedFile> out;
    const QDir dir(QStringLiteral(MC_EXAMPLES_DIR));
    for (const QString &name : dir.entryList({QStringLiteral("*.") + suffix}, QDir::Files, QDir::Name))
        out.append({name, readFile(dir.filePath(name))});
    return out;
}

// --- mutations -----------------------------------------------------------------------------

/// Literal texts that replace a number: not all of them are JSON.
const char *const kNumberTokens[] = {
    "NaN", "Infinity", "-Infinity", "1e999", "-1e999", "1e308", "-1e308", "1e-400",
    "18446744073709551616", "9223372036854775807", "99999999999999999999999999", "4294967296",
    "4294967295", "2147483648", "2147483647", "-2147483649", "65536", "65535", "-1", "-0",
    "0", "0.5", "007", "1.", "+5", "0x10", "null", "true", "\"1\"", "\"NaN\"", "[]", "{}",
};

QJsonValue hostileValue(TestRandom &rng)
{
    switch (rng.intIn(0, 17)) {
    case 0: return QJsonValue(QJsonValue::Null);
    case 1: return rng.chance(0.5);
    case 2: return 0;
    case 3: return -1;
    case 4: return rng.intIn(-100000, 100000);
    case 5: return rng.uniform(-1e3, 1e3);
    case 6: return rng.chance(0.5) ? 1e308 : -1e308;
    case 7: return rng.chance(0.5) ? 4294967296.0 : 2147483647.0;
    case 8: return QStringLiteral("NaN");
    case 9: return QStringLiteral("Infinity");
    case 10: return QString();
    case 11: return QString(rng.intIn(1, 5000), QLatin1Char('x'));
    case 12: return QString::fromUtf8(rng.bytes(rng.intIn(1, 12)));
    case 13: return QJsonArray();
    case 14: return QJsonObject();
    case 15: return QJsonArray{1, QStringLiteral("a"), QJsonValue(QJsonValue::Null)};
    case 16: {
        QJsonValue nested = 1;
        for (int i = rng.intIn(2, 200); i > 0; --i)
            nested = rng.chance(0.5) ? QJsonValue(QJsonArray{nested})
                                     : QJsonValue(QJsonObject{{QStringLiteral("a"), nested}});
        return nested;
    }
    default: return 5e-324;
    }
}

/// Changes one node somewhere below `value`.
QJsonValue changeNode(const QJsonValue &value, TestRandom &rng, int depth = 0)
{
    const bool here = depth > 0 && rng.chance(value.isObject() || value.isArray() ? 0.12 : 1.0);
    if (value.isObject() && !here) {
        QJsonObject o = value.toObject();
        const QStringList keys = o.keys();
        if (keys.isEmpty() || rng.chance(0.04)) {
            o.insert(rng.chance(0.5) ? QStringLiteral("extra") : QStringLiteral("type"), hostileValue(rng));
            return o;
        }
        const QString key = keys.at(rng.intIn(0, static_cast<int>(keys.size()) - 1));
        if (rng.chance(0.1))
            o.remove(key);
        else
            o.insert(key, changeNode(o.value(key), rng, depth + 1));
        return o;
    }
    if (value.isArray() && !here) {
        QJsonArray a = value.toArray();
        if (a.isEmpty() || rng.chance(0.05)) {
            a.append(hostileValue(rng));
            return a;
        }
        const int i = rng.intIn(0, static_cast<int>(a.size()) - 1);
        if (rng.chance(0.08))
            a.removeAt(i);
        else if (rng.chance(0.08))
            a.insert(i, a.at(i)); // duplicate entry (duplicate tag ids, columns, ...)
        else if (rng.chance(0.02)) {
            const QJsonValue entry = a.at(i);
            for (int n = rng.intIn(20, 300); n > 0; --n)
                a.append(entry);
        } else
            a.replace(i, changeNode(a.at(i), rng, depth + 1));
        return a;
    }
    // Often a value of the same type, so that the change reaches the range checks behind the
    // type checks.
    if (value.isDouble() && rng.chance(0.4)) {
        const double d = value.toDouble();
        const double same[] = {0.0, -d, d + 1, d - 1, d * 1000, d / 1000, 0.5, 100, 101, 1e9};
        return rng.pick(same);
    }
    if (value.isString() && rng.chance(0.4)) {
        static const char *const same[] = {"holding", "coil", "bool", "float32", "DCBA", "right",
                                           "pump", "relay", "auto", "flow", "temperature", "custom",
                                           "integrating", "ultimate", "#ZZZZZZ", "min", "echo", "lag"};
        return QString::fromLatin1(rng.pick(same));
    }
    if (value.isBool() && rng.chance(0.4))
        return !value.toBool();
    return hostileValue(rng);
}

/// Byte offsets of the matches of `pattern` in `bytes` (ASCII patterns).
QList<QPair<int, int>> matches(const QByteArray &bytes, const QRegularExpression &pattern)
{
    QList<QPair<int, int>> out;
    auto it = pattern.globalMatch(QString::fromLatin1(bytes));
    while (it.hasNext()) {
        const auto m = it.next();
        out.append({static_cast<int>(m.capturedStart(1)), static_cast<int>(m.capturedLength(1))});
    }
    return out;
}

QByteArray mutateText(QByteArray bytes, TestRandom &rng)
{
    static const QRegularExpression number(
        QStringLiteral("[:\\[,]\\s*(-?\\d+(?:\\.\\d+)?(?:[eE][+-]?\\d+)?)"));
    static const QRegularExpression key(QStringLiteral("(\"[A-Za-z0-9]+\")\\s*:"));
    const auto size = [&bytes] { return static_cast<int>(bytes.size()); };
    if (bytes.isEmpty())
        return rng.bytes(rng.intIn(0, 20));

    switch (rng.intIn(0, 8)) {
    case 0: // byte flips
        for (int i = rng.intIn(1, 6); i > 0; --i) {
            const int at = rng.intIn(0, size() - 1);
            bytes[at] = static_cast<char>(static_cast<quint8>(bytes[at]) ^ (1 << rng.intIn(0, 7)));
        }
        break;
    case 1: bytes.truncate(rng.intIn(0, size() - 1)); break;
    case 2: bytes.insert(rng.intIn(0, size()), rng.bytes(rng.intIn(1, 16))); break;
    case 3: { // cut or repeat a stretch
        const int at = rng.intIn(0, size() - 1);
        const int n = rng.intIn(1, std::min(200, size() - at));
        if (rng.chance(0.5))
            bytes.remove(at, n);
        else
            bytes.insert(at, bytes.mid(at, n));
        break;
    }
    case 4:
    case 5: { // a number becomes something else
        const auto found = matches(bytes, number);
        if (found.isEmpty())
            break;
        const auto [at, n] = found.at(rng.intIn(0, static_cast<int>(found.size()) - 1));
        bytes.replace(at, n, rng.pick(kNumberTokens));
        break;
    }
    case 6:
    case 7: { // a duplicated key, before or after the real one
        const auto found = matches(bytes, key);
        if (found.isEmpty())
            break;
        const auto [at, n] = found.at(rng.intIn(0, static_cast<int>(found.size()) - 1));
        const QByteArray extra = bytes.mid(at, n) + ':' + rng.pick(kNumberTokens) + ',';
        bytes.insert(at, extra);
        break;
    }
    default: { // deep nesting, closed or not
        const int depth = rng.chance(0.5) ? rng.intIn(500, 1500) : rng.intIn(10000, 100000);
        const bool object = rng.chance(0.3);
        QByteArray open = object ? QByteArray("{\"a\":") : QByteArray("[");
        QByteArray nest = open.repeated(depth);
        if (rng.chance(0.7))
            nest += '1' + QByteArray(depth, object ? '}' : ']');
        const auto found = matches(bytes, number);
        if (found.isEmpty() || rng.chance(0.2)) {
            bytes = nest;
        } else {
            const auto [at, n] = found.at(rng.intIn(0, static_cast<int>(found.size()) - 1));
            bytes.replace(at, n, nest);
        }
        break;
    }
    }
    return bytes;
}

/// Mostly structural changes (the result is still JSON), otherwise damage to the text.
QByteArray mutate(const QByteArray &source, TestRandom &rng)
{
    const QJsonDocument doc = QJsonDocument::fromJson(source);
    if (doc.isObject() && rng.chance(0.55)) {
        QJsonValue root = doc.object();
        for (int i = rng.chance(0.7) ? 1 : rng.intIn(2, 4); i > 0; --i)
            root = changeNode(root, rng);
        if (root.isObject())
            return QJsonDocument(root.toObject()).toJson(QJsonDocument::Compact);
    }
    QByteArray bytes = mutateText(source, rng);
    if (rng.chance(0.2))
        bytes = mutateText(bytes, rng);
    return bytes;
}

/// Damages one recording data string of a session (the base64 or what is inside it).
QByteArray mutateRecording(const QByteArray &source, TestRandom &rng)
{
    QJsonObject root = QJsonDocument::fromJson(source).object();
    QJsonObject rec = root.value(QStringLiteral("recording")).toObject();
    QJsonArray columns = rec.value(QStringLiteral("columns")).toArray();
    const int column = rng.intIn(-1, static_cast<int>(columns.size()) - 1); // -1: the times
    QJsonObject col = column < 0 ? QJsonObject() : columns.at(column).toObject();
    QByteArray data = (column < 0 ? rec.value(QStringLiteral("times")) : col.value(QStringLiteral("values")))
                          .toString()
                          .toLatin1();
    QByteArray packed = QByteArray::fromBase64(data); // 4 bytes size (big endian) + zlib
    switch (rng.intIn(0, 4)) {
    case 0: // damaged base64
        if (!data.isEmpty())
            data[rng.intIn(0, static_cast<int>(data.size()) - 1)] = static_cast<char>(rng.intIn(32, 126));
        break;
    case 1: // damaged compressed stream
        if (packed.size() > 4) {
            const int at = rng.intIn(4, static_cast<int>(packed.size()) - 1);
            packed[at] = static_cast<char>(static_cast<quint8>(packed[at]) ^ rng.intIn(1, 255));
        }
        data = packed.toBase64();
        break;
    case 2: // cut short
        packed.truncate(rng.intIn(0, static_cast<int>(packed.size())));
        data = packed.toBase64();
        break;
    case 3: // a wrong size in the header
        if (packed.size() >= 4) {
            const quint32 sizes[] = {0, 1, 8, 1000000, 0x7FFFFFFF, 0xFFFFFFFF};
            qToBigEndian<quint32>(rng.pick(sizes), packed.data());
        }
        data = packed.toBase64();
        break;
    default: { // other numbers: non-finite, decreasing, too few, too many
        QByteArray raw = qUncompress(packed);
        const int count = static_cast<int>(raw.size() / 8);
        if (count > 0 && rng.chance(0.8)) {
            const double values[] = {std::numeric_limits<double>::quiet_NaN(),
                                     std::numeric_limits<double>::infinity(),
                                     -std::numeric_limits<double>::infinity(), -1.0, 1e308, 0.0};
            const double v = rng.pick(values);
            quint64 bits;
            std::memcpy(&bits, &v, sizeof bits);
            qToLittleEndian<quint64>(bits, raw.data() + 8 * rng.intIn(0, count - 1));
        } else if (rng.chance(0.5)) {
            raw.append(rng.bytes(rng.intIn(1, 24)));
        } else {
            raw.chop(rng.intIn(1, 24));
        }
        data = qCompress(raw).toBase64();
        break;
    }
    }
    if (column < 0) {
        rec.insert(QStringLiteral("times"), QString::fromLatin1(data));
    } else {
        col.insert(QStringLiteral("values"), QString::fromLatin1(data));
        columns.replace(column, col);
        rec.insert(QStringLiteral("columns"), columns);
    }
    root.insert(QStringLiteral("recording"), rec);
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

// --- files written by the test -------------------------------------------------------------

/// A project that uses every optional key of the file format.
Project fullProject()
{
    Project p;
    p.connection.host = QStringLiteral("192.168.1.20");
    p.connection.port = 1502;
    p.connection.unitId = 7;
    p.connection.timeoutMs = 800;
    p.connection.pollPeriodMs = 250;

    Tag level;
    level.id = 1;
    level.name = QString::fromUtf8("Niveau \xC3\xA9 \"A\"");
    level.area = Area::HoldingRegister;
    level.address = 100;
    level.type = ValueType::Float32;
    level.byteOrder = ByteOrder::CDAB;
    level.gain = 0.1;
    level.offset = -2.5;
    level.unit = QStringLiteral("%");
    level.writable = true;
    level.axis = YAxis::Right;
    level.quickA = 0.0;
    level.quickB = 75.5;
    level.writeMin = 0.0;
    level.writeMax = 100.0;
    level.encodingVerified = false;
    Tag counter;
    counter.id = 2;
    counter.name = QStringLiteral("Counter");
    counter.area = Area::InputRegister;
    counter.address = 3;
    counter.type = ValueType::UInt16;
    counter.confirmed16Bit = true;
    Tag pump;
    pump.id = 5;
    pump.name = QStringLiteral("Pump");
    pump.area = Area::Coil;
    pump.address = 1;
    pump.type = ValueType::Bool;
    pump.writable = true;
    p.tags = {level, counter, pump};
    p.nextTagId = 6;
    p.addressBase = 1;
    p.locked = true;
    p.yLeft = std::pair<double, double>{-10.0, 110.0};

    AnalysisSettings &a = p.analysis;
    a.pvTagId = 1;
    a.setpointTagIds = {1, 2};
    a.deltaCoTagId = 2;
    a.pvRangeMin = 0.0;
    a.pvRangeMax = 100.0;
    a.compareMethods = {ModelMethod::Smith, ModelMethod::Tangent};
    a.closedLoop.modelSet = true;
    a.closedLoop.modelK = 1.5;
    a.closedLoop.modelSource = QStringLiteral("Step 1");
    KeptResult kept;
    kept.label = QStringLiteral("Step 1");
    kept.deltaCo = 10.0;
    kept.deltaPv = 8.0;
    kept.gain = 0.8;
    kept.timeConstantS = 12.0;
    kept.fitPercent = 93.5;
    a.keptResults = {kept};
    return p;
}

void fillRecording(Recorder &recording, TestRandom &rng)
{
    recording.setStartTime(QDateTime::fromString(QStringLiteral("2026-03-04T10:11:12.345+01:00"),
                                                 Qt::ISODateWithMs));
    for (int row = 0; row < 120; ++row) {
        SampleBatch batch;
        batch.t = row * 0.25;
        for (const TagId id : {TagId(1), TagId(2), TagId(5)}) {
            TagSample s;
            s.tagId = id;
            s.value = id == 5 ? double(row / 10 % 2) : rng.uniform(-1000.0, 1000.0);
            s.quality = rng.chance(0.1) ? Quality::Timeout : Quality::Good;
            batch.samples.append(s);
        }
        recording.append(batch);
    }
}

SessionCursors someCursors()
{
    SessionCursors c;
    c.trendC1 = 1.5;
    c.analysisC1 = 2.0;
    c.analysisC2 = 20.0;
    c.trendExtra.insert(4, 7.25);
    return c;
}

bool sameBits(double a, double b)
{
    return (std::isnan(a) && std::isnan(b)) || a == b;
}

QByteArray sameRecording(const Recorder &a, const Recorder &b)
{
    if (a.startTime().isValid() != b.startTime().isValid()
        || (a.startTime().isValid() && a.startTime() != b.startTime()))
        return "start time";
    if (a.size() != b.size() || a.tagIds() != b.tagIds())
        return "rows or tags";
    for (qsizetype r = 0; r < a.size(); ++r) {
        if (!sameBits(a.timeAt(r), b.timeAt(r)))
            return "time of row " + QByteArray::number(r);
        for (const TagId id : a.tagIds()) {
            if (!sameBits(a.valueAt(r, id), b.valueAt(r, id)))
                return "value of row " + QByteArray::number(r);
        }
    }
    return {};
}

/// The flow of a pump outlet is only written when the outlet is a pump (see Scenario.h).
mbloop::Scenario asSaved(mbloop::Scenario s)
{
    if (s.process == mbloop::ProcessKind::Level && s.params.outletMode == mbloop::OutletMode::Valve)
        s.params.outletPumpLpm = mbloop::LoopParams{}.outletPumpLpm;
    return s;
}

/// The per-tag "analyzed" flag of older files is read (into the analysis settings) but no longer
/// written (see ProjectIO.h).
Project asSaved(Project p)
{
    for (Tag &tag : p.tags)
        tag.analyzed = false;
    return p;
}

// --- checks of one input -------------------------------------------------------------------
// Each returns an empty string when the loader behaved; `loaded` counts the accepted inputs.

QByteArray checkProject(const QByteArray &input, int &loaded)
{
    QString error;
    const auto value = projectFromJson(input, &error);
    if (!value)
        return error.isEmpty() ? QByteArray("refused without an error") : QByteArray();
    ++loaded;
    const QByteArray saved = projectToJson(*value);
    const auto again = projectFromJson(saved, &error);
    if (!again)
        return "saved, then refused: " + error.toUtf8();
    if (!(*again == asSaved(*value)))
        return "changed by saving and loading";
    if (!(again->analysis == value->analysis))
        return "changed by saving and loading";
    if (projectToJson(*again) != saved)
        return "saved differently the second time";
    return {};
}

QByteArray checkScenario(const QByteArray &input, int &loaded)
{
    QString error;
    const auto value = mbloop::scenarioFromJson(input, &error);
    if (!value)
        return error.isEmpty() ? QByteArray("refused without an error") : QByteArray();
    ++loaded;
    const QByteArray saved = mbloop::scenarioToJson(*value);
    const auto again = mbloop::scenarioFromJson(saved, &error);
    if (!again)
        return "saved, then refused: " + error.toUtf8();
    if (!(*again == asSaved(*value)))
        return "changed by saving and loading";
    if (mbloop::scenarioToJson(*again) != saved)
        return "saved differently the second time";
    return {};
}

/// The server never saves its configuration: an accepted one must be usable as it is.
QByteArray checkServerConfig(const QByteArray &input, int &loaded)
{
    QString error;
    const auto c = mbsim::parseServerConfig(input, &error);
    if (!c)
        return error.isEmpty() ? QByteArray("refused without an error") : QByteArray();
    ++loaded;
    if (c->host.isEmpty() || c->port == 0 || c->unitId < 0 || c->unitId > 247 || c->tickMs < 1
        || c->delayMs < 0 || !(c->dropPercent >= 0 && c->dropPercent <= 100))
        return "a setting out of range";
    for (const int count : {c->holdingCount, c->inputCount, c->coilCount, c->discreteCount}) {
        if (count < 1 || count > 65536)
            return "a register count out of range";
    }
    for (const auto &b : c->signalBindings) {
        if (b.inputAddress + mbsim::registerCount(b.format) > c->inputCount
            || !(b.params.periodS > 0) || !(b.params.tauS > 0)
            || !(b.params.deadTimeS >= 0 && b.params.deadTimeS <= 60)
            || (b.params.kind == mbsim::SignalKind::Lag && b.params.sourceAddress >= c->holdingCount))
            return "a signal that does not fit";
    }
    for (const auto &h : c->holdingValues) {
        if (h.address + mbsim::registerCount(h.format) > c->holdingCount || !std::isfinite(h.value))
            return "a holding value that does not fit";
    }
    for (const quint16 coil : c->coilsOn) {
        if (coil >= c->coilCount)
            return "a coil outside coilCount";
    }
    for (const auto &b : c->bitBindings) {
        if (b.discreteAddress >= c->discreteCount || !(b.periodS > 0)
            || (b.kind == mbsim::BitBinding::Kind::Echo && b.coil >= c->coilCount))
            return "a bit signal that does not fit";
    }
    return {};
}

QByteArray checkSession(const QByteArray &input, int &loaded)
{
    // What is open before loading: a refused file must leave it alone.
    Project before;
    before.addressBase = 1;
    Recorder beforeRows(16);
    SampleBatch batch;
    batch.t = 3.0;
    batch.samples.append({TagId(9), 0, 42.0, Quality::Good});
    beforeRows.append(batch);
    SessionCursors beforeCursors;
    beforeCursors.trendC2 = 9.0;

    Project project = before;
    Recorder recording = beforeRows;
    SessionCursors cursors = beforeCursors;
    QString error;
    if (!sessionFromJson(input, project, recording, cursors, &error)) {
        if (error.isEmpty())
            return "refused without an error";
        if (!(project == before) || !(cursors == beforeCursors) || recording.capacity() != 16
            || !sameRecording(recording, beforeRows).isEmpty())
            return "refused, but the current session was changed";
        return {};
    }
    ++loaded;
    const QByteArray saved = sessionToJson(project, recording, cursors);
    Project project2;
    Recorder recording2(16);
    SessionCursors cursors2;
    if (!sessionFromJson(saved, project2, recording2, cursors2, &error))
        return "saved, then refused: " + error.toUtf8();
    if (!(project2 == asSaved(project)))
        return "the project changed by saving and loading";
    if (!(cursors2 == cursors))
        return "the cursors changed by saving and loading";
    const QByteArray difference = sameRecording(recording, recording2);
    if (!difference.isEmpty())
        return "changed by saving and loading: " + difference;
    return {};
}

/// Runs `check` on `perSeed` mutants of every seed file.
template<typename Check, typename Mutate>
void fuzz(const QList<SeedFile> &seeds, int perSeed, std::uint64_t seed, Check check, Mutate mutator,
          const char *what)
{
    TestRandom rng(seed);
    mbtest::Watchdog watchdog(60.0 * mbtest::scaled(1, 30), QString::fromLatin1(what));
    int loaded = 0;
    int total = 0;
    for (const SeedFile &file : seeds) {
        for (int i = 0; i < perSeed; ++i, ++total) {
            const QByteArray input = mutator(file.bytes, rng);
            const QByteArray problem = check(input, loaded);
            if (!problem.isEmpty()) {
                qWarning("input (%lld bytes): %s", static_cast<long long>(input.size()),
                         input.left(4000).constData());
                QFAIL(qPrintable(QStringLiteral("%1, mutant %2: %3")
                                     .arg(file.name)
                                     .arg(i)
                                     .arg(QString::fromUtf8(problem))));
            }
        }
    }
    qInfo("%s: %d inputs, %d loaded, %d refused", what, total, loaded, total - loaded);
    QVERIFY(loaded > 0 && loaded < total);
}

} // namespace

class TstFuzzFiles : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase();
    void validFilesRoundTrip();
    void knownHardInputs();
    void mutatedProjects();
    void mutatedScenarios();
    void mutatedServerConfigs();
    void mutatedSessions();
    void mutatedFilesOnDisk();

private:
    QTemporaryDir m_dir;
    QList<SeedFile> m_projects;
    QList<SeedFile> m_scenarios;
    QList<SeedFile> m_servers;
    QList<SeedFile> m_sessions;
};

void TstFuzzFiles::initTestCase()
{
    QVERIFY(mbtest::usePrivateSettings(QStringLiteral("tst_fuzz_files")));
    QVERIFY(m_dir.isValid());
    m_projects = examples(QStringLiteral("mbproj"));
    m_scenarios = examples(QStringLiteral("mbloop"));
    m_servers = {{QStringLiteral("server.example.json"), readFile(QStringLiteral(MC_SERVER_EXAMPLE))}};
    QVERIFY(!m_projects.isEmpty());
    QVERIFY(!m_scenarios.isEmpty());
    QVERIFY(!m_servers.first().bytes.isEmpty());

    // Files written by the real savers.
    QString error;
    const QString projectPath = m_dir.filePath(QStringLiteral("full.mbproj"));
    QVERIFY2(saveProject(projectPath, fullProject(), &error), qPrintable(error));
    m_projects.append({QStringLiteral("full.mbproj"), readFile(projectPath)});

    TestRandom rng(17);
    Recorder recording(1000);
    fillRecording(recording, rng);
    const QString sessionPath = m_dir.filePath(QStringLiteral("test.mbsession"));
    QVERIFY2(saveSession(sessionPath, fullProject(), recording, someCursors(), &error), qPrintable(error));
    m_sessions.append({QStringLiteral("test.mbsession"), readFile(sessionPath)});
    const QString emptyPath = m_dir.filePath(QStringLiteral("empty.mbsession"));
    QVERIFY2(saveSession(emptyPath, Project{}, Recorder(10), SessionCursors{}, &error), qPrintable(error));
    m_sessions.append({QStringLiteral("empty.mbsession"), readFile(emptyPath)});
}

void TstFuzzFiles::validFilesRoundTrip()
{
    int loaded = 0;
    for (const SeedFile &f : std::as_const(m_projects)) {
        const QByteArray problem = checkProject(f.bytes, loaded);
        QVERIFY2(problem.isEmpty(), qPrintable(f.name + QStringLiteral(": ") + QString::fromUtf8(problem)));
    }
    QCOMPARE(loaded, static_cast<int>(m_projects.size()));
    QString error;
    const auto full = projectFromJson(m_projects.last().bytes, &error);
    QVERIFY2(full, qPrintable(error));
    QVERIFY(*full == fullProject());
    QCOMPARE(projectToJson(*full), m_projects.last().bytes);

    loaded = 0;
    for (const SeedFile &f : std::as_const(m_scenarios)) {
        const QByteArray problem = checkScenario(f.bytes, loaded);
        QVERIFY2(problem.isEmpty(), qPrintable(f.name + QStringLiteral(": ") + QString::fromUtf8(problem)));
        // Also through the file functions.
        const auto value = mbloop::scenarioFromJson(f.bytes, &error);
        const QString path = m_dir.filePath(f.name);
        QVERIFY2(mbloop::saveScenario(path, *value, &error), qPrintable(error));
        const auto again = mbloop::loadScenario(path, &error);
        QVERIFY2(again && *again == *value, qPrintable(f.name + QStringLiteral(": ") + error));
    }
    QCOMPARE(loaded, static_cast<int>(m_scenarios.size()));

    loaded = 0;
    QCOMPARE(checkServerConfig(m_servers.first().bytes, loaded), QByteArray());
    QCOMPARE(loaded, 1);

    for (const SeedFile &f : std::as_const(m_sessions)) {
        Project project;
        Recorder recording(16);
        SessionCursors cursors;
        QVERIFY2(sessionFromJson(f.bytes, project, recording, cursors, &error), qPrintable(error));
        QCOMPARE(sessionToJson(project, recording, cursors), f.bytes);
        if (f.name == QStringLiteral("test.mbsession")) {
            QVERIFY(project == fullProject());
            QVERIFY(cursors == someCursors());
            TestRandom rng(17);
            Recorder expected(1000);
            fillRecording(expected, rng);
            QCOMPARE(sameRecording(expected, recording), QByteArray());
        }
    }
}

void TstFuzzFiles::knownHardInputs()
{
    // The highest tag id: the next id, one above it, is saved and must be read back.
    int loaded = 0;
    QCOMPARE(checkProject(R"({"format":"modbus-control-project","version":1,)"
                          R"("tags":[{"id":2147483647}]})", loaded),
             QByteArray());
    QCOMPARE(loaded, 1);

    // Recording data whose compressed stream ends early, or asks for a preset dictionary.
    const QByteArray whole = qCompress(QByteArray(800, 'x'));
    const QByteArray broken[] = {whole.left(whole.size() - 1), whole.left(whole.size() / 2),
                                 whole.left(6), whole.left(4),
                                 QByteArray::fromHex("00000320" "78bb" "000000010000")};
    for (const QByteArray &packed : broken) {
        QJsonObject root = QJsonDocument::fromJson(m_sessions.first().bytes).object();
        QJsonObject rec = root.value(QStringLiteral("recording")).toObject();
        rec.insert(QStringLiteral("times"), QString::fromLatin1(packed.toBase64()));
        rec.insert(QStringLiteral("rows"), 100);
        rec.insert(QStringLiteral("columns"), QJsonArray());
        root.insert(QStringLiteral("recording"), rec);
        Project project;
        Recorder recording(16);
        SessionCursors cursors;
        QString error;
        QVERIFY(!sessionFromJson(QJsonDocument(root).toJson(), project, recording, cursors, &error));
        QVERIFY2(error.contains(QStringLiteral("compressed")), qPrintable(error));
    }
}

void TstFuzzFiles::mutatedProjects()
{
    const std::uint64_t seed = mbtest::testSeed(0xF11E0001, "mutatedProjects");
    fuzz(m_projects, mbtest::scaled(250, 1200), seed, checkProject, mutate, "projects");
}

void TstFuzzFiles::mutatedScenarios()
{
    const std::uint64_t seed = mbtest::testSeed(0xF11E0002, "mutatedScenarios");
    fuzz(m_scenarios, mbtest::scaled(150, 400), seed, checkScenario, mutate, "scenarios");
}

void TstFuzzFiles::mutatedServerConfigs()
{
    const std::uint64_t seed = mbtest::testSeed(0xF11E0003, "mutatedServerConfigs");
    fuzz(m_servers, mbtest::scaled(600, 4000), seed, checkServerConfig, mutate, "server configurations");
}

void TstFuzzFiles::mutatedSessions()
{
    const std::uint64_t seed = mbtest::testSeed(0xF11E0004, "mutatedSessions");
    fuzz(m_sessions, mbtest::scaled(150, 400), seed, checkSession, mutate, "sessions");
    if (QTest::currentTestFailed())
        return;
    fuzz({m_sessions.first()}, mbtest::scaled(150, 400), seed + 1, checkSession, mutateRecording,
         "recording data");
}

void TstFuzzFiles::mutatedFilesOnDisk()
{
    // The same through the functions that read from a path.
    TestRandom rng(mbtest::testSeed(0xF11E0005, "mutatedFilesOnDisk"));
    mbtest::Watchdog watchdog(60.0, QStringLiteral("mutatedFilesOnDisk"));
    const QString path = m_dir.filePath(QStringLiteral("mutant.json"));
    const auto write = [&path](const QByteArray &bytes) {
        QFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
    };
    for (int i = 0; i < mbtest::scaled(20, 500); ++i) {
        QString error;
        QVERIFY(write(mutate(m_projects.last().bytes, rng)));
        QVERIFY(loadProject(path, &error) || !error.isEmpty());
        error.clear();
        QVERIFY(write(mutate(m_scenarios.first().bytes, rng)));
        QVERIFY(mbloop::loadScenario(path, &error) || !error.isEmpty());
        error.clear();
        QVERIFY(write(mutate(m_servers.first().bytes, rng)));
        QVERIFY(mbsim::loadServerConfig(path, &error) || !error.isEmpty());
        error.clear();
        QVERIFY(write(mutate(m_sessions.first().bytes, rng)));
        Project project;
        Recorder recording(16);
        SessionCursors cursors;
        QVERIFY(loadSession(path, project, recording, cursors, &error) || !error.isEmpty());
    }
    // A missing file and a folder.
    for (const QString &bad : {m_dir.filePath(QStringLiteral("missing.json")), m_dir.path()}) {
        QString a;
        QString b;
        QString c;
        QString d;
        QVERIFY(!loadProject(bad, &a) && !a.isEmpty());
        QVERIFY(!mbloop::loadScenario(bad, &b) && !b.isEmpty());
        QVERIFY(!mbsim::loadServerConfig(bad, &c) && !c.isEmpty());
        Project project;
        Recorder recording(16);
        SessionCursors cursors;
        QVERIFY(!loadSession(bad, project, recording, cursors, &d) && !d.isEmpty());
    }
}

QTEST_GUILESS_MAIN(TstFuzzFiles)
#include "tst_fuzz_files.moc"
