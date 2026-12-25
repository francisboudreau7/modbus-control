#include "PortableSettings.h"
#include "RecoveryStore.h"

#include <QElapsedTimer>
#include <QLockFile>
#include <QProcess>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest>

#include <cstdio>

using namespace mb;

namespace {

/// First argument of the helper process: save one recording into the given folder and stay.
constexpr auto kHoldArgument = "--hold-recovery-file";

Recorder makeRecording(int rows, int tags = 2)
{
    Recorder r(std::max(rows + 10, 100));
    r.setStartTime(QDateTime(QDate(2026, 3, 4), QTime(14, 3)));
    for (int i = 0; i < rows; ++i) {
        SampleBatch b;
        b.t = i * 0.1;
        for (int k = 1; k <= tags; ++k) {
            TagSample s;
            s.tagId = TagId(k);
            s.value = k * 1000.0 + i;
            s.quality = Quality::Good;
            b.samples << s;
        }
        r.append(b);
    }
    return r;
}

int holdRecoveryFile(const QString &folder)
{
    RecoveryStore store(folder);
    QObject::connect(&store, &RecoveryStore::saved, [] {
        std::puts("READY");
        std::fflush(stdout);
    });
    QObject::connect(&store, &RecoveryStore::failed, [] { QCoreApplication::exit(2); });
    store.save(Project{}, makeRecording(20), SessionCursors{});
    QTimer::singleShot(60000, qApp, &QCoreApplication::quit); // never outlive a failed test for long
    return QCoreApplication::exec();
}

} // namespace

class TstRecoveryStore : public QObject
{
    Q_OBJECT

    static QStringList filesIn(const QString &folder)
    {
        return QDir(folder).entryList(QDir::Files, QDir::Name);
    }

    static QStringList sessionsIn(const QString &folder)
    {
        return QDir(folder).entryList({QStringLiteral("*.mbsession")}, QDir::Files, QDir::Name);
    }

    static bool saveAndWait(RecoveryStore &store, const Recorder &recording,
                            const SessionCursors &cursors = {})
    {
        QSignalSpy saved(&store, &RecoveryStore::saved);
        QSignalSpy failed(&store, &RecoveryStore::failed);
        if (!store.save(Project{}, recording, cursors))
            return false;
        if (!QTest::qWaitFor([&] { return saved.size() + failed.size() > 0; }, 20000))
            return false;
        return failed.isEmpty() && !store.isSaving();
    }

    /// An abandoned file: saved by a store that goes away without discard().
    static QString leaveFile(const QString &folder, int rows = 5)
    {
        const QStringList before = sessionsIn(folder);
        {
            RecoveryStore store(folder);
            if (!saveAndWait(store, makeRecording(rows)))
                return {};
        }
        for (const QString &name : sessionsIn(folder))
            if (!before.contains(name))
                return QDir(folder).filePath(name);
        return {};
    }

    static qsizetype rowsIn(const QString &path)
    {
        Project p;
        Recorder r;
        SessionCursors c;
        return loadSession(path, p, r, c) ? r.size() : -1;
    }

    static void setModified(const QString &path, const QDateTime &when)
    {
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadWrite));
        QVERIFY(f.setFileTime(when, QFileDevice::FileModificationTime));
    }

