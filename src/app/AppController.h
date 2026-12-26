#pragma once

#include "PollWorker.h"
#include "ProjectIO.h"
#include "Recorder.h"
#include "SessionIO.h"
#include "TagTableModel.h"
#include "WriteLog.h"

#include <QHash>
#include <QMessageBox>
#include <QObject>
#include <QString>
#include <QUrl>

#include <functional>
#include <optional>

class QDialog;
class QWidget;
class QThread;
class QTimer;

class TstAppController; // test access to the dialog seams
struct DocPicturesAccess; // tools/doc_pictures: shows the application connected, offline

namespace mb {

class EncodingMonitor;
class MainWindow;
class RecoveryStore;
class RegisterExplorer;
class SimulatorLauncher;
class WriteController;

/// Application logic. Owns the PollWorker (on its own QThread), the Recorder, the
/// WriteController and the EncodingMonitor (32-bit encoding detection), and wires them to the MainWindow:
/// - ConnectionBar connect/disconnect -> PollWorker; state -> bar, status label, writes.
/// - samplesReady -> Recorder::append + TagTableModel::updateSamples; a 10 Hz timer calls
///   TrendPlot::refresh and CursorPanel::refresh (only when new rows arrived).
/// - timeBaseReset -> Recorder clear + setStartTime, TrendPlot::resetData.
/// - tag edits -> PollWorker::setTags, TrendPlot/CursorPanel::setTags, modified flag.
/// - cursorsChanged -> CursorPanel::setCursors.
/// - Communication dock: PollWorker::framesReady -> TracePanel::addFrames; it also gets the
///   register numbering and the tag selected in the tag table.
/// - Tools > Explore registers...: a RegisterExplorer, created on first use (not modal, child of
///   the main window); it follows the connection state, the register numbering and the teacher
///   lock. Its scans go to PollWorker::scanRegisters / cancelScan with their own request ids;
///   createTagRequested opens the Add tag dialog prefilled (see Add tag).
/// - File actions: New/Open/Save/Save As with "unsaved changes" prompts; last directory
///   and the last connection settings (used for New) are kept in QSettings.
/// - Start (v1.3.3): an empty Untitled project (no tags, unmodified, default analysis
///   settings (v1.3.5: method Smith, percents 0 / 28.3 / 63.2), compact columns) with the last connection settings; the demo tags are no longer
///   loaded. File > Open example... (after the unsaved-changes prompt) opens m_prompts.openFileName
///   ("Open example", examplesDir(), "Modbus Control projects (*.mbproj)") and loads the chosen
///   file like Open (the project path is that file). examplesDir(): the first existing of
///   <appDir>/../examples (installed) and <appDir>/../../../examples (build tree
///   build/<preset>/bin); else the last project directory.
/// - Cursors (v1.3.3): PlotCursors::cursorsChanged -> CursorPanel::setCursors(all cursors)
///   and the Analysis panel (C1/C2 only, as before); CursorPanel::removeCursorRequested ->
///   PlotCursors::removeCursor. Sessions save and restore C3..C6 (SessionCursors::trendExtra).
///   The image export passes CursorPanel::readoutText() and AnalysisPanel::readoutText()
///   separately (ExportImageDialog's two-readout constructor).
/// - Numbering (v1.3.3): EncodingMonitor::addressBaseChangeRequested(base) ->
///   setAddressBase(base) and the project is marked modified.
/// - v1.4.1: Export > Lab report (PDF)...: LabReportDialog (initial = readLabReportOptions(),
///   available = AnalysisPanel::availableReportKinds() + WriteLog, hasGraph true), then a save
///   dialog through the same seam as the other exports (default name "<project> lab report.pdf" in
///   the last export folder), then writeLabReportPdf() with: the graph rendered like the image
///   export (Trend with overlays and the readout), AnalysisPanel::reportSections(), and a WriteLog
///   section (write log entries whose time lies between C1 and C2, or all of them without both
///   cursors: time, tag, value, result). Remembers the options (writeLabReportOptions). Errors in
///   a message box; success in the status bar "Lab report saved: <path>".
/// - v1.2.6: the Analysis tab is replaced by the Analysis dock (AnalysisPanel): it gets the
///   Recorder, the main TrendPlot (setPlot), the tags, the 10 Hz refresh and the data reset; its
///   settings are saved/loaded with the project (and mark it modified); "Copy cursors from Trend"
///   is gone (one set of cursors); the results export (button and Export menu action, enabled
///   while results().first() is valid) writes exportAnalysisCsv() of results(); the image export
///   uses the Trend plot with CursorPanel::readoutText() followed by AnalysisPanel::readoutText()
///   (when not empty). Sessions: the Trend cursors are saved (analysisC1/C2 written equal to them);
///   on load the Trend cursors are used, or the Analysis cursors when the session has no Trend
///   cursors. The demo project chooses Lag as the PV and Setpoint as the CO.
/// - Quick writes: QuickWritePanel -> WriteController::requestQuickWrite; the Options action
///   "Confirm quick writes" mirrors WriteController::quickConfirm().
/// - Sessions (.mbsession): Save/Open session. Opening disconnects, replaces the recording and
///   the project (no project path; the title shows the session file) and restores the
///   cursors (see above). Connecting while a loaded recording exists asks "Continue this recording" (the
///   worker's time base is restarted, the recording is kept, a NaN gap row is appended and
///   incoming batch times are shifted so time continues from the loaded start time) or
///   "Start a new recording". New rows after loading make the unsaved-changes prompt ask
///   to save the session.
/// - Add tag: the tag table's Add opens AddTagDialog (through m_prompts.exec) with the project's
///   tags, the address base and EncodingMonitor::deviceOrder(); its read function issues
///   PollWorker::readRegisters with request ids from kAddTagRequestBase up (the EncodingMonitor's
///   ids stay below it) and routes PollWorker::readFinished answers with those ids back to the
///   dialog's callbacks; setConnected follows the connection state while it is open. Accepted:
///   the tag is checked again against the model's current tags (they can change while the dialog
///   is open, e.g. from an encoding prompt); if it now overlaps one, a warning ("Tag not added",
///   "'<name or HR 110>' would overlap '<other>' (HR 110-111), changed while the dialog was open.")
///   and nothing is added. Otherwise TagTableModel::addTag(dialog.tag()), then EncodingMonitor::confirmDetected(id) when
///   dialog.detectionConfirmed(), then TagTableWidget::showRow(row).
/// - Help > Quick Start / User Guide: opens docs::siteUrl(page, language of the interface:
///   French when mb::currentLanguage() is "fr", English otherwise) through m_prompts.openUrl; when that returns false, opens the installed copy
///   (QUrl::fromLocalFile(docs::localPath(QCoreApplication::applicationDirPath(), ...))) if the
///   file exists; otherwise warns "Open documentation": "Could not open <url>."
/// - Trend Y-axis ranges (v1.3.1): Project::yLeft/yRight are applied with
///   TrendPlot::setAxisRange on load (Auto for a new project) and saved from axisRange(); the
///   plot's axisRangesChanged() marks the project modified.
/// - Tag-table columns: the project's hiddenColumns are applied on load (compact view for a new
///   project); changing them from the header menu marks the project modified.
/// - Export actions open ExportImageDialog / ExportCsvDialog.
/// - Classroom safety (v1.3.3):
///   - TagTableModel::setConnected(state != Disconnected) on every connection state change;
///     the Options action "Use 1-based register numbers" is disabled while connected or locked.
///   - Teacher lock: Project::locked is applied on load (TagTableModel::setLocked, the lockTags
///     action's check state, MainWindow::setTagsLocked) and saved; a new project is unlocked.
///     Checking lockTags locks at once. Unchecking asks (m_prompts.question, title "Unlock tags")
///     "Unlock the tag configuration? Students can then change registers and make tags
///     writable." with Yes ("Unlock") / Cancel (default); Cancel re-checks the action. Both mark
///     the project modified. While locked the tag table's Add opens nothing (status message "The
///     tag configuration is locked (Options > Lock tag configuration)"), and accepting an
///     EncodingDialog that would change a tag shows that message instead.
///   - TagTableModel::writableCleared -> m_prompts.information (title "Writable turned off"),
///     rich text: headline "'<name>' is no longer writable.", rows "Was:" / "Now:" (the two
///     register texts) and "Tick Writable again to write to the new register."
///   - TagTableModel::setConfirmWritable -> m_prompts.question (title "Make writable"), rich text
///     headline "Make '<name>' writable?", row "Register:" registerText, when wasInput the line
///     "This tag was an input register (<IR text>). The holding register with the same number
///     can be a different value in the device.", and "Values typed in its Value cell are then
///     written to the device."; Yes ("Make writable") / Cancel (default). The Add tag dialog asks
///     the same question before adding a writable tag (wasInput when an input tag overlaps its
///     registers); Cancel adds nothing. The "Writable turned off" box is shown from a zero-delay
///     timer, after the model change has finished.
///   - Write log: WriteController::setServer("<host>:<port> unit <id>") on connect;
///     WriteController::writeLogged -> MainWindow::writeLogPanel()->addEntry and m_writeLog
///     (WriteLogFile, folder WriteLogFile::defaultFolder(); tests set another one) append. The
///     first append failure of the session shows a status message "Write log not saved: <error>"
///     and WriteLogPanel::setFileError(error); later failures only update the panel; a later
///     success clears the error.
/// - Simulation > Load simulation... (v1.3.4), loadSimulationDialog(), in this order:
///   1. SimulationDialog over builtInSimulations() through m_prompts.exec; Cancel stops.
///   2. maybeSave() (unsaved-changes prompt); Cancel stops.
///   3. Checks; a refusal changes nothing. Warning (title "Load simulation") when
///      modbus_loop_sim.exe (m_simulatorProgram) or the entry's files in examplesDir() are
///      missing ("Could not find \"<path>\"."), or the project can't be parsed (the load error).
///      When m_simulator->isRunning(): question (title "Load simulation") "Restart the Loop
///      Simulator with <name>?", Yes ("Restart") / Cancel (default); Cancel stops. Otherwise, when
///      m_simulator->isPortOpen(project port): warning "Something is already listening on
///      127.0.0.1:<port>. Close it, then try again." and stop.
///   4. The project is loaded like Open example (Save acts as Save As, the last project folder
///      is kept; a connection is dropped as for any project load).
///   5. m_simulator->stop() if it was running, then m_simulator->start(m_simulatorProgram,
///      {"--scenario", <absolute scenario path>, "--port", <project port>}, project port);
///      status message "Starting the Loop Simulator...".
///   6. started(): connects with the loaded project's settings, as the Connect button does.
///      failed(reason): warning (title "Load simulation") with the reason; the tags stay loaded
///      and nothing connects.
///   The automatic connection is cancelled when the user presses Connect, or a project or
///   session is opened or created, before started(); started() then does nothing and failed()
///   only shows the reason in the status bar.
/// - Unsaved recordings (v1.4.3): a recording is unsaved when rows with a reading were added since it was
///   started, opened or saved as a session, and it holds at least 30 s (a continued session: any
///   new row). maybeSave() then asks, before anything that would lose it (close, Open session,
///   New and Open project, Load simulation, Start a new recording): title "Unsaved recording", "The recording of the
///   last 12 min is not saved. Save it as a session?" Save / Discard / Cancel. Save saves the
///   session, which contains the project, so the project question is not asked too (the text says so when
///   the project has unsaved changes). New project, Open project and Load simulation
///   always start an empty recording, because the old one belongs to the replaced tags. A CSV export does not count as saved.
/// - Crash recovery (v1.4.3): while the recording is unsaved and has new rows, a snapshot goes to
///   RecoveryStore every 60 s. The first failure of the session shows a status message, later ones
///   nothing. The file is discarded when the recording is saved, discarded, cleared or replaced,
///   and on a normal close. offerRecovery(), called by main() after the window is shown (not with --smoke): for the
///   newest abandoned file asks (title "Recover recording") "Modbus Control did not close
///   normally. Restore the recording of 14:03 (12 min)?" with Yes ("Restore") / No ("Discard").
///   Restore opens it like a session, offline, untitled and unsaved, and adopts the file; files
///   of other copies wait for the next start. Discard deletes it and offers the next one. Closing the
///   box without an answer keeps them all for the next start. A file that can't be read is
///   renamed (RecoveryStore::setAside) with a warning that names it; an empty one is deleted; one
///   that can't be opened now is kept.
/// - Recent files and hosts (v1.4.3, RecentList.h): a project or session that was opened or saved
///   goes to the top of File > Open recent (examples and recovery files do not). Choosing an entry runs the same
///   prompts as Open / Open session; a missing file is removed from the list with a warning. A
///   server goes to the Host list when the connection is made (state Connected).
/// - Guided step test (v1.4.3): StepAssistant (in the Analysis panel) writes through
///   WriteController::startWrite and gets writeOutcome and the connection state.
/// Every dialog goes through private seams (m_prompts, m_continuePrompt) whose defaults show
/// the real dialogs; tests (TstAppController) replace them. QSettings keys are written under
/// the application's organization/application names (tests use their own).
class AppController : public QObject
{
    Q_OBJECT
public:
    explicit AppController(MainWindow *window, QObject *parent = nullptr);
    /// Disconnects and stops the worker thread cleanly.
    ~AppController() override;

