#pragma once

#include "StepAnalysis.h"
#include "StepWatch.h"
#include "Tag.h"

#include <QWidget>

#include <functional>
#include <optional>

class QDoubleSpinBox;
class QLabel;
class QPushButton;
class QTimer;
class TstStepAssistant;

namespace mb {

class Recorder;

/// Guided step test (v1.4.3): the strip shown under "Step test..." in the Analysis panel's
/// "2. Cursors" group (open-loop area). It tells the student where the test is and proposes the next
/// action; the student decides. It never writes without the normal write confirmation, never
/// chooses C2 by itself and never comments on the model.
///
/// Stages and what each shows ("stageLabel" = headline, "detailLabel" = facts, buttons):
/// 1. Prepare: the steadiness of the PV (checkSteady(), refreshed every second): "The PV is steady
///    at 50.2 %." / "The PV is still moving (0.8 % in 30 s). Wait, or start anyway." With a writable
///    CO: "newValueSpin" "New output" (prefilled with the current CO), "changeLabel"
///    "Change: +5 %", "writeButton" "Write the step..." (disabled while equal to the current value
///    or without a CO reading). A CO that is not writable: "Change the output on the controller
///    now." and no field; the test goes on when findOutputStep() sees the change.
/// 2. Writing: after writeButton the writer is called. 0 (refused or cancelled) -> back to
///    Prepare. A refused write -> Prepare with "The step was not written: <reason>". A lost reply proves
///    nothing: the test keeps watching the readings and says so. Only a change towards the new output,
///    after the confirmation, is the step. A successful write whose
///    change does not show in the CO readings within 10 s -> Prepare with "The output did not
///    change. Is the loop in manual?".
/// 3. Watching: the step was seen: cursorRequested(1, OutputStep::lastBefore); then watchStep()
///    every second: "Waiting for the PV to move... 12 s", "The PV is responding... 40 s", and for
///    NoResponse "The PV has not moved for 60 s. Check the loop and the size of the step." "placeC2Button" "Place C2 here"
///    is available from Responding on (the student may stop early).
/// 4. Ready: phase Settled "The PV looks settled. Check the curve, then place C2." (or, integrating,
///    "The ramp is long enough. Place C2, then put the output back before the tank reaches a
///    limit."); placeC2Button is the default action. It emits cursorRequested(2, t), t =
///    StepProgress::suggestedC2 when ready, else the newest row's time. Back to Watching when the PV moves again.
/// 5. Done: "C1 and C2 are placed. Read K, L and T below." (integrating: "Kv and L").
///    "restoreButton" "Write the previous output back..." (stages 3 to 5, writable CO only; the
///    normal confirmation) and "newTestButton" "New step test" (back to Prepare).
/// "stopButton" "Stop" ends the test in any stage but Done and hides the strip (finished()). The output stays
/// where it is, and the strip says so in message() when a step had been written.
///
/// The test ends by itself, with the reason in message(), when: the connection is lost, the PV, CO
/// or process type changes, a tag of the test is removed or its register settings change, or the
/// recording is cleared or replaced. An output that changes again (StepPhase::OutputChanged) does not end it:
/// "The output changed again. Place C2 before that change, or start again.", with the proposed C2
/// before the change. Moving C1 or C2 by hand is always allowed and changes nothing here.
///
/// No QTimer dependency for tests: tick() does one step; a 1 s timer calls it while visible.
class StepAssistant : public QWidget
{
    Q_OBJECT
public:
    enum class Stage : quint8 { Idle, Prepare, Writing, Watching, Ready, Done };
    /// Starts a write with the normal checks and confirmation; returns the request id, 0 when
    /// nothing was sent (WriteController::startWrite).
    using Writer = std::function<quint64(TagId id, double scaledValue)>;

    explicit StepAssistant(QWidget *parent = nullptr);

    void setWriter(Writer writer);
    /// Not owned; may be null. Same recorder as the panel.
    void setRecorder(const Recorder *recorder);
    /// The chosen signals (0 = none) with all project tags. Ends a running test when they change.
    void setSignals(const QList<Tag> &tags, TagId pv, TagId co, ProcessType type);
    void setConnected(bool connected);