private slots:
    void constructingAndSearchingCreatesNothing()
    {
        QTemporaryDir tmp;
        const QString folder = tmp.filePath(QStringLiteral("recovery"));
        RecoveryStore store(folder);
        QCOMPARE(store.folder(), folder);
        QVERIFY(store.findAbandoned().isEmpty());
        QVERIFY(!store.hasFile());
        QVERIFY(!store.isSaving());
        store.discard();
        QVERIFY(!QFileInfo::exists(folder));
    }

    void saveWritesASessionAndLock()
    {
        QTemporaryDir tmp;
        const QString folder = tmp.filePath(QStringLiteral("a/recovery"));
        RecoveryStore store(folder);
        SessionCursors cursors;
        cursors.trendC1 = 0.5;
        QVERIFY(saveAndWait(store, makeRecording(30), cursors));
        QVERIFY(store.hasFile());
        QCOMPARE(sessionsIn(folder).size(), 1);
        const QString name = sessionsIn(folder).first();
        QVERIFY(QFileInfo::exists(QDir(folder).filePath(QFileInfo(name).completeBaseName() + ".lock")));

        Project p;
        Recorder r;
        SessionCursors c;
        QVERIFY(loadSession(QDir(folder).filePath(name), p, r, c));
        QCOMPARE(r.size(), qsizetype(30));
        QCOMPARE(r.valueAt(29, 2), 2029.0);
        QCOMPARE(c.trendC1.value_or(-1), 0.5);

        // A later save replaces the same file.
        QVERIFY(saveAndWait(store, makeRecording(40)));
        QCOMPARE(sessionsIn(folder), QStringList{name});
        QCOMPARE(rowsIn(QDir(folder).filePath(name)), qsizetype(40));
    }

    void snapshotIsNotAffectedByLaterChanges()
    {
        QTemporaryDir tmp;
        RecoveryStore store(tmp.path());
        Recorder recording = makeRecording(5000);
        QSignalSpy saved(&store, &RecoveryStore::saved);
        QVERIFY(store.save(Project{}, recording, SessionCursors{}));
        recording.clear();
        QVERIFY(saved.wait(20000));
        QCOMPARE(rowsIn(tmp.filePath(sessionsIn(tmp.path()).first())), qsizetype(5000));
    }

    void secondSaveWhileRunningDoesNothing()
    {
        QTemporaryDir tmp;
        RecoveryStore store(tmp.path());
        QSignalSpy saved(&store, &RecoveryStore::saved);
        const Recorder recording = makeRecording(2000);
        QVERIFY(store.save(Project{}, recording, SessionCursors{}));
        QVERIFY(store.isSaving());
        QVERIFY(!store.save(Project{}, recording, SessionCursors{}));
        QVERIFY(saved.wait(20000));
        QTest::qWait(50);
        QCOMPARE(saved.size(), 1);
        QVERIFY(!store.isSaving());
    }

    void discardRemovesFileAndLockAndDropsARunningSave()
    {
        QTemporaryDir tmp;
        RecoveryStore store(tmp.path());
        QVERIFY(saveAndWait(store, makeRecording(5)));
        const QString first = sessionsIn(tmp.path()).first();

        QSignalSpy saved(&store, &RecoveryStore::saved);
        QSignalSpy failed(&store, &RecoveryStore::failed);
        QVERIFY(store.save(Project{}, makeRecording(2000), SessionCursors{}));
        store.discard();
        QVERIFY(!store.isSaving());
        QVERIFY(!store.hasFile());
        QVERIFY(filesIn(tmp.path()).isEmpty());
        QTest::qWait(100);
        QCOMPARE(saved.size(), 0);
        QCOMPARE(failed.size(), 0);

        QVERIFY(saveAndWait(store, makeRecording(5)));
        QVERIFY(sessionsIn(tmp.path()).first() != first);
    }

    void destructorWaitsAndKeepsTheFile()
    {
        QTemporaryDir tmp;
        {
            RecoveryStore store(tmp.path());
            QVERIFY(store.save(Project{}, makeRecording(2000), SessionCursors{}));
        }
        QCOMPARE(sessionsIn(tmp.path()).size(), 1);
        QCOMPARE(filesIn(tmp.path()).size(), 1); // the lock is released
        RecoveryStore other(tmp.path());
        const auto found = other.findAbandoned();
        QCOMPARE(found.size(), 1);
        QCOMPARE(rowsIn(found.first().path), qsizetype(2000));
        QVERIFY(found.first().savedAt.isValid());
    }

    void filesOfRunningStoresAreLeftAlone()
    {
        QTemporaryDir tmp;
        auto first = std::make_unique<RecoveryStore>(tmp.path());
        RecoveryStore second(tmp.path());
        QVERIFY(saveAndWait(*first, makeRecording(5)));
        const QString path = tmp.filePath(sessionsIn(tmp.path()).first());
        QVERIFY(saveAndWait(second, makeRecording(6)));
        QCOMPARE(sessionsIn(tmp.path()).size(), 2);

        QVERIFY(first->findAbandoned().isEmpty()); // neither its own nor the other's
        QVERIFY(second.findAbandoned().isEmpty());
        QVERIFY(!second.removeAbandoned(path));
        QVERIFY(!second.adopt(path));
        QVERIFY(!first->removeAbandoned(path)); // own file
        QVERIFY(second.hasFile());
        QCOMPARE(filesIn(tmp.path()).size(), 4);

        first.reset();
        const auto found = second.findAbandoned();
        QCOMPARE(found.size(), 1);
        QCOMPARE(QFileInfo(found.first().path), QFileInfo(path));
        QVERIFY(second.removeAbandoned(found.first().path));
        QVERIFY(!second.removeAbandoned(found.first().path)); // already gone
        QCOMPARE(filesIn(tmp.path()).size(), 2);
    }

    void killedProcessLeavesAnAbandonedFile()
    {
        QTemporaryDir tmp;
        QProcess child;
        child.start(QCoreApplication::applicationFilePath(),
                    {QString::fromLatin1(kHoldArgument), tmp.path()});
        QVERIFY(child.waitForStarted(10000));
        QByteArray output;
        QVERIFY(QTest::qWaitFor(
            [&] {
                child.waitForReadyRead(100);
                output += child.readAllStandardOutput();
                return output.contains("READY");
            },
            30000));

        RecoveryStore store(tmp.path());
        QCOMPARE(sessionsIn(tmp.path()).size(), 1);
        const QString path = tmp.filePath(sessionsIn(tmp.path()).first());
        QVERIFY(store.findAbandoned().isEmpty());
        QVERIFY(!store.removeAbandoned(path));
        QVERIFY(!store.adopt(path));
        QCOMPARE(filesIn(tmp.path()).size(), 2); // the lock is still there

        child.kill();
        QVERIFY(child.waitForFinished(10000));
        QCOMPARE(filesIn(tmp.path()).size(), 2); // a killed process cannot clean up
        const auto found = store.findAbandoned();
        QCOMPARE(found.size(), 1);
        QCOMPARE(rowsIn(found.first().path), qsizetype(20));
        QVERIFY(store.removeAbandoned(found.first().path));
        QVERIFY(filesIn(tmp.path()).isEmpty());
    }

    void leftOversOfAKilledProcessAreRemoved()
    {
        QTemporaryDir tmp;
        QProcess child;
        child.start(QCoreApplication::applicationFilePath(),
                    {QString::fromLatin1(kHoldArgument), tmp.path()});
        QByteArray output;
        QVERIFY(QTest::qWaitFor(
            [&] {
                child.waitForReadyRead(100);
                output += child.readAllStandardOutput();
                return output.contains("READY");
            },
            30000));
        child.kill();
        QVERIFY(child.waitForFinished(10000));

        // As if it had died during its first write: a lock and a temporary file, no session.
        const QString session = sessionsIn(tmp.path()).first();
        QVERIFY(QFile::rename(tmp.filePath(session), tmp.filePath(session + QStringLiteral(".AbC123"))));
        RecoveryStore store(tmp.path());
        QVERIFY(store.findAbandoned().isEmpty());
        QVERIFY(filesIn(tmp.path()).isEmpty());
    }

    void lockOfAnotherComputerIsTaken()
    {
        // A portable copy crashed on one PC and is started on another.
        QTemporaryDir tmp;
        const QString path = leaveFile(tmp.path(), 6);
        const QFileInfo info(path);
        QFile lock(info.dir().filePath(info.completeBaseName() + QStringLiteral(".lock")));
        QVERIFY(lock.open(QIODevice::WriteOnly));
        lock.write("4242\nmodbus_control\nOTHER-PC\n11111111-2222-3333-4444-555555555555\n\n");
        lock.close();
        RecoveryStore store(tmp.path());
        QCOMPARE(store.findAbandoned().size(), 1);
        QVERIFY(store.adopt(path));
        RecoveryStore other(tmp.path());
        QVERIFY(other.findAbandoned().isEmpty()); // a live owner keeps it
    }

    void setAsideKeepsTheFile()
    {
        QTemporaryDir tmp;
        const QString path = leaveFile(tmp.path(), 6);
        RecoveryStore store(tmp.path());
        const QString kept = store.setAside(path);
        QVERIFY(kept.endsWith(QStringLiteral(".damaged")));
        QCOMPARE(rowsIn(kept), qsizetype(6));
        QVERIFY(store.findAbandoned().isEmpty());
        QCOMPARE(filesIn(tmp.path()), QStringList{QFileInfo(kept).fileName()});
    }

    void newestFirstAndHeldLocksKept()
    {
        QTemporaryDir tmp;
        const QString older = leaveFile(tmp.path(), 3);
        const QString newest = leaveFile(tmp.path(), 4);
        const QString middle = leaveFile(tmp.path(), 5);
        QVERIFY(!older.isEmpty() && !newest.isEmpty() && !middle.isEmpty());
        const QDateTime now = QDateTime::currentDateTime();
        setModified(older, now.addDays(-2));
        setModified(middle, now.addDays(-1));
        setModified(newest, now.addSecs(-10));

        const auto touch = [&](const QString &name) {
            QFile f(tmp.filePath(name));
            QVERIFY(f.open(QIODevice::WriteOnly));
        };
        QLockFile held(tmp.filePath(QStringLiteral("starting.lock")));
        held.setStaleLockTime(0);
        QVERIFY(held.tryLock(0)); // a running copy that has not written yet

        RecoveryStore store(tmp.path());
        const auto found = store.findAbandoned();
        QCOMPARE(found.size(), 3);
        QCOMPARE(QFileInfo(found.at(0).path), QFileInfo(newest));
        QCOMPARE(QFileInfo(found.at(1).path), QFileInfo(middle));
        QCOMPARE(QFileInfo(found.at(2).path), QFileInfo(older));
        QVERIFY(QFileInfo::exists(tmp.filePath(QStringLiteral("starting.lock"))));
        QCOMPARE(filesIn(tmp.path()).size(), 4); // three sessions and the held lock
    }

    void adoptTakesTheFileOver()
    {
        QTemporaryDir tmp;
        const QString abandoned = leaveFile(tmp.path(), 7);
        RecoveryStore store(tmp.path());
        QVERIFY(saveAndWait(store, makeRecording(5))); // its own, earlier file
        QCOMPARE(sessionsIn(tmp.path()).size(), 2);

        QVERIFY(store.adopt(abandoned));
        QVERIFY(store.adopt(abandoned));
        QVERIFY(store.hasFile());
        QCOMPARE(sessionsIn(tmp.path()), QStringList{QFileInfo(abandoned).fileName()});
        QVERIFY(store.findAbandoned().isEmpty());
        RecoveryStore other(tmp.path());
        QVERIFY(other.findAbandoned().isEmpty());
        QVERIFY(!other.adopt(abandoned));

        QVERIFY(saveAndWait(store, makeRecording(9)));
        QCOMPARE(sessionsIn(tmp.path()).size(), 1);
        QCOMPARE(rowsIn(abandoned), qsizetype(9));
        store.discard();
        QVERIFY(filesIn(tmp.path()).isEmpty());
        QVERIFY(!store.adopt(abandoned)); // gone
    }

    void uncreatableFolderFails()
    {
        QTemporaryDir tmp;
        QFile blocker(tmp.filePath(QStringLiteral("file")));
        QVERIFY(blocker.open(QIODevice::WriteOnly));
        blocker.close();

        RecoveryStore store(tmp.filePath(QStringLiteral("file/recovery")));
        QSignalSpy saved(&store, &RecoveryStore::saved);
        QSignalSpy failed(&store, &RecoveryStore::failed);
        QVERIFY(store.save(Project{}, makeRecording(5), SessionCursors{}));
        QCOMPARE(failed.size(), 0); // queued
        QVERIFY(failed.wait(5000));
        QVERIFY(!failed.first().first().toString().isEmpty());
        QVERIFY(!store.isSaving());
        QVERIFY(!store.hasFile());
        QCOMPARE(saved.size(), 0);
        QVERIFY(store.findAbandoned().isEmpty());
    }

    void failedWriteReportsAndRecovers()
    {
        QTemporaryDir tmp;
        RecoveryStore store(tmp.path());
        QVERIFY(saveAndWait(store, makeRecording(5)));
        const QString path = tmp.filePath(sessionsIn(tmp.path()).first());
        QVERIFY(QFile::remove(path));
        QVERIFY(QDir().mkdir(path)); // a folder where the file should go

        QSignalSpy failed(&store, &RecoveryStore::failed);
        QVERIFY(store.save(Project{}, makeRecording(5), SessionCursors{}));
        QVERIFY(failed.wait(20000));
        QVERIFY(!store.isSaving());

        QVERIFY(QDir().rmdir(path));
        QVERIFY(saveAndWait(store, makeRecording(6)));
        QCOMPARE(rowsIn(path), qsizetype(6));
    }

    void saveDoesNotBlockTheGuiThread()
    {
        QTemporaryDir tmp;
        RecoveryStore store(tmp.path());
        Recorder recording = makeRecording(72000, 10);
        QSignalSpy saved(&store, &RecoveryStore::saved);

        // The best of three: on a busy computer a single measurement can be interrupted.
        double saveMs = 1.0e9;
        double appendMs = 1.0e9;
        for (int attempt = 0; attempt < 3; ++attempt) {
            QElapsedTimer timer;
            timer.start();
            QVERIFY(store.save(Project{}, recording, SessionCursors{}));
            saveMs = qMin(saveMs, timer.nsecsElapsed() / 1.0e6);

            // The next sample makes its own copy of the shared data.
            SampleBatch next;
            next.t = 8000.0 + attempt;
            next.samples << TagSample{};
            next.samples.last().tagId = 1;
            timer.restart();
            recording.append(next);
            appendMs = qMin(appendMs, timer.nsecsElapsed() / 1.0e6);

            timer.restart();
            QVERIFY(saved.wait(60000));
            qInfo("save() on the GUI thread: %.2f ms; next append: %.2f ms; background write: %lld ms",
                  saveMs, appendMs, static_cast<long long>(timer.elapsed()));
        }
        QVERIFY2(saveMs < 50.0, qPrintable(QString::number(saveMs)));
        QVERIFY2(appendMs < 50.0, qPrintable(QString::number(appendMs)));
    }

    // Last: portable settings stay on for the rest of the process.
    void defaultFolder()
    {
        QStandardPaths::setTestModeEnabled(true);
        const QString normal = RecoveryStore::defaultFolder();
        QCOMPARE(QDir(normal), QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)
                                    + QStringLiteral("/recovery")));

        QTemporaryDir tmp;
        QFile marker(tmp.filePath(QString::fromLatin1(kPortableMarker)));
        QVERIFY(marker.open(QIODevice::WriteOnly));
        marker.close();
        QVERIFY(enablePortableSettings(tmp.path()));
        QCOMPARE(QDir(RecoveryStore::defaultFolder()), QDir(tmp.filePath(QStringLiteral("settings/recovery"))));
    }
};

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("ModbusControlTests"));
    QCoreApplication::setApplicationName(QStringLiteral("tst_recoverystore"));
    const QStringList args = app.arguments();
    if (args.size() == 3 && args.at(1) == QLatin1String(kHoldArgument))
        return holdRecoveryFile(args.at(2));
    TstRecoveryStore test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_recoverystore.moc"