    /// Loads a project (used for a file given on the command line). Shows errors in a box.
    bool openProject(const QString &path);
    /// v1.4.3: offers the recording of a copy that did not close normally (see the class comment).
    void offerRecovery();

private:
    friend class ::TstAppController;
    friend struct ::DocPicturesAccess;

    /// Answer of the recovery question; Dismiss = closed without an answer.
    enum class RecoveryChoice { Restore, Discard, Dismiss };

    /// Dialog seams; the constructor installs the real dialogs.
    struct Prompts {
        std::function<QMessageBox::StandardButton(const QString &title, const QString &text,
                                                  QMessageBox::StandardButtons buttons,
                                                  QMessageBox::StandardButton defaultButton)>
            question;
        std::function<void(const QString &title, const QString &text)> warning;
        /// Returns the chosen path or an empty string (cancelled).
        std::function<QString(const QString &caption, const QString &path, const QString &filter)>
            saveFileName;
        std::function<QString(const QString &caption, const QString &dir, const QString &filter)>
            openFileName;
        /// Runs a modal dialog (the export dialogs).
        std::function<void(QDialog &dialog)> exec;
        /// Opens a URL in the default browser / application; false when that failed.
        /// Default: QDesktopServices::openUrl.
        std::function<bool(const QUrl &url)> openUrl;
        /// Rich-text information box with an OK button (Writable turned off).
        std::function<void(const QString &title, const QString &text)> information;
        /// The recovery question (Restore / Discard / closed).
        std::function<RecoveryChoice(const QString &title, const QString &text)> recovery;
    };
    Prompts m_prompts;
    QMessageBox::StandardButton ask(const QString &title, const QString &text,
                                    QMessageBox::StandardButtons buttons = QMessageBox::Yes
                                                                           | QMessageBox::No,
                                    QMessageBox::StandardButton defaultButton = QMessageBox::NoButton);
    void warn(const QString &title, const QString &text);
    QString saveFileName(const QString &caption, const QString &path, const QString &filter);
    QString openFileName(const QString &caption, const QString &dir, const QString &filter);
    void runDialog(QDialog &dialog);
    /// Yes/Cancel question (Cancel is the default) whose Yes button reads `yesLabel`.
    bool askYesCancel(const QString &title, const QString &text, const QString &yesLabel);
    /// Applies the teacher lock to the model, the action and the window without marking modified.
    void applyLocked(bool locked);
    /// Connection state -> model and the 1-based action (disabled while connected or locked).
    void updateRegisterLocks();
    void onLockActionToggled(bool on);
    void onWriteLogged(const WriteLogEntry &entry);
    void wireClassroomSafety();
    /// Feeds the Communication dock: exchanges and the selected tag.
    void wireTrace();
    static QString lockedMessage();

