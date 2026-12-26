#include "TracePanel.h"

#include "support/TestSettings.h"

#include <QComboBox>
#include <QElapsedTimer>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollBar>
#include <QSettings>
#include <QTableView>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextEdit>
#include <QTimer>
#include <QtTest>

#include <cmath>

using namespace mb;

namespace {

QByteArray bytes(const char *hex)
{
    return QByteArray::fromHex(hex);
}

/// A well-formed exchange: read holding registers 100-101.
FrameRecord readRecord(quint64 seq = 1)
{
    FrameRecord r;
    r.seq = seq;
    r.sentAt = QDateTime(QDate(2026, 3, 4), QTime(10, 20, 30, 40));
    r.origin = FrameOrigin::Poll;
    r.request = bytes("000100000006010300640002");
    r.reply = bytes("000100000007010304002A002B");
    r.replyMs = 12.34;
    return r;
}

/// Write single register 200 = 125.
FrameRecord writeRecord(quint64 seq = 2)
{
    FrameRecord r = readRecord(seq);
    r.origin = FrameOrigin::Write;
    r.request = bytes("000200000006010600C8007D");
    r.reply = r.request;
    return r;
}

/// A read of input register 5 that got no reply.
FrameRecord lostRecord(quint64 seq = 3)
{
    FrameRecord r = readRecord(seq);
    r.origin = FrameOrigin::Read;
    r.request = bytes("000300000006010400050001");
    r.reply.clear();
    r.replyMs = -1;
    r.result = {ModbusError::Timeout, 0, QStringLiteral("timed out")};
    return r;
}

/// A poll refused with exception 02.
FrameRecord refusedRecord(quint64 seq = 4)
{
    FrameRecord r = readRecord(seq);
    r.reply = bytes("000100000003018302");
    r.result = {ModbusError::Exception, 2, QStringLiteral("Illegal data address")};
    return r;
}

QList<FrameRecord> many(int count, quint64 firstSeq = 1)
{
    QList<FrameRecord> list;
    list.reserve(count);
    for (int i = 0; i < count; ++i)
        list.append(readRecord(firstSeq + i));
    return list;
}

Tag holdingTag(quint16 address, ValueType type = ValueType::Int16)
{
    Tag t;
    t.id = 1;
    t.area = Area::HoldingRegister;
    t.address = address;
    t.type = type;
    return t;
}

} // namespace

class TstTracePanel : public QObject
{
    Q_OBJECT

    struct Ui {
        TracePanel panel;
        QTableView *table = panel.findChild<QTableView *>(QStringLiteral("traceTable"));
        QComboBox *filter = panel.findChild<QComboBox *>(QStringLiteral("filterCombo"));
        QPushButton *pause = panel.findChild<QPushButton *>(QStringLiteral("pauseButton"));
        QPushButton *clear = panel.findChild<QPushButton *>(QStringLiteral("clearButton"));
        QPushButton *save = panel.findChild<QPushButton *>(QStringLiteral("saveButton"));
        QLabel *status = panel.findChild<QLabel *>(QStringLiteral("statusLabel"));
        QTextEdit *view = panel.findChild<QTextEdit *>(QStringLiteral("bytesView"));
        QTableWidget *fields = panel.findChild<QTableWidget *>(QStringLiteral("fieldTable"));

        void show()
        {
            panel.resize(1300, 320);
            panel.show();
            QVERIFY(QTest::qWaitForWindowExposed(&panel));
        }
        int rows() const { return table->model()->rowCount(); }
        QString cell(int row, int column) const
        {
            return table->model()->index(row, column).data().toString();
        }
        QScrollBar *bar() const { return table->verticalScrollBar(); }
        bool atBottom() const { return bar()->value() == bar()->maximum(); }
        /// Row of the field table whose name column is `name`, after the title row of the reply
        /// when `reply`.
        int fieldRow(const QString &name, bool reply) const
        {
            bool inReply = false;
            for (int row = 0; row < fields->rowCount(); ++row) {
                if (fields->columnSpan(row, 0) > 1) {
                    inReply = fields->item(row, 0)->text().startsWith(QStringLiteral("Reply"));
                    continue;
                }
                if (inReply == reply && fields->item(row, 1)->text() == name)
                    return row;
            }
            return -1;
        }
        QString highlighted() const
        {
            const auto marks = view->extraSelections();
            return marks.size() == 1 ? marks.first().cursor.selectedText() : QString();
        }
    };

private slots:
    void initTestCase() { QVERIFY(mbtest::usePrivateSettings(QStringLiteral("tst_tracepanel"))); }

