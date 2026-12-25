#include "Frame.h"

#include <QtTest>

using namespace mb;

class TstFrame : public QObject
{
    Q_OBJECT
private slots:
    void hex()
    {
        QCOMPARE(hexText(QByteArray::fromHex("0001000000060103006300ff")),
                 QStringLiteral("00 01 00 00 00 06 01 03 00 63 00 FF"));
        QCOMPARE(hexText({}), QString());
    }
};

QTEST_APPLESS_MAIN(TstFrame)
#include "tst_frame.moc"
