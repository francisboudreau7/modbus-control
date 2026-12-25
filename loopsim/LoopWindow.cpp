#include "LoopWindow.h"

#include "FlowSchematic.h"
#include "LoopController.h"
#include "TemperatureSchematic.h"

#include "NumberText.h"
#include "PortableSettings.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QGraphicsEllipseItem>
#include <QGraphicsItemGroup>
#include <QGraphicsLineItem>
#include <QGraphicsPathItem>
#include <QGraphicsPolygonItem>
#include <QGraphicsRectItem>
#include <QGraphicsScene>
#include <QGraphicsSimpleTextItem>
#include <QGraphicsView>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QResizeEvent>
#include <QSignalBlocker>
#include <QSlider>
#include <QStackedWidget>
#include <QStatusBar>
#include <QHeaderView>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace mbloop {

namespace {

constexpr double kSceneW = 1040.0;
constexpr double kSceneH = 650.0;

// TK-101 geometry (scene units).
constexpr double kTkLeft = 710.0;
constexpr double kTkRight = 890.0;
constexpr double kTkTop = 140.0;
constexpr double kTkBottom = 480.0;
constexpr double kTkCx = (kTkLeft + kTkRight) / 2.0;
// TK-102 geometry.
constexpr double kBaseTop = 560.0;
constexpr double kBaseBottom = 620.0;
constexpr double kBaseWaterTop = 578.0;

const QColor kInk(35, 45, 60);
const QColor kWater(70, 150, 220);
const QColor kWaterDark(25, 100, 190);
const QColor kSignal(40, 90, 150);

QString pct1(double v) { return QString::number(v, 'f', 1); }
QString ma2(double pct) { return QString::number(percentToMa(pct), 'f', 2); }

/// QGraphicsView that always shows the whole scene.
class FitView : public QGraphicsView
{
public:
    using QGraphicsView::QGraphicsView;

protected:
    void resizeEvent(QResizeEvent *event) override
    {
        QGraphicsView::resizeEvent(event);
        fitInView(sceneRect(), Qt::KeepAspectRatio);
    }
    void showEvent(QShowEvent *event) override
    {
        QGraphicsView::showEvent(event);
        fitInView(sceneRect(), Qt::KeepAspectRatio);
    }
};

/// Vertical PV bar 0..100 % with a SP mark, for the faceplate.
class PvBar : public QWidget
{
public:
    explicit PvBar(QWidget *parent = nullptr) : QWidget(parent)
    {
        setMinimumSize(66, 150); // room for "100" on the scale
    }
    void setValues(double pv, double sp)
    {
        m_pv = pv;
        m_sp = sp;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF bar(18, 8, 20, height() - 16.0);
        p.setPen(QPen(QColor(90, 100, 110), 1));
        p.setBrush(QColor(12, 16, 20));
        p.drawRect(bar);
        const double h = bar.height() * std::clamp(m_pv, 0.0, 100.0) / 100.0;
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(60, 220, 120));
        p.drawRect(QRectF(bar.left() + 1, bar.bottom() - h, bar.width() - 1, h));
        p.setPen(QColor(150, 160, 170));
        QFont f = font();
        f.setPixelSize(9);
        p.setFont(f);
        for (int i = 0; i <= 4; ++i) {
            const double y = bar.bottom() - bar.height() * i / 4.0;
            p.drawLine(QPointF(bar.right(), y), QPointF(bar.right() + 4, y));
            p.drawText(QRectF(bar.right() + 5, y - 6, 22, 12), Qt::AlignLeft | Qt::AlignVCenter,
                       QString::number(i * 25));
        }
        // SP marker: triangle on the left pointing at the bar, line across.
        const double ys = bar.bottom() - bar.height() * std::clamp(m_sp, 0.0, 100.0) / 100.0;
        p.setPen(QPen(QColor(255, 170, 40), 2));
        p.drawLine(QPointF(bar.left(), ys), QPointF(bar.right(), ys));
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(255, 170, 40));
        p.drawPolygon(QPolygonF({QPointF(bar.left() - 12, ys - 6), QPointF(bar.left() - 12, ys + 6),
                                 QPointF(bar.left() - 1, ys)}));
    }

private:
    double m_pv = 0.0;
    double m_sp = 0.0;
};

QLabel *panelLabel(const QString &name, QWidget *parent, int px = 15, bool bright = true)
{
    auto *l = new QLabel(parent);
    l->setObjectName(name);
    l->setStyleSheet(QStringLiteral("color: %1; font: bold %2px 'Consolas';")
                         .arg(bright ? QStringLiteral("#6dfc9a") : QStringLiteral("#9aa7b3"))
                         .arg(px));
    return l;
}

} // namespace

// ---------------------------------------------------------------------------------------------
// SchematicView
// ---------------------------------------------------------------------------------------------

SchematicView::SchematicView(QWidget *parent) : ProcessSchematic(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    m_scene = new QGraphicsScene(this);
    m_scene->setSceneRect(0, 0, kSceneW, kSceneH);
    m_view = new FitView(m_scene, this);
    m_view->setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
    m_view->setBackgroundBrush(QColor(246, 248, 250));
    m_view->setFrameShape(QFrame::NoFrame);
    m_view->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_view->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_view->setMinimumSize(320, 200);
    layout->addWidget(m_view);
    build();
}