    /// Connects the Explore registers action and the worker's scan signals.
    void wireExplorer();
    /// Creates the register explorer on first use and brings it to the front.
    void showExplorer();

    /// File > Open recent: rebuilds the menu from the stored list (see the class comment).
    void updateRecentMenu();
    /// Opens an entry of Open recent: the prompts of Open / Open session. A missing file gets a
    /// warning and is removed from the list.
    void openRecent(const QString &path);
    /// Puts a saved or opened project or session on top of the recent list and refreshes the menu.
    void rememberRecentFile(const QString &path);

    void wireConnection();
    void wireData();
    void wireTags();
    void wireWrites();
    void wireActions();
    void pushTags();
    void setModified(bool modified);
    void updateTitle();
    /// Asks about what the next action would lose: an unsaved recording (a live one only when
    /// `losesLiveRecording`), else unsaved project changes. False = do not go on.
    bool maybeSave();
    bool save();
    bool saveAs();
    bool saveTo(const QString &path);
    void newProject();
    void openDialog();
    /// File > Open example...: unsaved-changes prompt, then the file dialog in examplesDir().
    void openExampleDialog();
    /// Simulation > Load simulation... (see the class comment).
    void loadSimulationDialog();
    /// Opens `path` as an example: Save acts as Save As, the last project folder is kept.
    bool loadAsExample(const QString &path);
    /// The Connect button's sequence (also the automatic connection after a simulator started).
    void connectWith(const ConnectionSettings &settings);
    /// Replaces the launcher (tests): disconnects and deletes the old one, takes ownership.
    void setSimulatorLauncher(SimulatorLauncher *launcher);
    void onSimulatorStarted();
    void onSimulatorFailed(const QString &reason);
    /// Folder of the example projects (see the class comment).
    static QString examplesDir();
    bool loadFrom(const QString &path);
    void applyProject(const Project &project);
    void setAddressBase(int base); ///< Updates the Options action and the model without marking modified.
    void disconnectForProjectChange();
    Project currentProject() const;
    void exportImage();
    void exportCsv();
    void exportAnalysisResults();
    /// Export > Lab report (PDF)... (see the class comment). Server = the connection bar's
    /// current "host:port, unit N"; the graph is 1200 x 675 px.
    void exportLabReport();
    /// Help > Quick Start / User Guide (see the class comment).
    void openDocumentation(bool userGuide);