    void showsColumnsAndFailures()
    {
        Ui ui;
        ui.panel.addFrames({readRecord(), lostRecord()});
        QCOMPARE(ui.rows(), 2);
        QCOMPARE(ui.cell(0, 0), QStringLiteral("10:20:30.040"));
        QCOMPARE(ui.cell(0, 1), toString(FrameOrigin::Poll));
        QCOMPARE(ui.cell(0, 2), frameSummary(readRecord(), 0));
        QCOMPARE(ui.cell(0, 3), QStringLiteral("00 01 00 00 00 06 01 03 00 64 00 02"));
        QCOMPARE(ui.cell(0, 4), QStringLiteral("00 01 00 00 00 07 01 03 04 00 2A 00 2B"));
        QCOMPARE(ui.cell(0, 5), QStringLiteral("12.3"));
        QCOMPARE(ui.cell(1, 4), QStringLiteral("-"));
        QCOMPARE(ui.cell(1, 5), QStringLiteral("-"));
        const auto *model = ui.table->model();
        QVERIFY(!model->index(0, 0).data(Qt::ForegroundRole).isValid());
        QCOMPARE(model->index(1, 2).data(Qt::ForegroundRole).value<QColor>(),
                 QColor(0xc6, 0x28, 0x28));
    }

    void statusCountsWhatTheFilterShows()
    {
        Ui ui;
        ui.panel.addFrames({readRecord(), writeRecord(), lostRecord()});
        QVERIFY(!ui.status->text().contains(QStringLiteral("shown")));
        ui.filter->setCurrentIndex(1);
        QVERIFY2(ui.status->text().endsWith(QStringLiteral(" · 1 shown")), qPrintable(ui.status->text()));
        ui.panel.addFrames({refusedRecord()});
        QVERIFY(ui.status->text().endsWith(QStringLiteral(" · 2 shown")));
        ui.filter->setCurrentIndex(4); // no tag is selected
        QVERIFY(ui.status->text().endsWith(QStringLiteral(" · 0 shown")));
        ui.panel.setSelectedTag(holdingTag(200));
        QVERIFY(ui.status->text().endsWith(QStringLiteral(" · 1 shown")));
    }

    void keepsTheLastRecords()
    {
        Ui ui;
        ui.panel.addFrames(many(TracePanel::kMaxRecords + 3));
        QCOMPARE(ui.panel.records().size(), TracePanel::kMaxRecords);
        QCOMPARE(ui.panel.records().first().seq, quint64(4));
        QCOMPARE(ui.rows(), TracePanel::kMaxRecords);
        QVERIFY(ui.status->text().contains(QStringLiteral("older ones dropped")));
        ui.panel.addFrames(many(10, 100000));
        QCOMPARE(ui.panel.records().size(), TracePanel::kMaxRecords);
        QCOMPARE(ui.panel.records().first().seq, quint64(14));
        QCOMPARE(ui.panel.records().last().seq, quint64(100009));
        ui.clear->click();
        QVERIFY(ui.panel.records().isEmpty());
        QCOMPARE(ui.rows(), 0);
        QVERIFY(!ui.status->text().contains(QStringLiteral("dropped")));
    }