void SchematicView::build()
{
    const QPen pipePen(kInk, 2, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin);
    const QPen signalPen(kSignal, 1.5, Qt::DashLine);

    auto text = [this](const QString &s, double x, double y, int px, bool bold = false,
                       const QString &name = QString()) {
        auto *t = m_scene->addSimpleText(s);
        QFont f(QStringLiteral("Segoe UI"));
        f.setPixelSize(px);
        f.setBold(bold);
        t->setFont(f);
        t->setBrush(kInk);
        t->setPos(x, y);
        t->setZValue(10);
        if (!name.isEmpty()) {
            t->setData(0, name);
            m_labels.insert(name, t);
        }
        return t;
    };
    auto pipe = [&](std::initializer_list<QPointF> pts, const QPen &pen) {
        QPainterPath path;
        bool first = true;
        for (const QPointF &pt : pts) {
            if (first) {
                path.moveTo(pt);
                first = false;
            } else {
                path.lineTo(pt);
            }
        }
        auto *item = m_scene->addPath(path, pen);
        item->setZValue(2);
        return item;
    };
    auto arrow = [&](QPointF c, QPointF dir, const QColor &col = kInk) {
        const double len = std::hypot(dir.x(), dir.y());
        const QPointF d(dir.x() / len, dir.y() / len);
        const QPointF n(-d.y(), d.x());
        QPolygonF poly;
        poly << c + d * 7.0 << c - d * 5.0 + n * 5.0 << c - d * 5.0 - n * 5.0;
        auto *a = m_scene->addPolygon(poly, Qt::NoPen, col);
        a->setZValue(3);
        return a;
    };
    auto bubble = [&](double cx, double cy, const QString &l1, const QString &l2, bool panel,
                      const QString &name) {
        auto *c = m_scene->addEllipse(cx - 26, cy - 26, 52, 52, QPen(kInk, 1.8), QColor(255, 255, 255));
        c->setData(0, name);
        c->setZValue(4);
        if (panel) {
            auto *ln = m_scene->addLine(cx - 26, cy, cx + 26, cy, QPen(kInk, 1.8));
            ln->setZValue(5);
        }
        auto *t1 = text(l1, 0, 0, 14, true);
        t1->setPos(cx - t1->boundingRect().width() / 2.0, cy - 3 - t1->boundingRect().height() + 1);
        auto *t2 = text(l2, 0, 0, 14, true);
        t2->setPos(cx - t2->boundingRect().width() / 2.0, cy + 2);
        t1->setZValue(6);
        t2->setZValue(6);
        return c;
    };

    // --- TK-102 base tank: open top U shape, constant water ---------------------------------
    auto *baseWater = m_scene->addRect(QRectF(40, kBaseWaterTop, 900, kBaseBottom - kBaseWaterTop),
                                       Qt::NoPen, QColor(kWater.red(), kWater.green(), kWater.blue(), 150));
    baseWater->setZValue(0);
    QPainterPath base;
    base.moveTo(40, kBaseTop);
    base.lineTo(40, kBaseBottom);
    base.lineTo(940, kBaseBottom);
    base.lineTo(940, kBaseTop);
    auto *baseItem = m_scene->addPath(base, QPen(kInk, 3, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin));
    baseItem->setData(0, QStringLiteral("TK-102"));
    baseItem->setZValue(1);
    text(QStringLiteral("TK-102"), 820, 590, 14, true);
    text(tr("Base tank"), 122, 590, 11); // right of the suction pipe

    // --- Process lines ----------------------------------------------------------------------
    pipe({{110, 610}, {110, 492}}, pipePen);                         // suction
    pipe({{132, 470}, {240, 470}, {240, 110}, {338, 110}}, pipePen); // pump -> FCV
    pipe({{382, 110}, {kTkCx, 110}, {kTkCx, kTkTop}}, pipePen);       // FCV -> TK-101
    pipe({{kTkCx, kTkBottom}, {kTkCx, 511}}, pipePen);                // outlet -> HV
    pipe({{kTkCx, 539}, {kTkCx, kBaseWaterTop}}, pipePen);            // HV -> TK-102
    arrow({110, 545}, {0, -1});
    arrow({190, 470}, {1, 0});
    arrow({240, 290}, {0, -1});
    arrow({560, 110}, {1, 0});
    arrow({kTkCx, 126}, {0, 1});
    arrow({kTkCx, 496}, {0, 1});
    arrow({kTkCx, 558}, {0, 1});

    // Overflow line (highlighted while overflowing).
    {
        QPainterPath ov;
        ov.moveTo(kTkLeft, 143.6);
        ov.lineTo(640, 143.6);
        ov.lineTo(640, kBaseWaterTop);
        m_overflow = m_scene->addPath(ov, pipePen);
        m_overflow->setData(0, QStringLiteral("overflow"));
        m_overflow->setData(1, false);
        m_overflow->setZValue(2);
        arrow({670, 143.6}, {-1, 0});
        arrow({640, 360}, {0, 1});
        text(tr("overflow"), 648, 300, 11);
    }

    // --- P-101 pump -------------------------------------------------------------------------
    {
        auto *c = m_scene->addEllipse(88, 448, 44, 44, QPen(kInk, 2), QColor(255, 255, 255));
        c->setData(0, QStringLiteral("P-101"));
        c->setZValue(4);
        auto *tri = m_scene->addPolygon(QPolygonF({QPointF(100, 456), QPointF(100, 484), QPointF(126, 470)}),
                                        QPen(kInk, 1.5), kInk);
        tri->setZValue(5);
        text(QStringLiteral("P-101"), 62, 418, 14, true);
        text(QString(), 124, 500, 12, false, QStringLiteral("pump-value"));
    }

    // --- FCV-101 ---------------------------------------------------------------------------
    {
        const double x = 360.0;
        const double y = 110.0;
        QPainterPath body;
        body.addPolygon(QPolygonF({QPointF(x - 22, y - 14), QPointF(x, y), QPointF(x - 22, y + 14),
                                   QPointF(x - 22, y - 14)}));
        body.addPolygon(QPolygonF({QPointF(x + 22, y - 14), QPointF(x, y), QPointF(x + 22, y + 14),
                                   QPointF(x + 22, y - 14)}));
        auto *b = m_scene->addPath(body, QPen(kInk, 2), QColor(255, 255, 255));
        b->setData(0, QStringLiteral("FCV-101"));
        b->setZValue(4);
        auto *stem = m_scene->addLine(x, y, x, y - 20, QPen(kInk, 2));
        stem->setZValue(3);
        QPainterPath dome;
        dome.moveTo(x - 20, y - 20);
        dome.arcTo(QRectF(x - 20, y - 20 - 20, 40, 40), 180, -180);
        dome.closeSubpath();
        auto *d = m_scene->addPath(dome, QPen(kInk, 2), QColor(255, 255, 255));
        d->setZValue(4);
        text(QStringLiteral("FC"), x - 9, y + 17, 13, true);
        text(QStringLiteral("FCV-101"), 262, 66, 14, true);
        text(QString(), 300, 150, 12, false, QStringLiteral("fcv-value"));
    }

    // --- TK-101 -----------------------------------------------------------------------------
    {
        m_water101 = m_scene->addRect(QRectF(kTkLeft, kTkBottom, kTkRight - kTkLeft, 0), Qt::NoPen,
                                      QColor(kWater.red(), kWater.green(), kWater.blue(), 170));
        m_water101->setZValue(0.5);
        QPainterPath tankPath;
        tankPath.addRoundedRect(QRectF(kTkLeft, kTkTop, kTkRight - kTkLeft, kTkBottom - kTkTop), 6, 6);
        auto *tank = m_scene->addPath(tankPath, QPen(kInk, 3), Qt::NoBrush);
        tank->setData(0, QStringLiteral("TK-101"));
        tank->setZValue(1);
        for (int i = 0; i <= 4; ++i) {
            const double y = kTkBottom - (kTkBottom - kTkTop) * i / 4.0;
            auto *tick = m_scene->addLine(kTkLeft + 1.5, y, kTkLeft + 14, y, QPen(kInk, 1.2));
            tick->setZValue(3);
            auto *t = text(QStringLiteral("%1 %").arg(i * 25), kTkLeft + 18, y - 8, 11);
            if (i == 4) {
                t->setY(y + 1); // keep clear of the overflow nozzle just above
            } else if (i == 0) {
                t->setY(y - 17);
            }
        }
        text(QStringLiteral("TK-101"), kTkCx + 14, kTkTop + 8, 14, true);
        // Pressure tap and LT-101.
        pipe({{kTkRight, 470}, {934, 470}}, pipePen);
        auto *lt = bubble(960, 470, QStringLiteral("LT"), QStringLiteral("101"), false,
                          QStringLiteral("LT-101"));
        lt->setZValue(4);
        text(QString(), 905, 502, 12, false, QStringLiteral("lt-value"));
    }

    // --- HV-102 -----------------------------------------------------------------------------
    {
        const double x = kTkCx;
        const double y = 525.0;
        QPainterPath body;
        body.addPolygon(QPolygonF({QPointF(x - 12, y - 14), QPointF(x, y), QPointF(x + 12, y - 14),
                                   QPointF(x - 12, y - 14)}));
        body.addPolygon(QPolygonF({QPointF(x - 12, y + 14), QPointF(x, y), QPointF(x + 12, y + 14),
                                   QPointF(x - 12, y + 14)}));
        auto *b = m_scene->addPath(body, QPen(kInk, 2), QColor(255, 255, 255));
        b->setData(0, QStringLiteral("HV-102"));
        b->setZValue(4);
        // T handle on the left.
        auto *stem = m_scene->addLine(x, y, x - 22, y, QPen(kInk, 2));
        stem->setZValue(3);
        auto *bar = m_scene->addLine(x - 22, y - 9, x - 22, y + 9, QPen(kInk, 3));
        bar->setZValue(3);
        m_hvItems << b << stem << bar
                  << text(QStringLiteral("HV-102"), kTkCx - 100, y - 24, 14, true, QStringLiteral("hv-title"))
                  << text(QString(), kTkCx - 100, y - 6, 12, false, QStringLiteral("hv-value"));

        // P-102 (Pump outlet): a pump circle with an inner triangle pointing downstream (down).
        auto *c = m_scene->addEllipse(x - 18, y - 18, 36, 36, QPen(kInk, 2), QColor(255, 255, 255));
        c->setData(0, QStringLiteral("P-102"));
        c->setZValue(4);
        auto *tri = m_scene->addPolygon(
            QPolygonF({QPointF(x - 9, y - 9), QPointF(x + 9, y - 9), QPointF(x, y + 11)}),
            QPen(kInk, 1.5), kInk);
        tri->setZValue(5);
        m_p102Items << c << tri
                    << text(QStringLiteral("P-102"), kTkCx - 100, y - 24, 14, true, QStringLiteral("p102-title"))
                    << text(QString(), kTkCx - 100, y - 6, 12, false, QStringLiteral("p102-value"));
        for (QGraphicsItem *item : std::as_const(m_p102Items))
            item->setVisible(false);
    }

    // --- LIC-101 and signal lines -----------------------------------------------------------
    {
        auto *lic = bubble(620, 45, QStringLiteral("LIC"), QStringLiteral("101"), true,
                           QStringLiteral("LIC-101"));
        lic->setZValue(4);
        text(QString(), 500, 76, 12, false, QStringLiteral("lic-value"));
        // Dashed electric signals: LT-101 -> LIC-101 -> FCV-101 actuator.
        pipe({{960, 444}, {960, 45}, {646, 45}}, signalPen);
        pipe({{594, 45}, {360, 45}, {360, 70}}, signalPen);
        arrow({960, 250}, {0, -1}, kSignal);
        arrow({800, 45}, {-1, 0}, kSignal);
        arrow({480, 45}, {-1, 0}, kSignal);
        arrow({360, 62}, {0, 1}, kSignal);
    }

    // --- Process data (hidden by default) ---------------------------------------------------
    {
        auto *group = new QGraphicsItemGroup;
        m_scene->addItem(group);
        group->setData(0, QStringLiteral("process-data"));
        auto *bg = new QGraphicsRectItem(-8, -6, 188, 126);
        bg->setBrush(QColor(255, 255, 255, 230));
        bg->setPen(QPen(QColor(150, 160, 175), 1));
        group->addToGroup(bg);
        auto *t = text(QString(), 0, 0, 12, false, QStringLiteral("process-data"));
        t->setData(0, QStringLiteral("process-data"));
        group->addToGroup(t);
        group->setPos(290, 232);
        group->setZValue(8);
        group->setVisible(false);
        m_processGroup = group;
    }
}

void SchematicView::refresh(const LoopController &controller)
{
    if (controller.process() != ProcessKind::Level) {
        return; // a schematic only draws its own process
    }
    const LoopState &s = controller.model().state();
    const LoopParams &p = controller.model().params();

    auto set = [this](const char *name, const QString &str) {
        if (auto *t = m_labels.value(QString::fromLatin1(name))) {
            t->setText(str);
        }
    };
    set("lt-value", QStringLiteral("%1 %  %2 mA").arg(pct1(s.pvPct), ma2(s.pvPct)));
    set("fcv-value", tr("OUT %1 %  %2 mA\nPosition %3 %")
                         .arg(pct1(s.outPct), ma2(s.outPct), pct1(s.stemPct)));
    const bool pumpOutlet = p.outletMode == OutletMode::Pump;
    for (QGraphicsItem *item : std::as_const(m_hvItems))
        item->setVisible(!pumpOutlet);
    for (QGraphicsItem *item : std::as_const(m_p102Items))
        item->setVisible(pumpOutlet);
    set("hv-value", tr("%1 % open").arg(p.hvOpeningPct, 0, 'f', 0));
    set("p102-value", tr("%1 L/min").arg(p.outletPumpLpm, 0, 'f', 0));
    set("pump-value", QStringLiteral("%1 %").arg(p.pumpSpeedPct, 0, 'f', 0));
    set("lic-value", QStringLiteral("PV %1 %  SP %2 %  OUT %3 %")
                         .arg(pct1(s.pvPct), pct1(s.spPct), pct1(s.outPct)));
    const QString proc = tr("Level %1 m").arg(s.levelM, 0, 'f', 3) + QLatin1Char('\n')
                         + tr("Qin %1 L/min").arg(s.qIn * 60000.0, 0, 'f', 1) + QLatin1Char('\n')
                         + (pumpOutlet ? tr("Qpump %1 L/min") : tr("Qhv %1 L/min")).arg(s.qHv * 60000.0, 0, 'f', 1) + QLatin1Char('\n')
                         + tr("Overflow %1 L/min").arg(s.qOverflow * 60000.0, 0, 'f', 1)
                         + QLatin1Char('\n') + tr("Pump %1 bar").arg(s.pumpPressureBar, 0, 'f', 2)
                         + QLatin1Char('\n') + tr("Dead time %1 s").arg(p.deadTimeS, 0, 'f', 1);
    set("process-data", proc);

    // Water in TK-101.
    const double h = std::clamp(s.levelM / loop101::kTankHeightM, 0.0, 1.0) * (kTkBottom - kTkTop);
    m_water101->setRect(kTkLeft + 1.5, kTkBottom - h, kTkRight - kTkLeft - 3.0, h);

    // Overflow highlight.
    m_overflow->setData(1, s.overflowing);
    QPen pen = m_overflow->pen();
    pen.setWidthF(s.overflowing ? 6.0 : 2.0);
    pen.setColor(s.overflowing ? kWaterDark : kInk);
    m_overflow->setPen(pen);
}