    enum class ContinueChoice { Continue, StartNew, Cancel };

    void wireQuickWrites();
    bool saveSessionDialog();
    void openSessionDialog();
    bool loadSessionFile(const QString &path);
    /// Replaces the project, the recording and the cursors with a loaded session's (offline,
    /// saved). `path` is empty for a restored recording.
    void showSession(const Project &project, Recorder &&recording, const SessionCursors &cursors,
                     const QString &path);
    SessionCursors currentCursors() const;
    /// Asks what to do on Connect with a loaded recording; true = go on connecting.
    bool prepareConnect();
    void onTimeBaseReset(const QDateTime &wall);
    void clearSessionState();
    /// If a session's recording is loaded: clears it (default capacity), resets the plots
    /// and the worker's time base. Always clears the session state.
    void discardRecording();
    static constexpr qsizetype kDefaultRecorderRows = 72000; ///< 2 h at 100 ms
    /// First request id used for the Add tag dialog's reads.
    static constexpr quint64 kAddTagRequestBase = quint64(1) << 62;
    /// Opens the Add tag dialog (see the class comment), filled from `initial` when given.
    /// parent: the window it opens over (the main window by default).
    void addTagDialog(const Tag *initial = nullptr, QWidget *parent = nullptr);
    /// The "Make writable" question (TagTableModel::setConfirmWritable and the Add tag dialog).
    bool confirmWritable(const TagTableModel::WritableAsk &request);
    void onAddTagReadFinished(quint64 requestId, const ModbusResult &result, const QList<quint16> &values);
    RegisterExplorer *m_explorer = nullptr; ///< child of the main window; null until first used
    quint64 m_scanRequest = 0;              ///< id of the scan running, 0 = none
    quint64 m_nextScanRequest = 1;
    quint64 m_nextAddTagRequest = kAddTagRequestBase;
    QHash<quint64, std::function<void(const ModbusResult &, const QList<quint16> &)>> m_addTagReads;
    bool recordingDirty() const;
    std::optional<double> lastRowTime() const;
    /// Seconds from the first unsaved row to the last row (0 without unsaved rows).
    double unsavedSeconds() const;
    /// "45 s", "12 min", "1 h 05 min".
    static QString durationText(double seconds);
    /// Empties the recorder (live or loaded) and restarts the worker's time base.
    void clearRecording();
    /// The recorder's content was cleared or replaced: nothing is unsaved, no recovery file.
    void onRecordingReplaced();
    /// Replaces the recovery store (tests: a temporary folder).
    void setRecoveryFolder(const QString &folder);
    void autosaveRecovery();
    static constexpr double kUnsavedSeconds = 30.0; ///< shorter live recordings are not asked about
    static constexpr int kAutosaveIntervalMs = 60000;

