#include "StepAssistant.h"

#include "AnalysisCommon.h"
#include "NumberText.h"
#include "Recorder.h"

#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <vector>

namespace mb {

namespace {

constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
constexpr qint64 kStallMs = 5000;    ///< no new row for this long: say so
constexpr double kNoChangeS = 10.0;  ///< an acknowledged write must show in the readings by then
constexpr double kUncheckedS = 15.0; ///< stop saying "checking" after this long
constexpr double kRecentS = 5.0;     ///< how old a reading may be to count as current
constexpr double kManualLagS = 5.0;  ///< how far a hand-made change may lie behind the last look
constexpr double kManualHoldS = 2.0; ///< a hand-turned output must have stopped moving this long
constexpr double kNoiseWindowS = 10.0;

/// A number as the number inputs write it, without an exponent for large values.
QString number(double v, int digits)
{
    const double a = std::abs(v);
    const int integerDigits = a >= 1.0 && std::isfinite(a) ? int(std::floor(std::log10(a))) + 1 : 1;
    return numberText(v, std::max(digits, integerDigits));
}

QString withUnit(const QString &text, const Tag *tag)
{
    return tag ? analysis::withUnit(text, tag->unit) : text;
}

QString seconds(double s)
{
    return QString::number(std::max(0.0, std::floor(s + 1e-6)), 'f', 0);
}

bool sameValue(double a, double b)
{
    // A retyped value that shows the same digits is not a step.
    return std::abs(a - b) <= 1e-5 * std::max(1.0, std::abs(b));
}

bool sameRegisters(const Tag &a, const Tag &b)
{
    return a.area == b.area && a.address == b.address && a.type == b.type
           && a.byteOrder == b.byteOrder && a.gain == b.gain && a.offset == b.offset;
}

/// Range of the values the tag's type can hold, in engineering units.
std::pair<double, double> typeRange(const Tag &tag)
{
    double low = -1e9; // wide enough for float32, and keeps the field narrow
    double high = 1e9;
    switch (tag.type) {
    case ValueType::Int16: low = -32768.0; high = 32767.0; break;
    case ValueType::UInt16: low = 0.0; high = 65535.0; break;
    case ValueType::Int32: low = -2147483648.0; high = 2147483647.0; break;
    case ValueType::UInt32: low = 0.0; high = 4294967295.0; break;
    case ValueType::Float32: return {low, high};
    case ValueType::Bool: return {0.0, 1.0};
    }
    const double a = low * tag.gain + tag.offset;
    const double b = high * tag.gain + tag.offset;
    return {std::min(a, b), std::max(a, b)};
}

} // namespace

StepAssistant::StepAssistant(QWidget *parent) : QWidget(parent)
{
    auto timer = std::make_shared<QElapsedTimer>();
    timer->start();
    m_clockMs = [timer] { return timer->elapsed(); };
    buildUi();
    resetTest();
    render();
}

void StepAssistant::buildUi()
{
    auto *col = new QVBoxLayout(this);
    col->setContentsMargins(0, 0, 0, 0);
    const auto label = [this](const char *name) {
        auto *l = new QLabel(this);
        l->setObjectName(QLatin1String(name));
        l->setWordWrap(true);
        l->setTextFormat(Qt::PlainText);
        return l;
    };
    m_stageLabel = label("stageLabel");
    QFont bold = m_stageLabel->font();
    bold.setBold(true);
    m_stageLabel->setFont(bold);
    m_detailLabel = label("detailLabel");
    col->addWidget(m_stageLabel);
    col->addWidget(m_detailLabel);

    m_entry = new QWidget(this);
    auto *entry = new QVBoxLayout(m_entry);
    entry->setContentsMargins(0, 0, 0, 0);
    auto *valueLabel = new QLabel(tr("New output"), m_entry);
    m_newValueSpin = analysis::makePrecisionSpin("newValueSpin", -1e9, 1e9, 0.0, m_entry);
    m_newValueSpin->setKeyboardTracking(true); // the change label follows the typing
    m_newValueSpin->setMinimumWidth(80);
    m_newValueSpin->setAccessibleName(tr("New output"));
    m_newValueSpin->installEventFilter(this);
    valueLabel->setBuddy(m_newValueSpin);
    m_changeLabel = new QLabel(m_entry);
    m_changeLabel->setObjectName(QStringLiteral("changeLabel"));
    m_changeLabel->setWordWrap(true);
    entry->addWidget(valueLabel);
    entry->addWidget(m_newValueSpin);
    entry->addWidget(m_changeLabel);
    col->addWidget(m_entry);

    const auto button = [this, col](const char *name, const QString &text) {
        auto *b = new QPushButton(text, this);
        b->setObjectName(QLatin1String(name));
        b->setAccessibleName(text);
        b->setAutoDefault(false);
        col->addWidget(b);
        return b;
    };
    m_writeButton = button("writeButton", tr("Write the step..."));
    m_placeC2Button = button("placeC2Button", tr("Place C2 here"));
    m_restoreButton = button("restoreButton", tr("Write the previous output back..."));
    m_newTestButton = button("newTestButton", tr("New step test"));
    m_stopButton = button("stopButton", tr("Stop"));

    connect(m_newValueSpin, &QDoubleSpinBox::valueChanged, this, [this] {
        if (m_updatingSpin)
            return;
        m_typed = true;
        render();
    });
    if (auto *edit = m_newValueSpin->findChild<QLineEdit *>())
        connect(edit, &QLineEdit::textEdited, this, [this] { m_typed = true; });
    connect(m_writeButton, &QPushButton::clicked, this, [this] { onWriteClicked(); });
    connect(m_placeC2Button, &QPushButton::clicked, this, [this] { onPlaceC2Clicked(); });
    connect(m_restoreButton, &QPushButton::clicked, this, [this] { onRestoreClicked(); });
    connect(m_newTestButton, &QPushButton::clicked, this, [this] {
        if (m_stage == Stage::Done)
            start();
    });
    connect(m_stopButton, &QPushButton::clicked, this, &StepAssistant::stop);

    m_timer = new QTimer(this);
    m_timer->setInterval(1000);
    connect(m_timer, &QTimer::timeout, this, &StepAssistant::tick);
}

void StepAssistant::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    m_timer->start();
}