void SchematicView::setProcessDataVisible(bool visible)
{
    m_processData = visible;
    if (m_processGroup) {
        m_processGroup->setVisible(visible);
    }
}

bool SchematicView::processDataVisible() const { return m_processData; }

QString SchematicView::labelText(const QString &name) const
{
    const auto *t = m_labels.value(name, nullptr);
    if (!t || !t->isVisible()) {
        return {};
    }
    return t->text();
}

QGraphicsView *SchematicView::view() const { return m_view; }

// ---------------------------------------------------------------------------------------------
// Faceplate
// ---------------------------------------------------------------------------------------------

Faceplate::Faceplate(LoopController *controller, QWidget *parent)
    : QWidget(parent), m_controller(controller)
{
    setObjectName(QStringLiteral("faceplate"));
    setAttribute(Qt::WA_StyledBackground, true);
    setFixedWidth(210);
    setStyleSheet(QStringLiteral(
        "#faceplate { background: #1d2227; border: 2px solid #4a545e; border-radius: 6px; }"
        "QPushButton { background: #36404a; color: #e8eef4; border: 1px solid #66717c;"
        " border-radius: 3px; font-size: 16px; min-height: 30px; }"
        "QPushButton:pressed { background: #55606b; }"
        "QPushButton:disabled { color: #6b7782; }"
        "QLineEdit { background: #0c1014; color: #6dfc9a; border: 1px solid #66717c;"
        " font: bold 15px 'Consolas'; padding: 2px; }"
        "QLineEdit:disabled { color: #3f6b51; }"
        "QComboBox { background: #0c1014; color: #e8eef4; border: 1px solid #66717c;"
        " padding: 2px 6px; min-height: 22px; }"
        "QComboBox QAbstractItemView { background: #1d2227; color: #e8eef4;"
        " selection-background-color: #36404a; }"));

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(10, 8, 10, 10);
    root->setSpacing(6);

    auto *head = new QHBoxLayout;
    const QString tag = controller ? controller->loop().process().regulatorTag() : QStringLiteral("LIC-101");
    m_title = new QLabel(tag, this);
    m_title->setObjectName(QStringLiteral("faceplateTitle"));
    m_title->setStyleSheet(QStringLiteral("color: #e8eef4; font: bold 18px 'Segoe UI';"));
    m_modeButton = new QPushButton(tr("MAN"), this);
    m_modeButton->setObjectName(QStringLiteral("modeButton"));
    m_modeButton->setFocusPolicy(Qt::NoFocus);
    m_modeButton->setToolTip(tr("Switch %1 between Manual and Auto (PID)").arg(tag));
    connect(m_modeButton, &QPushButton::clicked, this, [this] {
        if (m_controller) {
            if (m_controller->loop().isRelay()) {
                m_controller->setRelayOn(false); // back to Manual
            } else {
                m_controller->setAuto(!m_controller->loop().isAuto());
            }
        }
        refresh();
    });
    head->addWidget(m_title);
    head->addStretch();
    head->addWidget(m_modeButton);
    root->addLayout(head);

    auto *mid = new QHBoxLayout;
    auto *bar = new PvBar(this);
    m_bar = bar;
    mid->addWidget(bar);
    auto *vals = new QVBoxLayout;
    m_pvLabel = panelLabel(QStringLiteral("pvLabel"), this);
    m_pvMaLabel = panelLabel(QStringLiteral("pvMaLabel"), this, 13, false);
    m_spLabel = panelLabel(QStringLiteral("spLabel"), this);
    m_spLabel->setStyleSheet(m_spLabel->styleSheet() + QStringLiteral("color: #ffb428;"));
    m_pvLabel->setWordWrap(true);
    m_spLabel->setWordWrap(true);
    vals->addWidget(m_pvLabel);
    vals->addWidget(m_pvMaLabel);
    vals->addSpacing(8);
    vals->addWidget(m_spLabel);
    vals->addStretch();
    mid->addLayout(vals, 1);
    root->addLayout(mid, 1);

    m_outLabel = panelLabel(QStringLiteral("outLabel"), this, 17);
    m_outMaLabel = panelLabel(QStringLiteral("outMaLabel"), this, 13, false);
    root->addWidget(m_outLabel);
    root->addWidget(m_outMaLabel);

    auto *btns = new QHBoxLayout;
    auto *up = new QPushButton(QStringLiteral("▲"), this);
    up->setObjectName(QStringLiteral("outUpButton"));
    up->setToolTip(tr("OUT +1 % (Shift: +5 %)"));
    up->setFocusPolicy(Qt::NoFocus);
    auto *down = new QPushButton(QStringLiteral("▼"), this);
    down->setObjectName(QStringLiteral("outDownButton"));
    down->setToolTip(tr("OUT -1 % (Shift: -5 %)"));
    down->setFocusPolicy(Qt::NoFocus);
    m_outUp = up;
    m_outDown = down;
    btns->addWidget(up);
    btns->addWidget(down);
    root->addLayout(btns);
    up->installEventFilter(this);
    down->installEventFilter(this);
    connect(up, &QPushButton::clicked, this, [this] {
        const bool shift = (m_lastModifiers | QGuiApplication::keyboardModifiers()) & Qt::ShiftModifier;
        changeOut(shift ? 5.0 : 1.0);
    });
    connect(down, &QPushButton::clicked, this, [this] {
        const bool shift = (m_lastModifiers | QGuiApplication::keyboardModifiers()) & Qt::ShiftModifier;
        changeOut(shift ? -5.0 : -1.0);
    });

    auto *form = new QHBoxLayout;
    auto *outCaption = new QLabel(QStringLiteral("OUT"), this);
    outCaption->setStyleSheet(QStringLiteral("color: #9aa7b3; font: 12px 'Segoe UI';"));
    m_outEdit = new QLineEdit(this);
    m_outEdit->setObjectName(QStringLiteral("outEdit"));
    m_outEdit->setToolTip(tr("Type OUT in % (0..100) and press Enter"));
    form->addWidget(outCaption);
    form->addWidget(m_outEdit);
    root->addLayout(form);
    auto *form2 = new QHBoxLayout;
    auto *spCaption = new QLabel(QStringLiteral("SP"), this);
    spCaption->setStyleSheet(QStringLiteral("color: #9aa7b3; font: 12px 'Segoe UI';"));
    spCaption->setMinimumWidth(outCaption->sizeHint().width());
    m_spEdit = new QLineEdit(this);
    m_spEdit->setObjectName(QStringLiteral("spEdit"));
    m_spEdit->setToolTip(tr("Type SP in % (0..100) and press Enter"));
    form2->addWidget(spCaption);
    form2->addWidget(m_spEdit);
    root->addLayout(form2);

    // Tuning (v1.3.1): PID parameters and the action, applied with Enter / on selection.
    auto *tuningCaption = new QLabel(tr("Tuning"), this);
    tuningCaption->setStyleSheet(QStringLiteral("color: #e8eef4; font: bold 12px 'Segoe UI';"));
    root->addWidget(tuningCaption);
    auto *grid = new QGridLayout;
    grid->setHorizontalSpacing(6);
    grid->setVerticalSpacing(4);
    const QString captionStyle = QStringLiteral("color: #9aa7b3; font: 12px 'Segoe UI';");
    auto *kpCaption = new QLabel(QStringLiteral("Kp"), this);
    auto *tiCaption = new QLabel(QStringLiteral("Ti s"), this);
    auto *tdCaption = new QLabel(QStringLiteral("Td s"), this);
    auto *actCaption = new QLabel(tr("Action"), this);
    for (QLabel *c : {kpCaption, tiCaption, tdCaption, actCaption}) {
        c->setStyleSheet(captionStyle);
    }
    m_kpEdit = new QLineEdit(this);
    m_kpEdit->setObjectName(QStringLiteral("kpEdit"));
    m_kpEdit->setToolTip(tr("Proportional gain Kp, 0..100 (Enter applies)"));
    m_tiEdit = new QLineEdit(this);
    m_tiEdit->setObjectName(QStringLiteral("tiEdit"));
    m_tiEdit->setToolTip(tr("Integral time Ti in s, 0..3600 (0 = no I) (Enter applies)"));
    m_tdEdit = new QLineEdit(this);
    m_tdEdit->setObjectName(QStringLiteral("tdEdit"));
    m_tdEdit->setToolTip(tr("Derivative time Td in s, 0..600 (0 = no D) (Enter applies)"));
    m_actionCombo = new QComboBox(this);
    m_actionCombo->setObjectName(QStringLiteral("actionCombo"));
    m_actionCombo->setToolTip(tr("Reverse: PV up -> OUT down; Direct: PV up -> OUT up"));
    m_actionCombo->addItem(tr("Reverse"));
    m_actionCombo->addItem(tr("Direct"));
    grid->addWidget(kpCaption, 0, 0);
    grid->addWidget(m_kpEdit, 0, 1);
    grid->addWidget(tiCaption, 1, 0);
    grid->addWidget(m_tiEdit, 1, 1);
    grid->addWidget(tdCaption, 2, 0);
    grid->addWidget(m_tdEdit, 2, 1);
    grid->addWidget(actCaption, 3, 0);
    grid->addWidget(m_actionCombo, 3, 1);
    root->addLayout(grid);

    // Relay test: a toggle and the amplitude d and hysteresis h.
    m_relayButton = new QPushButton(tr("Relay test"), this);
    m_relayButton->setObjectName(QStringLiteral("relayButton"));
    m_relayButton->setCheckable(true);
    m_relayButton->setFocusPolicy(Qt::NoFocus);
    m_relayButton->setToolTip(tr("Relay feedback test: OUT = bias \u00B1 d around SP with hysteresis h; "
                                 "bias is the OUT when the test is switched on"));
    m_relayButton->setStyleSheet(QStringLiteral(
        "QPushButton:checked { background: #2f78c8; color: #ffffff; border: 1px solid #8fc0f0; }"));
    root->addWidget(m_relayButton);
    auto *relayGrid = new QGridLayout;
    relayGrid->setHorizontalSpacing(6);
    relayGrid->setVerticalSpacing(4);
    auto *dCaption = new QLabel(tr("d %"), this);
    auto *hCaption = new QLabel(tr("h %"), this);
    for (QLabel *c : {dCaption, hCaption}) {
        c->setStyleSheet(captionStyle);
    }
    m_relayDEdit = new QLineEdit(this);
    m_relayDEdit->setObjectName(QStringLiteral("relayDEdit"));
    m_relayDEdit->setToolTip(tr("Relay amplitude d in % OUT, 0..50 (Enter applies)"));
    m_relayHEdit = new QLineEdit(this);
    m_relayHEdit->setObjectName(QStringLiteral("relayHEdit"));
    m_relayHEdit->setToolTip(tr("Relay hysteresis h in %, 0..10 (Enter applies)"));
    relayGrid->addWidget(dCaption, 0, 0);
    relayGrid->addWidget(m_relayDEdit, 0, 1);
    relayGrid->addWidget(hCaption, 1, 0);
    relayGrid->addWidget(m_relayHEdit, 1, 1);
    root->addLayout(relayGrid);
    connect(m_relayButton, &QPushButton::clicked, this, [this](bool on) {
        if (m_controller) {
            m_controller->setRelayOn(on);
        }
        refresh();
    });
    connect(m_relayDEdit, &QLineEdit::returnPressed, this,
            [this] { applyRelay(m_relayDEdit, &RelaySettings::dPct, 50.0); });
    connect(m_relayHEdit, &QLineEdit::returnPressed, this,
            [this] { applyRelay(m_relayHEdit, &RelaySettings::hPct, 10.0); });

    connect(m_outEdit, &QLineEdit::returnPressed, this, [this] { applyEdit(true); });
    connect(m_spEdit, &QLineEdit::returnPressed, this, [this] { applyEdit(false); });
    connect(m_kpEdit, &QLineEdit::returnPressed, this,
            [this] { applyTuning(m_kpEdit, &PidSettings::kp, 100.0); });
    connect(m_tiEdit, &QLineEdit::returnPressed, this,
            [this] { applyTuning(m_tiEdit, &PidSettings::tiS, 3600.0); });
    connect(m_tdEdit, &QLineEdit::returnPressed, this,
            [this] { applyTuning(m_tdEdit, &PidSettings::tdS, 600.0); });
    connect(m_actionCombo, &QComboBox::currentIndexChanged, this, [this](int i) { applyAction(i); });

    applyMode(controller && controller->loop().isAuto(), controller && controller->loop().isRelay());
    refresh();
}

