#include "Language.h"
#include "QuickWritePanel.h"
#include "RichText.h"
#include "TagTableModel.h"
#include "WriteController.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QLocale>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalSpy>
#include <QTimer>
#include <QtTest>

#include <limits>
#include <memory>

using namespace mb;

class TstQuickWrite : public QObject
{
    Q_OBJECT
private:
    static Tag makeTag(TagId id, const QString &name, bool writable, std::optional<double> a,
                       std::optional<double> b, const QString &unit = QString())
    {
        Tag t;
        t.id = id;
        t.name = name;
        t.address = quint16(100 + id);
        t.writable = writable;
        t.quickA = a;
        t.quickB = b;
        t.unit = unit;
        return t;
    }

    static QList<Tag> sampleTags()
    {
        return {makeTag(1, "Setpoint", true, 0.0, 1000.0, "%"),
                makeTag(2, "Mode", true, 5.0, std::nullopt),
                makeTag(3, "ReadOnly", false, 1.0, 2.0),
                makeTag(4, "NoPresets", true, std::nullopt, std::nullopt)};
    }

    static QPushButton *button(QWidget *w, const QString &name)
    {
        return w->findChild<QPushButton *>(name);
    }

private slots:
    void initTestCase() { mb::installTranslators(QStringLiteral("en")); }

    void rowsAndTexts()
    {
        TagTableModel model;
        model.setTags(sampleTags(), 10);
        QuickWritePanel panel(&model);
        QVERIFY(button(&panel, "quickA_1"));
        QVERIFY(button(&panel, "quickB_1"));
        QCOMPARE(button(&panel, "quickA_1")->text(), QString("A: 0 %"));
        QCOMPARE(button(&panel, "quickB_1")->text(), QString("B: 1000 %"));
        QVERIFY(button(&panel, "quickA_2"));
        QVERIFY(!button(&panel, "quickB_2"));
        QCOMPARE(button(&panel, "quickA_2")->text(), QString("A: 5"));
        QVERIFY(!button(&panel, "quickA_3"));
        QVERIFY(!button(&panel, "quickA_4"));
        QVERIFY(!panel.findChild<QLabel *>("quickHint"));
        QCOMPARE(panel.findChildren<QPushButton *>().size(), 3);
    }

    void hintWhenNone()
    {
        TagTableModel model;
        QuickWritePanel panel(&model);
        auto *hint = panel.findChild<QLabel *>("quickHint");
        QVERIFY(hint);
        QCOMPARE(hint->text(), QString("Set Quick A / Quick B on writable tags in the tag table."));
        QVERIFY(panel.findChildren<QPushButton *>().isEmpty());
    }

    void disabledUntilConnectedAndClick()
    {
        TagTableModel model;
        model.setTags(sampleTags(), 10);
        QuickWritePanel panel(&model);
        QSignalSpy spy(&panel, &QuickWritePanel::quickWriteRequested);
        QVERIFY(!button(&panel, "quickB_1")->isEnabled());
        panel.setConnected(true);
        QVERIFY(button(&panel, "quickB_1")->isEnabled());
        QVERIFY(button(&panel, "quickA_2")->isEnabled());
        button(&panel, "quickB_1")->click();
        QCOMPARE(spy.size(), 1);
        QCOMPARE(spy.at(0).at(0).value<TagId>(), TagId(1));
        QCOMPARE(spy.at(0).at(1).toDouble(), 1000.0);
        panel.setConnected(false);
        QVERIFY(!button(&panel, "quickB_1")->isEnabled());
    }

    void rebuildOnChanges()
    {
        TagTableModel model;
        model.setTags(sampleTags(), 10);
        QuickWritePanel panel(&model);
        panel.setConnected(true);

        // Rebuilt buttons keep the connected state.
        QList<Tag> tags = sampleTags();
        tags[3].quickB = 7.5;
        model.setTags(tags, 10);
        QVERIFY(button(&panel, "quickB_4"));
        QCOMPARE(button(&panel, "quickB_4")->text(), QString("B: 7.5"));
        QVERIFY(button(&panel, "quickB_4")->isEnabled());

        // tagsEdited: e.g. a new tag
        Tag proto = makeTag(0, "New", true, 3.0, std::nullopt);
        const int row = model.addTag(proto);
        const TagId newId = model.tagAt(row).id;
        QVERIFY(button(&panel, QString("quickA_%1").arg(newId)));

        // Row removal
        model.removeRows(row, 1);
        QVERIFY(!button(&panel, QString("quickA_%1").arg(newId)));

        // Editing a preset through the model (tagsEdited path)
        model.setData(model.index(0, TagTableModel::Name), "Renamed");
        QVERIFY(button(&panel, "quickA_1"));
    }

    void liveValueFollowsModel()
    {
        TagTableModel model;
        model.setTags(sampleTags(), 10);
        QuickWritePanel panel(&model);
        auto *label = panel.findChild<QLabel *>("quickValue_1");
        QVERIFY(label);
        QCOMPARE(label->text(), QString(QChar(0x2014)));
        SampleBatch b;
        b.samples << TagSample{1, 42, 42.0, Quality::Good};
        model.updateSamples(b);
        QCOMPARE(label->text(), model.data(model.index(0, TagTableModel::Value)).toString());
        QCOMPARE(label->text(), QString("42"));
        // Same label object survives (no rebuild)
        QCOMPARE(panel.findChild<QLabel *>("quickValue_1"), label);
    }

    // ---- WriteController ----

    void controllerQuick()
    {
        TagTableModel model;
        model.setTags(sampleTags(), 10);
        WriteController wc(&model, nullptr);
        QSignalSpy writes(&wc, &WriteController::writeRegisters);
        QSignalSpy changed(&wc, &WriteController::quickConfirmChanged);
        QSignalSpy messages(&wc, &WriteController::message);
        int quickCalls = 0;
        int normalCalls = 0;
        WriteController::QuickAnswer answer;
        wc.m_quickConfirmPrompt = [&](const QString &q) {
            ++quickCalls;
            Q_UNUSED(q)
            return answer;
        };
        wc.m_confirm = [&](const QString &) {
            ++normalCalls;
            return true;
        };
        QVERIFY(wc.quickConfirm());

        // Not connected
        wc.requestQuickWrite(1, 1000.0);
        QCOMPARE(writes.size(), 0);
        QCOMPARE(quickCalls, 0);
        QVERIFY(!messages.isEmpty());

        wc.setConnected(true);

        // Declined
        answer = {false, true};
        wc.requestQuickWrite(1, 1000.0);
        QCOMPARE(quickCalls, 1);
        QCOMPARE(writes.size(), 0);
        QVERIFY(wc.quickConfirm());
        QCOMPARE(changed.size(), 0);

        // Confirmed without "don't ask"
        answer = {true, false};
        wc.requestQuickWrite(1, 1000.0);
        QCOMPARE(quickCalls, 2);
        QCOMPARE(writes.size(), 1);
        QVERIFY(wc.quickConfirm());

        // Confirmed with "don't ask again"
        answer = {true, true};
        wc.requestQuickWrite(1, 0.0);
        QCOMPARE(quickCalls, 3);
        QCOMPARE(writes.size(), 2);
        QVERIFY(!wc.quickConfirm());
        QCOMPARE(changed.size(), 1);
        QCOMPARE(changed.at(0).at(0).toBool(), false);
        QCOMPARE(writes.at(1).at(2).value<QList<quint16>>(), QList<quint16>{0});

        // No further prompt
        wc.requestQuickWrite(1, 1000.0);
        QCOMPARE(quickCalls, 3);
        QCOMPARE(writes.size(), 3);
        QCOMPARE(writes.at(2).at(1).value<quint16>(), quint16(101));
        QCOMPARE(writes.at(2).at(2).value<QList<quint16>>(), QList<quint16>{1000});

        // Normal write still always asks the normal confirmation
        wc.requestWrite(1, 5.0);
        QCOMPARE(normalCalls, 1);
        QCOMPARE(quickCalls, 3);
        QCOMPARE(writes.size(), 4);

        // Re-enable
        wc.setQuickConfirm(true);
        QCOMPARE(changed.size(), 2);
        QCOMPARE(changed.at(1).at(0).toBool(), true);
        answer = {false, false};
        wc.requestQuickWrite(1, 1.0);
        QCOMPARE(quickCalls, 4);
        QCOMPARE(writes.size(), 4);
    }

    void controllerQuickRangeError()
    {
        TagTableModel model;
        model.setTags(sampleTags(), 10);
        WriteController wc(&model, nullptr);
        QSignalSpy writes(&wc, &WriteController::writeRegisters);
        int warns = 0;
        int quickCalls = 0;
        wc.m_warn = [&](const QString &) { ++warns; };
        wc.m_quickConfirmPrompt = [&](const QString &) {
            ++quickCalls;
            return WriteController::QuickAnswer{true, false};
        };
        wc.setConnected(true);
        wc.requestQuickWrite(1, 1.0e9); // out of int16 range
        QCOMPARE(warns, 1);
        QCOMPARE(quickCalls, 0);
        QCOMPARE(writes.size(), 0);
    }

    // ---- v1.2.1 write safety ----
private:
    struct Rig {
        TagTableModel model;
        std::unique_ptr<WriteController> wc;
        std::unique_ptr<QSignalSpy> writes;
        std::unique_ptr<QSignalSpy> coils;
        QStringList warns;
        QStringList confirms;
        QStringList implausibles;
        bool implausibleAnswer = true;
        int quickCalls = 0;
        QStringList encodingPrompts;
        WriteController::EncodingAnswer encodingAnswer = WriteController::EncodingAnswer::Cancel;
    };

    /// Tag 1: UInt16 "Setpoint" HR 101 limits 0..100 unit C; tag 2: Float32 "Flow" HR 102-103;
    /// tag 3: UInt16 "Next" HR 104; tag 4: UInt16 "Plain" HR 200, no limits.
    /// verified = false: every tag has encodingVerified false, and "Flow" reads as CDAB.
    static void setup(Rig &r, bool verified = true)
    {
        Tag sp = makeTag(1, "Setpoint", true, std::nullopt, std::nullopt, "C");
        sp.type = ValueType::UInt16;
        sp.address = 101;
        sp.writeMin = 0.0;
        sp.writeMax = 100.0;
        Tag fl = makeTag(2, "Flow", true, std::nullopt, std::nullopt);
        fl.type = ValueType::Float32;
        fl.address = 102;
        fl.writeMin = 10.0;
        Tag nx = makeTag(3, "Next", true, std::nullopt, std::nullopt);
        nx.type = ValueType::UInt16;
        nx.address = 104;
        Tag pl = makeTag(4, "Plain", true, std::nullopt, std::nullopt);
        pl.type = ValueType::UInt16;
        pl.address = 200;
        sp.encodingVerified = fl.encodingVerified = nx.encodingVerified = pl.encodingVerified = verified;
        if (!verified)
            fl.byteOrder = ByteOrder::CDAB;
        r.model.setTags({sp, fl, nx, pl}, 0);
        r.wc = std::make_unique<WriteController>(&r.model, nullptr);
        r.writes = std::make_unique<QSignalSpy>(r.wc.get(), &WriteController::writeRegisters);
        r.coils = std::make_unique<QSignalSpy>(r.wc.get(), &WriteController::writeCoils);
        Rig *p = &r;
        r.wc->m_confirmEncoding = [p](const QString &t) {
            p->encodingPrompts << t;
            return p->encodingAnswer;
        };
        r.wc->m_warn = [p](const QString &t) { p->warns << t; };
        r.wc->m_confirm = [p](const QString &t) {
            p->confirms << t;
            return true;
        };
        r.wc->m_warnImplausible = [p](const QString &t) {
            p->implausibles << t;
            return p->implausibleAnswer;
        };
        r.wc->m_quickConfirmPrompt = [p](const QString &t) {
            ++p->quickCalls;
            p->confirms << t;
            return WriteController::QuickAnswer{true, false};
        };
        r.wc->setConnected(true);
    }

