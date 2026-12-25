#include "PlotCursors.h"
#include "Recorder.h"
#include "SampleBatch.h"
#include "StepAnalysis.h"
#include "StepAssistant.h"

#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QSignalSpy>
#include <QtTest>

#include <cmath>
#include <deque>
#include <functional>
#include <limits>
#include <memory>

using namespace mb;
using Stage = StepAssistant::Stage;

namespace {

constexpr TagId kCo = 1;
constexpr TagId kPv = 2;
constexpr double kDt = 0.1;
constexpr double kNan = std::numeric_limits<double>::quiet_NaN();

QList<Tag> tags(bool writableCo = true)
{
    Tag co;
    co.id = kCo;
    co.name = QStringLiteral("CO");
    co.unit = QStringLiteral("%");
    co.type = ValueType::Float32;
    co.address = 0;
    co.writable = writableCo;
    Tag pv;
    pv.id = kPv;
    pv.name = QStringLiteral("PV");
    pv.unit = QStringLiteral("degC");
    pv.type = ValueType::Float32;
    pv.address = 2;
    return {co, pv};
}

/// Recorder fed by a simulated process (first order with dead time, or integrating), the
/// assistant on top of it, and a writer that applies the value to the process.
struct Fx {
    Recorder rec;
    std::unique_ptr<StepAssistant> a = std::make_unique<StepAssistant>();

    double t = 0.0;
    double co = 50.0;
    double pv = 50.2;
    double co0 = 50.0;
    double pv0 = 50.2;
    double gain = 1.0;
    double tau = 4.0;
    double deadS = 1.5;
    double drift = 0.0; ///< added to the PV per second whatever the CO does
    bool integrating = false;
    bool lagging = true; ///< false: the PV ignores the CO
    std::deque<double> delay;
    qint64 ms = 0;

    bool apply = true;    ///< a write changes the CO
    bool refuse = false;  ///< the writer returns 0
    std::function<void()> inWriter;
    QList<std::pair<TagId, double>> writes;
    quint64 lastId = 0;

    QList<std::pair<int, double>> cursors;
    QStringList messages;

    Fx();

    void setSignals(const QList<Tag> &list, ProcessType type = ProcessType::SelfRegulating)
    {
        integrating = type == ProcessType::Integrating;
        a->setSignals(list, kPv, kCo, type);
    }
    void row()
    {
        t += kDt;
        ms += 100;
        delay.push_back(co);
        const auto steps = std::size_t(std::lround(deadS / kDt));
        double u = co0;
        if (delay.size() > steps) {
            u = delay.front();
            delay.pop_front();
        }
        if (lagging) {
            if (integrating)
                pv += 0.05 * (u - co0) * kDt;
            else
                pv += (pv0 + gain * (u - co0) - pv) * (1.0 - std::exp(-kDt / tau));
        }
        pv += drift * kDt;
        append(co, pv);
    }
    void append(double coValue, double pvValue)
    {
        SampleBatch b;
        b.t = t;
        TagSample c;
        c.tagId = kCo;
        c.value = coValue;
        c.quality = std::isnan(coValue) ? Quality::Timeout : Quality::Good;
        TagSample p;
        p.tagId = kPv;
        p.value = pvValue;
        p.quality = std::isnan(pvValue) ? Quality::Timeout : Quality::Good;
        b.samples = {c, p};
        rec.append(b);
    }
    /// Recording time passes, one tick per second.
    void run(double secondsToRun)
    {
        const int rows = int(std::lround(secondsToRun / kDt));
        for (int i = 1; i <= rows; ++i) {
            row();
            if (i % 10 == 0 || i == rows)
                a->tick();
        }
    }
    bool runUntil(Stage stage, double atMost)
    {
        for (double s = 0; s < atMost && a->stage() != stage; s += 1.0)
            run(1.0);
        return a->stage() == stage;
    }
    /// Only the wall clock moves: no rows arrive.
    void stall(qint64 milliseconds)
    {
        ms += milliseconds;
        a->tick();
    }

