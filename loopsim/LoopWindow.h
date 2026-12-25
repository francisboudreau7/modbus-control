#pragma once

#include "ProcessModel.h"
#include "ProcessSchematic.h"

#include <QHash>
#include <QList>
#include <QMainWindow>

#include <functional>

class QAction;
class QActionGroup;
class QCheckBox;
class QComboBox;
class QGraphicsItem;
class QGraphicsPathItem;
class QGraphicsRectItem;
class QGraphicsScene;
class QGraphicsSimpleTextItem;
class QGraphicsView;
class QLabel;
class QLineEdit;
class QMenu;
class QPushButton;
class QSlider;
class QStackedWidget;
class QTableWidget;
class TstLoopWindow;

namespace mbloop {

class Faceplate;
class FlowSchematic;
class LoopController;
struct PidSettings;
struct RelaySettings;
class SchematicView;
class TemperatureSchematic;

/// The ISA schematic of level loop 101 (QGraphicsScene, scales with the view; ISA-5.1-style
/// symbols drawn with QPainterPath, no images). Items (object names for tests are in brackets,
/// set with QGraphicsItem data(0) = name):
/// - TK-102 base tank (wide, bottom left, constant water) ["TK-102"]; P-101 pump: circle with an
///   inner triangle pointing downstream ["P-101"], label "P-101" and its speed "100 %";
/// - FCV-101: globe valve (two triangles tip to tip) with a diaphragm actuator (dome on a stem)
///   and "FC" under it; label "FCV-101" ["FCV-101"];
/// - TK-101: tall cylinder, water drawn from the bottom to the true level (animated), level
///   graduations 0/25/50/75/100 %, the overflow pipe leaving at 99 % ["TK-101"];
/// - HV-102 at the bottom outlet of TK-101: hand valve (two triangles, T handle) ["HV-102"] and
///   its labels "hv-title" ("HV-102") and "hv-value"; with the Pump outlet (LoopParams::outletMode)
///   P-102 is drawn instead: a pump circle with an inner triangle pointing down ["P-102"], labels
///   "p102-title" ("P-102") and "p102-value" ("150 L/min"); the items of the other device are
///   hidden (labelText() of a hidden label is empty);
/// - overflow line TK-101 -> TK-102 drawn in the "active" colour while LoopState::overflowing
///   ["overflow"];
/// - process lines solid 2 px with flow arrows; instrument signal lines dashed (electric signal,
///   ISA): LT-101 -> LIC-101 -> FCV-101;
/// - LT-101: field-mounted instrument bubble (circle, no line) at the bottom of TK-101 ["LT-101"];
///   LIC-101: panel-mounted bubble (circle with a horizontal line) ["LIC-101"];
/// - value labels (QGraphicsSimpleTextItem, names for tests): "lt-value" "52.3 %  12.37 mA";
///   "fcv-value" "OUT 50.0 %  12.00 mA" and "Position 48.7 %"; "hv-value" "50 % open";
///   "pump-value" "100 %"; "lic-value" "PV 52.3 %  SP 50.0 %  OUT 50.0 %".
/// - process data (shown only with setProcessDataVisible(true)) ["process-data"]: "Level 0.523 m",
///   "Qin 30.0 L/min", "Qhv 29.6 L/min", "Overflow 0.0 L/min", "Pump 1.00 bar", "Dead time 2.0 s".
/// Numbers: % with 1 decimal, mA with 2, L/min with 1, m with 3, bar with 2.
class SchematicView : public ProcessSchematic
{
    Q_OBJECT
public:
    explicit SchematicView(QWidget *parent = nullptr);
    /// Updates every value and the water level from the controller's state (level loop only).
    void refresh(const LoopController &controller) override;
    void setProcessDataVisible(bool visible) override;
    bool processDataVisible() const override;
    /// The text of the label named `name` (tests); empty when unknown or hidden.
    QString labelText(const QString &name) const override;
    QGraphicsView *view() const override;

private:
    friend class ::TstLoopWindow;
    // Implementation-defined; the private section may change freely.
    void build();
    QGraphicsView *m_view = nullptr;
    QGraphicsScene *m_scene = nullptr;
    bool m_processData = false;
    QHash<QString, QGraphicsSimpleTextItem *> m_labels;
    QGraphicsRectItem *m_water101 = nullptr;
    QGraphicsPathItem *m_overflow = nullptr;
    QGraphicsItem *m_processGroup = nullptr;
    QList<QGraphicsItem *> m_hvItems;   ///< HV-102 symbol (hidden with the Pump outlet)
    QList<QGraphicsItem *> m_p102Items; ///< P-102 symbol (shown with the Pump outlet only)
};

/// 1.4.2: the faceplate serves every loop: the title is ProcessModel::regulatorTag() ("LIC-101",
/// "FIC-201", "TIC-301"); PV and SP are shown in the engineering unit of measurement 0 with the
/// % in brackets for flow and temperature ("PV 101.3 L/min (50.6 %)"; the level loop is in %, as
/// before); "spEdit" takes the engineering unit for flow and temperature; OUT stays in %.
/// LIC-101 faceplate, like a panel controller in manual: title "LIC-101", "MAN" mode label, a
/// vertical PV bar (0..100 %) with the SP mark, values "PV 52.3 %", "SP 50.0 %", "OUT 50.0 %"
/// and the mA of PV and OUT; buttons "▲" / "▼" ("outUpButton", "outDownButton") change OUT by
/// 1 % (5 % with Shift), "outEdit" (QLineEdit, Enter applies a typed value 0..100), "spEdit"
/// likewise for SP. Out-of-range typed values are clamped.
/// v1.3.1: a mode button ("modeButton", text "MAN" in Manual / "AUTO" in Auto, amber / green)
/// switches LoopController::setAuto; in Auto the OUT buttons and "outEdit" are disabled (SP stays
/// editable). A "Tuning" section: "kpEdit", "tiEdit" (s), "tdEdit" (s) (QLineEdit, Enter applies,
/// clamped to PidSettings ranges) and "actionCombo" ("Reverse", "Direct") -> setPid.
/// Relay test: a "Relay test" toggle button ("relayButton", checked while LIC-101 is in Relay;
/// toggling calls LoopController::setRelayOn) and "relayDEdit" (d, 0..50 %) / "relayHEdit" (h,
/// 0..10 %) (QLineEdit, Enter applies, clamped) in the same style as the tuning fields. In Relay
/// the mode button reads "RELAY" (blue; clicking it returns to Manual) and, as in Auto, the OUT
/// buttons and "outEdit" are disabled.
class Faceplate : public QWidget
{
    Q_OBJECT
public:
    explicit Faceplate(LoopController *controller, QWidget *parent = nullptr);
    /// Shows the controller's current values (called on stateChanged()). A field with the keyboard
    /// focus keeps its typed text unless `refillFocused` (another loop or scenario was loaded).
    void refresh(bool refillFocused = false);

private:
    friend class ::TstLoopWindow;
    // Implementation-defined; the private section may change freely.
    bool eventFilter(QObject *watched, QEvent *event) override;
    void changeOut(double delta);
    void applyEdit(bool isOut);
    void applyMode(bool isAuto, bool isRelay = false);
    void applyRelay(QLineEdit *edit, double RelaySettings::*member, double max);
    void applyTuning(QLineEdit *edit, double PidSettings::*member, double max);
    void applyAction(int index);
    bool engineeringUnits() const; ///< flow and temperature show PV and SP in the measurement's unit
    LoopController *m_controller = nullptr;
    QLabel *m_title = nullptr;
    QWidget *m_bar = nullptr;
    QLabel *m_pvLabel = nullptr;
    QLabel *m_pvMaLabel = nullptr;
    QLabel *m_spLabel = nullptr;
    QLabel *m_outLabel = nullptr;
    QLabel *m_outMaLabel = nullptr;
    QPushButton *m_modeButton = nullptr;
    QPushButton *m_outUp = nullptr;
    QPushButton *m_outDown = nullptr;
    QLineEdit *m_outEdit = nullptr;
    QLineEdit *m_spEdit = nullptr;
    QLineEdit *m_kpEdit = nullptr;
    QLineEdit *m_tiEdit = nullptr;
    QLineEdit *m_tdEdit = nullptr;
    QComboBox *m_actionCombo = nullptr;
    QPushButton *m_relayButton = nullptr;
    QLineEdit *m_relayDEdit = nullptr;
    QLineEdit *m_relayHEdit = nullptr;
    Qt::KeyboardModifiers m_lastModifiers;
};

/// Main window "Modbus Loop Simulator — Level loop 101": centre SchematicView, right Faceplate,
/// bottom bar: "HV-102" slider ("hvSlider", 0..100 %; with the Pump outlet it is replaced by an
/// "Outlet pump flow (L/min)" slider "outletFlowSlider", 0..300, with its value label), "P-101 speed" slider ("pumpSlider"),
/// "Speed" combo ("speedCombo": ×1 ×2 ×5), "Pause"/"Run" toggle ("pauseButton"), simulation
/// time label "t = 123.4 s", "Show process data" check box ("processDataCheck"). Status bar:
/// "Modbus server on 127.0.0.1:1601, 1 client" (or the start error). File menu: "Open
/// scenario...", "Save scenario...", "Reset", "Quit"; Help: "About". The window refreshes at the
/// controller's stateChanged(). File dialogs go through seams (tests).
/// Modbus panel ("modbusPanel", a light framed group "Modbus TCP - connect Modbus Control
/// here" across the width under the schematic and faceplate; hidden by default, shown with the
/// "Show Modbus registers" check box "modbusCheck" in the bottom bar): "modbusConnLabel"
/// ("Server 127.0.0.1 : 1601   Unit 1 (any unit answered)  -  N client(s) connected", or
/// "Server not running: <error>" in red); "modbusTable" (QTableWidget, read-only, 7 rows PV / SP /
/// OUT, columns Signal, Register (1-based), Address (0-based), Type, Function codes, Access, Value;
/// the OUT Access cell reads "Read only (AUTO)" in Auto; Value = live PV/SP/OUT, 1 decimal);
/// "modbusNote" (word-wrapped hint). Rows 4-6 (relay test): coil 2 (CO 1), holding registers 5-6
/// (HR 4) d and 7-8 (HR 6) h, so the table has 7 rows. The OUT Access cell reads "Read only
/// (RELAY)" in Relay. Help > "Modbus registers..." ("modbusHelpAction") shows the
/// same table in a message box.
/// 1.4.2: "Loop" menu ("loopMenu", between File and Help) with three exclusive checkable actions
/// "Level loop 101" ("loopLevelAction"), "Flow loop 201" ("loopFlowAction"), "Temperature loop
/// 301" ("loopTemperatureAction"); choosing another loop asks "Switch to <title>? The current
/// loop's settings and state are lost (save a scenario first to keep them)." (question seam) and
/// then calls LoopController::setProcess. The title becomes "Modbus Loop Simulator — <title>". The
/// centre shows the schematic of the running process (a QStackedWidget with SchematicView,
/// FlowSchematic and TemperatureSchematic). The bottom bar of flow and temperature is generated
/// from the ParamSpecs with inWindow (a slider with its label and value per number, a combo per
/// choice; object names from ParamSpec::objectName or "param-" + key) and calls
/// LoopController::setParam; the level loop keeps its 1.4.1 bottom bar. The Modbus panel and
/// Help > Modbus registers list PV, SP, OUT, A/M, relay, d, h, the valve position (input
/// registers 3-4) and the enabled disturbances (holding registers 9-14, with their names and
/// units) of the running process.
class LoopWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit LoopWindow(LoopController *controller, QWidget *parent = nullptr);