    /// Empty when a test can start, else what is missing, e.g. "Choose the PV and the controller
    /// output in step 1." or "Connect first." (tooltip of the Step test button).
    QString missing() const;
    Stage stage() const;

public slots:
    /// Shows the strip in Prepare; does nothing while missing() is not empty or a test runs.
    void start();
    void stop();
    /// Answer of a write started through the writer (WriteController::writeOutcome); ids of
    /// other writes are ignored.
    /// notWritten: a failure that proves the device did not write; else it may have.
    void onWriteOutcome(quint64 requestId, bool ok, const QString &result, bool notWritten = false);
    /// The recording was cleared or replaced.
    void onDataReset();
    void tick();

signals:
    void cursorRequested(int number, double t);
    /// Status bar text.
    void message(const QString &text);
    void stageChanged(mb::StepAssistant::Stage stage);
    void finished();

private:
    friend class ::TstStepAssistant;
    friend class AnalysisPanel; // gives the CO range and follows availability

    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

    void buildUi();
    void enterPrepare(const QString &notice);
    void resetTest();
    void end(const QString &message);
    QString outputStays() const;
    void setStage(Stage stage);
    void availabilityChanged();
    void updateSpin();
    void render();
    void tickPrepare(double now);
    void tickWriting(double now);
    void tickWatching(double now);
    bool watchForStep(double since, double minChange, bool mustHold);
    void stepSeen(const OutputStep &step);
    void onWriteClicked();
    void onPlaceC2Clicked();
    void onRestoreClicked();

    const Tag *tagById(TagId id) const;
    bool coWritable() const;
    /// Time of the newest row, NaN without one.
    double newestTime() const;
    /// Newest reading of the tag within the last few seconds, else NaN.
    double latest(TagId id) const;
    double manualMinChange(double since) const;

    Stage m_stage = Stage::Idle;
    Writer m_writer;
    const Recorder *m_recorder = nullptr;

    QList<Tag> m_tags;
    TagId m_pv = 0;
    TagId m_co = 0;
    ProcessType m_type = ProcessType::SelfRegulating;
    std::optional<double> m_coSpan; ///< CO range of the analysis settings, from the panel
    bool m_connected = false;
    std::function<void()> m_onAvailability;
    std::function<qint64()> m_clockMs; ///< wall clock, replaced by the tests

    /// Changes whenever a test begins or ends: tells a writer call that returns late.
    quint64 m_generation = 0;
    bool m_inWriter = false;
    bool m_updatingSpin = false;
    bool m_typed = false; ///< the student chose a value: never overwrite it

    QString m_notice;
    double m_prepareStart = 0.0;
    double m_since = 0.0;        ///< the output step is looked for after this time
    double m_lastTickTime = 0.0; ///< newest row time at the previous tick of Prepare
    double m_seenTime = 0.0;
    qint64 m_seenMs = 0;
    bool m_stalled = false;
    SteadyCheck m_steady;
    quint64 m_writeId = 0;
    double m_target = 0.0;
    double m_minChange = 0.0;
    double m_ackTime = 0.0; ///< newest row time when the write was acknowledged, else NaN
    bool m_written = false; ///< a step was sent by this test
    bool m_replyLost = false; ///< the step's write failed without proof that nothing was written
    OutputStep m_step;
    StepProgress m_progress;
    bool m_responded = false;
    quint64 m_restoreId = 0;
    bool m_restorePending = false;
    bool m_restored = false;
    bool m_restoreUnsure = false; ///< the write-back failed the same way

    QLabel *m_stageLabel = nullptr;
    QLabel *m_detailLabel = nullptr;
    QWidget *m_entry = nullptr;
    QDoubleSpinBox *m_newValueSpin = nullptr;
    QLabel *m_changeLabel = nullptr;
    QPushButton *m_writeButton = nullptr;
    QPushButton *m_placeC2Button = nullptr;
    QPushButton *m_restoreButton = nullptr;
    QPushButton *m_newTestButton = nullptr;
    QPushButton *m_stopButton = nullptr;
    QTimer *m_timer = nullptr;
};

} // namespace mb