namespace {
/// Number typed in a faceplate field (comma or point decimal); false when not a finite number.
double parseFieldNumber(const QString &text, bool *ok)
{
    return mb::parseNumber(text, ok);
}

/// Shortest faithful text of a tuning value (no rounding of what was typed).
QString tuningText(double v)
{
    return mb::numberText(v, 6);
}
} // namespace

void Faceplate::applyMode(bool isAuto, bool isRelay)
{
    m_modeButton->setText(isRelay ? tr("RELAY") : isAuto ? tr("AUTO") : tr("MAN"));
    m_modeButton->setStyleSheet(QStringLiteral(
        "QPushButton { color: #1d2227; background: %1; border: none; border-radius: 3px;"
        " font: bold 14px 'Consolas'; padding: 1px 8px; min-height: 0px; }"
        "QPushButton:pressed { background: %1; }")
                                    .arg(isRelay  ? QStringLiteral("#4aa8ff")
                                         : isAuto ? QStringLiteral("#3ccf6a")
                                                  : QStringLiteral("#ffb428")));
    // In Auto the PID computes OUT (in Relay the relay does): the OUT buttons and the OUT edit
    // are disabled.
    m_outUp->setEnabled(!isAuto && !isRelay);
    m_outDown->setEnabled(!isAuto && !isRelay);
    m_outEdit->setEnabled(!isAuto && !isRelay);
}

void Faceplate::applyRelay(QLineEdit *edit, double RelaySettings::*member, double max)
{
    if (!m_controller) {
        return;
    }
    bool ok = false;
    const double v = parseFieldNumber(edit->text(), &ok);
    if (ok) {
        // The model clamps too; emits stateChanged().
        m_controller->setRelaySetting(member, std::clamp(v, 0.0, max));
    }
    edit->setText(tuningText(m_controller->loop().relay().*member));
    refresh();
}

void Faceplate::applyTuning(QLineEdit *edit, double PidSettings::*member, double max)
{
    if (!m_controller) {
        return;
    }
    bool ok = false;
    const double v = parseFieldNumber(edit->text(), &ok);
    if (ok) {
        PidSettings pid = m_controller->loop().pid();
        pid.*member = std::clamp(v, 0.0, max);
        m_controller->setPid(pid); // the model clamps too; emits stateChanged()
    }
    // Show what is in effect (the typed text is replaced by the applied, clamped value).
    edit->setText(tuningText(m_controller->loop().pid().*member));
    refresh();
}

void Faceplate::applyAction(int index)
{
    if (!m_controller) {
        return;
    }
    const PidSettings &current = m_controller->loop().pid();
    if (current.reverse == (index == 0)) {
        return; // already so (e.g. refresh-driven change): nothing to send
    }
    PidSettings pid = current;
    pid.reverse = (index == 0);
    m_controller->setPid(pid);
    refresh();
}

bool Faceplate::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonRelease) {
        m_lastModifiers = static_cast<QMouseEvent *>(event)->modifiers();
    }
    return QWidget::eventFilter(watched, event);
}

void Faceplate::changeOut(double delta)
{
    if (!m_controller) {
        return;
    }
    m_controller->setOut(std::clamp(m_controller->loop().outPct() + delta, 0.0, 100.0));
    // The out edit may show an old typed value: a button press always shows the new OUT.
    m_outEdit->setText(pct1(m_controller->loop().outPct()));
    refresh();
    emit m_controller->stateChanged(); // the schematic and the status follow
}

bool Faceplate::engineeringUnits() const
{
    return m_controller && m_controller->process() != ProcessKind::Level;
}

namespace {
QString engText(double pct, const MeasurementInfo &m)
{
    return QString::number(m.rangeLo + pct / 100.0 * (m.rangeHi - m.rangeLo), 'f', m.decimals);
}
} // namespace

void Faceplate::applyEdit(bool isOut)
{
    if (!m_controller) {
        return;
    }
    QLineEdit *edit = isOut ? m_outEdit : m_spEdit;
    const ControlLoop &loop = m_controller->loop();
    const MeasurementInfo m = loop.process().measurements().value(0);
    const bool eng = !isOut && engineeringUnits() && m.rangeHi > m.rangeLo;
    // Enter on the text as shown (rounded) must not move the value to the rounded one.
    const QString shown = isOut ? pct1(loop.outPct()) : eng ? engText(loop.spPct(), m) : pct1(loop.spPct());
    bool ok = false;
    const double v = mb::parseNumber(edit->text(), &ok);
    if (ok && edit->text().trimmed() != shown) {
        if (isOut) {
            m_controller->setOut(std::clamp(v, 0.0, 100.0));
        } else if (eng) {
            // The SP is typed in the engineering unit of the measurement.
            m_controller->setSp(std::clamp((v - m.rangeLo) / (m.rangeHi - m.rangeLo) * 100.0, 0.0, 100.0));
        } else {
            m_controller->setSp(std::clamp(v, 0.0, 100.0));
        }
    }
    edit->setText(isOut ? pct1(loop.outPct()) : eng ? engText(loop.spPct(), m) : pct1(loop.spPct()));
    refresh();
    emit m_controller->stateChanged();
}

