// mc_doc_pictures: renders the real windows of Modbus Control and the Loop Simulator into the
// pictures of the documentation, repeatably.
//
// Nothing appears on the desktop: every top-level widget gets WA_DontShowOnScreen before it is
// shown and is then grabbed. Nothing is read from the user's settings, no port is opened and no
// input is synthesised: the recording comes from the simulator's own level process (fixed noise
// seed) and is handed to the application as if its poll worker had read it.

#include "AnalysisPanel.h"
#include "AppController.h"
#include "ConnectionBar.h"
#include "ControlLoop.h"
#include "CursorPanel.h"
#include "Language.h"
#include "LoopController.h"
#include "LoopWindow.h"
#include "MainWindow.h"
#include "MetaTypes.h"
#include "SimulationCatalog.h"
#include "SimulationDialog.h"
#include "StepAssistant.h"
#include "TagTableModel.h"
#include "TrendPlot.h"
#include "Version.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFile>
#include <QGroupBox>
#include <QHeaderView>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QStandardPaths>
#include <QStatusBar>
#include <QStyleHints>
#include <QTabBar>
#include <QTableView>
#include <QTemporaryDir>
#include <QTimer>

#include <qwt_axis_id.h>

#include <bit>
#include <cstdio>
#include <cstdlib>
#include <memory>

namespace {

/// Ends at once: a developer tool, and a failure must never open a box on the desktop.
[[noreturn]] void fail(const QString &message)
{
    std::fprintf(stderr, "mc_doc_pictures: %s\n", qPrintable(message));
    std::fflush(stderr);
    std::_Exit(1);
}

/// Keeps every window off the desktop, whoever creates it. A message box would be a question
/// nobody can answer.
class OffDesktop : public QObject
{
public:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::Polish && watched->isWidgetType()) {
            auto *widget = static_cast<QWidget *>(watched);
            if (auto *box = qobject_cast<QMessageBox *>(widget))
                fail(QStringLiteral("unexpected message box: %1").arg(box->text()));
            if (widget->isWindow())
                widget->setAttribute(Qt::WA_DontShowOnScreen);
        }
        return false;
    }
};

/// Lets layouts, queued calls and the style's animations finish.
void settle(int ms = 400)
{
    QElapsedTimer timer;
    timer.start();
    do {
        QApplication::processEvents(QEventLoop::AllEvents, 50);
    } while (timer.elapsed() < ms);
}

void showOffDesktop(QWidget &window, const QSize &size)
{
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.resize(size);
    window.show();
    settle();
}

template<class T>
T *child(const QObject *parent, const char *name)
{
    T *found = parent->findChild<T *>(QLatin1String(name));
    if (!found)
        fail(QStringLiteral("no widget named %1").arg(QLatin1String(name)));
    return found;
}

void save(const QPixmap &picture, const QString &path)
{
    // No alpha channel, strongest PNG compression (quality 0).
    if (!picture.toImage().convertToFormat(QImage::Format_RGB888).save(path, "png", 0))
        fail(QStringLiteral("cannot write %1").arg(path));
}

/// Area of `widget` in the coordinates of `ancestor`.
QRect areaIn(const QWidget *widget, const QWidget *ancestor)
{
    return {widget->mapTo(ancestor, QPoint(0, 0)), widget->size()};
}

} // namespace

/// The private parts of AppController that an offline, connected-looking application needs.
struct DocPicturesAccess
{
    /// No dialog of the application may ever run, and nothing is saved outside `folder`.
    static void isolate(mb::AppController &app, const QString &folder)
    {
        app.m_prompts.question = [](const QString &title, const QString &,
                                    QMessageBox::StandardButtons, QMessageBox::StandardButton)
            -> QMessageBox::StandardButton { fail(QStringLiteral("question: ") + title); };
        app.m_prompts.warning = [](const QString &title, const QString &text) {
            fail(title + QStringLiteral(": ") + text);
        };
        app.m_prompts.information = app.m_prompts.warning;
        app.m_prompts.exec = [](QDialog &) { fail(QStringLiteral("unexpected dialog")); };
        app.setRecoveryFolder(folder);
        app.m_recoveryTimer->stop();
    }