    template<class T>
    T *child(const char *name) const
    {
        return a->findChild<T *>(QLatin1String(name));
    }
    QString head() const { return child<QLabel>("stageLabel")->text(); }
    QString detail() const { return child<QLabel>("detailLabel")->text(); }
    QString change() const { return child<QLabel>("changeLabel")->text(); }
    QPushButton *button(const char *name) const { return child<QPushButton>(name); }
    QDoubleSpinBox *spin() const { return child<QDoubleSpinBox>("newValueSpin"); }
    bool shown(const char *name) const { return child<QWidget>(name)->isVisibleTo(a.get()); }
    void click(const char *name)
    {
        QVERIFY2(shown(name) && button(name)->isEnabled(), name);
        button(name)->click();
    }
    void write(double value)
    {
        spin()->setValue(value);
        click("writeButton");
    }
    /// Start, wait until steady, write `value` and wait until the step is seen.
    void toWatching(double value = 55.0)
    {
        run(15);
        a->start();
        run(2);
        write(value);
        a->onWriteOutcome(lastId, true, QStringLiteral("OK"));
        run(0.5);
        QCOMPARE(a->stage(), Stage::Watching);
    }
    void toReady()
    {
        toWatching();
        QVERIFY(runUntil(Stage::Ready, 80));
    }
    double cursor(int number) const
    {
        for (auto it = cursors.crbegin(); it != cursors.crend(); ++it) {
            if (it->first == number)
                return it->second;
        }
        return kNan;
    }
};

} // namespace

class TstStepAssistant : public QObject
{
    Q_OBJECT
public:
    static void setClock(StepAssistant &a, std::function<qint64()> clock)
    {
        a.m_clockMs = std::move(clock);
    }

private slots:
    void missingSaysWhatToDo();
    void prepareSteadyMovingChecking();
    void prepareIntegratingDrift();
    void prepareUncheckable();
    void spinAndChangeLabel();
    void enterWritesAndTabOrder();
    void refusedAndFailedWrites();
    void lostWrite();
    void lostReply();
    void outputMovesDuringTheConfirmation();
    void writeWithoutChange();
    void stepSeenBeforeTheOutcome();
    void watchingToReadyAndDone();
    void placeC2WhileResponding();
    void movingAgainAfterReady();
    void noResponse();
    void integratingRamp();
    void outputChangedAgain();
    void restore();
    void restoreRefusedAndFailed();
    void restoreInDoneAndNewTest();
    void manualOutput();
    void manualOutputTurnedSlowly();
    void endsByItself_data();
    void endsByItself();
    void stopMessages();
    void waitingForReadings();
    void insideTheWriter();
    void fullRunGivesTheModel();
};

namespace {

Fx::Fx()
{
    TstStepAssistant::setClock(*a, [this] { return ms; });
    a->setRecorder(&rec);
    a->setSignals(tags(), kPv, kCo, ProcessType::SelfRegulating);
    a->setConnected(true);
    a->setWriter([this](TagId id, double value) -> quint64 {
        writes.append({id, value});
        if (inWriter)
            inWriter();
        if (refuse)
            return 0;
        if (apply)
            co = value;
        return ++lastId;
    });
    QObject::connect(a.get(), &StepAssistant::cursorRequested, a.get(),
                     [this](int n, double time) { cursors.append({n, time}); });
    QObject::connect(a.get(), &StepAssistant::message, a.get(),
                     [this](const QString &text) { messages << text; });
}

} // namespace

void TstStepAssistant::missingSaysWhatToDo()
{
    StepAssistant a;
    Recorder rec;
    a.setRecorder(&rec);
    QCOMPARE(a.missing(), QStringLiteral("Choose the PV and the controller output in step 1."));
    a.start();
    QCOMPARE(a.stage(), Stage::Idle);
    a.setSignals(tags(), kPv, 0, ProcessType::SelfRegulating);
    QVERIFY(a.missing().startsWith(QStringLiteral("Choose")));
    a.setSignals(tags(), kPv, kCo, ProcessType::SelfRegulating);
    QCOMPARE(a.missing(), QStringLiteral("Connect first."));
    a.setConnected(true);
    QVERIFY(a.missing().isEmpty());
    QSignalSpy stages(&a, &StepAssistant::stageChanged);
    a.start();
    QCOMPARE(a.stage(), Stage::Prepare);
    a.start(); // a test runs: nothing happens
    QCOMPARE(stages.count(), 1);
}

void TstStepAssistant::prepareSteadyMovingChecking()
{
    Fx fx;
    fx.run(2);
    fx.a->start();
    fx.run(4);
    QCOMPARE(fx.head(), QStringLiteral("Checking the PV... 5 s"));
    QCOMPARE(fx.detail(), QStringLiteral("Type the new output, then write the step."));
    QVERIFY(fx.shown("stopButton"));
    QVERIFY(!fx.shown("placeC2Button") && !fx.shown("restoreButton") && !fx.shown("newTestButton"));
    fx.run(10);
    QCOMPARE(fx.head(), QStringLiteral("The PV is steady at 50.2 degC."));

    fx.lagging = false; // else the process holds the PV against the drift
    fx.drift = 0.8 / 30.0;
    fx.run(40);
    QCOMPARE(fx.head(),
             QStringLiteral("The PV is still moving (0.8 degC in 30 s). Wait, or start anyway."));
    // Moving never blocks the write.
    fx.spin()->setValue(55.0);
    QVERIFY(fx.button("writeButton")->isEnabled());
}

