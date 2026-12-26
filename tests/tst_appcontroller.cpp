#include "AddTagDialog.h"
#include "AnalysisPanel.h"
#include "AppController.h"
#include "DocsLinks.h"
#include "Language.h"
#include "ConnectionBar.h"
#include "CursorPanel.h"
#include "EncodingDialog.h"
#include "EncodingMonitor.h"
#include "MainWindow.h"
#include "MetaTypes.h"
#include "ModbusConnection.h"
#include "PlotCursors.h"
#include "ProjectIO.h"
#include "RecentList.h"
#include "QuickWritePanel.h"
#include "Recorder.h"
#include "RecoveryStore.h"
#include "RegisterExplorer.h"
#include "SessionIO.h"
#include "SimulationCatalog.h"
#include "SimulationDialog.h"
#include "SimulatorLauncher.h"
#include "TagTableModel.h"
#include "TagTableWidget.h"
#include "StepAssistant.h"
#include "TracePanel.h"
#include "TrendPlot.h"
#include "WriteController.h"
#include "WriteLogPanel.h"
#include "support/TestSettings.h"

#include <qwt_plot.h>
#include <qwt_plot_curve.h>
#include <qwt_plot_item.h>

#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QLocale>
#include <QMenuBar>
#include <QScopeGuard>
#include <QUrl>
#include <QDialog>
#include <QDockWidget>
#include <QLabel>
#include <QElapsedTimer>
#include <QFile>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QMenu>
#include <QProcess>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QSignalSpy>
#include <QSpinBox>
#include <QStatusBar>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QToolButton>
#include <QTableWidget>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QtTest>
#include <qt_windows.h>

#include <cmath>
#include <functional>
#include <memory>

using namespace mb;

namespace {

/// Starts modbus_test_server on an OS-chosen port and waits for the LISTENING line
/// (same pattern as tst_integration.cpp).
class ServerProcess
{
public:
    ~ServerProcess() { stop(); }

    bool start(const QStringList &extraArgs = {})
    {
        stop();
        m_log.clear();
        m_buffer.clear();
        m_port = 0;
        const QStringList args = QStringList{QStringLiteral("--host"), QStringLiteral("127.0.0.1"),
                                             QStringLiteral("--port"), QStringLiteral("0")}
                                 + extraArgs;
        m_proc.setProcessChannelMode(QProcess::MergedChannels);
        m_proc.start(QStringLiteral(MC_TEST_SERVER_PATH), args);
        if (!m_proc.waitForStarted(10000)) {
            m_log += QStringLiteral("failed to start: %1\n").arg(m_proc.errorString());
            return false;
        }
        static const QRegularExpression re(QStringLiteral("^LISTENING (\\d+)\\s*$"),
                                           QRegularExpression::MultilineOption);
        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < 10000) {
            m_proc.waitForReadyRead(200);
            const QString chunk = QString::fromLocal8Bit(m_proc.readAll());
            m_log += chunk;
            m_buffer += chunk;
            const auto m = re.match(m_buffer);
            if (m.hasMatch()) {
                m_port = static_cast<quint16>(m.captured(1).toUInt());
                return true;
            }
            if (m_proc.state() == QProcess::NotRunning)
                break;
        }
        return false;
    }

    void stop()
    {
        if (m_proc.state() != QProcess::NotRunning) {
            m_proc.kill();
            m_proc.waitForFinished(5000);
        }
        if (m_proc.isOpen())
            m_log += QString::fromLocal8Bit(m_proc.readAll());
        m_port = 0;
    }

    quint16 port() const { return m_port; }
    QString log() const { return m_log; }

private:
    QProcess m_proc;
    QString m_log;
    QString m_buffer;
    quint16 m_port = 0;
};

int pointsIn(QwtPlot *plot)
{
    int n = 0;
    const QwtPlotItemList items = plot->itemList(QwtPlotItem::Rtti_PlotCurve);
    for (QwtPlotItem *item : items)
        n += static_cast<int>(static_cast<QwtPlotCurve *>(item)->dataSize());
    return n;
}

TagSample sampleOf(TagId id, double value)
{
    TagSample s;
    s.tagId = id;
    s.raw = static_cast<quint32>(static_cast<qint32>(value)) & 0xFFFFu;
    s.value = value;
    s.quality = Quality::Good;
    return s;
}

/// Stands in for the Loop Simulator launcher: never starts a process.
class FakeSimulatorLauncher : public SimulatorLauncher
{
public:
    struct Start {
        QString program;
        QStringList arguments;
        quint16 port = 0;
    };

    bool isRunning() const override { return running; }
    bool isPortOpen(quint16) const override { return portOpen; }
    void start(const QString &program, const QStringList &arguments, quint16 port) override
    {
        calls << QStringLiteral("start");
        starts << Start{program, arguments, port};
        running = true;
    }
    void stop() override
    {
        calls << QStringLiteral("stop");
        running = false;
    }

    bool running = false;
    bool portOpen = false;
    QStringList calls;
    QList<Start> starts;
};

} // namespace

class TstAppController : public QObject
{
    Q_OBJECT

    using CC = AppController::ContinueChoice;
    using RC = AppController::RecoveryChoice;

    // ---- fixture -------------------------------------------------------------------------

    /// Everything the replaced dialog seams saw or still have to answer.
    struct Seams {
        QList<QMessageBox::StandardButton> answers; ///< AppController::question
        QStringList questions;
        QStringList warnings;                       ///< AppController::warning
        QStringList informations;                   ///< AppController::information
        QStringList saveNames;                      ///< saveFileName answers ("" = cancel)
        QStringList openNames;
        QStringList saveCaptions;
        QStringList openCaptions;
        QStringList openDirs;
        QStringList openFilters;
        QList<CC> continueChoices;
        std::function<void(QDialog &)> onExec;
        int execCount = 0;

        QList<bool> confirms;                       ///< WriteController::m_confirm
        QStringList confirmTexts;
        QStringList writeWarnings;                  ///< WriteController::m_warn
        QList<WriteController::QuickAnswer> quickAnswers;
        QList<bool> implausible;                    ///< m_warnImplausible
        QList<WriteController::EncodingAnswer> encodingAnswers; ///< m_confirmEncoding
        QStringList encodingPrompts;

        QStringList encodingDialogs;                ///< EncodingMonitor::m_runDialog (window titles)
        std::function<bool(EncodingDialog &)> onEncodingDialog; ///< unset: unexpected, cancelled
        QStringList encodingReviews;                ///< EncodingMonitor::m_reviewPrompt texts
        bool allowEncodingReview = false;           ///< otherwise a review prompt is unexpected
        QStringList splitTexts;                     ///< EncodingMonitor::m_splitPrompt texts
        QStringList splitChanges;                   ///< ... the Change labels
        QStringList splitKeeps;                     ///< ... the Keep labels
        QList<EncodingMonitor::SplitAnswer> splitAnswers; ///< empty: unexpected, Later

        QList<RC> recoveryChoices;                  ///< AppController::recovery
        QStringList recoveryTexts;

        QStringList unexpected;                     ///< a seam was called without an answer ready
    };

    Seams d;
    QTemporaryDir m_tmp;
    int m_logCounter = 0;
    ServerProcess m_server;
    int m_recoveryCounter = 0; ///< a fresh recovery folder per test, kept across restarts
    decltype(AppController::Prompts::recovery) m_realRecoveryPrompt;
    std::unique_ptr<MainWindow> win;
    std::unique_ptr<AppController> ctl;
    FakeSimulatorLauncher *fakeSim = nullptr; ///< owned by ctl

    static void clearSettings()
    {
        QSettings s;
        s.clear();
        s.sync();
    }

    QString P(const QString &name) const { return m_tmp.filePath(name); }

    void installSeams()
    {
        auto &p = ctl->m_prompts;
        p.question = [this](const QString &title, const QString &text, QMessageBox::StandardButtons,
                            QMessageBox::StandardButton) {
            d.questions << title + QStringLiteral(": ") + text;
            if (d.answers.isEmpty()) {
                d.unexpected << QStringLiteral("question: ") + title + QStringLiteral(": ") + text;
                return QMessageBox::NoButton;
            }
            return d.answers.takeFirst();
        };
        p.warning = [this](const QString &title, const QString &text) {
            d.warnings << title + QStringLiteral(": ") + text;
        };
        p.saveFileName = [this](const QString &caption, const QString &, const QString &) {
            d.saveCaptions << caption;
            if (d.saveNames.isEmpty()) {
                d.unexpected << QStringLiteral("saveFileName: ") + caption;
                return QString();
            }
            return d.saveNames.takeFirst();
        };
        p.openFileName = [this](const QString &caption, const QString &dir, const QString &filter) {
            d.openCaptions << caption;
            d.openDirs << dir;
            d.openFilters << filter;
            if (d.openNames.isEmpty()) {
                d.unexpected << QStringLiteral("openFileName: ") + caption;
                return QString();
            }
            return d.openNames.takeFirst();
        };
        p.exec = [this](QDialog &dialog) {
            ++d.execCount;
            if (!d.onExec) {
                d.unexpected << QStringLiteral("exec: ") + dialog.windowTitle();
                return;
            }
            d.onExec(dialog);
        };
        ctl->m_continuePrompt = [this]() {
            if (d.continueChoices.isEmpty()) {
                d.unexpected << QStringLiteral("continue prompt");
                return CC::Cancel;
            }
            return d.continueChoices.takeFirst();
        };

        WriteController *w = ctl->m_writes;
        w->m_confirm = [this](const QString &question) {
            d.confirmTexts << question;
            if (d.confirms.isEmpty()) {
                d.unexpected << QStringLiteral("confirm: ") + question;
                return false;
            }
            return d.confirms.takeFirst();
        };
        w->m_warn = [this](const QString &text) { d.writeWarnings << text; };
        w->m_quickConfirmPrompt = [this](const QString &question) {
            if (d.quickAnswers.isEmpty()) {
                d.unexpected << QStringLiteral("quick confirm: ") + question;
                return WriteController::QuickAnswer{};
            }
            return d.quickAnswers.takeFirst();
        };
        w->m_warnImplausible = [this](const QString &text) {
            if (d.implausible.isEmpty()) {
                d.unexpected << QStringLiteral("implausible: ") + text;
                return false;
            }
            return d.implausible.takeFirst();
        };
        w->m_confirmEncoding = [this](const QString &text) {
            d.encodingPrompts << text;
            if (d.encodingAnswers.isEmpty()) {
                d.unexpected << QStringLiteral("confirm encoding: ") + text;
                return WriteController::EncodingAnswer::Cancel;
            }
            return d.encodingAnswers.takeFirst();
        };
        w->m_askValues = [this](const QList<Tag> &, const QList<double> &)
            -> std::optional<QList<double>> {
            d.unexpected << QStringLiteral("askValues");
            return std::nullopt;
        };

        p.information = [this](const QString &title, const QString &text) {
            d.informations << title + QStringLiteral(": ") + text;
        };
        m_realRecoveryPrompt = p.recovery;
        p.recovery = [this](const QString &title, const QString &text) {
            d.recoveryTexts << title + QStringLiteral(": ") + text;
            if (d.recoveryChoices.isEmpty()) {
                d.unexpected << QStringLiteral("recovery: ") + text;
                return RC::Dismiss;
            }
            return d.recoveryChoices.takeFirst();
        };
        // Never touch the real recovery folder.
        ctl->setRecoveryFolder(recoveryDir());

        // Never write into the real Documents folder.
        ctl->m_writeLog.setFolder(m_tmp.filePath(QStringLiteral("writelog%1").arg(++m_logCounter)));
        win->writeLogPanel()->setFolder(ctl->m_writeLog.folder());

        ctl->m_encoding->m_runDialog = [this](EncodingDialog &dialog) {
            d.encodingDialogs << dialog.windowTitle();
            if (!d.onEncodingDialog) {
                d.unexpected << QStringLiteral("encoding dialog: ") + dialog.windowTitle();
                return false;
            }
            return d.onEncodingDialog(dialog);
        };
        ctl->m_encoding->m_reviewPrompt = [this](const QString &text) {
            d.encodingReviews << text;
            if (!d.allowEncodingReview)
                d.unexpected << QStringLiteral("encoding review: ") + text;
            return false;
        };
        ctl->m_encoding->m_offByOnePrompt = [this](const QString &text, const QString &) {
            d.unexpected << QStringLiteral("off-by-one prompt: ") + text;
            return EncodingMonitor::OffByOneAnswer::Keep;
        };
        ctl->m_encoding->m_splitPrompt = [this](const QString &text, const QString &change,
                                                const QString &keep) {
            d.splitTexts << text;
            d.splitChanges << change;
            d.splitKeeps << keep;
            if (d.splitAnswers.isEmpty()) {
                d.unexpected << QStringLiteral("split prompt: ") + text;
                return EncodingMonitor::SplitAnswer::Later;
            }
            return d.splitAnswers.takeFirst();
        };
    }

    /// Starts the application. The program itself starts blank (v1.3.3); most tests rely on the
    /// demo project, so by default it is loaded as an unmodified Untitled project with the
    /// connection settings and project folder the start left behind.
    void startApp(bool withDemo = true)
    {
        d = Seams{};
        win = std::make_unique<MainWindow>();
        ctl = std::make_unique<AppController>(win.get());
        installSeams();
        fakeSim = new FakeSimulatorLauncher;
        ctl->setSimulatorLauncher(fakeSim);
        if (withDemo)
            loadDemoProject();
    }

    void loadDemoProject()
    {
        const ConnectionSettings connection = win->connectionBar()->settings();
        const QVariant dir = QSettings().value(QStringLiteral("project/dir"));
        if (!ctl->loadFrom(QStringLiteral(MC_EXAMPLES_DIR "/demo.mbproj")))
            qFatal("cannot load examples/demo.mbproj");
        win->connectionBar()->setSettings(connection);
        ctl->m_projectPath.clear();
        ctl->setModified(false);
        if (dir.isValid())
            QSettings().setValue(QStringLiteral("project/dir"), dir);
        else
            QSettings().remove(QStringLiteral("project/dir"));
    }

    void stopApp()
    {
        fakeSim = nullptr;
        ctl.reset();
        win.reset();
    }

    /// Simulates an application restart (settings and files persist).
    void restart()
    {
        stopApp();
        startApp();
    }

    QPushButton *connectButton() const { return win->connectionBar()->findChild<QPushButton *>(); }

    void waitState(ConnectionState state, int timeoutMs = 8000)
    {
        QTRY_VERIFY_WITH_TIMEOUT(ctl->m_state == state, timeoutMs);
    }

    /// Starts the test server (once) and presses Connect. `strict32`: the server refuses reads and
    /// writes that split a 32-bit value (--strict-32bit, like an ABB CM50).
    void connectLive(bool strict32 = false)
    {
        if (m_server.port() == 0) {
            QVERIFY2(m_server.start(strict32 ? QStringList{QStringLiteral("--strict-32bit")}
                                             : QStringList{}),
                     qPrintable(m_server.log()));
        }
        ConnectionSettings s = win->connectionBar()->settings();
        s.host = QStringLiteral("127.0.0.1");
        s.port = m_server.port();
        s.timeoutMs = 1000;
        s.pollPeriodMs = 100;
        win->connectionBar()->setSettings(s);
        QVERIFY(connectButton()->isEnabled());
        connectButton()->click();
        waitState(ConnectionState::Connected);
    }

    // ---- Open recent (v1.4.3) -----------------------------------------------------------------

    QMenu *recentMenu() const { return win->actions().recentMenu; }

    /// The file entries of Open recent (the separator and "Clear list" excluded).
    QList<QAction *> recentEntries() const
    {
        QList<QAction *> actions = recentMenu()->actions();
        if (actions.size() >= 2) {
            actions.removeLast(); // "Clear list"
            actions.removeLast(); // separator
        }
        return actions;
    }

    QStringList entryTexts() const
    {
        QStringList texts;
        for (const QAction *action : recentEntries())
            texts << action->text();
        return texts;
    }

    void saveProjectNamed(const QString &name)
    {
        QVERIFY(ctl->saveTo(P(name)));
    }

    void disconnectLive()
    {
        connectButton()->click();
        waitState(ConnectionState::Disconnected);
    }

    void noUnexpected()
    {
        QVERIFY2(d.unexpected.isEmpty(), qPrintable(d.unexpected.join(QLatin1Char('\n'))));
        QVERIFY2(d.warnings.isEmpty(), qPrintable(d.warnings.join(QLatin1Char('\n'))));
        QVERIFY2(d.writeWarnings.isEmpty(), qPrintable(d.writeWarnings.join(QLatin1Char('\n'))));
    }

    /// Fills the recorder with a synthetic step: Setpoint (id 8) steps 0 -> 1000 at t = 10 s,
    /// Lag (id 7) follows with a 1 s dead time and a 3 s time constant. 301 rows, 0 .. 30 s.
    void feedStep()
    {
        Recorder &r = ctl->m_recorder;
        r.clear();
        r.setStartTime(QDateTime::currentDateTime().addSecs(-60));
        for (int i = 0; i <= 300; ++i) {
            const double t = i * 0.1;
            const double sp = t >= 10.0 ? 1000.0 : 0.0;
            const double lag = t < 11.0 ? 0.0 : 1000.0 * (1.0 - std::exp(-(t - 11.0) / 3.0));
            SampleBatch b;
            b.t = t;
            b.samples << sampleOf(1, 100.0 * std::sin(t)) << sampleOf(7, lag) << sampleOf(8, sp);
            r.append(b);
        }
        win->trendPlot()->resetData();
        win->analysisPanel()->resetData();
        win->trendPlot()->refresh();
        win->analysisPanel()->refresh();
        win->cursorPanel()->refresh();
    }

    /// feedStep() + cursors + File > Save session to P(name).mbsession; returns the path.
    QString makeSessionFile(const QString &name)
    {
        feedStep();
        win->trendPlot()->cursors()->setC1(5.0);
        win->trendPlot()->cursors()->setC2(20.0);
        d.saveNames << P(name);
        win->actions().saveSession->trigger();
        return P(name) + QStringLiteral(".mbsession");
    }

    bool modified() const { return ctl->m_modified; }

    QString recoveryDir() const { return m_tmp.filePath(QStringLiteral("recovery%1").arg(m_recoveryCounter)); }

    QStringList recoveryFiles() const
    {
        return QDir(recoveryDir()).entryList({QStringLiteral("*.mbsession")}, QDir::Files);
    }

    /// One row per second from `from` to `to`, delivered like the poll worker's samples.
    void record(int from, int to)
    {
        if (!ctl->m_recorder.startTime().isValid())
            ctl->m_recorder.setStartTime(QDateTime::currentDateTime().addSecs(-3600));
        for (int t = from; t <= to; ++t) {
            SampleBatch b;
            b.t = t;
            b.samples << sampleOf(1, t);
            emit ctl->m_worker->samplesReady(b);
        }
    }

    bool dirty() const { return ctl->recordingDirty(); }

    /// Runs one autosave and waits for the write.
    void autosaveNow()
    {
        QSignalSpy saved(ctl->m_recovery, &RecoveryStore::saved);
        ctl->autosaveRecovery();
        QVERIFY(saved.wait(10000));
    }

    /// Records and autosaves, then ends the application without closing the window.
    void crashWithRecording(int seconds)
    {
        record(0, seconds);
        win->trendPlot()->cursors()->setC1(5.0);
        autosaveNow();
        stopApp();
    }

    TagTableModel *model() const { return win->tagModel(); }

private slots:
    void initTestCase()
    {
        QVERIFY(mbtest::usePrivateSettings(QStringLiteral("tst_appcontroller")));
        clearSettings();
        registerMetaTypes();
        mb::installTranslators(QStringLiteral("en"));
        QVERIFY(m_tmp.isValid());
    }

    void cleanupTestCase()
    {
        stopApp();
        m_server.stop();
        clearSettings();
    }

    void init()
    {
        clearSettings();
        ++m_recoveryCounter;
        startApp();
    }

    void cleanup()
    {
        const QStringList unexpected = d.unexpected;
        stopApp();
        m_server.stop();
        clearSettings();
        QVERIFY2(unexpected.isEmpty(), qPrintable(unexpected.join(QLatin1Char('\n'))));
    }

    // ---- Add tag dialog ----------------------------------------------------------------------

    QPushButton *addButton() const
    {
        const auto buttons = win->tagTable()->findChildren<QPushButton *>();
        for (QPushButton *b : buttons)
            if (b->text() == QStringLiteral("Add"))
                return b;
        return nullptr;
    }