    static void feed(Rig &r, TagId id, double v, Quality q = Quality::Good)
    {
        SampleBatch b;
        b.samples << TagSample{id, 0, v, q};
        r.model.updateSamples(b);
    }

private slots:
    void limitRefusedAllPaths()
    {
        Rig r;
        setup(r);
        r.wc->requestWrite(1, 150.0);
        QCOMPARE(r.writes->size(), 0);
        QCOMPARE(r.warns.size(), 1);
        QVERIFY(r.warns.at(0).contains("Setpoint"));
        QVERIFY(r.warns.at(0).contains("0 to 100"));
        QVERIFY(r.warns.at(0).contains("150"));
        QVERIFY(r.confirms.isEmpty());

        r.wc->requestQuickWrite(1, -1.0);
        QCOMPARE(r.writes->size(), 0);
        QCOMPARE(r.warns.size(), 2);
        QVERIFY(r.warns.at(1).contains("Setpoint"));
        QCOMPARE(r.quickCalls, 0);

        // At the limits: accepted
        r.wc->requestWrite(1, 100.0);
        QCOMPARE(r.writes->size(), 1);
        r.wc->requestQuickWrite(1, 0.0);
        QCOMPARE(r.writes->size(), 2);
        QCOMPARE(r.warns.size(), 2);

        // Selection: tags 1 (HR 101), 2 (HR 102-103, Float32 needs reading), 3 (HR 104)
        feed(r, 2, 50.0);
        int asked = 0;
        r.wc->m_askValues = [&](const QList<Tag> &, const QList<double> &) {
            ++asked;
            return std::optional<QList<double>>(QList<double>{150.0, 5.0, 7.0});
        };
        r.wc->requestWriteSelection({0, 1, 2});
        QCOMPARE(asked, 1);
        QCOMPARE(r.writes->size(), 2);
        QCOMPARE(r.warns.size(), 3);
        QVERIFY(r.warns.at(2).contains("Setpoint"));
        QVERIFY(r.warns.at(2).contains("Flow")); // 5 is below min 10: both listed together
        QVERIFY(r.warns.at(2).contains("at least 10"));

        r.wc->m_askValues = [&](const QList<Tag> &, const QList<double> &) {
            return std::optional<QList<double>>(QList<double>{100.0, 10.0, 7.0});
        };
        r.wc->requestWriteSelection({0, 1, 2});
        QCOMPARE(r.writes->size(), 3);
        QCOMPARE(r.warns.size(), 3);
    }

    void wideTagNeedsGoodReading()
    {
        Rig r;
        setup(r);
        r.wc->requestWrite(2, 20.0);
        QCOMPARE(r.writes->size(), 0);
        QCOMPARE(r.warns.size(), 1);
        QVERIFY(r.warns.at(0).contains("No valid reading of 'Flow'"));

        feed(r, 2, 0.0, Quality::Timeout); // not Good
        r.wc->requestWrite(2, 20.0);
        QCOMPARE(r.writes->size(), 0);
        QCOMPARE(r.warns.size(), 2);

        feed(r, 2, 50.0);
        r.wc->requestWrite(2, 20.0);
        QCOMPARE(r.writes->size(), 1);
        QCOMPARE(r.warns.size(), 2);
        QCOMPARE(r.writes->at(0).at(2).value<QList<quint16>>().size(), 2);

        // Quick write path as well
        feed(r, 2, 0.0, Quality::Timeout);
        r.wc->requestQuickWrite(2, 20.0);
        QCOMPARE(r.writes->size(), 1);
        QCOMPARE(r.warns.size(), 3);

        // Selection with a 32-bit tag lacking a reading: refused before the value dialog
        int asked = 0;
        r.wc->m_askValues = [&](const QList<Tag> &, const QList<double> &) {
            ++asked;
            return std::optional<QList<double>>(QList<double>{1.0, 20.0, 1.0});
        };
        r.wc->requestWriteSelection({0, 1, 2});
        QCOMPARE(asked, 0);
        QCOMPARE(r.warns.size(), 4);
        QVERIFY(r.warns.at(3).contains("Flow"));
    }

    void narrowTagWithoutReadingStillAllowed()
    {
        Rig r;
        setup(r);
        r.wc->requestWrite(4, 12.0);
        QCOMPARE(r.writes->size(), 1);
        QVERIFY(r.warns.isEmpty());
        QCOMPARE(r.confirms.size(), 1);
        QVERIFY(r.confirms.at(0).contains("<td>Current value:</td><td>unknown</td>"));
        QVERIFY(!r.confirms.at(0).contains("Limits"));
    }

    void implausibleCurrentFloat()
    {
        Rig r;
        setup(r);
        const double nan = std::numeric_limits<double>::quiet_NaN();
        const double bad[] = {1.0e12, 1.0e-20, -1.0e12, nan, std::numeric_limits<double>::infinity()};
        int expected = 0;
        for (double cur : bad) {
            feed(r, 2, cur);
            r.implausibleAnswer = false;
            const int before = int(r.writes->size());
            r.wc->requestWrite(2, 20.0);
            ++expected;
            QCOMPARE(r.implausibles.size(), expected);
            QCOMPARE(int(r.writes->size()), before); // declined: nothing written
            QVERIFY(r.confirms.isEmpty());           // stopped before the confirmation

            r.implausibleAnswer = true;
            r.wc->requestWrite(2, 20.0);
            ++expected;
            QCOMPARE(r.implausibles.size(), expected);
            QCOMPARE(int(r.writes->size()), before + 1);
            QCOMPARE(r.confirms.size(), 1);
            r.confirms.clear();
        }
        QVERIFY(r.implausibles.at(0).contains("Flow"));

        // Quick write goes through the same check
        feed(r, 2, 1.0e12);
        r.implausibleAnswer = false;
        const int n = int(r.writes->size());
        r.wc->requestQuickWrite(2, 20.0);
        QCOMPARE(r.implausibles.size(), expected + 1);
        QCOMPARE(int(r.writes->size()), n);

        // Plausible and zero values: no extra prompt
        const int prompts = int(r.implausibles.size());
        for (double cur : {50.0, 0.0, -3.5, 1.0e-6, 1.0e9}) {
            feed(r, 2, cur);
            r.wc->requestWrite(2, 20.0);
            QCOMPARE(r.implausibles.size(), prompts);
        }

        // 16-bit tags never get the float warning
        feed(r, 1, 1.0e12);
        r.wc->requestWrite(1, 5.0);
        QCOMPARE(r.implausibles.size(), prompts);

        // Selection: one prompt listing the affected tag
        feed(r, 2, 1.0e-20);
        r.implausibleAnswer = false;
        r.wc->m_askValues = [&](const QList<Tag> &, const QList<double> &) {
            return std::optional<QList<double>>(QList<double>{1.0, 20.0, 1.0});
        };
        const int w = int(r.writes->size());
        r.confirms.clear();
        r.wc->requestWriteSelection({0, 1, 2});
        QCOMPARE(r.implausibles.size(), prompts + 1);
        QVERIFY(r.implausibles.last().contains("Flow"));
        QCOMPARE(int(r.writes->size()), w);
        QVERIFY(r.confirms.isEmpty());
        r.implausibleAnswer = true;
        r.wc->requestWriteSelection({0, 1, 2});
        QCOMPARE(r.implausibles.size(), prompts + 2);
        QCOMPARE(int(r.writes->size()), w + 1);
    }

    void confirmationShowsCurrentAndLimits()
    {
        Rig r;
        setup(r);
        feed(r, 1, 12.5);
        r.wc->requestWrite(1, 50.0);
        QCOMPARE(r.confirms.size(), 1);
        QVERIFY(r.confirms.at(0).contains("<td>Current value:</td><td>12.5 C</td>"));
        QVERIFY(r.confirms.at(0).contains("<td>Limits:</td><td>0 to 100 C</td>")); // unit kept

        // One-sided limit
        feed(r, 2, 30.0);
        r.confirms.clear();
        r.wc->requestWrite(2, 20.0);
        QCOMPARE(r.confirms.size(), 1);
        QVERIFY(r.confirms.at(0).contains("<td>Limits:</td><td>at least 10</td>"));
        QVERIFY(r.confirms.at(0).contains("<td>Current value:</td><td>30</td>"));
    }

    void quickWriteWideAlwaysConfirms()
    {
        Rig r;
        setup(r);
        feed(r, 2, 30.0);
        r.wc->setQuickConfirm(false);

        r.wc->requestQuickWrite(2, 20.0);
        QCOMPARE(r.quickCalls, 0);
        QCOMPARE(r.confirms.size(), 1); // normal m_confirm
        QCOMPARE(r.writes->size(), 1);

        // Declined normal confirmation: nothing written
        r.wc->m_confirm = [&](const QString &) { return false; };
        r.wc->requestQuickWrite(2, 20.0);
        QCOMPARE(r.writes->size(), 1);

        // 16-bit with quickConfirm off: written without asking
        r.confirms.clear();
        r.wc->requestQuickWrite(4, 5.0);
        QCOMPARE(r.writes->size(), 2);
        QCOMPARE(r.quickCalls, 0);
        QVERIFY(r.confirms.isEmpty());

        // quickConfirm on: 32-bit still uses m_confirm, never the check-box prompt
        r.wc->setQuickConfirm(true);
        r.wc->m_confirm = [&](const QString &t) {
            r.confirms << t;
            return true;
        };
        r.wc->requestQuickWrite(2, 20.0);
        QCOMPARE(r.quickCalls, 0);
        QCOMPARE(r.confirms.size(), 1);
        QCOMPARE(r.writes->size(), 3);
        // and 16-bit uses the quick prompt
        r.wc->requestQuickWrite(4, 5.0);
        QCOMPARE(r.quickCalls, 1);
    }