    /// The level schematic (always exists; shown only while the level loop runs).
    SchematicView *schematic() const;
    /// 1.4.2: the schematic of the running process.
    ProcessSchematic *currentSchematic() const;
    Faceplate *faceplate() const;
    /// Status text of the server (set by main after LoopController::startServer). While the
    /// controller's server is running ", N client(s)" is appended; when it is not running (failed
    /// start) the text, the error, is shown alone.
    void setServerStatus(const QString &text);

private:
    friend class ::TstLoopWindow;
    // Implementation-defined; the private section may change freely.
    void refresh();
    void syncControls();
    void openScenario();
    void buildModbusPanel(QWidget *parent);
    void showModbusHelp();
    void saveScenario();
    void onProcessChanged();  ///< process switched: stack page, bottom bar, Modbus rows, title
    void buildParamBar();     ///< bottom bar generated from the process's ParamSpecs
    void syncParamBar();      ///< generated controls follow the process settings
    void fillModbusRows();    ///< Modbus table rows of the running process
    void requestProcess(ProcessKind kind); ///< asks (question seam), then switches
    LoopController *m_controller = nullptr;
    struct ParamControl {
        ParamSpec spec;
        QSlider *slider = nullptr;
        QComboBox *combo = nullptr;
        QLabel *value = nullptr;
    };
    QWidget *m_levelBar = nullptr;  ///< the 1.4.1 bottom bar controls (level loop)
    QWidget *m_paramBar = nullptr;  ///< generated controls (flow, temperature)
    QList<ParamControl> m_paramControls;
    QList<ParamSpec> m_disturbanceRows; ///< disturbances listed in the Modbus table, by slot
    QStackedWidget *m_stack = nullptr;
    FlowSchematic *m_flowSchematic = nullptr;
    TemperatureSchematic *m_temperatureSchematic = nullptr;
    QMenu *m_loopMenu = nullptr;
    QActionGroup *m_loopGroup = nullptr;
    QAction *m_loopActions[3] = {nullptr, nullptr, nullptr};
    QSlider *m_hvSlider = nullptr;
    QLabel *m_outletLabel = nullptr;
    QSlider *m_outletFlowSlider = nullptr;
    QLabel *m_outletFlowValue = nullptr;
    QSlider *m_pumpSlider = nullptr;
    QLabel *m_hvValue = nullptr;
    QLabel *m_pumpValue = nullptr;
    QComboBox *m_speedCombo = nullptr;
    QPushButton *m_pauseButton = nullptr;
    QLabel *m_timeLabel = nullptr;
    QCheckBox *m_processDataCheck = nullptr;
    QCheckBox *m_modbusCheck = nullptr;
    QString m_serverStatus;
    QWidget *m_modbusPanel = nullptr;
    QLabel *m_modbusConn = nullptr;
    QTableWidget *m_modbusTable = nullptr;
    QLabel *m_modbusNote = nullptr;
    SchematicView *m_schematic = nullptr;
    Faceplate *m_faceplate = nullptr;
    std::function<QString(const QString &caption)> m_openFileName;
    std::function<QString(const QString &caption)> m_saveFileName;
    std::function<void(const QString &title, const QString &text)> m_warning;
    /// Yes/No question (loop switch); true = yes.
    std::function<bool(const QString &title, const QString &text)> m_question;
};

} // namespace mbloop
