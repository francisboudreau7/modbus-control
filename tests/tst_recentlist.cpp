#include "RecentList.h"

#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

using namespace mb;

class TstRecentList : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase();
    void init();
    void filesNewestFirst();
    void filesLimitAndMoveToFront();
    void filesSameNameDifferentCase();
    void filesRelativePath();
    void filesEmptyPathIgnored();
    void filesMalformedStoredSkipped();
    void filesRemoveAndClear();
    void hostsNewestFirst();
    void hostsLimitAndDuplicates();
    void hostsMalformedSkipped();
    void hostsLocalNotStored();
    void hostsRemoveDuplicateCase();
    void hostsClear();
    void localHosts();

private:
    QTemporaryDir m_dir;
    QString m_file;
    std::unique_ptr<QSettings> m_settings;
};

void TstRecentList::initTestCase()
{
    QVERIFY(m_dir.isValid());
}

void TstRecentList::init()
{
    // One INI file per test: QSettings caches the contents of a file for the whole process.
    m_file = m_dir.filePath(QStringLiteral("%1.ini").arg(QLatin1StringView(QTest::currentTestFunction())));
    QFile::remove(m_file);
    m_settings = std::make_unique<QSettings>(m_file, QSettings::IniFormat);
}

void TstRecentList::filesNewestFirst()
{
    addRecentFile(*m_settings, QStringLiteral("C:/data/a.mbproj"));
    addRecentFile(*m_settings, QStringLiteral("C:/data/b.mbproj"));
    addRecentFile(*m_settings, QStringLiteral("C:/data/c.mbsession"));
    const QStringList files = recentFiles(*m_settings);
    QCOMPARE(files.size(), 3);
    QCOMPARE(files.at(0), QStringLiteral("C:/data/c.mbsession"));
    QCOMPARE(files.at(1), QStringLiteral("C:/data/b.mbproj"));
    QCOMPARE(files.at(2), QStringLiteral("C:/data/a.mbproj"));
}

void TstRecentList::filesLimitAndMoveToFront()
{
    for (int i = 0; i < 10; ++i)
        addRecentFile(*m_settings, QStringLiteral("C:/data/f%1.mbproj").arg(i));
    QStringList files = recentFiles(*m_settings);
    QCOMPARE(files.size(), kMaxRecentFiles);
    QCOMPARE(files.first(), QStringLiteral("C:/data/f9.mbproj"));
    QCOMPARE(files.last(), QStringLiteral("C:/data/f2.mbproj"));

    // Opening an old entry again moves it to the top without growing the list.
    addRecentFile(*m_settings, QStringLiteral("C:/data/f4.mbproj"));
    files = recentFiles(*m_settings);
    QCOMPARE(files.size(), kMaxRecentFiles);
    QCOMPARE(files.first(), QStringLiteral("C:/data/f4.mbproj"));
    QCOMPARE(files.at(1), QStringLiteral("C:/data/f9.mbproj"));
}

void TstRecentList::filesSameNameDifferentCase()
{
    addRecentFile(*m_settings, QStringLiteral("C:/data/Plant.mbproj"));
    addRecentFile(*m_settings, QStringLiteral("C:/data/other.mbproj"));
    addRecentFile(*m_settings, QStringLiteral("C:/DATA/plant.MBPROJ"));
    const QStringList files = recentFiles(*m_settings);
    QCOMPARE(files.size(), 2);
    QCOMPARE(files.first(), QStringLiteral("C:/DATA/plant.MBPROJ"));
    QCOMPARE(files.last(), QStringLiteral("C:/data/other.mbproj"));
}

void TstRecentList::filesRelativePath()
{
    addRecentFile(*m_settings, QStringLiteral("relative/x.mbproj"));
    const QStringList files = recentFiles(*m_settings);
    QCOMPARE(files.size(), 1);
    QVERIFY(QFileInfo(files.first()).isAbsolute());
    QVERIFY(files.first().endsWith(QStringLiteral("/relative/x.mbproj")));
    QVERIFY(!files.first().contains(QLatin1Char('\\')));
}

void TstRecentList::filesEmptyPathIgnored()
{
    addRecentFile(*m_settings, QString());
    QVERIFY(recentFiles(*m_settings).isEmpty());
}

void TstRecentList::filesMalformedStoredSkipped()
{
    m_settings->setValue(QStringLiteral("recent/files"),
                         QStringList{QString(), QStringLiteral("C:/data/a.mbproj"),
                                     QStringLiteral("C:/DATA/A.mbproj"),
                                     QStringLiteral("C:/data/b.mbproj")});
    m_settings->sync();
    const QStringList files = recentFiles(*m_settings);
    QCOMPARE(files, (QStringList{QStringLiteral("C:/data/a.mbproj"),
                                 QStringLiteral("C:/data/b.mbproj")}));
}

void TstRecentList::filesRemoveAndClear()
{
    addRecentFile(*m_settings, QStringLiteral("C:/data/a.mbproj"));
    addRecentFile(*m_settings, QStringLiteral("C:/data/b.mbproj"));
    removeRecentFile(*m_settings, QStringLiteral("C:/DATA/B.mbproj"));
    QCOMPARE(recentFiles(*m_settings), QStringList{QStringLiteral("C:/data/a.mbproj")});
    clearRecentFiles(*m_settings);
    QVERIFY(recentFiles(*m_settings).isEmpty());
}