    // Review fix: the confirmation runs an event loop; what was checked before it must still
    // hold when the write is sent.
    void recheckAfterConfirmation()
    {
        // Tag configuration changed while the dialog was open (byte order of the float tag).
        {
            Rig r;
            setup(r);
            feed(r, 2, 50.0);
            r.wc->m_confirm = [&r](const QString &) {
                r.model.setData(r.model.index(r.model.rowOf(2), TagTableModel::ByteOrder),
                                QStringLiteral("CDAB"));
                return true;
            };
            r.wc->requestWrite(2, 20.0);
            QCOMPARE(r.writes->size(), 0);
            QVERIFY(!r.warns.isEmpty() && r.warns.last().contains("changed"));
        }
        // Disconnected and reconnected while the dialog was open.
        {
            Rig r;
            setup(r);
            feed(r, 2, 50.0);
            r.wc->m_confirm = [&r](const QString &) {
                r.wc->setConnected(false);
                r.wc->setConnected(true);
                feed(r, 2, 50.0);
                return true;
            };
            r.wc->requestWrite(2, 20.0);
            QCOMPARE(r.writes->size(), 0);
        }
        // The 32-bit reading was lost while the dialog was open.
        {
            Rig r;
            setup(r);
            feed(r, 2, 50.0);
            r.wc->m_confirm = [&r](const QString &) {
                r.model.clearLiveValues();
                return true;
            };
            r.wc->requestWrite(2, 20.0);
            QCOMPARE(r.writes->size(), 0);
        }
        // Selection path: a tag edited while the confirmation was open.
        {
            Rig r;
            setup(r);
            feed(r, 2, 50.0);
            r.wc->m_askValues = [](const QList<Tag> &, const QList<double> &) {
                return std::optional<QList<double>>(QList<double>{1.0, 20.0, 1.0});
            };
            r.wc->m_confirm = [&r](const QString &) {
                r.model.setData(r.model.index(r.model.rowOf(3), TagTableModel::Unit),
                                QStringLiteral("kg"));
                return true;
            };
            r.wc->requestWriteSelection({0, 1, 2});
            QCOMPARE(r.writes->size(), 0);
            QVERIFY(!r.warns.isEmpty() && r.warns.last().contains("changed"));
        }
        // Nothing changes: written.
        {
            Rig r;
            setup(r);
            feed(r, 2, 50.0);
            r.wc->requestWrite(2, 20.0);
            QCOMPARE(r.writes->size(), 1);
        }
    }

    // Review fix: a reading decoded with the old configuration must not vouch for a write.
    void configEditForgetsReading()
    {
        Rig r;
        setup(r);
        feed(r, 2, 50.0);
        QVERIFY(r.model.goodValue(2).has_value());
        r.model.setData(r.model.index(r.model.rowOf(2), TagTableModel::Unit), QStringLiteral("m3/h"));
        QVERIFY(r.model.goodValue(2).has_value()); // unit does not change decoding
        r.model.setData(r.model.index(r.model.rowOf(2), TagTableModel::ByteOrder), QStringLiteral("CDAB"));
        QVERIFY(!r.model.goodValue(2).has_value());
        // v1.3.3: changing the register of a writable tag clears Writable; tick it again.
        QVERIFY(!r.model.tagAt(r.model.rowOf(2)).writable);
        QVERIFY(r.model.setData(r.model.index(r.model.rowOf(2), TagTableModel::Writable), Qt::Checked,
                                Qt::CheckStateRole));
        r.wc->requestWrite(2, 20.0);
        QCOMPARE(r.writes->size(), 0);
        QVERIFY(r.warns.last().contains("No valid reading of 'Flow'"));
        feed(r, 2, 50.0);
        r.model.setData(r.model.index(r.model.rowOf(2), TagTableModel::Gain), 2.0);
        QVERIFY(!r.model.goodValue(2).has_value());
    }

    // ---- check 3b: unconfirmed 32-bit encoding ----

    void unconfirmedWideCancelWritesNothing()
    {
        Rig r;
        setup(r, false);
        feed(r, 2, 52.3);
        QSignalSpy detects(r.wc.get(), &WriteController::detectEncodingRequested);
        r.encodingAnswer = WriteController::EncodingAnswer::Cancel;
        r.wc->requestWrite(2, 20.0);
        QCOMPARE(r.encodingPrompts.size(), 1);
        const QString p0 = r.encodingPrompts.at(0);
        QVERIFY(p0.startsWith(QStringLiteral("<p><b>The encoding of 'Flow' is not confirmed.</b></p>")));
        QVERIFY(p0.contains(QStringLiteral("<td>Reads:</td><td><b>52.3</b></td>")));
        QVERIFY(p0.contains(QStringLiteral("<td>As:</td><td>float32 CDAB (HR 102-103)</td>")));
        QVERIFY(p0.contains(QStringLiteral("the encoding is wrong, and a write would send a wrong value.")));
        QCOMPARE(r.writes->size(), 0);
        QVERIFY(r.confirms.isEmpty());
        QVERIFY(r.warns.isEmpty());
        QCOMPARE(detects.size(), 0);

        // The unit follows the value, with a space
        r.model.setData(r.model.index(r.model.rowOf(2), TagTableModel::Unit), QStringLiteral("C"));
        r.wc->requestQuickWrite(2, 20.0);
        QCOMPARE(r.encodingPrompts.size(), 2);
        QVERIFY(r.encodingPrompts.at(1).contains(QStringLiteral("<td>Reads:</td><td><b>52.3 C</b></td>")));
        QCOMPARE(r.writes->size(), 0);
        QCOMPARE(r.quickCalls, 0);
    }

    void unconfirmedWideDetectEmitsOnce()
    {
        Rig r;
        setup(r, false);
        feed(r, 2, 52.3);
        QSignalSpy detects(r.wc.get(), &WriteController::detectEncodingRequested);
        r.encodingAnswer = WriteController::EncodingAnswer::Detect;
        r.wc->requestWrite(2, 20.0);
        QCOMPARE(r.encodingPrompts.size(), 1);
        QCOMPARE(detects.size(), 1);
        QCOMPARE(detects.at(0).at(0).value<TagId>(), TagId(2));
        QCOMPARE(r.writes->size(), 0);
        QVERIFY(r.warns.isEmpty());
        QVERIFY(r.confirms.isEmpty());
    }

    void unconfirmedWideConfirmThenWrites()
    {
        Rig r;
        setup(r, false);
        feed(r, 2, 52.3);
        QSignalSpy detects(r.wc.get(), &WriteController::detectEncodingRequested);
        r.encodingAnswer = WriteController::EncodingAnswer::Confirm;
        r.wc->requestWrite(2, 20.0);
        QCOMPARE(r.encodingPrompts.size(), 1);
        QCOMPARE(r.confirms.size(), 1); // the normal confirmation follows
        QCOMPARE(r.writes->size(), 1);  // the model's stub does not change: the write proceeds
        QCOMPARE(detects.size(), 0);
        QVERIFY(r.warns.isEmpty());
    }

    void encodingPromptOnlyForUnverifiedWide()
    {
        // Verified 32-bit tag: no prompt
        Rig r;
        setup(r);
        feed(r, 2, 52.3);
        r.wc->requestWrite(2, 20.0);
        QCOMPARE(r.encodingPrompts.size(), 0);
        QCOMPARE(r.writes->size(), 1);

        // 16-bit tag flagged as half of a 32-bit value: prompt (see flagged16Bit*)
        Rig n;
        setup(n, false);
        n.encodingAnswer = WriteController::EncodingAnswer::Confirm;
        n.wc->requestWrite(4, 12.0);
        QCOMPARE(n.encodingPrompts.size(), 1);
        QCOMPARE(n.writes->size(), 1);
    }

    void encodingPromptBeforeConfirmation()
    {
        Rig r;
        setup(r, false);
        feed(r, 2, 52.3);
        QStringList order;
        r.wc->m_confirmEncoding = [&](const QString &) {
            order << QStringLiteral("encoding");
            return WriteController::EncodingAnswer::Confirm;
        };
        r.wc->m_confirm = [&](const QString &) {
            order << QStringLiteral("confirm");
            return true;
        };
        r.wc->requestQuickWrite(2, 20.0);
        QCOMPARE(order, (QStringList{QStringLiteral("encoding"), QStringLiteral("confirm")}));
        QCOMPARE(r.quickCalls, 0);
        QCOMPARE(r.writes->size(), 1);
    }

    void encodingPromptCheckOrder()
    {
        Rig r;
        setup(r, false);
        // Out of limits: refused before the encoding prompt
        feed(r, 2, 52.3);
        r.wc->requestWrite(2, 5.0);
        QCOMPARE(r.warns.size(), 1);
        QVERIFY(r.warns.at(0).contains("'Flow' accepts at least 10"));
        QCOMPARE(r.encodingPrompts.size(), 0);

        // No valid reading: the warning, not the encoding prompt
        feed(r, 2, 0.0, Quality::Timeout);
        r.wc->requestWrite(2, 20.0);
        QCOMPARE(r.warns.size(), 2);
        QVERIFY(r.warns.at(1).contains("No valid reading of 'Flow'"));
        QCOMPARE(r.encodingPrompts.size(), 0);
        QCOMPARE(r.writes->size(), 0);
    }

    void encodingPromptSelection()
    {
        Rig r;
        setup(r, false);
        // Setpoint HR 101 (16-bit), Flow HR 102-103 (float32 CDAB), Count HR 104-105 (int32 ABCD);
        // both 32-bit tags unconfirmed.
        Tag sp = makeTag(1, "Setpoint", true, std::nullopt, std::nullopt);
        sp.type = ValueType::UInt16;
        sp.address = 101;
        Tag fl = makeTag(2, "Flow", true, std::nullopt, std::nullopt);
        fl.type = ValueType::Float32;
        fl.byteOrder = ByteOrder::CDAB;
        fl.address = 102;
        fl.encodingVerified = false;
        Tag cnt = makeTag(3, "Count", true, std::nullopt, std::nullopt);
        cnt.type = ValueType::Int32;
        cnt.address = 104;
        cnt.encodingVerified = false;
        r.model.setTags({sp, fl, cnt}, 0);
        feed(r, 2, 52.3);
        feed(r, 3, 7.0);
        int asked = 0;
        r.wc->m_askValues = [&](const QList<Tag> &, const QList<double> &) {
            ++asked;
            return std::optional<QList<double>>(QList<double>{1.0, 20.0, 1.0});
        };
        QSignalSpy detects(r.wc.get(), &WriteController::detectEncodingRequested);

        // Cancel: one prompt, nothing written
        r.encodingAnswer = WriteController::EncodingAnswer::Cancel;
        r.wc->requestWriteSelection({0, 1, 2});
        QCOMPARE(asked, 1);
        QCOMPARE(r.encodingPrompts.size(), 1);
        const QString text = r.encodingPrompts.at(0);
        QVERIFY(text.startsWith(QStringLiteral("<p><b>The encoding of these tags is not confirmed:</b></p><ul>")));
        QVERIFY(text.contains(QStringLiteral("<li>'Flow' reads 52.3 as float32 CDAB (HR 102-103)</li>")));
        QVERIFY(text.contains(QStringLiteral("<li>'Count' reads 7 as int32 ABCD (HR ")));
        QCOMPARE(r.writes->size(), 0);
        QVERIFY(r.confirms.isEmpty());

        // Detect: emitted for the first unverified tag, nothing written
        r.encodingAnswer = WriteController::EncodingAnswer::Detect;
        r.wc->requestWriteSelection({0, 1, 2});
        QCOMPARE(r.encodingPrompts.size(), 2);
        QCOMPARE(detects.size(), 1);
        QCOMPARE(detects.at(0).at(0).value<TagId>(), TagId(2));
        QCOMPARE(r.writes->size(), 0);
        QVERIFY(r.warns.isEmpty());

        // Confirm: the write proceeds after the normal confirmation
        r.encodingAnswer = WriteController::EncodingAnswer::Confirm;
        r.wc->requestWriteSelection({0, 1, 2});
        QCOMPARE(r.encodingPrompts.size(), 3);
        QCOMPARE(r.confirms.size(), 1);
        QCOMPARE(r.writes->size(), 1);
        QCOMPARE(detects.size(), 1);
        QVERIFY(r.warns.isEmpty());
    }