    /// What the application does when its worker reports a connection, without opening one.
    static void connectOffline(mb::AppController &app, const QDateTime &start)
    {
        QElapsedTimer timer;
        timer.start();
        while (app.m_tagsApplied != app.m_tagsGeneration) { // else samples are not shown
            if (timer.elapsed() > 5000)
                fail(QStringLiteral("the poll worker does not answer"));
            QApplication::processEvents(QEventLoop::AllEvents, 50);
        }
        const mb::ConnectionSettings s = app.m_window->connectionBar()->settings();
        const QString detail = QCoreApplication::translate("mb::PollWorker", "Connected to %1 (unit %2)")
                                   .arg(QStringLiteral("%1:%2").arg(s.host).arg(s.port))
                                   .arg(s.unitId);
        emit app.m_worker->stateChanged(mb::ConnectionState::Connected, detail);
        emit app.m_worker->timeBaseReset(start);
    }

    static void deliver(mb::AppController &app, const mb::SampleBatch &batch)
    {
        emit app.m_worker->samplesReady(batch);
    }
};

namespace {

constexpr double kRowS = 0.1;     ///< the example project's poll period
constexpr double kStepS = 45.0;   ///< when the student writes the step
constexpr double kOutBefore = 50.0;
constexpr double kOutAfter = 60.0;

/// The level loop of the Quick Start, recorded row by row into the application.
class Lab
{
public:
    Lab(mb::AppController &app, mb::MainWindow &window)
        : m_app(app), m_window(window), m_loop(mbloop::createProcess(mbloop::ProcessKind::Level, 1))
    {
        m_loop.reset(kOutBefore);
        m_loop.advance(20.0);
    }

    double time() const { return m_rows * kRowS; }

    void writeOut(double pct) { m_loop.setOut(pct); }

    /// Records up to time `t` and lets the application show it.
    void runTo(double t)
    {
        while (time() <= t + 1e-9) {
            mb::SampleBatch batch;
            batch.t = time();
            batch.samples = {real(1, m_loop.pvPct()), real(2, m_loop.spPct()),
                             real(3, m_loop.outPct()), bit(4, m_loop.isAuto())};
            DocPicturesAccess::deliver(m_app, batch);
            m_loop.advance(kRowS);
            ++m_rows;
        }
        m_window.trendPlot()->refresh();
        m_window.analysisPanel()->refresh();
        m_window.cursorPanel()->refresh();
    }

    /// One second of recording, and the step test looks at it.
    void second()
    {
        runTo(time() + 1.0 - kRowS);
        m_window.analysisPanel()->stepAssistant()->tick();
    }

private:
    static mb::TagSample real(mb::TagId id, double value)
    {
        mb::TagSample s;
        s.tagId = id;
        // As read from a float32 register pair, so that the encoding check finds nothing odd.
        const float f = static_cast<float>(value);
        s.raw = std::bit_cast<quint32>(f);
        s.value = f;
        s.quality = mb::Quality::Good;
        return s;
    }

    static mb::TagSample bit(mb::TagId id, bool on)
    {
        mb::TagSample s;
        s.tagId = id;
        s.raw = on ? 1 : 0;
        s.value = on ? 1.0 : 0.0;
        s.quality = mb::Quality::Good;
        return s;
    }

    mb::AppController &m_app;
    mb::MainWindow &m_window;
    mbloop::ControlLoop m_loop;
    qint64 m_rows = 0;
};

/// Numbered frames of the animation and how long each one is shown (frames.csv).
class Frames
{
public:
    explicit Frames(const QString &folder) : m_folder(folder) {}

    bool wanted() const { return !m_folder.isEmpty(); }

    void add(const QPixmap &picture, int milliseconds)
    {
        const QString name = QStringLiteral("frame_%1.png").arg(m_list.size(), 3, 10, QLatin1Char('0'));
        save(picture, QDir(m_folder).filePath(name));
        m_list << QStringLiteral("%1,%2").arg(name).arg(milliseconds);
    }