void TstStepAssistant::prepareIntegratingDrift()
{
    Fx fx;
    fx.setSignals(tags(), ProcessType::Integrating);
    fx.lagging = false;
    fx.drift = 0.8 / 30.0;
    fx.run(40);
    fx.a->start();
    QCOMPARE(fx.head(), QStringLiteral("The PV drifts by 0.8 degC in 30 s. That is fine: the slope "
                                       "before the step is subtracted."));
}

void TstStepAssistant::prepareUncheckable()
{
    Fx fx;
    fx.run(2);
    fx.a->start();
    for (int i = 0; i < 40; ++i) {
        fx.co = 50.0 + 0.2 * (i % 2); // a noisy output
        fx.run(0.5);
    }
    QCOMPARE(fx.head(),
             QStringLiteral("The PV could not be checked: the output keeps changing."));
    fx.spin()->setValue(60.0);
    QVERIFY(fx.button("writeButton")->isEnabled());
}

void TstStepAssistant::spinAndChangeLabel()
{
    Fx fx;
    fx.a->start();
    QCOMPARE(fx.change(), QStringLiteral("There is no reading of the output yet."));
    QVERIFY(!fx.button("writeButton")->isEnabled());
    fx.run(2);
    QCOMPARE(fx.spin()->value(), 50.0); // prefilled
    QCOMPARE(fx.change(), QStringLiteral("Change: 0 %"));
    QVERIFY(!fx.button("writeButton")->isEnabled());
    fx.co = 40.0; // the prefill follows the reading
    fx.run(1);
    QCOMPARE(fx.spin()->value(), 40.0);
    fx.spin()->setValue(45.0);
    QCOMPARE(fx.change(), QStringLiteral("Change: +5 %"));
    QVERIFY(fx.button("writeButton")->isEnabled());
    fx.spin()->setValue(35.0);
    QCOMPARE(fx.change(), QStringLiteral("Change: -5 %"));
    fx.co = 41.0; // what the student typed stays
    fx.run(1);
    QCOMPARE(fx.spin()->value(), 35.0);
    QCOMPARE(fx.change(), QStringLiteral("Change: -6 %"));
    fx.spin()->setValue(41.0);
    QVERIFY(!fx.button("writeButton")->isEnabled());

    // Range: the write limits when set.
    QList<Tag> limited = tags();
    limited[0].writeMin = 0.0;
    limited[0].writeMax = 30.0;
    Fx other;
    other.a->setSignals(limited, kPv, kCo, ProcessType::SelfRegulating);
    other.run(2);
    other.a->start();
    QCOMPARE(other.spin()->minimum(), 0.0);
    QCOMPARE(other.spin()->maximum(), 30.0);
    // The reading is outside the limits: the clamped prefill is not offered as a step.
    QVERIFY(!other.button("writeButton")->isEnabled());
    // Without limits: the range of the type, in engineering units.
    limited = tags();
    limited[0].type = ValueType::UInt16;
    limited[0].gain = 0.1;
    other.a->stop();
    other.a->setSignals(limited, kPv, kCo, ProcessType::SelfRegulating);
    other.a->start();
    QCOMPARE(other.spin()->minimum(), 0.0);
    QCOMPARE(other.spin()->maximum(), 6553.5);
}

void TstStepAssistant::enterWritesAndTabOrder()
{
    Fx fx;
    fx.run(15);
    fx.a->start();
    fx.spin()->setValue(55.0);
    QTest::keyClick(fx.spin(), Qt::Key_Return);
    QCOMPARE(fx.writes.size(), 1);
    QCOMPARE(fx.writes.at(0), (std::pair<TagId, double>{kCo, 55.0}));
    QCOMPARE(fx.a->stage(), Stage::Writing);
    QCOMPARE(fx.head(), QStringLiteral("Writing the step..."));
    QVERIFY(!fx.shown("writeButton") && fx.shown("stopButton"));

    const QList<QWidget *> order = {fx.spin(), fx.button("writeButton"),
                                    fx.button("placeC2Button"), fx.button("restoreButton"),
                                    fx.button("newTestButton"), fx.button("stopButton")};
    QWidget *w = fx.spin();
    int next = 1;
    for (int i = 0; i < 50 && next < order.size(); ++i) {
        w = w->nextInFocusChain();
        if (w == order.at(next))
            ++next;
    }
    QCOMPARE(next, order.size());
    for (QWidget *widget : order)
        QVERIFY2(!widget->accessibleName().isEmpty(), qPrintable(widget->objectName()));
}