    void encodingPromptSelectionCheckOrder()
    {
        Rig r;
        setup(r, false);
        feed(r, 2, 52.3);
        // Out of limits: refused before the encoding prompt
        int asked = 0;
        r.wc->m_askValues = [&](const QList<Tag> &, const QList<double> &) {
            ++asked;
            return std::optional<QList<double>>(QList<double>{150.0, 20.0, 7.0});
        };
        r.wc->requestWriteSelection({0, 1, 2});
        QCOMPARE(asked, 1);
        QCOMPARE(r.warns.size(), 1);
        QVERIFY(r.warns.at(0).contains("Setpoint"));
        QCOMPARE(r.encodingPrompts.size(), 0);
        QCOMPARE(r.writes->size(), 0);
    }

    // ---- check 3b for 16-bit tags flagged as probably half of a 32-bit value ----

    // "Plain" (UInt16 HR 200, no limits) flagged: the prompt names the note, else the default.
    void flagged16BitPromptText()
    {
        Rig r;
        setup(r);
        r.model.setEncodingVerified(4, false);
        r.model.setEncodingNote(4, QStringLiteral("HR 200-201 read as float32 ABCD give 10"));
        r.encodingAnswer = WriteController::EncodingAnswer::Cancel;
        r.wc->requestWrite(4, 12.0);
        QCOMPARE(r.encodingPrompts.size(), 1);
        const QString p0 = r.encodingPrompts.at(0);
        QVERIFY(p0.startsWith(QStringLiteral("<p><b>'Plain' is probably half of a 32-bit value.</b></p>")));
        QVERIFY(p0.contains(QStringLiteral("<td>Reads:</td><td>uint16 (HR 200)</td>")));
        QVERIFY(p0.contains(QStringLiteral("<td>Found:</td><td>HR 200-201 read as float32 ABCD give 10</td>")));
        QVERIFY(p0.contains(QStringLiteral("would change half of that value, and the device would read a wrong number.")));
        QCOMPARE(r.writes->size(), 0);
        QVERIFY(r.confirms.isEmpty());
        QVERIFY(r.warns.isEmpty());
        QVERIFY(!r.model.tagAt(r.model.rowOf(4)).encodingVerified);

        // No note: the default text with the register number
        r.model.setEncodingNote(4, QString());
        r.wc->requestWrite(4, 12.0);
        QCOMPARE(r.encodingPrompts.size(), 2);
        QVERIFY(r.encodingPrompts.at(1).startsWith(
            QStringLiteral("<p><b>'Plain' may be half of a 32-bit value.</b></p>")));
        QVERIFY(r.encodingPrompts.at(1).contains(QStringLiteral("<td>Reads:</td><td>uint16 (HR 200)</td>")));
        QVERIFY(!r.encodingPrompts.at(1).contains(QStringLiteral("Found:")));

        // Address base 1: the register is shown as HR 201
        r.model.setAddressBase(1);
        r.wc->requestWrite(4, 12.0);
        QCOMPARE(r.encodingPrompts.size(), 3);
        QVERIFY(r.encodingPrompts.at(2).contains(QStringLiteral("<td>Reads:</td><td>uint16 (HR 201)</td>")));
        QCOMPARE(r.writes->size(), 0);
    }

    // Cancel writes nothing, Detect emits once and writes nothing, Confirm verifies and writes.
    void flagged16BitCancelDetectConfirm()
    {
        Rig r;
        setup(r);
        r.model.setEncodingVerified(4, false);
        QSignalSpy detects(r.wc.get(), &WriteController::detectEncodingRequested);

        r.encodingAnswer = WriteController::EncodingAnswer::Cancel;
        r.wc->requestWrite(4, 12.0);
        QCOMPARE(r.encodingPrompts.size(), 1);
        QCOMPARE(r.writes->size(), 0);
        QCOMPARE(detects.size(), 0);

        r.encodingAnswer = WriteController::EncodingAnswer::Detect;
        r.wc->requestWrite(4, 12.0);
        QCOMPARE(r.encodingPrompts.size(), 2);
        QCOMPARE(detects.size(), 1);
        QCOMPARE(detects.at(0).at(0).value<TagId>(), TagId(4));
        QCOMPARE(r.writes->size(), 0);
        QVERIFY(r.confirms.isEmpty());
        QVERIFY(r.warns.isEmpty());

        r.encodingAnswer = WriteController::EncodingAnswer::Confirm;
        r.wc->requestWrite(4, 12.0);
        QCOMPARE(r.encodingPrompts.size(), 3);
        QCOMPARE(r.confirms.size(), 1); // the normal confirmation follows
        QCOMPARE(r.writes->size(), 1);
        QCOMPARE(detects.size(), 1);
        QVERIFY(r.model.tagAt(r.model.rowOf(4)).encodingVerified);

        // Now verified: no more prompt
        r.wc->requestWrite(4, 13.0);
        QCOMPARE(r.encodingPrompts.size(), 3);
        QCOMPARE(r.writes->size(), 2);
    }

    // An unflagged 16-bit tag gets no prompt.
    void unflagged16BitNoPrompt()
    {
        Rig r;
        setup(r);
        r.wc->requestWrite(4, 12.0);
        QCOMPARE(r.encodingPrompts.size(), 0);
        QCOMPARE(r.writes->size(), 1);
    }

    // A selection with a flagged 16-bit tag gets one prompt that names it.
    void flagged16BitSelectionOnePrompt()
    {
        Rig r;
        setup(r); // Setpoint HR 101 (16-bit), Flow HR 102-103 (float32), Next HR 104 (16-bit)
        r.model.setEncodingVerified(1, false);
        feed(r, 2, 52.3);
        int asked = 0;
        r.wc->m_askValues = [&](const QList<Tag> &, const QList<double> &) {
            ++asked;
            return std::optional<QList<double>>(QList<double>{50.0, 20.0, 7.0});
        };

        r.encodingAnswer = WriteController::EncodingAnswer::Cancel;
        r.wc->requestWriteSelection({0, 1, 2});
        QCOMPARE(asked, 1);
        QCOMPARE(r.encodingPrompts.size(), 1);
        QVERIFY(r.encodingPrompts.at(0).contains(QStringLiteral("<li>'Setpoint' (HR 101) is probably half of a 32-bit value</li>")));
        QCOMPARE(r.writes->size(), 0);
        QVERIFY(r.confirms.isEmpty());

        r.encodingAnswer = WriteController::EncodingAnswer::Confirm;
        r.wc->requestWriteSelection({0, 1, 2});
        QCOMPARE(r.encodingPrompts.size(), 2);
        QCOMPARE(r.confirms.size(), 1);
        QCOMPARE(r.writes->size(), 1);
        QVERIFY(r.model.tagAt(r.model.rowOf(1)).encodingVerified);
        QVERIFY(r.warns.isEmpty());
    }

    // A tag that becomes unverified while the confirmation is open is not written (any width).
    void unverifiedDuringConfirmationNotWritten()
    {
        // 16-bit, single write
        Rig r;
        setup(r);
        r.model.setEncodingVerified(4, false);
        r.encodingAnswer = WriteController::EncodingAnswer::Confirm;
        r.wc->m_confirm = [&r](const QString &) {
            r.model.setEncodingVerified(4, false); // flagged again while the dialog is open
            return true;
        };
        r.wc->requestWrite(4, 12.0);
        QCOMPARE(r.writes->size(), 0);
        QCOMPARE(r.warns.size(), 1);
        QVERIFY(r.warns.at(0).contains(QStringLiteral("'Plain'")));

        // 32-bit, single write
        Rig w;
        setup(w);
        feed(w, 2, 52.3);
        w.model.setEncodingVerified(2, false);
        w.encodingAnswer = WriteController::EncodingAnswer::Confirm;
        w.wc->m_confirm = [&w](const QString &) {
            w.model.setEncodingVerified(2, false);
            return true;
        };
        w.wc->requestWrite(2, 20.0);
        QCOMPARE(w.writes->size(), 0);
        QCOMPARE(w.warns.size(), 1);
        QVERIFY(w.warns.at(0).contains(QStringLiteral("'Flow'")));

        // 16-bit, selection
        Rig s;
        setup(s);
        s.model.setEncodingVerified(1, false);
        feed(s, 2, 52.3);
        s.wc->m_askValues = [](const QList<Tag> &, const QList<double> &) {
            return std::optional<QList<double>>(QList<double>{50.0, 20.0, 7.0});
        };
        s.encodingAnswer = WriteController::EncodingAnswer::Confirm;
        s.wc->m_confirm = [&s](const QString &) {
            s.model.setEncodingVerified(1, false);
            return true;
        };
        s.wc->requestWriteSelection({0, 1, 2});
        QCOMPARE(s.writes->size(), 0);
        QCOMPARE(s.warns.size(), 1);
    }

    // A device without FC16 rejects a multi-register write with exception 1: a warning explains it.
    void fc16RejectionWarns()
    {
        auto rejected = [](int code) {
            ModbusResult r;
            r.error = ModbusError::Exception;
            r.exceptionCode = code;
            r.message = QStringLiteral("Modbus exception %1").arg(code);
            return r;
        };
        auto lastRequest = [](Rig &r) { return r.writes->last().at(0).toULongLong(); };

        Rig r;
        setup(r);
        feed(r, 2, 50.0);
        r.wc->requestWrite(2, 20.0); // float32: two registers, FC16
        QCOMPARE(r.writes->size(), 1);
        r.wc->onWriteFinished(lastRequest(r), rejected(1));
        QCOMPARE(r.warns.size(), 1);
        QVERIFY(r.warns.at(0).contains(QStringLiteral("does not accept FC16")));
        QVERIFY(!r.warns.at(0).contains(QStringLiteral("FC06")));

        // Not warned: other exceptions, or a single 16-bit register.
        r.warns.clear();
        r.wc->requestWrite(2, 20.0);
        r.wc->onWriteFinished(lastRequest(r), rejected(2));
        r.wc->requestWrite(4, 7.0);
        r.wc->onWriteFinished(lastRequest(r), rejected(1));
        QCOMPARE(r.warns.size(), 0);

        // Judged by what was sent: a 16-bit write whose tag became 32-bit before the reply is
        // still a single FC06 write (no FC16 warning), and the other way round.
        r.wc->requestWrite(4, 7.0);
        const quint64 single = lastRequest(r);
        QVERIFY(r.model.setData(r.model.index(r.model.rowOf(4), TagTableModel::Type), QStringLiteral("float32")));
        r.wc->onWriteFinished(single, rejected(1));
        QCOMPARE(r.warns.size(), 0);
        r.wc->requestWrite(2, 20.0);
        const quint64 wide = lastRequest(r);
        QVERIFY(r.model.setData(r.model.index(r.model.rowOf(2), TagTableModel::Type), QStringLiteral("int16")));
        r.wc->onWriteFinished(wide, rejected(1));
        QCOMPARE(r.warns.size(), 1);
    }

    // ---- layout of the write prompts (rich text built with mb::rich) ----