    void filters()
    {
        Ui ui;
        ui.panel.addFrames({readRecord(), writeRecord(), lostRecord(), refusedRecord()});
        const auto shown = [&ui](int index) {
            ui.filter->setCurrentIndex(index);
            QStringList list;
            for (int row = 0; row < ui.rows(); ++row)
                list << ui.cell(row, 3).left(5);
            return list.join(u',');
        };
        QCOMPARE(ui.filter->count(), 5);
        QCOMPARE(shown(1), QStringLiteral("00 03,00 01"));
        QCOMPARE(ui.rows(), 2);
        QCOMPARE(shown(2), QStringLiteral("00 02"));
        QCOMPARE(shown(3), QStringLiteral("00 02,00 03"));
        QCOMPARE(shown(4), QString()); // no tag selected
        ui.panel.setSelectedTag(holdingTag(101));
        QCOMPARE(ui.rows(), 2); // the two reads of HR 100-101
        ui.panel.setSelectedTag(holdingTag(199, ValueType::Float32)); // HR 199-200
        QCOMPARE(ui.rows(), 1);
        ui.panel.setSelectedTag(std::nullopt);
        QCOMPARE(ui.rows(), 0);
        QCOMPARE(ui.panel.records().size(), 4); // filters only hide
        // New exchanges go through the filter too.
        ui.filter->setCurrentIndex(2);
        ui.panel.addFrames({readRecord(5), writeRecord(6)});
        QCOMPARE(ui.rows(), 2);
        ui.filter->setCurrentIndex(0);
        QCOMPARE(ui.rows(), 6);
    }

    void pauseCountsWithoutKeeping()
    {
        Ui ui;
        ui.panel.addFrames(many(3));
        QVERIFY(ui.status->text().startsWith(QStringLiteral("3 exchange")));
        ui.pause->click();
        ui.panel.addFrames(many(40, 10));
        ui.panel.addFrames(many(5, 50));
        QCOMPARE(ui.rows(), 3);
        QCOMPARE(ui.panel.records().size(), 3);
        QCOMPARE(ui.status->text(), QStringLiteral("Paused · 45 not shown"));
        ui.pause->click();
        QVERIFY(ui.status->text().startsWith(QStringLiteral("3 exchange")));
        ui.panel.addFrames(many(1, 60));
        QCOMPARE(ui.rows(), 4);
        ui.pause->click();
        QCOMPARE(ui.status->text(), QStringLiteral("Paused · 0 not shown"));
    }

    void followsOnlyAtTheBottom()
    {
        Ui ui;
        ui.show();
        ui.panel.addFrames(many(200));
        QVERIFY(ui.bar()->maximum() > 0);
        QTRY_VERIFY(ui.atBottom());
        ui.panel.addFrames(many(50, 201));
        QTRY_VERIFY(ui.atBottom());

        ui.bar()->setValue(20);
        ui.panel.addFrames(many(50, 251));
        QCoreApplication::processEvents();
        QCOMPARE(ui.bar()->value(), 20);

        ui.bar()->setValue(ui.bar()->maximum());
        ui.panel.addFrames(many(50, 301));
        QTRY_VERIFY(ui.atBottom());
    }

    void keepsThePlaceWhenOldRowsAreDropped()
    {
        Ui ui;
        ui.show();
        ui.panel.addFrames(many(TracePanel::kMaxRecords));
        ui.bar()->setValue(1000);
        const quint64 top = ui.panel.records().at(1000).seq;
        ui.panel.addFrames(many(50, 10000));
        QCoreApplication::processEvents();
        QCOMPARE(ui.bar()->value(), 950);
        QCOMPARE(ui.panel.records().at(950).seq, top);
    }

    void followsAfterBeingHidden()
    {
        Ui ui;
        ui.show();
        ui.panel.addFrames(many(100));
        ui.panel.hide();
        ui.panel.addFrames(many(200, 101));
        ui.panel.show();
        QTRY_VERIFY(ui.bar()->maximum() > 200);
        QTRY_VERIFY(ui.atBottom());
    }

