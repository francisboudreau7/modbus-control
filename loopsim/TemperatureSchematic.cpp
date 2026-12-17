#include "TemperatureSchematic.h"

#include "LoopController.h"
#include "TemperatureProcess.h"

#include <QCoreApplication>
#include <QGraphicsEllipseItem>
#include <QGraphicsItemGroup>
#include <QGraphicsLineItem>
#include <QGraphicsPathItem>
#include <QGraphicsPolygonItem>
#include <QGraphicsRectItem>
#include <QGraphicsScene>
#include <QGraphicsSimpleTextItem>
#include <QGraphicsView>
#include <QPainter>
#include <QPainterPath>
#include <QResizeEvent>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace mbloop {

namespace {

constexpr double kSceneW = 1040.0;
constexpr double kSceneH = 650.0;

// TK-301 geometry (scene units).
constexpr double kTkLeft = 400.0;
constexpr double kTkRight = 600.0;
constexpr double kTkTop = 170.0;
constexpr double kTkBottom = 440.0;
constexpr double kWaterTop = 205.0; // the tank is always full (constant volume)
constexpr double kSteamY = 340.0;   // steam supply line
constexpr double kCondY = 400.0;    // condensate line
constexpr double kValveX = 820.0;

const QColor kInk(35, 45, 60);
const QColor kSignal(40, 90, 150);
const QColor kCold(70, 150, 220);
const QColor kHot(225, 70, 50);

QString pct1(double v) { return QString::number(v, 'f', 1); }
QString ma2(double pct) { return QString::number(4.0 + 16.0 * pct / 100.0, 'f', 2); }

QColor waterColor(double tempC, int alpha)
{
    const double t = std::clamp(tempC / 100.0, 0.0, 1.0);
    auto mix = [t](int a, int b) { return static_cast<int>(std::lround(a + (b - a) * t)); };
    return QColor(mix(kCold.red(), kHot.red()), mix(kCold.green(), kHot.green()),
                  mix(kCold.blue(), kHot.blue()), alpha);
}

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

TemperatureSchematic::TemperatureSchematic(QWidget *parent) : ProcessSchematic(parent)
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

void TemperatureSchematic::build()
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

    // --- Process lines ----------------------------------------------------------------------
    const double inletY = 260.0;
    pipe({{60, inletY}, {kTkLeft, inletY}}, pipePen);             // inlet water
    pipe({{990, kSteamY}, {kValveX + 22, kSteamY}}, pipePen);     // steam supply
    pipe({{kValveX - 22, kSteamY}, {kTkRight, kSteamY}}, pipePen); // steam to the coil
    pipe({{kTkRight, kCondY}, {700, kCondY}}, pipePen);           // condensate
    pipe({{470, kTkBottom}, {470, 560}, {60, 560}}, pipePen);     // outlet pipe to the process
    arrow({200, inletY}, {1, 0});
    arrow({930, kSteamY}, {-1, 0});
    arrow({700, kCondY}, {1, 0});
    arrow({470, 500}, {0, 1});
    arrow({130, 560}, {-1, 0});
    text(QString(), 62, inletY - 36, 12, false, QStringLiteral("inlet-value"));
    text(tr("Inlet water"), 62, inletY + 8, 11);
    text(tr("To the process"), 62, 566, 11);
    text(tr("Steam"), 940, kSteamY - 26, 11);
    text(tr("condensate"), 610, kCondY + 6, 11);
    text(QString(), 850, kSteamY - 40, 12, false, QStringLiteral("steam-value"));

