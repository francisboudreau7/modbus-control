#include "RecentList.h"

#include <QtTest>

class TstRecentList : public QObject
{
    Q_OBJECT
private slots:
    void compiles() {}
};

QTEST_GUILESS_MAIN(TstRecentList)
#include "tst_recentlist.moc"