    /// Owned by this object; its destructor closes a simulator we opened. Tests replace it.
    SimulatorLauncher *m_simulator = nullptr;
    /// Default: modbus_loop_sim.exe next to this executable. Tests may replace it.
    QString m_simulatorProgram;
    /// A simulator was started and the connection to it is made when it reports started().
    bool m_connectPending = false;
    /// Settings of the connection being made; the server goes to the recent hosts when it is
    /// Connected (once per connection: reconnects do not write the list again).
    ConnectionSettings m_connectingWith;
    bool m_rememberHost = false;

    MainWindow *m_window = nullptr;
    QThread *m_thread = nullptr;
    PollWorker *m_worker = nullptr;
    WriteController *m_writes = nullptr;
    EncodingMonitor *m_encoding = nullptr;
    Recorder m_recorder;
    QTimer *m_refreshTimer = nullptr;
    QString m_projectPath;
    /// v1.3.3: the project was opened with Open example...: Save acts as Save As.
    bool m_projectIsExample = false;
    /// v1.3.3: writableCleared notices waiting for the one deferred box (tag id, register before).
    QList<std::pair<TagId, QString>> m_writableCleared;
    void showWritableCleared();
    bool m_modified = false;
    bool m_newData = false;
    ConnectionState m_state = ConnectionState::Disconnected;