    // --- TK-301: water, outline, agitator, coil ----------------------------------------------
    {
        m_water = m_scene->addRect(QRectF(kTkLeft + 1.5, kWaterTop, kTkRight - kTkLeft - 3.0,
                                          kTkBottom - kWaterTop - 1.5),
                                   Qt::NoPen, waterColor(15.0, 170));
        m_water->setZValue(0.5);
        QPainterPath tankPath;
        tankPath.addRoundedRect(QRectF(kTkLeft, kTkTop, kTkRight - kTkLeft, kTkBottom - kTkTop), 6, 6);
        auto *tank = m_scene->addPath(tankPath, QPen(kInk, 3), Qt::NoBrush);
        tank->setData(0, QStringLiteral("TK-301"));
        tank->setZValue(1);
        text(QStringLiteral("TK-301"), kTkLeft + 10, kTkBottom + 6, 14, true);

        // Agitator: motor, shaft and two blades.
        const double ax = 545.0;
        auto *motor = m_scene->addEllipse(ax - 14, kTkTop - 30, 28, 28, QPen(kInk, 2), QColor(255, 255, 255));
        motor->setZValue(4);
        text(QStringLiteral("M"), ax - 6, kTkTop - 28, 14, true)->setZValue(6);
        auto *shaft = m_scene->addLine(ax, kTkTop - 2, ax, 300, QPen(kInk, 2));
        shaft->setZValue(3);
        auto *blades = m_scene->addLine(ax - 20, 300, ax + 20, 300, QPen(kInk, 4));
        blades->setZValue(3);

        // Steam coil: a U with a middle run, entering and leaving through the right wall.
        QPainterPath coil;
        coil.moveTo(kTkRight, kSteamY);
        coil.lineTo(450, kSteamY);
        coil.lineTo(450, kCondY);
        coil.lineTo(kTkRight, kCondY);
        m_coil = m_scene->addPath(coil, QPen(QColor(160, 50, 40), 3.5, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin));
        m_coil->setData(0, QStringLiteral("coil"));
        m_coil->setZValue(2.5);
        text(tr("Coil"), 455, kSteamY + 8, 11);

        text(QString(), 412, kWaterTop + 8, 16, true, QStringLiteral("tank-value"));
        auto *boil = text(tr("Boiling!"), 412, kTkTop + 10, 16, true, QStringLiteral("boiling"));
        boil->setBrush(QColor(200, 30, 30));
        boil->setVisible(false);
    }

    // --- TV-301 -----------------------------------------------------------------------------
    {
        const double x = kValveX;
        const double y = kSteamY;
        QPainterPath body;
        body.addPolygon(QPolygonF({QPointF(x - 22, y - 14), QPointF(x, y), QPointF(x - 22, y + 14),
                                   QPointF(x - 22, y - 14)}));
        body.addPolygon(QPolygonF({QPointF(x + 22, y - 14), QPointF(x, y), QPointF(x + 22, y + 14),
                                   QPointF(x + 22, y - 14)}));
        auto *b = m_scene->addPath(body, QPen(kInk, 2), QColor(255, 255, 255));
        b->setData(0, QStringLiteral("TV-301"));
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
        text(QStringLiteral("TV-301"), x - 90, 262, 14, true, QStringLiteral("tv-title"));
        text(QString(), x - 90, y + 38, 12, false, QStringLiteral("tv-value"));
        text(QString(), x - 90, y + 56, 12, false, QStringLiteral("tv-position"));
    }

    // --- TT-301 in a thermowell on the outlet pipe -------------------------------------------
    {
        const double cx = 250.0;
        const double cy = 430.0;
        auto *thermowell = m_scene->addRect(QRectF(cx - 7, 548, 14, 24), QPen(kInk, 2), QColor(255, 255, 255));
        thermowell->setZValue(4);
        auto *line = m_scene->addLine(cx, cy + 26, cx, 548, QPen(kInk, 2));
        line->setZValue(3);
        bubble(cx, cy, QStringLiteral("TT"), QStringLiteral("301"), false, QStringLiteral("TT-301"));
        text(QString(), cx + 12, 475, 12, false, QStringLiteral("tt-value"));
    }

    // --- TIC-301 and signal lines -------------------------------------------------------------
    {
        const double tx = 250.0;
        const double ty = 100.0;
        auto *tic = bubble(tx, ty, QStringLiteral("TIC"), QStringLiteral("301"), true, QStringLiteral("TIC-301"));
        tic->setZValue(4);
        text(QString(), tx + 40, ty - 40, 12, false, QStringLiteral("tic-value"));
        // TT-301 -> TIC-301 -> TV-301 actuator.
        pipe({{tx, 404}, {tx, ty + 26}}, signalPen);
        pipe({{tx + 26, ty}, {kValveX, ty}, {kValveX, kSteamY - 60}}, signalPen);
        arrow({tx, 300}, {0, -1}, kSignal);
        arrow({600, ty}, {1, 0}, kSignal);
        arrow({kValveX, 220}, {0, 1}, kSignal);
    }