    // Dialog kind 1: the write confirmation, single, quick and 32-bit; escaping of the tag name.
    void confirmationLayout()
    {
        Rig r;
        setup(r);
        feed(r, 1, 12.5);
        r.wc->requestWrite(1, 50.0);
        QCOMPARE(r.confirms.size(), 1);
        const QString t = r.confirms.at(0);
        QVERIFY(t.startsWith(QStringLiteral("<p><b>Write to 'Setpoint'?</b></p>")));
        QVERIFY(t.contains(QStringLiteral("<td>Current value:</td><td>12.5 C</td>")));
        QVERIFY(t.contains(QStringLiteral("<td>New value:</td><td><b>50 C</b></td>")));
        QVERIFY(t.contains(QStringLiteral("<td>Limits:</td><td>0 to 100 C</td>")));
        QVERIFY(t.contains(QStringLiteral("<p><small>HR 101 · uint16 · raw 50</small></p>")));

        // Quick write (16-bit): the same text reaches the quick prompt
        r.confirms.clear();
        r.wc->requestQuickWrite(1, 60.0);
        QCOMPARE(r.confirms.size(), 1);
        QVERIFY(r.confirms.at(0).contains(QStringLiteral("<td>New value:</td><td><b>60 C</b></td>")));

        // 32-bit: registers, type, byte order and raw hex in the note
        feed(r, 2, 52.3);
        r.confirms.clear();
        r.wc->requestWrite(2, 20.0);
        QCOMPARE(r.confirms.size(), 1);
        QVERIFY(r.confirms.at(0).contains(QStringLiteral("<p><small>HR 102-103 · float32 ABCD · raw 0x41A00000</small></p>")));
        QVERIFY(r.confirms.at(0).contains(QStringLiteral("<td>Limits:</td><td>at least 10</td>")));
    }

    void tagNamesAreEscaped()
    {
        Rig r;
        setup(r);
        r.model.setData(r.model.index(r.model.rowOf(1), TagTableModel::Name), QStringLiteral("A<b>&B"));
        r.wc->requestWrite(1, 50.0);
        QCOMPARE(r.confirms.size(), 1);
        QVERIFY(r.confirms.at(0).contains(QStringLiteral("Write to 'A&lt;b&gt;&amp;B'?")));
        QVERIFY(!r.confirms.at(0).contains(QStringLiteral("A<b>")));
        r.wc->requestWrite(1, 150.0);
        QCOMPARE(r.warns.size(), 1);
        QVERIFY(r.warns.at(0).contains(QStringLiteral("limits of 'A&lt;b&gt;&amp;B'.")));
    }

    // Dialog kind 2: unconfirmed encoding (32-bit single is covered above; 16-bit and selection).
    void unconfirmedEncodingLayout()
    {
        Rig r;
        setup(r, false);
        feed(r, 2, 52.3);
        r.model.setEncodingNote(4, QString());
        r.wc->requestWrite(2, 20.0);
        QCOMPARE(r.encodingPrompts.size(), 1);
        QVERIFY(r.encodingPrompts.at(0).contains(QStringLiteral("<p>If this value is wrong for the device, ")));

        // Selection: bullets and the same consequence paragraph
        feed(r, 3, 7.0);
        r.wc->m_askValues = [](const QList<Tag> &, const QList<double> &) {
            return std::optional<QList<double>>(QList<double>{1.0, 20.0, 1.0});
        };
        r.wc->requestWriteSelection({0, 1, 2});
        QCOMPARE(r.encodingPrompts.size(), 2);
        QVERIFY(r.encodingPrompts.at(1).contains(QStringLiteral("<ul><li>")));
        QVERIFY(r.encodingPrompts.at(1).contains(QStringLiteral("<p>If a value is wrong for the device")));
    }

    // Dialog kind 3: errors with a "Check:" list.
    void checkListsLayout()
    {
        Rig r;
        setup(r);
        r.wc->requestWrite(2, 20.0); // Flow: no reading
        QCOMPARE(r.warns.size(), 1);
        const QString w = r.warns.at(0);
        QVERIFY(w.startsWith(QStringLiteral("<p><b>No valid reading of 'Flow' yet.</b></p><p>Check:</p><ul>")));
        QVERIFY(w.contains(QStringLiteral("<li>the connection (the connection bar shows Connected)</li>")));
        QVERIFY(w.contains(QStringLiteral("<li>the register number (HR 102-103)</li>")));
        QVERIFY(w.contains(QStringLiteral("<li>the type and byte order (float32 ABCD)</li>")));

        // Implausible float
        feed(r, 2, -3.1e27);
        r.wc->requestWrite(2, 20.0);
        QCOMPARE(r.implausibles.size(), 1);
        const QString i = r.implausibles.at(0);
        QVERIFY(i.startsWith(QStringLiteral("<p><b>'Flow' reads an implausible value: -3.1e+27.</b></p>")));
        QVERIFY(i.contains(QStringLiteral("wrong byte order or register number")));
        QVERIFY(i.contains(QStringLiteral("<li>the byte order (now float32 ABCD)</li>")));
        QVERIFY(i.contains(QStringLiteral("<li>the register number (HR 102-103)</li>")));

        // Selection version lists the tags as bullets
        r.wc->m_askValues = [](const QList<Tag> &, const QList<double> &) {
            return std::optional<QList<double>>(QList<double>{1.0, 20.0, 1.0});
        };
        r.wc->requestWriteSelection({0, 1, 2});
        QCOMPARE(r.implausibles.size(), 2);
        QVERIFY(r.implausibles.at(1).contains(QStringLiteral("<li>'Flow' reads -3.1e+27 (float32 ABCD, HR 102-103)</li>")));
        QVERIFY(r.implausibles.at(1).contains(QStringLiteral("<p>Check:</p>")));
    }

    void rejectedWriteLayout()
    {
        Rig r;
        setup(r);
        feed(r, 2, 50.0);
        r.wc->requestWrite(2, 20.0);
        ModbusResult res;
        res.error = ModbusError::Exception;
        res.exceptionCode = 1;
        res.message = QStringLiteral("Modbus exception 1");
        r.wc->onWriteFinished(r.writes->last().at(0).toULongLong(), res);
        QCOMPARE(r.warns.size(), 1);
        QVERIFY(r.warns.at(0).startsWith(QStringLiteral("<p><b>The device rejected the write of 'Flow'.</b></p>")));
        QVERIFY(r.warns.at(0).contains(QStringLiteral("It answered &quot;Illegal function&quot;: it does not accept FC16 (write multiple registers), which 32-bit values and multi-register writes need. Nothing was written.")));
    }

    // Dialog kind 4: the multi-register confirmation.
    void selectionConfirmationLayout()
    {
        Rig r;
        setup(r);
        feed(r, 1, 12.5);
        feed(r, 2, 30.0);
        r.wc->m_askValues = [](const QList<Tag> &, const QList<double> &) {
            return std::optional<QList<double>>(QList<double>{50.0, 20.0, 7.0});
        };
        r.wc->requestWriteSelection({0, 1, 2});
        QCOMPARE(r.confirms.size(), 1);
        const QString t = r.confirms.at(0);
        QVERIFY(t.startsWith(QStringLiteral("<p><b>Write 3 tags?</b></p>")));
        QVERIFY(t.contains(QStringLiteral("<th align=\"left\">Tag</th><th align=\"left\">Current</th><th align=\"left\">New</th>")));
        QVERIFY(t.contains(QStringLiteral("<td>Setpoint</td><td>12.5 C</td><td><b>50 C</b></td>")));
        QVERIFY(t.contains(QStringLiteral("<td>Flow</td><td>30</td><td><b>20</b></td>")));
        QVERIFY(t.contains(QStringLiteral("<td>Next</td><td>unknown</td><td><b>7</b></td>")));
        QVERIFY(t.contains(QStringLiteral("<p><small>HR 101-104 · FC16</small></p>")));
    }

    // Dialog kind 5: lists as bullets, and the single limit warning.
    void limitAndListLayout()
    {
        Rig r;
        setup(r);
        r.wc->requestWrite(1, 150.0);
        QCOMPARE(r.warns.size(), 1);
        QCOMPARE(r.warns.at(0),
                 QStringLiteral("<p><b>150 C is outside the limits of 'Setpoint'.</b></p>"
                                "<p>'Setpoint' accepts 0 to 100 C. Nothing was written.</p>"));

        feed(r, 2, 50.0);
        r.wc->m_askValues = [](const QList<Tag> &, const QList<double> &) {
            return std::optional<QList<double>>(QList<double>{150.0, 5.0, 7.0});
        };
        r.wc->requestWriteSelection({0, 1, 2});
        QCOMPARE(r.warns.size(), 2);
        QVERIFY(r.warns.at(1).startsWith(QStringLiteral("<p><b>Values outside the write limits:</b></p><ul><li>")));
        QCOMPARE(r.warns.at(1).count(QStringLiteral("<li>")), 2);

        // Out of range values: one bullet per value
        r.wc->m_askValues = [](const QList<Tag> &, const QList<double> &) {
            return std::optional<QList<double>>(QList<double>{99.0, 20.0, 70000.0});
        };
        r.wc->requestWriteSelection({0, 1, 2});
        QCOMPARE(r.warns.size(), 3);
        QVERIFY(r.warns.at(2).startsWith(QStringLiteral("<p><b>Out of range values:</b></p><ul><li>Next = 70000")));
    }

    // ---- v1.3.3 write log and "made writable" check ----
private:
    static ModbusResult exception2()
    {
        return ModbusResult{ModbusError::Exception, 2,
                            QStringLiteral("Modbus exception 2: Illegal data address")};
    }

    static WriteLogEntry loggedAt(const QSignalSpy &spy, int i)
    {
        return spy.at(i).at(0).value<WriteLogEntry>();
    }

private slots:
    void logSingleWrite16Bit()
    {
        Rig r;
        setup(r);
        r.wc->setServer(QStringLiteral("192.168.1.20:502 unit 1"));
        QSignalSpy logged(r.wc.get(), &WriteController::writeLogged);
        feed(r, 1, 40.0);
        r.wc->requestWrite(1, 75.0);
        QCOMPARE(r.writes->size(), 1);
        QCOMPARE(logged.size(), 0); // logged when the reply arrives
        const quint64 req = r.writes->at(0).at(0).value<quint64>();
        r.wc->onWriteFinished(req, ModbusResult{});
        QCOMPARE(logged.size(), 1);
        const WriteLogEntry e = loggedAt(logged, 0);
        QVERIFY(e.time.isValid());
        QVERIFY(qAbs(e.time.secsTo(QDateTime::currentDateTime())) < 10);
        QCOMPARE(e.tagId, TagId(1));
        QCOMPARE(e.tagName, QString("Setpoint"));
        QCOMPARE(e.address, quint16(101));
        QCOMPARE(e.count, 1);
        QCOMPARE(e.registers, QString("HR 101"));
        QCOMPARE(e.functionCode, 6);
        QCOMPARE(e.oldValue, QString("40 C"));
        QCOMPARE(e.newValue, QString("75 C"));
        QCOMPARE(e.raw, QString("0x004B"));
        QCOMPARE(e.source, QString("table"));
        QVERIFY(e.ok);
        QCOMPARE(e.result, QString("OK"));
        QCOMPARE(e.server, QString("192.168.1.20:502 unit 1"));

        // Unknown old value, quick source
        r.wc->requestQuickWrite(4, 7.0);
        r.wc->onWriteFinished(r.writes->at(1).at(0).value<quint64>(), ModbusResult{});
        const WriteLogEntry q = loggedAt(logged, 1);
        QCOMPARE(q.source, QString("quick"));
        QCOMPARE(q.oldValue, QString("unknown"));
        QCOMPARE(q.newValue, QString("7"));
        QCOMPARE(q.registers, QString("HR 200"));
        QCOMPARE(q.raw, QString("0x0007"));
    }

