#pragma once

#include "ProjectIO.h"
#include "Recorder.h"
#include "SessionIO.h"

#include <QDateTime>
#include <QList>
#include <QObject>
#include <QString>

#include <memory>

namespace mb {

/// Crash recovery of an unsaved recording (v1.4.3). Each running copy of Modbus Control owns at
/// most one recovery file in `folder`: "<uuid>.mbsession" (a normal session, SessionIO.h) guarded
/// by "<uuid>.lock" (QLockFile, held from the first save until the file is removed). The operating
/// system releases a lock when its process ends, so a file whose lock can be taken belongs to a
/// copy that did not close normally.
///
/// GUI-thread object; only the compression and the file write run on a worker thread.
class RecoveryStore : public QObject
{
    Q_OBJECT
public:
    /// One recovery file left by a copy that is no longer running.
    struct Abandoned {
        QString path;       ///< the .mbsession file
        QDateTime savedAt;  ///< last modification time
    };

    explicit RecoveryStore(const QString &folder, QObject *parent = nullptr);
    /// Waits for a running save. Leaves the recovery file in place (call discard() on a normal close).
    ~RecoveryStore() override;

    /// Portable copy: portableSettingsDir()/recovery. Otherwise
    /// QStandardPaths::AppLocalDataLocation/recovery.
    static QString defaultFolder();

    QString folder() const;

    /// Files in the folder whose lock is free, newest first. Never lists this object's own file or
    /// a file of a running copy. Deletes left-over .lock files that have no .mbsession. A missing
    /// folder gives an empty list and is not created.
    QList<Abandoned> findAbandoned() const;
    /// Deletes an abandoned file and its lock file. False when another copy took it meanwhile.
    bool removeAbandoned(const QString &path);
    /// Renames an abandoned file that can't be read to "<uuid>.damaged", which is never offered or
    /// deleted, and returns its new path. Empty when another copy took it or the rename failed.
    QString setAside(const QString &path);
    /// Takes over an abandoned file as this object's own (its lock is taken, this object's earlier
    /// file is discarded), so that later saves replace it and discard() deletes it. False when
    /// another copy took it meanwhile.
    bool adopt(const QString &path);

    /// Writes a snapshot in the background (the arguments are copied; Qt containers make that
    /// cheap). Creates the folder and takes the lock on first use. Returns false and does nothing
    /// while an earlier save is running. Ends with saved() or failed(), queued to this thread.
    bool save(const Project &project, const Recorder &recording, const SessionCursors &cursors);
    bool isSaving() const;
    /// True when this object's recovery file exists on disk.
    bool hasFile() const;

public slots:
    /// Waits for a running save, then deletes this object's file and releases its lock. The next
    /// save() starts a new file. A save dropped this way emits nothing.
    void discard();

signals:
    void saved();
    void failed(const QString &error);

private:
    struct Private;
    std::unique_ptr<Private> d;
};

} // namespace mb