    // --- Process data (hidden by default) ---------------------------------------------------
    {
        auto *group = new QGraphicsItemGroup;
        m_scene->addItem(group);
        group->setData(0, QStringLiteral("process-data"));
        auto *bg = new QGraphicsRectItem(-8, -6, 250, 150);
        bg->setBrush(QColor(255, 255, 255, 230));
        bg->setPen(QPen(QColor(150, 160, 175), 1));
        group->addToGroup(bg);
        auto *t = text(QString(), 0, 0, 12, false, QStringLiteral("process-data"));
        group->addToGroup(t);
        group->setPos(740, 450);
        group->setZValue(8);
        group->setVisible(false);
        m_processGroup = group;
    }
}

void TemperatureSchematic::refresh(const LoopController &controller)
{
    if (controller.process() != ProcessKind::Temperature)
        return; // a schematic only draws its own process
    const ProcessModel &model = controller.loop().process();
    if (model.kind() != ProcessKind::Temperature)
        return;
    const auto &proc = static_cast<const TemperatureProcess &>(model);
    const TemperatureState &s = proc.state();
    const TemperatureParams &p = proc.params();
    const ControlLoop &loop = controller.loop();
    const MeasurementInfo tt = proc.measurements().value(0);
    auto toC = [&tt](double pct) { return tt.rangeLo + pct / 100.0 * (tt.rangeHi - tt.rangeLo); };
    const QString degC = QString::fromUtf8("\xC2\xB0" "C");

    auto set = [this](const char *name, const QString &str) {
        if (auto *t = m_labels.value(QString::fromLatin1(name)))
            t->setText(str);
    };
    set("inlet-value", QStringLiteral("%1 %2  %3 L/min").arg(pct1(p.inletTempC), degC, pct1(p.throughFlowLpm)));
    set("tank-value", QStringLiteral("%1 %2").arg(pct1(s.tankTempC), degC));
    set("steam-value", QStringLiteral("%1 bar  %2 kg/h")
                           .arg(p.steamPressureBar, 0, 'f', 2)
                           .arg(s.steamFlowKgH, 0, 'f', 0));
    set("tv-value", tr("OUT %1 %  %2 mA").arg(pct1(loop.outPct()), ma2(loop.outPct())));
    set("tv-position", tr("Position %1 %").arg(pct1(s.stemPct)));
    set("tt-value", QStringLiteral("%1 %2  %3 mA").arg(pct1(toC(s.pvPct)), degC, ma2(s.pvPct)));
    set("tic-value", QStringLiteral("PV %1 %4  SP %2 %4  OUT %3 %")
                         .arg(pct1(toC(s.pvPct)), pct1(toC(loop.spPct())), pct1(loop.outPct()), degC));
    if (auto *boil = m_labels.value(QStringLiteral("boiling")))
        boil->setVisible(s.boiling);

    QString pdText;
    for (const StateValue &v : proc.stateValues()) {
        if (!pdText.isEmpty())
            pdText += QLatin1Char('\n');
        pdText += QStringLiteral("%1: %2 %3")
                    .arg(QCoreApplication::translate("mbloop::Process", v.label))
                    .arg(v.value, 0, 'f', v.decimals)
                    .arg(v.unit);
    }
    set("process-data", pdText);

    // Water colour: blue (cold) to red (hot); the coil glows with the steam flow.
    m_water->setBrush(waterColor(s.tankTempC, 170));
    const int glow = static_cast<int>(std::lround(std::clamp(s.coilHeatKw / 120.0, 0.0, 1.0) * 80.0));
    m_coil->setPen(QPen(QColor(110 + glow, 50, 40), 3.5, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin));
}

void TemperatureSchematic::setProcessDataVisible(bool visible)
{
    m_processData = visible;
    if (m_processGroup)
        m_processGroup->setVisible(visible);
}

bool TemperatureSchematic::processDataVisible() const { return m_processData; }

QString TemperatureSchematic::labelText(const QString &name) const
{
    const auto *t = m_labels.value(name, nullptr);
    if (!t || !t->isVisible())
        return {};
    return t->text();
}

QGraphicsView *TemperatureSchematic::view() const { return m_view; }

} // namespace mbloop