    void finish()
    {
        QFile file(QDir(m_folder).filePath(QStringLiteral("frames.csv")));
        const QByteArray text = (m_list.join(QLatin1Char('\n')) + QLatin1Char('\n')).toUtf8();
        if (!file.open(QIODevice::WriteOnly) || file.write(text) != text.size())
            fail(QStringLiteral("cannot write %1").arg(file.fileName()));
    }

private:
    QString m_folder;
    QStringList m_list;
};

/// Scrolls the Analysis panel so that `top` is the first thing shown.
void scrollTo(mb::AnalysisPanel *panel, QWidget *top)
{
    auto *scroll = panel->findChild<QScrollArea *>();
    if (!scroll)
        fail(QStringLiteral("the Analysis panel has no scroll area"));
    settle(100);
    scroll->verticalScrollBar()->setValue(top->mapTo(scroll->widget(), QPoint(0, 0)).y() - 4);
}

/// The dock width at which nothing in the Analysis panel is cut off (it differs by language).
int analysisWidth(const mb::AnalysisPanel *panel)
{
    const auto *scroll = panel->findChild<QScrollArea *>();
    if (!scroll || !scroll->widget())
        fail(QStringLiteral("the Analysis panel has no scroll area"));
    return scroll->widget()->minimumSizeHint().width() + scroll->verticalScrollBar()->sizeHint().width()
           + 2 * scroll->frameWidth() + 4;
}

/// Offscreen, the main window can leave behind the tab bar of an earlier grouping of its docks
/// (its tabs are also in a larger bar). It is not part of the window a user sees.
void hideStaleTabBars(const QMainWindow &window)
{
    const QList<QTabBar *> bars = window.findChildren<QTabBar *>(Qt::FindDirectChildrenOnly);
    for (QTabBar *bar : bars) {
        for (const QTabBar *other : bars) {
            if (bar->count() > 0 && other->count() > bar->count() && other->tabText(0) == bar->tabText(0))
                bar->hide();
        }
    }
}

/// The whole lab, on one main window: the step test from Prepare to the results. With `frames`
/// only the animation is made (its window is smaller), else only the still pictures.
void renderLab(const QDir &out, Frames &frames, const QString &work)
{
    const bool animation = frames.wanted();
    mb::MainWindow window;
    mb::AppController app(&window);
    DocPicturesAccess::isolate(app, work);
    if (!app.openProject(QStringLiteral(MC_EXAMPLES_DIR "/loop101.mbproj")))
        fail(QStringLiteral("cannot load loop101.mbproj"));

    auto *tagsDock = child<QDockWidget>(&window, "tagsDock");
    auto *analysisDock = child<QDockWidget>(&window, "analysisDock");
    analysisDock->raise();
    mb::AnalysisPanel *panel = window.analysisPanel();
    mb::StepAssistant *assistant = panel->stepAssistant();
    auto *cursorsGroup = child<QGroupBox>(panel, "cursorsGroup");
    auto *modelGroup = child<QGroupBox>(panel, "modelGroup");
    auto *tuningGroup = child<QGroupBox>(panel, "tuningGroup");

    const QSize windowSize = animation ? QSize(1160, 760) : QSize(1400, 860);
    showOffDesktop(window, windowSize);
    const auto layOut = [&window, tagsDock, analysisDock, panel] {
        window.resizeDocks({analysisDock}, {analysisWidth(panel)}, Qt::Horizontal);
        settle();
        if (tagsDock->isVisible()) { // tall enough for every tag of the project
            const auto *table = tagsDock->findChild<QTableView *>();
            if (!table)
                fail(QStringLiteral("no tag table"));
            // Grown until the rows fit: the size asked for also covers the dock's tab bar.
            int height = 200;
            for (int attempt = 0; attempt < 8; ++attempt) {
                window.resizeDocks({tagsDock}, {height}, Qt::Vertical);
                settle(150);
                const int missing = table->verticalHeader()->length() - table->viewport()->height();
                if (missing <= 0)
                    break;
                height += missing + 2;
            }
        }
        hideStaleTabBars(window);
    };
    layOut();

    DocPicturesAccess::connectOffline(app, QDateTime(QDate(2026, 1, 15), QTime(9, 0)));
    window.trendPlot()->setWindowSeconds(0.0); // All: the whole test stays in view
    if (animation) // a fixed scale: the steady noise is not blown up, and nothing jumps
        window.trendPlot()->setAxisRange(QwtAxis::YLeft, std::pair(45.0, 75.0));
    Lab lab(app, window);
    const auto frame = [&](int milliseconds) {
        settle(150);
        frames.add(window.grab(), milliseconds);
    };

    // Steady loop.
    scrollTo(panel, cursorsGroup);
    for (double t : {25.0, 35.0, kStepS}) {
        lab.runTo(t);
        if (animation)
            frame(300);
    }

    // Prepare: the student types the new output.
    bool written = false;
    assistant->setWriter([&written](mb::TagId, double) {
        written = true;
        return quint64(1);
    });
    child<QPushButton>(panel, "stepTestButton")->click();
    if (assistant->stage() != mb::StepAssistant::Stage::Prepare)
        fail(QStringLiteral("the step test did not start"));
    child<QDoubleSpinBox>(assistant, "newValueSpin")->setValue(kOutAfter);
    scrollTo(panel, cursorsGroup);
    settle();
    if (animation) {
        frame(1600);
    } else {
        save(cursorsGroup->grab(), out.filePath(QStringLiteral("step-prepare.png")));
    }

    // The step is written.
    child<QPushButton>(assistant, "writeButton")->click();
    if (!written)
        fail(QStringLiteral("the step was not written"));
    lab.writeOut(kOutAfter);
    lab.runTo(lab.time() + 0.5);
    assistant->onWriteOutcome(1, true, QString());

    // The response: the test watches it once a second.
    while (assistant->stage() != mb::StepAssistant::Stage::Ready) {
        lab.second();
        if (lab.time() > kStepS + 400.0)
            fail(QStringLiteral("the PV never looked settled"));
        const int since = static_cast<int>(lab.time() - kStepS);
        if (animation && (since == 4 || since % 16 == 0))
            frame(since == 4 ? 900 : 400);
    }
    for (int i = 0; i < 12; ++i) // a little curve after the suggested C2
        lab.second();
    if (animation) {
        scrollTo(panel, cursorsGroup);
        frame(1500);
    } else {
        // Trend and strip side by side, without the tag table.
        auto *writeLogDock = child<QDockWidget>(&window, "writeLogDock");
        tagsDock->hide();
        writeLogDock->hide();
        window.resize(1150, 560);
        layOut();
        window.trendPlot()->refresh();
        scrollTo(panel, cursorsGroup);
        settle();
        const QRect area = areaIn(window.trendPlot(), &window).united(areaIn(analysisDock, &window));
        save(window.grab(area), out.filePath(QStringLiteral("step-settled.png")));
        tagsDock->show();
        writeLogDock->show();
        tagsDock->raise();
        window.resize(windowSize);
        layOut();
    }

    child<QPushButton>(assistant, "placeC2Button")->click();
    if (assistant->stage() != mb::StepAssistant::Stage::Done)
        fail(QStringLiteral("C2 was not placed"));
    lab.runTo(lab.time() + 30.0); // the recording goes on: C2 is not at the edge of the trend
    window.statusBar()->clearMessage();
    if (animation) {
        scrollTo(panel, cursorsGroup);
        frame(1200);
        scrollTo(panel, modelGroup);
        frame(3000);
        frames.finish();
        return;
    }
    scrollTo(panel, modelGroup);
    settle();
    save(window.grab(), out.filePath(QStringLiteral("main-window.png")));

    // Groups 3 and 4 alone, from their page (not clipped by the scroll area).
    QWidget *page = modelGroup->parentWidget();
    const QRect groups = areaIn(modelGroup, page).united(areaIn(tuningGroup, page));
    save(page->grab(groups), out.filePath(QStringLiteral("results.png")));
}

void renderLoadSimulation(const QDir &out)
{
    const QList<mb::SimulationEntry> entries = mb::builtInSimulations();
    mb::SimulationDialog dialog(entries);
    auto *list = child<QListWidget>(&dialog, "simulationList");
    for (int i = 0; i < entries.size(); ++i) {
        if (entries.at(i).id == QLatin1String("loop101-step"))
            list->setCurrentRow(i);
    }
    // Tall enough for the whole list: no scroll bar in the picture.
    const int rows = list->sizeHintForRow(0) * list->count() + 2 * list->frameWidth();
    showOffDesktop(dialog, QSize(440, 330));
    dialog.resize(dialog.width(), dialog.height() + rows - list->viewport()->height() + 2);
    settle();
    save(dialog.grab(), out.filePath(QStringLiteral("load-simulation.png")));
}

void renderSimulator(const QDir &out)
{
    mbloop::LoopController controller(1);
    // Only tickFor() moves the simulated time, so that every run gives the same picture.
    for (QTimer *timer : controller.findChildren<QTimer *>())
        timer->stop();
    for (int i = 0; i < 130; ++i)
        controller.tickFor(0.5);
    mbloop::LoopWindow window(&controller);
    // No server is started (no port is opened); the status bar reads as in a lab.
    const QString server = QCoreApplication::translate("mbloop::main", "Modbus server on %1:%2")
                               .arg(QStringLiteral("127.0.0.1"))
                               .arg(1601);
    window.setServerStatus(
        QCoreApplication::translate("mbloop::LoopWindow", "%1, %n client(s)", nullptr, 1).arg(server));
    showOffDesktop(window, QSize(1000, 660));
    save(window.grab(), out.filePath(QStringLiteral("simulator.png")));
}

} // namespace

