#pragma once

#include "StepAnalysis.h"
#include "StepWatch.h"
#include "Tag.h"

#include <QWidget>

#include <functional>
#include <optional>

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
///    Prepare. A failed write -> Prepare with "The step was not written: <reason>". A successful write whose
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
    void onWriteOutcome(quint64 requestId, bool ok, const QString &result);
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

    // Implementation-defined; the task may change the private section freely.
    Stage m_stage = Stage::Idle;
    Writer m_writer;
    const Recorder *m_recorder = nullptr;
};

} // namespace mb