void TstStepAssistant::refusedAndFailedWrites()
{
    Fx fx;
    fx.run(15);
    fx.a->start();
    fx.refuse = true;
    fx.write(55.0);
    QCOMPARE(fx.a->stage(), Stage::Prepare);
    QCOMPARE(fx.head(), QStringLiteral("The PV is steady at 50.2 degC."));
    QCOMPARE(fx.spin()->value(), 55.0);

    fx.refuse = false;
    fx.apply = false;
    fx.write(55.0);
    fx.a->onWriteOutcome(fx.lastId + 7, false, QStringLiteral("someone else's"));
    QCOMPARE(fx.a->stage(), Stage::Writing);
    fx.a->onWriteOutcome(fx.lastId, false, QStringLiteral("Illegal data address"), true);
    QCOMPARE(fx.a->stage(), Stage::Prepare);
    QCOMPARE(fx.head(), QStringLiteral("The step was not written: Illegal data address"));
    QVERIFY(fx.detail().contains(QStringLiteral("The PV is steady")));
    fx.a->stop();
    QVERIFY(fx.messages.isEmpty()); // nothing had been written

    // A failure reply for a write the device did apply: the readings win.
    fx.a->start();
    fx.apply = true;
    fx.write(56.0);
    fx.run(0.3);
    fx.a->onWriteOutcome(fx.lastId, false, QStringLiteral("Timeout"));
    QCOMPARE(fx.a->stage(), Stage::Watching);
}

void TstStepAssistant::lostWrite()
{
    Fx fx;
    fx.run(15);
    fx.a->start();
    fx.apply = false;
    fx.write(55.0);
    fx.run(30); // no answer: the test keeps waiting
    QCOMPARE(fx.a->stage(), Stage::Writing);
    fx.a->onWriteOutcome(fx.lastId, false, QStringLiteral("No reply (disconnected)"));
    fx.a->setConnected(false);
    QCOMPARE(fx.a->stage(), Stage::Idle);
    QCOMPARE(fx.messages.last(),
             QStringLiteral("The step test ended: the connection was lost. The output may be at "
                            "55 %: check it on the controller."));
}

void TstStepAssistant::lostReply()
{
    // The device applied the write; the reply was lost before a reading could show it.
    Fx fx;
    fx.run(15);
    fx.a->start();
    fx.write(55.0);
    fx.a->onWriteOutcome(fx.lastId, false, QStringLiteral("Timeout"));
    QCOMPARE(fx.a->stage(), Stage::Writing);
    QCOMPARE(fx.detail(),
             QStringLiteral("No reply to the write. Checking whether the output changed."));
    fx.run(1);
    QCOMPARE(fx.a->stage(), Stage::Watching);
    QVERIFY(fx.shown("restoreButton") && fx.button("restoreButton")->isEnabled());
    fx.a->stop();
    QVERIFY(fx.messages.last().endsWith(QStringLiteral("The output stays at 55 %.")));

    // It did not: only readings of the output can tell.
    fx.co = 50.0;
    fx.run(40);
    fx.a->start();
    fx.apply = false;
    fx.write(55.0);
    fx.a->onWriteOutcome(fx.lastId, false, QStringLiteral("Timeout"));
    fx.co = kNan;
    fx.lagging = false;
    fx.run(20);
    QCOMPARE(fx.a->stage(), Stage::Writing);
    fx.co = 50.0;
    fx.run(2);
    QCOMPARE(fx.a->stage(), Stage::Prepare);
    QCOMPARE(fx.head(), QStringLiteral("No reply to the write, and the output did not change."));
}

void TstStepAssistant::outputMovesDuringTheConfirmation()
{
    Fx fx;
    fx.run(15);
    fx.a->start();
    fx.inWriter = [&fx] { // someone at the controller
        fx.co = 53.0;
        fx.run(3);
    };
    fx.write(55.0);
    QCOMPARE(fx.a->stage(), Stage::Writing);
    const double before = fx.t;
    fx.run(1);
    QCOMPARE(fx.a->stage(), Stage::Watching);
    QCOMPARE(fx.cursor(1), before);
    fx.inWriter = nullptr;
    fx.click("restoreButton");
    QCOMPARE(fx.writes.last(), (std::pair<TagId, double>{kCo, 53.0}));

    // A change away from the new output is not the step.
    Fx other;
    other.run(15);
    other.a->start();
    other.apply = false;
    other.write(55.0);
    other.co = 40.0;
    other.run(2);
    QCOMPARE(other.a->stage(), Stage::Writing);
    const double low = other.t;
    other.co = 55.0;
    other.run(1);
    QCOMPARE(other.a->stage(), Stage::Watching);
    QCOMPARE(other.cursor(1), low);
}