int main(int argc, char *argv[])
{
    // The same size on every PC: one pixel per unit and 96 dpi fonts, whatever the scaling.
    qunsetenv("QT_SCALE_FACTOR");
    qunsetenv("QT_SCREEN_SCALE_FACTORS");
    qputenv("QT_ENABLE_HIGHDPI_SCALING", "0");
    qputenv("QT_FONT_DPI", "96");

    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("ModbusControlDocPictures"));
    QCoreApplication::setApplicationName(QStringLiteral("Modbus Control"));
    QCoreApplication::setApplicationVersion(mb::versionString());

    QCommandLineParser parser;
    parser.addHelpOption();
    const QCommandLineOption outOption(QStringLiteral("out"), QStringLiteral("Folder of the pictures."),
                                       QStringLiteral("dir"));
    const QCommandLineOption langOption(QStringLiteral("lang"), QStringLiteral("Language: en or fr."),
                                        QStringLiteral("code"));
    const QCommandLineOption framesOption(
        QStringLiteral("frames"),
        QStringLiteral("Write the frames of the animation there."),
        QStringLiteral("dir"));
    parser.addOptions({outOption, langOption, framesOption});
    parser.process(app);
    const QString lang = parser.value(langOption);
    const QString framesDir = parser.value(framesOption);
    if ((lang != QLatin1String("en") && lang != QLatin1String("fr"))
        || (parser.value(outOption).isEmpty() && framesDir.isEmpty()))
        fail(QStringLiteral("usage: mc_doc_pictures --out <dir> --lang en|fr [--frames <dir>]"));
    for (const QString &dir : {parser.value(outOption), framesDir}) {
        if (!dir.isEmpty() && !QDir().mkpath(dir))
            fail(QStringLiteral("cannot create %1").arg(dir));
    }

    // Private settings and files: nothing of the user's is read or written.
    QTemporaryDir work;
    if (!work.isValid())
        fail(QStringLiteral("no temporary folder"));
    QStandardPaths::setTestModeEnabled(true);
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, work.path());

    OffDesktop offDesktop;
    app.installEventFilter(&offDesktop);

    // The look of the pictures does not follow the PC's theme, accent colour or font smoothing.
    QGuiApplication::styleHints()->setColorScheme(Qt::ColorScheme::Light);
    QFont font(QStringLiteral("Segoe UI"), 9);
    font.setStyleStrategy(QFont::NoSubpixelAntialias);
    QApplication::setFont(font);
    QPalette palette = QApplication::palette();
    const QColor accent(0, 95, 184); // the Windows default
    palette.setColor(QPalette::Highlight, accent);
    palette.setColor(QPalette::Accent, accent);
    QApplication::setPalette(palette);

    mb::registerMetaTypes();
    mb::installTranslators(lang);

    const QString recovery = work.filePath(QStringLiteral("recovery"));
    const QDir out(parser.value(outOption));
    if (!parser.value(outOption).isEmpty()) {
        Frames none{QString()};
        renderLab(out, none, recovery);
        renderLoadSimulation(out);
        renderSimulator(out);
    }
    if (!framesDir.isEmpty()) {
        Frames frames(framesDir);
        renderLab(out, frames, recovery);
    }
    if (app.devicePixelRatio() != 1.0)
        fail(QStringLiteral("the device pixel ratio is not 1"));
    return 0;
}
