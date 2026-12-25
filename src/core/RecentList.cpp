#include "RecentList.h"

#include <QDir>
#include <QFileInfo>
#include <QSettings>

#include <algorithm>
#include <utility>

namespace mb {

namespace {

const char kFilesKey[] = "recent/files";
const char kHostsKey[] = "recent/hosts";

// Same file on Windows: the comparison ignores the case, like the file system does.
bool sameFile(const QString &a, const QString &b)
{
    return a.compare(b, Qt::CaseInsensitive) == 0;
}

// The stored form of a file: absolute, clean, with '/' separators.
QString normalizedPath(const QString &path)
{
    return QDir::cleanPath(QFileInfo(path).absoluteFilePath());
}

// Parses "host|port|unit"; false for anything malformed.
bool parseHost(const QString &text, RecentHost &out)
{
    const QStringList parts = text.split(QLatin1Char('|'));
    if (parts.size() != 3)
        return false;
    const QString host = parts.at(0).trimmed();
    bool portOk = false;
    bool unitOk = false;
    const int port = parts.at(1).toInt(&portOk);
    const int unit = parts.at(2).toInt(&unitOk);
    if (host.isEmpty() || !portOk || !unitOk)
        return false;
    if (port < 1 || port > 65535 || unit < 0 || unit > 247)
        return false;
    out.host = host;
    out.port = static_cast<quint16>(port);
    out.unitId = unit;
    return true;
}

QString hostText(const RecentHost &host)
{
    return QStringLiteral("%1|%2|%3").arg(host.host).arg(host.port).arg(host.unitId);
}

// The same host, port and unit (the host name ignores the case).
bool sameHost(const RecentHost &a, const RecentHost &b)
{
    return a.port == b.port && a.unitId == b.unitId && sameFile(a.host, b.host);
}

} // namespace

QStringList recentFiles(const QSettings &settings)
{
    QStringList result;
    const QStringList stored = settings.value(QLatin1StringView(kFilesKey)).toStringList();
    for (const QString &entry : stored) {
        if (entry.isEmpty())
            continue;
        bool duplicate = false;
        for (const QString &seen : std::as_const(result)) {
            if (sameFile(seen, entry)) {
                duplicate = true;
                break;
            }
        }
        if (!duplicate)
            result.append(entry);
        if (result.size() == kMaxRecentFiles)
            break;
    }
    return result;
}

void addRecentFile(QSettings &settings, const QString &path)
{
    if (path.isEmpty())
        return;
    const QString newest = normalizedPath(path);
    QStringList files = recentFiles(settings);
    files.removeIf([&newest](const QString &entry) { return sameFile(entry, newest); });
    files.prepend(newest);
    while (files.size() > kMaxRecentFiles)
        files.removeLast();
    settings.setValue(QLatin1StringView(kFilesKey), files);
}

void removeRecentFile(QSettings &settings, const QString &path)
{
    const QString target = normalizedPath(path);
    QStringList files = recentFiles(settings);
    files.removeIf([&target](const QString &entry) { return sameFile(entry, target); });
    settings.setValue(QLatin1StringView(kFilesKey), files);
}

void clearRecentFiles(QSettings &settings)
{
    settings.remove(QLatin1StringView(kFilesKey));
}

QList<RecentHost> recentHosts(const QSettings &settings)
{
    QList<RecentHost> result;
    const QStringList stored = settings.value(QLatin1StringView(kHostsKey)).toStringList();
    for (const QString &entry : stored) {
        RecentHost host;
        if (!parseHost(entry, host))
            continue;
        if (std::any_of(result.cbegin(), result.cend(),
                        [&host](const RecentHost &seen) { return sameHost(seen, host); }))
            continue;
        result.append(host);
        if (result.size() == kMaxRecentHosts)
            break;
    }
    return result;
}

void addRecentHost(QSettings &settings, const RecentHost &host)
{
    const QString name = host.host.trimmed();
    // Nothing that would not parse back: an empty or "|" host, a bad port or unit.
    if (name.isEmpty() || name.contains(QLatin1Char('|')) || host.port == 0 || host.unitId < 0
        || host.unitId > 247 || isLocalHost(name))
        return;

    RecentHost entry = host;
    entry.host = name;
    QList<RecentHost> hosts = recentHosts(settings);
    hosts.removeIf([&entry](const RecentHost &seen) { return sameHost(seen, entry); });
    hosts.prepend(entry);
    while (hosts.size() > kMaxRecentHosts)
        hosts.removeLast();

    QStringList stored;
    stored.reserve(hosts.size());
    for (const RecentHost &seen : std::as_const(hosts))
        stored.append(hostText(seen));
    settings.setValue(QLatin1StringView(kHostsKey), stored);
}

void clearRecentHosts(QSettings &settings)
{
    settings.remove(QLatin1StringView(kHostsKey));
}

bool isLocalHost(const QString &host)
{
    const QString name = host.trimmed();
    if (name.compare(QLatin1StringView("localhost"), Qt::CaseInsensitive) == 0)
        return true;
    // A dotted quad whose first octet is 127 (the loopback network 127.0.0.0/8).
    const QStringList octets = name.split(QLatin1Char('.'));
    if (octets.size() != 4 || octets.at(0) != QLatin1StringView("127"))
        return false;
    return std::all_of(octets.cbegin(), octets.cend(), [](const QString &octet) {
        bool ok = false;
        const int value = octet.toInt(&ok);
        return ok && value >= 0 && value <= 255 && octet == QString::number(value);
    });
}

} // namespace mb