void TstStepAssistant::writeWithoutChange()
{
    Fx fx;
    fx.run(15);
    fx.a->start();
    fx.apply = false;
    fx.write(55.0);
    fx.a->onWriteOutcome(fx.lastId, true, QStringLiteral("OK"));
    fx.run(9);
    QCOMPARE(fx.a->stage(), Stage::Writing);
    fx.stall(60000); // without readings nothing can be said about the output
    QCOMPARE(fx.a->stage(), Stage::Writing);
    QCOMPARE(fx.head(), QStringLiteral("Waiting for readings..."));
    fx.run(2);
    QCOMPARE(fx.a->stage(), Stage::Prepare);
    QCOMPARE(fx.head(), QStringLiteral("The output did not change. Is the loop in manual?"));
    QVERIFY(fx.cursors.isEmpty());
}

void TstStepAssistant::stepSeenBeforeTheOutcome()
{
    Fx fx;
    fx.run(15);
    fx.a->start();
    const double before = fx.t;
    fx.write(55.0);
    fx.run(0.5);
    QCOMPARE(fx.a->stage(), Stage::Watching);
    QCOMPARE(fx.cursors.size(), 1);
    QCOMPARE(fx.cursor(1), before);
    fx.a->onWriteOutcome(fx.lastId, true, QStringLiteral("OK"));
    QCOMPARE(fx.a->stage(), Stage::Watching);
}

void TstStepAssistant::watchingToReadyAndDone()
{
    Fx fx;
    fx.toWatching();
    QVERIFY(fx.head().startsWith(QStringLiteral("Waiting for the PV to move... ")));
    QCOMPARE(fx.detail(), QStringLiteral("C1 is placed at the start of the step: the output went "
                                         "from 50 % to 55 %."));
    QVERIFY(fx.shown("placeC2Button") && !fx.button("placeC2Button")->isEnabled());
    QVERIFY(fx.shown("restoreButton") && fx.shown("stopButton"));
    fx.run(5);
    QVERIFY(fx.head().startsWith(QStringLiteral("The PV is responding... ")));
    QVERIFY(fx.button("placeC2Button")->isEnabled());
    QVERIFY(!fx.button("placeC2Button")->isDefault());

    QVERIFY(fx.runUntil(Stage::Ready, 80));
    QCOMPARE(fx.head(), QStringLiteral("The PV looks settled. Check the curve, then place C2."));
    QVERIFY(fx.button("placeC2Button")->isDefault());
    QCOMPARE(fx.cursors.size(), 1); // C2 is the student's choice

    fx.click("placeC2Button");
    QCOMPARE(fx.a->stage(), Stage::Done);
    QCOMPARE(fx.cursor(2), fx.t);
    QCOMPARE(fx.head(), QStringLiteral("C1 and C2 are placed. Read K, L and T below."));
    QVERIFY(fx.shown("restoreButton") && fx.shown("newTestButton"));
    QVERIFY(!fx.shown("stopButton") && !fx.shown("placeC2Button"));
}

void TstStepAssistant::placeC2WhileResponding()
{
    Fx fx;
    fx.toWatching();
    fx.run(5);
    fx.click("placeC2Button");
    QCOMPARE(fx.a->stage(), Stage::Done);
    QCOMPARE(fx.cursor(2), fx.t);
}

void TstStepAssistant::movingAgainAfterReady()
{
    Fx fx;
    fx.toReady();
    fx.lagging = false;
    fx.drift = 0.5;
    QVERIFY(fx.runUntil(Stage::Watching, 30));
    QVERIFY(fx.head().startsWith(QStringLiteral("The PV is responding... ")));
    QVERIFY(fx.button("placeC2Button")->isEnabled());
}

void TstStepAssistant::noResponse()
{
    Fx fx;
    fx.lagging = false;
    fx.toWatching();
    fx.run(70);
    QCOMPARE(fx.a->stage(), Stage::Watching);
    QVERIFY2(fx.head().startsWith(QStringLiteral("The PV has not moved for ")),
             qPrintable(fx.head()));
    QVERIFY(fx.head().endsWith(QStringLiteral("Check the loop and the size of the step.")));
    QVERIFY(!fx.button("placeC2Button")->isEnabled());
}

