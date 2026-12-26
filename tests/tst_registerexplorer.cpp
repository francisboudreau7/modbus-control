#include "RegisterExplorer.h"
#include "TagCodec.h"

#include <QAbstractItemModel>
#include <QClipboard>
#include <QComboBox>
#include <QElapsedTimer>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSignalSpy>
#include <QSpinBox>
#include <QTableView>
#include <QtTest>

#include <cmath>
#include <memory>

using namespace mb;

namespace {

using State = ScanCell::State;

ScanCell value(quint16 v)
{
    return {State::Value, v, 0};
}
ScanCell pairOnly(quint16 v)
{
    return {State::PairOnly, v, 0};
}
ScanCell refused(int code)
{
    return {State::Refused, 0, code};
}
ScanCell noReply()
{
    return {State::NoReply, 0, 0};
}
ScanCell notTried()
{
    return {State::NotTried, 0, 0};
}

ScanResult makeResult(const QList<ScanCell> &cells, quint16 start = 100, Area area = Area::HoldingRegister)
{
    ScanResult result;
    result.area = area;
    result.start = start;
    result.cells = cells;
    result.requests = 3;
    result.complete = true;
    return result;
}

double contrast(const QColor &a, const QColor &b)
{
    const auto luminance = [](const QColor &c) {
        const auto channel = [](double v) {
            return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
        };
        return 0.2126 * channel(c.redF()) + 0.7152 * channel(c.greenF()) + 0.0722 * channel(c.blueF());
    };
    const double x = luminance(a), y = luminance(b);
    return (std::max(x, y) + 0.05) / (std::min(x, y) + 0.05);
}

/// A window with its children at hand.
struct Window {
    RegisterExplorer window;
    QComboBox *area = window.findChild<QComboBox *>(QStringLiteral("areaCombo"));
    QLineEdit *start = window.findChild<QLineEdit *>(QStringLiteral("startEdit"));
    QSpinBox *count = window.findChild<QSpinBox *>(QStringLiteral("countSpin"));
    QSpinBox *budget = window.findChild<QSpinBox *>(QStringLiteral("budgetSpin"));
    QPushButton *read = window.findChild<QPushButton *>(QStringLiteral("readButton"));
    QPushButton *stop = window.findChild<QPushButton *>(QStringLiteral("stopButton"));
    QProgressBar *progress = window.findChild<QProgressBar *>(QStringLiteral("progressBar"));
    QTableView *table = window.findChild<QTableView *>(QStringLiteral("resultTable"));
    QComboBox *wideType = window.findChild<QComboBox *>(QStringLiteral("wideTypeCombo"));
    QComboBox *wideOrder = window.findChild<QComboBox *>(QStringLiteral("wideOrderCombo"));
    QLabel *summary = window.findChild<QLabel *>(QStringLiteral("summaryLabel"));
    QPushButton *createTag = window.findChild<QPushButton *>(QStringLiteral("createTagButton"));
    QPushButton *copy = window.findChild<QPushButton *>(QStringLiteral("copyButton"));
    QSignalSpy scans{&window, &RegisterExplorer::scanRequested};
    QSignalSpy cancels{&window, &RegisterExplorer::cancelRequested};
    QSignalSpy tags{&window, &RegisterExplorer::createTagRequested};

    Window() { window.setConnected(true); }

    /// Clicks Read and answers with `result`.
    void show(const ScanResult &result)
    {
        area->setCurrentIndex(area->findData(int(result.area)));
        read->click();
        window.onScanFinished(result);
    }
    QString cell(int row, int column) const { return table->model()->index(row, column).data().toString(); }
    QStringList row(int r) const
    {
        QStringList cells;
        for (int c = 0; c < table->model()->columnCount(); ++c)
            cells << cell(r, c);
        return cells;
    }
    void select(const QList<int> &rows)
    {
        table->selectionModel()->clearSelection();
        for (const int r : rows) {
            table->selectionModel()->select(table->model()->index(r, 0),
                                            QItemSelectionModel::Select | QItemSelectionModel::Rows);
        }
    }
    Tag created()
    {
        createTag->click();
        return tags.isEmpty() ? Tag() : tags.takeLast().at(0).value<Tag>();
    }
};

} // namespace

