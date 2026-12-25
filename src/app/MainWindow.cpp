#include "MainWindow.h"

#include "AnalysisPanel.h"
#include "ConnectionBar.h"
#include "CursorPanel.h"
#include "Language.h"
#include "PortableSettings.h"
#include "QuickWritePanel.h"
#include "TagTableModel.h"
#include "TagTableWidget.h"
#include "TracePanel.h"
#include "TrendPlot.h"
#include "WriteLogPanel.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCloseEvent>
#include <QDir>
#include <QDockWidget>
#include <QKeySequence>
#include <QLabel>
#include <QLocale>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QSettings>
#include <QStatusBar>
#include <QToolBar>

namespace mb {

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , m_connectionBar(new ConnectionBar(this))
    , m_tagModel(new TagTableModel(this))
    , m_tagTable(new TagTableWidget(m_tagModel, this))
    , m_trendPlot(new TrendPlot(this))
    , m_cursorPanel(new CursorPanel(this))
    , m_analysisPanel(new AnalysisPanel(this))
    , m_connectionLabel(new QLabel(this))
    , m_lockLabel(new QLabel(this))
    , m_writeLogPanel(new WriteLogPanel(this))
{
    setCentralWidget(m_trendPlot);
    m_analysisPanel->setPlot(m_trendPlot);
    resize(1200, 800);

    // Toolbar
    auto *connectionToolBar = addToolBar(tr("Connection"));
    connectionToolBar->setObjectName(QStringLiteral("connectionToolBar"));
    connectionToolBar->setMovable(false);
    connectionToolBar->addWidget(m_connectionBar);

    // Docks
    const QDockWidget::DockWidgetFeatures dockFeatures = QDockWidget::DockWidgetClosable
        | QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable;

    auto *tagsDock = new QDockWidget(tr("Tags"), this);
    tagsDock->setObjectName(QStringLiteral("tagsDock"));
    tagsDock->setFeatures(dockFeatures);
    tagsDock->setWidget(m_tagTable);
    addDockWidget(Qt::BottomDockWidgetArea, tagsDock);

    auto *writeLogDock = new QDockWidget(tr("Write log"), this);
    writeLogDock->setObjectName(QStringLiteral("writeLogDock"));
    writeLogDock->setFeatures(dockFeatures);
    writeLogDock->setWidget(m_writeLogPanel);
    addDockWidget(Qt::BottomDockWidgetArea, writeLogDock);
    tabifyDockWidget(tagsDock, writeLogDock);

    m_tracePanel = new TracePanel(this);
    auto *traceDock = new QDockWidget(tr("Communication"), this);
    traceDock->setObjectName(QStringLiteral("traceDock"));
    traceDock->setFeatures(dockFeatures);
    traceDock->setWidget(m_tracePanel);
    addDockWidget(Qt::BottomDockWidgetArea, traceDock);
    tabifyDockWidget(writeLogDock, traceDock);
    traceDock->hide();
    tagsDock->raise();

    auto *cursorsDock = new QDockWidget(tr("Cursors"), this);
    cursorsDock->setObjectName(QStringLiteral("cursorsDock"));
    cursorsDock->setFeatures(dockFeatures);
    cursorsDock->setWidget(m_cursorPanel);
    addDockWidget(Qt::RightDockWidgetArea, cursorsDock);

    m_quickWritePanel = new QuickWritePanel(m_tagModel, this);
    auto *quickDock = new QDockWidget(tr("Quick write"), this);
    quickDock->setObjectName(QStringLiteral("quickWriteDock"));
    quickDock->setFeatures(dockFeatures);
    quickDock->setWidget(m_quickWritePanel);
    addDockWidget(Qt::RightDockWidgetArea, quickDock);
    tabifyDockWidget(cursorsDock, quickDock);

    // AnalysisPanel scrolls by itself: no outer scroll area (two nested ones fight for the wheel).
    auto *analysisDock = new QDockWidget(tr("Analysis"), this);
    analysisDock->setObjectName(QStringLiteral("analysisDock"));
    analysisDock->setFeatures(dockFeatures);
    analysisDock->setWidget(m_analysisPanel);
    addDockWidget(Qt::RightDockWidgetArea, analysisDock);
    tabifyDockWidget(quickDock, analysisDock);

    // The panel's setpoint options and table get their own tab.
    auto *setpointsDock = new QDockWidget(tr("Setpoints"), this);
    setpointsDock->setObjectName(QStringLiteral("setpointsDock"));
    setpointsDock->setFeatures(dockFeatures);
    setpointsDock->setWidget(m_analysisPanel->setpointsPage());
    m_analysisPanel->setpointsPage()->show();
    addDockWidget(Qt::RightDockWidgetArea, setpointsDock);
    tabifyDockWidget(analysisDock, setpointsDock);
    m_analysisDock = analysisDock;
    cursorsDock->raise();

    // File menu
    auto *fileMenu = menuBar()->addMenu(tr("&File"));
    m_actions.newProject = fileMenu->addAction(tr("&New"));
    m_actions.newProject->setShortcut(QKeySequence::New);
    m_actions.openProject = fileMenu->addAction(tr("&Open..."));
    m_actions.openProject->setShortcut(QKeySequence::Open);
    m_actions.openExample = fileMenu->addAction(tr("Open e&xample..."));
    m_actions.recentMenu = fileMenu->addMenu(tr("Open &recent"));
    m_actions.recentMenu->setToolTipsVisible(true);
    m_actions.recentMenu->setEnabled(false);
    m_actions.saveProject = fileMenu->addAction(tr("&Save"));
    m_actions.saveProject->setShortcut(QKeySequence::Save);
    m_actions.saveProjectAs = fileMenu->addAction(tr("Save &As..."));
    m_actions.saveProjectAs->setShortcut(QKeySequence::SaveAs);
    m_actions.saveSession = fileMenu->addAction(tr("Save &session..."));
    m_actions.openSession = fileMenu->addAction(tr("Open s&ession..."));
    fileMenu->addSeparator();
    m_actions.quit = fileMenu->addAction(tr("&Quit"));
    m_actions.quit->setShortcut(QKeySequence::Quit);
    connect(m_actions.quit, &QAction::triggered, this, &QWidget::close);

    // Export menu
    auto *exportMenu = menuBar()->addMenu(tr("&Export"));
    m_actions.exportImage = exportMenu->addAction(tr("Graph &image..."));
    m_actions.exportImage->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_E));
    m_actions.exportCsv = exportMenu->addAction(tr("&Data (CSV)..."));
    m_actions.exportCsv->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_E));
    m_actions.exportAnalysisCsv = exportMenu->addAction(tr("Analysis &results (CSV)..."));
    m_actions.exportAnalysisCsv->setEnabled(false);
    m_actions.exportLabReport = exportMenu->addAction(tr("&Lab report (PDF)..."));

    // View menu
    auto *viewMenu = menuBar()->addMenu(tr("&View"));
    viewMenu->addAction(tagsDock->toggleViewAction());
    viewMenu->addAction(cursorsDock->toggleViewAction());
    viewMenu->addAction(quickDock->toggleViewAction());
    viewMenu->addAction(analysisDock->toggleViewAction());
    viewMenu->addAction(setpointsDock->toggleViewAction());
    viewMenu->addAction(writeLogDock->toggleViewAction());
    viewMenu->addAction(traceDock->toggleViewAction());

    // Simulation menu
    auto *simulationMenu = menuBar()->addMenu(tr("&Simulation"));
    m_actions.loadSimulation = simulationMenu->addAction(tr("&Load simulation..."));

    // Tools menu
    auto *toolsMenu = menuBar()->addMenu(tr("&Tools"));
    m_actions.exploreRegisters = toolsMenu->addAction(tr("&Explore registers..."));

    // Options menu
    auto *optionsMenu = menuBar()->addMenu(tr("&Options"));
    m_actions.oneBasedAddresses = optionsMenu->addAction(tr("Use &1-based register numbers"));
    m_actions.oneBasedAddresses->setCheckable(true);
    m_actions.oneBasedAddresses->setToolTip(
        tr("Show and enter register numbers as printed in device manuals (first register = 1)"));
    m_actions.confirmQuickWrites = optionsMenu->addAction(tr("Confirm &quick writes"));
    m_actions.confirmQuickWrites->setCheckable(true);
    m_actions.confirmQuickWrites->setChecked(true);
    optionsMenu->addSeparator();
    m_actions.lockTags = optionsMenu->addAction(tr("&Lock tag configuration"));
    m_actions.lockTags->setCheckable(true);
    m_actions.lockTags->setToolTip(
        tr("Prevent changes to tags, registers and write limits (saved in the project)"));
    optionsMenu->addSeparator();
    auto *languageMenu = optionsMenu->addMenu(tr("La&nguage"));
    auto *languageGroup = new QActionGroup(this);
    m_actions.languageSystem = languageMenu->addAction(tr("&System language"));
    // Language names are written in their own language, never translated.
    m_actions.languageEnglish = languageMenu->addAction(QStringLiteral("English"));
    m_actions.languageFrench = languageMenu->addAction(QStringLiteral("Français"));
    const std::pair<QAction *, UiLanguage> languages[] = {{m_actions.languageSystem, UiLanguage::System},
                                                          {m_actions.languageEnglish, UiLanguage::English},
                                                          {m_actions.languageFrench, UiLanguage::French}};
    const UiLanguage savedLanguage = readUiLanguage(QSettings());
    for (const auto &[action, language] : languages) {
        action->setCheckable(true);
        action->setChecked(language == savedLanguage);
        languageGroup->addAction(action);
        connect(action, &QAction::triggered, this, [this, language] {
            QSettings settings;
            writeUiLanguage(settings, language);
            if (resolveLanguage(language, QLocale::system().uiLanguages()) != currentLanguage())
                QMessageBox::information(this, tr("Language"),
                                         tr("The new language applies the next time Modbus Control starts."));
        });
    }

    // Help menu
    auto *helpMenu = menuBar()->addMenu(tr("&Help"));
    m_actions.quickStart = helpMenu->addAction(tr("&Quick Start"));
    m_actions.userGuide = helpMenu->addAction(tr("&User Guide"));
    helpMenu->addSeparator();
    m_actions.about = helpMenu->addAction(tr("&About"));
    connect(m_actions.about, &QAction::triggered, this, [this] {
        const QString name = QApplication::applicationName().isEmpty()
            ? tr("Modbus Control")
            : QApplication::applicationName();
        QString text = tr("<b>%1</b> %2<br><br>Built with Qt, Qwt and libmodbus")
                           .arg(name, QApplication::applicationVersion());
        const QString portableDir = portableSettingsDir();
        if (!portableDir.isEmpty()) {
            text += QStringLiteral("<br><br>")
                + tr("Portable copy: settings are saved in %1")
                      .arg(QDir::toNativeSeparators(portableDir).toHtmlEscaped());
        }
        QMessageBox::about(this, tr("About %1").arg(name), text);
    });

    // Status bar
    m_lockLabel->setObjectName(QStringLiteral("lockLabel"));
    m_lockLabel->setText(QStringLiteral("<b>%1</b>").arg(tr("Tags locked")));
    m_lockLabel->setToolTip(tr("The tag configuration is locked (Options > Lock tag configuration)"));
    m_lockLabel->hide();
    statusBar()->addPermanentWidget(m_lockLabel);
    m_connectionLabel->setObjectName(QStringLiteral("connectionLabel"));
    statusBar()->addPermanentWidget(m_connectionLabel);
    setConnectionStatus(ConnectionState::Disconnected, QString());

    // Restore geometry and dock state
    QSettings settings;
    restoreGeometry(settings.value(QStringLiteral("mainWindow/geometry")).toByteArray());
    // A state saved before v1.2.6 does not know the Analysis dock: Qt leaves such a dock where
    // it was created (tabified with Cursors and Quick write, visible).
    restoreState(settings.value(QStringLiteral("mainWindow/state")).toByteArray());
}

