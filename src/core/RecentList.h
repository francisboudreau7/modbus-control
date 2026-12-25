#pragma once

#include <QList>
#include <QString>
#include <QStringList>

class QSettings;

namespace mb {

/// Recently used files and hosts (v1.4.3), kept in QSettings (so a portable copy keeps them in
/// its own folder). Every function reads or writes `settings` at once; nothing is cached.

inline constexpr int kMaxRecentFiles = 8;
inline constexpr int kMaxRecentHosts = 10;

/// Projects (.mbproj) and sessions (.mbsession), newest first, as absolute paths with '/'.
/// Key "recent/files" (string list). Empty entries and duplicates in the stored list are skipped,
/// and at most kMaxRecentFiles are returned. Files that no longer exist are still returned.
QStringList recentFiles(const QSettings &settings);
/// Puts `path` (made absolute and clean) first, removes an older entry of the same file
/// (case-insensitive) and drops the oldest entries over the limit. An empty path does nothing.
void addRecentFile(QSettings &settings, const QString &path);
void removeRecentFile(QSettings &settings, const QString &path);
void clearRecentFiles(QSettings &settings);

/// A server the app connected to.
struct RecentHost {
    QString host;
    quint16 port = 502;
    int unitId = 1;

    friend bool operator==(const RecentHost &, const RecentHost &) = default;
};

/// Newest first. Key "recent/hosts": string list of "host|port|unit". Malformed entries (not
/// three parts, empty host, port outside 1..65535, unit outside 0..247) and duplicates are skipped.
QList<RecentHost> recentHosts(const QSettings &settings);
/// Same rules as addRecentFile (the same host, port and unit is one entry; hosts compare
/// case-insensitively). This computer (isLocalHost()) is not remembered: does nothing.
void addRecentHost(QSettings &settings, const RecentHost &host);
void clearRecentHosts(QSettings &settings);
/// "localhost" (any case) or any 127.x.x.x address.
bool isLocalHost(const QString &host);

} // namespace mb
