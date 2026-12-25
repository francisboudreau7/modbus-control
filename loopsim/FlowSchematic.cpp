#include "FlowSchematic.h"

#include "FlowProcess.h"
#include "LoopController.h"
#include "LoopModel.h"

#include <QCoreApplication>
#include <QGraphicsEllipseItem>
#include <QGraphicsItemGroup>
#include <QGraphicsPathItem>
#include <QGraphicsPolygonItem>
#include <QGraphicsRectItem>
#include <QGraphicsScene>
#include <QGraphicsSimpleTextItem>
#include <QGraphicsView>
#include <QPainter>
#include <QResizeEvent>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace mbloop {

namespace {

constexpr double kSceneW = 1040.0;
constexpr double kSceneH = 650.0;

constexpr double kBaseTop = 560.0;
constexpr double kBaseBottom = 620.0;
constexpr double kBaseWaterTop = 578.0;

const QColor kInk(35, 45, 60);
const QColor kWater(70, 150, 220);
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

} // namespace

FlowSchematic::FlowSchematic(QWidget *parent) : ProcessSchematic(parent)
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

void FlowSchematic::build()
{
    const QPen pipePen(kInk, 2, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin);
    const QPen signalPen(kSignal, 1.5, Qt::DashLine);
    const QPen sensePen(kInk, 1.2);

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

    // --- TK-201 base tank: open top U shape, constant water ---------------------------------
    auto *baseWater = m_scene->addRect(QRectF(40, kBaseWaterTop, 900, kBaseBottom - kBaseWaterTop),
                                       Qt::NoPen, QColor(kWater.red(), kWater.green(), kWater.blue(), 150));
    baseWater->setZValue(0);
    QPainterPath base;
    base.moveTo(40, kBaseTop);
    base.lineTo(40, kBaseBottom);
    base.lineTo(940, kBaseBottom);
    base.lineTo(940, kBaseTop);
    auto *baseItem = m_scene->addPath(base, QPen(kInk, 3, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin));
    baseItem->setData(0, QStringLiteral("TK-201"));
    baseItem->setZValue(1);
    text(QStringLiteral("TK-201"), 820, 590, 14, true);
    text(tr("Base tank"), 122, 590, 11); // right of the suction pipe

    // --- Process lines: tank -> P-201 -> FCV-201 -> FE-201 -> HV-202 -> back to the tank ------
    pipe({{110, 610}, {110, 492}}, pipePen);                          // suction
    pipe({{132, 470}, {240, 470}, {240, 110}, {338, 110}}, pipePen);  // pump -> FCV
    pipe({{382, 110}, {800, 110}, {800, 286}}, pipePen);              // FCV -> FE -> down
    pipe({{800, 314}, {800, kBaseWaterTop}}, pipePen);                // HV -> TK-201
    arrow({110, 545}, {0, -1});
    arrow({190, 470}, {1, 0});
    arrow({240, 290}, {0, -1});
    arrow({440, 110}, {1, 0});
    arrow({680, 110}, {1, 0});
    arrow({800, 200}, {0, 1});
    arrow({800, 450}, {0, 1});

    // --- P-201 pump -------------------------------------------------------------------------
    {
        auto *c = m_scene->addEllipse(88, 448, 44, 44, QPen(kInk, 2), QColor(255, 255, 255));
        c->setData(0, QStringLiteral("P-201"));
        c->setZValue(4);
        auto *tri = m_scene->addPolygon(QPolygonF({QPointF(100, 456), QPointF(100, 484), QPointF(126, 470)}),
                                        QPen(kInk, 1.5), kInk);
        tri->setZValue(5);
        text(QStringLiteral("P-201"), 62, 418, 14, true, QStringLiteral("pump-title"));
        text(QString(), 124, 500, 12, false, QStringLiteral("pump-value"));
    }

    // --- FCV-201 ---------------------------------------------------------------------------
    {
        const double x = 360.0;
        const double y = 110.0;
        QPainterPath body;
        body.addPolygon(QPolygonF({QPointF(x - 22, y - 14), QPointF(x, y), QPointF(x - 22, y + 14),
                                   QPointF(x - 22, y - 14)}));
        body.addPolygon(QPolygonF({QPointF(x + 22, y - 14), QPointF(x, y), QPointF(x + 22, y + 14),
                                   QPointF(x + 22, y - 14)}));
        auto *b = m_scene->addPath(body, QPen(kInk, 2), QColor(255, 255, 255));
        b->setData(0, QStringLiteral("FCV-201"));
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
        text(QStringLiteral("FCV-201"), 262, 66, 14, true, QStringLiteral("fcv-title"));
        text(QString(), 290, 150, 12, false, QStringLiteral("fcv-value"));
        text(QString(), 290, 168, 12, false, QStringLiteral("fcv-position"));
    }

    // --- FE-201 orifice plate and FT-201 -----------------------------------------------------
    {
        const double x = 520.0;
        const double y = 110.0;
        auto *bar1 = m_scene->addLine(x - 5, y - 12, x - 5, y + 12, QPen(kInk, 3));
        auto *bar2 = m_scene->addLine(x + 5, y - 12, x + 5, y + 12, QPen(kInk, 3));
        bar1->setData(0, QStringLiteral("FE-201"));
        bar2->setData(0, QStringLiteral("FE-201"));
        bar1->setZValue(4);
        bar2->setZValue(4);
        text(QStringLiteral("FE-201"), x - 28, y + 18, 14, true);
        // Impulse lines up to the transmitter, then its dashed output to the regulator.
        pipe({{x - 5, y - 12}, {x - 5, 84}, {620, 84}, {620, 71}}, sensePen);
        pipe({{x + 5, y - 12}, {x + 5, 90}}, sensePen);
        auto *ft = bubble(620, 45, QStringLiteral("FT"), QStringLiteral("201"), false,
                          QStringLiteral("FT-201"));
        ft->setZValue(4);
        text(QString(), 652, 38, 12, false, QStringLiteral("ft-value"));
    }

    // --- HV-202 -----------------------------------------------------------------------------
    {
        const double x = 800.0;
        const double y = 300.0;
        QPainterPath body;
        body.addPolygon(QPolygonF({QPointF(x - 12, y - 14), QPointF(x, y), QPointF(x + 12, y - 14),
                                   QPointF(x - 12, y - 14)}));
        body.addPolygon(QPolygonF({QPointF(x - 12, y + 14), QPointF(x, y), QPointF(x + 12, y + 14),
                                   QPointF(x - 12, y + 14)}));
        auto *b = m_scene->addPath(body, QPen(kInk, 2), QColor(255, 255, 255));
        b->setData(0, QStringLiteral("HV-202"));
        b->setZValue(4);
        auto *stem = m_scene->addLine(x, y, x - 22, y, QPen(kInk, 2));
        stem->setZValue(3);
        auto *bar = m_scene->addLine(x - 22, y - 9, x - 22, y + 9, QPen(kInk, 3));
        bar->setZValue(3);
        text(QStringLiteral("HV-202"), x - 100, y - 24, 14, true, QStringLiteral("hv-title"));
        text(QString(), x - 100, y - 6, 12, false, QStringLiteral("hv-value"));
    }

    // --- FIC-201 and signal lines ------------------------------------------------------------
    {
        auto *fic = bubble(450, 45, QStringLiteral("FIC"), QStringLiteral("201"), true,
                           QStringLiteral("FIC-201"));
        fic->setZValue(4);
        text(QString(), 330, 0, 12, false, QStringLiteral("fic-value"));
        // Dashed electric signals: FT-201 -> FIC-201 -> FCV-201 actuator.
        pipe({{594, 45}, {476, 45}}, signalPen);
        pipe({{424, 45}, {360, 45}, {360, 70}}, signalPen);
        arrow({540, 45}, {-1, 0}, kSignal);
        arrow({392, 45}, {-1, 0}, kSignal);
        arrow({360, 62}, {0, 1}, kSignal);
    }

    // --- Process data (hidden by default) ---------------------------------------------------
    {
        auto *group = new QGraphicsItemGroup;
        m_scene->addItem(group);
        group->setData(0, QStringLiteral("process-data"));
        auto *bg = new QGraphicsRectItem(-8, -6, 250, 108);
        bg->setBrush(QColor(255, 255, 255, 230));
        bg->setPen(QPen(QColor(150, 160, 175), 1));
        group->addToGroup(bg);
        auto *t = text(QString(), 0, 0, 12, false, QStringLiteral("process-data"));
        group->addToGroup(t);
        group->setPos(330, 232);
        group->setZValue(8);
        group->setVisible(false);
        m_processGroup = group;
    }
}

