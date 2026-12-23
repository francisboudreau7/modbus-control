#include "RecentList.h"

#include <QSettings>

namespace mb {

QStringList recentFiles(const QSettings &) { return {}; }
void addRecentFile(QSettings &, const QString &) {}
void removeRecentFile(QSettings &, const QString &) {}
void clearRecentFiles(QSettings &) {}
QList<RecentHost> recentHosts(const QSettings &) { return {}; }
void addRecentHost(QSettings &, const RecentHost &) {}
void clearRecentHosts(QSettings &) {}
bool isLocalHost(const QString &) { return false; }

} // namespace mb
