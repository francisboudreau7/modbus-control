#include "RecoveryStore.h"

#include "PortableSettings.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QSaveFile>
#include <QStandardPaths>
#include <QThread>
#include <QUuid>

#include <algorithm>

namespace mb {

namespace {

constexpr auto kSuffix = ".mbsession";
constexpr auto kLockSuffix = ".lock";

/// A lock that only a dead owner releases: a slow or suspended copy must keep its file.
std::unique_ptr<QLockFile> makeLock(const QString &path)
{
    auto lock = std::make_unique<QLockFile>(path);
    lock->setStaleLockTime(0);
    return lock;
}

/// Takes the lock of a dead owner too. QLockFile alone never does when the file names another
/// computer (a portable copy moved to another PC) or a process id that is in use again. Windows
/// refuses to delete the lock file while its owner runs, on this computer or over the network.
bool tryTake(QLockFile &lock)
{
    if (lock.tryLock(0))
        return true;
    return lock.error() == QLockFile::LockFailedError && lock.removeStaleLockFile() && lock.tryLock(0);
}

QString lockPathFor(const QString &sessionPath)
{
    const QFileInfo info(sessionPath);
    return info.dir().filePath(info.completeBaseName() + QLatin1String(kLockSuffix));
}

/// Temporary files of a QSaveFile whose process died while writing.
void removeTemporaries(const QDir &dir, const QString &baseName)
{
    const QStringList temps = dir.entryList({baseName + QLatin1String(kSuffix) + QStringLiteral(".*")},
                                            QDir::Files);
    for (const QString &temp : temps)
        QFile::remove(dir.filePath(temp));
}

} // namespace

struct RecoveryStore::Private {
    QString folder;
    QString name;                    ///< base name of this object's file; empty without a lock
    std::unique_ptr<QLockFile> lock; ///< held while `name` is set
    std::unique_ptr<QThread> thread; ///< the running (or last) write
    quint64 generation = 0;          ///< results of an older generation are dropped
    bool saving = false;