    static void chooseTarget(AddTagDialog &dlg, int areaIndex, const QString &address)
    {
        dlg.findChild<QComboBox *>(QStringLiteral("areaCombo"))->setCurrentIndex(areaIndex);
        dlg.findChild<QLineEdit *>(QStringLiteral("addressEdit"))->setText(address);
    }

    /// Detect in the dialog, waits for the answer, accepts the EncodingDialog with 52.3.
    static void detectAndWait(AddTagDialog &dlg)
    {
        dlg.m_runEncodingDialog = [](EncodingDialog &enc) {
            enc.setDisplayValue(QStringLiteral("52.3"));
            return true;
        };
        auto *detect = dlg.findChild<QPushButton *>(QStringLiteral("detectButton"));
        QTRY_VERIFY_WITH_TIMEOUT(detect->isEnabled(), 5000);
        detect->click();
        auto *label = dlg.findChild<QLabel *>(QStringLiteral("detectLabel"));
        QTRY_VERIFY_WITH_TIMEOUT(!label->text().isEmpty(), 8000);
    }

    void addTagOpensDialogAndCancelAddsNothing()
    {
        const int rows = model()->rowCount();
        bool sawDialog = false;
        d.onExec = [&](QDialog &dialog) {
            sawDialog = qobject_cast<AddTagDialog *>(&dialog) != nullptr;
            dialog.reject();
        };
        QVERIFY(addButton());
        addButton()->click();
        QVERIFY(sawDialog);
        QCOMPARE(d.execCount, 1);
        QCOMPARE(model()->rowCount(), rows);
        noUnexpected();
    }

    void addTagAcceptedAddsTheTagOffline()
    {
        const int rows = model()->rowCount();
        d.onExec = [](QDialog &dialog) {
            auto *dlg = qobject_cast<AddTagDialog *>(&dialog);
            QVERIFY(dlg);
            chooseTarget(*dlg, 0, QStringLiteral("300"));
            dlg->findChild<QLineEdit *>(QStringLiteral("nameEdit"))->setText(QStringLiteral("Mine"));
            dlg->findChild<QLineEdit *>(QStringLiteral("unitEdit"))->setText(QStringLiteral("bar"));
            dlg->accept();
        };
        addButton()->click();
        QCOMPARE(model()->rowCount(), rows + 1);
        const Tag &t = model()->tagAt(rows);
        QCOMPARE(t.name, QStringLiteral("Mine"));
        QCOMPARE(t.unit, QStringLiteral("bar"));
        QVERIFY(t.area == Area::HoldingRegister);
        QCOMPARE(t.address, quint16(300));
        QCOMPARE(win->tagTable()->selectedRows(), QList<int>{rows});
        QVERIFY(modified());
        noUnexpected();
    }

    void addTagAtAddressZeroIsKept()
    {
        // A plain HR 0 int16 tag equals Tag(): it must not be moved after the last row.
        Tag last;
        last.area = Area::InputRegister;
        last.address = 500;
        model()->addTag(last);
        const int rows = model()->rowCount();
        d.onExec = [](QDialog &dialog) {
            auto *dlg = qobject_cast<AddTagDialog *>(&dialog);
            QVERIFY(dlg);
            chooseTarget(*dlg, 0, QStringLiteral("0"));
            dlg->accept();
        };
        addButton()->click();
        QCOMPARE(model()->rowCount(), rows + 1);
        QVERIFY(model()->tagAt(rows).area == Area::HoldingRegister);
        QCOMPARE(model()->tagAt(rows).address, quint16(0));
        noUnexpected();
    }

    void addTagRecheckedAgainstTagsChangedMeanwhile()
    {
        int rows = 0;
        d.onExec = [&](QDialog &dialog) {
            auto *dlg = qobject_cast<AddTagDialog *>(&dialog);
            QVERIFY(dlg);
            chooseTarget(*dlg, 0, QStringLiteral("700"));
            // another tag lands on HR 700 while the dialog is open
            Tag other;
            other.name = QStringLiteral("Other");
            other.address = 699;
            other.type = ValueType::Float32;
            model()->addTag(other);
            rows = model()->rowCount();
            dlg->accept();
        };
        addButton()->click();
        QCOMPARE(model()->rowCount(), rows);
        QCOMPARE(d.warnings.size(), 1);
        QVERIFY2(d.warnings.first().contains(QStringLiteral("would overlap 'Other' (HR 699-700)")),
                 qPrintable(d.warnings.first()));
        d.warnings.clear();
        noUnexpected();
    }

    // ---- Explore registers -------------------------------------------------------------------

private:
    RegisterExplorer *openExplorer()
    {
        win->actions().exploreRegisters->trigger();
        return ctl->m_explorer;
    }

    template<typename T>
    static T *child(RegisterExplorer *explorer, const char *name)
    {
        return explorer->findChild<T *>(QLatin1String(name));
    }

    /// Shows a scan of HR 300-302 without waiting for the worker.
    static void showScan(RegisterExplorer *explorer)
    {
        ScanResult result;
        result.start = 300;
        result.cells = {{ScanCell::State::Value, 0x4248, 0}, {ScanCell::State::Value, 0, 0},
                        {ScanCell::State::Value, 7, 0}};
        result.complete = true;
        explorer->setConnected(true);
        child<QPushButton>(explorer, "readButton")->click();
        explorer->onScanFinished(result);
    }