    void selectionStaysAndIsClearedWhenDropped()
    {
        Ui ui;
        ui.show();
        ui.panel.addFrames({writeRecord()});
        ui.panel.addFrames(many(100, 10));
        ui.table->selectRow(0);
        const QString shown = ui.view->toPlainText();
        QVERIFY(shown.contains(QStringLiteral("00 02 00 00 00 06")));
        ui.fields->selectRow(ui.fieldRow(QStringLiteral("Address"), false));
        const QString marked = ui.highlighted();
        QCOMPARE(marked, QStringLiteral("00 C8"));

        ui.panel.addFrames(many(1000, 200));
        QCOMPARE(ui.table->selectionModel()->selectedRows().size(), 1);
        QCOMPARE(ui.table->selectionModel()->selectedRows().first().row(), 0);
        QCOMPARE(ui.view->toPlainText(), shown);
        QCOMPARE(ui.highlighted(), marked); // the details were not rebuilt

        // Hidden by the filter: details cleared; a visible one stays through a filter change.
        ui.filter->setCurrentIndex(2);
        QCOMPARE(ui.table->selectionModel()->selectedRows().size(), 1);
        QCOMPARE(ui.view->toPlainText(), shown);
        ui.filter->setCurrentIndex(0);
        QCOMPARE(ui.table->selectionModel()->selectedRows().size(), 1);
        ui.filter->setCurrentIndex(1);
        QVERIFY(ui.view->toPlainText().isEmpty());
        QCOMPARE(ui.fields->rowCount(), 0);
        ui.filter->setCurrentIndex(0);
        QVERIFY(ui.table->selectionModel()->selectedRows().isEmpty());

        ui.table->selectRow(0);
        QVERIFY(!ui.view->toPlainText().isEmpty());
        ui.panel.addFrames(many(TracePanel::kMaxRecords - ui.rows() + 1, 5000));
        QVERIFY(ui.table->selectionModel()->selectedRows().isEmpty());
        QVERIFY(ui.view->toPlainText().isEmpty());
        QCOMPARE(ui.fields->rowCount(), 0);
        QVERIFY(ui.highlighted().isEmpty());
    }

    void detailsOfRequestAndReply()
    {
        Ui ui;
        ui.panel.addFrames({readRecord()});
        ui.table->selectRow(0);
        QCOMPARE(ui.view->document()->blockCount(), 2);
        QCOMPARE(ui.view->document()->findBlockByNumber(0).text(),
                 QStringLiteral("Request  00 01 00 00 00 06 01 03 00 64 00 02"));
        QCOMPARE(ui.view->document()->findBlockByNumber(1).text(),
                 QStringLiteral("Reply    00 01 00 00 00 07 01 03 04 00 2A 00 2B"));

        const auto request = decodeFrame(readRecord().request, false, {}, 0);
        const auto reply = decodeFrame(readRecord().reply, true, readRecord().request, 0);
        QCOMPARE(ui.fields->rowCount(), int(request.size() + reply.size()) + 2);
        QCOMPARE(ui.fields->item(0, 0)->text(), QStringLiteral("Request"));
        QCOMPARE(ui.fields->item(int(request.size()) + 1, 0)->text(), QStringLiteral("Reply"));
        for (int i = 0; i < reply.size(); ++i) {
            const int row = int(request.size()) + 2 + i;
            QCOMPARE(ui.fields->item(row, 1)->text(), reply.at(i).name);
            QCOMPARE(ui.fields->item(row, 2)->text(), reply.at(i).value);
        }

        ui.fields->selectRow(ui.fieldRow(QStringLiteral("Function"), false));
        QCOMPARE(ui.highlighted(), QStringLiteral("03"));
        QCOMPARE(ui.view->extraSelections().first().cursor.blockNumber(), 0);
        ui.fields->selectRow(ui.fieldRow(QStringLiteral("HR 101"), true));
        QCOMPARE(ui.highlighted(), QStringLiteral("00 2B"));
        QCOMPARE(ui.view->extraSelections().first().cursor.blockNumber(), 1);
        ui.fields->clearSelection();
        QVERIFY(ui.view->extraSelections().isEmpty());
    }

