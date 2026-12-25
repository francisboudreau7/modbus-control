#include "ConnectionBar.h"

#include <QComboBox>
#include <QCoreApplication>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalSpy>
#include <QWheelEvent>
#include <QtTest>

using namespace mb;

namespace {

RecentHost recent(const QString &host, quint16 port, int unit)
{
    return RecentHost{host, port, unit};
}

ConnectionSettings current(const QString &host, quint16 port, int unit)
{
    ConnectionSettings s;
    s.host = host;
    s.port = port;
    s.unitId = unit;
    s.timeoutMs = 1000;
    s.pollPeriodMs = 200;
    return s;
}

} // namespace

class TstConnectionBar : public QObject
{
    Q_OBJECT
private slots:
    void listContents();
    void choosingFillsFields();
    void choosingSameValuesEmitsNothing();
    void clearListKeepsFields();
    void emptyListHasNoClearRow();
    void typingNewHostStillWorks();
    void disabledWhileConnected();
    void wheelAndArrowKeysIgnored();

private:
    QComboBox *combo(ConnectionBar &bar) const { return bar.findChild<QComboBox *>(QStringLiteral("hostCombo")); }
};


void TstConnectionBar::listContents()
{
    ConnectionBar bar;
    QComboBox *box = combo(bar);
    QVERIFY(box);
    QCOMPARE(bar.findChild<QLineEdit *>(), box->lineEdit());

    bar.setRecentHosts({recent(QStringLiteral("192.168.1.50"), 502, 1),
                        recent(QStringLiteral("192.168.1.51"), 1502, 3)});
    QCOMPARE(box->count(), 4); // two servers, a separator, "Clear list"
    QCOMPARE(box->itemText(0), QStringLiteral("192.168.1.50:502 unit 1"));
    QCOMPARE(box->itemText(1), QStringLiteral("192.168.1.51:1502 unit 3"));
    QVERIFY(box->itemText(2).isEmpty()); // separator
    QCOMPARE(box->itemText(3), QStringLiteral("Clear list"));
    QCOMPARE(box->currentIndex(), -1);
}

void TstConnectionBar::choosingFillsFields()
{
    ConnectionBar bar;
    bar.setSettings(current(QStringLiteral("10.0.0.1"), 502, 1));
    bar.setRecentHosts({recent(QStringLiteral("192.168.1.51"), 1502, 3)});
    QComboBox *box = combo(bar);
    QSignalSpy edited(&bar, &ConnectionBar::settingsEdited);

    box->setCurrentIndex(0);
    emit box->activated(0);

    const ConnectionSettings s = bar.settings();
    QCOMPARE(s.host, QStringLiteral("192.168.1.51"));
    QCOMPARE(s.port, quint16(1502));
    QCOMPARE(s.unitId, 3);
    QCOMPARE(box->lineEdit()->text(), QStringLiteral("192.168.1.51")); // host alone
    QCOMPARE(box->currentIndex(), -1);
    QCOMPARE(edited.count(), 1);
}

void TstConnectionBar::choosingSameValuesEmitsNothing()
{
    ConnectionBar bar;
    bar.setSettings(current(QStringLiteral("192.168.1.50"), 502, 1));
    bar.setRecentHosts({recent(QStringLiteral("192.168.1.50"), 502, 1)});
    QSignalSpy edited(&bar, &ConnectionBar::settingsEdited);
    QSignalSpy cleared(&bar, &ConnectionBar::recentHostsCleared);

    combo(bar)->setCurrentIndex(0);
    emit combo(bar)->activated(0);

    QCOMPARE(edited.count(), 0);
    QCOMPARE(cleared.count(), 0);
    QCOMPARE(bar.settings().host, QStringLiteral("192.168.1.50"));
}