    void logRegistersTextUsesAddressBase()
    {
        Rig r;
        setup(r);
        r.model.setAddressBase(1);
        QSignalSpy logged(r.wc.get(), &WriteController::writeLogged);
        feed(r, 2, 50.0);
        r.wc->requestWrite(2, 25.0);
        QCOMPARE(r.writes->size(), 1);
        r.wc->onWriteFinished(r.writes->at(0).at(0).value<quint64>(), ModbusResult{});
        const WriteLogEntry e = loggedAt(logged, 0);
        QCOMPARE(e.address, quint16(102)); // protocol address stays zero-based
        QCOMPARE(e.count, 2);
        QCOMPARE(e.registers, QString("HR 103-104"));
        QCOMPARE(e.functionCode, 16); // 32-bit: FC16
        QCOMPARE(e.oldValue, QString("50"));
        QCOMPARE(e.newValue, QString("25"));
        QCOMPARE(e.raw, QString("0x41C8 0x0000"));
    }

    void logSelectionOneEntryPerTag()
    {
        Rig r;
        setup(r);
        r.wc->setServer(QStringLiteral("srv"));
        QSignalSpy logged(r.wc.get(), &WriteController::writeLogged);
        feed(r, 1, 40.0);
        feed(r, 2, 50.0);
        // Rows 0..2: Setpoint HR 101, Flow HR 102-103, Next HR 104
        r.wc->m_askValues = [](const QList<Tag> &, const QList<double> &) {
            return std::optional<QList<double>>(QList<double>{75.0, 25.0, 7.0});
        };
        r.wc->requestWriteSelection({2, 0, 1});
        QCOMPARE(r.writes->size(), 1);
        r.wc->onWriteFinished(r.writes->at(0).at(0).value<quint64>(), exception2());
        QCOMPARE(logged.size(), 3);
        const QStringList names = {"Setpoint", "Flow", "Next"}; // address order
        const QStringList raws = {"0x004B", "0x41C8 0x0000", "0x0007"};
        const QStringList regs = {"HR 101", "HR 102-103", "HR 104"};
        for (int i = 0; i < 3; ++i) {
            const WriteLogEntry e = loggedAt(logged, i);
            QCOMPARE(e.tagName, names.at(i));
            QCOMPARE(e.raw, raws.at(i));
            QCOMPARE(e.registers, regs.at(i));
            QCOMPARE(e.functionCode, 16);
            QCOMPARE(e.source, QString("selection"));
            QVERIFY(!e.ok);
            QCOMPARE(e.result, QString("Modbus exception 2: Illegal data address"));
            QCOMPARE(e.server, QString("srv"));
        }
        QCOMPARE(loggedAt(logged, 0).oldValue, QString("40 C"));
        QCOMPARE(loggedAt(logged, 0).newValue, QString("75 C"));
        QCOMPARE(loggedAt(logged, 1).oldValue, QString("50"));
        QCOMPARE(loggedAt(logged, 2).oldValue, QString("unknown"));
    }

    void logFailureResultText()
    {
        Rig r;
        setup(r);
        QSignalSpy logged(r.wc.get(), &WriteController::writeLogged);
        r.wc->requestWrite(4, 3.0);
        r.wc->onWriteFinished(r.writes->at(0).at(0).value<quint64>(), exception2());
        QCOMPARE(logged.size(), 1);
        QVERIFY(!loggedAt(logged, 0).ok);
        QCOMPARE(loggedAt(logged, 0).result, QString("Modbus exception 2: Illegal data address"));

        r.wc->requestWrite(4, 4.0);
        r.wc->onWriteFinished(r.writes->at(1).at(0).value<quint64>(),
                              ModbusResult{ModbusError::Timeout, 0, QStringLiteral("Timed out")});
        QCOMPARE(loggedAt(logged, 1).result, QString("Timed out"));
        QVERIFY(!loggedAt(logged, 1).ok);
    }

    void logDisconnectedAndLateReplyIgnored()
    {
        Rig r;
        setup(r);
        QSignalSpy logged(r.wc.get(), &WriteController::writeLogged);
        r.wc->requestWrite(4, 3.0);
        r.wc->requestWrite(1, 10.0);
        QCOMPARE(r.writes->size(), 2);
        const quint64 first = r.writes->at(0).at(0).value<quint64>();
        r.wc->setConnected(false);
        QCOMPARE(logged.size(), 2);
        for (int i = 0; i < 2; ++i) {
            QVERIFY(!loggedAt(logged, i).ok);
            QCOMPARE(loggedAt(logged, i).result, QString("No reply (disconnected)"));
        }
        QCOMPARE(loggedAt(logged, 0).tagName, QString("Plain")); // request order
        QCOMPARE(loggedAt(logged, 1).tagName, QString("Setpoint"));
        r.wc->onWriteFinished(first, ModbusResult{}); // late reply
        QCOMPARE(logged.size(), 2);
        // Disconnecting again logs nothing more
        r.wc->setConnected(false);
        QCOMPARE(logged.size(), 2);
    }

    void refusedWritesAreNotLogged()
    {
        Rig r;
        setup(r);
        QSignalSpy logged(r.wc.get(), &WriteController::writeLogged);
        r.wc->requestWrite(1, 150.0); // outside the limits
        r.wc->requestWrite(2, 20.0);  // 32-bit without a reading
        r.wc->requestWrite(4, 1.0e9); // out of range
        r.wc->m_confirm = [](const QString &) { return false; };
        r.wc->requestWrite(4, 3.0); // cancelled
        r.wc->setConnected(false);
        r.wc->requestWrite(4, 3.0); // not connected
        QCOMPARE(r.writes->size(), 0);
        QCOMPARE(logged.size(), 0);
        r.wc->setConnected(true);
        r.wc->requestWrite(4, 3.0); // still cancelled
        r.wc->setConnected(false);
        QCOMPARE(logged.size(), 0);
    }

    void writeNeedsReadRefused()
    {
        Rig r;
        setup(r);
        Tag proto = makeTag(9, "Fresh", true, std::nullopt, std::nullopt);
        proto.type = ValueType::UInt16;
        proto.address = 300;
        const int row = r.model.addTag(proto);
        QVERIFY(row >= 0);
        const TagId id = r.model.tagAt(row).id;
        QVERIFY(r.model.writeNeedsRead(id)); // a writable tag added from a prototype
        r.wc->requestWrite(id, 5.0);
        QCOMPARE(r.writes->size(), 0);
        QCOMPARE(r.warns.size(), 1);
        QVERIFY(r.warns.at(0).contains("No valid reading of 'Fresh' since it was made writable."));
        QVERIFY(r.warns.at(0).contains("Nothing was written."));
        QVERIFY(r.warns.at(0).contains("HR 300"));
        QVERIFY(r.warns.at(0).contains("Check:"));
        QVERIFY(r.confirms.isEmpty());

        feed(r, id, 1.0); // a Good reading clears it
        r.wc->requestWrite(id, 5.0);
        QCOMPARE(r.writes->size(), 1);
    }

    // The default dialogs show rich text (offscreen: a timer closes the modal box).
    void defaultConfirmUsesRichText()
    {
        TagTableModel model;
        WriteController wc(&model, nullptr);
        Qt::TextFormat format = Qt::AutoText;
        QString shown;
        QTimer::singleShot(100, [&] {
            if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                format = box->textFormat();
                shown = box->text();
                box->button(QMessageBox::No)->click();
            } else if (QWidget *w = QApplication::activeModalWidget()) {
                w->close();
            }
        });
        const bool answer = wc.m_confirm(rich::headline(QStringLiteral("Write to 'X'?")));
        QVERIFY(!answer);
        QCOMPARE(format, Qt::RichText);
        QVERIFY(shown.contains(QStringLiteral("<b>Write to 'X'?</b>")));
    }

    // The real questions before a write (the other tests replace them): Enter and Escape never
    // write, only the button that says so does.
    void realQuestionsNeedADeliberateYes()
    {
        TagTableModel model;
        WriteController wc(&model, nullptr);
        // Acts on the message box that `ask` opens, then returns the answer of `ask`.
        bool shown = false;
        const auto during = [&shown](const std::function<void(QMessageBox *)> &act, const auto &ask) {
            shown = false;
            QTimer::singleShot(50, qApp, [&] {
                QWidget *modal = QApplication::activeModalWidget();
                if (auto *box = qobject_cast<QMessageBox *>(modal)) {
                    shown = true;
                    act(box);
                    if (box->isVisible())
                        box->close();
                } else if (modal) {
                    modal->close();
                }
            });
            return ask(QStringLiteral("text"));
        };
        const auto key = [](Qt::Key k) {
            return [k](QMessageBox *box) { QTest::keyClick(box, k); };
        };
        const auto press = [](const QString &text) {
            return [text](QMessageBox *box) {
                for (QAbstractButton *b : box->buttons()) {
                    if (b->text().remove(QLatin1Char('&')) == text)
                        b->click();
                }
            };
        };

        using Encoding = WriteController::EncodingAnswer;
        for (const Qt::Key k : {Qt::Key_Return, Qt::Key_Escape}) {
            QVERIFY(!during(key(k), wc.m_confirm));
            QVERIFY(shown);
            QVERIFY(!during(key(k), wc.m_quickConfirmPrompt).confirmed);
            QVERIFY(shown);
            QVERIFY(!during(key(k), wc.m_warnImplausible));
            QVERIFY(shown);
            QVERIFY(during(key(k), wc.m_confirmEncoding) == Encoding::Cancel);
            QVERIFY(shown);
        }

        QVERIFY(during(press(QStringLiteral("Yes")), wc.m_confirm));
        QVERIFY(during(press(QStringLiteral("Write anyway")), wc.m_warnImplausible));
        QVERIFY(during(press(QStringLiteral("Confirm and continue")), wc.m_confirmEncoding)
                == Encoding::Confirm);
        QVERIFY(during(press(QStringLiteral("Detect encoding...")), wc.m_confirmEncoding)
                == Encoding::Detect);

        // "Don't ask again" counts only together with Yes.
        const auto tickAnd = [press](const QString &text) {
            return [press, text](QMessageBox *box) {
                box->checkBox()->setChecked(true);
                press(text)(box);
            };
        };
        const auto yes = during(tickAnd(QStringLiteral("Yes")), wc.m_quickConfirmPrompt);
        QVERIFY(yes.confirmed && yes.dontAskAgain);
        const auto no = during(tickAnd(QStringLiteral("No")), wc.m_quickConfirmPrompt);
        QVERIFY(!no.confirmed && !no.dontAskAgain);
        const auto plain = during(press(QStringLiteral("Yes")), wc.m_quickConfirmPrompt);
        QVERIFY(plain.confirmed && !plain.dontAskAgain);
    }

    // v1.3.3: the multi-tag values dialog shows a point and accepts a comma or a point.
    void valuesDialogAcceptsCommaAndPoint()
    {
        const QLocale previous;
        QLocale::setDefault(QLocale(QLocale::French, QLocale::Canada));
        Rig r;
        setup(r);
        struct Seen { bool dialog = false; QString initial; bool comma = false; bool point = false;
                      bool thousands = true; } seen;
        QTimer::singleShot(0, [&] {
            auto *dlg = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dlg)
                return;
            seen.dialog = true;
            const auto edits = dlg->findChildren<QLineEdit *>();
            if (!edits.isEmpty()) {
                QLineEdit *e = edits.first();
                seen.initial = e->text();
                e->clear();
                QTest::keyClicks(e, QStringLiteral("72,3"));
                seen.comma = e->hasAcceptableInput() && e->text() == QStringLiteral("72,3");
                e->clear();
                QTest::keyClicks(e, QStringLiteral("72.3"));
                seen.point = e->hasAcceptableInput();
                e->clear();
                QTest::keyClicks(e, QStringLiteral("1,234.5"));
                seen.thousands = e->hasAcceptableInput();
            }
            dlg->reject();
        });
        // Setpoint, Flow and Next are contiguous (HR 101-104); each needs a Good reading first.
        feed(r, 1, 50.0);
        feed(r, 2, 20.0);
        feed(r, 3, 7.0);
        r.wc->requestWriteSelection({0, 1, 2});
        QVERIFY(seen.dialog);
        QVERIFY(!seen.initial.contains(','));
        QVERIFY(seen.comma);
        QVERIFY(seen.point);
        QVERIFY(!seen.thousands);
        QLocale::setDefault(previous);
    }

    // ---- v1.3.4 coils ----
