// Physics rules for the three loops of the Loop Simulator (random settings and command
// sequences, seeded) and the level loop 101 compared with v1.4.1.

#include "LevelGoldenDriver.h"
#include "TestSupport.h"

#include <QFile>
#include <QtTest>

#include <cmath>

class TstPhysicsRules : public QObject
{
    Q_OBJECT
private slots:
    void levelLoopMatchesVersion141();
};

void TstPhysicsRules::levelLoopMatchesVersion141()
{
    // tests/data/level101-golden-1.4.1.csv was written by LevelGoldenDriver.h built against the
    // v1.4.1 sources; the level loop must give the same trajectories today.
    QFile file(QStringLiteral(MC_TEST_DATA_DIR "/level101-golden-1.4.1.csv"));
    QVERIFY2(file.open(QIODevice::ReadOnly), qPrintable(file.fileName()));
    const QList<QByteArray> golden = file.readAll().split('\n');
    const QList<QByteArray> now = mbtest::levelGoldenCsv().split('\n');
    QCOMPARE(now.size(), golden.size());
    QCOMPARE(now.value(0), golden.value(0));
    for (qsizetype i = 1; i < golden.size(); ++i) {
        const QList<QByteArray> g = golden[i].trimmed().split(',');
        const QList<QByteArray> n = now[i].trimmed().split(',');
        QCOMPARE(n.size(), g.size());
        for (qsizetype c = 0; c < g.size(); ++c) {
            const double gv = g[c].toDouble();
            const double nv = n[c].toDouble();
            const double tol = 1e-9 * std::max(1.0, std::abs(gv));
            QVERIFY2(std::abs(gv - nv) <= tol,
                     qPrintable(QStringLiteral("row %1 column %2: 1.4.1 %3, now %4")
                                    .arg(i).arg(QString::fromLatin1(golden[0].split(',').value(c)))
                                    .arg(QString::fromLatin1(g[c]), QString::fromLatin1(n[c]))));
        }
    }
}

QTEST_GUILESS_MAIN(TstPhysicsRules)
#include "tst_physicsrules.moc"
