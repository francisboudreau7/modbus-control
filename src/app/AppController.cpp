#include "AppController.h"

#include "AddTagDialog.h"
#include "AnalysisCsv.h"
#include "AnalysisPanel.h"
#include "ConnectionBar.h"
#include "DocsLinks.h"
#include "Language.h"
#include "SimulationCatalog.h"
#include "SimulationDialog.h"
#include "SimulatorLauncher.h"
#include "CursorPanel.h"
#include "EncodingMonitor.h"
#include "ExportCsvDialog.h"
#include "ExportImageDialog.h"
#include "LabReport.h"
#include "MainWindow.h"
#include "ModbusConnection.h"
#include "PlotCursors.h"
#include "PollWorker.h"
#include "RecentList.h"
#include "QuickWritePanel.h"
#include "RecoveryStore.h"
#include "RegisterExplorer.h"
#include "RichText.h"
#include "SessionIO.h"
#include "StepAssistant.h"
#include "TagTableModel.h"
#include "TagTableWidget.h"
#include "TracePanel.h"
#include "TrendPlot.h"
#include "WriteController.h"
#include "WriteLogPanel.h"

#include <qwt_axis_id.h>

#include <QAction>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QLabel>
#include <QPushButton>
#include <QStyle>
#include <QVBoxLayout>
#include <QFileDialog>
#include <QFileInfo>
#include <QItemSelectionModel>
#include <QLocale>
#include <QMessageBox>
#include <QMenu>
#include <QMetaObject>
#include <QPointer>
#include <QDialog>
#include <QDir>
#include <QHash>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QSignalBlocker>
#include <QTemporaryDir>
#include <QThread>
#include <QTableView>
#include <QTimer>
#include <QUrl>

#include <algorithm>
#include <optional>
#include <utility>