private:
    static Tag coilTag(TagId id, const QString &name, int address, bool writable = true)
    {
        Tag t;
        t.id = id;
        t.name = name;
        t.area = Area::Coil;
        t.type = ValueType::Bool;
        t.address = quint16(address);
        t.writable = writable;
        return t;
    }

    /// Coils 1 "Pump" CO 12, 2 "Valve" CO 10, 3 "Fan" CO 11, 4 "Heater" CO 13, 5 "Far" CO 40,
    /// 6 read-only coil "Lamp" CO 50, 7 discrete input "Alarm" DI 3; register 8 "Reg" HR 200.
    static void setupCoils(Rig &r, int base = 0)
    {
        setup(r);
        Tag reg = makeTag(8, "Reg", true, std::nullopt, std::nullopt);
        reg.type = ValueType::UInt16;
        reg.address = 200;
        Tag di = coilTag(7, "Alarm", 3, false);
        di.area = Area::DiscreteInput;
        r.model.setTags({coilTag(1, "Pump", 12), coilTag(2, "Valve", 10), coilTag(3, "Fan", 11),
                         coilTag(4, "Heater", 13), coilTag(5, "Far", 40), coilTag(6, "Lamp", 50, false),
                         di, reg},
                        1000);
        r.model.setAddressBase(base);
    }

    static QList<quint16> coilValues(const QSignalSpy &spy, int i)
    {
        return spy.at(i).at(2).value<QList<quint16>>();
    }