    void detailsWithoutOrWithMalformedReply()
    {
        Ui ui;
        FrameRecord malformed = readRecord();
        malformed.reply = bytes("0001000000070103");
        malformed.result = {ModbusError::Other, 0, QStringLiteral("Malformed reply: too short")};
        ui.panel.addFrames({lostRecord(), malformed});

        ui.table->selectRow(0);
        QCOMPARE(ui.view->document()->findBlockByNumber(1).text(), QStringLiteral("Reply    no reply"));
        const int last = ui.fields->rowCount() - 1;
        QCOMPARE(ui.fields->item(last, 0)->text(), QStringLiteral("Reply: no reply"));

        ui.table->selectRow(1);
        QCOMPARE(ui.view->document()->findBlockByNumber(1).text(),
                 QStringLiteral("Reply    00 01 00 00 00 07 01 03"));
        ui.fields->selectRow(ui.fieldRow(QStringLiteral("Function"), true));
        QCOMPARE(ui.highlighted(), QStringLiteral("03"));

        // Garbage: every byte is still listed.
        FrameRecord garbage = readRecord();
        garbage.reply = bytes("FF");
        ui.panel.addFrames({garbage});
        ui.table->selectRow(2);
        ui.fields->selectRow(ui.fields->rowCount() - 1);
        QCOMPARE(ui.highlighted(), QStringLiteral("FF"));
    }

    void addressBaseChange()
    {
        Ui ui;
        ui.panel.addFrames({readRecord()});
        ui.table->selectRow(0);
        ui.fields->selectRow(ui.fieldRow(QStringLiteral("Address"), false));
        QCOMPARE(ui.cell(0, 2), frameSummary(readRecord(), 0));
        QSignalSpy changed(ui.table->model(), &QAbstractItemModel::dataChanged);
        ui.panel.setAddressBase(1);
        QCOMPARE(changed.count(), 1);
        QCOMPARE(ui.cell(0, 2), frameSummary(readRecord(), 1));
        QVERIFY(ui.fieldRow(QStringLiteral("HR 101"), true) >= 0);
        QVERIFY(ui.fieldRow(QStringLiteral("HR 102"), true) >= 0);
        QVERIFY(ui.fieldRow(QStringLiteral("HR 100"), true) < 0);
        QCOMPARE(ui.highlighted(), QStringLiteral("00 64"));
        QVERIFY(ui.panel.text().contains(frameSummary(readRecord(), 1)));
    }

    void exactText()
    {
        Ui ui;
        ui.panel.addFrames({writeRecord(), lostRecord()});
        const QString header =
            QStringLiteral("Modbus communication, %1\n\n").arg(QDate::currentDate().toString(Qt::ISODate));
        const QString write = QStringLiteral("10:20:30.040  %1  %2\n"
                                             "  > 00 02 00 00 00 06 01 06 00 C8 00 7D\n"
                                             "  < 00 02 00 00 00 06 01 06 00 C8 00 7D\n")
                                  .arg(toString(FrameOrigin::Write), frameSummary(writeRecord(), 0));
        const QString lost = QStringLiteral("10:20:30.040  %1  %2\n"
                                            "  > 00 03 00 00 00 06 01 04 00 05 00 01\n"
                                            "  < -\n")
                                 .arg(toString(FrameOrigin::Read), frameSummary(lostRecord(), 0));
        QCOMPARE(ui.panel.text(), header + write + lost);
        ui.filter->setCurrentIndex(1);
        QCOMPARE(ui.panel.text(), header + lost);
    }

    void saveWritesTheShownRows()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Ui ui;
        ui.panel.addFrames({writeRecord(), refusedRecord()});
        const QString path = dir.filePath(QStringLiteral("trace.txt"));

        ui.panel.m_askFileName = [] { return QString(); }; // cancelled
        ui.save->click();
        QVERIFY(QDir(dir.path()).isEmpty());