void FlowSchematic::refresh(const LoopController &controller)
{
    if (controller.process() != ProcessKind::Flow)
        return; // a schematic only draws its own process
    const auto &process = static_cast<const FlowProcess &>(controller.loop().process());
    const FlowState &s = process.state();
    const FlowParams &p = process.params();
    const double pvPct = controller.loop().pvPct();
    const double spPct = controller.loop().spPct();
    const double outPct = controller.loop().outPct();
    const double range = loop201::kFtRangeLpm;

    auto set = [this](const char *name, const QString &str) {
        if (auto *t = m_labels.value(QString::fromLatin1(name)))
            t->setText(str);
    };
    set("ft-value", tr("%1 L/min  %2 mA").arg(pct1(pvPct * range / 100.0), ma2(pvPct)));
    set("fcv-value", tr("OUT %1 %  %2 mA").arg(pct1(outPct), ma2(outPct)));
    set("fcv-position", tr("Position %1 %").arg(pct1(s.stemPct)));
    set("hv-value", tr("%1 % open").arg(p.hvOpeningPct, 0, 'f', 0));
    set("pump-value", QStringLiteral("%1 %  %2 bar")
                          .arg(QString::number(p.pumpSpeedPct, 'f', 0), QString::number(s.pumpPressureBar, 'f', 2)));
    set("fic-value", tr("PV %1 L/min  SP %2 L/min  OUT %3 %")
                         .arg(pct1(pvPct * range / 100.0), pct1(spPct * range / 100.0), pct1(outPct)));

    QStringList lines;
    for (const StateValue &v : process.stateValues()) {
        lines << QStringLiteral("%1: %2 %3")
                     .arg(QCoreApplication::translate("mbloop::Process", v.label),
                          QString::number(v.value, 'f', v.decimals), v.unit);
    }
    set("process-data", lines.join(QLatin1Char('\n')));
}

void FlowSchematic::setProcessDataVisible(bool visible)
{
    m_processData = visible;
    if (m_processGroup)
        m_processGroup->setVisible(visible);
}

bool FlowSchematic::processDataVisible() const { return m_processData; }

QString FlowSchematic::labelText(const QString &name) const
{
    const auto *t = m_labels.value(name, nullptr);
    if (!t || !t->isVisible())
        return {};
    return t->text();
}

QGraphicsView *FlowSchematic::view() const { return m_view; }

} // namespace mbloop