void StepAssistant::hideEvent(QHideEvent *event)
{
    m_timer->stop();
    QWidget::hideEvent(event);
}

bool StepAssistant::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_newValueSpin && event->type() == QEvent::KeyPress) {
        auto *key = static_cast<QKeyEvent *>(event);
        if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) {
            // A held key must not run on into the confirmation.
            if (!key->isAutoRepeat()) {
                m_newValueSpin->interpretText();
                onWriteClicked(); // may delete this: nothing is touched afterwards
            }
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

// ---------------------------------------------------------------------------------------------
// Public API

void StepAssistant::setWriter(Writer writer)
{
    m_writer = std::move(writer);
}

void StepAssistant::setRecorder(const Recorder *recorder)
{
    if (recorder == m_recorder)
        return;
    const bool replaced = m_recorder != nullptr;
    m_recorder = recorder;
    if (replaced)
        onDataReset();
    availabilityChanged();
}

void StepAssistant::setSignals(const QList<Tag> &tags, TagId pv, TagId co, ProcessType type)
{
    QString why;
    if (m_stage != Stage::Idle) {
        const auto find = [&tags](TagId id) -> const Tag * {
            for (const Tag &t : tags) {
                if (t.id == id)
                    return &t;
            }
            return nullptr;
        };
        const Tag *oldPv = tagById(m_pv);
        const Tag *oldCo = tagById(m_co);
        const Tag *newPv = find(m_pv);
        const Tag *newCo = find(m_co);
        if (!newPv || !newCo)
            why = tr("The step test ended: a tag of the test was removed.");
        else if (pv != m_pv || co != m_co)
            why = tr("The step test ended: the PV or the controller output was changed.");
        else if (type != m_type)
            why = tr("The step test ended: the process type was changed.");
        else if (!oldPv || !oldCo || !sameRegisters(*oldPv, *newPv)
                 || !sameRegisters(*oldCo, *newCo))
            why = tr("The step test ended: the settings of a tag were changed.");
    }
    if (!why.isEmpty())
        why += outputStays(); // before the tags are replaced: it names the CO's unit
    m_tags = tags;
    m_pv = pv;
    m_co = co;
    m_type = type;
    const QPointer<StepAssistant> self(this);
    if (!why.isEmpty())
        end(why);
    else
        render();
    if (self)
        availabilityChanged();
}

void StepAssistant::setConnected(bool connected)
{
    if (connected == m_connected)
        return;
    m_connected = connected;
    const QPointer<StepAssistant> self(this);
    if (!connected && m_stage != Stage::Idle)
        end(tr("The step test ended: the connection was lost.") + outputStays());
    if (self)
        availabilityChanged();
}

QString StepAssistant::missing() const
{
    const Tag *pv = tagById(m_pv);
    const Tag *co = tagById(m_co);
    if (!pv || !co || m_pv == m_co || pv->isBit() || co->isBit())
        return tr("Choose the PV and the controller output in step 1.");
    if (!m_connected)
        return tr("Connect first.");
    if (!m_recorder)
        return tr("There is no recording yet.");
    return {};
}

StepAssistant::Stage StepAssistant::stage() const
{
    return m_stage;
}

void StepAssistant::start()
{
    if (!missing().isEmpty() || (m_stage != Stage::Idle && m_stage != Stage::Done))
        return;
    enterPrepare(QString());
}

void StepAssistant::stop()
{
    if (m_stage == Stage::Idle)
        return;
    const QString stays = outputStays();
    end(stays.isEmpty() ? QString() : tr("The step test is stopped.") + stays);
}

void StepAssistant::onWriteOutcome(quint64 requestId, bool ok, const QString &result,
                                   bool notWritten)
{
    if (requestId == 0)
        return;
    if (requestId == m_writeId) {
        m_writeId = 0;
        if (m_stage != Stage::Writing)
            return; // the readings already showed the step
        if (ok) {
            m_ackTime = newestTime();
            return;
        }
        // The readings win over the reply: a device may apply a write and fail to say so.
        if (watchForStep(m_since, m_minChange, false))
            return;
        if (!notWritten) { // the next readings decide
            m_replyLost = true;
            m_ackTime = newestTime();
            render();
            return;
        }
        m_written = false;
        enterPrepare(tr("The step was not written: %1").arg(result));
    } else if (requestId == m_restoreId) {
        m_restoreId = 0;
        m_restorePending = false;
        m_restoreUnsure = !ok && !notWritten;
        if (ok)
            m_restored = true;
        else if (notWritten)
            m_notice = tr("The output was not written back: %1").arg(result);
        else
            m_notice = tr("No reply to the write (%1). Check the output on the controller.").arg(result);
        render();
    }
}

void StepAssistant::onDataReset()
{
    if (m_stage != Stage::Idle)
        end(tr("The step test ended: the recording was cleared.") + outputStays());
}

void StepAssistant::tick()
{
    // While the confirmation is open the stage must not change under the writer call.
    if (m_stage == Stage::Idle || m_inWriter || !m_recorder)
        return;
    const double now = newestTime();
    const qint64 ms = m_clockMs();
    if (std::isfinite(now) && now != m_seenTime) {
        m_seenTime = now;
        m_seenMs = ms;
    }
    m_stalled = m_connected && ms - m_seenMs >= kStallMs;
    const QPointer<StepAssistant> self(this);
    switch (m_stage) {
    case Stage::Prepare: tickPrepare(now); break;
    case Stage::Writing: tickWriting(now); break;
    case Stage::Watching:
    case Stage::Ready: tickWatching(now); break;
    case Stage::Idle:
    case Stage::Done: break;
    }
    if (self)
        render();
}

// ---------------------------------------------------------------------------------------------
// Stages

void StepAssistant::resetTest()
{
    ++m_generation;
    m_notice.clear();
    m_typed = false;
    m_prepareStart = m_since = newestTime();
    m_lastTickTime = m_seenTime = kNan;
    m_seenMs = m_clockMs();
    m_stalled = false;
    m_steady = {};
    m_writeId = m_restoreId = 0;
    m_target = m_minChange = 0.0;
    m_ackTime = kNan;
    m_written = m_responded = m_restorePending = m_restored = false;
    m_replyLost = m_restoreUnsure = false;
    m_step = {};
    m_progress = {};
}

void StepAssistant::enterPrepare(const QString &notice)
{
    resetTest();
    m_notice = notice;
    show();
    const QPointer<StepAssistant> self(this);
    setStage(Stage::Prepare);
    if (self)
        tick();
}

void StepAssistant::end(const QString &text)
{
    if (m_stage == Stage::Idle)
        return;
    resetTest();
    hide();
    const QPointer<StepAssistant> self(this);
    setStage(Stage::Idle);
    if (self && !text.isEmpty())
        emit message(text);
    if (self)
        emit finished();
}

QString StepAssistant::outputStays() const
{
    // Only for an output this test wrote and has not written back.
    if (!m_written || m_restored)
        return {};
    if (m_restorePending || m_restoreUnsure)
        return QLatin1Char(' ')
               + tr("The output may not be back at %1: check it on the controller.")
                     .arg(withUnit(number(m_step.before, 6), tagById(m_co)));
    if (m_stage == Stage::Writing && (m_writeId != 0 || m_replyLost))
        return QLatin1Char(' ')
               + tr("The output may be at %1: check it on the controller.")
                     .arg(withUnit(number(m_target, 6), tagById(m_co)));
    return QLatin1Char(' ')
           + tr("The output stays at %1.").arg(withUnit(number(m_target, 6), tagById(m_co)));
}

void StepAssistant::setStage(Stage stage)
{
    const bool changed = stage != m_stage;
    m_stage = stage;
    render();
    if (!changed)
        return;
    availabilityChanged();
    emit stageChanged(stage);
}

void StepAssistant::availabilityChanged()
{
    if (m_onAvailability)
        m_onAvailability();
}

void StepAssistant::tickPrepare(double now)
{
    if (!std::isfinite(now))
        return;
    if (!std::isfinite(m_prepareStart))
        m_prepareStart = now;
    m_steady = checkSteady(*m_recorder, m_pv, m_co, now);
    if (coWritable())
        return;
    if (!std::isfinite(m_since))
        m_since = now;
    // Keep up with the recording so that an old drift of the output is not taken for a step, but
    // stay far enough behind that a change made since the last look is still after m_since.
    else if (std::isfinite(m_lastTickTime))
        m_since = std::max(m_since, m_lastTickTime - kManualLagS);
    const double previous = m_lastTickTime;
    m_lastTickTime = now;
    const double minChange = manualMinChange(m_since);
    if (!watchForStep(m_since, minChange, true)
        && findOutputStep(*m_recorder, m_co, m_since, minChange))
        m_lastTickTime = previous; // still being turned: do not move past its start
}

void StepAssistant::tickWriting(double now)
{
    if (watchForStep(m_since, m_minChange, false))
        return;
    // Without readings of the output nothing can be said about it.
    if (!m_stalled && std::isfinite(m_ackTime) && now - m_ackTime >= kNoChangeS
        && std::isfinite(latest(m_co))) {
        const bool lost = m_replyLost;
        m_written = false;
        enterPrepare(lost ? tr("No reply to the write, and the output did not change.")
                          : tr("The output did not change. Is the loop in manual?"));
    }
}

bool StepAssistant::watchForStep(double since, double minChange, bool mustHold)
{
    if (!m_recorder || !(minChange > 0.0) || !std::isfinite(since))
        return false;
    std::optional<OutputStep> step = findOutputStep(*m_recorder, m_co, since, minChange);
    if (m_stage == Stage::Writing) {
        // A change away from the new output is not the step that was written.
        while (step && (step->after - step->before) * (m_target - step->before) <= 0.0) {
            if (!(step->time > since))
                return false;
            since = step->time;
            step = findOutputStep(*m_recorder, m_co, since, minChange);
        }
    }
    if (!step)
        return false;
    if (mustHold) {
        const double now = newestTime();
        const double earlier = m_recorder->sampleAt(m_co, now - kManualHoldS);
        const double moved = std::abs(latest(m_co) - earlier);
        if (now - step->time < kManualHoldS || moved > minChange / 2.0)
            return false;
    }
    stepSeen(*step);
    return true;
}

void StepAssistant::stepSeen(const OutputStep &step)
{
    m_step = step;
    m_notice.clear();
    m_progress = {};
    m_progress.elapsed = newestTime() - step.time;
    m_responded = false;
    const QPointer<StepAssistant> self(this);
    const quint64 generation = m_generation;
    setStage(Stage::Watching);
    if (!self || generation != m_generation)
        return;
    emit cursorRequested(1, step.lastBefore);
    if (self && generation == m_generation)
        tickWatching(newestTime());
}

void StepAssistant::tickWatching(double now)
{
    // Once the output is on its way back the response is no longer that of the step.
    if (m_restorePending || m_restored || !std::isfinite(now))
        return;
    m_progress = watchStep(*m_recorder, m_pv, m_co, m_step, m_type, now);
    switch (m_progress.phase) {
    case StepPhase::Waiting:
    case StepPhase::NoResponse: setStage(Stage::Watching); break;
    case StepPhase::Responding:
        m_responded = true;
        setStage(Stage::Watching);
        break;
    case StepPhase::Settled:
    case StepPhase::RampLongEnough:
        m_responded = true;
        setStage(Stage::Ready);
        break;
    case StepPhase::OutputChanged: render(); break;
    }
}

// ---------------------------------------------------------------------------------------------
// Buttons

void StepAssistant::onWriteClicked()
{
    if (m_stage != Stage::Prepare || m_inWriter || !m_writer || !m_writeButton->isEnabledTo(this))
        return;
    const double current = latest(m_co);
    const double target = m_newValueSpin->value();
    if (!std::isfinite(current) || sameValue(target, current))
        return;
    m_notice.clear();
    m_since = newestTime();
    m_target = target;
    m_minChange = std::abs(target - current) / 2.0;
    m_ackTime = kNan;

    // The writer runs modal dialogs: anything can happen here before it returns.
    const QPointer<StepAssistant> self(this);
    const quint64 generation = m_generation;
    m_inWriter = true;
    setStage(Stage::Writing);
    if (!self)
        return;
    const Writer writer = m_writer;
    const TagId co = m_co;
    const quint64 id = generation == m_generation ? writer(co, target) : 0;
    if (!self)
        return;
    m_inWriter = false;
    if (generation != m_generation)
        return;
    if (id == 0) {
        setStage(Stage::Prepare);
    } else {
        m_writeId = id;
        m_written = true;
        // The output may have moved while the confirmation was open: that is not the step.
        m_since = newestTime();
        if (const double asked = latest(m_co); std::isfinite(asked))
            m_minChange = std::abs(target - asked) / 2.0;
    }
    if (self)
        tick();
}

void StepAssistant::onPlaceC2Clicked()
{
    if ((m_stage != Stage::Watching && m_stage != Stage::Ready) || !m_recorder)
        return;
    if (!m_placeC2Button->isEnabledTo(this))
        return;
    const double now = newestTime();
    if (!std::isfinite(now))
        return;
    // The suggestion also stops short of any later change of the output, the restore included.
    const StepProgress p = watchStep(*m_recorder, m_pv, m_co, m_step, m_type, now);
    const double t = std::isfinite(p.suggestedC2) ? p.suggestedC2 : now;
    const QPointer<StepAssistant> self(this);
    const quint64 generation = m_generation;
    m_notice.clear();
    setStage(Stage::Done);
    if (self && generation == m_generation)
        emit cursorRequested(2, t);
}

void StepAssistant::onRestoreClicked()
{
    if (m_inWriter || !m_writer || m_restorePending || m_restored || !coWritable()
        || (m_stage != Stage::Watching && m_stage != Stage::Ready && m_stage != Stage::Done))
        return;
    const QPointer<StepAssistant> self(this);
    const quint64 generation = m_generation;
    const Writer writer = m_writer;
    const TagId co = m_co;
    const double value = m_step.before;
    m_inWriter = true;
    const quint64 id = writer(co, value);
    if (!self)
        return;
    m_inWriter = false;
    if (generation != m_generation)
        return;
    if (id != 0) {
        m_notice.clear();
        m_restoreId = id;
        m_restorePending = true;
    }
    render();
}

// ---------------------------------------------------------------------------------------------
// Data

const Tag *StepAssistant::tagById(TagId id) const
{
    for (const Tag &t : m_tags) {
        if (t.id == id && id != 0)
            return &t;
    }
    return nullptr;
}

bool StepAssistant::coWritable() const
{
    const Tag *co = tagById(m_co);
    return co && co->isWritable();
}

double StepAssistant::newestTime() const
{
    return m_recorder && m_recorder->size() > 0 ? m_recorder->timeAt(m_recorder->size() - 1) : kNan;
}

double StepAssistant::latest(TagId id) const
{
    const double now = newestTime();
    if (!std::isfinite(now))
        return kNan;
    for (qsizetype row = m_recorder->size() - 1;
         row >= 0 && m_recorder->timeAt(row) >= now - kRecentS; --row) {
        const double v = m_recorder->valueAt(row, id);
        if (!std::isnan(v))
            return v;
    }
    return kNan;
}

/// Smallest change of a hand-set output that counts as the step.
double StepAssistant::manualMinChange(double since) const
{
    // Noise from the differences between neighbouring samples: their median ignores a step or two.
    std::vector<double> differences;
    double previous = kNan;
    const auto [first, last] = m_recorder->rowRange(since - kNoiseWindowS, since);
    for (qsizetype row = first; row < last; ++row) {
        const double v = m_recorder->valueAt(row, m_co);
        if (std::isnan(v))
            continue;
        if (!std::isnan(previous))
            differences.push_back(std::abs(v - previous));
        previous = v;
    }
    double noise = 0.0;
    if (!differences.empty()) {
        const auto middle = differences.begin() + std::ptrdiff_t(differences.size() / 2);
        std::nth_element(differences.begin(), middle, differences.end());
        noise = *middle;
    }
    const double value = std::isfinite(previous) ? previous : 0.0;
    const double share = 0.01 * std::abs(m_coSpan ? *m_coSpan : value);
    return std::max({share, 5.0 * noise, 1e-6});
}

// ---------------------------------------------------------------------------------------------
// Texts

void StepAssistant::updateSpin()
{
    const Tag *co = tagById(m_co);
    if (!co)
        return;
    const auto [typeLow, typeHigh] = typeRange(*co);
    const double low = co->writeMin.value_or(typeLow);
    const double high = co->writeMax.value_or(typeHigh);
    const QString suffix = co->unit.isEmpty() ? QString() : QLatin1Char(' ') + co->unit;
    m_updatingSpin = true;
    if (m_newValueSpin->suffix() != suffix)
        m_newValueSpin->setSuffix(suffix);
    if (m_newValueSpin->minimum() != low || m_newValueSpin->maximum() != high)
        m_newValueSpin->setRange(low, high);
    const double current = latest(m_co);
    if (!m_typed && std::isfinite(current) && m_newValueSpin->value() != current)
        m_newValueSpin->setValue(current);
    m_updatingSpin = false;
}

void StepAssistant::render()
{
    const Tag *pv = tagById(m_pv);
    const Tag *co = tagById(m_co);
    const bool writable = coWritable();
    const bool integrating = m_type == ProcessType::Integrating;
    const bool watching = m_stage == Stage::Watching || m_stage == Stage::Ready;
    const bool stalled = m_stalled && m_stage != Stage::Done && m_stage != Stage::Idle;
    QString head;
    QString detail;

    if (m_stage == Stage::Prepare) {
        updateSpin();
        const double now = newestTime();
        QString steady;
        switch (m_steady.state) {
        case SteadyState::Steady:
            steady = tr("The PV is steady at %1.").arg(withUnit(number(m_steady.level, 4), pv));
            break;
        case SteadyState::Moving: {
            const QString drift = withUnit(number(std::abs(m_steady.drift), 2), pv);
            steady = (integrating ? tr("The PV drifts by %1 in %2 s. That is fine: the slope "
                                       "before the step is subtracted.")
                                  : tr("The PV is still moving (%1 in %2 s). Wait, or start "
                                       "anyway."))
                         .arg(drift, seconds(m_steady.seconds));
            break;
        }
        case SteadyState::NotEnoughData:
            if (now - m_prepareStart < kUncheckedS || !std::isfinite(now))
                steady = tr("Checking the PV... %1 s").arg(seconds(m_steady.seconds));
            else if (std::isnan(latest(m_pv)))
                steady = tr("The PV could not be checked: there are no readings of it.");
            else
                steady = tr("The PV could not be checked: the output keeps changing.");
            break;
        }
        const QString action = writable ? tr("Type the new output, then write the step.")
                                        : tr("Change the output on the controller now.");
        if (m_notice.isEmpty()) {
            head = steady;
            detail = action;
        } else {
            head = m_notice;
            detail = steady + QLatin1Char(' ') + action;
        }
    } else if (m_stage == Stage::Writing) {
        head = tr("Writing the step...");
        detail = m_replyLost ? tr("No reply to the write. Checking whether the output changed.")
                             : tr("Waiting for the output to change.");
    } else if (watching) {
        const bool changed = m_progress.phase == StepPhase::OutputChanged;
        if (m_restorePending) {
            head = tr("Writing the previous output back...");
        } else if (m_restored) {
            head = tr("The output is back at %1.").arg(withUnit(number(m_step.before, 6), co));
        } else {
            switch (m_progress.phase) {
            case StepPhase::Waiting:
                head = tr("Waiting for the PV to move... %1 s").arg(seconds(m_progress.elapsed));
                break;
            case StepPhase::NoResponse:
                head = tr("The PV has not moved for %1 s. Check the loop and the size of the step.")
                           .arg(seconds(m_progress.elapsed));
                break;
            case StepPhase::Responding:
                head = tr("The PV is responding... %1 s").arg(seconds(m_progress.elapsed));
                break;
            case StepPhase::Settled:
                head = tr("The PV looks settled. Check the curve, then place C2.");
                break;
            case StepPhase::RampLongEnough:
                head = tr("The ramp is long enough. Place C2, then put the output back before the "
                          "tank reaches a limit.");
                break;
            case StepPhase::OutputChanged:
                head = tr("The output changed again. Place C2 before that change, or start again.");
                break;
            }
        }
        if (!m_notice.isEmpty())
            detail = m_notice;
        else if (m_restored && (m_responded || changed))
            detail = tr("Place C2 to use the part of the curve before that change.");
        else if (m_restored)
            detail = tr("The PV had not moved yet. Stop, then start again.");
        else
            detail = tr("C1 is placed at the start of the step: the output went from %1 to %2.")
                         .arg(withUnit(number(m_step.before, 6), co),
                              withUnit(number(m_step.after, 6), co));
    } else if (m_stage == Stage::Done) {
        head = integrating ? tr("C1 and C2 are placed. Read Kv and L below.")
                           : tr("C1 and C2 are placed. Read K, L and T below.");
        if (m_restorePending)
            detail = tr("Writing the previous output back...");
        else if (m_restored)
            detail = tr("The output is back at %1.").arg(withUnit(number(m_step.before, 6), co));
        else
            detail = m_notice;
    }
    if (stalled)
        head = tr("Waiting for readings...");

    m_stageLabel->setText(head);
    m_detailLabel->setText(detail);
    m_detailLabel->setVisible(!detail.isEmpty());

    const bool entry = m_stage == Stage::Prepare && writable;
    m_entry->setVisible(entry);
    m_writeButton->setVisible(entry);
    bool canWrite = false;
    if (entry) {
        const double current = latest(m_co);
        if (std::isfinite(current)) {
            const double target = m_newValueSpin->value();
            // Only a value the student chose: a prefill cut to the write limits is not one.
            canWrite = m_typed && !stalled && !sameValue(target, current);
            const double change = sameValue(target, current) ? 0.0 : target - current;
            m_changeLabel->setText(tr("Change: %1").arg(
                withUnit((change > 0.0 ? QStringLiteral("+") : QString()) + number(change, 6), co)));
        } else {
            m_changeLabel->setText(tr("There is no reading of the output yet."));
        }
    }
    m_writeButton->setEnabled(canWrite);

    m_placeC2Button->setVisible(watching);
    m_placeC2Button->setEnabled(m_stage == Stage::Ready || m_responded
                                || m_progress.phase == StepPhase::OutputChanged);
    m_placeC2Button->setDefault(m_stage == Stage::Ready);
    m_restoreButton->setVisible((watching || m_stage == Stage::Done) && writable && !m_restored);
    m_restoreButton->setEnabled(!m_restorePending);
    m_newTestButton->setVisible(m_stage == Stage::Done);
    m_stopButton->setVisible(m_stage != Stage::Done);
}

} // namespace mb
