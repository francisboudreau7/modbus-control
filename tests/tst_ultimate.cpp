#include <QtTest>

// v1.4.1 placeholder (contract stage); the implementing task replaces it with real tests.
class TstUltimate : public QObject
{
    Q_OBJECT
private slots:
    void placeholder() { QVERIFY(true); }
};

QTEST_MAIN(TstUltimate)
#include "tst_ultimate.moc"