void Faceplate::refresh(bool refillFocused)
{
    if (!m_controller) {
        return;
    }
    const ControlLoop &loop = m_controller->loop();
    const QString tag = loop.process().regulatorTag();
    if (m_title->text() != tag) {
        m_title->setText(tag);
        m_modeButton->setToolTip(tr("Switch %1 between Manual and Auto (PID)").arg(tag));
    }
    const MeasurementInfo m = loop.process().measurements().value(0);
    const bool eng = engineeringUnits() && m.rangeHi > m.rangeLo;
    const double pv = loop.pvPct();
    const double sp = loop.spPct();
    const double out = loop.outPct();
    if (eng) {
        m_pvLabel->setText(QStringLiteral("PV %1 %2 (%3 %)").arg(engText(pv, m), m.unit, pct1(pv)));
        m_spLabel->setText(QStringLiteral("SP %1 %2 (%3 %)").arg(engText(sp, m), m.unit, pct1(sp)));
        m_spEdit->setToolTip(tr("Type SP in %1 and press Enter").arg(m.unit));
    } else {
        m_pvLabel->setText(QStringLiteral("PV %1 %").arg(pct1(pv)));
        m_spLabel->setText(QStringLiteral("SP %1 %").arg(pct1(sp)));
        m_spEdit->setToolTip(tr("Type SP in % (0..100) and press Enter"));
    }
    m_pvMaLabel->setText(QStringLiteral("%1 mA").arg(ma2(pv)));
    m_outLabel->setText(QStringLiteral("OUT %1 %").arg(pct1(out)));
    m_outMaLabel->setText(QStringLiteral("%1 mA").arg(ma2(out)));
    static_cast<PvBar *>(m_bar)->setValues(pv, sp);
    if (refillFocused || !m_outEdit->hasFocus()) {
        m_outEdit->setText(pct1(out));
    }
    if (refillFocused || !m_spEdit->hasFocus()) {
        m_spEdit->setText(eng ? engText(sp, m) : pct1(sp));
    }

    const bool isAuto = loop.isAuto();
    const bool isRelay = loop.isRelay();
    if (m_modeButton->text() != (isRelay ? tr("RELAY") : isAuto ? tr("AUTO") : tr("MAN"))) {
        applyMode(isAuto, isRelay);
    }
    {
        const QSignalBlocker b(m_relayButton);
        m_relayButton->setChecked(isRelay);
    }
    const RelaySettings &relay = loop.relay();
    if (refillFocused || !m_relayDEdit->hasFocus()) {
        m_relayDEdit->setText(tuningText(relay.dPct));
    }
    if (refillFocused || !m_relayHEdit->hasFocus()) {
        m_relayHEdit->setText(tuningText(relay.hPct));
    }
    const PidSettings &pid = loop.pid();
    if (refillFocused || !m_kpEdit->hasFocus()) {
        m_kpEdit->setText(tuningText(pid.kp));
    }
    if (refillFocused || !m_tiEdit->hasFocus()) {
        m_tiEdit->setText(tuningText(pid.tiS));
    }
    if (refillFocused || !m_tdEdit->hasFocus()) {
        m_tdEdit->setText(tuningText(pid.tdS));
    }
    {
        // Shows the controller's action without emitting currentIndexChanged (no feedback).
        const QSignalBlocker b(m_actionCombo);
        m_actionCombo->setCurrentIndex(pid.reverse ? 0 : 1);
    }
}

// ---------------------------------------------------------------------------------------------
// LoopWindow
// ---------------------------------------------------------------------------------------------

LoopWindow::LoopWindow(LoopController *controller, QWidget *parent)
    : QMainWindow(parent), m_controller(controller)
{
    setWindowTitle(tr("Modbus Loop Simulator \u2014 %1")
                       .arg(QCoreApplication::translate("mbloop::Process",
                                                         controller->loop().process().title())));
    const QString filter = tr("Loop scenario (*.mbloop)");
    m_openFileName = [this, filter](const QString &caption) {
        return QFileDialog::getOpenFileName(this, caption, QString(), filter);
    };
    m_saveFileName = [this, filter](const QString &caption) {
        return QFileDialog::getSaveFileName(this, caption, QString(), filter);
    };
    m_warning = [this](const QString &title, const QString &text) {
        QMessageBox::warning(this, title, text);
    };
    m_question = [this](const QString &title, const QString &text) {
        return QMessageBox::question(this, title, text, QMessageBox::Yes | QMessageBox::No,
                                     QMessageBox::No)
               == QMessageBox::Yes;
    };

    auto *central = new QWidget(this);
    auto *col = new QVBoxLayout(central);
    auto *row = new QHBoxLayout;
    m_stack = new QStackedWidget(central);
    m_stack->setObjectName(QStringLiteral("schematicStack"));
    m_schematic = new SchematicView(m_stack);
    m_flowSchematic = new FlowSchematic(m_stack);
    m_temperatureSchematic = new TemperatureSchematic(m_stack);
    m_stack->addWidget(m_schematic);
    m_stack->addWidget(m_flowSchematic);
    m_stack->addWidget(m_temperatureSchematic);
    m_faceplate = new Faceplate(controller, central);
    row->addWidget(m_stack, 1);
    row->addWidget(m_faceplate);
    col->addLayout(row, 1);
    buildModbusPanel(central);
    col->addWidget(m_modbusPanel);
    m_modbusPanel->setVisible(false); // shown with "Show Modbus registers"

    // Control bar.
    auto *bar = new QHBoxLayout;
    // The 1.4.1 controls of the level loop; flow and temperature get a generated bar instead.
    m_levelBar = new QWidget(central);
    auto *levelLay = new QHBoxLayout(m_levelBar);
    levelLay->setContentsMargins(0, 0, 0, 0);
    m_paramBar = new QWidget(central);
    m_paramBar->setObjectName(QStringLiteral("paramBar"));
    auto *paramLay = new QHBoxLayout(m_paramBar);
    paramLay->setContentsMargins(0, 0, 0, 0);
    bar->addWidget(m_levelBar, 1);
    bar->addWidget(m_paramBar, 1);
    m_outletLabel = new QLabel(QStringLiteral("HV-102"), m_levelBar);
    levelLay->addWidget(m_outletLabel);
    m_hvSlider = new QSlider(Qt::Horizontal, m_levelBar);
    m_hvSlider->setObjectName(QStringLiteral("hvSlider"));
    m_hvSlider->setRange(0, 100);
    m_hvSlider->setMinimumWidth(110);
    m_hvValue = new QLabel(m_levelBar);
    m_hvValue->setMinimumWidth(48);
    levelLay->addWidget(m_hvSlider, 1);
    levelLay->addWidget(m_hvValue);
    // Pump outlet: the flow of P-102 replaces the opening of HV-102 (shown by syncControls).
    m_outletFlowSlider = new QSlider(Qt::Horizontal, m_levelBar);
    m_outletFlowSlider->setObjectName(QStringLiteral("outletFlowSlider"));
    m_outletFlowSlider->setRange(0, 300);
    m_outletFlowSlider->setMinimumWidth(110);
    m_outletFlowValue = new QLabel(m_levelBar);
    m_outletFlowValue->setMinimumWidth(48);
    levelLay->addWidget(m_outletFlowSlider, 1);
    levelLay->addWidget(m_outletFlowValue);
    levelLay->addSpacing(12);
    levelLay->addWidget(new QLabel(tr("P-101 speed"), m_levelBar));
    m_pumpSlider = new QSlider(Qt::Horizontal, m_levelBar);
    m_pumpSlider->setObjectName(QStringLiteral("pumpSlider"));
    m_pumpSlider->setRange(0, 100);
    m_pumpSlider->setMinimumWidth(110);
    m_pumpValue = new QLabel(m_levelBar);
    m_pumpValue->setMinimumWidth(48);
    levelLay->addWidget(m_pumpSlider, 1);
    levelLay->addWidget(m_pumpValue);
    levelLay->addSpacing(12);
    bar->addWidget(new QLabel(tr("Speed"), central));
    m_speedCombo = new QComboBox(central);
    m_speedCombo->setObjectName(QStringLiteral("speedCombo"));
    for (int k : {1, 2, 5}) {
        m_speedCombo->addItem(QStringLiteral("×%1").arg(k), static_cast<double>(k));
    }
    bar->addWidget(m_speedCombo);
    m_pauseButton = new QPushButton(tr("Pause"), central);
    m_pauseButton->setObjectName(QStringLiteral("pauseButton"));
    m_pauseButton->setCheckable(true);
    bar->addWidget(m_pauseButton);
    m_timeLabel = new QLabel(QStringLiteral("t = 0.0 s"), central);
    m_timeLabel->setObjectName(QStringLiteral("timeLabel"));
    m_timeLabel->setMinimumWidth(90);
    bar->addWidget(m_timeLabel);
    m_processDataCheck = new QCheckBox(tr("Show process data"), central);
    m_processDataCheck->setObjectName(QStringLiteral("processDataCheck"));
    bar->addWidget(m_processDataCheck);
    m_modbusCheck = new QCheckBox(tr("Show Modbus registers"), central);
    m_modbusCheck->setObjectName(QStringLiteral("modbusCheck"));
    m_modbusCheck->setToolTip(tr("Show which registers Modbus Control reads and writes"));
    bar->addWidget(m_modbusCheck);
    col->addLayout(bar);
    setCentralWidget(central);

    // Menus.
    QMenu *file = menuBar()->addMenu(tr("&File"));
    QAction *open = file->addAction(tr("&Open scenario..."));
    open->setObjectName(QStringLiteral("openAction"));
    QAction *save = file->addAction(tr("&Save scenario..."));
    save->setObjectName(QStringLiteral("saveAction"));
    file->addSeparator();
    QAction *reset = file->addAction(tr("&Reset"));
    reset->setObjectName(QStringLiteral("resetAction"));
    file->addSeparator();
    QAction *quit = file->addAction(tr("&Quit"));
    quit->setObjectName(QStringLiteral("quitAction"));
    quit->setShortcut(QKeySequence::Quit);
    m_loopMenu = menuBar()->addMenu(tr("&Loop"));
    m_loopMenu->setObjectName(QStringLiteral("loopMenu"));
    m_loopGroup = new QActionGroup(this);
    m_loopGroup->setExclusive(true);
    const ProcessKind kinds[3] = {ProcessKind::Level, ProcessKind::Flow, ProcessKind::Temperature};
    const char *const loopNames[3] = {"loopLevelAction", "loopFlowAction", "loopTemperatureAction"};
    for (int i = 0; i < 3; ++i) {
        const auto proc = createProcess(kinds[i]);
        QAction *a = m_loopMenu->addAction(QCoreApplication::translate("mbloop::Process", proc->title()));
        a->setObjectName(QString::fromLatin1(loopNames[i]));
        a->setCheckable(true);
        m_loopGroup->addAction(a);
        m_loopActions[i] = a;
        connect(a, &QAction::triggered, this, [this, kinds, i] { requestProcess(kinds[i]); });
    }
    QMenu *help = menuBar()->addMenu(tr("&Help"));
    QAction *about = help->addAction(tr("&About"));
    about->setObjectName(QStringLiteral("aboutAction"));
    QAction *regs = help->addAction(tr("&Modbus registers..."));
    regs->setObjectName(QStringLiteral("modbusHelpAction"));
    connect(regs, &QAction::triggered, this, [this] { showModbusHelp(); });

    connect(open, &QAction::triggered, this, [this] { openScenario(); });
    connect(save, &QAction::triggered, this, [this] { saveScenario(); });
    connect(reset, &QAction::triggered, this, [this] {
        m_controller->resetState();
        refresh();
    });
    connect(quit, &QAction::triggered, this, &QWidget::close);
    connect(about, &QAction::triggered, this, [this] {
        QString text = tr("<b>Modbus Loop Simulator</b> %1<br>Level, flow and temperature loops with "
                          "the regulator as a Modbus TCP server, for instrumentation courses.")
                           .arg(QCoreApplication::applicationVersion());
        const QString portableDir = mb::portableSettingsDir();
        if (!portableDir.isEmpty()) {
            text += QStringLiteral("<br><br>")
                + tr("Portable copy: settings are saved in %1")
                      .arg(QDir::toNativeSeparators(portableDir).toHtmlEscaped());
        }
        QMessageBox::about(this, tr("About Modbus Loop Simulator"), text);
    });

    // Controls -> controller.
    connect(m_hvSlider, &QSlider::valueChanged, this, [this](int v) {
        m_controller->setHvOpening(v);
        m_hvValue->setText(QStringLiteral("%1 %").arg(v));
        refresh();
    });
    connect(m_outletFlowSlider, &QSlider::valueChanged, this, [this](int v) {
        m_controller->setOutlet(OutletMode::Pump, v);
        m_outletFlowValue->setText(QStringLiteral("%1").arg(v));
        refresh();
    });
    connect(m_pumpSlider, &QSlider::valueChanged, this, [this](int v) {
        m_controller->setPumpSpeed(v);
        m_pumpValue->setText(QStringLiteral("%1 %").arg(v));
        refresh();
    });
    connect(m_speedCombo, &QComboBox::currentIndexChanged, this, [this](int i) {
        if (i >= 0) {
            m_controller->setSpeedFactor(m_speedCombo->itemData(i).toDouble());
        }
    });
    connect(m_pauseButton, &QPushButton::toggled, this, [this](bool on) {
        m_controller->setPaused(on);
        m_pauseButton->setText(on ? tr("Run") : tr("Pause"));
    });
    connect(m_processDataCheck, &QCheckBox::toggled, this,
            [this](bool on) {
                m_schematic->setProcessDataVisible(on);
                m_flowSchematic->setProcessDataVisible(on);
                m_temperatureSchematic->setProcessDataVisible(on);
                refresh();
            });
    connect(m_modbusCheck, &QCheckBox::toggled, this, [this](bool on) {
        m_modbusPanel->setVisible(on);
        refresh();
    });
    // Controller -> window.
    connect(controller, &LoopController::stateChanged, this, [this] { refresh(); });
    connect(controller, &LoopController::processChanged, this, [this] {
        m_faceplate->refresh(true); // a focused field too: its text is the old loop's
        onProcessChanged();
    });
    connect(controller, &LoopController::pausedChanged, this, [this] { syncControls(); });
    connect(controller, &LoopController::speedFactorChanged, this, [this] { syncControls(); });

    statusBar()->showMessage(QString());
    onProcessChanged();
    resize(1200, 760);
}