void TstStepAssistant::integratingRamp()
{
    Fx fx;
    fx.setSignals(tags(), ProcessType::Integrating);
    fx.toWatching();
    QVERIFY(fx.runUntil(Stage::Ready, 80));
    QCOMPARE(fx.head(), QStringLiteral("The ramp is long enough. Place C2, then put the output "
                                       "back before the tank reaches a limit."));
    fx.click("placeC2Button");
    QCOMPARE(fx.head(), QStringLiteral("C1 and C2 are placed. Read Kv and L below."));
}

void TstStepAssistant::outputChangedAgain()
{
    Fx fx;
    fx.toWatching();
    fx.run(5);
    const double before = fx.t;
    fx.co = 70.0;
    fx.run(3);
    QCOMPARE(fx.head(), QStringLiteral(
                            "The output changed again. Place C2 before that change, or start again."));
    fx.click("placeC2Button");
    QVERIFY2(std::abs(fx.cursor(2) - before) < 0.05, qPrintable(QString::number(fx.cursor(2))));
}

void TstStepAssistant::restore()
{
    Fx fx;
    fx.toReady();
    const double before = fx.t;
    fx.click("restoreButton");
    QCOMPARE(fx.writes.last(), (std::pair<TagId, double>{kCo, 50.0}));
    QCOMPARE(fx.a->stage(), Stage::Ready);
    QCOMPARE(fx.head(), QStringLiteral("Writing the previous output back..."));
    QVERIFY(!fx.button("restoreButton")->isEnabled());
    fx.run(2); // the change shows before the reply: no complaint
    QCOMPARE(fx.head(), QStringLiteral("Writing the previous output back..."));
    fx.a->onWriteOutcome(fx.lastId, true, QStringLiteral("OK"));
    fx.run(20);
    QCOMPARE(fx.a->stage(), Stage::Ready);
    QCOMPARE(fx.head(), QStringLiteral("The output is back at 50 %."));
    QCOMPARE(fx.detail(),
             QStringLiteral("Place C2 to use the part of the curve before that change."));
    QVERIFY(!fx.shown("restoreButton"));
    QCOMPARE(fx.cursors.size(), 1); // the restore moved no cursor
    fx.click("placeC2Button");
    QVERIFY2(std::abs(fx.cursor(2) - before) < 0.05, qPrintable(QString::number(fx.cursor(2))));
    QCOMPARE(fx.detail(), QStringLiteral("The output is back at 50 %."));
    fx.a->stop();
    QVERIFY(fx.messages.isEmpty()); // the output is where it was
}

void TstStepAssistant::restoreRefusedAndFailed()
{
    Fx fx;
    fx.toReady();
    const QString head = fx.head();
    const QString detail = fx.detail();
    fx.refuse = true;
    fx.click("restoreButton");
    QCOMPARE(fx.a->stage(), Stage::Ready);
    QCOMPARE(fx.head(), head);
    QCOMPARE(fx.detail(), detail);
    QVERIFY(fx.button("restoreButton")->isEnabled());

    fx.refuse = false;
    fx.apply = false;
    fx.click("restoreButton");
    fx.a->onWriteOutcome(fx.lastId, false, QStringLiteral("Illegal data address"), true);
    QCOMPARE(fx.head(), head);
    QCOMPARE(fx.detail(), QStringLiteral("The output was not written back: Illegal data address"));
    QVERIFY(fx.shown("restoreButton") && fx.button("restoreButton")->isEnabled());

    fx.click("restoreButton");
    fx.a->onWriteOutcome(fx.lastId, false, QStringLiteral("Timeout"));
    QCOMPARE(fx.detail(),
             QStringLiteral("No reply to the write (Timeout). Check the output on the controller."));
    QVERIFY(fx.button("restoreButton")->isEnabled());

    fx.click("restoreButton");
    fx.a->setConnected(false);
    QCOMPARE(fx.messages.last(),
             QStringLiteral("The step test ended: the connection was lost. The output may not be "
                            "back at 50 %: check it on the controller."));
}

void TstStepAssistant::restoreInDoneAndNewTest()
{
    Fx fx;
    fx.toReady();
    fx.click("placeC2Button");
    fx.click("restoreButton");
    fx.a->onWriteOutcome(fx.lastId, true, QStringLiteral("OK"));
    QCOMPARE(fx.detail(), QStringLiteral("The output is back at 50 %."));
    QCOMPARE(fx.cursors.size(), 2);
    fx.run(2);
    fx.click("newTestButton");
    QCOMPARE(fx.a->stage(), Stage::Prepare);
    QCOMPARE(fx.spin()->value(), 50.0);
    QCOMPARE(fx.cursors.size(), 2);
}