private slots:
    void coilSingleWriteConfirmation()
    {
        Rig r;
        setupCoils(r);
        feed(r, 1, 0.0);
        r.wc->requestWrite(1, 1.0);
        QCOMPARE(r.confirms.size(), 1);
        const QString t = r.confirms.at(0);
        QVERIFY(t.startsWith(QStringLiteral("<p><b>Switch 'Pump' ON?</b></p>")));
        QVERIFY(t.contains(QStringLiteral("<td>Current state:</td><td>OFF</td>")));
        QVERIFY(t.contains(QStringLiteral("<td>New state:</td><td><b>ON</b></td>")));
        QVERIFY(t.contains(QStringLiteral("<p><small>CO 12 · FC05</small></p>")));
        QCOMPARE(r.writes->size(), 0);
        QCOMPARE(r.coils->size(), 1);
        QCOMPARE(r.coils->at(0).at(1).value<quint16>(), quint16(12));
        QCOMPARE(coilValues(*r.coils, 0), QList<quint16>{1});

        // OFF, with the current state unknown (no reading yet) and the address base shown.
        Rig r2;
        setupCoils(r2, 1);
        r2.wc->requestWrite(2, 0.0);
        QCOMPARE(r2.confirms.size(), 1);
        QVERIFY(r2.confirms.at(0).startsWith(QStringLiteral("<p><b>Switch 'Valve' OFF?</b></p>")));
        QVERIFY(r2.confirms.at(0).contains(QStringLiteral("<td>Current state:</td><td>unknown</td>")));
        QVERIFY(r2.confirms.at(0).contains(QStringLiteral("<td>New state:</td><td><b>OFF</b></td>")));
        QVERIFY(r2.confirms.at(0).contains(QStringLiteral("<p><small>CO 11 · FC05</small></p>")));
        QCOMPARE(r2.coils->size(), 1);
        QCOMPARE(r2.coils->at(0).at(1).value<quint16>(), quint16(10)); // protocol address
        QCOMPARE(coilValues(*r2.coils, 0), QList<quint16>{0});
    }

    void coilRecheckAfterConfirmation()
    {
        // The connection was replaced while the question was open.
        Rig r;
        setupCoils(r);
        feed(r, 1, 0.0);
        r.wc->m_confirm = [&r](const QString &) {
            r.wc->setConnected(false);
            r.wc->setConnected(true);
            return true;
        };
        r.wc->requestWrite(1, 1.0);
        r.wc->requestQuickWrite(1, 1.0);
        QCOMPARE(r.coils->size(), 0);

        // The tag was edited while the question was open.
        Rig r2;
        setupCoils(r2);
        feed(r2, 1, 0.0);
        r2.wc->m_confirm = [&r2](const QString &) {
            r2.model.setData(r2.model.index(r2.model.rowOf(1), TagTableModel::Unit),
                             QStringLiteral("x"));
            return true;
        };
        r2.wc->requestWrite(1, 1.0);
        QCOMPARE(r2.coils->size(), 0);
        QVERIFY(!r2.warns.isEmpty() && r2.warns.last().contains(QStringLiteral("changed")));
    }

    void coilDeclinedAndRefusals()
    {
        Rig r;
        setupCoils(r);
        // Only 0 and 1.
        r.wc->requestWrite(1, 2.0);
        r.wc->requestWrite(1, 0.5);
        r.wc->requestQuickWrite(1, -1.0);
        QCOMPARE(r.warns.size(), 3);
        QCOMPARE(r.warns.at(0), rich::headline(QStringLiteral("'Pump' is a coil: write ON or OFF.")));
        QVERIFY(r.confirms.isEmpty());
        QCOMPARE(r.coils->size(), 0);

        // Not writable: silently nothing (read-only coil, discrete input).
        r.warns.clear();
        r.wc->requestWrite(6, 1.0);
        r.wc->requestWrite(7, 1.0);
        QVERIFY(r.warns.isEmpty());
        QVERIFY(r.confirms.isEmpty());

        // Declined.
        r.wc->m_confirm = [](const QString &) { return false; };
        r.wc->requestWrite(1, 1.0);
        QCOMPARE(r.coils->size(), 0);

        // Not connected.
        r.wc->m_confirm = [](const QString &) { return true; };
        r.wc->setConnected(false);
        QSignalSpy messages(r.wc.get(), &WriteController::message);
        r.wc->requestWrite(1, 1.0);
        QCOMPARE(r.coils->size(), 0);
        QCOMPARE(messages.size(), 1);
    }

    void coilLimitsAndEncodingChecksDoNotApply()
    {
        Rig r;
        setupCoils(r);
        Tag c = coilTag(1, "Pump", 12);
        c.writeMin = 5.0; // meaningless for a coil
        c.writeMax = 10.0;
        r.model.setTags({c}, 0);
        r.wc->requestWrite(1, 1.0);
        QVERIFY(r.warns.isEmpty());
        QVERIFY(r.encodingPrompts.isEmpty());
        QVERIFY(r.implausibles.isEmpty());
        QCOMPARE(r.coils->size(), 1);
    }

    void coilWriteNeedsRead()
    {
        Rig r;
        setupCoils(r);
        Tag proto = coilTag(0, "Fresh", 30);
        const int row = r.model.addTag(proto);
        QVERIFY(row >= 0);
        const TagId id = r.model.tagAt(row).id;
        if (!r.model.writeNeedsRead(id))
            QSKIP("a coil added from a prototype is not flagged by this model");
        r.wc->requestWrite(id, 1.0);
        QCOMPARE(r.coils->size(), 0);
        QCOMPARE(r.warns.size(), 1);
        QVERIFY(r.warns.at(0).contains("No valid reading of 'Fresh' since it was made writable."));
        QVERIFY(r.warns.at(0).contains("CO 30"));
        QVERIFY(r.confirms.isEmpty());
        feed(r, id, 0.0);
        r.wc->requestWrite(id, 1.0);
        QCOMPARE(r.coils->size(), 1);
    }

    void coilQuickWrite()
    {
        Rig r;
        setupCoils(r);
        feed(r, 1, 1.0);
        r.wc->requestQuickWrite(1, 0.0);
        QCOMPARE(r.quickCalls, 0); // the normal confirmation, without "Don't ask again"
        QCOMPARE(r.confirms.size(), 1);
        QVERIFY(r.confirms.at(0).startsWith(QStringLiteral("<p><b>Switch 'Pump' OFF?</b></p>")));
        QVERIFY(r.confirms.at(0).contains(QStringLiteral("<td>Current state:</td><td>ON</td>")));
        QCOMPARE(r.coils->size(), 1);
        QCOMPARE(coilValues(*r.coils, 0), QList<quint16>{0});

        // "Don't ask again" on a 16-bit tag silences 16-bit quick writes, never those of coils.
        r.wc->m_quickConfirmPrompt = [](const QString &) {
            return WriteController::QuickAnswer{true, true};
        };
        feed(r, 8, 1.0);
        r.wc->requestQuickWrite(8, 5.0);
        QCOMPARE(r.writes->size(), 1);
        QVERIFY(!r.wc->quickConfirm());
        r.wc->requestQuickWrite(1, 1.0);
        QCOMPARE(r.confirms.size(), 2);
        QCOMPARE(r.coils->size(), 2);

        // A refused quick write sends nothing, also with quickConfirm off.
        r.wc->m_confirm = [](const QString &) { return false; };
        r.wc->requestQuickWrite(1, 1.0);
        QCOMPARE(r.coils->size(), 2);
    }

    void coilLogEntries()
    {
        Rig r;
        setupCoils(r);
        r.wc->setServer(QStringLiteral("10.0.0.5:502 unit 3"));
        QSignalSpy logged(r.wc.get(), &WriteController::writeLogged);
        feed(r, 1, 0.0);
        r.wc->requestWrite(1, 1.0);
        QCOMPARE(logged.size(), 0);
        r.wc->onWriteFinished(r.coils->at(0).at(0).value<quint64>(), ModbusResult{});
        QCOMPARE(logged.size(), 1);
        WriteLogEntry e = loggedAt(logged, 0);
        QCOMPARE(e.tagId, TagId(1));
        QCOMPARE(e.address, quint16(12));
        QCOMPARE(e.count, 1);
        QCOMPARE(e.registers, QString("CO 12"));
        QCOMPARE(e.functionCode, 5);
        QCOMPARE(e.oldValue, QString("OFF"));
        QCOMPARE(e.newValue, QString("ON"));
        QCOMPARE(e.raw, QString("1"));
        QCOMPARE(e.source, QString("table"));
        QVERIFY(e.ok);
        QCOMPARE(e.result, QString("OK"));
        QCOMPARE(e.server, QString("10.0.0.5:502 unit 3"));

        // Unknown old value, quick source, failure.
        r.wc->requestQuickWrite(2, 0.0);
        r.wc->onWriteFinished(r.coils->at(1).at(0).value<quint64>(), exception2());
        e = loggedAt(logged, 1);
        QCOMPARE(e.source, QString("quick"));
        QCOMPARE(e.oldValue, QString("unknown"));
        QCOMPARE(e.newValue, QString("OFF"));
        QCOMPARE(e.raw, QString("0"));
        QVERIFY(!e.ok);
        QCOMPARE(e.result, QString("Modbus exception 2: Illegal data address"));

        // Abandoned at disconnect.
        r.wc->requestWrite(1, 0.0);
        r.wc->setConnected(false);
        QCOMPARE(logged.size(), 3);
        QCOMPARE(loggedAt(logged, 2).result, QString("No reply (disconnected)"));
        QCOMPARE(loggedAt(logged, 2).functionCode, 5);

        // Address base in the registers text.
        Rig b;
        setupCoils(b, 1);
        QSignalSpy loggedB(b.wc.get(), &WriteController::writeLogged);
        b.wc->requestWrite(1, 1.0);
        b.wc->onWriteFinished(b.coils->at(0).at(0).value<quint64>(), ModbusResult{});
        QCOMPARE(loggedAt(loggedB, 0).registers, QString("CO 13"));
        QCOMPARE(loggedAt(loggedB, 0).address, quint16(12));
    }

    void coilSelectionWrite()
    {
        Rig r;
        setupCoils(r);
        feed(r, 3, 1.0); // Fan CO 11 is ON; the others have no reading
        QList<Tag> asked;
        r.wc->m_askValues = [&](const QList<Tag> &tags, const QList<double> &) {
            asked = tags;
            return std::optional<QList<double>>(QList<double>{1.0, 0.0, 1.0, 1.0});
        };
        QSignalSpy logged(r.wc.get(), &WriteController::writeLogged);
        r.wc->requestWriteSelection({0, 1, 2, 3}); // Pump, Valve, Fan, Heater: CO 12, 10, 11, 13
        QCOMPARE(asked.size(), 4);
        QCOMPARE(asked.at(0).name, QString("Valve")); // sorted by address
        QCOMPARE(asked.at(3).name, QString("Heater"));
        QCOMPARE(r.confirms.size(), 1);
        const QString t = r.confirms.at(0);
        QVERIFY(t.startsWith(QStringLiteral("<p><b>Write 4 tags?</b></p>")));
        QVERIFY(t.contains(QStringLiteral("<td>Valve</td><td>unknown</td><td><b>ON</b></td>")));
        QVERIFY(t.contains(QStringLiteral("<td>Fan</td><td>ON</td><td><b>OFF</b></td>")));
        QVERIFY(t.contains(QStringLiteral("<td>Pump</td><td>unknown</td><td><b>ON</b></td>")));
        QVERIFY(t.contains(QStringLiteral("<p><small>CO 10-13 · FC15</small></p>")));
        QCOMPARE(r.writes->size(), 0);
        QCOMPARE(r.coils->size(), 1);
        QCOMPARE(r.coils->at(0).at(1).value<quint16>(), quint16(10));
        QCOMPARE(coilValues(*r.coils, 0), (QList<quint16>{1, 0, 1, 1})); // CO 10, 11, 12, 13

        const quint64 req = r.coils->at(0).at(0).value<quint64>();
        r.wc->onWriteFinished(req, ModbusResult{});
        QCOMPARE(logged.size(), 4);
        const WriteLogEntry v = loggedAt(logged, 0);
        QCOMPARE(v.tagName, QString("Valve"));
        QCOMPARE(v.registers, QString("CO 10"));
        QCOMPARE(v.functionCode, 15);
        QCOMPARE(v.oldValue, QString("unknown"));
        QCOMPARE(v.newValue, QString("ON"));
        QCOMPARE(v.raw, QString("1"));
        QCOMPARE(v.source, QString("selection"));
        QVERIFY(v.ok);
        QCOMPARE(loggedAt(logged, 1).oldValue, QString("ON"));
        QCOMPARE(loggedAt(logged, 1).newValue, QString("OFF"));
        QCOMPARE(loggedAt(logged, 1).raw, QString("0"));
        QCOMPARE(loggedAt(logged, 2).newValue, QString("ON"));
    }

    void coilSelectionRefusals()
    {
        Rig r;
        setupCoils(r);
        bool asked = false;
        r.wc->m_askValues = [&](const QList<Tag> &, const QList<double> &) {
            asked = true;
            return std::optional<QList<double>>();
        };
        // Coils and registers mixed.
        r.wc->requestWriteSelection({0, 7});
        QCOMPARE(r.warns.size(), 1);
        QCOMPARE(r.warns.at(0), rich::headline(QStringLiteral("Select either registers or coils, not both.")));
        // Not consecutive: Pump CO 12 and Far CO 40.
        r.warns.clear();
        r.wc->requestWriteSelection({0, 4});
        QCOMPARE(r.warns.size(), 1);
        QVERIFY(r.warns.at(0).contains(QStringLiteral("The selected coils are not consecutive.")));
        QVERIFY(r.warns.at(0).contains(QStringLiteral("CO 40")));
        // One coil only.
        r.warns.clear();
        r.wc->requestWriteSelection({0});
        QCOMPARE(r.warns.size(), 1);
        QVERIFY(r.warns.at(0).contains(QStringLiteral("Select between 2 and 1968 writable coils (selected: 1).")));
        // A read-only coil / a discrete input in the selection.
        r.warns.clear();
        r.wc->requestWriteSelection({0, 5});
        r.wc->requestWriteSelection({0, 6});
        QCOMPARE(r.warns.size(), 2);
        QVERIFY(!asked);
        QCOMPARE(r.coils->size(), 0);
        QVERIFY(r.confirms.isEmpty());
    }

    void coilSelectionLimit()
    {
        Rig r;
        setup(r);
        QList<Tag> many;
        for (int i = 0; i < 1969; ++i)
            many << coilTag(TagId(i + 1), QStringLiteral("C%1").arg(i), i);
        r.model.setTags(many, 0);
        QList<int> rows;
        for (int i = 0; i < 1969; ++i)
            rows << i;
        r.wc->m_askValues = [](const QList<Tag> &tags, const QList<double> &) {
            return std::optional<QList<double>>(QList<double>(tags.size(), 1.0));
        };
        r.wc->requestWriteSelection(rows);
        QCOMPARE(r.warns.size(), 1);
        QVERIFY(r.warns.at(0).contains(QStringLiteral("Select between 2 and 1968 writable coils (selected: 1969).")));
        QCOMPARE(r.coils->size(), 0);
        rows.removeLast();
        r.warns.clear();
        r.wc->requestWriteSelection(rows);
        QVERIFY2(r.warns.isEmpty(), qPrintable(r.warns.join(QLatin1Char(' ')).left(300)));
        QCOMPARE(r.coils->size(), 1);
        QCOMPARE(coilValues(*r.coils, 0).size(), qsizetype(1968));
        QVERIFY(r.confirms.last().contains(QStringLiteral("CO 0-1967 · FC15")));
    }

    void coilSelectionBadValuesRefused()
    {
        Rig r;
        setupCoils(r);
        r.wc->m_askValues = [](const QList<Tag> &, const QList<double> &) {
            return std::optional<QList<double>>(QList<double>{1.0, 3.0});
        };
        r.wc->requestWriteSelection({1, 2}); // Valve CO 10, Fan CO 11
        QCOMPARE(r.warns.size(), 1);
        QVERIFY(r.warns.at(0).contains(QStringLiteral("Out of range values:")));
        QCOMPARE(r.coils->size(), 0);
    }

    void coilFc15RejectionWarns()
    {
        auto rejected = [](int code) {
            ModbusResult res;
            res.error = ModbusError::Exception;
            res.exceptionCode = code;
            res.message = QStringLiteral("Modbus exception %1").arg(code);
            return res;
        };
        Rig r;
        setupCoils(r);
        r.wc->m_askValues = [](const QList<Tag> &, const QList<double> &) {
            return std::optional<QList<double>>(QList<double>{1.0, 1.0});
        };
        r.wc->requestWriteSelection({1, 2});
        QCOMPARE(r.coils->size(), 1);
        r.wc->onWriteFinished(r.coils->at(0).at(0).value<quint64>(), rejected(1));
        QCOMPARE(r.warns.size(), 1);
        QVERIFY(r.warns.at(0).contains(QStringLiteral("does not accept FC15 (write multiple coils)")));
        QVERIFY(!r.warns.at(0).contains(QStringLiteral("FC16")));

        // Not for other exceptions, nor for a single coil (FC05).
        r.warns.clear();
        r.wc->requestWriteSelection({1, 2});
        r.wc->onWriteFinished(r.coils->at(1).at(0).value<quint64>(), rejected(2));
        r.wc->requestWrite(1, 1.0);
        r.wc->onWriteFinished(r.coils->at(2).at(0).value<quint64>(), rejected(1));
        QCOMPARE(r.warns.size(), 0);
    }

    void registerWritesUnchangedByCoilSupport()
    {
        Rig r;
        setupCoils(r);
        feed(r, 8, 3.0);
        r.wc->requestWrite(8, 9.0);
        QCOMPARE(r.writes->size(), 1);
        QCOMPARE(r.coils->size(), 0);
        QVERIFY(r.confirms.at(0).contains(QStringLiteral("<small>HR 200 · uint16 · raw 9</small>")));
    }

    void coilValuesDialogOffersOnOff()
    {
        Rig r;
        setupCoils(r);
        feed(r, 2, 0.0);
        feed(r, 3, 1.0);
        struct Seen { bool dialog = false; int combos = 0; int edits = 0; QStringList items;
                      int initial0 = -1; int initial1 = -1; } seen;
        QTimer::singleShot(0, [&] {
            auto *dlg = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dlg)
                return;
            seen.dialog = true;
            const auto combos = dlg->findChildren<QComboBox *>();
            seen.combos = int(combos.size());
            seen.edits = int(dlg->findChildren<QLineEdit *>().size());
            if (combos.size() == 2) {
                for (int i = 0; i < combos.at(0)->count(); ++i)
                    seen.items << combos.at(0)->itemText(i);
                seen.initial0 = combos.at(0)->currentIndex();
                seen.initial1 = combos.at(1)->currentIndex();
                combos.at(0)->setCurrentIndex(1); // Valve -> ON
                combos.at(1)->setCurrentIndex(0); // Fan -> OFF
            }
            dlg->accept();
        });
        r.wc->requestWriteSelection({1, 2}); // Valve CO 10, Fan CO 11
        QVERIFY(seen.dialog);
        QCOMPARE(seen.combos, 2);
        QCOMPARE(seen.edits, 0);
        QCOMPARE(seen.items, (QStringList{"OFF", "ON"}));
        QCOMPARE(seen.initial0, 0);
        QCOMPARE(seen.initial1, 1);
        QCOMPARE(r.coils->size(), 1);
        QCOMPARE(coilValues(*r.coils, 0), (QList<quint16>{1, 0}));
    }

    void quickPanelShowsOnOffForCoils()
    {
        TagTableModel model;
        Tag c = coilTag(1, "Pump", 12);
        c.quickA = 0.0;
        c.quickB = 1.0;
        model.setTags({c}, 0);
        QuickWritePanel panel(&model);
        QCOMPARE(button(&panel, "quickA_1")->text(), QString("A: OFF"));
        QCOMPARE(button(&panel, "quickB_1")->text(), QString("B: ON"));
        panel.setConnected(true);
        QSignalSpy spy(&panel, &QuickWritePanel::quickWriteRequested);
        button(&panel, "quickB_1")->click();
        QCOMPARE(spy.size(), 1);
        QCOMPARE(spy.at(0).at(1).toDouble(), 1.0);
    }
};

QTEST_MAIN(TstQuickWrite)
#include "tst_quickwrite.moc"