void TstConnectionBar::clearListKeepsFields()
{
    ConnectionBar bar;
    bar.setSettings(current(QStringLiteral("10.0.0.7"), 1502, 2));
    bar.setRecentHosts({recent(QStringLiteral("192.168.1.50"), 502, 1)});
    QComboBox *box = combo(bar);
    QSignalSpy edited(&bar, &ConnectionBar::settingsEdited);
    QSignalSpy cleared(&bar, &ConnectionBar::recentHostsCleared);

    box->setCurrentIndex(2); // "Clear list"
    emit box->activated(2);

    QCOMPARE(cleared.count(), 1);
    QCOMPARE(edited.count(), 0);
    QCOMPARE(box->lineEdit()->text(), QStringLiteral("10.0.0.7"));
    const ConnectionSettings s = bar.settings();
    QCOMPARE(s.host, QStringLiteral("10.0.0.7"));
    QCOMPARE(s.port, quint16(1502));
    QCOMPARE(s.unitId, 2);

    // The owner empties the list: the field keeps its text, no rows remain.
    bar.setRecentHosts({});
    QCOMPARE(box->count(), 0);
    QCOMPARE(box->lineEdit()->text(), QStringLiteral("10.0.0.7"));
}

void TstConnectionBar::emptyListHasNoClearRow()
{
    ConnectionBar bar;
    bar.setRecentHosts({});
    QCOMPARE(combo(bar)->count(), 0);
}

void TstConnectionBar::typingNewHostStillWorks()
{
    ConnectionBar bar;
    bar.setSettings(current(QStringLiteral("127.0.0.1"), 502, 1));
    bar.setRecentHosts({recent(QStringLiteral("192.168.1.50"), 502, 1)});
    QLineEdit *edit = combo(bar)->lineEdit();
    QSignalSpy connectSpy(&bar, &ConnectionBar::connectRequested);
    QSignalSpy edited(&bar, &ConnectionBar::settingsEdited);

    edit->clear();
    QTest::keyClicks(edit, QStringLiteral("10.0.0.9"));
    QCOMPARE(edit->text(), QStringLiteral("10.0.0.9"));
    QVERIFY(bar.hasValidInput());
    QVERIFY(edited.count() > 0);

    QTest::keyClick(edit, Qt::Key_Return);
    QCOMPARE(connectSpy.count(), 1);
    const ConnectionSettings sent = connectSpy.first().first().value<ConnectionSettings>();
    QCOMPARE(sent.host, QStringLiteral("10.0.0.9"));

    QPushButton *button = bar.findChild<QPushButton *>();
    QVERIFY(button);
    QVERIFY(button->isEnabled());
    button->click();
    QCOMPARE(connectSpy.count(), 2);
}

void TstConnectionBar::disabledWhileConnected()
{
    ConnectionBar bar;
    bar.setRecentHosts({recent(QStringLiteral("192.168.1.50"), 502, 1)});
    bar.setState(ConnectionState::Connected, QString());
    QVERIFY(!combo(bar)->isEnabled());
    bar.setState(ConnectionState::Disconnected, QString());
    QVERIFY(combo(bar)->isEnabled());
}

void TstConnectionBar::wheelAndArrowKeysIgnored()
{
    ConnectionBar bar;
    bar.setSettings(current(QStringLiteral("10.0.0.9"), 502, 1));
    bar.setRecentHosts({recent(QStringLiteral("192.168.1.50"), 502, 1),
                        recent(QStringLiteral("192.168.1.51"), 502, 1)});
    QComboBox *box = combo(bar);
    QLineEdit *edit = box->lineEdit();
    QSignalSpy edited(&bar, &ConnectionBar::settingsEdited);

    QWheelEvent wheel(QPointF(5, 5), QPointF(5, 5), QPoint(0, 0), QPoint(0, -120),
                      Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QCoreApplication::sendEvent(box, &wheel);
    QCoreApplication::sendEvent(edit, &wheel);
    QTest::keyClick(box, Qt::Key_Down);
    QTest::keyClick(edit, Qt::Key_Up);

    QCOMPARE(edit->text(), QStringLiteral("10.0.0.9"));
    QCOMPARE(bar.settings().host, QStringLiteral("10.0.0.9"));
    QCOMPARE(edited.count(), 0);
}

QTEST_MAIN(TstConnectionBar)
#include "tst_connectionbar.moc"