SchematicView *LoopWindow::schematic() const { return m_schematic; }
ProcessSchematic *LoopWindow::currentSchematic() const
{
    switch (m_controller->process()) {
    case ProcessKind::Flow: return m_flowSchematic;
    case ProcessKind::Temperature: return m_temperatureSchematic;
    case ProcessKind::Level: break;
    }
    return m_schematic;
}

void LoopWindow::requestProcess(ProcessKind kind)
{
    const auto proc = createProcess(kind);
    const QString name = QCoreApplication::translate("mbloop::Process", proc->title());
    bool yes = kind == m_controller->process();
    if (!yes) {
        yes = m_question(tr("Loop"),
                         tr("Switch to %1? The current loop's settings and state are lost (save a "
                            "scenario first to keep them).")
                             .arg(name));
    }
    if (yes) {
        m_controller->setProcess(kind); // processChanged() updates the window
    }
    onProcessChanged(); // also puts the menu check back when the answer was no
}

void LoopWindow::onProcessChanged()
{
    const ProcessKind kind = m_controller->process();
    const int page = kind == ProcessKind::Level ? 0 : kind == ProcessKind::Flow ? 1 : 2;
    m_stack->setCurrentIndex(page);
    for (int i = 0; i < 3; ++i) {
        const QSignalBlocker b(m_loopActions[i]);
        m_loopActions[i]->setChecked(i == page);
    }
    setWindowTitle(tr("Modbus Loop Simulator \u2014 %1")
                       .arg(QCoreApplication::translate("mbloop::Process",
                                                         m_controller->loop().process().title())));
    m_levelBar->setVisible(kind == ProcessKind::Level);
    m_paramBar->setVisible(kind != ProcessKind::Level);
    buildParamBar();
    fillModbusRows();
    syncControls();
    refresh();
}

void LoopWindow::buildParamBar()
{
    qDeleteAll(m_paramBar->findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly));
    m_paramControls.clear();
    if (m_controller->process() == ProcessKind::Level) {
        return;
    }
    auto *lay = static_cast<QHBoxLayout *>(m_paramBar->layout());
    while (lay->count() > 0) {
        delete lay->takeAt(0);
    }
    for (const ParamSpec &spec : m_controller->loop().process().paramSpecs()) {
        if (!spec.inWindow) {
            continue;
        }
        ParamControl pc;
        pc.spec = spec;
        const QString name = spec.objectName.isEmpty() ? QStringLiteral("param-") + spec.key
                                                       : spec.objectName;
        lay->addWidget(new QLabel(QCoreApplication::translate("mbloop::Process", spec.label), m_paramBar));
        if (!spec.choices.isEmpty()) {
            pc.combo = new QComboBox(m_paramBar);
            pc.combo->setObjectName(name);
            for (const char *choice : std::as_const(spec.choices)) {
                pc.combo->addItem(QCoreApplication::translate("mbloop::Process", choice));
            }
            lay->addWidget(pc.combo);
            const QString key = spec.key;
            connect(pc.combo, &QComboBox::currentIndexChanged, this, [this, key](int i) {
                if (i >= 0) {
                    m_controller->setParam(key, i);
                }
            });
        } else {
            pc.slider = new QSlider(Qt::Horizontal, m_paramBar);
            pc.slider->setObjectName(name);
            const double step = spec.sliderStep > 0.0 ? spec.sliderStep : 1.0;
            pc.slider->setRange(static_cast<int>(std::lround(spec.min / step)),
                                static_cast<int>(std::lround(spec.max / step)));
            pc.slider->setMinimumWidth(90);
            pc.value = new QLabel(m_paramBar);
            pc.value->setMinimumWidth(58);
            lay->addWidget(pc.slider, 1);
            lay->addWidget(pc.value);
            const QString key = spec.key;
            connect(pc.slider, &QSlider::valueChanged, this, [this, key, step](int v) {
                m_controller->setParam(key, v * step);
            });
        }
        lay->addSpacing(8);
        m_paramControls.append(pc);
    }
}

void LoopWindow::syncParamBar()
{
    const ProcessModel &proc = m_controller->loop().process();
    for (const ParamControl &pc : std::as_const(m_paramControls)) {
        const double v = proc.param(pc.spec.key);
        if (pc.combo) {
            const QSignalBlocker b(pc.combo);
            pc.combo->setCurrentIndex(static_cast<int>(std::lround(v)));
        } else if (pc.slider) {
            const double step = pc.spec.sliderStep > 0.0 ? pc.spec.sliderStep : 1.0;
            if (!pc.slider->isSliderDown()) {
                const QSignalBlocker b(pc.slider);
                pc.slider->setValue(static_cast<int>(std::lround(v / step)));
            }
            const QString unit = pc.spec.unit.isEmpty() ? QString() : QLatin1Char(' ') + pc.spec.unit;
            pc.value->setText(QString::number(v, 'f', pc.spec.decimals) + unit);
        }
    }
}
Faceplate *LoopWindow::faceplate() const { return m_faceplate; }