MainWindow::~MainWindow()
{
    // The panel drives the Setpoints page (in another dock): delete it while the page still exists.
    delete m_analysisDock;
}
ConnectionBar *MainWindow::connectionBar() const { return m_connectionBar; }
TagTableModel *MainWindow::tagModel() const { return m_tagModel; }
TagTableWidget *MainWindow::tagTable() const { return m_tagTable; }
TrendPlot *MainWindow::trendPlot() const { return m_trendPlot; }
CursorPanel *MainWindow::cursorPanel() const { return m_cursorPanel; }
const MainWindow::Actions &MainWindow::actions() const { return m_actions; }
AnalysisPanel *MainWindow::analysisPanel() const { return m_analysisPanel; }
QuickWritePanel *MainWindow::quickWritePanel() const { return m_quickWritePanel; }
WriteLogPanel *MainWindow::writeLogPanel() const { return m_writeLogPanel; }
TracePanel *MainWindow::tracePanel() const { return m_tracePanel; }

void MainWindow::setTagsLocked(bool locked)
{
    m_lockLabel->setVisible(locked);
}

QString MainWindow::stateText(ConnectionState state)
{
    switch (state) {
    case ConnectionState::Disconnected: return tr("Disconnected");
    case ConnectionState::Connecting: return tr("Connecting");
    case ConnectionState::Connected: return tr("Connected");
    case ConnectionState::Reconnecting: return tr("Reconnecting");
    }
    return {};
}

void MainWindow::setConnectionStatus(ConnectionState state, const QString &detail)
{
    // The worker's details already read as a sentence ("Connected to ..."), so they replace
    // the bare state name instead of being appended to it.
    m_connectionLabel->setText(detail.isEmpty() ? stateText(state) : detail);
}

void MainWindow::showStatusMessage(const QString &text, int timeoutMs)
{
    statusBar()->showMessage(text, timeoutMs);
}

void MainWindow::setDocumentTitle(const QString &name, bool modified)
{
    setWindowTitle(name + QStringLiteral("[*] — Modbus Control"));
    setWindowModified(modified);
}

void MainWindow::setCloseHandler(std::function<bool()> handler) { m_closeHandler = std::move(handler); }

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (m_closeHandler && !m_closeHandler()) {
        event->ignore();
        return;
    }
    QSettings settings;
    settings.setValue(QStringLiteral("mainWindow/geometry"), saveGeometry());
    settings.setValue(QStringLiteral("mainWindow/state"), saveState());
    event->accept();
}

} // namespace mb