void TstRecentList::hostsNewestFirst()
{
    addRecentHost(*m_settings, {QStringLiteral("192.168.1.50"), 502, 1});
    addRecentHost(*m_settings, {QStringLiteral("192.168.1.51"), 1502, 3});
    const QList<RecentHost> hosts = recentHosts(*m_settings);
    QCOMPARE(hosts.size(), 2);
    QCOMPARE(hosts.at(0).host, QStringLiteral("192.168.1.51"));
    QCOMPARE(hosts.at(0).port, quint16(1502));
    QCOMPARE(hosts.at(0).unitId, 3);
    QCOMPARE(hosts.at(1).host, QStringLiteral("192.168.1.50"));
}

void TstRecentList::hostsLimitAndDuplicates()
{
    for (int i = 0; i < 12; ++i)
        addRecentHost(*m_settings, {QStringLiteral("10.0.0.%1").arg(i), 502, 1});
    QList<RecentHost> hosts = recentHosts(*m_settings);
    QCOMPARE(hosts.size(), kMaxRecentHosts);
    QCOMPARE(hosts.first().host, QStringLiteral("10.0.0.11"));
    QCOMPARE(hosts.last().host, QStringLiteral("10.0.0.2"));

    // The same host, port and unit is one entry; a different unit is another one.
    addRecentHost(*m_settings, {QStringLiteral("10.0.0.5"), 502, 1});
    addRecentHost(*m_settings, {QStringLiteral("10.0.0.5"), 502, 2});
    hosts = recentHosts(*m_settings);
    QCOMPARE(hosts.size(), kMaxRecentHosts);
    QCOMPARE(hosts.at(0).unitId, 2);
    QCOMPARE(hosts.at(1).host, QStringLiteral("10.0.0.5"));
    QCOMPARE(hosts.at(1).unitId, 1);
}

void TstRecentList::hostsMalformedSkipped()
{
    m_settings->setValue(QStringLiteral("recent/hosts"),
                         QStringList{QStringLiteral("10.0.0.1|502"),
                                     QStringLiteral("|502|1"),
                                     QStringLiteral("10.0.0.2|0|1"),
                                     QStringLiteral("10.0.0.3|70000|1"),
                                     QStringLiteral("10.0.0.4|502|248"),
                                     QStringLiteral("10.0.0.5|abc|1"),
                                     QStringLiteral("10.0.0.6|502|1|x"),
                                     QStringLiteral("10.0.0.7|502|1"),
                                     QStringLiteral("10.0.0.7|502|1"),
                                     QStringLiteral("10.0.0.8|502|0")});
    m_settings->sync();
    const QList<RecentHost> hosts = recentHosts(*m_settings);
    QCOMPARE(hosts.size(), 2);
    QCOMPARE(hosts.at(0).host, QStringLiteral("10.0.0.7"));
    QCOMPARE(hosts.at(1).host, QStringLiteral("10.0.0.8"));
    QCOMPARE(hosts.at(1).unitId, 0);
}

void TstRecentList::hostsLocalNotStored()
{
    addRecentHost(*m_settings, {QStringLiteral("127.0.0.1"), 502, 1});
    addRecentHost(*m_settings, {QStringLiteral("127.20.3.4"), 502, 1});
    addRecentHost(*m_settings, {QStringLiteral("LocalHost"), 502, 1});
    QVERIFY(recentHosts(*m_settings).isEmpty());
    addRecentHost(*m_settings, {QStringLiteral("128.0.0.1"), 502, 1});
    QCOMPARE(recentHosts(*m_settings).size(), 1);
}

void TstRecentList::hostsRemoveDuplicateCase()
{
    addRecentHost(*m_settings, {QStringLiteral("PLC-Room"), 502, 1});
    addRecentHost(*m_settings, {QStringLiteral("plc-room"), 502, 1});
    const QList<RecentHost> hosts = recentHosts(*m_settings);
    QCOMPARE(hosts.size(), 1);
    QCOMPARE(hosts.first().host, QStringLiteral("plc-room"));
}

void TstRecentList::hostsClear()
{
    addRecentHost(*m_settings, {QStringLiteral("10.0.0.1"), 502, 1});
    clearRecentHosts(*m_settings);
    QVERIFY(recentHosts(*m_settings).isEmpty());
}

void TstRecentList::localHosts()
{
    QVERIFY(isLocalHost(QStringLiteral("localhost")));
    QVERIFY(isLocalHost(QStringLiteral("127.0.0.1")));
    QVERIFY(isLocalHost(QStringLiteral("127.255.0.9")));
    QVERIFY(!isLocalHost(QStringLiteral("192.168.1.50")));
    QVERIFY(!isLocalHost(QStringLiteral("127.example.com")));
    QVERIFY(!isLocalHost(QString()));
}

QTEST_GUILESS_MAIN(TstRecentList)
#include "tst_recentlist.moc"