namespace {
struct RegisterRow {
    const char *signal;
    const char *reg;
    const char *addr;
    const char *type;
    const char *fc;
    const char *access;
};

// Narrow literals are UTF-8 (/utf-8). Texts are marked here and translated where they are shown
// (QCoreApplication::translate with the same context).
constexpr int kRegisterRowCount = 7;
const RegisterRow kRegisterRows[kRegisterRowCount] = {
    {QT_TRANSLATE_NOOP("mbloop::LoopWindow", "PV \u2013 LT-101 level, %"),
     QT_TRANSLATE_NOOP("mbloop::LoopWindow", "Input register 1-2"), "IR 0",
     QT_TRANSLATE_NOOP("mbloop::LoopWindow", "float32 ABCD (high word first)"), "FC04",
     QT_TRANSLATE_NOOP("mbloop::LoopWindow", "Read only")},
    {QT_TRANSLATE_NOOP("mbloop::LoopWindow", "SP \u2013 LIC-101 setpoint, %"),
     QT_TRANSLATE_NOOP("mbloop::LoopWindow", "Holding register 1-2"), "HR 0", "float32 ABCD",
     QT_TRANSLATE_NOOP("mbloop::LoopWindow", "FC03 read, FC16 write"),
     QT_TRANSLATE_NOOP("mbloop::LoopWindow", "Read / write (0\u2013100)")},
    {QT_TRANSLATE_NOOP("mbloop::LoopWindow", "OUT \u2013 LIC-101 output, %"),
     QT_TRANSLATE_NOOP("mbloop::LoopWindow", "Holding register 3-4"), "HR 2", "float32 ABCD",
     QT_TRANSLATE_NOOP("mbloop::LoopWindow", "FC03 read, FC16 write"),
     QT_TRANSLATE_NOOP("mbloop::LoopWindow", "Read / write (0\u2013100); read only in AUTO")},
    {QT_TRANSLATE_NOOP("mbloop::LoopWindow", "LIC-101 A/M"),
     QT_TRANSLATE_NOOP("mbloop::LoopWindow", "Coil 1"), "CO 0",
     QT_TRANSLATE_NOOP("mbloop::LoopWindow", "bool (0 = Auto, 1 = Manual)"),
     QT_TRANSLATE_NOOP("mbloop::LoopWindow", "FC01 read, FC05 write"),
     QT_TRANSLATE_NOOP("mbloop::LoopWindow", "Read / write (also in AUTO)")},
    {QT_TRANSLATE_NOOP("mbloop::LoopWindow", "LIC-101 relay test"),
     QT_TRANSLATE_NOOP("mbloop::LoopWindow", "Coil 2"), "CO 1",
     QT_TRANSLATE_NOOP("mbloop::LoopWindow", "bool (0 = off, 1 = relay on)"),
     QT_TRANSLATE_NOOP("mbloop::LoopWindow", "FC01 read, FC05 write"),
     QT_TRANSLATE_NOOP("mbloop::LoopWindow", "Read / write")},
    {QT_TRANSLATE_NOOP("mbloop::LoopWindow", "Relay d \u2013 amplitude, % OUT"),
     QT_TRANSLATE_NOOP("mbloop::LoopWindow", "Holding register 5-6"), "HR 4", "float32 ABCD",
     QT_TRANSLATE_NOOP("mbloop::LoopWindow", "FC03 read, FC16 write"),
     QT_TRANSLATE_NOOP("mbloop::LoopWindow", "Read / write (0\u201350)")},
    {QT_TRANSLATE_NOOP("mbloop::LoopWindow", "Relay h \u2013 hysteresis, %"),
     QT_TRANSLATE_NOOP("mbloop::LoopWindow", "Holding register 7-8"), "HR 6", "float32 ABCD",
     QT_TRANSLATE_NOOP("mbloop::LoopWindow", "FC03 read, FC16 write"),
     QT_TRANSLATE_NOOP("mbloop::LoopWindow", "Read / write (0\u201310)")},
};

// Rows of the 1.4.2 registers: valve position and disturbances (texts shared by every process).
const char *const kPvGeneric = QT_TRANSLATE_NOOP("mbloop::LoopWindow", "PV \u2013 %1, %");
const char *const kStemSignal = QT_TRANSLATE_NOOP("mbloop::LoopWindow", "Valve position \u2013 %1, %");
const char *const kStemRegister = QT_TRANSLATE_NOOP("mbloop::LoopWindow", "Input register 3-4");
const char *const kDisturbanceRegister = QT_TRANSLATE_NOOP("mbloop::LoopWindow", "Holding register %1-%2");
const char *const kDisturbanceAccess =
    QT_TRANSLATE_NOOP("mbloop::LoopWindow", "Read / write (%1\u2013%2), also in AUTO");

const char *const kModbusNote = QT_TRANSLATE_NOOP(
    "mbloop::LoopWindow",
    "Each value is a 32-bit float on two registers: read or write both registers in one request "
    "(FC06 and half a float are refused). In Modbus Control tick Options \u203A Use 1-based register "
    "numbers, or open the example project of this loop (examples\\loop101.mbproj, flow201.mbproj or "
    "temp301.mbproj). The A/M coil is one bit: FC05 (or FC15 with one coil) "
    "switches the controller like the A/M button.");

/// Translated text of a marked register-table string.
QString regText(const char *source)
{
    return QCoreApplication::translate("mbloop::LoopWindow", source);
}
} // namespace

void LoopWindow::buildModbusPanel(QWidget *parent)
{
    m_modbusPanel = new QWidget(parent);
    m_modbusPanel->setObjectName(QStringLiteral("modbusPanel"));
    m_modbusPanel->setAttribute(Qt::WA_StyledBackground, true);
    m_modbusPanel->setStyleSheet(QStringLiteral(
        "#modbusPanel { background: #f3f6f9; border: 1px solid #aebbc7; border-radius: 4px; }"
        "#modbusPanel QLabel { background: transparent; }"));
    auto *lay = new QVBoxLayout(m_modbusPanel);
    lay->setContentsMargins(8, 4, 8, 6);
    lay->setSpacing(3);
    auto *title = new QLabel(tr("Modbus TCP \u2013 connect Modbus Control here"), m_modbusPanel);
    title->setStyleSheet(QStringLiteral("font: bold 12px 'Segoe UI'; color: #24425e;"));
    m_modbusConn = new QLabel(m_modbusPanel);
    m_modbusConn->setObjectName(QStringLiteral("modbusConnLabel"));
    m_modbusConn->setTextFormat(Qt::RichText);
    m_modbusConn->setStyleSheet(QStringLiteral("font: 12px 'Segoe UI'; color: #1d2227;"));
    auto *head = new QHBoxLayout;
    head->addWidget(title);
    head->addSpacing(16);
    head->addWidget(m_modbusConn, 1);
    lay->addLayout(head);

    m_modbusTable = new QTableWidget(0, 7, m_modbusPanel);
    m_modbusTable->setObjectName(QStringLiteral("modbusTable"));
    const QStringList headers{tr("Signal"), tr("Register (Modbus Control, 1-based)"),
                              tr("Address (0-based)"), tr("Type"), tr("Function codes"),
                              tr("Access"), tr("Value")};
    m_modbusTable->setHorizontalHeaderLabels(headers);
    const QStringList tips{
        tr("The value and where it comes from."),
        tr("Register number as Modbus Control shows it with Options > Use 1-based register "
           "numbers. A float32 takes two registers."),
        tr("Protocol address on the wire (0-based): IR = input register, HR = holding "
           "register. Use this if Modbus Control is in 0-based mode."),
        tr("float32 ABCD: IEEE 754, high word first (big-endian words)."),
        tr("FC03 = Read Holding Registers, FC04 = Read Input Registers, FC16 = Write "
           "Multiple Registers. FC06 (single register) is refused. FC01 = Read Coils, "
           "FC05 = Write Single Coil."),
        tr("What a client may do with the value."),
        tr("Current value in the simulator.")};
    for (int c = 0; c < 7; ++c) {
        m_modbusTable->horizontalHeaderItem(c)->setToolTip(tips.at(c));
    }
    m_modbusTable->verticalHeader()->hide();
    m_modbusTable->verticalHeader()->setDefaultSectionSize(20);
    m_modbusTable->horizontalHeader()->setStretchLastSection(false);
    m_modbusTable->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_modbusTable->horizontalHeader()->setSectionResizeMode(5, QHeaderView::Stretch);
    m_modbusTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_modbusTable->setSelectionMode(QAbstractItemView::NoSelection);
    m_modbusTable->setFocusPolicy(Qt::NoFocus);
    m_modbusTable->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_modbusTable->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_modbusTable->setWordWrap(false);
    m_modbusTable->setStyleSheet(QStringLiteral(
        "QTableWidget { background: white; color: #1d2227; gridline-color: #d5dde4; font: 12px 'Segoe UI'; }"
        "QTableWidget::item { color: #1d2227; }"
        "QHeaderView::section { background: #e3eaf0; color: #24425e; padding: 2px 6px; border: none;"
        " border-right: 1px solid #c4d0da; border-bottom: 1px solid #c4d0da; font: bold 11px 'Segoe UI'; }"));
    lay->addWidget(m_modbusTable);

    m_modbusNote = new QLabel(regText(kModbusNote), m_modbusPanel);
    m_modbusNote->setObjectName(QStringLiteral("modbusNote"));
    m_modbusNote->setWordWrap(true);
    m_modbusNote->setStyleSheet(QStringLiteral("color: #4a5a68; font: 11px 'Segoe UI';"));
    lay->addWidget(m_modbusNote);
    fillModbusRows();
}