class TstRegisterExplorer : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase()
    {
        qRegisterMetaType<mb::Area>();
        qRegisterMetaType<mb::Tag>();
        qRegisterMetaType<mb::ScanBudget>();
    }

    void startState()
    {
        Window w;
        QVERIFY(!w.window.isModal());
        QCOMPARE(w.area->count(), 4);
        QCOMPARE(w.area->itemText(0), areaLabel(Area::HoldingRegister));
        QCOMPARE(w.area->itemText(1), areaLabel(Area::InputRegister));
        QCOMPARE(w.area->itemText(2), areaLabel(Area::Coil));
        QCOMPARE(w.area->itemText(3), areaLabel(Area::DiscreteInput));
        QCOMPARE(w.start->text(), QStringLiteral("0"));
        QCOMPARE(w.count->value(), 100);
        QCOMPARE(w.count->minimum(), 1);
        QCOMPARE(w.count->maximum(), 2000);
        QCOMPARE(w.budget->value(), 500);
        QCOMPARE(w.budget->minimum(), 1);
        QCOMPARE(w.budget->maximum(), 10000);
        w.area->setCurrentIndex(2);
        QCOMPARE(w.count->maximum(), 8000);
        QVERIFY(!w.wideType->isEnabled());
        w.count->setValue(8000);
        w.area->setCurrentIndex(0);
        QCOMPARE(w.count->value(), 2000);
        QVERIFY(w.wideType->isEnabled());
    }

    void buttonsAndSignalsInEveryState()
    {
        Window w;
        w.window.setConnected(false);
        QVERIFY(!w.read->isEnabled());
        QVERIFY(!w.stop->isEnabled());
        QVERIFY(!w.createTag->isEnabled());
        QVERIFY(!w.copy->isEnabled());
        QVERIFY(w.progress->isHidden());

        w.window.setConnected(true);
        QVERIFY(w.read->isEnabled());

        // Not running: results and progress are ignored.
        w.window.onScanProgress(1, 2);
        w.window.onScanFinished(makeResult({value(1)}));
        QCOMPARE(w.table->model()->rowCount(), 0);
        QVERIFY(w.summary->text().isEmpty());

        w.area->setCurrentIndex(1);
        w.start->setText(QStringLiteral("10"));
        w.count->setValue(4);
        w.budget->setValue(10000);
        w.read->click();
        QCOMPARE(w.scans.size(), 1);
        QVERIFY(w.scans.first().at(0).value<Area>() == Area::InputRegister);
        QCOMPARE(w.scans.first().at(1).value<quint16>(), quint16(10));
        QCOMPARE(w.scans.first().at(2).toInt(), 4);
        const auto budget = w.scans.first().at(3).value<ScanBudget>();
        QCOMPARE(budget.maxRequests, 10000);
        QCOMPARE(budget.maxTimeouts, ScanBudget{}.maxTimeouts);
        QVERIFY(!w.read->isEnabled());
        QVERIFY(w.stop->isEnabled());
        QVERIFY(!w.progress->isHidden());
        w.window.onScanProgress(3, 4);
        QCOMPARE(w.progress->value(), 3);
        QCOMPARE(w.progress->maximum(), 4);
        // Only one scan: a connection change does not enable Read again.
        w.window.setConnected(false);
        w.window.setConnected(true);
        QVERIFY(!w.read->isEnabled());

        w.stop->click();
        QCOMPARE(w.cancels.size(), 1);
        ScanResult partial = makeResult({value(1), value(2), notTried(), notTried()}, 10, Area::InputRegister);
        partial.complete = false;
        partial.cancelled = true;
        w.window.onScanFinished(partial);
        QVERIFY(w.read->isEnabled());
        QVERIFY(!w.stop->isEnabled());
        QVERIFY(w.progress->isHidden());
        QCOMPARE(w.table->model()->rowCount(), 4);

        // Changing the inputs keeps the result.
        w.start->setText(QStringLiteral("500"));
        w.count->setValue(7);
        w.area->setCurrentIndex(2);
        QCOMPARE(w.table->model()->rowCount(), 4);
        QCOMPARE(w.cell(0, 0), QStringLiteral("IR 10"));

        // Losing the connection leaves what is shown.
        w.window.setConnected(false);
        QCOMPARE(w.table->model()->rowCount(), 4);
        QVERIFY(!w.read->isEnabled());
    }

    void closingCancelsARunningScan()
    {
        Window w;
        w.window.show();
        w.window.reject();
        QCOMPARE(w.cancels.size(), 0);
        w.window.show();
        w.read->click();
        w.window.close();
        QCOMPARE(w.cancels.size(), 1);
        ScanResult result = makeResult({value(5)}, 0);
        w.window.onScanFinished(result);
        w.window.show();
        QCOMPARE(w.table->model()->rowCount(), 1);
    }

    void groupRefusalIsExplained()
    {
        Window w;
        ScanCell cell;
        cell.exceptionCode = 2;
        w.show(makeResult({cell}));
        QCOMPARE(w.cell(0, 1),
                 QStringLiteral("not tried alone (its group was refused: 02 illegal data address)"));
    }

    void columnsAndTextsForStates()
    {
        Window w;
        w.show(makeResult({value(65535), pairOnly(0x1234), refused(2), refused(6), refused(0), refused(42),
                           noReply(), notTried()}));
        const QAbstractItemModel *model = w.table->model();
        QStringList headers;
        for (int c = 0; c < model->columnCount(); ++c)
            headers << model->headerData(c, Qt::Horizontal).toString();
        QCOMPARE(headers, (QStringList{"Address", "Unsigned", "Signed", "Hex", "Binary", "32-bit"}));
        QCOMPARE(w.row(0).mid(0, 5),
                 (QStringList{"HR 100", "65535", "-1", "0xFFFF", "1111 1111 1111 1111"}));
        QCOMPARE(w.row(1).mid(0, 5),
                 (QStringList{"HR 101", "4660", "4660", "0x1234", "0001 0010 0011 0100"}));
        QCOMPARE(w.row(2), (QStringList{"HR 102", "refused (02 illegal data address)", "", "", "", ""}));
        QCOMPARE(w.cell(3, 1), QStringLiteral("refused (06 slave device or server is busy)"));
        QCOMPARE(w.cell(4, 1), QStringLiteral("refused"));
        QCOMPARE(w.cell(5, 1), QStringLiteral("refused (42 unknown exception code)"));
        QCOMPARE(w.cell(6, 1), QStringLiteral("no reply"));
        QCOMPARE(w.cell(7, 1), QStringLiteral("not tried"));
        QCOMPARE(model->index(1, 2).data(Qt::ToolTipRole).toString(),
                 QStringLiteral("Readable only together with its neighbour, as a 32-bit value"));
        QVERIFY(model->index(0, 1).data(Qt::ToolTipRole).toString().isEmpty());

        // One colour per state.
        QSet<QRgb> colors;
        for (const int r : {0, 1, 2, 6, 7})
            colors.insert(model->index(r, 1).data(Qt::BackgroundRole).value<QColor>().rgb());
        QCOMPARE(colors.size(), 5);
    }

    void bitAreas()
    {
        Window w;
        w.show(makeResult({value(1), value(0), refused(2)}, 5, Area::Coil));
        QCOMPARE(w.table->model()->columnCount(), 2);
        QCOMPARE(w.table->model()->headerData(1, Qt::Horizontal).toString(), QStringLiteral("State"));
        QCOMPARE(w.row(0), (QStringList{"CO 5", "ON"}));
        QCOMPARE(w.row(1), (QStringList{"CO 6", "OFF"}));
        QCOMPARE(w.row(2), (QStringList{"CO 7", "refused (02 illegal data address)"}));
        QVERIFY(!w.wideType->isEnabled());
        QVERIFY(!w.wideOrder->isEnabled());
        w.show(makeResult({value(1)}, 0, Area::DiscreteInput));
        QCOMPARE(w.row(0), (QStringList{"DI 0", "ON"}));
    }

    void wideColumn()
    {
        Window w;
        const quint16 r0 = 0xC251, r1 = 0x3334;
        w.show(makeResult({value(r0), pairOnly(r1), refused(2), value(1), noReply(), value(2), notTried(),
                           value(3)}));
        for (int t = 0; t < w.wideType->count(); ++t) {
            w.wideType->setCurrentIndex(t);
            for (int o = 0; o < w.wideOrder->count(); ++o) {
                w.wideOrder->setCurrentIndex(o);
                Tag tag;
                tag.type = ValueType(w.wideType->currentData().toInt());
                tag.byteOrder = ByteOrder(w.wideOrder->currentData().toInt());
                const double v = decodeValue(tag, combineRegisters(tag, r0, r1));
                const QString expected = tag.type == ValueType::Float32 ? QString::number(v, 'g', 7)
                                                                        : QString::number(qint64(v));
                QCOMPARE(w.cell(0, 5), expected);
                for (const int row : {1, 2, 3, 4, 5, 6, 7})
                    QVERIFY2(w.cell(row, 5).isEmpty(), qPrintable(QString::number(row)));
            }
        }
        QCOMPARE(w.wideType->count(), 3);
        QCOMPARE(w.wideOrder->count(), 4);
        w.wideType->setCurrentIndex(1);
        w.wideOrder->setCurrentIndex(0);
        QCOMPARE(w.cell(0, 5), QString::number(qint32(0xC2513334u)));
        w.wideType->setCurrentIndex(2);
        QCOMPARE(w.cell(0, 5), QString::number(0xC2513334u));
    }

    void summaryCounts()
    {
        Window w;
        ScanResult result = makeResult({value(1), pairOnly(2), pairOnly(3), refused(2), refused(2)});
        result.requests = 14;
        result.learnedMaxCount = 64;
        w.show(result);
        QCOMPARE(w.summary->text(),
                 QStringLiteral("5 address(es): 3 readable (2 only as 32-bit pairs), 2 refused · "
                                "14 request(s) · at most 64 register(s) per request"));
        ScanResult bits = makeResult({value(1)}, 0, Area::Coil);
        bits.learnedMaxCount = 32;
        w.show(bits);
        QVERIFY(w.summary->text().endsWith(QStringLiteral("at most 32 bit(s) per request")));
    }

    void summaryEndReasons_data()
    {
        QTest::addColumn<int>("reason");
        QTest::addColumn<QString>("expected");
        QTest::newRow("stopped") << 0 << "Stopped before the end.";
        QTest::newRow("lost") << 1 << "The connection was lost before the end.";
        QTest::newRow("not connected") << 2 << "Not connected: the scan ended before the end.";
        QTest::newRow("error") << 3 << "The scan ended early: A scan is already running";
        QTest::newRow("timeouts") << 4 << "Ended early: too many requests got no reply.";
        QTest::newRow("requests") << 5 << "Request limit reached: raise it or use a shorter range.";
        QTest::newRow("other") << 6 << "The scan ended before the end.";
    }

    void summaryEndReasons()
    {
        QFETCH(int, reason);
        QFETCH(QString, expected);
        Window w;
        w.budget->setValue(50);
        ScanResult result = makeResult({value(1), notTried()});
        result.complete = false;
        switch (reason) {
        case 0: result.cancelled = true; break;
        case 1: result.error.error = ModbusError::ConnectionLost; break;
        case 2: result.error.error = ModbusError::NotConnected; break;
        case 3:
            result.error.error = ModbusError::InvalidArgument;
            result.error.message = QStringLiteral("A scan is already running");
            break;
        case 4:
            result.timeouts = 2;
            result.cells = {value(1), noReply(), notTried()};
            break;
        case 5: result.requests = 50; break;
        default: break;
        }
        w.show(result);
        const QStringList lines = w.summary->text().split(u'\n');
        QCOMPARE(lines.value(1), expected);
        QCOMPARE(w.summary->text().contains(QStringLiteral("try a shorter range")), reason == 4);
        QVERIFY(w.summary->text().contains(QStringLiteral("not tried")));
    }

    void summarySilentDevice()
    {
        Window w;
        ScanResult result = makeResult({noReply(), noReply(), value(1)});
        result.timeouts = 1;
        w.show(result); // complete, yet with chunks that got no reply
        QVERIFY(w.summary->text().contains(QStringLiteral("2 with no reply")));
        QVERIFY(w.summary->text().contains(QStringLiteral("1 timeout(s)")));
        QVERIFY(w.summary->text().contains(QStringLiteral("may still exist")));
        QVERIFY(!w.summary->text().contains(QStringLiteral("refused")));

        // No cells at all (a bad range): the reason alone.
        ScanResult bad;
        bad.error.error = ModbusError::InvalidArgument;
        bad.error.message = QStringLiteral("Invalid address range");
        w.show(bad);
        QCOMPARE(w.summary->text(), QStringLiteral("The scan ended early: Invalid address range"));
    }

    void zeroRuns()
    {
        Window w;
        QList<ScanCell> cells(7, value(0));
        cells << value(1);
        w.show(makeResult(cells, 40));
        QVERIFY(!w.summary->text().contains(QStringLiteral("read 0")));

        cells = QList<ScanCell>(8, value(0));
        cells << value(1);
        w.show(makeResult(cells, 40));
        QVERIFY2(w.summary->text().contains(QStringLiteral(
                     "HR 40-47 read 0: possibly not used (some devices answer 0 for missing registers).")),
                 qPrintable(w.summary->text()));

        // At the end, several, pair-only zeros included, broken by anything that is not a zero.
        cells = QList<ScanCell>(8, value(0));
        cells << refused(2) << QList<ScanCell>(4, value(0)) << QList<ScanCell>(5, pairOnly(0));
        w.show(makeResult(cells, 40));
        QVERIFY2(w.summary->text().contains(QStringLiteral("HR 40-47, HR 49-57 read 0")),
                 qPrintable(w.summary->text()));

        cells.clear();
        for (int i = 0; i < 7; ++i)
            cells << QList<ScanCell>(8, value(0)) << value(1);
        w.show(makeResult(cells, 0));
        QVERIFY2(w.summary->text().contains(QStringLiteral("HR 36-43, ... read 0")),
                 qPrintable(w.summary->text()));

        w.show(makeResult(QList<ScanCell>(20, value(0)), 0, Area::Coil));
        QVERIFY(!w.summary->text().contains(QStringLiteral("read 0")));
    }

    void rangeValidation_data()
    {
        QTest::addColumn<int>("base");
        QTest::addColumn<QString>("start");
        QTest::addColumn<int>("count");
        QTest::addColumn<bool>("valid");
        for (const int base : {0, 1}) {
            const auto add = [base](const char *name, qint64 address, int count, bool valid) {
                QTest::addRow("%s, base %d", name, base)
                    << base << QString::number(address + base) << count << valid;
            };
            add("first", 0, 1, true);
            add("below", -1, 1, false);
            add("last", 65535, 1, true);
            add("above", 65536, 1, false);
            add("fits", 65436, 100, true);
            add("past the end", 65437, 100, false);
            QTest::addRow("text, base %d", base) << base << "abc" << 1 << false;
            QTest::addRow("empty, base %d", base) << base << "" << 1 << false;
        }
    }

    void rangeValidation()
    {
        QFETCH(int, base);
        QFETCH(QString, start);
        QFETCH(int, count);
        QFETCH(bool, valid);
        Window w;
        w.window.setAddressBase(base);
        w.start->setText(start);
        w.count->setValue(count);
        QCOMPARE(w.read->isEnabled(), valid);
        QCOMPARE(w.window.findChild<QLabel *>(QStringLiteral("rangeLabel"))->isHidden(), valid);
    }

    void baseChangeKeepsProtocolAddresses()
    {
        Window w;
        w.start->setText(QStringLiteral("39"));
        QList<ScanCell> cells(8, value(0));
        w.show(makeResult(cells, 39));
        w.window.setAddressBase(1);
        QCOMPARE(w.start->text(), QStringLiteral("40"));
        QCOMPARE(w.cell(0, 0), QStringLiteral("HR 40"));
        QVERIFY(w.summary->text().contains(QStringLiteral("HR 40-47 read 0")));
        w.scans.clear();
        w.count->setValue(8);
        w.read->click();
        QCOMPARE(w.scans.first().at(1).value<quint16>(), quint16(39));
        w.window.onScanFinished(makeResult(cells, 39));
        w.window.setAddressBase(0);
        QCOMPARE(w.start->text(), QStringLiteral("39"));
        QCOMPARE(w.cell(0, 0), QStringLiteral("HR 39"));
    }

    void createTag()
    {
        Window w;
        //             100       101       102          103            104            105
        w.show(makeResult({value(1), value(2), refused(2), pairOnly(3), pairOnly(4), noReply()}));
        QVERIFY(!w.createTag->isEnabled());

        w.select({1});
        QVERIFY(w.createTag->isEnabled());
        Tag tag = w.created();
        Tag expected;
        expected.address = 101;
        QVERIFY(tag == expected);

        w.wideType->setCurrentIndex(1);
        w.wideOrder->setCurrentIndex(2);
        w.select({0, 1});
        tag = w.created();
        expected.address = 100;
        expected.type = ValueType::Int32;
        expected.byteOrder = ByteOrder::BADC;
        QVERIFY(tag == expected);

        w.select({3, 4});
        QVERIFY(w.createTag->isEnabled());
        QCOMPARE(w.created().address, quint16(103));

        for (const QList<int> &rows : {QList<int>{2}, QList<int>{3}, QList<int>{5}, QList<int>{1, 2},
                                       QList<int>{1, 3}, QList<int>{0, 1, 2}, QList<int>{}}) {
            w.select(rows);
            QVERIFY(!w.createTag->isEnabled());
        }

        w.select({1});
        w.window.setCreateTagAllowed(false, QStringLiteral("Locked"));
        QVERIFY(!w.createTag->isEnabled());
        QCOMPARE(w.createTag->toolTip(), QStringLiteral("Locked"));
        w.window.setCreateTagAllowed(true);
        QVERIFY(w.createTag->isEnabled());
        QVERIFY(w.createTag->toolTip() != QStringLiteral("Locked"));

        // A new result empties the selection.
        w.read->click();
        QVERIFY(!w.createTag->isEnabled());
        QVERIFY(!w.copy->isEnabled());
    }

    void createTagFromBits()
    {
        Window w;
        w.show(makeResult({value(0), value(1)}, 7, Area::DiscreteInput));
        w.select({1});
        const Tag tag = w.created();
        QVERIFY(tag.area == Area::DiscreteInput);
        QVERIFY(tag.type == ValueType::Bool);
        QCOMPARE(tag.address, quint16(8));
        w.select({0, 1});
        QVERIFY(!w.createTag->isEnabled());
    }

    void copyText()
    {
        Window w;
        w.show(makeResult({value(0x4248), value(0), refused(2)}));
        w.select({2, 0});
        QVERIFY(w.copy->isEnabled());
        w.copy->click();
        QCOMPARE(QGuiApplication::clipboard()->text(),
                 QStringLiteral("Address\tUnsigned\tSigned\tHex\tBinary\t32-bit\r\n"
                                "HR 100\t16968\t16968\t0x4248\t0100 0010 0100 1000\t50\r\n"
                                "HR 102\trefused (02 illegal data address)\t\t\t\t\r\n"));
        w.show(makeResult({value(1), value(0)}, 3, Area::Coil));
        w.table->selectAll();
        w.copy->click();
        QCOMPARE(QGuiApplication::clipboard()->text(),
                 QStringLiteral("Address\tState\r\nCO 3\tON\r\nCO 4\tOFF\r\n"));
    }

    void readableInLightAndDark_data()
    {
        QTest::addColumn<QColor>("base");
        QTest::addColumn<QColor>("text");
        QTest::newRow("light") << QColor(Qt::white) << QColor(Qt::black);
        QTest::newRow("dark") << QColor(45, 45, 45) << QColor(Qt::white);
    }

    void readableInLightAndDark()
    {
        QFETCH(QColor, base);
        QFETCH(QColor, text);
        Window w;
        QPalette palette = w.window.palette();
        palette.setColor(QPalette::Base, base);
        palette.setColor(QPalette::Text, text);
        w.window.setPalette(palette);
        w.show(makeResult({value(1), pairOnly(1), refused(2), noReply(), notTried()}));
        for (int r = 0; r < 5; ++r) {
            const QModelIndex index = w.table->model()->index(r, 1);
            const QColor background = index.data(Qt::BackgroundRole).value<QColor>();
            const QColor foreground = index.data(Qt::ForegroundRole).value<QColor>();
            QCOMPARE(foreground, text);
            QVERIFY2(contrast(background, foreground) >= 4.5,
                     qPrintable(QStringLiteral("row %1: %2").arg(r).arg(contrast(background, foreground))));
        }
    }

    void largeResults_data()
    {
        QTest::addColumn<int>("size");
        QTest::addColumn<int>("area");
        QTest::newRow("2000 registers") << 2000 << int(Area::HoldingRegister);
        QTest::newRow("8000 bits") << 8000 << int(Area::Coil);
    }

    void largeResults()
    {
        QFETCH(int, size);
        QFETCH(int, area);
        Window w;
        QList<ScanCell> cells;
        for (int i = 0; i < size; ++i)
            cells << (i % 3 == 0 ? refused(2) : value(quint16(i % 2)));
        w.window.show();
        QElapsedTimer timer;
        timer.start();
        w.show(makeResult(cells, 0, Area(area)));
        QVERIFY(!w.window.grab().isNull());
        w.table->selectAll();
        w.table->scrollToBottom();
        w.window.setAddressBase(1);
        w.copy->click();
        QVERIFY(!w.window.grab().isNull());
        QVERIFY2(timer.elapsed() < 5000, qPrintable(QString::number(timer.elapsed())));
        QCOMPARE(QGuiApplication::clipboard()->text().count(u'\n'), size + 1);
    }
};

QTEST_MAIN(TstRegisterExplorer)
#include "tst_registerexplorer.moc"