    QString filePath() const
    {
        return name.isEmpty() ? QString() : QDir(folder).filePath(name + QLatin1String(kSuffix));
    }
    void waitForThread()
    {
        if (thread) {
            thread->wait();
            thread.reset();
        }
    }
    bool isOwn(const QString &path) const
    {
        return !name.isEmpty() && QFileInfo(path) == QFileInfo(filePath());
    }
    /// True for a session file directly in the recovery folder.
    bool isInFolder(const QString &path) const
    {
        const QFileInfo info(path);
        return info.fileName().endsWith(QLatin1String(kSuffix), Qt::CaseInsensitive)
               && info.dir() == QDir(folder);
    }
};

RecoveryStore::RecoveryStore(const QString &folder, QObject *parent)
    : QObject(parent), d(std::make_unique<Private>())
{
    d->folder = folder;
}

RecoveryStore::~RecoveryStore()
{
    d->waitForThread();
    // The lock object releases the lock; the recovery file stays.
}

QString RecoveryStore::defaultFolder()
{
    QString base = portableSettingsDir();
    if (base.isEmpty())
        base = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    return QDir(base).filePath(QStringLiteral("recovery"));
}

QString RecoveryStore::folder() const
{
    return d->folder;
}

QList<RecoveryStore::Abandoned> RecoveryStore::findAbandoned() const
{
    QList<Abandoned> found;
    const QDir dir(d->folder);
    if (d->folder.isEmpty() || !dir.exists())
        return found;

    // Lock files without a session file (a copy that died before its first write finished).
    const QStringList locks = dir.entryList({QStringLiteral("*") + QLatin1String(kLockSuffix)}, QDir::Files);
    for (const QString &lockName : locks) {
        const QString base = QFileInfo(lockName).completeBaseName();
        if (base == d->name || dir.exists(base + QLatin1String(kSuffix)))
            continue;
        const auto lock = makeLock(dir.filePath(lockName));
        if (tryTake(*lock)) {
            removeTemporaries(dir, base);
            lock->unlock(); // deletes the lock file
        }
    }

    const QStringList sessions = dir.entryList({QStringLiteral("*") + QLatin1String(kSuffix)}, QDir::Files);
    for (const QString &sessionName : sessions) {
        const QString path = dir.filePath(sessionName);
        const QString base = QFileInfo(sessionName).completeBaseName();
        if (base == d->name)
            continue;
        const auto lock = makeLock(lockPathFor(path));
        if (!tryTake(*lock))
            continue; // a running copy
        removeTemporaries(dir, base);
        if (QFileInfo::exists(path))
            found.append({path, QFileInfo(path).lastModified()});
    }
    std::stable_sort(found.begin(), found.end(),
                     [](const Abandoned &a, const Abandoned &b) { return a.savedAt > b.savedAt; });
    return found;
}

bool RecoveryStore::removeAbandoned(const QString &path)
{
    if (!d->isInFolder(path) || d->isOwn(path))
        return false;
    const auto lock = makeLock(lockPathFor(path));
    if (!tryTake(*lock))
        return false;
    return QFile::remove(path); // false when already gone
}

QString RecoveryStore::setAside(const QString &path)
{
    if (!d->isInFolder(path) || d->isOwn(path))
        return {};
    const auto lock = makeLock(lockPathFor(path));
    if (!tryTake(*lock))
        return {};
    const QFileInfo info(path);
    const QString kept = info.dir().filePath(info.completeBaseName() + QStringLiteral(".damaged"));
    return QFile::rename(path, kept) ? kept : QString();
}

bool RecoveryStore::adopt(const QString &path)
{
    if (d->isOwn(path))
        return true;
    if (!d->isInFolder(path))
        return false;
    auto lock = makeLock(lockPathFor(path));
    if (!tryTake(*lock) || !QFileInfo::exists(path))
        return false;
    discard();
    d->lock = std::move(lock);
    d->name = QFileInfo(path).completeBaseName();
    return true;
}

bool RecoveryStore::save(const Project &project, const Recorder &recording, const SessionCursors &cursors)
{
    if (d->saving)
        return false;
    d->waitForThread(); // the previous one has delivered its result; let it end
    d->saving = true;
    const quint64 generation = d->generation;

    const auto finish = [this, generation](const QString &error) {
        if (generation != d->generation)
            return; // discarded meanwhile
        d->saving = false;
        if (error.isEmpty())
            emit saved();
        else
            emit failed(error);
    };
    const auto failLater = [this, finish](const QString &error) {
        QMetaObject::invokeMethod(this, [finish, error] { finish(error); }, Qt::QueuedConnection);
    };

    if (!d->lock) {
        if (d->folder.isEmpty() || !QDir().mkpath(d->folder)) {
            failLater(tr("Could not create the folder \"%1\"").arg(QDir::toNativeSeparators(d->folder)));
            return true;
        }
        const QString name = QUuid::createUuid().toString(QUuid::WithoutBraces);
        auto lock = makeLock(QDir(d->folder).filePath(name + QLatin1String(kLockSuffix)));
        if (!lock->tryLock(0)) {
            failLater(tr("Could not write in the folder \"%1\"").arg(QDir::toNativeSeparators(d->folder)));
            return true;
        }
        d->name = name;
        d->lock = std::move(lock);
    }

    // The captures are copies: Qt containers share their data until the GUI thread changes it.
    d->thread.reset(QThread::create(
        [this, finish, path = d->filePath(), project, recording, cursors] {
            QString error;
            if (!saveSession(path, project, recording, cursors, &error) && error.isEmpty())
                error = tr("Unknown error");
            // `this` outlives the thread (the destructor waits).
            QMetaObject::invokeMethod(this, [finish, error] { finish(error); }, Qt::QueuedConnection);
        }));
    d->thread->start(QThread::LowPriority);
    return true;
}

bool RecoveryStore::isSaving() const
{
    return d->saving;
}

bool RecoveryStore::hasFile() const
{
    return !d->name.isEmpty() && QFileInfo::exists(d->filePath());
}

void RecoveryStore::discard()
{
    d->waitForThread();
    ++d->generation;
    d->saving = false;
    if (!d->lock)
        return;
    // The file first: a free lock next to an existing file would offer it to another copy.
    QFile::remove(d->filePath());
    d->lock->unlock();
    d->lock.reset();
    d->name.clear();
}

} // namespace mb