void LoopWindow::fillModbusRows()
{
    static const QStringList tips = {
        tr("The value and where it comes from."),
        tr("Register number as Modbus Control shows it with Options > Use 1-based register "
           "numbers. A float32 takes two registers."),
        tr("Protocol address on the wire (0-based): IR = input register, HR = holding "
           "register. Use this if Modbus Control is in 0-based mode."),
        tr("float32 ABCD: IEEE 754, high word first (big-endian words)."),
        tr("FC03 = Read Holding Registers, FC04 = Read Input Registers, FC16 = Write "
           "Multiple Registers. FC06 (single register) is refused. FC01 = Read Coils, "
           "FC05 = Write Single Coil."),
        tr("What a client may do with the value."),
        tr("Current value in the simulator.")};
    const ProcessModel &proc = m_controller->loop().process();
    const QString tag = proc.regulatorTag();
    const bool level = m_controller->process() == ProcessKind::Level;
    const MeasurementInfo meas = proc.measurements().value(0);
    const ActuatorInfo act = proc.actuators().value(0);

    QList<std::array<QString, 6>> rows;
    for (int r = 0; r < kRegisterRowCount; ++r) {
        const RegisterRow &rr = kRegisterRows[r];
        std::array<QString, 6> cells = {regText(rr.signal), regText(rr.reg),     QString::fromUtf8(rr.addr),
                                        regText(rr.type),   regText(rr.fc),      regText(rr.access)};
        if (!level) {
            cells[0] = r == 0 ? regText(kPvGeneric).arg(meas.tag) : cells[0].replace(QStringLiteral("LIC-101"), tag);
        }
        rows.append(cells);
    }
    rows.append({regText(kStemSignal).arg(act.tag), regText(kStemRegister), QStringLiteral("IR 2"),
                 regText(kRegisterRows[0].type), regText(kRegisterRows[0].fc), regText(kRegisterRows[0].access)});
    m_disturbanceRows.clear();
    for (int slot = 0; slot < 3; ++slot) {
        for (const ParamSpec &spec : proc.paramSpecs()) {
            if (spec.disturbanceSlot != slot) {
                continue;
            }
            m_disturbanceRows.append(spec);
            const QString name = QCoreApplication::translate("mbloop::Process", spec.label);
            rows.append({spec.unit.isEmpty() ? name : name + QStringLiteral(", ") + spec.unit,
                         regText(kDisturbanceRegister).arg(9 + 2 * slot).arg(10 + 2 * slot),
                         QStringLiteral("HR %1").arg(8 + 2 * slot), regText("float32 ABCD"),
                         regText("FC03 read, FC16 write"),
                         regText(kDisturbanceAccess)
                             .arg(QString::number(spec.min), QString::number(spec.max))});
        }
    }

    m_modbusTable->clearContents();
    m_modbusTable->setRowCount(static_cast<int>(rows.size()));
    for (int r = 0; r < rows.size(); ++r) {
        for (int c = 0; c < 6; ++c) {
            auto *item = new QTableWidgetItem(rows[r][static_cast<size_t>(c)]);
            item->setFlags(Qt::ItemIsEnabled);
            item->setToolTip(tips.at(c));
            m_modbusTable->setItem(r, c, item);
        }
        auto *value = new QTableWidgetItem;
        value->setFlags(Qt::ItemIsEnabled);
        value->setToolTip(tips.at(6));
        value->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        QFont f = value->font();
        f.setBold(true);
        value->setFont(f);
        m_modbusTable->setItem(r, 6, value);
    }
    m_modbusTable->setFixedHeight(m_modbusTable->horizontalHeader()->sizeHint().height()
                                  + static_cast<int>(rows.size()) * 20 + 4);
}

void LoopWindow::showModbusHelp()
{
    QString html = QStringLiteral("<p><b>Modbus TCP</b><br>%1</p>").arg(m_modbusConn->text());
    html += QStringLiteral("<table cellspacing='0' cellpadding='4' border='1'><tr>");
    for (int c = 0; c < 6; ++c) {
        html += QStringLiteral("<th>%1</th>")
                    .arg(m_modbusTable->horizontalHeaderItem(c)->text().toHtmlEscaped());
    }
    html += QStringLiteral("</tr>");
    for (int r = 0; r < m_modbusTable->rowCount(); ++r) {
        html += QStringLiteral("<tr>");
        for (int c = 0; c < 6; ++c) {
            html += QStringLiteral("<td>%1</td>").arg(m_modbusTable->item(r, c)->text().toHtmlEscaped());
        }
        html += QStringLiteral("</tr>");
    }
    html += QStringLiteral("</table><p>%1</p>").arg(regText(kModbusNote).toHtmlEscaped());
    QMessageBox box(QMessageBox::Information, tr("Modbus registers"), html,
                    QMessageBox::Ok, this);
    box.setTextFormat(Qt::RichText);
    box.exec();
}

void LoopWindow::setServerStatus(const QString &text)
{
    m_serverStatus = text;
    refresh();
}

void LoopWindow::syncControls()
{
    if (m_controller->process() != ProcessKind::Level) {
        syncParamBar();
    } else {
        const LoopParams &p = m_controller->model().params();
    {
        const QSignalBlocker b(m_hvSlider);
        if (!m_hvSlider->isSliderDown()) {
            m_hvSlider->setValue(static_cast<int>(std::lround(p.hvOpeningPct)));
        }
    }
    {
        const QSignalBlocker b(m_pumpSlider);
        if (!m_pumpSlider->isSliderDown()) {
            m_pumpSlider->setValue(static_cast<int>(std::lround(p.pumpSpeedPct)));
        }
    }
    const bool pumpOutlet = p.outletMode == OutletMode::Pump;
    {
        const QSignalBlocker b(m_outletFlowSlider);
        if (!m_outletFlowSlider->isSliderDown()) {
            m_outletFlowSlider->setValue(static_cast<int>(std::lround(p.outletPumpLpm)));
        }
    }
    m_outletFlowValue->setText(QStringLiteral("%1").arg(m_outletFlowSlider->value()));
    m_outletLabel->setText(pumpOutlet ? tr("Outlet pump flow (L/min)") : QStringLiteral("HV-102"));
    m_hvSlider->setVisible(!pumpOutlet);
    m_hvValue->setVisible(!pumpOutlet);
    m_outletFlowSlider->setVisible(pumpOutlet);
    m_outletFlowValue->setVisible(pumpOutlet);
    m_hvValue->setText(QStringLiteral("%1 %").arg(m_hvSlider->value()));
    m_pumpValue->setText(QStringLiteral("%1 %").arg(m_pumpSlider->value()));
    }
    {
        const QSignalBlocker b(m_speedCombo);
        const int idx = m_speedCombo->findData(m_controller->speedFactor());
        if (idx >= 0) {
            m_speedCombo->setCurrentIndex(idx);
        }
    }
    {
        const QSignalBlocker b(m_pauseButton);
        m_pauseButton->setChecked(m_controller->isPaused());
        m_pauseButton->setText(m_controller->isPaused() ? tr("Run") : tr("Pause"));
    }
}

void LoopWindow::refresh()
{
    currentSchematic()->refresh(*m_controller);
    m_faceplate->refresh();
    syncControls();
    m_timeLabel->setText(QStringLiteral("t = %1 s").arg(m_controller->loop().timeS(), 0, 'f', 1));
    {
        const LoopServer &srv = m_controller->server();
        if (srv.port() != 0) {
            const int n = srv.clientCount();
            //: %1 = host address, %2 = port; %n = number of connected clients
            m_modbusConn->setText(
                tr("Server <b>%1 : %2</b> &nbsp;&nbsp; Unit 1 (any unit answered) "
                   "&nbsp;&nbsp;\u2013&nbsp;&nbsp; %n client(s) connected", nullptr, n)
                    .arg(srv.host().toHtmlEscaped())
                    .arg(srv.port()));
        } else {
            m_modbusConn->setText(
                QStringLiteral("<span style='color:#c0392b;'><b>%1</b></span>")
                    .arg(tr("Server not running: %1").arg(m_serverStatus.toHtmlEscaped())));
        }
        const ControlLoop &loop = m_controller->loop();
        auto setValue = [this](int row, const QString &text) {
            if (row < m_modbusTable->rowCount()) {
                m_modbusTable->item(row, 6)->setText(text);
            }
        };
        setValue(0, pct1(loop.pvPct()) + QStringLiteral(" %"));
        setValue(1, pct1(loop.spPct()) + QStringLiteral(" %"));
        setValue(2, pct1(loop.outPct()) + QStringLiteral(" %"));
        setValue(3, loop.isAuto() ? tr("0 = Auto") : tr("1 = Manual"));
        setValue(4, loop.isRelay() ? tr("1 = Relay on") : tr("0 = Off"));
        setValue(5, pct1(loop.relay().dPct) + QStringLiteral(" %"));
        setValue(6, pct1(loop.relay().hPct) + QStringLiteral(" %"));
        setValue(kRegisterRowCount, pct1(loop.stemPct()) + QStringLiteral(" %"));
        for (int i = 0; i < m_disturbanceRows.size(); ++i) {
            const ParamSpec &spec = m_disturbanceRows.at(i);
            const QString unit = spec.unit.isEmpty() ? QString() : QLatin1Char(' ') + spec.unit;
            setValue(kRegisterRowCount + 1 + i,
                     QString::number(loop.process().param(spec.key), 'f', spec.decimals) + unit);
        }
        m_modbusTable->item(2, 5)->setText(loop.isAuto()    ? tr("Read only (AUTO)")
                                           : loop.isRelay() ? tr("Read only (RELAY)")
                                                            : regText(kRegisterRows[2].access));
    }
    if (!m_serverStatus.isEmpty()) {
        QString msg = m_serverStatus;
        if (m_controller->server().port() != 0) { // running: a client count only means something then
            const int n = m_controller->server().clientCount();
            msg = tr("%1, %n client(s)", nullptr, n).arg(m_serverStatus);
        }
        if (statusBar()->currentMessage() != msg) {
            statusBar()->showMessage(msg);
        }
    }
}

void LoopWindow::openScenario()
{
    const QString path = m_openFileName(tr("Open scenario"));
    if (path.isEmpty()) {
        return;
    }
    QString error;
    const auto scenario = loadScenario(path, &error);
    if (!scenario) {
        m_warning(tr("Open scenario"), error);
        return;
    }
    if (scenario->process != m_controller->process()) {
        const auto proc = createProcess(scenario->process);
        const QString name = QCoreApplication::translate("mbloop::Process", proc->title());
        if (!m_question(tr("Open scenario"),
                        tr("This scenario is for %1. Switch loops? The current loop's settings and "
                           "state are lost (save a scenario first to keep them).")
                            .arg(name))) {
            return;
        }
    }
    m_controller->loadScenario(*scenario);
    m_faceplate->refresh(true); // a focused field too: its text is from before the scenario
    refresh();
}

void LoopWindow::saveScenario()
{
    QString path = m_saveFileName(tr("Save scenario"));
    if (path.isEmpty()) {
        return;
    }
    if (QFileInfo(path).suffix().isEmpty()) {
        path += QStringLiteral(".mbloop");
    }
    QString error;
    if (!mbloop::saveScenario(path, m_controller->currentScenario(), &error)) {
        m_warning(tr("Save scenario"), error);
    }
}

} // namespace mbloop