    QString m_sessionPath;           ///< file of the opened/saved session (title when no project path)
    bool m_sessionLoaded = false;    ///< a session was opened (or its recording is still the loaded one)
    /// Time of the first row added since the recording was started, opened or saved.
    std::optional<double> m_unsavedFrom;
    double m_unsavedTo = 0.0;           ///< newest unsaved row with a reading
    bool m_titleRecordingDirty = false; ///< what updateTitle() showed last
    RecoveryStore *m_recovery = nullptr;
    QTimer *m_recoveryTimer = nullptr;
    bool m_recoveryStale = false;       ///< rows were added since the last snapshot
    bool m_recoveryErrorShown = false;  ///< the status message was shown this session
    bool m_dropSamples = false;      ///< the tags were replaced: until the worker has disconnected
    bool m_continuePending = false;  ///< the next timeBaseReset continues the loaded recording
    double m_timeOffset = 0.0;       ///< added to incoming batch times while continuing
    quint64 m_tagsGeneration = 0;    ///< bumped by every pushTags()
    quint64 m_tagsApplied = 0;       ///< last generation the worker has applied
    std::function<ContinueChoice()> m_continuePrompt;

    WriteLogFile m_writeLog;            ///< one CSV per day; tests point it at a temporary folder
    bool m_writeLogErrorShown = false;  ///< the status message was shown this session
    QString m_yesLabel;                 ///< label of the Yes button for the next default question
};

} // namespace mb