void TstStepAssistant::manualOutput()
{
    Fx fx;
    fx.setSignals(tags(false));
    fx.run(15);
    fx.a->start();
    QCOMPARE(fx.detail(), QStringLiteral("Change the output on the controller now."));
    QVERIFY(!fx.shown("newValueSpin") && !fx.shown("writeButton"));
    fx.run(5);
    fx.co = 50.4; // less than 1 % of the value (no range given here)
    fx.run(5);
    QCOMPARE(fx.a->stage(), Stage::Prepare);
    fx.co = 50.0;
    fx.run(20);
    const double before = fx.t;
    fx.co = 56.0;
    fx.run(4);
    QCOMPARE(fx.a->stage(), Stage::Watching);
    QVERIFY2(std::abs(fx.cursor(1) - before) < 0.05, qPrintable(QString::number(fx.cursor(1))));
    QVERIFY(!fx.shown("restoreButton"));
    fx.a->stop();
    QVERIFY(fx.messages.isEmpty()); // the test had written nothing
}

void TstStepAssistant::manualOutputTurnedSlowly()
{
    Fx fx;
    fx.setSignals(tags(false));
    fx.run(15);
    fx.a->start();
    fx.run(3);
    const double before = fx.t;
    for (int i = 0; i < 80; ++i) { // 8 s from 50 % to 58 %
        fx.co += 0.1;
        fx.run(0.1);
    }
    QCOMPARE(fx.a->stage(), Stage::Prepare);
    fx.run(4);
    QCOMPARE(fx.a->stage(), Stage::Watching);
    QVERIFY(fx.cursor(1) >= before - 0.05 && fx.cursor(1) < before + 1.0);
    QVERIFY(fx.detail().contains(QStringLiteral("from 50 % to 58 %")));
}

void TstStepAssistant::endsByItself_data()
{
    QTest::addColumn<int>("how");
    QTest::addColumn<QString>("reason");
    QTest::newRow("connection") << 0 << QStringLiteral("the connection was lost");
    QTest::newRow("pv") << 1 << QStringLiteral("the PV or the controller output was changed");
    QTest::newRow("type") << 2 << QStringLiteral("the process type was changed");
    QTest::newRow("removed") << 3 << QStringLiteral("a tag of the test was removed");
    QTest::newRow("registers") << 4 << QStringLiteral("the settings of a tag were changed");
    QTest::newRow("cleared") << 5 << QStringLiteral("the recording was cleared");
}

void TstStepAssistant::endsByItself()
{
    QFETCH(int, how);
    QFETCH(QString, reason);
    Fx fx;
    fx.toWatching();
    QSignalSpy finished(fx.a.get(), &StepAssistant::finished);

    // What does not end it.
    QList<Tag> same = tags();
    same[0].name = QStringLiteral("Valve");
    same[0].writeMax = 80.0;
    fx.setSignals(same);
    fx.a->setConnected(true);
    QCOMPARE(fx.a->stage(), Stage::Watching);

    QList<Tag> changed = tags();
    switch (how) {
    case 0: fx.a->setConnected(false); break;
    case 1: fx.a->setSignals(changed, kPv, 0, ProcessType::SelfRegulating); break;
    case 2: fx.a->setSignals(changed, kPv, kCo, ProcessType::Integrating); break;
    case 3:
        changed.removeLast();
        fx.a->setSignals(changed, 0, kCo, ProcessType::SelfRegulating);
        break;
    case 4:
        changed[1].address = 10;
        fx.a->setSignals(changed, kPv, kCo, ProcessType::SelfRegulating);
        break;
    default: fx.a->onDataReset(); break;
    }
    QCOMPARE(fx.a->stage(), Stage::Idle);
    QCOMPARE(finished.count(), 1);
    QCOMPARE(fx.messages.size(), 1);
    QCOMPARE(fx.messages.at(0), QStringLiteral("The step test ended: %1. The output stays at 55 %.")
                                    .arg(reason));
    QVERIFY(!fx.a->isVisibleTo(nullptr));
}

void TstStepAssistant::stopMessages()
{
    Fx fx;
    fx.run(15);
    fx.a->start();
    QSignalSpy finished(fx.a.get(), &StepAssistant::finished);
    fx.click("stopButton");
    QCOMPARE(fx.a->stage(), Stage::Idle);
    QCOMPARE(finished.count(), 1);
    QVERIFY(fx.messages.isEmpty());

    fx.a->start();
    fx.write(55.0);
    fx.run(2);
    fx.click("stopButton");
    QCOMPARE(fx.messages,
             QStringList{QStringLiteral("The step test is stopped. The output stays at 55 %.")});
    QCOMPARE(fx.co, 55.0);
    QCOMPARE(fx.writes.size(), 1);
}