        ui.panel.m_askFileName = [path] { return path; };
        ui.filter->setCurrentIndex(1);
        ui.save->click();
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly | QIODevice::Text));
        const QByteArray content = file.readAll();
        QCOMPARE(QString::fromUtf8(content), ui.panel.text());
        QVERIFY(content.contains("\xC2\xB7")); // the middle dot of the summary, as UTF-8
        QCOMPARE(QSettings().value(QStringLiteral("export/traceDir")).toString(),
                 QFileInfo(path).absolutePath());

        // A file that cannot be written gives a message box.
        QString message;
        QTimer::singleShot(0, this, [&message] {
            if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                message = box->text();
                box->accept();
            }
        });
        ui.panel.m_askFileName = [&dir] { return dir.filePath(QStringLiteral("no/such/trace.txt")); };
        ui.save->click();
        QVERIFY(message.startsWith(QStringLiteral("Could not write")));
    }

    void fastWithAFullBuffer()
    {
        Ui ui;
        ui.show();
        const QList<FrameRecord> mixed{readRecord(), writeRecord(), lostRecord(), refusedRecord()};
        QList<FrameRecord> batch;
        for (int i = 0; i < 50; ++i)
            batch.append(mixed.at(i % mixed.size()));
        ui.panel.setSelectedTag(holdingTag(100));

        QElapsedTimer timer;
        timer.start();
        for (int i = 0; i < 120; ++i) { // past the limit: rows are dropped too
            ui.panel.addFrames(batch);
            QCoreApplication::processEvents();
        }
        const qint64 adding = timer.restart();
        ui.table->selectRow(ui.rows() - 1);
        for (int index : {1, 2, 3, 4, 0}) {
            ui.filter->setCurrentIndex(index);
            QCoreApplication::processEvents();
        }
        const qint64 filtering = timer.restart();
        for (int i = 0; i < 40; ++i) {
            ui.filter->setCurrentIndex(1);
            ui.panel.addFrames(batch);
        }
        qInfo() << "adding" << adding << "ms, filters" << filtering << "ms, filtered batches"
                << timer.elapsed() << "ms";
        QCOMPARE(ui.panel.records().size(), TracePanel::kMaxRecords);
        QVERIFY(adding < 20000);
        QVERIFY(filtering < 5000);
    }

    void readableInLightAndDark_data()
    {
        QTest::addColumn<QColor>("base");
        QTest::addColumn<QColor>("text");
        QTest::newRow("light") << QColor(Qt::white) << QColor(Qt::black);
        QTest::newRow("dark") << QColor(30, 30, 30) << QColor(240, 240, 240);
    }

    void readableInLightAndDark()
    {
        QFETCH(QColor, base);
        QFETCH(QColor, text);
        const auto luminance = [](const QColor &c) {
            const auto channel = [](double v) {
                return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
            };
            return 0.2126 * channel(c.redF()) + 0.7152 * channel(c.greenF())
                   + 0.0722 * channel(c.blueF());
        };
        const auto contrast = [&luminance](const QColor &a, const QColor &b) {
            const double x = luminance(a), y = luminance(b);
            return (std::max(x, y) + 0.05) / (std::min(x, y) + 0.05);
        };

        Ui ui;
        ui.panel.addFrames({readRecord(), lostRecord()});
        ui.table->selectRow(0);
        QPalette palette = ui.panel.palette();
        palette.setColor(QPalette::Base, base);
        palette.setColor(QPalette::Text, text);
        ui.panel.setPalette(palette); // after selecting: the colours are made again
        const auto failed = ui.table->model()->index(1, 2).data(Qt::ForegroundRole).value<QColor>();
        QVERIFY2(contrast(failed, base) > 4.5, qPrintable(failed.name()));
        int checked = 0;
        for (int row = 0; row < ui.fields->rowCount(); ++row) {
            if (ui.fields->columnSpan(row, 0) > 1)
                continue;
            const QTableWidgetItem *item = ui.fields->item(row, 0);
            const QColor background = item->background().color();
            QVERIFY2(contrast(background, text) > 4.5, qPrintable(background.name()));
            QVERIFY(background != base);
            QCOMPARE(item->foreground().color(), text);
            ++checked;
        }
        QVERIFY(checked > 10);
    }
};

QTEST_MAIN(TstTracePanel)
#include "tst_tracepanel.moc"