    static void selectRows(RegisterExplorer *explorer, int first, int last)
    {
        auto *table = child<QTableView>(explorer, "resultTable");
        table->selectionModel()->select(
            QItemSelection(table->model()->index(first, 0), table->model()->index(last, 0)),
            QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    }

private slots:
    void exploreRegistersOpensOneWindowThatFollowsTheApplication()
    {
        QVERIFY(!ctl->m_explorer);
        RegisterExplorer *explorer = openExplorer();
        QVERIFY(explorer);
        QVERIFY(explorer->isVisible());
        QVERIFY(!explorer->isModal());
        QCOMPARE(explorer->parentWidget(), win.get());
        explorer->close();
        QCOMPARE(openExplorer(), explorer);
        QVERIFY(explorer->isVisible());

        auto *read = child<QPushButton>(explorer, "readButton");
        auto *start = child<QLineEdit>(explorer, "startEdit");
        QVERIFY(!read->isEnabled()); // not connected
        const QString shown = start->text();
        const bool oneBased = win->actions().oneBasedAddresses->isChecked();
        win->actions().oneBasedAddresses->trigger();
        QCOMPARE(start->text().toInt(), shown.toInt() + (oneBased ? -1 : 1));
        ctl->setAddressBase(oneBased ? 1 : 0); // as loading a project does
        QCOMPARE(start->text(), shown);
        noUnexpected();
    }

    void exploreRegistersScanGoesToTheWorkerAndBack()
    {
        RegisterExplorer *explorer = openExplorer();
        auto *read = child<QPushButton>(explorer, "readButton");
        auto *summary = child<QLabel>(explorer, "summaryLabel");
        // Offline, as if the connection had just gone: the worker answers "not connected".
        explorer->setConnected(true);
        read->click();
        QVERIFY(ctl->m_scanRequest != 0);
        QTRY_VERIFY_WITH_TIMEOUT(summary->text().contains(QStringLiteral("Not connected")), 5000);
        QCOMPARE(ctl->m_scanRequest, quint64(0));
        explorer->setConnected(false);

        connectLive();
        QVERIFY(read->isEnabled());
        child<QSpinBox>(explorer, "countSpin")->setValue(10);
        read->click();
        QTRY_VERIFY_WITH_TIMEOUT(read->isEnabled(), 8000);
        QVERIFY2(summary->text().startsWith(QStringLiteral("10 address(es)")), qPrintable(summary->text()));
        disconnectLive();
        QVERIFY(!read->isEnabled());
        noUnexpected();
    }

    void exploreRegistersCreatesATagThroughTheAddDialog()
    {
        const int rows = model()->rowCount();
        RegisterExplorer *explorer = openExplorer();
        showScan(explorer);
        selectRows(explorer, 0, 1);
        d.onExec = [explorer](QDialog &dialog) {
            auto *dlg = qobject_cast<AddTagDialog *>(&dialog);
            QVERIFY(dlg);
            QCOMPARE(dlg->parentWidget(), explorer);
            QCOMPARE(dlg->tag().address, quint16(300));
            QVERIFY(dlg->tag().type == ValueType::Float32);
            QVERIFY(!dlg->tag().writable);
            dlg->accept();
        };
        child<QPushButton>(explorer, "createTagButton")->click();
        QCOMPARE(d.execCount, 1);
        QCOMPARE(model()->rowCount(), rows + 1);
        const Tag &added = model()->tagAt(rows);
        QCOMPARE(added.address, quint16(300));
        QVERIFY(added.area == Area::HoldingRegister);
        QVERIFY(added.type == ValueType::Float32);
        QVERIFY(added.byteOrder == ByteOrder::ABCD);
        QCOMPARE(win->tagTable()->selectedRows(), QList<int>{rows});
        QVERIFY(modified());

        // The same register again: the dialog shows the overlap and Cancel adds nothing.
        d.onExec = [](QDialog &dialog) { dialog.reject(); };
        child<QPushButton>(explorer, "createTagButton")->click();
        QCOMPARE(model()->rowCount(), rows + 1);
        noUnexpected();
    }

    void exploreRegistersRespectsTheTeacherLock()
    {
        const int rows = model()->rowCount();
        win->actions().lockTags->trigger();
        RegisterExplorer *explorer = openExplorer(); // created while locked
        showScan(explorer);
        selectRows(explorer, 2, 2);
        auto *create = child<QPushButton>(explorer, "createTagButton");
        QVERIFY(!create->isEnabled());
        QVERIFY(create->toolTip().contains(QStringLiteral("locked")));
        Tag prototype;
        prototype.address = 302;
        emit explorer->createTagRequested(prototype); // no dialog either
        QCOMPARE(d.execCount, 0);
        QCOMPARE(model()->rowCount(), rows);

        d.answers << QMessageBox::Yes; // unlock
        win->actions().lockTags->trigger();
        QVERIFY(create->isEnabled());
        win->actions().lockTags->trigger();
        QVERIFY(!create->isEnabled());
        noUnexpected();
    }

    void addTagDetectsFloat32OnLiveServer()
    {
        connectLive();
        const int rows = model()->rowCount();
        d.onExec = [](QDialog &dialog) {
            auto *dlg = qobject_cast<AddTagDialog *>(&dialog);
            QVERIFY(dlg);
            chooseTarget(*dlg, 0, QStringLiteral("110"));
            detectAndWait(*dlg);
            QVERIFY(dlg->detectionConfirmed());
            dlg->accept();
        };
        addButton()->click();
        QCOMPARE(model()->rowCount(), rows + 1);
        const Tag &t = model()->tagAt(rows);
        QVERIFY(t.type == ValueType::Float32);
        QVERIFY(t.byteOrder == ByteOrder::CDAB);
        QCOMPARE(t.address, quint16(110));
        QVERIFY(t.encodingVerified);
        QVERIFY(!ctl->m_encoding->isPending(t.id));
        QTRY_VERIFY_WITH_TIMEOUT(model()->goodValue(t.id) && qAbs(*model()->goodValue(t.id) - 52.3) < 0.01,
                                 8000);
        QVERIFY(d.encodingDialogs.isEmpty()); // no second dialog from the monitor
        QVERIFY(d.splitTexts.isEmpty());
        QVERIFY(ctl->m_addTagReads.isEmpty());
        noUnexpected();
    }

    void addTagDetectsFloat32OnStrictServer()
    {
        connectLive(true);
        const int rows = model()->rowCount();
        d.onExec = [](QDialog &dialog) {
            auto *dlg = qobject_cast<AddTagDialog *>(&dialog);
            QVERIFY(dlg);
            chooseTarget(*dlg, 0, QStringLiteral("110"));
            detectAndWait(*dlg);
            QVERIFY(dlg->detectionConfirmed());
            dlg->accept();
        };
        addButton()->click();
        QCOMPARE(model()->rowCount(), rows + 1);
        const Tag &t = model()->tagAt(rows);
        QVERIFY(t.type == ValueType::Float32);
        QVERIFY(t.byteOrder == ByteOrder::CDAB);
        QCOMPARE(t.address, quint16(110));
        QVERIFY(t.encodingVerified);
        QTRY_VERIFY_WITH_TIMEOUT(model()->goodValue(t.id) && qAbs(*model()->goodValue(t.id) - 52.3) < 0.01,
                                 8000);
        QVERIFY(d.encodingDialogs.isEmpty());
        QVERIFY(d.splitTexts.isEmpty());
        noUnexpected();
    }

    void addTagConnectionLossDoesNotLeakReads()
    {
        connectLive();
        d.onExec = [this](QDialog &dialog) {
            auto *dlg = qobject_cast<AddTagDialog *>(&dialog);
            QVERIFY(dlg);
            chooseTarget(*dlg, 0, QStringLiteral("110"));
            auto *read = dlg->findChild<QPushButton *>(QStringLiteral("readButton"));
            QTRY_VERIFY_WITH_TIMEOUT(read->isEnabled(), 5000);
            read->click();
            disconnectLive();
            QTRY_VERIFY_WITH_TIMEOUT(!read->isEnabled(), 5000);
            dlg->reject();
        };
        addButton()->click();
        QTRY_VERIFY_WITH_TIMEOUT(ctl->m_addTagReads.isEmpty(), 5000);
        noUnexpected();
    }

    // ---- start-up and project files ------------------------------------------------------

    void startUp()
    {
        QCOMPARE(model()->rowCount(), 11);
        QVERIFY(win->windowTitle().startsWith(QStringLiteral("Untitled")));
        QVERIFY(!win->isWindowModified());
        QVERIFY(!modified());
        QVERIFY(ctl->m_state == ConnectionState::Disconnected);
        // Quick A/B presets of the demo Setpoint stay visible in the compact view.
        const QStringList hidden = win->tagTable()->hiddenColumns();
        QVERIFY(!hidden.isEmpty());
        QVERIFY(!hidden.contains(QStringLiteral("quickA")));
        QVERIFY(!hidden.contains(QStringLiteral("quickB")));
        QVERIFY(win->actions().confirmQuickWrites->isChecked());
        QVERIFY(!win->actions().exportAnalysisCsv->isEnabled());
        noUnexpected();
    }

    void encodingMonitorBaseChangeSwitchesNumbering()
    {
        QVERIFY(!modified());
        QCOMPARE(model()->addressBase(), 0);
        QVERIFY(!win->actions().oneBasedAddresses->isChecked());
        emit ctl->m_encoding->addressBaseChangeRequested(1);
        QCOMPARE(model()->addressBase(), 1);
        QVERIFY(win->actions().oneBasedAddresses->isChecked());
        QVERIFY(modified());
        emit ctl->m_encoding->addressBaseChangeRequested(0);
        QCOMPARE(model()->addressBase(), 0);
        QVERIFY(!win->actions().oneBasedAddresses->isChecked());
    }

    void trendAxisRangesInProject()
    {
        TrendPlot *trend = win->trendPlot();
        QVERIFY(!trend->axisRange(QwtAxis::YLeft));
        QVERIFY(!ctl->currentProject().yLeft);
        QVERIFY(!modified());

        // A change made by the user marks the project modified and is saved.
        QMetaObject::invokeMethod(trend, "axisRangesChanged");
        QVERIFY(modified());
        trend->setAxisRange(QwtAxis::YLeft, std::make_pair(-5.0, 25.0));
        trend->setAxisRange(QwtAxis::YRight, std::make_pair(0.0, 1000.0));
        const Project p = ctl->currentProject();
        QCOMPARE(*p.yLeft, std::make_pair(-5.0, 25.0));
        QCOMPARE(*p.yRight, std::make_pair(0.0, 1000.0));

        // Applying a project sets (or clears) the ranges without marking it modified.
        Project q = p;
        q.yLeft = std::make_pair(1.0, 2.0);
        q.yRight = std::nullopt;
        ctl->setModified(false);
        ctl->applyProject(q);
        QCOMPARE(*trend->axisRange(QwtAxis::YLeft), std::make_pair(1.0, 2.0));
        QVERIFY(!trend->axisRange(QwtAxis::YRight));
        QVERIFY(!modified());

        // Save and load through the real file (through ProjectIO).
        trend->setAxisRange(QwtAxis::YRight, std::make_pair(10.0, 20.0));
        QVERIFY(ctl->saveTo(P(QStringLiteral("axes.mbproj"))));
        trend->setAxisRange(QwtAxis::YLeft, std::nullopt);
        trend->setAxisRange(QwtAxis::YRight, std::nullopt);
        QVERIFY(ctl->loadFrom(P(QStringLiteral("axes.mbproj"))));
        QVERIFY(trend->axisRange(QwtAxis::YLeft).has_value()); // persisted by ProjectIO "yAxes"
        QCOMPARE(*trend->axisRange(QwtAxis::YLeft), std::make_pair(1.0, 2.0));
        QCOMPARE(*trend->axisRange(QwtAxis::YRight), std::make_pair(10.0, 20.0));

        // New project: Auto again.
        win->actions().newProject->trigger();
        QVERIFY(!trend->axisRange(QwtAxis::YLeft));
        QVERIFY(!trend->axisRange(QwtAxis::YRight));
    }

    void newProjectPrompts()
    {
        model()->setData(model()->index(0, TagTableModel::Name), QStringLiteral("Renamed"));
        QVERIFY(modified());
        QVERIFY(win->isWindowModified());

        // Cancel: nothing happens.
        d.answers << QMessageBox::Cancel;
        win->actions().newProject->trigger();
        QCOMPARE(d.questions.size(), 1);
        QCOMPARE(model()->rowCount(), 11);
        QVERIFY(modified());

        // Save with a cancelled file dialog aborts the New as well.
        d.answers << QMessageBox::Save;
        d.saveNames << QString();
        win->actions().newProject->trigger();
        QCOMPARE(model()->rowCount(), 11);
        QVERIFY(modified());

        // Save: written to disk (extension added), then the new empty project.
        d.answers << QMessageBox::Save;
        d.saveNames << P(QStringLiteral("a"));
        win->actions().newProject->trigger();
        QVERIFY(QFileInfo::exists(P(QStringLiteral("a.mbproj"))));
        QCOMPARE(model()->rowCount(), 0);
        QVERIFY(!modified());
        QVERIFY(win->windowTitle().startsWith(QStringLiteral("Untitled")));
        {
            QStringList got = win->tagTable()->hiddenColumns();
            QStringList want = compactHiddenColumns();
            got.sort();
            want.sort();
            QCOMPARE(got, want);
        }

        // Open it again through the dialog (nothing to save first).
        d.openNames << P(QStringLiteral("a.mbproj"));
        win->actions().openProject->trigger();
        QCOMPARE(model()->rowCount(), 11);
        QCOMPARE(model()->tagAt(0).name, QStringLiteral("Renamed"));
        QVERIFY(win->windowTitle().startsWith(QStringLiteral("a")));
        QVERIFY(!modified());

        // Discard: changes are dropped and the new project replaces them.
        model()->setData(model()->index(1, TagTableModel::Name), QStringLiteral("Other"));
        d.answers << QMessageBox::Discard;
        win->actions().newProject->trigger();
        QCOMPARE(model()->rowCount(), 0);
        QVERIFY(!modified());

        // Open with unsaved changes asks too (Cancel keeps the project, dialog never opens).
        model()->addTag();
        QVERIFY(modified());
        d.answers << QMessageBox::Cancel;
        const int openCalls = d.openCaptions.size();
        win->actions().openProject->trigger();
        QCOMPARE(d.openCaptions.size(), openCalls);
        QCOMPARE(model()->rowCount(), 1);

        // A cancelled file dialog does nothing.
        d.answers << QMessageBox::Discard;
        d.openNames << QString();
        win->actions().openProject->trigger();
        QCOMPARE(model()->rowCount(), 1);
        noUnexpected();
    }

    void corruptAndUnwritableFiles()
    {
        QFile bad(P(QStringLiteral("corrupt.mbproj")));
        QVERIFY(bad.open(QIODevice::WriteOnly));
        bad.write("{ this is not json");
        bad.close();

        d.openNames << bad.fileName();
        win->actions().openProject->trigger();
        QCOMPARE(d.warnings.size(), 1);
        QVERIFY(d.warnings.first().startsWith(QStringLiteral("Open project")));
        QCOMPARE(model()->rowCount(), 11); // unchanged
        d.warnings.clear();

        QVERIFY(!ctl->openProject(P(QStringLiteral("does-not-exist.mbproj"))));
        QCOMPARE(d.warnings.size(), 1);
        d.warnings.clear();

        // Saving into a folder that does not exist fails with a warning and keeps the flag.
        model()->addTag();
        QVERIFY(modified());
        d.saveNames << P(QStringLiteral("nodir/x.mbproj"));
        win->actions().saveProjectAs->trigger();
        QCOMPARE(d.warnings.size(), 1);
        QVERIFY(d.warnings.first().startsWith(QStringLiteral("Save project")));
        QVERIFY(modified());
        d.warnings.clear();

        // Same for a session file.
        d.saveNames << P(QStringLiteral("nodir/x.mbsession"));
        win->actions().saveSession->trigger();
        QCOMPARE(d.warnings.size(), 1);
        QVERIFY(d.warnings.first().startsWith(QStringLiteral("Save session")));
        d.warnings.clear();

        d.openNames << bad.fileName();
        d.answers << QMessageBox::Discard; // unsaved tag; nothing recorded, so no second question
        win->actions().openSession->trigger();
        QCOMPARE(d.warnings.size(), 1);
        QVERIFY(d.warnings.first().startsWith(QStringLiteral("Open session")));
        d.warnings.clear();
        noUnexpected();
    }

    void exampleProjectsOpen()
    {
        QVERIFY(ctl->openProject(QStringLiteral(MC_EXAMPLES_DIR "/demo.mbproj")));
        QVERIFY(model()->rowCount() > 0);
        QVERIFY(!modified());
        QVERIFY(win->windowTitle().startsWith(QStringLiteral("demo")));
        QVERIFY(ctl->openProject(QStringLiteral(MC_EXAMPLES_DIR "/cm50.mbproj")));
        QVERIFY(model()->rowCount() > 0);
        QVERIFY(win->windowTitle().startsWith(QStringLiteral("cm50")));
        noUnexpected();
    }

    // v1.4.3: File > Open recent and the Host list.

    void recentMenuListsProjectsAndSessionsNewestFirst()
    {
        QVERIFY(!recentMenu()->isEnabled());
        QVERIFY(recentEntries().isEmpty());

        saveProjectNamed(QStringLiteral("first.mbproj"));
        makeSessionFile(QStringLiteral("s1"));
        saveProjectNamed(QStringLiteral("second.mbproj"));

        QCOMPARE(entryTexts(), (QStringList{QStringLiteral("&1 second.mbproj"),
                                            QStringLiteral("&2 s1.mbsession"),
                                            QStringLiteral("&3 first.mbproj")}));
        QVERIFY(recentMenu()->isEnabled());
        QCOMPARE(recentEntries().first()->toolTip(), QDir::toNativeSeparators(P(QStringLiteral("second.mbproj"))));
        QCOMPARE(recentEntries().first()->statusTip(), recentEntries().first()->toolTip());
        QCOMPARE(recentMenu()->actions().last()->text(), QStringLiteral("&Clear list"));
        noUnexpected();
    }

    void recentMenuEscapesNamesAndTellsSameNamesApart()
    {
        QVERIFY(QDir(m_tmp.path()).mkpath(QStringLiteral("x")));
        QVERIFY(QDir(m_tmp.path()).mkpath(QStringLiteral("y")));
        saveProjectNamed(QStringLiteral("R&D.mbproj"));
        saveProjectNamed(QStringLiteral("x/plan.mbproj"));
        saveProjectNamed(QStringLiteral("y/plan.mbproj"));

        QCOMPARE(entryTexts(), (QStringList{QStringLiteral("&1 plan.mbproj (y)"),
                                            QStringLiteral("&2 plan.mbproj (x)"),
                                            QStringLiteral("&3 R&&D.mbproj")}));
        noUnexpected();
    }

    void recentMenuKeepsEightEntries()
    {
        for (int i = 0; i < 9; ++i)
            saveProjectNamed(QStringLiteral("p%1.mbproj").arg(i));
        QCOMPARE(recentEntries().size(), kMaxRecentFiles);
        QCOMPARE(recentEntries().first()->text(), QStringLiteral("&1 p8.mbproj"));
        QCOMPARE(recentEntries().last()->text(), QStringLiteral("&8 p1.mbproj"));
        noUnexpected();
    }

    void openRecentProjectAsksOnlyWhenChanged()
    {
        saveProjectNamed(QStringLiteral("a.mbproj"));
        QVERIFY(ctl->openProject(QStringLiteral(MC_EXAMPLES_DIR "/demo.mbproj")));
        QCOMPARE(entryTexts(), (QStringList{QStringLiteral("&1 demo.mbproj"),
                                            QStringLiteral("&2 a.mbproj")}));

        // Unchanged: opened without a question; it moves to the top.
        recentEntries().at(1)->trigger();
        QVERIFY(win->windowTitle().startsWith(QStringLiteral("a")));
        QVERIFY(d.questions.isEmpty());
        QCOMPARE(entryTexts().first(), QStringLiteral("&1 a.mbproj"));

        // Changed: Cancel keeps the project, Discard opens the other one.
        model()->setData(model()->index(0, TagTableModel::Name), QStringLiteral("Changed"));
        QVERIFY(modified());
        d.answers << QMessageBox::Cancel;
        recentEntries().at(1)->trigger();
        QVERIFY(win->windowTitle().startsWith(QStringLiteral("a")));
        QCOMPARE(d.questions.size(), 1);

        d.answers << QMessageBox::Discard;
        recentEntries().at(1)->trigger();
        QVERIFY(win->windowTitle().startsWith(QStringLiteral("demo")));
        QCOMPARE(entryTexts().first(), QStringLiteral("&1 demo.mbproj"));
        noUnexpected();
    }

    void openRecentSessionAfterRestart()
    {
        const QString file = makeSessionFile(QStringLiteral("s1"));
        restart();
        QCOMPARE(entryTexts(), QStringList{QStringLiteral("&1 s1.mbsession")});
        QVERIFY(!ctl->m_sessionLoaded);

        recentEntries().first()->trigger();
        QVERIFY(QFileInfo::exists(file));
        QVERIFY(ctl->m_sessionLoaded);
        QCOMPARE(ctl->m_recorder.size(), qsizetype(301));
        noUnexpected();
    }

    void openRecentSessionWithUnsavedChangesAsksFirst()
    {
        makeSessionFile(QStringLiteral("s1"));
        restart();
        model()->setData(model()->index(0, TagTableModel::Name), QStringLiteral("Changed"));
        QVERIFY(modified());

        d.answers << QMessageBox::Cancel;
        recentEntries().first()->trigger();
        QVERIFY(!ctl->m_sessionLoaded);
        QCOMPARE(d.questions.size(), 1);

        d.answers << QMessageBox::Discard;
        recentEntries().first()->trigger();
        QVERIFY(ctl->m_sessionLoaded);
        noUnexpected();
    }

    void missingRecentFileWarnsAndIsRemoved()
    {
        saveProjectNamed(QStringLiteral("gone.mbproj"));
        model()->setData(model()->index(0, TagTableModel::Name), QStringLiteral("Changed"));
        QVERIFY(QFile::remove(P(QStringLiteral("gone.mbproj"))));

        // The file is checked before the unsaved-changes question: no question is asked.
        recentEntries().first()->trigger();
        QCOMPARE(d.warnings.size(), 1);
        QVERIFY(d.warnings.first().startsWith(QStringLiteral("Open recent: Could not find \"")));
        QVERIFY(d.warnings.first().contains(QDir::toNativeSeparators(P(QStringLiteral("gone.mbproj")))));
        QVERIFY(d.warnings.first().endsWith(QStringLiteral("It was removed from the list.")));
        QVERIFY(entryTexts().isEmpty());
        QVERIFY(!recentMenu()->isEnabled());
        QVERIFY(d.questions.isEmpty());
    }

    void recentFileThatFailsToLoadStaysListed()
    {
        saveProjectNamed(QStringLiteral("good.mbproj"));
        QVERIFY(ctl->openProject(QStringLiteral(MC_EXAMPLES_DIR "/demo.mbproj")));
        {
            QFile file(P(QStringLiteral("good.mbproj")));
            QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
            file.write("this is not a project");
        }
        recentEntries().at(1)->trigger();
        QCOMPARE(d.warnings.size(), 1); // "Could not open": the file stays in the list
        QCOMPARE(entryTexts(), (QStringList{QStringLiteral("&1 demo.mbproj"),
                                            QStringLiteral("&2 good.mbproj")}));
        QVERIFY(d.unexpected.isEmpty());
        d.warnings.clear();
    }

    void examplesAndSimulationsAreNotListed()
    {
        QVERIFY(ctl->loadAsExample(QStringLiteral(MC_EXAMPLES_DIR "/cm50.mbproj")));
        QVERIFY(entryTexts().isEmpty());

        chooseSimulation();
        win->actions().loadSimulation->trigger();
        QCOMPARE(fakeSim->calls, QStringList{QStringLiteral("start")});
        QVERIFY(entryTexts().isEmpty());
        noUnexpected();
    }

    void clearRecentListEmptiesTheMenu()
    {
        saveProjectNamed(QStringLiteral("x.mbproj"));
        saveProjectNamed(QStringLiteral("y.mbproj"));
        QCOMPARE(entryTexts().size(), 2);

        recentMenu()->actions().last()->trigger(); // "Clear list"
        QVERIFY(entryTexts().isEmpty());
        QVERIFY(!recentMenu()->isEnabled());
        QVERIFY(recentFiles(QSettings()).isEmpty());
        noUnexpected();
    }

    void recentHostsAreListedAtStartAndCleared()
    {
        {
            QSettings s;
            addRecentHost(s, RecentHost{QStringLiteral("10.1.1.1"), 502, 1});
            addRecentHost(s, RecentHost{QStringLiteral("10.1.1.2"), 1502, 3});
        }
        restart();
        QComboBox *box = win->connectionBar()->findChild<QComboBox *>(QStringLiteral("hostCombo"));
        QVERIFY(box);
        QCOMPARE(box->count(), 4);
        QCOMPARE(box->itemText(0), QStringLiteral("10.1.1.2:1502 unit 3"));

        emit win->connectionBar()->recentHostsCleared();
        QCOMPARE(box->count(), 0);
        QVERIFY(recentHosts(QSettings()).isEmpty());
        noUnexpected();
    }

    void connectedServerGoesToTheHostListOnce()
    {
        // A blank project: connecting reads no tags, so no encoding checks run.
        stopApp();
        startApp(false);
        QComboBox *box = win->connectionBar()->findChild<QComboBox *>(QStringLiteral("hostCombo"));
        QVERIFY(box);

        // connectWith() stores the settings of the connection being made; the worker's state
        // is emitted here (no network), as the test server at 127.0.0.1 is never remembered.
        ConnectionSettings s = win->connectionBar()->settings();
        s.host = QStringLiteral("10.20.30.40");
        s.port = 502;
        s.unitId = 7;
        ctl->m_connectingWith = s;
        ctl->m_rememberHost = true;
        emit ctl->m_worker->stateChanged(ConnectionState::Connected, QString());
        QCOMPARE(recentHosts(QSettings()).size(), 1);
        QCOMPARE(box->itemText(0), QStringLiteral("10.20.30.40:502 unit 7"));

        // A reconnect of the same connection does not write the list again.
        emit ctl->m_worker->stateChanged(ConnectionState::Reconnecting, QString());
        emit ctl->m_worker->stateChanged(ConnectionState::Connected, QString());
        QVERIFY(!ctl->m_rememberHost);
        QCOMPARE(recentHosts(QSettings()).size(), 1);

        // The local test server is not remembered.
        emit ctl->m_worker->stateChanged(ConnectionState::Disconnected, QString());
        ctl->m_connectingWith.host = QStringLiteral("127.0.0.1");
        ctl->m_rememberHost = true;
        emit ctl->m_worker->stateChanged(ConnectionState::Connected, QString());
        QCOMPARE(recentHosts(QSettings()).size(), 1);
        emit ctl->m_worker->stateChanged(ConnectionState::Disconnected, QString());
        noUnexpected();
    }

    // ---- Communication trace -----------------------------------------------------------------

    void traceDockGetsFramesNumberingAndSelectedTag()
    {
        TracePanel *trace = win->tracePanel();
        auto *table = trace->findChild<QTableView *>(QStringLiteral("traceTable"));
        auto *filter = trace->findChild<QComboBox *>(QStringLiteral("filterCombo"));
        QVERIFY(table && filter);
        const auto cell = [table](int column) {
            return table->model()->index(0, column).data().toString();
        };

        FrameRecord record;
        record.sentAt = QDateTime::currentDateTime();
        record.request = QByteArray::fromHex("000100000006010300640002");
        // Emitted on the worker's thread: the list crosses threads as it will when polling.
        PollWorker *worker = ctl->m_worker;
        QMetaObject::invokeMethod(worker, [worker, record] { emit worker->framesReady({record}); },
                                  Qt::QueuedConnection);
        QTRY_COMPARE(trace->records().size(), 1);

        QCOMPARE(cell(2), frameSummary(record, 0));
        win->actions().oneBasedAddresses->setChecked(true);
        QCOMPARE(cell(2), frameSummary(record, 1));
        ctl->setAddressBase(0); // as a loaded project does
        QCOMPARE(cell(2), frameSummary(record, 0));

        filter->setCurrentIndex(4); // Selected tag
        QCOMPARE(table->model()->rowCount(), 0);
        Tag tag;
        tag.id = 1;
        tag.name = QStringLiteral("T");
        tag.address = 101;
        model()->setTags({tag}, 2);
        win->tagTable()->showRow(0);
        QCOMPARE(table->model()->rowCount(), 1);
        QVERIFY(model()->setData(model()->index(0, TagTableModel::Address), 500));
        QCOMPARE(table->model()->rowCount(), 0);
        QVERIFY(model()->setData(model()->index(0, TagTableModel::Address), 100));
        QCOMPARE(table->model()->rowCount(), 1);
        win->tagTable()->view()->clearSelection();
        QCOMPARE(table->model()->rowCount(), 0);
        win->tagTable()->showRow(0);
        QCOMPARE(table->model()->rowCount(), 1);
        model()->removeRows(0, 1);
        QCOMPARE(table->model()->rowCount(), 0);
        model()->setTags({tag}, 2);
        win->tagTable()->showRow(0);
        model()->setTags({}, 1); // as New and Open do
        QCOMPARE(table->model()->rowCount(), 0);

        // Nothing is cleared when the connection ends or restarts.
        emit worker->stateChanged(ConnectionState::Connected, QString());
        emit worker->stateChanged(ConnectionState::Disconnected, QString());
        QCOMPARE(trace->records().size(), 1);
    }

    // v1.3.3: the program starts with an empty, unmodified Untitled project.
    void blankStart()
    {
        {
            QSettings q;
            q.setValue(QStringLiteral("connection/lastHost"), QStringLiteral("10.1.2.3"));
            q.setValue(QStringLiteral("connection/lastPort"), 1700);
            q.setValue(QStringLiteral("connection/lastUnit"), 5);
        }
        stopApp();
        startApp(false);
        QCOMPARE(model()->rowCount(), 0);
        QVERIFY(model()->tags().isEmpty());
        QVERIFY(!modified());
        QVERIFY(win->windowTitle().startsWith(QStringLiteral("Untitled")));
        QVERIFY(ctl->m_projectPath.isEmpty());
        const ConnectionSettings c = win->connectionBar()->settings();
        QCOMPARE(c.host, QStringLiteral("10.1.2.3"));
        QCOMPARE(int(c.port), 1700);
        QCOMPARE(c.unitId, 5);
        QStringList got = win->tagTable()->hiddenColumns();
        QStringList want = compactHiddenColumns();
        got.sort();
        want.sort();
        QCOMPARE(got, want);
        QCOMPARE(win->analysisPanel()->settings().pvTagId, AnalysisSettings{}.pvTagId);
        noUnexpected();
    }

    void openExampleAsksInTheExamplesFolder()
    {
        QVERIFY(win->actions().openExample);
        d.openNames << QStringLiteral(MC_EXAMPLES_DIR "/cm50.mbproj");
        win->actions().openExample->trigger();
        QCOMPARE(d.openCaptions, QStringList{QStringLiteral("Open example")});
        QCOMPARE(d.openFilters, QStringList{QStringLiteral("Modbus Control projects (*.mbproj)")});
        QCOMPARE(QDir::cleanPath(d.openDirs.value(0)),
                 QDir::cleanPath(QStringLiteral(MC_EXAMPLES_DIR)));
        QVERIFY(model()->rowCount() > 0);
        QVERIFY(win->windowTitle().startsWith(QStringLiteral("cm50")));
        QVERIFY(!modified());
        // Save never overwrites the example: it asks where to save (cancelled here).
        d.saveNames << QString();
        win->actions().saveProject->trigger();
        QCOMPARE(d.saveCaptions.size(), 1);
        noUnexpected();
    }

    void classroomSeveralWritableClearedShareOneBox()
    {
        // Two writable tags moved in one go (as the numbering fix does): one box lists both.
        TagTableModel *m = model();
        QList<TagId> ids;
        for (int row = 0; row < m->rowCount(); ++row) {
            if (m->tagAt(row).isWritable())
                ids << m->tagAt(row).id;
        }
        if (ids.size() < 2) {
            const int row = m->rowOf(ids.value(0));
            QVERIFY(row >= 0);
            Tag extra = m->tagAt(row);
            extra.address = 400;
            extra.name = QStringLiteral("Extra");
            ids << m->tagAt(m->addTag(extra)).id;
        }
        for (TagId id : ids.mid(0, 2))
            QVERIFY(m->setAddress(id, quint16(m->tagAt(m->rowOf(id)).address + 1000)));
        QTRY_COMPARE(d.informations.size(), 1);
        QVERIFY(d.informations.first().contains(QStringLiteral("2 tags are no longer writable")));
        noUnexpected();
    }

    void openExampleCancelledChangesNothing()
    {
        const int rows = model()->rowCount();
        d.openNames << QString();
        win->actions().openExample->trigger();
        QCOMPARE(d.openCaptions.size(), 1);
        QCOMPARE(model()->rowCount(), rows);
        QVERIFY(win->windowTitle().startsWith(QStringLiteral("Untitled")));
        noUnexpected();
    }

    void openExampleAsksAboutUnsavedChanges()
    {
        ctl->setModified(true);
        d.answers << QMessageBox::Cancel;
        win->actions().openExample->trigger();
        QCOMPARE(d.questions.size(), 1);
        QVERIFY(d.openCaptions.isEmpty()); // cancelled before the file dialog
        QVERIFY(modified());
        noUnexpected();
    }

    void modifiedFlagAndRoundTrip()
    {
        const QString file = P(QStringLiteral("flags.mbproj"));
        QVERIFY(!modified());

        // First change, then Save asks for a name.
        auto spins = win->connectionBar()->findChildren<QSpinBox *>();
        QVERIFY(spins.size() >= 4);
        spins.at(0)->setValue(1503); // port
        QVERIFY(modified());
        d.saveNames << file;
        win->actions().saveProject->trigger();
        QVERIFY(!modified());
        QVERIFY(QFileInfo::exists(file));
        QVERIFY(win->windowTitle().startsWith(QStringLiteral("flags")));

        const std::function<void()> edits[] = {
            [&] { model()->setData(model()->index(2, TagTableModel::Name), QStringLiteral("Edited")); },
            [&] { win->actions().oneBasedAddresses->setChecked(true); },
            [&] {
                // A user edit in the Analysis panel (setSettings does not emit settingsChanged).
                AnalysisSettings a = win->analysisPanel()->settings();
                a.guideLines = !a.guideLines;
                win->analysisPanel()->setSettings(a);
                emit win->analysisPanel()->settingsChanged();
            },
            [&] {
                QMenu *menu = win->tagTable()->headerMenu();
                QAction *a = menu->findChild<QAction *>(
                    QStringLiteral("columnAction_%1").arg(int(TagTableModel::Offset)));
                QVERIFY(a);
                a->trigger();
                delete menu;
            },
            [&] { spins.at(1)->setValue(7); }, // unit id
        };
        for (const auto &edit : edits) {
            edit();
            QVERIFY(modified());
            QVERIFY(win->isWindowModified());
            win->actions().saveProject->trigger(); // known path: no dialog
            QVERIFY(!modified());
        }
        QCOMPARE(model()->addressBase(), 1);

        const bool guide = win->analysisPanel()->settings().guideLines;
        const QStringList hidden = win->tagTable()->hiddenColumns();
        stopApp();
        startApp();
        QVERIFY(ctl->openProject(file));
        QCOMPARE(model()->tagAt(2).name, QStringLiteral("Edited"));
        QCOMPARE(model()->addressBase(), 1);
        QVERIFY(win->actions().oneBasedAddresses->isChecked());
        QCOMPARE(win->analysisPanel()->settings().guideLines, guide);
        QCOMPARE(win->tagTable()->hiddenColumns(), hidden);
        QCOMPARE(win->connectionBar()->settings().port, quint16(1503));
        QCOMPARE(win->connectionBar()->settings().unitId, 7);
        QVERIFY(!modified());
        noUnexpected();
    }

    // ---- live connection -----------------------------------------------------------------

    void connectAndPoll()
    {
        connectLive();
        QVERIFY(ctl->m_writes->m_connected);
        QCOMPARE(connectButton()->text(), QStringLiteral("Disconnect"));
        QTRY_VERIFY_WITH_TIMEOUT(ctl->m_recorder.size() >= 5, 8000);
        const int sine = model()->rowOf(1);
        QTRY_VERIFY_WITH_TIMEOUT(
            model()->data(model()->index(sine, TagTableModel::Value), Qt::EditRole).isValid(), 5000);
        QVERIFY(model()->goodValue(1).has_value());
        QVERIFY(!modified()); // connecting is not a project change
        // Live values land in the plot too (refresh timer).
        QTRY_VERIFY_WITH_TIMEOUT(pointsIn(win->trendPlot()->plot()) > 0, 3000);

        // A tag edit while connected re-pushes the tags to the worker.
        model()->setData(model()->index(0, TagTableModel::Name), QStringLiteral("Sine2"));
        QVERIFY(modified());
        const qsizetype before = ctl->m_recorder.size();
        QTRY_VERIFY_WITH_TIMEOUT(ctl->m_recorder.size() > before + 2, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(ctl->m_tagsApplied == ctl->m_tagsGeneration, 3000);

        disconnectLive();
        QVERIFY(!ctl->m_writes->m_connected);
        QVERIFY(!model()->data(model()->index(sine, TagTableModel::Value), Qt::EditRole).isValid());
        QVERIFY(connectButton()->text() == QStringLiteral("Connect"));
        QVERIFY(ctl->m_recorder.size() > 0); // the recording is kept

        // Loading a project while connected disconnects first.
        connectLive();
        d.answers << QMessageBox::Discard; // modified (renamed tag)
        win->actions().newProject->trigger();
        waitState(ConnectionState::Disconnected);
        QCOMPARE(model()->rowCount(), 0);
        noUnexpected();
    }

    /// Writes `value` as float32 CDAB to HR 150-151 through a verified writable tag and waits
    /// until the poll reads it back. The demo sines are too steep for a 3-reading detection.
    void storeFloatCdab(double value, TagId *idOut = nullptr)
    {
        Tag w;
        w.name = QStringLiteral("Stored");
        w.area = Area::HoldingRegister;
        w.address = 150;
        w.type = ValueType::Float32;
        w.byteOrder = ByteOrder::CDAB;
        w.writable = true;
        const TagId id = model()->tagAt(model()->addTag(w)).id;
        if (idOut)
            *idOut = id;
        QTRY_VERIFY_WITH_TIMEOUT(model()->goodValue(id).has_value(), 8000); // a 32-bit write needs a live value
        // A new tag on registers that read 0 cannot be detected: it stays unconfirmed, and the
        // write asks to confirm its encoding first.
        QVERIFY(!model()->tagAt(model()->rowOf(id)).encodingVerified);
        d.encodingAnswers << WriteController::EncodingAnswer::Confirm;
        d.confirms << true;
        QVERIFY(model()->setData(model()->index(model()->rowOf(id), TagTableModel::Value), value));
        QTRY_VERIFY_WITH_TIMEOUT(model()->goodValue(id) && qAbs(*model()->goodValue(id) - value) < 0.01,
                                 8000);
    }

    void encodingDetectedOnLiveTag()
    {
        connectLive();
        TagId stored = 0;
        storeFloatCdab(52.3, &stored);
        QVERIFY(model()->tagAt(model()->rowOf(stored)).encodingVerified);
        // A new tag on the same registers that reads them as ABCD is corrected.
        Tag t;
        t.name = QStringLiteral("Probe");
        t.area = Area::HoldingRegister;
        t.address = 150;
        t.type = ValueType::Float32;
        t.byteOrder = ByteOrder::ABCD;
        const TagId id = model()->tagAt(model()->addTag(t)).id;
        QVERIFY(ctl->m_encoding->isPending(id));
        QTRY_VERIFY_WITH_TIMEOUT(model()->tagAt(model()->rowOf(id)).byteOrder == ByteOrder::CDAB, 8000);
        const Tag &now = model()->tagAt(model()->rowOf(id));
        QVERIFY(now.type == ValueType::Float32);
        QVERIFY(!now.encodingVerified);
        QVERIFY(!ctl->m_encoding->isPending(id));
        QVERIFY(modified());
        // The corrected tag reads the stored value once the worker has the new tags.
        QTRY_VERIFY_WITH_TIMEOUT(model()->goodValue(id) && qAbs(*model()->goodValue(id) - 52.3) < 0.01,
                                 8000);
        noUnexpected();
        QVERIFY(d.encodingReviews.isEmpty());
    }

    void encodingCheckOnConnect()
    {
        connectLive();
        storeFloatCdab(52.3);
        disconnectLive();
        // A loaded project whose tag has the wrong byte order: flagged unverified on connect.
        QList<Tag> tags = model()->tags();
        Tag t;
        t.id = 40;
        t.name = QStringLiteral("Wrong order");
        t.area = Area::HoldingRegister;
        t.address = 150;
        t.type = ValueType::Float32;
        t.byteOrder = ByteOrder::ABCD;
        tags << t;
        model()->setTags(tags, 41);
        ctl->m_encoding->onTagsReplaced();
        ctl->pushTags();
        d.allowEncodingReview = true;
        connectLive();
        QTRY_VERIFY_WITH_TIMEOUT(!d.encodingReviews.isEmpty(), 8000);
        const QString text = d.encodingReviews.first();
        QVERIFY2(text.contains(QStringLiteral("<li>'Wrong order' (HR ")), qPrintable(text));
        QVERIFY2(text.contains(QStringLiteral(" as float32 ABCD, <b>52.3</b> as float32 CDAB</li>")),
                 qPrintable(text));
        const Tag &now = model()->tagAt(model()->rowOf(40));
        QVERIFY(!now.encodingVerified);
        QVERIFY(now.byteOrder == ByteOrder::ABCD); // only flagged, not changed
        QCOMPARE(d.encodingReviews.size(), 1);
        QVERIFY(d.encodingDialogs.isEmpty());
        noUnexpected();
    }

    /// An int16 tag at `address` added while connected to the default server (float32 52.3 CDAB at
    /// HR 110-111).
    TagId addInt16(const QString &name, quint16 address)
    {
        Tag t;
        t.name = name;
        t.area = Area::HoldingRegister;
        t.address = address;
        t.type = ValueType::Int16;
        return model()->tagAt(model()->addTag(t)).id;
    }

    void splitCheckChangesToFloat()
    {
        connectLive();
        d.splitAnswers << EncodingMonitor::SplitAnswer::Change;
        const TagId id = addInt16(QStringLiteral("Setpoint"), 110);
        QVERIFY(model()->tagAt(model()->rowOf(id)).encodingVerified); // not flagged while waiting
        QTRY_VERIFY_WITH_TIMEOUT(!d.splitTexts.isEmpty(), 8000);
        const QString split = d.splitTexts.first();
        QVERIFY2(split.contains(QStringLiteral("<b>'Setpoint' is probably half of a float32 value.</b>")),
                 qPrintable(split));
        QVERIFY2(split.contains(QStringLiteral("As int16 (HR 110):</td><td>13107</td>")),
                 qPrintable(split));
        QVERIFY2(split.contains(
                     QStringLiteral("As float32 CDAB (HR 110-111):</td><td><b>52.3</b>")),
                 qPrintable(split));
        QCOMPARE(d.splitChanges.first(), QStringLiteral("Change to float32 CDAB at HR 110"));
        QCOMPARE(d.splitKeeps.first(), QStringLiteral("Keep int16"));
        const Tag &now = model()->tagAt(model()->rowOf(id));
        QVERIFY(now.type == ValueType::Float32);
        QVERIFY(now.byteOrder == ByteOrder::CDAB);
        QCOMPARE(now.address, quint16(110));
        QVERIFY(now.encodingVerified);
        QVERIFY(model()->encodingNote(id).isEmpty());
        QVERIFY(!ctl->m_encoding->isPending(id));
        QTRY_VERIFY_WITH_TIMEOUT(model()->goodValue(id) && qAbs(*model()->goodValue(id) - 52.3) < 0.01,
                                 8000);
        QCOMPARE(d.splitTexts.size(), 1);
        QVERIFY(d.encodingDialogs.isEmpty());
        noUnexpected();
    }

    void splitCheckFlagsAndKeeps()
    {
        connectLive();
        d.splitAnswers << EncodingMonitor::SplitAnswer::Later;
        const TagId id = addInt16(QStringLiteral("Setpoint"), 110);
        QTRY_VERIFY_WITH_TIMEOUT(!d.splitTexts.isEmpty(), 8000);
        QVERIFY(!model()->tagAt(model()->rowOf(id)).encodingVerified);
        QCOMPARE(model()->encodingNote(id), QStringLiteral("HR 110-111 read as float32 CDAB give 52.3"));
        QVERIFY(model()->tagAt(model()->rowOf(id)).type == ValueType::Int16);
        // "Detect encoding..." on the flagged tag asks again; Keep verifies it.
        d.splitAnswers << EncodingMonitor::SplitAnswer::Keep;
        emit win->tagTable()->detectEncodingRequested(id);
        QTRY_COMPARE_WITH_TIMEOUT(d.splitTexts.size(), 2, 8000);
        QTRY_VERIFY_WITH_TIMEOUT(model()->tagAt(model()->rowOf(id)).encodingVerified, 8000);
        QVERIFY(model()->encodingNote(id).isEmpty());
        QVERIFY(model()->tagAt(model()->rowOf(id)).type == ValueType::Int16);
        noUnexpected();
    }

    void splitCheckUpperHalfMovesDown()
    {
        connectLive();
        d.splitAnswers << EncodingMonitor::SplitAnswer::Change;
        const TagId id = addInt16(QStringLiteral("Hi"), 111);
        QTRY_VERIFY_WITH_TIMEOUT(!d.splitTexts.isEmpty(), 8000);
        QCOMPARE(d.splitChanges.first(), QStringLiteral("Change to float32 CDAB at HR 110"));
        const Tag &now = model()->tagAt(model()->rowOf(id));
        QCOMPARE(now.address, quint16(110));
        QVERIFY(now.type == ValueType::Float32);
        QVERIFY(now.byteOrder == ByteOrder::CDAB);
        QTRY_VERIFY_WITH_TIMEOUT(model()->goodValue(id) && qAbs(*model()->goodValue(id) - 52.3) < 0.01,
                                 8000);
        noUnexpected();
    }

    // Keep int16 is remembered in the project: reconnecting raises no new prompt.
    void splitCheckKeepSurvivesReconnect()
    {
        connectLive();
        d.splitAnswers << EncodingMonitor::SplitAnswer::Keep;
        const TagId id = addInt16(QStringLiteral("Setpoint"), 110);
        QTRY_VERIFY_WITH_TIMEOUT(!d.splitTexts.isEmpty(), 8000);
        QTRY_VERIFY_WITH_TIMEOUT(model()->tagAt(model()->rowOf(id)).confirmed16Bit, 8000);
        disconnectLive();
        connectLive();
        QTest::qWait(1500); // the on-connect pass is over after 10 batches
        QCOMPARE(d.splitTexts.size(), 1);
        QVERIFY(d.encodingReviews.isEmpty());
        QVERIFY(model()->tagAt(model()->rowOf(id)).encodingVerified);
        noUnexpected();
    }

    // Decide later: the tag stays flagged, but reconnecting in the same session does not ask again.
    void splitCheckLaterNotAskedAgainOnReconnect()
    {
        connectLive();
        d.splitAnswers << EncodingMonitor::SplitAnswer::Later;
        const TagId id = addInt16(QStringLiteral("Setpoint"), 110);
        QTRY_VERIFY_WITH_TIMEOUT(!d.splitTexts.isEmpty(), 8000);
        disconnectLive();
        connectLive();
        QTest::qWait(1500);
        QCOMPARE(d.splitTexts.size(), 1);
        QVERIFY(d.encodingReviews.isEmpty());
        QVERIFY(!model()->tagAt(model()->rowOf(id)).encodingVerified);
        noUnexpected();
    }

    void exampleProjectsRaiseNoSplitPrompt()
    {
        for (const QString &file : {QStringLiteral(MC_EXAMPLES_DIR "/demo.mbproj"),
                                    QStringLiteral(MC_EXAMPLES_DIR "/cm50.mbproj")}) {
            QVERIFY(ctl->openProject(file));
            const QList<Tag> before = model()->tags();
            connectLive();
            // Let every tag read a few times: the on-connect pass is over after 10 batches.
            QTest::qWait(1500);
            QVERIFY2(d.splitTexts.isEmpty(), qPrintable(d.splitTexts.join(QLatin1Char('\n'))));
            QVERIFY2(d.encodingReviews.isEmpty(), qPrintable(d.encodingReviews.join(QLatin1Char('\n'))));
            for (const Tag &tag : model()->tags()) {
                QVERIFY2(tag.encodingVerified, qPrintable(tag.name));
                QVERIFY2(model()->encodingNote(tag.id).isEmpty(), qPrintable(tag.name));
            }
            QVERIFY(model()->tags() == before);
            disconnectLive();
        }
        noUnexpected();
    }

    // A strict server (like a CM50) refuses an int16 tag on half of a float32: the monitor reads
    // the pair and offers the 32-bit encoding.
    void refusedReadOffersTheThirtyTwoBitEncoding()
    {
        connectLive(true);
        QStringList intros;
        d.onEncodingDialog = [&intros](EncodingDialog &dialog) {
            if (auto *intro = dialog.findChild<QLabel *>(QStringLiteral("introLabel")))
                intros << intro->text();
            dialog.setDisplayValue(QStringLiteral("52.3"));
            return true;
        };
        const TagId id = addInt16(QStringLiteral("Setpoint"), 110);
        QTRY_VERIFY_WITH_TIMEOUT(!d.encodingDialogs.isEmpty(), 8000);
        QCOMPARE(intros.size(), 1);
        QVERIFY2(intros[0].contains(QStringLiteral("'Setpoint' (HR 110, int16) can't be read alone.")),
                 qPrintable(intros[0]));
        QVERIFY2(intros[0].contains(QStringLiteral("HR 110-111 can be read as a 32-bit value")),
                 qPrintable(intros[0]));
        const Tag &now = model()->tagAt(model()->rowOf(id));
        QVERIFY(now.type == ValueType::Float32);
        QVERIFY(now.byteOrder == ByteOrder::CDAB);
        QCOMPARE(now.address, quint16(110));
        QVERIFY(now.encodingVerified);
        QVERIFY(model()->encodingNote(id).isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(model()->goodValue(id) && qAbs(*model()->goodValue(id) - 52.3) < 0.01,
                                 8000);
        QCOMPARE(d.encodingDialogs.size(), 1);
        QVERIFY(d.splitTexts.isEmpty());
        noUnexpected();
    }

    // Polled in one block with the refused tag, a plain neighbour keeps reading and gets no dialog.
    void refusedReadDoesNotInvolveBlockMates()
    {
        connectLive(true);
        int dialogsFor = 0;
        d.onEncodingDialog = [&dialogsFor](EncodingDialog &dialog) {
            ++dialogsFor;
            dialog.setDisplayValue(QStringLiteral("52.3"));
            return true;
        };
        const TagId mate = addInt16(QStringLiteral("Mate"), 100);
        QTRY_VERIFY_WITH_TIMEOUT(model()->goodValue(mate).has_value(), 8000);
        const TagId refused = addInt16(QStringLiteral("Setpoint"), 110);
        // The neighbour reads Good all the way through.
        for (int i = 0; i < 30 && model()->tagAt(model()->rowOf(refused)).type == ValueType::Int16; ++i) {
            QVERIFY(model()->goodValue(mate).has_value());
            QTest::qWait(100);
        }
        QTRY_VERIFY_WITH_TIMEOUT(model()->goodValue(refused)
                                     && qAbs(*model()->goodValue(refused) - 52.3) < 0.01,
                                 8000);
        for (int i = 0; i < 10; ++i) {
            QVERIFY(model()->goodValue(mate).has_value());
            QTest::qWait(100);
        }
        QCOMPARE(dialogsFor, 1);
        QCOMPARE(d.encodingDialogs.size(), 1);
        QVERIFY(d.encodingDialogs.first().contains(QStringLiteral("Setpoint")));
        const Tag &m = model()->tagAt(model()->rowOf(mate));
        QVERIFY(m.type == ValueType::Int16);
        QCOMPARE(m.address, quint16(100));
        QVERIFY(m.encodingVerified);
        noUnexpected();
    }

    void refusedReadOfUpperHalfEndsAtTheFirstRegister()
    {
        connectLive(true);
        d.onEncodingDialog = [](EncodingDialog &dialog) {
            dialog.setDisplayValue(QStringLiteral("52.3"));
            return true;
        };
        const TagId id = addInt16(QStringLiteral("Hi"), 111);
        QTRY_VERIFY_WITH_TIMEOUT(model()->tagAt(model()->rowOf(id)).type == ValueType::Float32, 8000);
        const Tag &now = model()->tagAt(model()->rowOf(id));
        QCOMPARE(now.address, quint16(110));
        QVERIFY(now.byteOrder == ByteOrder::CDAB);
        QTRY_VERIFY_WITH_TIMEOUT(model()->goodValue(id) && qAbs(*model()->goodValue(id) - 52.3) < 0.01,
                                 8000);
        noUnexpected();
    }

    void refusedReadCancelledStaysFlagged()
    {
        connectLive(true);
        d.onEncodingDialog = [](EncodingDialog &) { return false; };
        const TagId id = addInt16(QStringLiteral("Setpoint"), 110);
        QTRY_VERIFY_WITH_TIMEOUT(!d.encodingDialogs.isEmpty(), 8000);
        const Tag &now = model()->tagAt(model()->rowOf(id));
        QVERIFY(now.type == ValueType::Int16);
        QVERIFY(!now.encodingVerified);
        QCOMPARE(model()->encodingNote(id),
                 QStringLiteral("HR 110 can't be read alone; HR 110-111 can be read as a 32-bit value"));
        QTest::qWait(500);
        QCOMPARE(d.encodingDialogs.size(), 1);
        noUnexpected();
    }

    // The example projects map whole 32-bit values: a strict server raises nothing.
    void exampleProjectsRaiseNothingOnAStrictServer()
    {
        bool first = true;
        for (const QString &file : {QStringLiteral(MC_EXAMPLES_DIR "/demo.mbproj"),
                                    QStringLiteral(MC_EXAMPLES_DIR "/cm50.mbproj")}) {
            QVERIFY(ctl->openProject(file));
            const QList<Tag> before = model()->tags();
            connectLive(first);
            first = false;
            QTest::qWait(1500);
            QVERIFY2(d.encodingDialogs.isEmpty(), qPrintable(d.encodingDialogs.join(QLatin1Char('\n'))));
            QVERIFY2(d.splitTexts.isEmpty(), qPrintable(d.splitTexts.join(QLatin1Char('\n'))));
            QVERIFY2(d.encodingReviews.isEmpty(), qPrintable(d.encodingReviews.join(QLatin1Char('\n'))));
            QVERIFY(model()->tags() == before);
            disconnectLive();
        }
        noUnexpected();
    }

    void detectEncodingFromTagTable()
    {
        connectLive();
        QTRY_VERIFY_WITH_TIMEOUT(model()->goodValue(10).has_value(), 5000);
        QString seen;
        d.onEncodingDialog = [&seen](EncodingDialog &dialog) {
            seen = dialog.windowTitle();
            return false;
        };
        emit win->tagTable()->detectEncodingRequested(10);
        QCOMPARE(d.encodingDialogs.size(), 1);
        QCOMPARE(seen, QStringLiteral("Detect encoding - Float sine (CDAB)"));
        QVERIFY(model()->tagAt(model()->rowOf(10)).encodingVerified);
        noUnexpected();
    }

    void writes()
    {
        const int sp = model()->rowOf(8);
        const QModelIndex spValue = model()->index(sp, TagTableModel::Value);
        QSignalSpy sent(ctl->m_writes, &WriteController::writeRegisters);

        // Not connected: only a status message, no dialog.
        QVERIFY(model()->setData(spValue, 100.0));
        QCOMPARE(sent.count(), 0);
        QVERIFY(d.confirmTexts.isEmpty());

        connectLive();
        QTRY_VERIFY_WITH_TIMEOUT(model()->goodValue(8).has_value(), 5000);

        // Not writable: refused by the model.
        QVERIFY(!model()->setData(model()->index(model()->rowOf(1), TagTableModel::Value), 1.0));

        // Confirmed write comes back through the poll.
        d.confirms << true;
        QVERIFY(model()->setData(spValue, 500.0));
        QCOMPARE(d.confirmTexts.size(), 1);
        QVERIFY(d.confirmTexts.first().contains(QStringLiteral("Setpoint")));
        QCOMPARE(sent.count(), 1);
        QTRY_VERIFY_WITH_TIMEOUT(model()->goodValue(8) && qFuzzyCompare(*model()->goodValue(8), 500.0), 5000);

        // Declined: nothing is sent.
        d.confirms << false;
        QVERIFY(model()->setData(spValue, 700.0));
        QCOMPARE(sent.count(), 1);
        QTest::qWait(400);
        QCOMPARE(*model()->goodValue(8), 500.0);

        // Outside the write limits (0..2000): warning, no confirmation, no write.
        QVERIFY(model()->setData(spValue, 5000.0));
        QCOMPARE(d.writeWarnings.size(), 1);
        QVERIFY(d.writeWarnings.first().contains(QStringLiteral("accepts")));
        d.writeWarnings.clear();
        QCOMPARE(sent.count(), 1);
        QCOMPARE(d.confirmTexts.size(), 2);

        // Quick write: confirmed with "don't ask again", then the next one is silent.
        d.quickAnswers << WriteController::QuickAnswer{true, true};
        ctl->m_writes->requestQuickWrite(8, 300.0);
        QCOMPARE(sent.count(), 2);
        QVERIFY(!ctl->m_writes->quickConfirm());
        QVERIFY(!win->actions().confirmQuickWrites->isChecked());
        QTRY_VERIFY_WITH_TIMEOUT(model()->goodValue(8) && qFuzzyCompare(*model()->goodValue(8), 300.0), 5000);
        ctl->m_writes->requestQuickWrite(8, 400.0);
        QCOMPARE(sent.count(), 3);
        QTRY_VERIFY_WITH_TIMEOUT(model()->goodValue(8) && qFuzzyCompare(*model()->goodValue(8), 400.0), 5000);
        win->actions().confirmQuickWrites->setChecked(true);
        QVERIFY(ctl->m_writes->quickConfirm());

        // Back to 0 so later tests (the server is restarted anyway) see a clean setpoint.
        d.confirms << true;
        model()->setData(spValue, 0.0);
        QTRY_VERIFY_WITH_TIMEOUT(model()->goodValue(8) && qFuzzyIsNull(*model()->goodValue(8)), 5000);
        noUnexpected();
    }

    // A device that rejects FC16: a warning explains it; there is no FC06 fallback any more.
    void fc16RejectionWarns()
    {
        connectLive();
        QTRY_VERIFY_WITH_TIMEOUT(ctl->m_recorder.size() >= 3, 5000);
        WriteController *w = ctl->m_writes;
        const ModbusResult illegal{ModbusError::Exception, 1, QStringLiteral("Illegal function")};

        w->m_pending.insert(900, {11}); // a 32-bit tag
        w->onWriteFinished(900, illegal);
        QCOMPARE(d.writeWarnings.size(), 1);
        QVERIFY(d.writeWarnings.at(0).contains(QStringLiteral("does not accept FC16")));
        QVERIFY(d.writeWarnings.at(0).contains(QStringLiteral("Nothing was written.")));
        QVERIFY(!d.writeWarnings.at(0).contains(QStringLiteral("FC06")));
        QVERIFY(!modified());

        // A 16-bit failure, another exception, or a success never warns.
        w->m_pending.insert(901, {8});
        w->onWriteFinished(901, illegal);
        w->m_pending.insert(902, {11});
        w->onWriteFinished(902, ModbusResult{ModbusError::Timeout, 0, QStringLiteral("Timed out")});
        w->m_pending.insert(903, {8});
        w->onWriteFinished(903, ModbusResult{});
        QCOMPARE(d.writeWarnings.size(), 1);
        d.writeWarnings.clear();
        noUnexpected();
    }

    // The obsolete FC06-only value in the saved settings is ignored and removed on the next connect.
    void legacySingleRegisterWritesSettingIsDropped()
    {
        {
            QSettings q;
            q.setValue(QStringLiteral("connection/lastSingleRegisterWrites"), true);
            q.sync();
        }
        win->actions().newProject->trigger(); // reads the saved connection settings
        connectLive();     // stores them again
        QSettings q;
        QVERIFY(!q.contains(QStringLiteral("connection/lastSingleRegisterWrites")));
        QVERIFY(q.contains(QStringLiteral("connection/lastPort")));
        noUnexpected();
    }

    void clearDataPrompt()
    {
        feedStep();
        QVERIFY(ctl->m_recorder.size() > 0);

        d.answers << QMessageBox::No;
        emit win->trendPlot()->clearDataRequested();
        QCOMPARE(d.questions.size(), 1);
        QTest::qWait(200);
        QCOMPARE(ctl->m_recorder.size(), qsizetype(301));
        QVERIFY(pointsIn(win->trendPlot()->plot()) > 0);

        win->trendPlot()->cursors()->setC1(3.0);
        d.answers << QMessageBox::Yes;
        emit win->trendPlot()->clearDataRequested();
        QTRY_COMPARE_WITH_TIMEOUT(ctl->m_recorder.size(), qsizetype(0), 3000);
        QCOMPARE(pointsIn(win->trendPlot()->plot()), 0);
        QVERIFY(!win->trendPlot()->cursors()->hasC1());

        // Empty recording: no question.
        emit win->trendPlot()->clearDataRequested();
        QTest::qWait(100);
        QCOMPARE(d.questions.size(), 2);
        noUnexpected();
    }

    // ---- exports -------------------------------------------------------------------------

    void exportImageAndCsv()
    {
        feedStep();
        win->trendPlot()->cursors()->setC1(4.0);
        win->trendPlot()->cursors()->setC2(12.0);

        // Image export of the Trend: accepted.
        const QString png = P(QStringLiteral("trend.png"));
        d.onExec = [&](QDialog &dlg) {
            dlg.findChild<QLineEdit *>(QStringLiteral("exportPath"))->setText(png);
            dlg.findChild<QDoubleSpinBox *>(QStringLiteral("exportWidth"))->setValue(300);
            dlg.findChild<QDoubleSpinBox *>(QStringLiteral("exportHeight"))->setValue(200);
            dlg.accept();
        };
        win->actions().exportImage->trigger();
        QCOMPARE(d.execCount, 1);
        QVERIFY(QFileInfo(png).size() > 0);

        // No tabs any more: the Trend plot is always exported; rejected this time.
        d.onExec = [](QDialog &dlg) { dlg.reject(); };
        win->actions().exportImage->trigger();
        QCOMPARE(d.execCount, 2);

        // CSV with the cursor range available.
        const QString csv = P(QStringLiteral("trend.csv"));
        d.onExec = [&](QDialog &dlg) {
            dlg.findChild<QLineEdit *>()->setText(csv);
            dlg.accept();
        };
        win->actions().exportCsv->trigger();
        QCOMPARE(d.execCount, 3);
        QFile f(csv);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray text = f.readAll();
        QVERIFY(text.contains("Setpoint"));
        QVERIFY(text.count('\n') >= 100);
        f.close();

        // Without cursors, cancelled.
        win->trendPlot()->cursors()->clear();
        d.onExec = [](QDialog &dlg) { dlg.reject(); };
        win->actions().exportCsv->trigger();
        QCOMPARE(d.execCount, 4);
        noUnexpected();
    }

    void labReportExport()
    {
        feedStep();
        win->trendPlot()->cursors()->setC1(4.0);
        win->trendPlot()->cursors()->setC2(12.0);

        const QString pdf = P(QStringLiteral("report.pdf"));
        d.saveNames << pdf;
        d.onExec = [](QDialog &dlg) {
            dlg.findChild<QLineEdit *>(QStringLiteral("studentsEdit"))->setText(QStringLiteral("Ann"));
            dlg.findChild<QPlainTextEdit *>(QStringLiteral("commentsEdit"))
                ->setPlainText(QStringLiteral("A comment"));
            dlg.accept();
        };
        win->actions().exportLabReport->trigger();
        QCOMPARE(d.execCount, 1);
        QCOMPARE(d.saveCaptions.size(), 1);
        QVERIFY(QFileInfo(pdf).size() > 0);
        QFile f(pdf);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.read(4), QByteArray("%PDF"));
        f.close();
        // The options are remembered (students yes, comments no).
        QSettings s;
        QCOMPARE(s.value(QStringLiteral("labReport/students")).toString(), QStringLiteral("Ann"));
        QVERIFY(!s.contains(QStringLiteral("labReport/comments")));
        noUnexpected();
    }

    void labReportCancelled()
    {
        // Dialog cancelled: no save dialog, no file.
        d.onExec = [](QDialog &dlg) { dlg.reject(); };
        d.saveNames << P(QStringLiteral("never.pdf"));
        win->actions().exportLabReport->trigger();
        QCOMPARE(d.execCount, 1);
        QVERIFY(d.saveCaptions.isEmpty());
        QVERIFY(!QFileInfo::exists(P(QStringLiteral("never.pdf"))));
        d.saveNames.clear();

        // Save dialog cancelled: no file either.
        d.onExec = [](QDialog &dlg) { dlg.accept(); };
        d.saveNames << QString();
        win->actions().exportLabReport->trigger();
        QCOMPARE(d.execCount, 2);
        QCOMPARE(d.saveCaptions.size(), 1);
        noUnexpected();
    }

    void imageReadoutText()
    {
        feedStep();
        win->trendPlot()->cursors()->setC1(4.0);
        win->trendPlot()->cursors()->setC2(12.0);
        const QString cursorText = win->cursorPanel()->readoutText();
        QVERIFY(!cursorText.isEmpty());
        const QString analysisText = win->analysisPanel()->readoutText();
        // The dialog gets both readouts separately: each check box is enabled when its text is not empty.
        bool cursorEnabled = false;
        bool analysisEnabled = false;
        d.onExec = [&](QDialog &dlg) {
            cursorEnabled = dlg.findChild<QCheckBox *>(QStringLiteral("cursorReadoutCheck"))->isEnabled();
            analysisEnabled = dlg.findChild<QCheckBox *>(QStringLiteral("analysisReadoutCheck"))->isEnabled();
            dlg.reject();
        };
        win->actions().exportImage->trigger();
        QCOMPARE(d.execCount, 1);
        QVERIFY(cursorEnabled);
        QCOMPARE(analysisEnabled, !analysisText.isEmpty());
        noUnexpected();
    }

    void analysisDockExists()
    {
        QVERIFY(win->analysisPanel());
        auto *dock = win->findChild<QDockWidget *>(QStringLiteral("analysisDock"));
        QVERIFY(dock);
        QVERIFY(dock->widget());
        QVERIFY(dock->isAncestorOf(win->analysisPanel()));
        QVERIFY(!win->findChild<QTabWidget *>(QStringLiteral("centralTabs")));
        QCOMPARE(win->centralWidget(), static_cast<QWidget *>(win->trendPlot()));
        QVERIFY(win->tabifiedDockWidgets(win->findChild<QDockWidget *>(QStringLiteral("cursorsDock")))
                    .contains(dock));
        // The setpoint options have their own tab.
        auto *sp = win->findChild<QDockWidget *>(QStringLiteral("setpointsDock"));
        QVERIFY(sp);
        QCOMPARE(sp->widget(), win->analysisPanel()->setpointsPage());
        QVERIFY(sp->isAncestorOf(sp->findChild<QTableWidget *>(QStringLiteral("setpointTable"))));
        QVERIFY(!dock->findChild<QTableWidget *>(QStringLiteral("setpointTable")));
        QVERIFY(win->tabifiedDockWidgets(dock).contains(sp));
    }

    void restoreStateWithoutAnalysisDock()
    {
        // A window state saved by a version without the Analysis dock: only the old docks.
        QByteArray oldState;
        {
            QMainWindow old;
            old.setCentralWidget(new QWidget(&old));
            old.resize(1200, 800);
            auto *tags = new QDockWidget(QStringLiteral("Tags"), &old);
            tags->setObjectName(QStringLiteral("tagsDock"));
            tags->setWidget(new QWidget(tags));
            old.addDockWidget(Qt::BottomDockWidgetArea, tags);
            auto *cursors = new QDockWidget(QStringLiteral("Cursors"), &old);
            cursors->setObjectName(QStringLiteral("cursorsDock"));
            cursors->setWidget(new QWidget(cursors));
            old.addDockWidget(Qt::RightDockWidgetArea, cursors);
            auto *quick = new QDockWidget(QStringLiteral("Quick write"), &old);
            quick->setObjectName(QStringLiteral("quickWriteDock"));
            quick->setWidget(new QWidget(quick));
            old.addDockWidget(Qt::RightDockWidgetArea, quick);
            old.tabifyDockWidget(cursors, quick);
            old.show();
            oldState = old.saveState();
        }
        QVERIFY(!oldState.isEmpty());
        stopApp();
        QSettings s;
        s.setValue(QStringLiteral("mainWindow/state"), oldState);
        s.sync();

        startApp();
        win->show();
        auto *dock = win->findChild<QDockWidget *>(QStringLiteral("analysisDock"));
        QVERIFY(dock);
        QVERIFY(!dock->isFloating());
        QVERIFY(!dock->isHidden());
        QVERIFY(dock->isVisibleTo(win.get()));
        QVERIFY(win->tabifiedDockWidgets(win->findChild<QDockWidget *>(QStringLiteral("cursorsDock")))
                    .contains(dock));
        win->hide();
    }

    void exportAnalysisResults()
    {
        // Nothing to export yet: no dialog even when called directly.
        QVERIFY(!win->actions().exportAnalysisCsv->isEnabled());
        win->actions().exportAnalysisCsv->trigger(); // disabled action: no-op
        QVERIFY(d.saveCaptions.isEmpty());

        feedStep();
        win->trendPlot()->cursors()->setC1(9.0);
        win->trendPlot()->cursors()->setC2(29.0);
        const QList<StepResult> results = win->analysisPanel()->results();
        QVERIFY(!results.isEmpty());
        QVERIFY2(results.first().valid, "the synthetic step produced no valid analysis result");
        QVERIFY(win->actions().exportAnalysisCsv->isEnabled());

        // Cancelled dialog.
        d.saveNames << QString();
        win->actions().exportAnalysisCsv->trigger();
        QCOMPARE(d.saveCaptions.size(), 1);

        // Written.
        const QString out = P(QStringLiteral("analysis.csv"));
        d.saveNames << out;
        emit win->analysisPanel()->exportResultsRequested();
        QFile f(out);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray text = f.readAll();
        QVERIFY(text.contains("Lag"));
        QVERIFY(d.warnings.isEmpty());

        // Failure: the target is a directory / lives in a missing folder.
        d.saveNames << P(QStringLiteral("missing/analysis.csv"));
        win->actions().exportAnalysisCsv->trigger();
        QCOMPARE(d.warnings.size(), 1);
        QVERIFY(d.warnings.first().startsWith(QStringLiteral("Export analysis results")));
        d.warnings.clear();
        noUnexpected();
    }

    // ---- sessions ------------------------------------------------------------------------

    void sessionSaveAndOpen()
    {
        const QString file = makeSessionFile(QStringLiteral("s1"));
        QVERIFY(QFileInfo::exists(file));
        QVERIFY(win->windowTitle().startsWith(QStringLiteral("s1.mbsession")));
        QVERIFY(!win->isWindowModified());

        // Fresh application, as after a restart: open the session (regression for the 1.2
        // bug where the plots stayed empty).
        restart();
        QCOMPARE(ctl->m_recorder.size(), qsizetype(0));
        d.openNames << file;
        win->actions().openSession->trigger();
        QVERIFY(d.unexpected.isEmpty());
        QCOMPARE(ctl->m_recorder.size(), qsizetype(301));
        QVERIFY(ctl->m_sessionLoaded);
        QVERIFY(!win->isWindowModified());
        QVERIFY(win->windowTitle().startsWith(QStringLiteral("s1.mbsession")));
        QVERIFY(pointsIn(win->trendPlot()->plot()) > 0);
        QVERIFY(win->trendPlot()->cursors()->hasC1());
        QVERIFY(win->trendPlot()->cursors()->hasC2());
        QVERIFY(qAbs(win->trendPlot()->cursors()->c1() - 5.0) < 1e-6);
        QVERIFY(qAbs(win->trendPlot()->cursors()->c2() - 20.0) < 1e-6);
        // The session also stores the cursors in its (legacy) analysis fields.
        {
            Project p;
            Recorder rec;
            SessionCursors sc;
            QVERIFY(loadSession(file, p, rec, sc, nullptr));
            QCOMPARE(sc.analysisC1, sc.trendC1);
            QCOMPARE(sc.analysisC2, sc.trendC2);
        }
        QCOMPARE(model()->rowCount(), 11); // the session's project replaced the tags

        // Save again under the same loaded session: not dirty, name from the session.
        d.saveNames << P(QStringLiteral("s2"));
        win->actions().saveSession->trigger();
        QVERIFY(QFileInfo::exists(P(QStringLiteral("s2.mbsession"))));
        QVERIFY(win->windowTitle().startsWith(QStringLiteral("s2.mbsession")));

        // Cancelled save dialog.
        d.saveNames << QString();
        win->actions().saveSession->trigger();
        QVERIFY(win->windowTitle().startsWith(QStringLiteral("s2.mbsession")));
        noUnexpected();
    }

    void sessionWithoutTrendCursorsFallsBackToAnalysisCursors()
    {
        // A session written before v1.2.6 may only have cursors in the former Analysis tab.
        feedStep();
        SessionCursors old;
        old.analysisC1 = 9.0;
        old.analysisC2 = 29.0;
        const QString file = P(QStringLiteral("legacy.mbsession"));
        QVERIFY(saveSession(file, ctl->currentProject(), ctl->m_recorder, old, nullptr));
        restart();
        d.openNames << file;
        win->actions().openSession->trigger();
        QVERIFY(win->trendPlot()->cursors()->hasC1());
        QVERIFY(win->trendPlot()->cursors()->hasC2());
        QVERIFY(qAbs(win->trendPlot()->cursors()->c1() - 9.0) < 1e-6);
        QVERIFY(qAbs(win->trendPlot()->cursors()->c2() - 29.0) < 1e-6);
        noUnexpected();
    }

    void analysisSettingsRoundTripWithProject()
    {
        QVERIFY(!modified());
        AnalysisSettings a = win->analysisPanel()->settings();
        QCOMPARE(a.pvTagId, TagId(7)); // demo project: Lag
        QCOMPARE(a.deltaCoTagId, TagId(8));
        QCOMPARE(a.setpointTagIds, QList<TagId>{7});
        a.percents = {0.0, 50.0};
        a.guideLines = !a.guideLines;
        win->analysisPanel()->setSettings(a);
        emit win->analysisPanel()->settingsChanged();
        QVERIFY(modified());

        const QString file = P(QStringLiteral("analysis.mbproj"));
        d.saveNames << file;
        win->actions().saveProject->trigger();
        QVERIFY(!modified());
        stopApp();
        startApp();
        QVERIFY(ctl->openProject(file));
        const AnalysisSettings b = win->analysisPanel()->settings();
        QCOMPARE(b.percents, a.percents);
        QCOMPARE(b.guideLines, a.guideLines);
        QCOMPARE(b.pvTagId, a.pvTagId);
        QCOMPARE(b.setpointTagIds, a.setpointTagIds);
        QCOMPARE(b.deltaCoTagId, a.deltaCoTagId);
        QVERIFY(b == a);
        // pvTagId / setpointTagIds travel through ProjectIO.
        QVERIFY(!modified());
        noUnexpected();
    }

    void openSessionWithUnsavedRecording()
    {
        const QString file = makeSessionFile(QStringLiteral("s3"));
        ctl->m_recorder.clear();
        record(0, 45); // an unsaved live recording (not a loaded session)

        // Cancel: nothing opened, no file dialog.
        d.answers << QMessageBox::Cancel;
        win->actions().openSession->trigger();
        QCOMPARE(d.questions.size(), 1);
        QVERIFY(d.openCaptions.isEmpty());
        QVERIFY(!ctl->m_sessionLoaded);

        // Save, but the save dialog is cancelled: aborts.
        d.answers << QMessageBox::Save;
        d.saveNames << QString();
        win->actions().openSession->trigger();
        QVERIFY(d.openCaptions.isEmpty());
        QVERIFY(dirty());

        // Save and open: one question, although the project is modified too.
        model()->addTag();
        d.answers << QMessageBox::Save;
        d.saveNames << P(QStringLiteral("s3b"));
        d.openNames << file;
        win->actions().openSession->trigger();
        QCOMPARE(d.questions.size(), 3);
        QVERIFY(QFileInfo::exists(P(QStringLiteral("s3b.mbsession"))));
        QVERIFY(ctl->m_sessionLoaded);

        // Discard, but the file dialog is cancelled: the recording is still there and unsaved.
        restart();
        record(0, 45);
        autosaveNow();
        d.answers << QMessageBox::Discard;
        d.openNames << QString();
        win->actions().openSession->trigger();
        QCOMPARE(ctl->m_recorder.size(), qsizetype(46));
        QVERIFY(dirty());
        QCOMPARE(recoveryFiles().size(), 1);

        // Discard and open.
        d.answers << QMessageBox::Discard;
        d.openNames << file;
        win->actions().openSession->trigger();
        QCOMPARE(d.questions.size(), 2);
        QVERIFY(ctl->m_sessionLoaded);
        QVERIFY(!dirty());
        QVERIFY(recoveryFiles().isEmpty());
        QVERIFY(pointsIn(win->trendPlot()->plot()) > 0);

        // A cancelled file dialog keeps the loaded session, without a question.
        d.openNames << QString();
        win->actions().openSession->trigger();
        QVERIFY(ctl->m_sessionLoaded);
        noUnexpected();
    }

    void continueRecording()
    {
        const QString file = makeSessionFile(QStringLiteral("c1"));
        restart();
        d.openNames << file;
        win->actions().openSession->trigger();
        QCOMPARE(ctl->m_recorder.size(), qsizetype(301));
        const double oldLast = ctl->m_recorder.timeAt(300);

        // Cancel: no connection is attempted.
        d.continueChoices << CC::Cancel;
        QVERIFY(m_server.start());
        {
            ConnectionSettings s = win->connectionBar()->settings();
            s.host = QStringLiteral("127.0.0.1");
            s.port = m_server.port();
            s.pollPeriodMs = 100;
            win->connectionBar()->setSettings(s);
        }
        connectButton()->click();
        QTest::qWait(500);
        QVERIFY(ctl->m_state == ConnectionState::Disconnected);
        QCOMPARE(ctl->m_recorder.size(), qsizetype(301));
        QVERIFY(ctl->m_sessionLoaded);

        // Continue: old rows stay, a gap row follows, then new rows with later times.
        d.continueChoices << CC::Continue;
        connectButton()->click();
        waitState(ConnectionState::Connected);
        QTRY_VERIFY_WITH_TIMEOUT(ctl->m_recorder.size() >= 301 + 1 + 4, 8000);
        QCOMPARE(ctl->m_recorder.timeAt(300), oldLast);
        QVERIFY(ctl->m_recorder.timeAt(301) > oldLast);
        QVERIFY(std::isnan(ctl->m_recorder.valueAt(301, 7)));
        QVERIFY(std::isnan(ctl->m_recorder.valueAt(301, 8)));
        for (qsizetype i = 302; i < ctl->m_recorder.size(); ++i) {
            QVERIFY(ctl->m_recorder.timeAt(i) > ctl->m_recorder.timeAt(301));
            QVERIFY(ctl->m_recorder.timeAt(i) >= ctl->m_recorder.timeAt(i - 1));
        }
        QVERIFY(std::isfinite(ctl->m_recorder.valueAt(ctl->m_recorder.size() - 1, 1)));
        QVERIFY(ctl->m_timeOffset > oldLast);
        QVERIFY(ctl->m_sessionLoaded);
        QVERIFY(dirty());
        QVERIFY(win->isWindowModified()); // new rows after loading

        disconnectLive();

        // New project with an unsaved recording asks to save the session.
        d.answers << QMessageBox::Cancel;
        win->actions().newProject->trigger();
        QCOMPARE(model()->rowCount(), 11);
        QVERIFY(d.questions.last().contains(QStringLiteral("recording")));
        d.answers << QMessageBox::Save;
        d.saveNames << QString();
        win->actions().newProject->trigger();
        QCOMPARE(model()->rowCount(), 11);

        // Start a new recording is refused while the old one is unsaved and the user cancels.
        d.continueChoices << CC::StartNew;
        d.answers << QMessageBox::Cancel;
        connectButton()->click();
        QTest::qWait(400);
        QVERIFY(ctl->m_state == ConnectionState::Disconnected);
        QVERIFY(ctl->m_sessionLoaded);

        // ... and goes ahead after Discard: the recording starts over from t = 0.
        d.continueChoices << CC::StartNew;
        d.answers << QMessageBox::Discard;
        connectButton()->click();
        waitState(ConnectionState::Connected);
        QTRY_VERIFY_WITH_TIMEOUT(ctl->m_recorder.size() >= 3, 8000);
        QVERIFY(!ctl->m_sessionLoaded);
        QVERIFY(ctl->m_recorder.timeAt(0) < 5.0);
        QVERIFY(ctl->m_recorder.size() < 300);
        QCOMPARE(ctl->m_timeOffset, 0.0);
        QVERIFY(win->windowTitle().startsWith(QStringLiteral("Untitled")));
        disconnectLive();
        noUnexpected();
    }

    void startNewRecording()
    {
        const QString file = makeSessionFile(QStringLiteral("n1"));
        restart();
        d.openNames << file;
        win->actions().openSession->trigger();
        QCOMPARE(ctl->m_recorder.size(), qsizetype(301));

        d.continueChoices << CC::StartNew;
        connectLive();
        QTRY_VERIFY_WITH_TIMEOUT(ctl->m_recorder.size() >= 3, 8000);
        QVERIFY(!ctl->m_sessionLoaded);
        QVERIFY(ctl->m_recorder.timeAt(0) < 5.0);
        QCOMPARE(ctl->m_recorder.capacity(), qsizetype(72000));
        QVERIFY(!win->isWindowModified());
        disconnectLive();
        noUnexpected();
    }

    void openSessionWhileConnectedDropsLiveSamples()
    {
        const QString file = makeSessionFile(QStringLiteral("w1"));
        ctl->m_recorder.clear();
        connectLive();
        QTRY_VERIFY_WITH_TIMEOUT(ctl->m_recorder.size() >= 3, 8000);

        d.openNames << file; // a few seconds of live recording: no question
        win->actions().openSession->trigger();
        QVERIFY(ctl->m_sessionLoaded);
        waitState(ConnectionState::Disconnected);
        QCOMPARE(ctl->m_recorder.size(), qsizetype(301));
        QTest::qWait(500);
        QCOMPARE(ctl->m_recorder.size(), qsizetype(301)); // nothing appended after loading
        QVERIFY(!win->isWindowModified());
        QVERIFY(pointsIn(win->trendPlot()->plot()) > 0);
        noUnexpected();
    }

    void liveSessionRoundTrip()
    {
        connectLive();
        QTRY_VERIFY_WITH_TIMEOUT(ctl->m_recorder.size() >= 20, 10000);
        disconnectLive();
        const qsizetype rows = ctl->m_recorder.size();
        win->trendPlot()->cursors()->setC1(ctl->m_recorder.timeAt(3));
        win->trendPlot()->cursors()->setC2(ctl->m_recorder.timeAt(12));

        d.saveNames << P(QStringLiteral("live"));
        win->actions().saveSession->trigger();
        const QString file = P(QStringLiteral("live.mbsession"));
        QVERIFY(QFileInfo::exists(file));

        restart();
        d.openNames << file;
        win->actions().openSession->trigger();
        QCOMPARE(ctl->m_recorder.size(), rows);
        QVERIFY(pointsIn(win->trendPlot()->plot()) > 0);
        QVERIFY(win->trendPlot()->cursors()->hasC1());
        QVERIFY(win->trendPlot()->cursors()->hasC2());
        noUnexpected();
    }

    // ---- Unsaved recordings and crash recovery ---------------------------------------------

    void recordingDurationTexts()
    {
        QCOMPARE(AppController::durationText(0.0), QStringLiteral("1 s"));
        QCOMPARE(AppController::durationText(45.2), QStringLiteral("45 s"));
        QCOMPARE(AppController::durationText(60.0), QStringLiteral("1 min"));
        QCOMPARE(AppController::durationText(12 * 60 + 59), QStringLiteral("12 min"));
        QCOMPARE(AppController::durationText(3900), QStringLiteral("1 h 05 min"));
    }

    void shortRecordingIsNotAskedAbout()
    {
        record(0, 29);
        QVERIFY(!dirty());
        QVERIFY(!win->isWindowModified());
        ctl->autosaveRecovery();
        QVERIFY(!ctl->m_recovery->isSaving());
        QVERIFY(win->close());
        QVERIFY(d.questions.isEmpty());
        noUnexpected();
    }

    void unsavedRecordingIsAskedAboutOnClose()
    {
        record(0, 29);
        record(30, 30);
        QVERIFY(dirty());
        QVERIFY(win->isWindowModified());
        QVERIFY(!modified()); // the project is not
        record(31, 45);
        autosaveNow();

        d.answers << QMessageBox::Cancel;
        QVERIFY(!win->close());
        QCOMPARE(d.questions.last(),
                 QStringLiteral("Unsaved recording: The recording of the last 45 s is not saved. "
                                "Save it as a session?"));
        d.answers << QMessageBox::Save;
        d.saveNames << QString();
        QVERIFY(!win->close());
        QCOMPARE(recoveryFiles().size(), 1); // still unsaved, still recoverable
        d.answers << QMessageBox::Discard;
        QVERIFY(win->close());
        QVERIFY(recoveryFiles().isEmpty());
        noUnexpected();
    }

    void savingOnCloseAlsoCoversTheProject()
    {
        model()->addTag();
        record(0, 45);
        d.answers << QMessageBox::Save;
        d.saveNames << P(QStringLiteral("close"));
        QVERIFY(win->close());
        QCOMPARE(d.questions.size(), 1);
        QVERIFY(d.questions.first().startsWith(QStringLiteral("Unsaved recording")));
        QVERIFY(d.questions.first().contains(QStringLiteral("The project has unsaved changes too")));
        QVERIFY(QFileInfo::exists(P(QStringLiteral("close.mbsession"))));
        noUnexpected();
    }

    void rowsAfterSavingMakeTheRecordingUnsavedAgain()
    {
        record(0, 45);
        d.saveNames << P(QStringLiteral("again"));
        win->actions().saveSession->trigger();
        QVERIFY(!dirty());
        QVERIFY(!win->isWindowModified());
        record(46, 75); // 29 s since the save
        QVERIFY(!dirty());
        record(76, 76);
        QVERIFY(dirty());
        QVERIFY(win->isWindowModified());
        d.answers << QMessageBox::Discard;
        QVERIFY(win->close());
        QVERIFY(d.questions.last().contains(QStringLiteral("last 30 s")));
        noUnexpected();
    }

    void newAndOpenProjectAskAboutALiveRecording()
    {
        // The recording belongs to the tags that are replaced: it is saved with them, or cleared.
        record(0, 45);
        autosaveNow();
        d.answers << QMessageBox::Cancel;
        win->actions().newProject->trigger();
        QCOMPARE(ctl->m_recorder.size(), qsizetype(46));
        QCOMPARE(recoveryFiles().size(), 1);

        d.answers << QMessageBox::Discard;
        d.openNames << QString(); // the file dialog is cancelled: nothing is lost
        win->actions().openProject->trigger();
        QCOMPARE(ctl->m_recorder.size(), qsizetype(46));
        QVERIFY(dirty());

        d.answers << QMessageBox::Save;
        d.saveNames << P(QStringLiteral("before-new"));
        win->actions().newProject->trigger();
        QCOMPARE(d.questions.size(), 3);
        QVERIFY(d.questions.last().startsWith(QStringLiteral("Unsaved recording")));
        QVERIFY(QFileInfo::exists(P(QStringLiteral("before-new.mbsession"))));
        QCOMPARE(ctl->m_recorder.size(), qsizetype(0));
        QVERIFY(!dirty());
        QVERIFY(recoveryFiles().isEmpty());
        noUnexpected();
    }

    void rowsWithoutReadingsAreNotARecording()
    {
        const auto silent = [this](int from, int to) {
            for (int t = from; t <= to; ++t) {
                SampleBatch b;
                b.t = t;
                TagSample s;
                s.tagId = 1;
                s.quality = Quality::Disconnected;
                b.samples << s;
                emit ctl->m_worker->samplesReady(b);
            }
        };
        silent(0, 90);
        QVERIFY(!dirty());
        QVERIFY(!win->isWindowModified());
        record(91, 111); // 20 s of readings, then the server is switched off
        silent(112, 300);
        QVERIFY(!dirty());
        record(301, 301);
        QVERIFY(dirty());
        noUnexpected();
    }

    void anyNewRowOfAContinuedSessionIsUnsaved()
    {
        const QString file = makeSessionFile(QStringLiteral("any"));
        restart();
        d.openNames << file;
        win->actions().openSession->trigger();
        QVERIFY(!dirty());
        record(40, 40);
        QVERIFY(dirty());
        QVERIFY(win->isWindowModified());
        // New project clears a loaded recording, so it asks.
        d.answers << QMessageBox::Cancel;
        win->actions().newProject->trigger();
        QVERIFY(d.questions.last().contains(QStringLiteral("last 1 s")));
        d.answers << QMessageBox::Discard;
        win->actions().newProject->trigger();
        QVERIFY(!dirty());
        QCOMPARE(ctl->m_recorder.size(), qsizetype(0));
        noUnexpected();
    }

    void clearDataForgetsTheRecording()
    {
        record(0, 45);
        autosaveNow();
        d.answers << QMessageBox::Yes;
        emit win->trendPlot()->clearDataRequested();
        QTRY_COMPARE_WITH_TIMEOUT(ctl->m_recorder.size(), qsizetype(0), 3000);
        QVERIFY(!dirty());
        QVERIFY(!win->isWindowModified());
        QVERIFY(recoveryFiles().isEmpty());
        QCOMPARE(d.questions.size(), 1); // only Clear data's own
        noUnexpected();
    }

    void loadSimulationAsksAboutAnUnsavedRecording()
    {
        record(0, 45);
        const int rows = model()->rowCount();
        chooseSimulation();
        d.answers << QMessageBox::Cancel;
        win->actions().loadSimulation->trigger();
        QVERIFY(d.questions.last().startsWith(QStringLiteral("Unsaved recording")));
        QCOMPARE(model()->rowCount(), rows);
        QVERIFY(fakeSim->calls.isEmpty());

        // Refused after "Discard": nothing changes.
        const QString program = ctl->m_simulatorProgram;
        ctl->m_simulatorProgram = P(QStringLiteral("missing.exe"));
        d.answers << QMessageBox::Discard;
        chooseSimulation();
        win->actions().loadSimulation->trigger();
        QCOMPARE(d.warnings.size(), 1);
        d.warnings.clear();
        QCOMPARE(ctl->m_recorder.size(), qsizetype(46));
        QVERIFY(dirty());

        // Discard and load: the recording is gone.
        ctl->m_simulatorProgram = program;
        d.answers << QMessageBox::Discard;
        chooseSimulation();
        win->actions().loadSimulation->trigger();
        QCOMPARE(fakeSim->calls, QStringList{QStringLiteral("start")});
        QCOMPARE(ctl->m_recorder.size(), qsizetype(0));
        QVERIFY(!dirty());
        noUnexpected();
    }

    void loadSimulationStartsAnEmptyRecording()
    {
        // Saved, so there is nothing to ask, but the new loop must not continue these curves.
        record(0, 45);
        d.saveNames << P(QStringLiteral("before"));
        win->actions().saveSession->trigger();
        chooseSimulation();
        win->actions().loadSimulation->trigger();
        QCOMPARE(fakeSim->calls, QStringList{QStringLiteral("start")});
        QCOMPARE(ctl->m_recorder.size(), qsizetype(0));
        noUnexpected();
    }

    void autosaveRunsOnTheTimerAndStopsWhenSaved()
    {
        ctl->m_recoveryTimer->setInterval(20);
        record(0, 10);
        QTest::qWait(150);
        QVERIFY(recoveryFiles().isEmpty());

        QSignalSpy saved(ctl->m_recovery, &RecoveryStore::saved);
        record(11, 45);
        QVERIFY(saved.wait(10000));
        QCOMPARE(recoveryFiles().size(), 1);
        QTest::qWait(200);
        QCOMPARE(saved.size(), 1); // no new rows, no new snapshot

        record(46, 50);
        QVERIFY(saved.wait(10000));
        Project p;
        Recorder r;
        SessionCursors c;
        QVERIFY(loadSession(QDir(recoveryDir()).filePath(recoveryFiles().first()), p, r, c));
        QCOMPARE(r.size(), qsizetype(51));

        d.saveNames << P(QStringLiteral("auto"));
        win->actions().saveSession->trigger();
        QVERIFY(recoveryFiles().isEmpty());
        QTest::qWait(150);
        QVERIFY(recoveryFiles().isEmpty());
        noUnexpected();
    }

    void autosaveFailureIsReportedOnce()
    {
        QFile blocker(P(QStringLiteral("blocker")));
        QVERIFY(blocker.open(QIODevice::WriteOnly));
        blocker.close();
        ctl->setRecoveryFolder(P(QStringLiteral("blocker/recovery")));

        int reports = 0;
        connect(win->statusBar(), &QStatusBar::messageChanged, win.get(), [&](const QString &text) {
            if (text.startsWith(QStringLiteral("Recovery file not saved: ")))
                ++reports;
        });
        QSignalSpy failed(ctl->m_recovery, &RecoveryStore::failed);
        record(0, 45);
        ctl->autosaveRecovery();
        QVERIFY(failed.wait(10000));
        QCOMPARE(reports, 1);
        win->statusBar()->clearMessage();
        ctl->autosaveRecovery(); // tried again, silently
        QVERIFY(failed.wait(10000));
        QCOMPARE(reports, 1);
        noUnexpected();
    }

    void crashedRecordingIsRestored()
    {
        const QDateTime start(QDate(2026, 3, 4), QTime(14, 3));
        ctl->m_recorder.setStartTime(start);
        crashWithRecording(45);
        QCOMPARE(recoveryFiles().size(), 1);

        startApp();
        const QVariant sessionDir = QSettings().value(QStringLiteral("session/dir"));
        d.recoveryChoices << RC::Restore;
        ctl->offerRecovery();
        QCOMPARE(d.recoveryTexts.size(), 1);
        QVERIFY2(d.recoveryTexts.first().startsWith(QStringLiteral(
                     "Recover recording: Modbus Control did not close normally. Restore the "
                     "recording of ")),
                 qPrintable(d.recoveryTexts.first()));
        QVERIFY(d.recoveryTexts.first().endsWith(QStringLiteral("(45 s)?")));
        QCOMPARE(ctl->m_recorder.size(), qsizetype(46));
        QCOMPARE(ctl->m_recorder.startTime(), start);
        QVERIFY(ctl->m_sessionLoaded);
        QVERIFY(ctl->m_sessionPath.isEmpty());
        QVERIFY(ctl->m_projectPath.isEmpty());
        QVERIFY(ctl->m_state == ConnectionState::Disconnected);
        QVERIFY(win->windowTitle().startsWith(QStringLiteral("Untitled")));
        QVERIFY(win->isWindowModified());
        QVERIFY(dirty());
        QVERIFY(pointsIn(win->trendPlot()->plot()) > 0);
        QCOMPARE(win->trendPlot()->cursors()->c1(), 5.0);
        QCOMPARE(QSettings().value(QStringLiteral("session/dir")), sessionDir);
        QCOMPARE(recoveryFiles().size(), 1); // adopted
        QVERIFY(ctl->m_recovery->hasFile());

        // Connect offers to continue it.
        d.continueChoices << CC::Cancel;
        connectButton()->click();
        QVERIFY(d.continueChoices.isEmpty());

        // New rows go to the adopted file; a second crash still has everything.
        record(46, 50);
        autosaveNow();
        QCOMPARE(recoveryFiles().size(), 1);
        stopApp();
        startApp();
        d.recoveryChoices << RC::Restore;
        ctl->offerRecovery();
        QCOMPARE(ctl->m_recorder.size(), qsizetype(51));

        d.saveNames << P(QStringLiteral("restored"));
        win->actions().saveSession->trigger();
        QVERIFY(!dirty());
        QVERIFY(recoveryFiles().isEmpty());
        noUnexpected();
    }

    void recoveryFilesAreOfferedNewestFirst_data()
    {
        QTest::addColumn<int>("choice");
        QTest::addColumn<int>("left");
        QTest::addColumn<int>("rows");
        QTest::newRow("restore") << int(RC::Restore) << 2 << 61; // adopted, and the other one
        QTest::newRow("discard") << int(RC::Discard) << 0 << 0;
        QTest::newRow("closed") << int(RC::Dismiss) << 2 << 0;
    }

    void recoveryFilesAreOfferedNewestFirst()
    {
        QFETCH(int, choice);
        QFETCH(int, left);
        QFETCH(int, rows);
        crashWithRecording(45);
        const QString older = QDir(recoveryDir()).filePath(recoveryFiles().first());
        {
            QFile f(older);
            QVERIFY(f.open(QIODevice::ReadWrite));
            QVERIFY(f.setFileTime(QDateTime::currentDateTime().addDays(-1),
                                  QFileDevice::FileModificationTime));
        }
        // A second copy that crashed later.
        const QString aside = P(QStringLiteral("aside"));
        QVERIFY(QFile::rename(older, aside));
        startApp();
        crashWithRecording(60);
        QVERIFY(QFile::rename(aside, older));

        startApp();
        d.recoveryChoices << RC(choice);
        if (RC(choice) == RC::Discard)
            d.recoveryChoices << RC::Discard;
        ctl->offerRecovery();
        QVERIFY(d.recoveryChoices.isEmpty());
        QVERIFY(d.recoveryTexts.first().endsWith(QStringLiteral("(1 min)?")));
        if (RC(choice) == RC::Discard)
            QVERIFY(d.recoveryTexts.last().endsWith(QStringLiteral("(45 s)?")));
        QCOMPARE(recoveryFiles().size(), left);
        QCOMPARE(ctl->m_recorder.size(), qsizetype(rows));
        noUnexpected();
    }

    void damagedRecoveryFileIsSetAside()
    {
        crashWithRecording(45);
        QFile bad(QDir(recoveryDir()).filePath(QStringLiteral("zz-bad.mbsession")));
        QVERIFY(bad.open(QIODevice::WriteOnly));
        bad.write("{ not a session");
        bad.close();
        QVERIFY(bad.open(QIODevice::ReadWrite));
        QVERIFY(bad.setFileTime(QDateTime::currentDateTime().addSecs(60),
                                QFileDevice::FileModificationTime));
        bad.close();

        startApp();
        d.recoveryChoices << RC::Dismiss;
        ctl->offerRecovery(); // the older, readable file is offered
        QCOMPARE(d.recoveryTexts.size(), 1);
        QVERIFY(!bad.exists());
        QCOMPARE(recoveryFiles().size(), 1);
        QVERIFY(QFileInfo::exists(QDir(recoveryDir()).filePath(QStringLiteral("zz-bad.damaged"))));
        QCOMPARE(d.warnings.size(), 1);
        QVERIFY(d.warnings.first().contains(QStringLiteral("zz-bad.damaged")));
        d.warnings.clear();
        noUnexpected();
    }

    void recoveryFileInUseIsKept()
    {
        crashWithRecording(45);
        startApp();
        const QString path = QDir::toNativeSeparators(QDir(recoveryDir()).filePath(recoveryFiles().first()));
        const HANDLE file = CreateFileW(reinterpret_cast<const wchar_t *>(path.utf16()), GENERIC_READ, 0,
                                        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        QVERIFY(file != INVALID_HANDLE_VALUE);
        ctl->offerRecovery();
        CloseHandle(file);
        QVERIFY(d.recoveryTexts.isEmpty());
        QCOMPARE(recoveryFiles().size(), 1);
        d.recoveryChoices << RC::Restore;
        ctl->offerRecovery();
        QCOMPARE(ctl->m_recorder.size(), qsizetype(46));
        noUnexpected();
    }

    void nothingToRecoverAsksNothing()
    {
        ctl->offerRecovery();
        QVERIFY(d.recoveryTexts.isEmpty());
        QVERIFY(!QFileInfo::exists(recoveryDir()));
        noUnexpected();
    }

    void recoveryQuestionDialog()
    {
        const auto answerWith = [this](const QString &button) {
            QTimer::singleShot(100, win.get(), [button] {
                auto *box = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                QVERIFY(box);
                if (button.isEmpty()) {
                    QTest::keyClick(box, Qt::Key_Escape);
                    return;
                }
                for (QPushButton *b : box->findChildren<QPushButton *>()) {
                    if (b->text() == button) {
                        b->click();
                        return;
                    }
                }
                box->reject();
            });
            return m_realRecoveryPrompt(QStringLiteral("t"), QStringLiteral("x"));
        };
        QVERIFY(answerWith(QStringLiteral("Restore")) == RC::Restore);
        QVERIFY(answerWith(QStringLiteral("Discard")) == RC::Discard);
        QVERIFY(answerWith(QString()) == RC::Dismiss);
        noUnexpected();
    }

    // ---- Help menu ---------------------------------------------------------------------------

    void helpMenuDocumentationActions()
    {
        QMenu *help = nullptr;
        for (QAction *a : win->menuBar()->actions())
            if (a->text() == QStringLiteral("&Help"))
                help = a->menu();
        QVERIFY(help);
        const QList<QAction *> items = help->actions();
        const int quick = items.indexOf(win->actions().quickStart);
        const int guide = items.indexOf(win->actions().userGuide);
        const int about = items.indexOf(win->actions().about);
        QVERIFY(quick >= 0);
        QVERIFY(guide > quick);
        QVERIFY(about > guide);
        QVERIFY(items.at(guide + 1)->isSeparator());
        QCOMPARE(about, guide + 2);
        noUnexpected();
    }

    void helpDocumentationOpensTheSite()
    {
        QList<QUrl> opened;
        ctl->m_prompts.openUrl = [&opened](const QUrl &url) {
            opened << url;
            return true;
        };
        const docs::Language lang = docs::Language::English; // tests run with the English catalog
        win->actions().quickStart->trigger();
        win->actions().userGuide->trigger();
        QCOMPARE(opened.size(), 2);
        QCOMPARE(opened.at(0), docs::siteUrl(docs::Page::QuickStart, lang));
        QCOMPARE(opened.at(1), docs::siteUrl(docs::Page::UserGuide, lang));
        QVERIFY(d.warnings.isEmpty());
        noUnexpected();
    }

    void helpDocumentationFallsBackToTheInstalledCopy()
    {
        const docs::Language lang = docs::Language::English; // tests run with the English catalog
        const QString local = docs::localPath(QCoreApplication::applicationDirPath(),
                                              docs::Page::QuickStart, lang);
        if (QFileInfo::exists(local))
            QSKIP("an installed copy exists next to the build; not overwriting it");
        QVERIFY(QDir().mkpath(QFileInfo(local).absolutePath()));
        {
            QFile f(local);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("test");
        }
        const auto cleanup = qScopeGuard([&local] { QFile::remove(local); });

        QList<QUrl> opened;
        // The website is refused; the installed copy (a local file) opens.
        ctl->m_prompts.openUrl = [&opened](const QUrl &url) {
            opened << url;
            return url.isLocalFile();
        };
        win->actions().quickStart->trigger();
        QCOMPARE(opened.size(), 2);
        QCOMPARE(opened.at(0), docs::siteUrl(docs::Page::QuickStart, lang));
        QCOMPARE(opened.at(1), QUrl::fromLocalFile(local));
        QVERIFY(d.warnings.isEmpty());
        noUnexpected();
    }

    void helpDocumentationWarnsWhenNothingOpens()
    {
        const docs::Language lang = docs::Language::English; // tests run with the English catalog
        const QString local = docs::localPath(QCoreApplication::applicationDirPath(),
                                              docs::Page::UserGuide, lang);
        if (QFileInfo::exists(local))
            QSKIP("an installed copy exists next to the build; the fallback would open it");
        ctl->m_prompts.openUrl = [](const QUrl &) { return false; };
        win->actions().userGuide->trigger();
        QCOMPARE(d.warnings.size(), 1);
        QVERIFY(d.warnings.first().startsWith(QStringLiteral("Open documentation")));
        QVERIFY(d.warnings.first().contains(
            docs::siteUrl(docs::Page::UserGuide, lang).toString()));
        d.warnings.clear();
        noUnexpected();
    }

    void closeHandler()
    {
        QVERIFY(!win->isWindowModified());
        model()->addTag();
        QVERIFY(modified());
        // The window's close handler is maybeSave().
        d.answers << QMessageBox::Cancel;
        QVERIFY(!win->close());
        d.answers << QMessageBox::Discard;
        QVERIFY(win->close());
        noUnexpected();
    }
    // ---- Classroom safety (v1.3.3) -------------------------------------------------------------

    static QModelIndex cell(TagTableModel *m, int row, TagTableModel::Column c) { return m->index(row, c); }

    void classroomConnectedLocksRegisterSettings()
    {
        const QModelIndex addr = cell(model(), 7, TagTableModel::Address); // Setpoint (HR 100)
        QVERIFY(model()->flags(addr) & Qt::ItemIsEditable);
        QVERIFY(win->actions().oneBasedAddresses->isEnabled());
        connectLive();
        QVERIFY(!(model()->flags(addr) & Qt::ItemIsEditable));
        QVERIFY(!win->actions().oneBasedAddresses->isEnabled());
        disconnectLive();
        QVERIFY(model()->flags(addr) & Qt::ItemIsEditable);
        QVERIFY(win->actions().oneBasedAddresses->isEnabled());
        noUnexpected();
    }

    void classroomLockActionLocksAndUnlocks()
    {
        QAction *lock = win->actions().lockTags;
        const QModelIndex addr = cell(model(), 7, TagTableModel::Address);
        QVERIFY(!model()->isLocked());
        lock->trigger();
        QVERIFY(lock->isChecked());
        QVERIFY(model()->isLocked());
        QVERIFY(modified());
        QVERIFY(!win->actions().oneBasedAddresses->isEnabled());
        QVERIFY(!(model()->flags(addr) & Qt::ItemIsEditable));

        // Cancel keeps it locked.
        d.answers << QMessageBox::Cancel;
        lock->trigger();
        QVERIFY(lock->isChecked());
        QVERIFY(model()->isLocked());
        QCOMPARE(d.questions.size(), 1);
        QVERIFY(d.questions.first().startsWith(QStringLiteral("Unlock tags: ")));
        QVERIFY(d.questions.first().contains(QStringLiteral(
            "Unlock the tag configuration? Students can then change registers and make tags writable.")));

        d.answers << QMessageBox::Yes;
        lock->trigger();
        QVERIFY(!lock->isChecked());
        QVERIFY(!model()->isLocked());
        QVERIFY(win->actions().oneBasedAddresses->isEnabled());
        noUnexpected();
    }

    void classroomLockSavedLoadedAndNewUnlocked()
    {
        win->actions().lockTags->trigger();
        d.saveNames << P(QStringLiteral("locked"));
        win->actions().saveProject->trigger();
        QVERIFY(!modified());
        QFile f(P(QStringLiteral("locked.mbproj")));
        QVERIFY(f.open(QIODevice::ReadOnly));
        QVERIFY(f.readAll().contains("\"locked\""));
        f.close();

        d.answers << QMessageBox::Yes;
        win->actions().lockTags->trigger(); // unlock
        QVERIFY(!model()->isLocked());
        QVERIFY(ctl->loadFrom(P(QStringLiteral("locked.mbproj"))));
        QVERIFY(model()->isLocked());
        QVERIFY(win->actions().lockTags->isChecked());
        QVERIFY(!modified());

        // New project: unlocked.
        win->actions().newProject->trigger();
        QVERIFY(!model()->isLocked());
        QVERIFY(!win->actions().lockTags->isChecked());
        QVERIFY(!modified());
        noUnexpected();
    }

    void classroomAddTagWhileLockedShowsMessage()
    {
        win->actions().lockTags->trigger();
        ctl->addTagDialog();
        QCOMPARE(d.execCount, 0);
        QVERIFY(win->statusBar()->currentMessage().contains(
            QStringLiteral("The tag configuration is locked (Options > Lock tag configuration)")));
        noUnexpected();
    }

    void classroomWritableClearedShowsInformation()
    {
        QVERIFY(model()->setData(cell(model(), 7, TagTableModel::Address), 120));
        QVERIFY(d.informations.isEmpty()); // shown after the edit has finished
        QTRY_COMPARE(d.informations.size(), 1);
        const QString t = d.informations.first();
        QVERIFY(t.startsWith(QStringLiteral("Writable turned off: ")));
        QVERIFY(t.contains(QStringLiteral("'Setpoint' is no longer writable.")));
        QVERIFY(t.contains(QStringLiteral("Was:")));
        QVERIFY(t.contains(QStringLiteral("HR 100")));
        QVERIFY(t.contains(QStringLiteral("Now:")));
        QVERIFY(t.contains(QStringLiteral("HR 120")));
        QVERIFY(t.contains(QStringLiteral("Tick Writable again to write to the new register.")));
        noUnexpected();
    }

    void classroomConfirmWritablePrompt()
    {
        const QModelIndex w = cell(model(), 7, TagTableModel::Writable);
        QVERIFY(model()->setData(w, Qt::Unchecked, Qt::CheckStateRole));
        QVERIFY(d.questions.isEmpty());

        d.answers << QMessageBox::Cancel;
        QVERIFY(!model()->setData(w, Qt::Checked, Qt::CheckStateRole));
        QCOMPARE(d.questions.size(), 1);
        const QString q = d.questions.first();
        QVERIFY(q.startsWith(QStringLiteral("Make writable: ")));
        QVERIFY(q.contains(QStringLiteral("Make 'Setpoint' writable?")));
        QVERIFY(q.contains(QStringLiteral("Register:")));
        QVERIFY(q.contains(QStringLiteral("HR 100")));
        QVERIFY(q.contains(QStringLiteral("Values typed in its Value cell are then written to the device.")));
        QVERIFY(!q.contains(QStringLiteral("was an input register")));
        QVERIFY(!model()->tags().at(7).isWritable());

        d.answers << QMessageBox::Yes;
        QVERIFY(model()->setData(w, Qt::Checked, Qt::CheckStateRole));
        QVERIFY(model()->tags().at(7).isWritable());

        // An input register turned into a holding register: the extra line.
        d.questions.clear();
        QVERIFY(model()->setData(cell(model(), 0, TagTableModel::Area), toString(mb::Area::HoldingRegister)));
        d.answers << QMessageBox::Yes;
        QVERIFY(model()->setData(cell(model(), 0, TagTableModel::Writable), Qt::Checked,
                                 Qt::CheckStateRole));
        QCOMPARE(d.questions.size(), 1);
        QVERIFY(d.questions.first().contains(QStringLiteral("This tag was an input register (IR 0")));
        noUnexpected();
    }

    void classroomAddTagWritableAsksFirst()
    {
        const int rows = model()->rowCount();
        const auto addWritableAt = [this](const QString &address) {
            d.onExec = [address](QDialog &dialog) {
                auto *dlg = qobject_cast<AddTagDialog *>(&dialog);
                QVERIFY(dlg);
                chooseTarget(*dlg, 0, address);
                dlg->findChild<QLineEdit *>(QStringLiteral("nameEdit"))->setText(QStringLiteral("New"));
                dlg->findChild<QCheckBox *>(QStringLiteral("writableCheck"))->setChecked(true);
                dlg->accept();
            };
            addButton()->click();
        };
        d.answers << QMessageBox::Cancel;
        addWritableAt(QStringLiteral("300"));
        QCOMPARE(model()->rowCount(), rows); // cancelled: nothing added
        QCOMPARE(d.questions.size(), 1);
        QVERIFY(d.questions.first().contains(QStringLiteral("Make 'New' writable?")));
        QVERIFY(d.questions.first().contains(QStringLiteral("HR 300")));
        QVERIFY(!d.questions.first().contains(QStringLiteral("was an input register")));

        // Tag 0 of the demo is an input register at 0: a writable HR 0 gets the extra line.
        QVERIFY(model()->tagAt(0).area == Area::InputRegister);
        const QString input = QString::number(model()->tagAt(0).address);
        d.questions.clear();
        d.answers << QMessageBox::Yes;
        addWritableAt(input);
        QCOMPARE(model()->rowCount(), rows + 1);
        QVERIFY(model()->tagAt(rows).isWritable());
        QCOMPARE(d.questions.size(), 1);
        QVERIFY(d.questions.first().contains(QStringLiteral("This tag was an input register (IR ")));
        noUnexpected();
    }

    void classroomAddWritableCoilIsNotAnInputRegister()
    {
        // Tag 0 of the demo is an input register: a coil with the same number is unrelated.
        QVERIFY(model()->tagAt(0).area == Area::InputRegister);
        const QString address = QString::number(model()->tagAt(0).address);
        const int rows = model()->rowCount();
        d.onExec = [address](QDialog &dialog) {
            auto *dlg = qobject_cast<AddTagDialog *>(&dialog);
            QVERIFY(dlg);
            chooseTarget(*dlg, int(Area::Coil), address);
            dlg->findChild<QLineEdit *>(QStringLiteral("nameEdit"))->clear();
            dlg->findChild<QCheckBox *>(QStringLiteral("writableCheck"))->setChecked(true);
            dlg->accept();
        };
        d.answers << QMessageBox::Yes;
        addButton()->click();
        QCOMPARE(model()->rowCount(), rows + 1);
        QVERIFY(model()->tagAt(rows).area == Area::Coil);
        QCOMPARE(d.questions.size(), 1);
        const QString q = d.questions.first();
        QVERIFY2(q.contains(QStringLiteral("Make 'CO ")), qPrintable(q));
        QVERIFY2(!q.contains(QStringLiteral("HR ")), qPrintable(q));
        QVERIFY2(!q.contains(QStringLiteral("was an input register")), qPrintable(q));
        noUnexpected();
    }

    void classroomWriteLogReachesPanelAndFile()
    {
        WriteLogEntry e;
        e.time = QDateTime(QDate(2026, 10, 31), QTime(14, 3, 12, 250));
        e.tagId = 8;
        e.tagName = QStringLiteral("Setpoint");
        e.address = 100;
        e.count = 1;
        e.registers = QStringLiteral("HR 100");
        e.functionCode = 6;
        e.oldValue = QStringLiteral("0");
        e.newValue = QStringLiteral("500");
        e.raw = QStringLiteral("0x01F4");
        e.source = QStringLiteral("table");
        e.ok = true;
        e.result = QStringLiteral("OK");
        e.server = QStringLiteral("127.0.0.1:502 unit 1");
        emit ctl->m_writes->writeLogged(e);
        QCOMPARE(win->writeLogPanel()->entries().size(), 1);
        QCOMPARE(win->writeLogPanel()->entries().first(), e);
        QCOMPARE(win->writeLogPanel()->folder(), ctl->m_writeLog.folder());
        QVERIFY(ctl->m_writeLog.folder().startsWith(m_tmp.path()));
        QFile f(ctl->m_writeLog.pathFor(e.time.date()));
        QVERIFY2(f.open(QIODevice::ReadOnly), qPrintable(f.fileName()));
        const QString text = QString::fromUtf8(f.readAll());
        QVERIFY(text.contains(QStringLiteral("Setpoint")));
        QVERIFY(text.contains(QStringLiteral("0x01F4")));
        noUnexpected();
    }

    void classroomWriteLogFileErrorReportedOnce()
    {
        // A file where the folder should be: every append fails.
        const QString blocker = P(QStringLiteral("blocker"));
        QFile b(blocker);
        QVERIFY(b.open(QIODevice::WriteOnly));
        b.close();
        ctl->m_writeLog.setFolder(blocker);
        WriteLogEntry e;
        e.time = QDateTime::currentDateTime();
        e.tagName = QStringLiteral("X");
        emit ctl->m_writes->writeLogged(e);
        QVERIFY(win->statusBar()->currentMessage().startsWith(QStringLiteral("Write log not saved: ")));
        QCOMPARE(win->writeLogPanel()->entries().size(), 1);
        win->statusBar()->clearMessage();
        emit ctl->m_writes->writeLogged(e);
        QVERIFY(win->statusBar()->currentMessage().isEmpty()); // only the first failure
        QCOMPARE(win->writeLogPanel()->entries().size(), 2);

        // A success works again.
        ctl->m_writeLog.setFolder(P(QStringLiteral("good")));
        emit ctl->m_writes->writeLogged(e);
        QVERIFY(QFileInfo::exists(ctl->m_writeLog.pathFor(e.time.date())));
        noUnexpected();
    }

    void extraCursorsSavedWithSessionAndRestored()
    {
        feedStep();
        PlotCursors *pc = win->trendPlot()->cursors();
        pc->setC1(5.0);
        pc->setC2(20.0);
        pc->setCursor(3, 8.0);
        pc->setCursor(4, 12.0);
        // The panel shows all four; Analysis keeps C1/C2.
        QVERIFY(win->cursorPanel()->findChild<QToolButton *>(QStringLiteral("removeCursor4")));

        const QString file = P(QStringLiteral("extra.mbsession"));
        d.saveNames << file;
        win->actions().saveSession->trigger();
        {
            Project p;
            Recorder rec;
            SessionCursors sc;
            QVERIFY(loadSession(file, p, rec, sc, nullptr));
            QCOMPARE(sc.trendExtra.keys(), (QList<int>{3, 4}));
            QCOMPARE(sc.trendExtra.value(4), 12.0);
        }

        restart();
        d.openNames << file;
        win->actions().openSession->trigger();
        pc = win->trendPlot()->cursors();
        QCOMPARE(pc->cursorNumbers(), (QList<int>{1, 2, 3, 4}));
        QVERIFY(qAbs(*pc->cursor(3) - 8.0) < 1e-6);
        QVERIFY(qAbs(*pc->cursor(4) - 12.0) < 1e-6);
        QVERIFY(win->cursorPanel()->findChild<QToolButton *>(QStringLiteral("removeCursor3")));
        noUnexpected();
    }

    void cursorPanelRemoveButtonRemovesCursor()
    {
        PlotCursors *pc = win->trendPlot()->cursors();
        pc->setC1(5.0);
        pc->setC2(20.0);
        pc->setCursor(3, 8.0);
        auto *button = win->cursorPanel()->findChild<QToolButton *>(QStringLiteral("removeCursor3"));
        QVERIFY(button);
        button->click();
        QVERIFY(!pc->hasCursor(3));
        QCOMPARE(pc->cursorNumbers(), (QList<int>{1, 2}));
        QVERIFY(!win->cursorPanel()->findChild<QToolButton *>(QStringLiteral("removeCursor3")));

        // Removing C1 leaves C2; the Analysis side sees hasC1() false.
        win->cursorPanel()->findChild<QToolButton *>(QStringLiteral("removeCursor1"))->click();
        QVERIFY(!pc->hasC1());
        QVERIFY(pc->hasC2());
        noUnexpected();
    }


    // ---- Simulation > Load simulation ---------------------------------------------------------

    /// The dialog seam: accepts (or rejects) with the first entry selected.
    void chooseSimulation(bool accept = true)
    {
        d.onExec = [accept](QDialog &dialog) {
            if (accept)
                dialog.accept();
            else
                dialog.reject();
        };
    }

    static QString simName() { return builtInSimulations().first().name; }

    void simulationCatalogFilesExistAndParse()
    {
        const QList<SimulationEntry> entries = builtInSimulations();
        QVERIFY(!entries.isEmpty());
        QSet<QString> ids;
        for (const SimulationEntry &e : entries) {
            QVERIFY(!e.id.isEmpty() && !e.name.isEmpty() && !e.description.isEmpty());
            QVERIFY(!ids.contains(e.id));
            ids.insert(e.id);
            const QDir dir(AppController::examplesDir());
            QVERIFY2(QFileInfo::exists(dir.filePath(e.scenarioFile)), qPrintable(e.scenarioFile));
            QString error;
            QVERIFY2(loadProject(dir.filePath(e.projectFile), &error).has_value(), qPrintable(error));
            QFile scenario(dir.filePath(e.scenarioFile));
            QVERIFY2(scenario.open(QIODevice::ReadOnly), qPrintable(e.scenarioFile));
            QJsonParseError parse;
            const QJsonDocument json = QJsonDocument::fromJson(scenario.readAll(), &parse);
            QVERIFY2(json.isObject(), qPrintable(e.scenarioFile + QStringLiteral(": ") + parse.errorString()));
            QCOMPARE(json.object().value(QStringLiteral("format")).toString(),
                     QStringLiteral("modbus-loop-scenario"));
        }
    }

    void simulationCatalogHasThePumpedLoop()
    {
        const QList<SimulationEntry> entries = builtInSimulations();
        QCOMPARE(entries.size(), 8);
        QCOMPARE(entries.at(0).id, QStringLiteral("loop101-step"));
        const QStringList newIds{"flow201-step", "flow201-sticky-valve", "flow201-linear-valve",
                                 "temp301-step", "temp301-low-flow", "temp301-cold-inlet"};
        for (int i = 0; i < newIds.size(); ++i) {
            const SimulationEntry &n = entries.at(2 + i);
            QCOMPARE(n.id, newIds.at(i));
            QCOMPARE(n.scenarioFile, newIds.at(i) + QStringLiteral(".mbloop"));
            QCOMPARE(n.projectFile, QString::fromLatin1(i < 3 ? "flow201.mbproj" : "temp301.mbproj"));
        }
        const SimulationEntry &e = entries.at(1);
        QCOMPARE(e.id, QStringLiteral("loop101-pumped"));
        QCOMPARE(e.name, QStringLiteral("Level loop LIC-101, pumped outlet (integrating)"));
        QVERIFY(!e.description.isEmpty());
        QCOMPARE(e.scenarioFile, QStringLiteral("loop101-integrating.mbloop"));
        QCOMPARE(e.projectFile, entries.at(0).projectFile); // the same project as the step test
        const QDir dir(AppController::examplesDir());
        QVERIFY(QFileInfo::exists(dir.filePath(e.scenarioFile)));
        QFile f(dir.filePath(e.scenarioFile));
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QJsonObject outlet = QJsonDocument::fromJson(f.readAll())
                                       .object().value(QStringLiteral("settings")).toObject()
                                       .value(QStringLiteral("outlet")).toObject();
        QCOMPARE(outlet.value(QStringLiteral("mode")).toString(), QStringLiteral("pump"));
    }

    void loadSimulationCancelInDialogChangesNothing()
    {
        const int rows = model()->rowCount();
        chooseSimulation(false);
        win->actions().loadSimulation->trigger();
        QCOMPARE(d.execCount, 1);
        QCOMPARE(model()->rowCount(), rows);
        QVERIFY(fakeSim->calls.isEmpty());
        QVERIFY(!ctl->m_connectPending);
        noUnexpected();
    }

    void loadSimulationUnsavedChangesCancel()
    {
        const int rows = model()->rowCount();
        ctl->setModified(true);
        chooseSimulation();
        d.answers << QMessageBox::Cancel;
        win->actions().loadSimulation->trigger();
        QCOMPARE(d.questions.size(), 1);
        QVERIFY(modified());
        QCOMPARE(model()->rowCount(), rows);
        QVERIFY(fakeSim->calls.isEmpty());
        noUnexpected();
    }

    void loadSimulationMissingProgramWarns()
    {
        const int rows = model()->rowCount();
        ctl->m_simulatorProgram = P(QStringLiteral("no_such_simulator.exe"));
        chooseSimulation();
        win->actions().loadSimulation->trigger();
        QCOMPARE(d.warnings.size(), 1);
        QVERIFY(d.warnings.first().startsWith(QStringLiteral("Load simulation: Could not find \"")));
        QVERIFY(d.warnings.first().contains(QStringLiteral("no_such_simulator.exe")));
        QCOMPARE(model()->rowCount(), rows);
        QVERIFY(fakeSim->calls.isEmpty());
        QVERIFY(!ctl->m_connectPending);
        d.warnings.clear();
        noUnexpected();
    }

    void loadSimulationPortInUseWarns()
    {
        QVERIFY(QFileInfo::exists(ctl->m_simulatorProgram));
        const int rows = model()->rowCount();
        fakeSim->portOpen = true;
        chooseSimulation();
        win->actions().loadSimulation->trigger();
        QCOMPARE(d.warnings.size(), 1);
        QCOMPARE(d.warnings.first(),
                 QStringLiteral("Load simulation: Something is already listening on 127.0.0.1:1601. "
                                "Close it, then try again."));
        QCOMPARE(model()->rowCount(), rows);
        QVERIFY(fakeSim->calls.isEmpty());
        d.warnings.clear();
        noUnexpected();
    }

    void loadSimulationRunningCancelChangesNothing()
    {
        QVERIFY(QFileInfo::exists(ctl->m_simulatorProgram));
        const int rows = model()->rowCount();
        fakeSim->running = true;
        chooseSimulation();
        d.answers << QMessageBox::Cancel;
        win->actions().loadSimulation->trigger();
        QCOMPARE(d.questions,
                 QStringList{QStringLiteral("Load simulation: Restart the Loop Simulator with %1?")
                                 .arg(simName())});
        QCOMPARE(model()->rowCount(), rows);
        QVERIFY(fakeSim->calls.isEmpty());
        QVERIFY(!ctl->m_connectPending);
        noUnexpected();
    }

    void loadSimulationRunningYesStopsThenStarts()
    {
        QVERIFY(QFileInfo::exists(ctl->m_simulatorProgram));
        fakeSim->running = true;
        chooseSimulation();
        d.answers << QMessageBox::Yes;
        win->actions().loadSimulation->trigger();
        QCOMPARE(fakeSim->calls, (QStringList{QStringLiteral("stop"), QStringLiteral("start")}));
        QCOMPARE(fakeSim->starts.size(), 1);
        QVERIFY(ctl->m_connectPending);
        noUnexpected();
    }

    void loadSimulationStartsAndConnects()
    {
        QVERIFY(QFileInfo::exists(ctl->m_simulatorProgram));
        // The test server stands in for the simulator; nothing is ever sent to port 1601.
        QVERIFY2(m_server.start(), qPrintable(m_server.log()));
        chooseSimulation();
        win->actions().loadSimulation->trigger();

        QCOMPARE(fakeSim->starts.size(), 1);
        const auto &start = fakeSim->starts.first();
        const QString scenario = QDir(AppController::examplesDir())
                                     .absoluteFilePath(builtInSimulations().first().scenarioFile);
        QCOMPARE(start.program, ctl->m_simulatorProgram);
        QCOMPARE(start.arguments, (QStringList{QStringLiteral("--scenario"), scenario,
                                                QStringLiteral("--port"), QStringLiteral("1601")}));
        QCOMPARE(start.port, quint16(1601));
        QVERIFY(QDir::isAbsolutePath(start.arguments.at(1)));
        QVERIFY(win->statusBar()->currentMessage().contains(QStringLiteral("Starting the Loop Simulator")));
        QVERIFY(model()->rowCount() > 0);
        QVERIFY(win->windowTitle().startsWith(QStringLiteral("loop101")));
        QVERIFY(!modified());
        QVERIFY(ctl->m_projectIsExample);
        QCOMPARE(win->connectionBar()->settings().port, quint16(1601));
        QVERIFY(ctl->m_connectPending);
        QVERIFY(ctl->m_state == ConnectionState::Disconnected);

        // Save asks where (an example), never overwriting the example file.
        d.saveNames << QString();
        win->actions().saveProject->trigger();
        QCOMPARE(d.saveCaptions.size(), 1);

        // Point the connection at the test server before started(): never at port 1601.
        ConnectionSettings s = win->connectionBar()->settings();
        s.port = m_server.port();
        s.pollPeriodMs = 100;
        win->connectionBar()->setSettings(s);
        Q_EMIT fakeSim->started();
        QVERIFY(!ctl->m_connectPending);
        waitState(ConnectionState::Connected);
        noUnexpected();
        disconnectLive();
    }

    void loadSimulationStartedAfterUserConnectDoesNothing()
    {
        QVERIFY(QFileInfo::exists(ctl->m_simulatorProgram));
        chooseSimulation();
        win->actions().loadSimulation->trigger();
        QVERIFY(ctl->m_connectPending);
        connectLive(); // retargets the bar to the test server, then presses Connect
        QVERIFY(!ctl->m_connectPending);
        QSignalSpy spy(ctl->m_worker, &PollWorker::stateChanged);
        Q_EMIT fakeSim->started();
        QTest::qWait(300);
        QVERIFY(ctl->m_state == ConnectionState::Connected);
        QVERIFY(spy.isEmpty());
        noUnexpected();
        disconnectLive();
    }

    void loadSimulationStartedAfterNewProjectDoesNothing()
    {
        QVERIFY(QFileInfo::exists(ctl->m_simulatorProgram));
        chooseSimulation();
        win->actions().loadSimulation->trigger();
        QVERIFY(ctl->m_connectPending);
        win->actions().newProject->trigger();
        QVERIFY(!ctl->m_connectPending);
        Q_EMIT fakeSim->started();
        QTest::qWait(300);
        QVERIFY(ctl->m_state == ConnectionState::Disconnected);
        noUnexpected();
    }

    void loadSimulationStartedAfterOpeningAnExampleDoesNothing()
    {
        QVERIFY(QFileInfo::exists(ctl->m_simulatorProgram));
        chooseSimulation();
        win->actions().loadSimulation->trigger();
        QVERIFY(ctl->m_connectPending);
        d.openNames << QStringLiteral(MC_EXAMPLES_DIR "/cm50.mbproj");
        win->actions().openExample->trigger();
        QVERIFY(!ctl->m_connectPending);
        // Keep any stray connection away from port 1601.
        ConnectionSettings s = win->connectionBar()->settings();
        s.port = 1;
        win->connectionBar()->setSettings(s);
        Q_EMIT fakeSim->started();
        QTest::qWait(300);
        QVERIFY(ctl->m_state == ConnectionState::Disconnected);
        noUnexpected();
    }

    void loadSimulationFailedWarnsAndKeepsTags()
    {
        QVERIFY(QFileInfo::exists(ctl->m_simulatorProgram));
        chooseSimulation();
        win->actions().loadSimulation->trigger();
        const int rows = model()->rowCount();
        Q_EMIT fakeSim->failed(QStringLiteral("it broke"));
        QCOMPARE(d.warnings, QStringList{QStringLiteral("Load simulation: it broke")});
        QCOMPARE(model()->rowCount(), rows);
        QVERIFY(rows > 0);
        QVERIFY(!ctl->m_connectPending);
        QTest::qWait(200);
        QVERIFY(ctl->m_state == ConnectionState::Disconnected);
        d.warnings.clear();
        noUnexpected();
    }

    void guidedStepTestOnTheFlowSimulator()
    {
        QProcess sim;
        sim.start(QStringLiteral(MC_LOOP_SIM_PATH),
                  {QStringLiteral("--headless"), QStringLiteral("--port"), QStringLiteral("0"),
                   QStringLiteral("--scenario"),
                   QStringLiteral(MC_EXAMPLES_DIR "/flow201-step.mbloop")});
        const auto stopSim = qScopeGuard([&sim] {
            sim.kill();
            sim.waitForFinished(5000);
        });
        QVERIFY(sim.waitForStarted(10000));
        static const QRegularExpression re(QStringLiteral("Listening on [^:]+:(\\d+)"));
        QString output;
        QTRY_VERIFY_WITH_TIMEOUT((output += QString::fromLocal8Bit(sim.readAll())).contains(re), 10000);

        QVERIFY(ctl->loadFrom(QStringLiteral(MC_EXAMPLES_DIR "/flow201.mbproj")));
        ConnectionSettings s = win->connectionBar()->settings();
        s.port = static_cast<quint16>(re.match(output).captured(1).toUInt());
        win->connectionBar()->setSettings(s);
        StepAssistant *assistant = win->analysisPanel()->stepAssistant();
        QCOMPARE(assistant->missing(), QStringLiteral("Connect first."));
        connectButton()->click();
        waitState(ConnectionState::Connected);
        QVERIFY(assistant->missing().isEmpty());
        assistant->start();
        const auto button = [assistant](const char *name) {
            return assistant->findChild<QPushButton *>(QLatin1String(name));
        };
        const auto headline = [assistant] {
            assistant->tick(); // the panel may be behind another tab, where its timer is stopped
            return assistant->findChild<QLabel *>(QStringLiteral("stageLabel"))->text();
        };
        QTRY_VERIFY2_WITH_TIMEOUT(headline().startsWith(QStringLiteral("The PV is steady")),
                                  qPrintable(headline()), 30000);

        assistant->findChild<QDoubleSpinBox *>(QStringLiteral("newValueSpin"))->setValue(60.0);
        QVERIFY(button("writeButton")->isEnabled());
        // Refused in the confirmation: nothing is written and the test is still being prepared.
        d.confirms << false;
        button("writeButton")->click();
        QVERIFY(assistant->stage() == StepAssistant::Stage::Prepare);
        d.confirms << true;
        button("writeButton")->click();
        QTRY_VERIFY2_WITH_TIMEOUT(headline().contains(QStringLiteral("looks settled")),
                                  qPrintable(headline()), 40000);
        PlotCursors *cursors = win->trendPlot()->cursors();
        QVERIFY(std::isfinite(cursors->c1()));
        button("placeC2Button")->click();
        QVERIFY(cursors->c2() > cursors->c1());
        const QList<StepResult> results = win->analysisPanel()->results();
        QCOMPARE(results.size(), 1);
        QVERIFY(results.first().valid);
        QVERIFY(std::abs(results.first().deltaCo.value_or(0.0) - 10.0) < 0.01);
        QVERIFY(results.first().gain.value_or(0.0) > 0.0);

        d.confirms << true;
        button("restoreButton")->click();
        QTRY_COMPARE_WITH_TIMEOUT(ctl->m_recorder.valueAt(ctl->m_recorder.size() - 1, 3), 50.0, 5000);

        // The connection is lost while a new test has written its step.
        button("newTestButton")->click();
        assistant->findChild<QDoubleSpinBox *>(QStringLiteral("newValueSpin"))->setValue(55.0);
        d.confirms << true;
        button("writeButton")->click();
        QTRY_VERIFY_WITH_TIMEOUT((assistant->tick(), assistant->stage() == StepAssistant::Stage::Watching), 10000);
        QSignalSpy messages(assistant, &StepAssistant::message);
        disconnectLive();
        QVERIFY(assistant->stage() == StepAssistant::Stage::Idle);
        QCOMPARE(messages.size(), 1);
        QVERIFY(messages.first().first().toString().contains(QStringLiteral("The output stays at 55 %")));
        noUnexpected();
    }

    void loadSimulationFailedAfterCancellationOnlyShowsStatus()
    {
        QVERIFY(QFileInfo::exists(ctl->m_simulatorProgram));
        chooseSimulation();
        win->actions().loadSimulation->trigger();
        win->actions().newProject->trigger();
        Q_EMIT fakeSim->failed(QStringLiteral("it broke"));
        QVERIFY(d.warnings.isEmpty());
        QVERIFY(win->statusBar()->currentMessage().contains(QStringLiteral("it broke")));
        noUnexpected();
    }
};

// MC_TEST_SHARD="k/n" runs only every n-th test function, starting with the k-th: ctest runs the
// parts at the same time. Without it (or with other values) everything runs.
int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    TstAppController test;
    QTEST_SET_MAIN_SOURCE_PATH
    QStringList arguments = QCoreApplication::arguments();
    const QStringList shard = qEnvironmentVariable("MC_TEST_SHARD").split(u'/');
    const int count = shard.size() == 2 ? shard.at(1).toInt() : 0;
    const int part = shard.at(0).toInt();
    if (count > 1 && part >= 1 && part <= count) {
        const QMetaObject *meta = test.metaObject();
        int index = 0;
        for (int i = meta->methodOffset(); i < meta->methodCount(); ++i) {
            const QMetaMethod method = meta->method(i);
            const QByteArray name = method.name();
            if (method.methodType() != QMetaMethod::Slot || method.access() != QMetaMethod::Private
                || method.returnType() != QMetaType::Void || method.parameterCount() != 0
                || name.endsWith("_data") || name == "initTestCase"
                || name == "cleanupTestCase" || name == "init" || name == "cleanup")
                continue;
            if (index++ % count == part - 1)
                arguments.append(QString::fromLatin1(name));
        }
    }
    return QTest::qExec(&test, arguments);
}
#include "tst_appcontroller.moc"