namespace mb {

namespace {

ConnectionSettings defaultConnection()
{
    ConnectionSettings s;
    s.host = QStringLiteral("127.0.0.1");
    s.port = 1502;
    s.unitId = 1;
    s.timeoutMs = 1000;
    s.pollPeriodMs = 200;
    return s;
}

ConnectionSettings lastConnection()
{
    const ConnectionSettings d = defaultConnection();
    QSettings q;
    ConnectionSettings s;
    s.host = q.value(QStringLiteral("connection/lastHost"), d.host).toString();
    s.port = static_cast<quint16>(q.value(QStringLiteral("connection/lastPort"), d.port).toInt());
    s.unitId = q.value(QStringLiteral("connection/lastUnit"), d.unitId).toInt();
    s.timeoutMs = q.value(QStringLiteral("connection/lastTimeout"), d.timeoutMs).toInt();
    s.pollPeriodMs = q.value(QStringLiteral("connection/lastPeriod"), d.pollPeriodMs).toInt();
    return s;
}

void storeLastConnection(const ConnectionSettings &s)
{
    QSettings q;
    q.setValue(QStringLiteral("connection/lastHost"), s.host);
    q.setValue(QStringLiteral("connection/lastPort"), s.port);
    q.setValue(QStringLiteral("connection/lastUnit"), s.unitId);
    q.setValue(QStringLiteral("connection/lastTimeout"), s.timeoutMs);
    q.setValue(QStringLiteral("connection/lastPeriod"), s.pollPeriodMs);
    q.remove(QStringLiteral("connection/lastSingleRegisterWrites")); // obsolete FC06-only option
}

} // namespace

AppController::AppController(MainWindow *window, QObject *parent) : QObject(parent), m_window(window)
{
    setSimulatorLauncher(new SimulatorLauncher(this));
    m_simulatorProgram = QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("modbus_loop_sim.exe"));
    m_thread = new QThread(this);
    m_worker = new PollWorker; // no parent: moved to the worker thread
    m_worker->moveToThread(m_thread);
    connect(m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    m_thread->start();

    m_refreshTimer = new QTimer(this);
    m_refreshTimer->setInterval(100);

    m_window->trendPlot()->setRecorder(&m_recorder);
    m_window->cursorPanel()->setRecorder(&m_recorder);
    m_window->analysisPanel()->setRecorder(&m_recorder);

    m_writes = new WriteController(m_window->tagModel(), m_window, this);
    m_encoding = new EncodingMonitor(m_window->tagModel(), m_window, this);

    // Dialog seams (tests replace them): the real dialogs.
    m_prompts.question = [this](const QString &title, const QString &text,
                                QMessageBox::StandardButtons buttons,
                                QMessageBox::StandardButton defaultButton) {
        if (m_yesLabel.isEmpty())
            return QMessageBox::question(m_window, title, text, buttons, defaultButton);
        QMessageBox box(QMessageBox::Question, title, text, buttons, m_window);
        box.setTextFormat(Qt::RichText);
        box.setDefaultButton(defaultButton);
        if (QAbstractButton *yes = box.button(QMessageBox::Yes))
            yes->setText(m_yesLabel);
        box.exec();
        return box.standardButton(box.clickedButton());
    };
    m_prompts.information = [this](const QString &title, const QString &text) {
        QMessageBox box(QMessageBox::Information, title, text, QMessageBox::Ok, m_window);
        box.setTextFormat(Qt::RichText);
        box.exec();
    };
    m_prompts.warning = [this](const QString &title, const QString &text) {
        QMessageBox::warning(m_window, title, text);
    };
    m_prompts.saveFileName = [this](const QString &caption, const QString &path, const QString &filter) {
        return QFileDialog::getSaveFileName(m_window, caption, path, filter);
    };
    m_prompts.openFileName = [this](const QString &caption, const QString &dir, const QString &filter) {
        return QFileDialog::getOpenFileName(m_window, caption, dir, filter);
    };
    m_prompts.exec = [](QDialog &dialog) { dialog.exec(); };
    m_prompts.openUrl = [](const QUrl &url) { return QDesktopServices::openUrl(url); };
    m_prompts.recovery = [this](const QString &title, const QString &text) {
        // Not a QMessageBox: with only Yes and No it takes Esc as No, which would delete the file.
        constexpr int kDiscard = 2; // apart from QDialog::Rejected (closed) and Accepted
        QDialog box(m_window);
        box.setWindowTitle(title);
        auto *layout = new QVBoxLayout(&box);
        auto *label = new QLabel(text, &box);
        label->setTextFormat(Qt::PlainText);
        layout->addWidget(label);
        auto *buttons = new QDialogButtonBox(&box);
        QPushButton *restore = buttons->addButton(tr("Restore"), QDialogButtonBox::YesRole);
        QPushButton *discard = buttons->addButton(tr("Discard"), QDialogButtonBox::NoRole);
        restore->setDefault(true);
        QObject::connect(restore, &QPushButton::clicked, &box, &QDialog::accept);
        QObject::connect(discard, &QPushButton::clicked, &box, [&box] { box.done(kDiscard); });
        layout->addWidget(buttons);
        const int result = box.exec();
        if (result == QDialog::Accepted)
            return RecoveryChoice::Restore;
        return result == kDiscard ? RecoveryChoice::Discard : RecoveryChoice::Dismiss;
    };

    m_recoveryTimer = new QTimer(this);
    m_recoveryTimer->setInterval(kAutosaveIntervalMs);
    connect(m_recoveryTimer, &QTimer::timeout, this, &AppController::autosaveRecovery);
    setRecoveryFolder(RecoveryStore::defaultFolder()); // touches no file yet

    wireConnection();
    wireData();
    wireTags();
    wireWrites();
    wireActions();
    wireQuickWrites();
    wireClassroomSafety();
    wireTrace();
    wireExplorer();

    m_window->setCloseHandler([this] {
        if (!maybeSave())
            return false;
        // A normal close: saved or given up, so nothing to offer at the next start.
        m_recoveryTimer->stop();
        m_recovery->discard();
        return true;
    });

    // Every start: an empty Untitled project (unmodified) with the last connection settings.
    m_window->connectionBar()->setSettings(lastConnection());
    m_window->connectionBar()->setRecentHosts(recentHosts(QSettings()));
    m_window->tagModel()->setTags({}, 1);
    m_encoding->onTagsReplaced();
    pushTags();
    m_window->analysisPanel()->setSettings(AnalysisSettings{});
    m_window->tagTable()->setHiddenColumns(compactHiddenColumns());
    updateRecentMenu();
    m_refreshTimer->start();
    m_recoveryTimer->start();
    updateTitle();
}

QString AppController::lockedMessage()
{
    return tr("The tag configuration is locked (Options > Lock tag configuration)");
}

AppController::~AppController()
{
    m_window->setCloseHandler({});
    m_refreshTimer->stop();
    if (m_thread->isRunning()) {
        QMetaObject::invokeMethod(m_worker, &PollWorker::disconnectFrom, Qt::BlockingQueuedConnection);
        m_thread->quit();
        m_thread->wait();
    }
    // The widgets may outlive the recorder; do not leave them a dangling pointer.
    m_window->trendPlot()->setRecorder(nullptr);
    m_window->cursorPanel()->setRecorder(nullptr);
    m_window->analysisPanel()->setRecorder(nullptr);
}

void AppController::connectWith(const ConnectionSettings &s)
{
    if (!prepareConnect())
        return;
    storeLastConnection(s);
    m_connectingWith = s;
    m_rememberHost = true;
    m_writes->setServer(QStringLiteral("%1:%2 unit %3").arg(s.host).arg(s.port).arg(s.unitId));
    QMetaObject::invokeMethod(m_worker, [w = m_worker, s] { w->connectTo(s); }, Qt::QueuedConnection);
}

void AppController::setSimulatorLauncher(SimulatorLauncher *launcher)
{
    if (m_simulator) {
        m_simulator->disconnect(this);
        delete m_simulator;
    }
    m_simulator = launcher;
    if (!m_simulator)
        return;
    m_simulator->setParent(this);
    connect(m_simulator, &SimulatorLauncher::started, this, &AppController::onSimulatorStarted);
    connect(m_simulator, &SimulatorLauncher::failed, this, &AppController::onSimulatorFailed);
}

void AppController::onSimulatorStarted()
{
    if (!m_connectPending)
        return;
    m_connectPending = false;
    connectWith(m_window->connectionBar()->settings());
}

void AppController::onSimulatorFailed(const QString &reason)
{
    if (!m_connectPending) {
        m_window->showStatusMessage(reason);
        return;
    }
    m_connectPending = false;
    warn(tr("Load simulation"), reason);
}

void AppController::wireConnection()
{
    ConnectionBar *bar = m_window->connectionBar();
    connect(bar, &ConnectionBar::connectRequested, this, [this](const ConnectionSettings &s) {
        m_connectPending = false; // the user's Connect cancels a pending automatic connection
        connectWith(s);
    });
    connect(bar, &ConnectionBar::disconnectRequested, this, [this] {
        QMetaObject::invokeMethod(m_worker, &PollWorker::disconnectFrom, Qt::QueuedConnection);
    });
    connect(bar, &ConnectionBar::settingsEdited, this, [this] { setModified(true); });
    connect(bar, &ConnectionBar::recentHostsCleared, this, [this] {
        QSettings settings;
        clearRecentHosts(settings);
        m_window->connectionBar()->setRecentHosts({});
    });

    connect(m_worker, &PollWorker::stateChanged, this, [this](ConnectionState state, const QString &detail) {
        const bool wasConnected = m_state == ConnectionState::Connected;
        m_state = state;
        updateRegisterLocks();
        m_window->connectionBar()->setState(state, detail);
        m_window->setConnectionStatus(state, detail);
        // Before the writes: they are given up on a disconnect, and the step test must end first.
        m_window->analysisPanel()->stepAssistant()->setConnected(state == ConnectionState::Connected);
        m_writes->setConnected(state == ConnectionState::Connected);
        if (QuickWritePanel *panel = m_window->quickWritePanel())
            panel->setConnected(state == ConnectionState::Connected);
        if (m_explorer)
            m_explorer->setConnected(state == ConnectionState::Connected);
        if (state == ConnectionState::Disconnected) {
            m_dropSamples = false;
            m_rememberHost = false; // a failed attempt is not a server the app connected to
            m_window->tagModel()->clearLiveValues();
        }
        if (state == ConnectionState::Connected && m_rememberHost) {
            m_rememberHost = false;
            QSettings settings;
            addRecentHost(settings, RecentHost{m_connectingWith.host, m_connectingWith.port,
                                               m_connectingWith.unitId});
            m_window->connectionBar()->setRecentHosts(recentHosts(settings));
        }
        if (state == ConnectionState::Connected)
            m_encoding->onConnected();
        else if (wasConnected)
            m_encoding->onDisconnected();
    });
    connect(m_worker, &PollWorker::message, this,
            [this](const QString &text) { m_window->showStatusMessage(text); });
}

void AppController::wireData()
{
    connect(m_worker, &PollWorker::samplesReady, this, [this](const SampleBatch &batch) {
        if (m_dropSamples)
            return; // in flight while a session is being loaded
        SampleBatch shifted = batch;
        shifted.t += m_timeOffset; // continuing a loaded recording
        const quint64 rowsBefore = m_recorder.evictedCount() + quint64(m_recorder.size());
        m_recorder.append(shifted);
        // Rows without any reading (the server does not answer) are nothing to save.
        const bool hasData = std::any_of(shifted.samples.cbegin(), shifted.samples.cend(),
                                         [](const TagSample &s) { return s.quality == Quality::Good; });
        if (hasData && m_recorder.evictedCount() + quint64(m_recorder.size()) != rowsBefore) {
            if (!m_unsavedFrom)
                m_unsavedFrom = shifted.t;
            m_unsavedTo = shifted.t;
            m_recoveryStale = true;
            // Only on a change: the title must not be set again for every sample.
            if (recordingDirty() != m_titleRecordingDirty)
                updateTitle();
        }
        // A batch decoded with the previous tag configuration must not refresh the table's
        // live values (they vouch for 32-bit writes): wait until the worker has the new tags.
        const bool accepted = m_tagsApplied == m_tagsGeneration;
        if (accepted)
            m_window->tagModel()->updateSamples(shifted);
        m_newData = true;
        // Last: it may open a modal dialog (the event loop then keeps delivering samples).
        if (accepted)
            m_encoding->onSamples(batch);
    });
    connect(m_worker, &PollWorker::timeBaseReset, this,
            [this](const QDateTime &wall) { onTimeBaseReset(wall); });
    connect(m_refreshTimer, &QTimer::timeout, this, [this] {
        if (!m_newData)
            return;
        m_newData = false;
        m_window->trendPlot()->refresh();
        m_window->analysisPanel()->refresh();
        m_window->cursorPanel()->refresh();
    });

    connect(m_window->trendPlot(), &TrendPlot::axisRangesChanged, this, [this] { setModified(true); });
    connect(m_window->trendPlot(), &TrendPlot::clearDataRequested, this, [this] {
        if (m_recorder.size() > 0) {
            const auto answer = ask(tr("Clear data"),
                tr("Discard all recorded data? This cannot be undone."));
            if (answer != QMessageBox::Yes)
                return;
        }
        // The timeBaseReset handler clears the recorder and the plot.
        QMetaObject::invokeMethod(m_worker, &PollWorker::resetTimeBase, Qt::QueuedConnection);
        m_window->trendPlot()->cursors()->clear();
    });

    PlotCursors *cursors = m_window->trendPlot()->cursors();
    connect(cursors, &PlotCursors::cursorsChanged, this, [this, cursors] {
        QMap<int, double> all;
        for (int n : cursors->cursorNumbers())
            all.insert(n, *cursors->cursor(n));
        m_window->cursorPanel()->setCursors(all);
    });
    connect(m_window->cursorPanel(), &CursorPanel::removeCursorRequested, cursors,
            &PlotCursors::removeCursor);

    AnalysisPanel *analysis = m_window->analysisPanel();
    connect(analysis, &AnalysisPanel::settingsChanged, this, [this] { setModified(true); });
    connect(analysis, &AnalysisPanel::exportResultsRequested, this, [this] { exportAnalysisResults(); });
    connect(analysis, &AnalysisPanel::resultsChanged, this, [this] {
        const QList<StepResult> results = m_window->analysisPanel()->results();
        const bool integrating =
            m_window->analysisPanel()->settings().processType == ProcessType::Integrating;
        m_window->actions().exportAnalysisCsv->setEnabled(!integrating && !results.isEmpty()
                                                          && results.first().valid);
    });
}

void AppController::wireTags()
{
    connect(m_window->tagModel(), &TagTableModel::tagsEdited, this, [this] {
        pushTags();
        setModified(true);
        m_encoding->onTagsChanged();
    });
    // The visible columns are saved in the project.
    connect(m_window->tagTable(), &TagTableWidget::hiddenColumnsChanged, this,
            [this] { setModified(true); });
}

void AppController::wireWrites()
{
    connect(m_window->tagModel(), &TagTableModel::writeRequested, m_writes, &WriteController::requestWrite);
    connect(m_window->tagTable(), &TagTableWidget::writeSelectionRequested, m_writes,
            &WriteController::requestWriteSelection);
    connect(m_writes, &WriteController::writeRegisters, m_worker, &PollWorker::writeRegisters,
            Qt::QueuedConnection);
    connect(m_writes, &WriteController::writeCoils, m_worker, &PollWorker::writeCoils,
            Qt::QueuedConnection);
    connect(m_worker, &PollWorker::writeFinished, m_writes, &WriteController::onWriteFinished);
    connect(m_writes, &WriteController::message, this,
            [this](const QString &text) { m_window->showStatusMessage(text); });
    StepAssistant *assistant = m_window->analysisPanel()->stepAssistant();
    assistant->setWriter([writes = QPointer<WriteController>(m_writes)](TagId id, double value) {
        return writes ? writes->startWrite(id, value) : quint64(0);
    });
    connect(m_writes, &WriteController::writeOutcome, assistant, &StepAssistant::onWriteOutcome);
    connect(assistant, &StepAssistant::message, this,
            [this](const QString &text) { m_window->showStatusMessage(text); });
    connect(m_window->tagTable(), &TagTableWidget::detectEncodingRequested, m_encoding,
            &EncodingMonitor::detectNow);
    connect(m_writes, &WriteController::detectEncodingRequested, m_encoding,
            &EncodingMonitor::detectNow);
    connect(m_encoding, &EncodingMonitor::message, this,
            [this](const QString &text) { m_window->showStatusMessage(text); });
    connect(m_encoding, &EncodingMonitor::readRequested, m_worker, &PollWorker::readRegisters,
            Qt::QueuedConnection);
    connect(m_worker, &PollWorker::readFinished, m_encoding, &EncodingMonitor::onReadFinished);
    connect(m_worker, &PollWorker::readFinished, this, &AppController::onAddTagReadFinished);
    connect(m_encoding, &EncodingMonitor::addressBaseChangeRequested, this, [this](int base) {
        setAddressBase(base);
        setModified(true);
    });
    m_window->tagTable()->setAddTagHandler([this] { addTagDialog(); });
}

void AppController::wireActions()
{
    const MainWindow::Actions &a = m_window->actions();
    connect(a.newProject, &QAction::triggered, this, [this] { newProject(); });
    connect(a.openProject, &QAction::triggered, this, [this] { openDialog(); });
    connect(a.openExample, &QAction::triggered, this, [this] { openExampleDialog(); });
    connect(a.loadSimulation, &QAction::triggered, this, [this] { loadSimulationDialog(); });
    connect(a.saveProject, &QAction::triggered, this, [this] { save(); });
    connect(a.saveProjectAs, &QAction::triggered, this, [this] { saveAs(); });
    connect(a.saveSession, &QAction::triggered, this, [this] { saveSessionDialog(); });
    connect(a.openSession, &QAction::triggered, this, [this] { openSessionDialog(); });
    connect(a.exportImage, &QAction::triggered, this, [this] { exportImage(); });
    connect(a.exportLabReport, &QAction::triggered, this, [this] { exportLabReport(); });
    connect(a.exportCsv, &QAction::triggered, this, [this] { exportCsv(); });
    connect(a.exportAnalysisCsv, &QAction::triggered, this, [this] { exportAnalysisResults(); });
    connect(a.lockTags, &QAction::toggled, this, [this](bool on) { onLockActionToggled(on); });
    connect(a.oneBasedAddresses, &QAction::toggled, this, [this](bool on) {
        m_window->tagModel()->setAddressBase(on ? 1 : 0);
        QMetaObject::invokeMethod(m_worker, [w = m_worker, on] { w->setAddressBase(on ? 1 : 0); },
                                  Qt::QueuedConnection);
        m_window->tracePanel()->setAddressBase(on ? 1 : 0);
        if (m_explorer)
            m_explorer->setAddressBase(on ? 1 : 0);
        setModified(true);
    });
    connect(a.quickStart, &QAction::triggered, this, [this] { openDocumentation(false); });
    connect(a.userGuide, &QAction::triggered, this, [this] { openDocumentation(true); });
}

void AppController::wireTrace()
{
    // The trace is kept across disconnections; only its Clear button empties it.
    connect(m_worker, &PollWorker::framesReady, m_window->tracePanel(), &TracePanel::addFrames);

    // Its "Selected tag" filter follows the tag table: the current row if it is selected, else the
    // first selected one. Edits, removals and a loaded project change the tag too.
    TagTableWidget *table = m_window->tagTable();
    TagTableModel *model = m_window->tagModel();
    const auto update = [this, table, model] {
        const QList<int> rows = table->selectedRows();
        std::optional<Tag> tag;
        if (!rows.isEmpty()) {
            const int current = table->view()->currentIndex().row();
            const int row = rows.contains(current) ? current : rows.first();
            if (row < model->rowCount())
                tag = model->tagAt(row);
        }
        m_window->tracePanel()->setSelectedTag(tag);
    };
    const QItemSelectionModel *selection = table->view()->selectionModel();
    connect(selection, &QItemSelectionModel::selectionChanged, this, update);
    connect(selection, &QItemSelectionModel::currentRowChanged, this, update);
    connect(model, &TagTableModel::tagsEdited, this, update);
    connect(model, &QAbstractItemModel::rowsRemoved, this, update);
    connect(model, &QAbstractItemModel::modelReset, this, update);
}

void AppController::wireExplorer()
{
    connect(m_window->actions().exploreRegisters, &QAction::triggered, this, [this] { showExplorer(); });
    connect(m_worker, &PollWorker::scanProgress, this, [this](quint64 id, int decided, int total) {
        if (m_explorer && id == m_scanRequest)
            m_explorer->onScanProgress(decided, total);
    });
    connect(m_worker, &PollWorker::scanFinished, this, [this](quint64 id, const ScanResult &result) {
        if (!m_explorer || id != m_scanRequest)
            return;
        m_scanRequest = 0;
        m_explorer->onScanFinished(result);
    });
    // Creating a tag follows the same condition as the tag table's Add button.
    connect(m_window->tagModel(), &TagTableModel::lockedChanged, this, [this](bool locked) {
        if (m_explorer)
            m_explorer->setCreateTagAllowed(!locked, locked ? lockedMessage() : QString());
    });
}

void AppController::showExplorer()
{
    if (!m_explorer) {
        m_explorer = new RegisterExplorer(m_window);
        m_explorer->setAddressBase(m_window->tagModel()->addressBase());
        m_explorer->setConnected(m_state == ConnectionState::Connected);
        const bool locked = m_window->tagModel()->isLocked();
        m_explorer->setCreateTagAllowed(!locked, locked ? lockedMessage() : QString());
        connect(m_explorer, &RegisterExplorer::scanRequested, this,
                [this](Area area, quint16 start, int count, const ScanBudget &budget) {
                    const quint64 id = m_nextScanRequest++;
                    m_scanRequest = id;
                    QMetaObject::invokeMethod(
                        m_worker,
                        [w = m_worker, id, area, start, count, budget] {
                            w->scanRegisters(id, area, start, count, budget);
                        },
                        Qt::QueuedConnection);
                });
        connect(m_explorer, &RegisterExplorer::cancelRequested, this, [this] {
            QMetaObject::invokeMethod(m_worker, [w = m_worker, id = m_scanRequest] { w->cancelScan(id); },
                                      Qt::QueuedConnection);
        });
        connect(m_explorer, &RegisterExplorer::createTagRequested, this,
                [this](const Tag &prototype) { addTagDialog(&prototype, m_explorer); });
    }
    m_explorer->show();
    m_explorer->setWindowState(m_explorer->windowState() & ~Qt::WindowMinimized);
    m_explorer->raise();
    m_explorer->activateWindow();
}

void AppController::wireQuickWrites()
{
    if (QuickWritePanel *panel = m_window->quickWritePanel()) {
        connect(panel, &QuickWritePanel::quickWriteRequested, m_writes, &WriteController::requestQuickWrite);
        panel->setConnected(m_state == ConnectionState::Connected);
    }
    QAction *action = m_window->actions().confirmQuickWrites;
    if (!action)
        return;
    {
        const QSignalBlocker blocker(action);
        action->setChecked(m_writes->quickConfirm());
    }
    connect(action, &QAction::toggled, m_writes, &WriteController::setQuickConfirm);
    connect(m_writes, &WriteController::quickConfirmChanged, this, [action](bool on) {
        const QSignalBlocker blocker(action);
        action->setChecked(on);
    });
}

void AppController::wireClassroomSafety()
{
    TagTableModel *model = m_window->tagModel();
    updateRegisterLocks();

    connect(model, &TagTableModel::writableCleared, this,
            [this](TagId id, const QString &was, const QString &) {
        // Shown after the edit has finished (tags pushed, encoding checks done, numbering
        // switched): a modal box here would run a nested event loop in the middle of the model
        // change. Tags cleared together (e.g. a numbering fix) share one box.
        m_writableCleared.append({id, was});
        if (m_writableCleared.size() == 1)
            QTimer::singleShot(0, this, &AppController::showWritableCleared);
    });
    model->setConfirmWritable([this](const TagTableModel::WritableAsk &request) {
        return confirmWritable(request);
    });

    connect(m_writes, &WriteController::writeLogged, this,
            [this](const WriteLogEntry &entry) { onWriteLogged(entry); });
    if (WriteLogPanel *panel = m_window->writeLogPanel())
        panel->setFolder(m_writeLog.folder());
}

void AppController::showWritableCleared()
{
    const QList<std::pair<TagId, QString>> cleared = std::exchange(m_writableCleared, {});
    TagTableModel *model = m_window->tagModel();
    QList<std::pair<QString, QString>> found; // name, register text now
    QString was;
    for (const auto &[id, before] : cleared) {
        const int row = model->rowOf(id);
        if (row < 0)
            continue;
        found.append({model->tagAt(row).name, model->registerText(model->tagAt(row))});
        was = before;
    }
    if (found.isEmpty())
        return;
    const QString again = m_state != ConnectionState::Disconnected
        ? tr("Disconnect, then tick Writable again to write to the new register.")
        : tr("Tick Writable again to write to the new register.");
    QString text;
    if (found.size() == 1) {
        text = rich::headline(tr("'%1' is no longer writable.").arg(found.first().first))
            + rich::rows({{tr("Was:"), was}, {tr("Now:"), found.first().second}});
    } else {
        QStringList lines;
        for (const auto &[name, now] : found)
            lines << tr("'%1' (now %2)").arg(name, now);
        text = rich::headline(tr("%n tag(s) are no longer writable: their registers changed.", nullptr,
                                     static_cast<int>(found.size())))
            + rich::bullets(lines);
    }
    m_prompts.information(tr("Writable turned off"), text + rich::paragraph(again));
}

bool AppController::confirmWritable(const TagTableModel::WritableAsk &request)
{
    QString text = rich::headline(tr("Make '%1' writable?").arg(request.tagName))
        + rich::rows({{tr("Register:"), request.registerText}});
    if (request.wasInput) {
        text += rich::paragraph(
            tr("This tag was an input register (%1). The holding register with the same number "
               "can be a different value in the device.").arg(request.inputRegisterText));
    }
    text += rich::paragraph(tr("Values typed in its Value cell are then written to the device."));
    return askYesCancel(tr("Make writable"), text, tr("Make writable"));
}

bool AppController::askYesCancel(const QString &title, const QString &text, const QString &yesLabel)
{
    m_yesLabel = yesLabel;
    const auto answer = ask(title, text, QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
    m_yesLabel.clear();
    return answer == QMessageBox::Yes;
}

void AppController::updateRegisterLocks()
{
    TagTableModel *model = m_window->tagModel();
    const bool connected = m_state != ConnectionState::Disconnected;
    model->setConnected(connected);
    if (QAction *action = m_window->actions().oneBasedAddresses)
        action->setEnabled(!connected && !model->isLocked());
}

void AppController::applyLocked(bool locked)
{
    m_window->tagModel()->setLocked(locked);
    if (QAction *action = m_window->actions().lockTags) {
        const QSignalBlocker blocker(action);
        action->setChecked(locked);
    }
    m_window->setTagsLocked(locked);
    updateRegisterLocks();
}

void AppController::onLockActionToggled(bool on)
{
    if (on) {
        applyLocked(true);
        setModified(true);
        return;
    }
    const bool yes = askYesCancel(
        tr("Unlock tags"),
        rich::paragraph(tr("Unlock the tag configuration? Students can then change registers and "
                           "make tags writable.")),
        tr("Unlock"));
    if (!yes) {
        applyLocked(true); // re-checks the action without another toggled
        return;
    }
    applyLocked(false);
    setModified(true);
}

void AppController::onWriteLogged(const WriteLogEntry &entry)
{
    WriteLogPanel *panel = m_window->writeLogPanel();
    if (panel)
        panel->addEntry(entry);
    QString error;
    if (m_writeLog.append(entry, &error)) {
        if (panel)
            panel->setFileError(QString());
        return;
    }
    if (!m_writeLogErrorShown) {
        m_writeLogErrorShown = true;
        m_window->showStatusMessage(tr("Write log not saved: %1").arg(error));
    }
    if (panel)
        panel->setFileError(error);
}

void AppController::pushTags()
{
    const QList<Tag> tags = m_window->tagModel()->tags();
    const quint64 generation = ++m_tagsGeneration;
    QMetaObject::invokeMethod(
        m_worker,
        [w = m_worker, tags, generation, self = QPointer<AppController>(this)] {
            w->setTags(tags);
            // Queued after every batch the worker emitted with the old tags.
            QMetaObject::invokeMethod(self, [self, generation] {
                if (self && generation > self->m_tagsApplied)
                    self->m_tagsApplied = generation;
            }, Qt::QueuedConnection);
        },
        Qt::QueuedConnection);
    m_window->trendPlot()->setTags(tags);
    m_window->cursorPanel()->setTags(tags);
    m_window->analysisPanel()->setTags(tags);
}

void AppController::setModified(bool modified)
{
    m_modified = modified;
    updateTitle();
}

void AppController::updateTitle()
{
    QString name = tr("Untitled");
    if (!m_projectPath.isEmpty())
        name = QFileInfo(m_projectPath).completeBaseName();
    else if (!m_sessionPath.isEmpty())
        name = QFileInfo(m_sessionPath).fileName();
    m_titleRecordingDirty = recordingDirty();
    m_window->setDocumentTitle(name, m_modified || m_titleRecordingDirty);
}

double AppController::unsavedSeconds() const
{
    if (!m_unsavedFrom || m_recorder.size() == 0)
        return 0.0;
    // The first unsaved row may have been evicted from a full recorder.
    return std::max(0.0, m_unsavedTo - std::max(*m_unsavedFrom, m_recorder.timeAt(0)));
}

bool AppController::recordingDirty() const
{
    if (!m_unsavedFrom || m_recorder.size() == 0)
        return false;
    // Anything added to a session counts; the tolerance absorbs rounding of the row times.
    return m_sessionLoaded || unsavedSeconds() >= kUnsavedSeconds - 1e-6;
}

QString AppController::durationText(double seconds)
{
    const qint64 s = std::max<qint64>(1, qRound64(seconds));
    if (s < 60)
        return tr("%1 s").arg(s);
    if (s < 3600)
        return tr("%1 min").arg(s / 60);
    return tr("%1 h %2 min").arg(s / 3600).arg((s % 3600) / 60, 2, 10, QLatin1Char('0'));
}

bool AppController::maybeSave()
{
    if (recordingDirty()) {
        // One question only: a saved session also contains the project.
        QString text = tr("The recording of the last %1 is not saved. Save it as a session?")
                           .arg(durationText(unsavedSeconds()));
        if (m_modified)
            text += QStringLiteral("\n\n")
                    + tr("The project has unsaved changes too. The session includes them.");
        const auto answer = ask(tr("Unsaved recording"), text,
            QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
        if (answer == QMessageBox::Save)
            return saveSessionDialog();
        return answer == QMessageBox::Discard;
    }
    if (!m_modified)
        return true;
    const auto answer = ask(tr("Unsaved changes"),
        tr("The project has unsaved changes. Save them?"),
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
    if (answer == QMessageBox::Save)
        return save();
    return answer == QMessageBox::Discard;
}

Project AppController::currentProject() const
{
    Project p;
    p.connection = m_window->connectionBar()->settings();
    p.tags = m_window->tagModel()->tags();
    p.nextTagId = m_window->tagModel()->nextTagId();
    p.addressBase = m_window->tagModel()->addressBase();
    p.analysis = m_window->analysisPanel()->settings();
    p.hiddenColumns = m_window->tagTable()->hiddenColumns();
    p.yLeft = m_window->trendPlot()->axisRange(QwtAxis::YLeft);
    p.yRight = m_window->trendPlot()->axisRange(QwtAxis::YRight);
    p.locked = m_window->tagModel()->isLocked();
    return p;
}

void AppController::disconnectForProjectChange()
{
    if (m_state == ConnectionState::Disconnected)
        return;
    // Samples already queued by the worker belong to the old tags.
    m_dropSamples = true;
    // Same path as the Disconnect button.
    QMetaObject::invokeMethod(m_worker, &PollWorker::disconnectFrom, Qt::QueuedConnection);
    m_window->showStatusMessage(tr("Disconnected to load project"));
}

void AppController::applyProject(const Project &project)
{
    disconnectForProjectChange();
    m_window->connectionBar()->setSettings(project.connection);
    m_window->tagModel()->setTags(project.tags, project.nextTagId);
    m_encoding->onTagsReplaced();
    setAddressBase(project.addressBase);
    pushTags();
    m_window->analysisPanel()->setSettings(project.analysis);
    m_window->tagTable()->setHiddenColumns(project.hiddenColumns);
    m_window->trendPlot()->setAxisRange(QwtAxis::YLeft, project.yLeft);
    m_window->trendPlot()->setAxisRange(QwtAxis::YRight, project.yRight);
    applyLocked(project.locked);
}

void AppController::setAddressBase(int base)
{
    // Loading a project must not mark it modified: update the action without its toggled slot.
    QAction *action = m_window->actions().oneBasedAddresses;
    const QSignalBlocker blocker(action);
    action->setChecked(base == 1);
    m_window->tagModel()->setAddressBase(base);
    m_window->tracePanel()->setAddressBase(base);
    if (m_explorer)
        m_explorer->setAddressBase(base);
    QMetaObject::invokeMethod(m_worker, [w = m_worker, base] { w->setAddressBase(base); },
                              Qt::QueuedConnection);
}

bool AppController::saveTo(const QString &path)
{
    QString error;
    if (!saveProject(path, currentProject(), &error)) {
        warn(tr("Save project"),
                             tr("Could not save \"%1\":\n%2").arg(path, error));
        return false;
    }
    m_projectPath = path;
    m_projectIsExample = false;
    m_sessionPath.clear();
    QSettings().setValue(QStringLiteral("project/dir"), QFileInfo(path).absolutePath());
    setModified(false);
    rememberRecentFile(path);
    m_window->showStatusMessage(tr("Saved %1").arg(QFileInfo(path).fileName()));
    return true;
}

bool AppController::save()
{
    if (m_projectPath.isEmpty() || m_projectIsExample)
        return saveAs();
    return saveTo(m_projectPath);
}

bool AppController::saveAs()
{
    const QString dir = QSettings().value(QStringLiteral("project/dir")).toString();
    QString path = saveFileName(tr("Save project as"), dir,
                                                tr("Modbus Control project (*.mbproj)"));
    if (path.isEmpty())
        return false;
    if (QFileInfo(path).suffix().compare(QStringLiteral("mbproj"), Qt::CaseInsensitive) != 0)
        path += QStringLiteral(".mbproj");
    return saveTo(path);
}

void AppController::newProject()
{
    if (!maybeSave())
        return;
    m_connectPending = false;
    disconnectForProjectChange();
    m_window->connectionBar()->setSettings(lastConnection());
    m_window->tagModel()->setTags({}, 1);
    m_encoding->onTagsReplaced();
    setAddressBase(0);
    pushTags();
    m_window->analysisPanel()->setSettings(AnalysisSettings{});
    m_window->tagTable()->setHiddenColumns(compactHiddenColumns());
    m_window->trendPlot()->setAxisRange(QwtAxis::YLeft, std::nullopt);
    m_window->trendPlot()->setAxisRange(QwtAxis::YRight, std::nullopt);
    applyLocked(false);
    m_projectPath.clear();
    discardRecording();
    setModified(false);
}

void AppController::openDialog()
{
    if (!maybeSave())
        return;
    const QString dir = QSettings().value(QStringLiteral("project/dir")).toString();
    const QString path = openFileName(tr("Open project"), dir,
                                                      tr("Modbus Control project (*.mbproj)"));
    if (!path.isEmpty() && loadFrom(path))
        rememberRecentFile(path);
}

void AppController::rememberRecentFile(const QString &path)
{
    QSettings settings;
    addRecentFile(settings, path);
    updateRecentMenu();
}

void AppController::updateRecentMenu()
{
    QMenu *menu = m_window->actions().recentMenu;
    if (!menu)
        return;
    // Old entries go with deleteLater(): one of them may be the action that is emitting now.
    for (QAction *old : menu->actions()) {
        menu->removeAction(old);
        old->deleteLater();
    }

    const QStringList files = recentFiles(QSettings());
    menu->setEnabled(!files.isEmpty());
    if (files.isEmpty())
        return;

    // Two files with the same name are told apart by their folder.
    auto sameName = [&files](const QString &path) {
        const QString name = QFileInfo(path).fileName();
        return std::count_if(files.cbegin(), files.cend(), [&name](const QString &other) {
            return QFileInfo(other).fileName().compare(name, Qt::CaseInsensitive) == 0;
        });
    };

    for (int i = 0; i < files.size(); ++i) {
        const QString &path = files.at(i);
        const QFileInfo info(path);
        QString label = info.fileName();
        if (sameName(path) > 1) {
            const QString folder = info.dir().dirName();
            label += QStringLiteral(" (%1)").arg(folder.isEmpty() ? info.absolutePath() : folder);
        }
        // An '&' in a file name is a literal character in a menu: doubled.
        label.replace(QLatin1Char('&'), QStringLiteral("&&"));
        const QString native = QDir::toNativeSeparators(path);
        QAction *action = menu->addAction(QStringLiteral("&%1 %2").arg(i + 1).arg(label));
        action->setToolTip(native);
        action->setStatusTip(native);
        connect(action, &QAction::triggered, this, [this, path] { openRecent(path); });
    }

    menu->addSeparator();
    QAction *clear = menu->addAction(tr("&Clear list"));
    connect(clear, &QAction::triggered, this, [this] {
        QSettings settings;
        clearRecentFiles(settings);
        updateRecentMenu();
    });
}

void AppController::openRecent(const QString &path)
{
    if (!QFileInfo::exists(path)) {
        QSettings settings;
        removeRecentFile(settings, path);
        updateRecentMenu();
        warn(tr("Open recent"),
             tr("Could not find \"%1\". It was removed from the list.")
                 .arg(QDir::toNativeSeparators(path)));
        return;
    }
    if (QFileInfo(path).suffix().compare(QStringLiteral("mbsession"), Qt::CaseInsensitive) == 0) {
        if (!maybeSave())
            return;
        loadSessionFile(path);
        return;
    }
    if (!maybeSave())
        return;
    if (loadFrom(path))
        rememberRecentFile(path);
}

QString AppController::examplesDir()
{
    const QDir app(QCoreApplication::applicationDirPath());
    const QStringList candidates{app.filePath(QStringLiteral("../examples")),
                                 app.filePath(QStringLiteral("../../../examples"))};
    for (const QString &candidate : candidates) {
        if (QFileInfo(candidate).isDir())
            return QDir::cleanPath(candidate);
    }
    return QSettings().value(QStringLiteral("project/dir")).toString();
}

void AppController::openExampleDialog()
{
    if (!maybeSave())
        return;
    const QString path = openFileName(tr("Open example"), examplesDir(),
                                      tr("Modbus Control projects (*.mbproj)"));
    if (path.isEmpty())
        return;
    loadAsExample(path);
}

bool AppController::loadAsExample(const QString &path)
{
    // An example is a template: Save asks where to save it (the examples folder may be read-only,
    // or tracked in the source tree), and the last project folder is kept.
    const QVariant dir = QSettings().value(QStringLiteral("project/dir"));
    if (!loadFrom(path))
        return false;
    m_projectIsExample = true;
    QSettings().setValue(QStringLiteral("project/dir"), dir);
    return true;
}

void AppController::loadSimulationDialog()
{
    const QList<SimulationEntry> entries = builtInSimulations();
    SimulationDialog dialog(entries, m_window);
    bool accepted = false;
    QObject::connect(&dialog, &QDialog::accepted, &dialog, [&accepted] { accepted = true; });
    runDialog(dialog);
    const int index = dialog.selectedIndex();
    if (!accepted || index < 0)
        return;
    const SimulationEntry &entry = entries.at(index);

    if (!maybeSave())
        return;

    const QString title = tr("Load simulation");
    const QString scenario = QDir(examplesDir()).absoluteFilePath(entry.scenarioFile);
    const QString projectPath = QDir(examplesDir()).absoluteFilePath(entry.projectFile);
    for (const QString &file : {m_simulatorProgram, scenario, projectPath}) {
        if (!QFileInfo::exists(file)) {
            warn(title, tr("Could not find \"%1\".").arg(QDir::toNativeSeparators(file)));
            return;
        }
    }
    QString error;
    const std::optional<Project> project = loadProject(projectPath, &error);
    if (!project) {
        warn(title, tr("Could not open \"%1\":\n%2").arg(QDir::toNativeSeparators(projectPath), error));
        return;
    }
    const quint16 port = project->connection.port;
    const bool wasRunning = m_simulator->isRunning();
    if (wasRunning) {
        if (!askYesCancel(title, tr("Restart the Loop Simulator with %1?").arg(entry.name),
                          tr("Restart")))
            return;
    } else if (m_simulator->isPortOpen(port)) {
        warn(title, tr("Something is already listening on 127.0.0.1:%1. Close it, then try again.")
                        .arg(int(port)));
        return;
    }

    m_connectPending = false;
    if (!loadAsExample(projectPath))
        return;
    if (wasRunning)
        m_simulator->stop();
    m_simulator->start(m_simulatorProgram,
                       {QStringLiteral("--scenario"), scenario, QStringLiteral("--port"),
                        QString::number(int(port))},
                       port);
    m_connectPending = true;
    m_window->showStatusMessage(tr("Starting the Loop Simulator..."));
}

bool AppController::loadFrom(const QString &path)
{
    QString error;
    const std::optional<Project> project = loadProject(path, &error);
    if (!project) {
        warn(tr("Open project"),
                             tr("Could not open \"%1\":\n%2").arg(path, error));
        return false;
    }
    m_connectPending = false;
    applyProject(*project);
    m_projectPath = path;
    m_projectIsExample = false;
    discardRecording();
    QSettings().setValue(QStringLiteral("project/dir"), QFileInfo(path).absolutePath());
    setModified(false);
    return true;
}

void AppController::clearSessionState()
{
    m_sessionPath.clear();
    m_sessionLoaded = false;
    m_continuePending = false;
    m_timeOffset = 0.0;
}

void AppController::discardRecording()
{
    // Its columns belong to the tags of the project that is being replaced.
    if (m_sessionLoaded || m_recorder.size() > 0) {
        clearRecording();
        m_window->trendPlot()->cursors()->clear();
    }
    clearSessionState();
}

void AppController::clearRecording()
{
    m_recorder.setCapacity(kDefaultRecorderRows); // also clears
    m_window->trendPlot()->resetData();
    m_window->analysisPanel()->resetData();
    m_window->cursorPanel()->refresh();
    QMetaObject::invokeMethod(m_worker, &PollWorker::resetTimeBase, Qt::QueuedConnection);
    onRecordingReplaced();
}

void AppController::onRecordingReplaced()
{
    m_unsavedFrom.reset();
    m_recoveryStale = false;
    m_recovery->discard();
    updateTitle();
}

void AppController::setRecoveryFolder(const QString &folder)
{
    delete m_recovery;
    m_recovery = new RecoveryStore(folder, this);
    connect(m_recovery, &RecoveryStore::failed, this, [this](const QString &error) {
        m_recoveryStale = true; // try again at the next tick
        if (m_recoveryErrorShown)
            return;
        m_recoveryErrorShown = true;
        m_window->showStatusMessage(tr("Recovery file not saved: %1").arg(error));
    });
}

void AppController::autosaveRecovery()
{
    if (!m_recoveryStale || !recordingDirty())
        return;
    if (m_recovery->save(currentProject(), m_recorder, currentCursors()))
        m_recoveryStale = false;
}

std::optional<double> AppController::lastRowTime() const
{
    if (m_recorder.size() == 0)
        return std::nullopt;
    return m_recorder.timeAt(m_recorder.size() - 1);
}

bool AppController::saveSessionDialog()
{
    QSettings settings;
    const QString dir = settings.value(QStringLiteral("session/dir")).toString();
    QString name = QStringLiteral("session.mbsession");
    if (!m_projectPath.isEmpty())
        name = QFileInfo(m_projectPath).completeBaseName() + QStringLiteral(".mbsession");
    else if (!m_sessionPath.isEmpty())
        name = QFileInfo(m_sessionPath).completeBaseName() + QStringLiteral(".mbsession");
    QString path = saveFileName(tr("Save session"), dir.isEmpty() ? name : QDir(dir).filePath(name),
        tr("Modbus Control sessions (*.mbsession)"));
    if (path.isEmpty())
        return false;
    if (QFileInfo(path).suffix().compare(QStringLiteral("mbsession"), Qt::CaseInsensitive) != 0)
        path += QStringLiteral(".mbsession");

    QString error;
    if (!saveSession(path, currentProject(), m_recorder, currentCursors(), &error)) {
        warn(tr("Save session"),
                             tr("Could not save \"%1\":\n%2").arg(path, error));
        return false;
    }
    settings.setValue(QStringLiteral("session/dir"), QFileInfo(path).absolutePath());
    m_sessionPath = path; // title (when no project file) and next default name
    rememberRecentFile(path);
    m_unsavedFrom.reset();
    m_recoveryStale = false;
    m_recovery->discard();
    updateTitle();
    m_window->showStatusMessage(tr("Session saved to %1").arg(QFileInfo(path).fileName()));
    return true;
}

SessionCursors AppController::currentCursors() const
{
    SessionCursors cursors;
    const PlotCursors *tc = m_window->trendPlot()->cursors();
    if (tc->hasC1())
        cursors.trendC1 = tc->c1();
    if (tc->hasC2())
        cursors.trendC2 = tc->c2();
    // One set of cursors since v1.2.6; the analysis fields are written equal to them so that
    // older versions still find cursors in the Analysis tab.
    cursors.analysisC1 = cursors.trendC1;
    cursors.analysisC2 = cursors.trendC2;
    for (int n = 3; n <= PlotCursors::kMaxCursors; ++n) {
        if (const auto t = tc->cursor(n))
            cursors.trendExtra.insert(n, *t);
    }
    return cursors;
}

void AppController::openSessionDialog()
{
    if (!maybeSave())
        return;
    const QString dir = QSettings().value(QStringLiteral("session/dir")).toString();
    const QString path = openFileName(tr("Open session"), dir,
        tr("Modbus Control sessions (*.mbsession)") + QStringLiteral(";;") + tr("All files (*)"));
    if (!path.isEmpty())
        loadSessionFile(path);
}

bool AppController::loadSessionFile(const QString &path)
{
    Project project;
    Recorder recording;
    SessionCursors cursors;
    QString error;
    if (!loadSession(path, project, recording, cursors, &error)) {
        warn(tr("Open session"),
                             tr("Could not open \"%1\":\n%2").arg(path, error));
        return false;
    }
    QSettings().setValue(QStringLiteral("session/dir"), QFileInfo(path).absolutePath());
    showSession(project, std::move(recording), cursors, path);
    rememberRecentFile(path);
    m_window->showStatusMessage(
        tr("Session loaded: %n row(s) (offline)", nullptr, static_cast<int>(m_recorder.size())));
    return true;
}

void AppController::showSession(const Project &project, Recorder &&recording,
                                const SessionCursors &cursors, const QString &path)
{
    m_connectPending = false;
    applyProject(project); // also disconnects and drops samples still on their way
    m_recorder = std::move(recording);
    m_continuePending = false;
    m_timeOffset = 0.0;
    m_sessionLoaded = true;
    m_sessionPath = path;
    m_projectPath.clear();
    onRecordingReplaced();

    TrendPlot *trend = m_window->trendPlot();
    trend->resetData();
    trend->setWindowSeconds(0.0); // All
    trend->refresh();
    m_window->analysisPanel()->resetData();
    m_window->analysisPanel()->refresh();
    m_window->cursorPanel()->refresh();
    m_newData = false;

    trend->cursors()->clear();
    // Sessions from before v1.2.6 may only have cursors in the (former) Analysis tab.
    std::optional<double> c1 = cursors.trendC1;
    std::optional<double> c2 = cursors.trendC2;
    if (!c1 && !c2) {
        c1 = cursors.analysisC1;
        c2 = cursors.analysisC2;
    }
    if (c1)
        trend->cursors()->setC1(*c1);
    if (c2)
        trend->cursors()->setC2(*c2);
    for (auto it = cursors.trendExtra.cbegin(); it != cursors.trendExtra.cend(); ++it)
        trend->cursors()->setCursor(it.key(), it.value());

    setModified(false);
}

bool AppController::prepareConnect()
{
    if (!m_sessionLoaded || m_recorder.size() == 0)
        return true;
    ContinueChoice choice = ContinueChoice::Cancel;
    if (m_continuePrompt) {
        choice = m_continuePrompt();
    } else {
        QMessageBox box(QMessageBox::Question, tr("Connect"),
                        tr("A recording from a session is loaded. Continue it or start a new one?"),
                        QMessageBox::NoButton, m_window);
        QPushButton *cont = box.addButton(tr("Continue this recording"), QMessageBox::AcceptRole);
        QPushButton *fresh = box.addButton(tr("Start a new recording"), QMessageBox::DestructiveRole);
        box.addButton(QMessageBox::Cancel);
        box.setDefaultButton(cont);
        box.exec();
        if (box.clickedButton() == cont)
            choice = ContinueChoice::Continue;
        else if (box.clickedButton() == fresh)
            choice = ContinueChoice::StartNew;
    }
    if (choice == ContinueChoice::Cancel)
        return false;
    if (choice == ContinueChoice::StartNew && recordingDirty() && !maybeSave())
        return false;
    if (choice == ContinueChoice::Continue) {
        m_continuePending = true;
    } else {
        m_sessionLoaded = false;
        m_sessionPath.clear();
        m_timeOffset = 0.0;
        onRecordingReplaced();
    }
    // Make sure a time base reset (with its wall-clock time) follows even if the worker
    // already has a running clock; it is queued ahead of the connect request.
    QMetaObject::invokeMethod(m_worker, &PollWorker::resetTimeBase, Qt::QueuedConnection);
    return true;
}

void AppController::onTimeBaseReset(const QDateTime &wall)
{
    if (m_continuePending && m_recorder.size() > 0) {
        m_continuePending = false;
        const double last = *lastRowTime();
        double offset = last + 1.0;
        const QDateTime start = m_recorder.startTime();
        if (start.isValid() && wall.isValid())
            offset = static_cast<double>(start.msecsTo(wall)) / 1000.0;
        constexpr double kGap = 1.0e-3;
        offset = std::max(offset, last + 2.0 * kGap);
        m_timeOffset = offset;
        // One all-NaN row breaks the trace between the old and the new samples.
        SampleBatch gap;
        gap.t = last + kGap;
        m_recorder.append(gap); // not data: the session stays as saved until a sample arrives
        m_newData = true;
        updateTitle();
        return;
    }
    m_continuePending = false;
    m_timeOffset = 0.0;
    if (m_sessionLoaded) { // the loaded recording is being discarded (Clear data)
        m_sessionLoaded = false;
        m_sessionPath.clear();
        updateTitle();
    }
    if (m_recorder.capacity() != kDefaultRecorderRows)
        m_recorder.setCapacity(kDefaultRecorderRows); // a loaded session may have raised it
    m_recorder.clear();
    m_recorder.setStartTime(wall);
    m_window->trendPlot()->resetData();
    m_window->analysisPanel()->resetData();
    m_window->cursorPanel()->refresh();
    m_newData = false;
    onRecordingReplaced();
}

QMessageBox::StandardButton AppController::ask(const QString &title, const QString &text,
                                               QMessageBox::StandardButtons buttons,
                                               QMessageBox::StandardButton defaultButton)
{
    return m_prompts.question(title, text, buttons, defaultButton);
}

void AppController::warn(const QString &title, const QString &text)
{
    m_prompts.warning(title, text);
}

QString AppController::saveFileName(const QString &caption, const QString &path, const QString &filter)
{
    return m_prompts.saveFileName(caption, path, filter);
}

QString AppController::openFileName(const QString &caption, const QString &dir, const QString &filter)
{
    return m_prompts.openFileName(caption, dir, filter);
}

void AppController::runDialog(QDialog &dialog)
{
    m_prompts.exec(dialog);
}

void AppController::offerRecovery()
{
    QList<RecoveryStore::Abandoned> found = m_recovery->findAbandoned();
    while (!found.isEmpty()) {
        const RecoveryStore::Abandoned newest = found.takeFirst();
        if (!QFile(newest.path).open(QIODevice::ReadOnly))
            continue; // in use by a virus scanner or a backup: offered at the next start
        Project project;
        Recorder recording;
        SessionCursors cursors;
        QString error;
        if (!loadSession(newest.path, project, recording, cursors, &error) || recording.size() == 0) {
            if (error.isEmpty()) {
                if (m_recovery->removeAbandoned(newest.path))
                    m_window->showStatusMessage(tr("An empty recovery file was deleted"));
                continue;
            }
            // It may be the only copy, e.g. written by a newer version: never deleted.
            const QString kept = m_recovery->setAside(newest.path);
            if (!kept.isEmpty()) { // empty: another copy took it meanwhile
                warn(tr("Recover recording"),
                     tr("A recovered recording could not be read:\n%1\n\nThe file was kept as \"%2\".")
                         .arg(error, QDir::toNativeSeparators(kept)));
            }
            continue;
        }

        const QDateTime saved = newest.savedAt.toLocalTime();
        const QString when = saved.date() == QDate::currentDate()
                                 ? QLocale().toString(saved.time(), QLocale::ShortFormat)
                                 : QLocale().toString(saved, QLocale::ShortFormat);
        const double seconds = recording.timeAt(recording.size() - 1) - recording.timeAt(0);
        const RecoveryChoice choice = m_prompts.recovery(
            tr("Recover recording"),
            tr("Modbus Control did not close normally. Restore the recording of %1 (%2)?")
                .arg(when, durationText(seconds)));
        if (choice == RecoveryChoice::Dismiss)
            return;

        if (choice == RecoveryChoice::Restore) {
            showSession(project, std::move(recording), cursors, QString());
            // Taken over after showSession(), which discards this copy's own recovery file. If
            // another copy was faster the recording is restored all the same, from memory.
            m_recoveryStale = !m_recovery->adopt(newest.path);
            m_unsavedFrom = m_recorder.timeAt(0);
            m_unsavedTo = *lastRowTime();
            updateTitle();
            m_window->showStatusMessage(tr("Recording restored (offline)"));
            return; // recordings of other copies are offered at the next start
        }
        m_recovery->removeAbandoned(newest.path);
    }
}

bool AppController::openProject(const QString &path)
{
    if (!loadFrom(path))
        return false;
    rememberRecentFile(path);
    return true;
}

void AppController::exportImage()
{
    TrendPlot *trend = m_window->trendPlot();
    ExportImageDialog dialog(trend->plot(), trend->cursors(), m_window->cursorPanel()->readoutText(),
                             m_window->analysisPanel()->readoutText(), m_window);
    runDialog(dialog);
}

void AppController::exportLabReport()
{
    AnalysisPanel *analysis = m_window->analysisPanel();
    TrendPlot *trend = m_window->trendPlot();
    PlotCursors *cursors = trend->cursors();

    QList<LabReportSection::Kind> available = analysis->availableReportKinds();
    available << LabReportSection::Kind::WriteLog;
    LabReportDialog dialog(readLabReportOptions(), available, true, m_window);
    runDialog(dialog);
    if (dialog.result() != QDialog::Accepted)
        return;
    const LabReportOptions options = dialog.options();
    writeLabReportOptions(options);

    const QString projectName = m_projectPath.isEmpty() ? tr("Untitled")
                                                        : QFileInfo(m_projectPath).completeBaseName();
    QSettings settings;
    QString dir = settings.value(QStringLiteral("export/labReportDir")).toString();
    if (dir.isEmpty() || !QFileInfo(dir).isDir())
        dir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    QString path = saveFileName(tr("Lab report"),
                                QDir(dir).filePath(tr("%1 lab report.pdf").arg(projectName)),
                                tr("PDF files (*.pdf)") + QStringLiteral(";;") + tr("All files (*)"));
    if (path.isEmpty())
        return;
    if (QFileInfo(path).suffix().isEmpty())
        path += QStringLiteral(".pdf");
    settings.setValue(QStringLiteral("export/labReportDir"), QFileInfo(path).absolutePath());

    const ConnectionSettings connection = m_window->connectionBar()->settings();
    LabReportContent content;
    content.projectName = projectName;
    content.created = QDateTime::currentDateTime();
    content.server = QStringLiteral("%1:%2, %3")
                         .arg(connection.host)
                         .arg(connection.port)
                         .arg(tr("unit %1").arg(connection.unitId));
    content.appVersion = QCoreApplication::applicationVersion();
    content.analysisArea = analysis->areaName();

    // The graph is rendered like the image export (with the readout below it) through a PNG file.
    if (options.includeGraph) {
        QTemporaryDir tmp;
        if (tmp.isValid()) {
            ExportOptions image;
            image.sizePx = QSize(1200, 675);
            image.cursorReadout = m_window->cursorPanel()->readoutText();
            image.analysisReadout = analysis->readoutText();
            image.position = ExportOptions::ReadoutPosition::Below;
            const QString png = tmp.filePath(QStringLiteral("graph.png"));
            if (ExportImageDialog::render(trend->plot(), cursors, png, image))
                content.graph.load(png, "PNG");
        }
        if (content.graph.isNull())
            content.graphNote = tr("The graph could not be rendered.");
    }

    content.sections = analysis->reportSections();

    // Write log entries between C1 and C2 (all of them when a cursor is missing).
    QList<WriteLogEntry> entries;
    if (WriteLogPanel *panel = m_window->writeLogPanel())
        entries = panel->entries();
    if (cursors->hasC1() && cursors->hasC2()) {
        const QDateTime start = m_recorder.startTime();
        const QDateTime from = start.addMSecs(qRound64(qMin(cursors->c1(), cursors->c2()) * 1000.0));
        const QDateTime to = start.addMSecs(qRound64(qMax(cursors->c1(), cursors->c2()) * 1000.0));
        QList<WriteLogEntry> kept;
        for (const WriteLogEntry &e : std::as_const(entries))
            if (e.time >= from && e.time <= to)
                kept << e;
        entries = kept;
    }
    LabReportSection log;
    log.kind = LabReportSection::Kind::WriteLog;
    log.title = tr("Write log");
    if (entries.isEmpty()) {
        log.html = QStringLiteral("<p>%1</p>").arg(tr("No writes.").toHtmlEscaped());
    } else {
        log.html = QStringLiteral("<table><tr><th>%1</th><th>%2</th><th>%3</th><th>%4</th></tr>")
                       .arg(tr("Time").toHtmlEscaped(), tr("Tag").toHtmlEscaped(),
                            tr("Value").toHtmlEscaped(), tr("Result").toHtmlEscaped());
        for (const WriteLogEntry &e : std::as_const(entries)) {
            log.html += QStringLiteral("<tr><td>%1</td><td>%2</td><td>%3</td><td>%4</td></tr>")
                            .arg(e.time.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")).toHtmlEscaped(),
                                 e.tagName.toHtmlEscaped(), e.newValue.toHtmlEscaped(),
                                 e.result.toHtmlEscaped());
        }
        log.html += QStringLiteral("</table>");
    }
    content.sections << log;

    QString error;
    if (!writeLabReportPdf(path, options, content, &error)) {
        warn(tr("Lab report"), error.isEmpty() ? tr("Could not write %1").arg(path) : error);
        return;
    }
    m_window->showStatusMessage(tr("Lab report saved: %1").arg(path));
}

void AppController::exportCsv()
{
    PlotCursors *cursors = m_window->trendPlot()->cursors();
    std::optional<std::pair<double, double>> range;
    if (cursors->hasC1() && cursors->hasC2())
        range = std::make_pair(qMin(cursors->c1(), cursors->c2()), qMax(cursors->c1(), cursors->c2()));
    ExportCsvDialog dialog(m_recorder, m_window->tagModel()->tags(), range, m_window);
    runDialog(dialog);
}

void AppController::exportAnalysisResults()
{
    const QList<StepResult> results = m_window->analysisPanel()->results();
    if (results.isEmpty() || !results.first().valid
        || m_window->analysisPanel()->settings().processType == ProcessType::Integrating)
        return;

    QSettings settings;
    QString dir = settings.value(QStringLiteral("export/csvDir")).toString();
    if (dir.isEmpty() || !QFileInfo(dir).isDir())
        dir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    const QString path = saveFileName(tr("Export analysis results"),
        QDir(dir).filePath(QStringLiteral("analysis.csv")),
        tr("CSV files (*.csv)") + QStringLiteral(";;") + tr("All files (*)"));
    if (path.isEmpty())
        return;
    settings.setValue(QStringLiteral("export/csvDir"), QFileInfo(path).absolutePath());

    QHash<TagId, QString> headers;
    for (const Tag &t : m_window->tagModel()->tags())
        headers.insert(t.id, t.unit.isEmpty() ? t.name : QStringLiteral("%1 [%2]").arg(t.name, t.unit));

    QString error;
    bool ok = false;
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        error = file.errorString();
    } else if (!exportAnalysisCsv(file, results, headers, u',', &error)) {
        file.cancelWriting();
    } else if (!file.commit()) {
        error = file.errorString();
    } else {
        ok = true;
    }
    if (ok) {
        m_window->showStatusMessage(tr("Analysis results exported to %1").arg(path));
        return;
    }
    if (error.isEmpty())
        error = tr("Unknown error");
    warn(tr("Export analysis results"),
                         tr("Could not write \"%1\":\n%2").arg(path, error));
}

void AppController::addTagDialog(const Tag *initial, QWidget *parent)
{
    if (m_window->tagModel()->isLocked()) {
        m_window->showStatusMessage(lockedMessage());
        return;
    }
    TagTableModel *model = m_window->tagModel();
    AddTagDialog dialog(model->tags(), model->addressBase(), m_encoding->deviceOrder(),
                        parent ? parent : m_window);
    if (initial)
        dialog.setInitial(*initial);
    dialog.setReadFunction([this](Area area, quint16 address, int count, AddTagDialog::ReadDone done) {
        const quint64 id = m_nextAddTagRequest++;
        m_addTagReads.insert(id, std::move(done));
        QMetaObject::invokeMethod(
            m_worker, [w = m_worker, id, area, address, count] { w->readRegisters(id, area, address, count); },
            Qt::QueuedConnection);
    });
    dialog.setConnected(m_state == ConnectionState::Connected);
    // The worker answers every read exactly once (NotConnected when not connected, and queued
    // reads fail on disconnect), so a pending callback is never left behind.
    const QMetaObject::Connection link = connect(
        m_worker, &PollWorker::stateChanged, &dialog,
        [&dialog](ConnectionState state, const QString &) {
            dialog.setConnected(state == ConnectionState::Connected);
        });
    runDialog(dialog);
    disconnect(link);
    if (dialog.result() != QDialog::Accepted)
        return;
    // The tags can change while the dialog is open (e.g. an encoding prompt moved one).
    const Tag added = dialog.tag();
    const int base = model->addressBase();
    const auto range = [base](const Tag &t) {
        const QString prefix = areaPrefix(t.area);
        return registerCount(t.type) == 2
                   ? QStringLiteral("%1 %2-%3").arg(prefix).arg(t.address + base).arg(t.address + 1 + base)
                   : QStringLiteral("%1 %2").arg(prefix).arg(t.address + base);
    };
    const int first = added.address;
    const int last = first + registerCount(added.type) - 1;
    for (const Tag &t : model->tags()) {
        const int tFirst = t.address;
        const int tLast = tFirst + registerCount(t.type) - 1;
        if (t.area == added.area && first <= tLast && tFirst <= last) {
            warn(tr("Tag not added"),
                 tr("'%1' would overlap '%2' (%3), changed while the dialog was open.")
                     .arg(added.name.isEmpty() ? range(added) : added.name, t.name, range(t)));
            return;
        }
    }
    if (added.isWritable()) {
        // The same question as ticking Writable in the table; an input tag at the same number
        // counts as "was an input register".
        TagTableModel::WritableAsk ask;
        ask.tagName = added.name.isEmpty() ? range(added) : added.name;
        ask.registerText = model->registerText(added);
        for (const Tag &t : model->tags()) {
            const int tFirst = t.address;
            const int tLast = tFirst + registerCount(t.type) - 1;
            if (added.area == Area::HoldingRegister && t.area == Area::InputRegister && first <= tLast
                && tFirst <= last) {
                Tag asInput = added;
                asInput.area = Area::InputRegister;
                ask.wasInput = true;
                ask.inputRegisterText = model->registerText(asInput).section(QStringLiteral(" · "), 0, 0);
                break;
            }
        }
        if (!confirmWritable(ask))
            return;
    }
    const int row = model->addTag(added);
    if (dialog.detectionConfirmed() && row >= 0 && row < model->tags().size())
        m_encoding->confirmDetected(model->tags().at(row).id);
    m_window->tagTable()->showRow(row);
}

void AppController::onAddTagReadFinished(quint64 requestId, const ModbusResult &result,
                                         const QList<quint16> &values)
{
    if (requestId < kAddTagRequestBase)
        return;
    const auto it = m_addTagReads.find(requestId);
    if (it == m_addTagReads.end())
        return;
    AddTagDialog::ReadDone done = std::move(it.value());
    m_addTagReads.erase(it);
    if (done)
        done(result, values);
}

void AppController::openDocumentation(bool userGuide)
{
    const docs::Page page = userGuide ? docs::Page::UserGuide : docs::Page::QuickStart;
    // v1.3.4: the help follows the interface language (Options > Language).
    const docs::Language language
        = currentLanguage() == QLatin1String("fr") ? docs::Language::French : docs::Language::English;
    const QUrl url = docs::siteUrl(page, language);
    if (m_prompts.openUrl(url))
        return;
    const QString local = docs::localPath(QCoreApplication::applicationDirPath(), page, language);
    if (QFileInfo::exists(local) && m_prompts.openUrl(QUrl::fromLocalFile(local)))
        return;
    warn(tr("Open documentation"),
         tr("Could not open %1.").arg(url.toString()));
}

} // namespace mb