void TstStepAssistant::waitingForReadings()
{
    Fx fx;
    fx.run(15);
    fx.a->start();
    fx.spin()->setValue(55.0);
    fx.stall(4000);
    QCOMPARE(fx.head(), QStringLiteral("The PV is steady at 50.2 degC."));
    fx.stall(1500);
    QCOMPARE(fx.head(), QStringLiteral("Waiting for readings..."));
    QVERIFY(!fx.button("writeButton")->isEnabled());
    fx.run(1);
    QVERIFY(fx.button("writeButton")->isEnabled());
    fx.click("writeButton");
    fx.run(1);
    fx.stall(6000);
    QCOMPARE(fx.head(), QStringLiteral("Waiting for readings..."));
}

void TstStepAssistant::insideTheWriter()
{
    // The confirmation runs an event loop: ticks and rows go on, and nothing moves.
    {
        Fx fx;
        fx.run(15);
        fx.a->start();
        fx.inWriter = [&fx] {
            fx.run(3);
            QCOMPARE(fx.a->stage(), Stage::Writing);
        };
        fx.write(55.0);
        fx.run(1);
        QCOMPARE(fx.a->stage(), Stage::Watching);
    }
    // Stop, a lost connection, new signals.
    for (int how = 0; how < 3; ++how) {
        Fx fx;
        fx.run(15);
        fx.a->start();
        fx.inWriter = [&fx, how] {
            if (how == 0)
                fx.a->stop();
            else if (how == 1)
                fx.a->setConnected(false);
            else
                fx.a->setSignals(tags(), kPv, 0, ProcessType::SelfRegulating);
        };
        fx.refuse = how == 1;
        fx.write(55.0);
        QCOMPARE(fx.a->stage(), Stage::Idle);
        fx.a->onWriteOutcome(fx.lastId, true, QStringLiteral("OK"));
        fx.run(2);
        QCOMPARE(fx.a->stage(), Stage::Idle);
    }
    // Deleted during the step write and during the restore.
    {
        Fx fx;
        fx.run(15);
        fx.a->start();
        fx.inWriter = [&fx] { fx.a.reset(); };
        fx.spin()->setValue(55.0);
        fx.button("writeButton")->click();
        QVERIFY(!fx.a);
    }
    {
        Fx fx;
        fx.run(15);
        fx.a->start();
        fx.inWriter = [&fx] { fx.a.reset(); };
        fx.spin()->setValue(55.0);
        QTest::keyClick(fx.spin(), Qt::Key_Enter);
        QVERIFY(!fx.a);
    }
    {
        Fx fx;
        fx.toReady();
        fx.inWriter = [&fx] { fx.a.reset(); };
        fx.button("restoreButton")->click();
        QVERIFY(!fx.a);
    }
    {
        Fx fx;
        fx.toReady();
        fx.inWriter = [&fx] { fx.a->stop(); };
        fx.button("restoreButton")->click();
        QCOMPARE(fx.a->stage(), Stage::Idle);
    }
}

void TstStepAssistant::fullRunGivesTheModel()
{
    Fx fx;
    fx.gain = 2.0;
    fx.tau = 8.0;
    fx.deadS = 2.0;
    fx.run(40);
    fx.a->start();
    QCOMPARE(fx.head(), QStringLiteral("The PV is steady at 50.2 degC."));
    fx.write(60.0);
    fx.a->onWriteOutcome(fx.lastId, true, QStringLiteral("OK"));
    QVERIFY(fx.runUntil(Stage::Ready, 90));
    fx.click("placeC2Button");

    AnalysisSettings s;
    s.pvTagId = kPv;
    s.deltaCoTagId = kCo;
    s.method = ModelMethod::Smith;
    const StepResult r = analyzeStep(fx.rec, kPv, fx.cursor(1), fx.cursor(2), s);
    QVERIFY2(r.valid, qPrintable(r.error));
    QVERIFY(r.gain && r.deadTime && r.timeConstant);
    QVERIFY2(std::abs(*r.gain - 2.0) < 0.1, qPrintable(QString::number(*r.gain)));
    QVERIFY2(std::abs(*r.deadTime - 2.0) < 0.5, qPrintable(QString::number(*r.deadTime)));
    QVERIFY2(std::abs(*r.timeConstant - 8.0) < 0.6, qPrintable(QString::number(*r.timeConstant)));
}

QTEST_MAIN(TstStepAssistant)
#include "tst_stepassistant.moc"
