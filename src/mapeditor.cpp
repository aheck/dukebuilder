#include "effectlinks.h"
#include "playerclearance.h"
#include "dukescale.h"
#include "mapeditor.h"
#include <QInputDialog>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QPushButton>
#include <QLabel>
#include <QHBoxLayout>
#include "mapsave.h"
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QFileInfo>
#include <QDir>
#include <QSaveFile>
#include <QFile>

#include <QApplication>
#include <QMenu>
#include <QCursor>
#include <QGraphicsEllipseItem>
#include <QGraphicsLineItem>
#include <QGraphicsPathItem>
#include <QGraphicsPolygonItem>
#include <QGraphicsRectItem>
#include <QGraphicsSceneHoverEvent>
#include <QGraphicsSimpleTextItem>
#include <QFocusEvent>
#include <QHideEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QProxyStyle>
#include <QScrollBar>
#include <QStyleOption>
#include <QWheelEvent>
#include <QTimer>
#include <QDateTime>
#include <QSignalBlocker>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <tuple>

namespace {
constexpr qreal sceneExtent = 131072.0;
// 100% is a room-scale working view: 1024 Build units occupy about 82 pixels.
constexpr qreal baseZoomScale = 0.08;
constexpr qreal minimumZoomScale = 0.001;
constexpr qreal maximumZoomScale = 64.0;
constexpr qreal vertexRadiusPixels = 3.5;
constexpr qreal hoveredVertexRadiusPixels = 5.0;
constexpr qreal snapRadiusPixels = 10.0;
constexpr qreal wallHitWidth = 10.0;
constexpr int vertexIdRole = Qt::UserRole;
constexpr int wallIdRole = Qt::UserRole + 1;
constexpr int sectorIdRole = Qt::UserRole + 2;
constexpr int spriteIdRole = Qt::UserRole + 3;

const QColor wallColor(226, 231, 240);
const QColor twoSidedWallColor(235, 55, 65);
const QColor vertexColor(255, 190, 72);
const QColor hoverColor(80, 210, 255);
const QColor selectedColor(255, 110, 92);
const QColor sectorColor(50, 116, 158, 38);

std::optional<MapDocument::SectorId>
sectorAtPosition(const MapDocument &document, const QPointF &position,
                 const std::optional<std::set<MapDocument::SectorId>> &scope = std::nullopt)
{
    std::optional<MapDocument::SectorId> found;
    for (MapDocument::SectorId id = 0; id < document.sectors().size(); ++id) {
        if (scope && !scope->count(id)) {
            continue;
        }
        const auto path = document.sectorPath(id);
        if (!path.contains(position)) {
            continue;
        }
        if (found) {
            return std::nullopt;
        }
        found = id;
    }
    return found;
}

QString roomDimensions(const MapDocument &map, const MapDocument::Sector &sector)
{
    const auto [low, high] = PlayerClearance::Gap(map, sector).range(map, sector);
    return QString("ceiling %1, floor %2 · %3").arg(sector.ceilingz).arg(sector.floorz)
        .arg(DukeScale::describe(low, high));
}

// Keep arrow stepping in Build Z while allowing signed Duke measurements.
class HeightSpinBox final : public QSpinBox {
protected:
    QValidator::State validate(QString &input, int &pos) const override
    {
        const auto z = DukeScale::parseZ(input);
        if (z && *z >= minimum() && *z <= maximum() && *z == std::round(*z)) {
            return QValidator::Acceptable;
        }
        if (input.contains('.') || input.endsWith('d', Qt::CaseInsensitive) || z) {
            return QValidator::Intermediate;
        }
        return QSpinBox::validate(input, pos);
    }

    int valueFromText(const QString &text) const override
    {
        const auto z = DukeScale::parseZ(text);
        if (z && *z >= minimum() && *z <= maximum()) {
            return int(*z);
        }
        return QSpinBox::valueFromText(text);
    }
};

class LineLengthItem final : public QGraphicsSimpleTextItem {
public:
    explicit LineLengthItem(QGraphicsItem *parent) : QGraphicsSimpleTextItem(parent)
    {
        setFlag(ItemIgnoresTransformations);
        setAcceptedMouseButtons(Qt::NoButton);
        setBrush(QColor(80, 210, 255));
    }

    void paint(QPainter *painter, const QStyleOptionGraphicsItem *option, QWidget *widget) override
    {
        painter->fillRect(boundingRect(), QColor(24, 26, 31, 235));
        QGraphicsSimpleTextItem::paint(painter, option, widget);
    }
};

QPen cosmeticPen(const QColor &color, qreal width)
{
    QPen pen(color, width);
    pen.setCosmetic(true);
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    return pen;
}

class OutlineRubberBandStyle final : public QProxyStyle {
public:
    OutlineRubberBandStyle() : QProxyStyle()
    {
    }

    void drawControl(ControlElement element, const QStyleOption *option, QPainter *painter,
                     const QWidget *widget = nullptr) const override
    {
        if (element != CE_RubberBand) {
            QProxyStyle::drawControl(element, option, painter, widget);
            return;
        }

        painter->save();
        painter->setBrush(Qt::NoBrush);
        painter->setPen(cosmeticPen(hoverColor, 1.0));
        painter->drawRect(option->rect.adjusted(0, 0, -1, -1));
        painter->restore();
    }
};

class WallSideMarker final : public QGraphicsItem {
public:
    explicit WallSideMarker(QGraphicsItem *parent) : QGraphicsItem(parent)
    {
        setAcceptedMouseButtons(Qt::NoButton);
        setZValue(2.0);
    }

    QRectF boundingRect() const override
    {
        return {-14.0, -14.0, 28.0, 28.0};
    }

    void setDirection(const QPointF &direction)
    {
        m_direction = direction;
        update();
    }

    void paint(QPainter *painter, const QStyleOptionGraphicsItem *, QWidget *) override
    {
        if (!scene() || scene()->views().isEmpty()) {
            return;
        }
        // The marker stays pixel-sized, but its direction must follow the view's
        // transform just like the wall does.
        const QTransform transform = parentItem()->deviceTransform(scene()->views().front()->viewportTransform());
        const QPointF direction = transform.map(m_direction) - transform.map(QPointF());
        const qreal length = std::hypot(direction.x(), direction.y());
        if (length == 0.0) {
            return;
        }
        painter->setPen(cosmeticPen(selectedColor, 2.0));
        painter->drawLine(QPointF(), direction / length * 12.0);
    }

private:
    QPointF m_direction;
};

class WallItem final : public QGraphicsLineItem {
public:
    WallItem(const QLineF &line, const MapDocument &map, MapDocument::WallId id)
        : QGraphicsLineItem(line), m_map(map), m_twoSided(map.walls()[id].isTwoSided())
    {
        // Scene geometry is immutable: edits replace items in rebuildScene().
        // Qt asks for bounds frequently while panning and hit-testing, so do
        // not rebuild the stroked selection path on every query.
        QPainterPath path;
        path.moveTo(line.p1());
        path.lineTo(line.p2());
        QPainterPathStroker stroker;
        stroker.setWidth(wallHitWidth);
        stroker.setCapStyle(Qt::RoundCap);
        m_hitShape = stroker.createStroke(path);
        m_sideMarker = new WallSideMarker(this);
        m_sideMarker->setPos(line.center());
        m_sideMarker->hide();
        setPen(cosmeticPen(m_twoSided ? twoSidedWallColor : wallColor, 1.6));
        m_bounds = QGraphicsLineItem::boundingRect();
        setToolTip(m_twoSided ? "Two-sided wall between neighboring sectors" : "One-sided wall");
        setInteractive(false);
    }

    void setInteractive(bool interactive)
    {
        setFlag(QGraphicsItem::ItemIsSelectable, interactive);
        setAcceptHoverEvents(interactive);
        setCursor(interactive ? Qt::PointingHandCursor : Qt::ArrowCursor);
        if (!interactive) {
            m_hovered = false;
            setSelected(false);
            update();
        }
    }

    void setFirstWallHighlighted(bool highlighted)
    {
        if (m_firstWallHighlighted == highlighted) {
            return;
        }
        m_firstWallHighlighted = highlighted;
        update();
    }

    void setEditingSide(bool reversed)
    {
        const QPointF normal(-line().dy(), line().dx());
        const QPointF tick = line().length() > 0.0 ? normal / line().length() * (reversed ? -12.0 : 12.0) : QPointF();
        m_sideMarker->setDirection(tick);
        m_sideMarker->setVisible(isSelected());
        update();
    }

    QGraphicsItem *sideMarker() const
    {
        return m_sideMarker;
    }

    QPainterPath shape() const override
    {
        return m_hitShape;
    }
    QRectF boundingRect() const override
    {
        return m_bounds;
    }

protected:
    QVariant itemChange(GraphicsItemChange change, const QVariant &value) override
    {
        if (change == ItemSelectedHasChanged) {
            m_sideMarker->setVisible(value.toBool());
        }
        return QGraphicsLineItem::itemChange(change, value);
    }

    void hoverEnterEvent(QGraphicsSceneHoverEvent *event) override
    {
        m_hovered = true;
        update();
        QGraphicsLineItem::hoverEnterEvent(event);
    }

    void hoverMoveEvent(QGraphicsSceneHoverEvent *event) override
    {
        const auto id = data(wallIdRole).toULongLong();
        if (m_twoSided && id < m_map.walls().size() && m_map.walls()[id].isTwoSided()) {
            const auto &wall = m_map.walls()[id];
            const auto a = *wall.forwardSector;
            const auto b = *wall.reverseSector;
            // Sample both slopes at the same point on the edge, not within the hit tolerance.
            const auto edge = line().p2() - line().p1();
            const auto t = QPointF::dotProduct(event->pos() - line().p1(), edge)
                         / std::max(1e-12, QPointF::dotProduct(edge, edge));
            const auto p = line().pointAt(std::clamp(t, 0.0, 1.0));
            const double delta = PlayerClearance::surfaceZ(m_map, a, p) - PlayerClearance::surfaceZ(m_map, b, p);
            const double step = std::abs(delta) / DukeScale::zPerUnit;
            const QString note = step == 0 ? "Level floors"
                : step <= PlayerClearance::maxStep ? "Within step height" : "Too high to step up";
            setToolTip(QString("Floor difference: %1\n%2").arg(DukeScale::describe(step), note));
        }
        QGraphicsLineItem::hoverMoveEvent(event);
    }

    void hoverLeaveEvent(QGraphicsSceneHoverEvent *event) override
    {
        m_hovered = false;
        update();
        QGraphicsLineItem::hoverLeaveEvent(event);
    }

    void paint(QPainter *painter, const QStyleOptionGraphicsItem *, QWidget *) override
    {
        const QColor baseColor =
            m_firstWallHighlighted ? QColor(180, 120, 255) : (m_twoSided ? twoSidedWallColor : wallColor);
        const QColor color = isSelected() ? selectedColor : (m_hovered ? hoverColor : baseColor);
        painter->setPen(cosmeticPen(color, (m_hovered || isSelected() || m_firstWallHighlighted) ? 3.0 : 1.6));
        painter->drawLine(line());
    }

private:
    QPainterPath m_hitShape;
    QRectF m_bounds;
    const MapDocument &m_map;
    bool m_twoSided = false;
    bool m_firstWallHighlighted = false;
    WallSideMarker *m_sideMarker = nullptr;
    bool m_hovered = false;
};

class VertexItem final : public QGraphicsEllipseItem {
public:
    explicit VertexItem(QCache<QString, QPixmap> &paintCache)
        : QGraphicsEllipseItem(-hoveredVertexRadiusPixels, -hoveredVertexRadiusPixels, hoveredVertexRadiusPixels * 2.0,
                               hoveredVertexRadiusPixels * 2.0),
          m_paintCache(paintCache)
    {
        // Position changes do not change these local bounds; geometry edits
        // recreate the item. Hover/selection only change the painted radius.
        m_bounds = QGraphicsEllipseItem::boundingRect();
        setInteractive(false);
    }

    QRectF boundingRect() const override
    {
        return m_bounds;
    }

    void setInteractive(bool interactive)
    {
        setFlag(QGraphicsItem::ItemIsSelectable, interactive);
        setAcceptHoverEvents(interactive);
        setCursor(interactive ? Qt::PointingHandCursor : Qt::ArrowCursor);
        if (!interactive) {
            m_hovered = false;
            setSelected(false);
            update();
        }
    }

protected:
    void hoverEnterEvent(QGraphicsSceneHoverEvent *event) override
    {
        m_hovered = true;
        update();
        QGraphicsEllipseItem::hoverEnterEvent(event);
    }

    void hoverLeaveEvent(QGraphicsSceneHoverEvent *event) override
    {
        m_hovered = false;
        update();
        QGraphicsEllipseItem::hoverLeaveEvent(event);
    }

    void paint(QPainter *painter, const QStyleOptionGraphicsItem *, QWidget *) override
    {
        const int state = isSelected() ? 2 : (m_hovered ? 1 : 0);
        const qreal dpr = painter->device()->devicePixelRatioF();
        const QString key = QString("vertex:%1:%2").arg(state).arg(dpr, 0, 'g', 17);
        // Every vertex uses one of three tiny glyphs, independent of map zoom.
        const int extent = qCeil(hoveredVertexRadiusPixels + 1.0);
        if (!m_paintCache.contains(key)) {
            QPixmap glyph(qCeil(2 * extent * dpr), qCeil(2 * extent * dpr));
            glyph.setDevicePixelRatio(dpr);
            glyph.fill(Qt::transparent);
            {
                QPainter p(&glyph);
                p.setRenderHint(QPainter::Antialiasing);
                p.translate(extent, extent);
                p.setPen(cosmeticPen(QColor(24, 26, 31), 1.0));
                p.setBrush(state == 2 ? selectedColor : (state == 1 ? hoverColor : vertexColor));
                const qreal radius = state ? hoveredVertexRadiusPixels : vertexRadiusPixels;
                p.drawEllipse(QPointF(0.0, 0.0), radius, radius);
            }
            const int cost = (glyph.width() * glyph.height() * glyph.depth() / 8 + 1023) / 1024;
            m_paintCache.insert(key, new QPixmap(glyph), cost);
        }
        if (const auto *glyph = m_paintCache.object(key)) {
            painter->drawPixmap(QPointF(-extent, -extent), *glyph);
        }
    }

private:
    QRectF m_bounds;
    QCache<QString, QPixmap> &m_paintCache;
    bool m_hovered = false;
};

class SectorItem final : public QGraphicsPathItem {
public:
    explicit SectorItem(const QPainterPath &path) : QGraphicsPathItem(path)
    {
        setPen(Qt::NoPen);
        // The path is replaced only by rebuilding the scene. Texture and
        // selection changes leave its geometry unchanged.
        m_bounds = QGraphicsPathItem::boundingRect();
        setInteractive(false);
    }

    QRectF boundingRect() const override
    {
        return m_bounds;
    }

    void setClearance(const PlayerClearance::Gap &gap)
    {
        m_texture = gap.brush();
        update();
    }

    void setTexture(const QImage &image)
    {
        m_texture = image.isNull() ? QBrush(Qt::NoBrush) : QBrush(image);
        // Anchor the repeating preview in map coordinates.
        m_texture.setTransform(QTransform::fromScale(8.0, 8.0));
        update();
    }

    void setInteractive(bool interactive)
    {
        setFlag(QGraphicsItem::ItemIsSelectable, interactive);
        setAcceptHoverEvents(interactive);
        setCursor(interactive ? Qt::PointingHandCursor : Qt::ArrowCursor);
        if (!interactive) {
            m_hovered = false;
            setSelected(false);
            update();
        }
    }

protected:
    void hoverEnterEvent(QGraphicsSceneHoverEvent *event) override
    {
        m_hovered = true;
        update();
        QGraphicsPathItem::hoverEnterEvent(event);
    }

    void hoverLeaveEvent(QGraphicsSceneHoverEvent *event) override
    {
        m_hovered = false;
        update();
        QGraphicsPathItem::hoverLeaveEvent(event);
    }

    void paint(QPainter *painter, const QStyleOptionGraphicsItem *, QWidget *) override
    {
        painter->setPen(Qt::NoPen);
        if (m_texture.style() != Qt::NoBrush) {
            painter->setBrush(m_texture);
            painter->drawPath(path());
            if (!isSelected() && !m_hovered) {
                return;
            }
        }
        QColor color = sectorColor;
        if (isSelected()) {
            color = selectedColor;
            color.setAlpha(105);
        } else if (m_hovered) {
            color = hoverColor;
            color.setAlpha(80);
        }
        painter->setPen(Qt::NoPen);
        painter->setBrush(color);
        painter->drawPath(path());
    }

private:
    QRectF m_bounds;
    QBrush m_texture = Qt::NoBrush;
    bool m_hovered = false;
};

// Keep labels upright while the arrow follows Build's clockwise angle.
void paintStart(QPainter *painter, int tag, qreal angle, bool selected, bool hovered, bool player = false)
{
    const QColor color = player ? QColor(88, 220, 118) : tag == 0 ? QColor(255, 103, 99)
        : tag == 1 ? QColor(100, 177, 255) : QColor(205, 206, 214);
    const QString label = player ? "P" : tag == 0 ? "DM" : tag == 1 ? "CO" : "?";
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    const QColor ink(20, 25, 34);
    painter->setPen(QPen(selected ? selectedColor : hovered ? hoverColor : ink, selected || hovered ? 3 : 1.5));
    painter->setBrush(color);
    painter->save();
    painter->rotate(angle);
    painter->drawPolygon(QPolygonF{{10, -8}, {28, 0}, {10, 8}});
    painter->restore();
    painter->drawEllipse(QPointF(), 14, 14);
    QFont font = painter->font();
    font.setPixelSize(11);
    font.setBold(true);
    painter->setFont(font);
    painter->setPen(ink);
    painter->drawText(QRectF(-14, -14, 28, 28), Qt::AlignCenter, label);
    painter->restore();
}

class SpriteItem final : public QGraphicsRectItem {
public:
    explicit SpriteItem(const QImage &texture, qreal angle, QCache<QString, QPixmap> &paintCache)
        : QGraphicsRectItem(-22.0, -18.0, 44.0, 36.0), m_texture(texture), m_paintCache(paintCache), m_angle(angle)
    {
        // Crop the rotated arrow instead of blending a mostly empty 78x78 image.
        QTransform rotation;
        rotation.rotate(m_angle);
        m_arrowBounds = rotation.mapRect(QRectF(24, -7, 13, 14)).toAlignedRect();
        setInteractive(false);
    }

    void setStartTag(int tag)
    {
        m_startTag = tag;
        setToolTip(tag == 0 ? "DukeMatch starting point" : tag == 1 ? "Cooperative starting point"
                                                               : "Custom multiplayer starting point");
        update();
    }

    void setTexture(const QImage &texture)
    {
        m_texture = texture;
        update();
    }

    void setInteractive(bool interactive)
    {
        m_interactive = interactive;
        setFlag(QGraphicsItem::ItemIsSelectable, interactive);
        setAcceptHoverEvents(interactive);
        setCursor(interactive ? Qt::PointingHandCursor : Qt::ArrowCursor);
        if (!interactive) {
            m_hovered = false;
            setSelected(false);
            update();
        }
    }

    QRectF boundingRect() const override
    {
        return QRectF(-39, -39, 78, 78);
    }

protected:
    void hoverEnterEvent(QGraphicsSceneHoverEvent *event) override
    {
        m_hovered = true;
        update();
        QGraphicsRectItem::hoverEnterEvent(event);
    }

    void hoverLeaveEvent(QGraphicsSceneHoverEvent *event) override
    {
        m_hovered = false;
        update();
        QGraphicsRectItem::hoverLeaveEvent(event);
    }

    void paint(QPainter *painter, const QStyleOptionGraphicsItem *, QWidget *) override
    {
        if (m_startTag) {
            paintStart(painter, *m_startTag, m_angle, isSelected(), m_hovered);
            return;
        }
        const qreal dpr = painter->device()->devicePixelRatioF();
        const int state = isSelected() ? 2 : (m_hovered ? 1 : 0);
        const QColor color = isSelected() ? selectedColor : (m_hovered ? hoverColor : vertexColor);
        const QString cardKey =
            QString("card:%1:%2:%3:%4").arg(m_texture.cacheKey()).arg(m_interactive).arg(state).arg(dpr, 0, 'g', 17);
        const auto card = cachedPixmap(cardKey, {48, 40}, dpr, [&](QPainter &p) {
            p.translate(24, 20);
            const QRectF body = rect();
            QPainterPath rounded;
            rounded.addRoundedRect(body, 8.0, 8.0);
            p.setClipPath(rounded);
            p.fillRect(body, QColor(42, 46, 54));
            const QImage texture = m_interactive ? m_texture : m_texture.convertToFormat(QImage::Format_Grayscale8);
            if (!texture.isNull()) {
                p.drawImage(body.adjusted(4.0, 4.0, -4.0, -4.0), texture);
            }
            p.setClipping(false);
            p.setBrush(Qt::NoBrush);
            p.setPen(cosmeticPen(color, state ? 2.5 : 1.5));
            p.drawRoundedRect(body, 8.0, 8.0);
        });
        painter->drawPixmap(QPointF(-24, -20), card);

        // Cards share artwork across sprites; arrows share orientation/state.
        // Keeping them separate avoids caching every tile/angle combination.
        const QString arrowKey = QString("arrow:%1:%2:%3").arg(m_angle, 0, 'g', 17).arg(state).arg(dpr, 0, 'g', 17);
        const auto arrow = cachedPixmap(arrowKey, m_arrowBounds.size(), dpr, [&](QPainter &p) {
            p.translate(-m_arrowBounds.topLeft());
            p.rotate(m_angle);
            QPainterPath facing;
            facing.moveTo(35, 0);
            facing.lineTo(26, -5);
            facing.lineTo(26, 5);
            facing.closeSubpath();
            p.setPen(cosmeticPen(QColor(24, 26, 31), 1.5));
            p.setBrush(color);
            p.drawPath(facing);
        });
        painter->drawPixmap(m_arrowBounds.topLeft(), arrow);
    }

private:
    template <typename Paint> QPixmap cachedPixmap(const QString &key, const QSize &size, qreal dpr, Paint paint)
    {
        if (const auto *cached = m_paintCache.object(key)) {
            return *cached;
        }
        QPixmap pixmap(qCeil(size.width() * dpr), qCeil(size.height() * dpr));
        pixmap.setDevicePixelRatio(dpr);
        pixmap.fill(Qt::transparent);
        {
            QPainter painter(&pixmap);
            painter.setRenderHint(QPainter::Antialiasing);
            paint(painter);
        }
        const int cost = (pixmap.width() * pixmap.height() * pixmap.depth() / 8 + 1023) / 1024;
        m_paintCache.insert(key, new QPixmap(pixmap), cost);
        return pixmap;
    }

    QImage m_texture;
    QCache<QString, QPixmap> &m_paintCache;
    std::optional<int> m_startTag;
    QRect m_arrowBounds;
    qreal m_angle = 0;
    bool m_hovered = false;
    bool m_interactive = false;
};

class PlayerStartItem final : public QGraphicsPathItem {
public:
    PlayerStartItem()
    {
        QPainterPath arrow;
        arrow.setFillRule(Qt::WindingFill);
        arrow.addEllipse(QPointF(), 15, 15);
        arrow.addPolygon(QPolygonF{{-8, -10}, {0, -30}, {8, -10}});
        setToolTip("Player start");
        setPath(arrow);
        setInteractive(false);
    }

    void setInteractive(bool interactive)
    {
        setFlag(QGraphicsItem::ItemIsSelectable, interactive);
        setAcceptHoverEvents(interactive);
        setCursor(interactive ? Qt::PointingHandCursor : Qt::ArrowCursor);
        if (!interactive) {
            m_hovered = false;
            setSelected(false);
            update();
        }
    }

protected:
    void hoverEnterEvent(QGraphicsSceneHoverEvent *event) override
    {
        m_hovered = true;
        update();
        QGraphicsPathItem::hoverEnterEvent(event);
    }

    void hoverLeaveEvent(QGraphicsSceneHoverEvent *event) override
    {
        m_hovered = false;
        update();
        QGraphicsPathItem::hoverLeaveEvent(event);
    }

    void paint(QPainter *painter, const QStyleOptionGraphicsItem *, QWidget *) override
    {
        painter->save();
        painter->rotate(-rotation());
        paintStart(painter, 0, rotation() - 90, isSelected(), m_hovered, true);
        painter->restore();
    }

private:
    bool m_hovered = false;
};
}

// Snapshots retain topology and references together, including imported maps.
class MapEditor::SnapshotCommand final : public QUndoCommand {
public:
    SnapshotCommand(MapEditor *editor, Snapshot before, Snapshot after, const QString &label, const QString &key)
        : QUndoCommand(label), editor(editor), before(std::move(before)), after(std::move(after)), key(key),
          time(QDateTime::currentMSecsSinceEpoch())
    {
    }
    void undo() override
    {
        editor->restore(*before);
    }
    void redo() override
    {
        if (first) {
            first = false;
            return;
        }
        editor->restore(*after);
    }
    int id() const override
    {
        return key.isEmpty() ? -1 : 1;
    }
    bool mergeWith(const QUndoCommand *command) override
    {
        const auto *other = dynamic_cast<const SnapshotCommand *>(command);
        if (!other || !before || key != other->key || other->time - time > 500) {
            return false;
        }
        after = other->after;
        time = other->time;
        if (before->document == after->document && before->reference == after->reference) {
            setObsolete(true);
        }
        return true;
    }
    std::size_t bytes() const
    {
        const auto size = [](const MapDocument &d) {
            std::size_t n = sizeof(d) + d.vertices().size() * sizeof(MapDocument::Vertex)
                            + d.walls().size() * sizeof(MapDocument::Wall)
                            + d.sectors().size() * sizeof(MapDocument::Sector)
                            + d.sprites().size() * sizeof(MapDocument::Sprite);
            for (const auto &s : d.sectors()) {
                n += (s.walls.size() + s.vertices.size() + s.loopStarts.size()) * sizeof(std::size_t);
            }
            return n;
        };
        return before ? size(before->document) + size(after->document) : 0;
    }
    void expire()
    {
        before.reset();
        after.reset();
        setObsolete(true);
    }

private:
    MapEditor *editor;
    std::optional<Snapshot> before, after;
    QString key;
    qint64 time;
    bool first = true;
};

class MapEditor::Edit {
public:
    Edit(MapEditor *editor, const QString &label, const QString &key = {}) : editor(editor)
    {
        editor->beginEdit(label, key);
    }
    ~Edit()
    {
        editor->endEdit();
    }

private:
    MapEditor *editor;
};

MapEditor::Selection MapEditor::selection() const
{
    Selection result{{}, m_sectorSelectionOrder, m_hiddenSectors, m_mode, m_wallSideReversed};
    result.editingScope = m_editingScope;
    for (auto *item : m_scene->selectedItems()) {
        if (item == m_floatingPasteItem) {
            continue;
        }
        int role = dynamic_cast<VertexItem *>(item)   ? vertexIdRole
                   : dynamic_cast<WallItem *>(item)   ? wallIdRole
                   : dynamic_cast<SectorItem *>(item) ? sectorIdRole
                   : dynamic_cast<SpriteItem *>(item) ? spriteIdRole
                                                      : -1;
        result.items.emplace_back(role, role < 0 ? 0 : item->data(role).toULongLong());
    }
    return result;
}

void MapEditor::restore(const Snapshot &snapshot)
{
    cancelFloatingPaste();
    cancelDrawing();
    m_draggingVertices = m_draggingSprites = m_draggingPlayerStart = false;
    m_draggedVertices.clear();
    m_draggedWalls.clear();
    m_draggedSectors.clear();
    m_draggedSprites.clear();
    m_document = snapshot.document;
    m_referenceImage = snapshot.reference;
    referenceImageUpdated();
    m_editingScope = snapshot.selection.editingScope;
    m_hiddenSectors = snapshot.selection.hiddenSectors;
    m_hasPreviousScope = false;
    rememberScopeTopology();
    m_wallSideReversed = snapshot.selection.reversed;
    for (const auto &sprite : m_document.sprites()) {
        const int key = sprite.texture * 256 + sprite.palette;
        if (m_textureResolver && sprite.texture >= 0 && !m_spriteTextures.contains(key)) {
            m_spriteTextures.insert(key, m_textureResolver(sprite.texture, sprite.palette));
        }
    }
    rebuildScene();
    // Keep the current mode, camera and zoom. Restore selection if its mode is active.
    if (m_mode == snapshot.selection.mode) {
        const QSignalBlocker blocker(m_scene);
        for (auto *item : m_scene->items()) {
            for (const auto &[role, id] : snapshot.selection.items) {
                if ((role < 0 && dynamic_cast<PlayerStartItem *>(item))
                    || (role >= 0 && item->data(role).isValid() && item->data(role).toULongLong() == id)) {
                    item->setSelected(true);
                }
            }
        }
        m_sectorSelectionOrder = snapshot.selection.sectorOrder;
    }
    updateProperties();
    if (joinAvailabilityChanged) {
        joinAvailabilityChanged(canJoinSelectedSectors());
    }
    if (documentRestored) {
        documentRestored();
    }
}

void MapEditor::beginEdit(const QString &label, const QString &key)
{
    finishTransform(true);
    if (m_editDepth++ != 0) {
        return;
    }
    m_beforeEdit = Snapshot{m_document, selection(), m_referenceImage};
    m_editLabel = label;
    m_editKey = key.isEmpty() ? QString{} : key + ":" + QString::number(m_historyGeneration);
}

void MapEditor::endEdit()
{
    if (--m_editDepth != 0) {
        return;
    }
    auto before = std::move(*m_beforeEdit);
    m_beforeEdit.reset();
    if (before.document == m_document && before.reference == m_referenceImage) {
        return;
    }
    QString topologyError;
    if (!m_document.validateTopologyChange(before.document, topologyError)) {
        restore(before);
        reportStatus("Edit rejected: " + topologyError);
        return;
    }
    auto afterSelection = selection();
    bool hiddenTrorChanged = false;
    if (m_editingScope && m_document.hasTror()) {
        for (std::size_t s = 0; s < m_document.sectors().size() && s < before.document.sectors().size(); ++s) {
            if (m_editingScope->count(s)) {
                continue;
            }
            hiddenTrorChanged |= !(m_document.sectors()[s] == before.document.sectors()[s]);
            for (auto v : m_document.sectors()[s].vertices) {
                if (v < before.document.vertices().size()) {
                    hiddenTrorChanged |= !(m_document.vertices()[v] == before.document.vertices()[v]);
                }
            }
        }
    }
    if (m_editLabel.startsWith("Change") && afterSelection.items.empty()) {
        afterSelection = before.selection;
    }
    m_undoStack.push(new SnapshotCommand(this, std::move(before),
                                         Snapshot{m_document, std::move(afterSelection), m_referenceImage}, m_editLabel,
                                         m_editKey));
    // Drop oldest payloads above 128 MiB; always retain the newest operation.
    std::size_t bytes = 0;
    for (int i = m_undoStack.count() - 1; i >= 0; --i) {
        auto *command = const_cast<SnapshotCommand *>(static_cast<const SnapshotCommand *>(m_undoStack.command(i)));
        bytes += command->bytes();
        if (bytes > 128u * 1024u * 1024u && i != m_undoStack.count() - 1) {
            command->expire();
        }
    }
    if (hiddenTrorChanged) {
        reportStatus("TROR constraints updated connected geometry on hidden layers too. Undo restores the whole edit.");
    }
}

void MapEditor::finishPendingEdit()
{
    cancelExtrusion();
    if (m_mouseEdit) {
        clearAxisConstraint();
    }
    finishReferenceGesture(false);
    m_referenceSelected = false;
    finishTransform(true);
    cancelStartPlacement();
    m_addingSprite = false;
    if (m_keyboardMove) {
        finishKeyboardMove(true);
        return;
    }
    if (m_mouseEdit) {
        m_mouseEdit = false;
        m_draggingVertices = m_draggingSprites = m_draggingPlayerStart = false;
        endEdit();
    }
}

void MapEditor::undo()
{
    if (m_transformGesture) {
        finishTransform(true);
        return;
    }
    if (m_floatingPaste) {
        cancelFloatingPaste();
        reportStatus("Paste cancelled.");
        return;
    }
    finishPendingEdit();
    if (!m_drawingPoints.empty()) {
        cancelDrawing();
        return;
    }
    ++m_historyGeneration;
    m_undoStack.undo();
    // Obsolete commands at the memory boundary have no remaining payload.
    while (m_undoStack.index() > 0 && m_undoStack.command(m_undoStack.index() - 1)->isObsolete()) {
        m_undoStack.undo();
    }
}

void MapEditor::redo()
{
    if (m_floatingPaste) {
        reportStatus("Finish or cancel the floating paste before redoing.");
        return;
    }
    finishPendingEdit();
    cancelDrawing();
    ++m_historyGeneration;
    m_undoStack.redo();
}

MapScene::MapScene(QObject *parent) : QGraphicsScene(parent)
{
    setSceneRect(-sceneExtent, -sceneExtent, sceneExtent * 2.0, sceneExtent * 2.0);
    setItemIndexMethod(QGraphicsScene::BspTreeIndex);
}

void MapScene::setGridSize(qreal size)
{
    m_gridSize = std::clamp(size, 1.0, 4096.0);
    invalidate(sceneRect(), QGraphicsScene::BackgroundLayer);
}

void MapScene::setGridVisible(bool visible)
{
    if (m_gridVisible == visible) {
        return;
    }
    m_gridVisible = visible;
    invalidate(sceneRect(), QGraphicsScene::BackgroundLayer);
}

void MapScene::setGridAngle(qreal angle)
{
    m_gridAngle = angle;
    invalidate(sceneRect(), QGraphicsScene::BackgroundLayer);
}

QPointF MapScene::toGrid(const QPointF &point) const
{
    return QTransform().rotate(-m_gridAngle).map(point);
}

QPointF MapScene::fromGrid(const QPointF &point) const
{
    return QTransform().rotate(m_gridAngle).map(point);
}

QPointF MapScene::snapToGrid(const QPointF &point) const
{
    const QPointF local = toGrid(point);
    return fromGrid({std::round(local.x() / m_gridSize) * m_gridSize, std::round(local.y() / m_gridSize) * m_gridSize});
}

void MapScene::paintBackground(QPainter *painter, const QRectF &rect)
{
    painter->fillRect(rect, Qt::black);

    const QRectF visibleRect = rect.intersected(sceneRect());
    const QRectF gridRect = QTransform().rotate(-m_gridAngle).mapRect(visibleRect);
    if (gridRect.isEmpty()) {
        return;
    }
    painter->fillRect(visibleRect, QColor(24, 26, 31));
    if (paintReference) {
        paintReference(painter);
    }

    if (!m_gridVisible) {
        return;
    }

    // Draw the exact snapping grid, independent of zoom.
    const qreal visibleSpacing = m_gridSize;

    const qreal left = std::floor(gridRect.left() / visibleSpacing) * visibleSpacing;
    const qreal top = std::floor(gridRect.top() / visibleSpacing) * visibleSpacing;

    QList<QLineF> minorLines;
    QList<QLineF> majorLines;
    int xIndex = static_cast<int>(std::llround(left / visibleSpacing));
    for (qreal x = left; x <= gridRect.right(); x += visibleSpacing, ++xIndex) {
        if (xIndex % 8 == 0) {
            majorLines.append(QLineF(x, gridRect.top(), x, gridRect.bottom()));
        } else {
            minorLines.append(QLineF(x, gridRect.top(), x, gridRect.bottom()));
        }
    }

    int yIndex = static_cast<int>(std::llround(top / visibleSpacing));
    for (qreal y = top; y <= gridRect.bottom(); y += visibleSpacing, ++yIndex) {
        if (yIndex % 8 == 0) {
            majorLines.append(QLineF(gridRect.left(), y, gridRect.right(), y));
        } else {
            minorLines.append(QLineF(gridRect.left(), y, gridRect.right(), y));
        }
    }

    painter->save();
    painter->setClipRect(visibleRect, Qt::IntersectClip);
    painter->rotate(m_gridAngle);
    painter->setRenderHint(QPainter::Antialiasing, false);
    painter->setPen(cosmeticPen(QColor(57, 62, 72), 1.0));
    painter->drawLines(minorLines);
    painter->setPen(cosmeticPen(QColor(77, 84, 97), 1.0));
    painter->drawLines(majorLines);

    painter->setPen(cosmeticPen(QColor(89, 72, 72), 1.25));
    painter->drawLine(QLineF(0.0, gridRect.top(), 0.0, gridRect.bottom()));
    painter->setPen(cosmeticPen(QColor(67, 82, 72), 1.25));
    painter->drawLine(QLineF(gridRect.left(), 0.0, gridRect.right(), 0.0));
    painter->restore();
}

MapEditor::MapEditor(QWidget *parent) : QGraphicsView(parent), m_scene(new MapScene(this))
{
    m_undoStack.setUndoLimit(100);
    setScene(m_scene);
    m_scene->paintReference = [this](QPainter *painter) {
        if (!m_referenceImage || !m_referenceImage->visible || m_referenceImage->image.isNull()) {
            return;
        }
        painter->save();
        painter->setOpacity(m_referenceImage->opacity);
        painter->setRenderHint(QPainter::SmoothPixmapTransform);
        painter->setTransform(m_referenceImage->transform(), true);
        painter->drawImage(QRectF(0, 0, 1, 1), m_referenceImage->image);
        painter->restore();
    };
    connect(m_scene, &QGraphicsScene::selectionChanged, this, [this] {
        if (m_referenceSelected && !m_scene->selectedItems().isEmpty()) {
            m_referenceSelected = false;
            viewport()->update();
        }
        if (m_floatingPasteItem && !m_floatingPasteItem->isSelected()) {
            // Defer destruction until Qt has finished changing the scene selection.
            QTimer::singleShot(0, this, [this] {
                if (m_floatingPasteItem && !m_floatingPasteItem->isSelected()) {
                    settleFloatingPaste();
                }
            });
        }
        std::set<MapDocument::SectorId> selectedSectors;
        if (m_mode == Mode::Sectors) {
            for (auto *item : m_scene->selectedItems()) {
                if (dynamic_cast<SectorItem *>(item)) {
                    selectedSectors.insert(item->data(sectorIdRole).toULongLong());
                }
            }
        }
        m_sectorSelectionOrder.erase(std::remove_if(m_sectorSelectionOrder.begin(), m_sectorSelectionOrder.end(),
                                                    [&](auto id) {
                                                        return !selectedSectors.count(id);
                                                    }),
                                     m_sectorSelectionOrder.end());
        // Simultaneous rubber-band additions use sector number as a stable tie-break.
        for (auto id : selectedSectors) {
            if (std::find(m_sectorSelectionOrder.begin(), m_sectorSelectionOrder.end(), id)
                == m_sectorSelectionOrder.end()) {
                m_sectorSelectionOrder.push_back(id);
            }
        }
        if (joinAvailabilityChanged) {
            joinAvailabilityChanged(canJoinSelectedSectors());
        }
        if (m_mode != Mode::Sprites) {
            updateProperties();
            return;
        }

        PlayerStartItem *selectedPlayerStart = nullptr;
        bool ordinarySpriteSelected = false;
        for (QGraphicsItem *item : m_scene->selectedItems()) {
            if (auto *playerStart = dynamic_cast<PlayerStartItem *>(item)) {
                selectedPlayerStart = playerStart;
            } else if (dynamic_cast<SpriteItem *>(item)) {
                ordinarySpriteSelected = true;
            }
        }
        if (selectedPlayerStart && ordinarySpriteSelected) {
            selectedPlayerStart->setSelected(false);
        }
        updateProperties();
    });
    setBackgroundBrush(Qt::black);
    setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);

    // Repaint the grid consistently to fix artifacts on Windows
    setViewportUpdateMode(QGraphicsView::FullViewportUpdate);

    setTransformationAnchor(QGraphicsView::NoAnchor);
    setResizeAnchor(QGraphicsView::AnchorViewCenter);
    setDragMode(QGraphicsView::NoDrag);
    setMouseTracking(true);
    auto *rubberBandStyle = new OutlineRubberBandStyle();
    rubberBandStyle->setParent(this);
    setStyle(rubberBandStyle);
    viewport()->setStyle(rubberBandStyle);
    setFocusPolicy(Qt::StrongFocus);
    setCursor(Qt::CrossCursor);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    // Build map coordinates use positive Y downward, matching Qt's default view.
    scale(baseZoomScale, baseZoomScale);
    centerOn(0.0, 0.0);
    rebuildScene();
}

void MapEditor::setStatusCallback(std::function<void(const QString &)> callback)
{
    m_statusCallback = std::move(callback);
    reportStatus(
        "Draw: left click | Finish: right click/Enter | Close: click first vertex | Cancel: Esc | Pan: middle mouse");
}

void MapEditor::setCursorStatusCallback(std::function<void(const QString &)> callback)
{
    m_cursorStatusCallback = std::move(callback);
}

void MapEditor::setTextureSelector(std::function<std::optional<SpriteTexture>(std::optional<int>)> selector)
{
    m_textureSelector = std::move(selector);
}

void MapEditor::setTextureResolver(std::function<QImage(int, int)> resolver)
{
    m_textureResolver = std::move(resolver);
    updateSectorTextures();
}

MapEditor::~MapEditor()
{
    // Scene teardown changes selection after the properties dock may be gone.
    disconnect(m_scene, nullptr, this, nullptr);
    // Clearing the stack during destruction can refresh an open effect preview after selection teardown.
    disconnect(&m_undoStack, nullptr, this, nullptr);
    m_propertiesCallback = {};
}

void MapEditor::setPropertiesCallback(std::function<void(std::optional<SelectionProperties>)> callback)
{
    m_propertiesCallback = std::move(callback);
    updateProperties();
}

void MapEditor::setSelectedWallSide(bool reversed)
{
    if (m_mode != Mode::Lines || m_scene->selectedItems().size() != 1) {
        return;
    }
    m_wallSideReversed = reversed;
    updateProperties();
}

void MapEditor::resetSelectedWallTextureScale()
{
    if (m_mode != Mode::Lines || m_scene->selectedItems().size() != 1) {
        return;
    }
    auto *item = dynamic_cast<WallItem *>(m_scene->selectedItems().front());
    if (!item) {
        return;
    }
    const auto id = static_cast<MapDocument::WallId>(item->data(wallIdRole).toULongLong());
    if (id >= m_document.walls().size()) {
        return;
    }
    const auto &wall = m_document.walls()[id];
    const bool reversed = wall.isTwoSided() ? m_wallSideReversed : wall.reverseSector.has_value();
    auto side = reversed ? wall.reverseSide : wall.forwardSide;
    side.xrepeat = m_document.defaultWallXRepeat(id);
    side.yrepeat = 8;
    setWallSideValues(id, reversed, side);
}

void MapEditor::setSelectedProperty(Property property, qreal value)
{
    Edit edit(this, "Change property");
    if ((m_mode != Mode::Sprites && m_mode != Mode::Sectors && m_mode != Mode::Lines)
        || m_scene->selectedItems().size() != 1) {
        return;
    }
    if (!std::isfinite(value)) {
        updateProperties();
        return;
    }

    const auto integer = [value](int low, int high) {
        return static_cast<int>(std::round(std::clamp(value, qreal(low), qreal(high))));
    };
    // Hitags and wall/sprite lotags are signed internally but displayed as unsigned.
    const auto signedTag = [&integer]() {
        const int tag = integer(-32768, 65535);
        return tag > 32767 ? tag - 65536 : tag;
    };
    QGraphicsItem *selectedItem = m_scene->selectedItems().front();
    if (m_mode == Mode::Lines) {
        if (!dynamic_cast<WallItem *>(selectedItem)) {
            return;
        }
        const auto wallId = static_cast<MapDocument::WallId>(selectedItem->data(wallIdRole).toULongLong());
        if (wallId >= m_document.walls().size()) {
            return;
        }
        const auto &wall = m_document.walls()[wallId];
        bool reversed = wall.isTwoSided() ? m_wallSideReversed : wall.reverseSector.has_value();
        if (property == Property::OppositeTexture) {
            if (!wall.isTwoSided()) {
                return;
            }
            reversed = !reversed;
        }
        auto side = reversed ? wall.reverseSide : wall.forwardSide;
        const auto integer = [value](int low, int high) {
            return static_cast<int>(std::round(std::clamp(value, qreal(low), qreal(high))));
        };
        switch (property) {
        case Property::Texture:
        case Property::OppositeTexture:
            side.texture = integer(0, 32767);
            break;
        case Property::OverlayTexture:
            side.overlayTexture = integer(-1, 32767);
            break;
        case Property::Shade:
            side.shade = integer(-128, 127);
            break;
        case Property::Palette:
            side.palette = integer(0, 255);
            break;
        case Property::XRepeat:
            side.xrepeat = integer(0, 255);
            break;
        case Property::YRepeat:
            side.yrepeat = integer(0, 255);
            break;
        case Property::XPanning:
            side.xpanning = integer(0, 255);
            break;
        case Property::YPanning:
            side.ypanning = integer(0, 255);
            break;
        case Property::Cstat:
            side.cstat = integer(0, 65535);
            break;
        case Property::Hitag:
            side.hitag = signedTag();
            break;
        case Property::WallLotag:
            side.lotag = signedTag();
            break;
        case Property::Extra:
            side.extra = integer(-32768, 32767);
            break;
        default:
            return;
        }
        m_document.setWallSide(wallId, reversed, side);
        updateProperties();
        return;
    }
    if (m_mode == Mode::Sectors) {
        if (!dynamic_cast<SectorItem *>(selectedItem)) {
            return;
        }
        const auto sectorId = static_cast<std::size_t>(selectedItem->data(sectorIdRole).toULongLong());
        if (sectorId >= m_document.sectors().size()) {
            return;
        }
        auto updatedSector = m_document.sectors()[sectorId];
        bool changedAdditional = true;
        switch (property) {
        case Property::FloorStat:
            updatedSector.floorstat = integer(0, 65535);
            break;
        case Property::CeilingStat:
            updatedSector.ceilingstat = integer(0, 65535);
            break;
        case Property::FloorSlope:
            updatedSector.floorheinum = integer(-32768, 32767);
            break;
        case Property::CeilingSlope:
            updatedSector.ceilingheinum = integer(-32768, 32767);
            break;
        case Property::FloorShade:
            updatedSector.floorshade = integer(-128, 127);
            break;
        case Property::CeilingShade:
            updatedSector.ceilingshade = integer(-128, 127);
            break;
        case Property::FloorPalette:
            updatedSector.floorpal = integer(0, 255);
            break;
        case Property::CeilingPalette:
            updatedSector.ceilingpal = integer(0, 255);
            break;
        case Property::FloorXPanning:
            updatedSector.floorxpanning = integer(0, 255);
            break;
        case Property::FloorYPanning:
            updatedSector.floorypanning = integer(0, 255);
            break;
        case Property::CeilingXPanning:
            updatedSector.ceilingxpanning = integer(0, 255);
            break;
        case Property::CeilingYPanning:
            updatedSector.ceilingypanning = integer(0, 255);
            break;
        case Property::Visibility:
            updatedSector.visibility = integer(0, 255);
            break;
        case Property::Extra:
            updatedSector.extra = integer(-32768, 32767);
            break;
        case Property::FirstWall: {
            const auto first = std::find(updatedSector.walls.begin(), updatedSector.walls.end(),
                                         static_cast<MapDocument::WallId>(integer(0, 2147483647)));
            if (first == updatedSector.walls.end()) {
                return;
            }
            const auto offset = first - updatedSector.walls.begin();
            const auto outerEnd =
                updatedSector.loopStarts.size() > 1 ? updatedSector.loopStarts[1] : updatedSector.walls.size();
            if (static_cast<std::size_t>(offset) >= outerEnd) {
                return;
            }
            std::rotate(updatedSector.walls.begin(), first, updatedSector.walls.begin() + outerEnd);
            std::rotate(updatedSector.vertices.begin(), updatedSector.vertices.begin() + offset,
                        updatedSector.vertices.begin() + outerEnd);
            break;
        }
        default:
            changedAdditional = false;
            break;
        }
        if (changedAdditional) {
            m_document.setSector(sectorId, updatedSector);
            if (m_sectorFill == SectorFill::Clearance) {
                updateSectorTextures();
            }
            updateProperties();
            return;
        }
        switch (property) {
        case Property::Hitag:
            m_document.setSectorHitag(sectorId, signedTag());
            break;
        case Property::SectorLotag: {
            int tag = static_cast<int>(std::round(std::clamp(value, -32768.0, 65535.0)));
            if (tag < 0) {
                tag += 65536;
            }
            m_document.setSectorLotag(sectorId, tag);
            break;
        }
        case Property::FloorZ:
            m_document.setSectorFloorZ(sectorId, value);
            break;
        case Property::RoomHeight: {
            const double ceiling = updatedSector.floorz - value;
            if (value > 0 && ceiling >= std::numeric_limits<qint32>::min()) {
                m_document.setSectorCeilingZ(sectorId, ceiling);
            }
            break;
        }
        case Property::CeilingZ:
            m_document.setSectorCeilingZ(sectorId, value);
            break;
        case Property::FloorTexture:
        case Property::CeilingTexture: {
            const int texture = static_cast<int>(std::round(std::clamp(value, 0.0, 32767.0)));
            if (property == Property::FloorTexture) {
                m_document.setSectorFloorTexture(sectorId, texture);
            } else {
                m_document.setSectorCeilingTexture(sectorId, texture);
            }
            break;
        }
        default:
            return;
        }
        if (property == Property::FloorTexture || property == Property::CeilingTexture
            || m_sectorFill == SectorFill::Clearance) {
            updateSectorTextures();
        }
        updateProperties();
        return;
    }
    const bool isPlayerStart = dynamic_cast<PlayerStartItem *>(selectedItem) != nullptr;
    auto *spriteItem = dynamic_cast<SpriteItem *>(selectedItem);
    if (!isPlayerStart && !spriteItem) {
        return;
    }

    MapDocument::SpriteId spriteId = 0;
    if (spriteItem) {
        spriteId = static_cast<MapDocument::SpriteId>(spriteItem->data(spriteIdRole).toULongLong());
        if (spriteId >= m_document.sprites().size()) {
            return;
        }
    }

    const auto boundedCoordinate = [](qreal coordinate) {
        return std::clamp(coordinate, -sceneExtent, sceneExtent);
    };
    if (isPlayerStart) {
        const MapDocument::PlayerStart &playerStart = m_document.playerStart();
        switch (property) {
        default:
            return;
        case Property::X:
            m_document.setPlayerStartPosition({boundedCoordinate(value), playerStart.position.y()});
            break;
        case Property::Y:
            m_document.setPlayerStartPosition({playerStart.position.x(), boundedCoordinate(value)});
            break;
        case Property::Z:
            m_document.setPlayerStartZ(value);
            break;
        case Property::Angle:
            m_document.setPlayerStartAngle(std::clamp(value, 0.0, 360.0));
            break;
        case Property::Texture:
        case Property::Hitag:
        case Property::Lotag:
        case Property::SectorLotag:
        case Property::FloorZ:
        case Property::CeilingZ:
        case Property::RoomHeight:
        case Property::FloorTexture:
        case Property::CeilingTexture:
            return;
        }
    } else {
        const MapDocument::Sprite &sprite = m_document.sprites()[spriteId];
        auto updatedSprite = sprite;
        bool changedAdditional = true;
        switch (property) {
        case Property::Cstat:
            updatedSprite.cstat = integer(0, 65535);
            break;
        case Property::Shade:
            updatedSprite.shade = integer(-128, 127);
            break;
        case Property::Palette:
            updatedSprite.palette = integer(0, 255);
            break;
        case Property::Clipdist:
            updatedSprite.clipdist = integer(0, 255);
            break;
        case Property::XRepeat:
            updatedSprite.xrepeat = integer(0, 255);
            break;
        case Property::YRepeat:
            updatedSprite.yrepeat = integer(0, 255);
            break;
        case Property::XOffset:
            updatedSprite.xoffset = integer(-128, 127);
            break;
        case Property::YOffset:
            updatedSprite.yoffset = integer(-128, 127);
            break;
        case Property::Status:
            updatedSprite.statnum = integer(0, 1023);
            break;
        case Property::Owner:
            updatedSprite.owner = integer(-32768, 32767);
            break;
        case Property::XVelocity:
            updatedSprite.xvel = integer(-32768, 32767);
            break;
        case Property::YVelocity:
            updatedSprite.yvel = integer(-32768, 32767);
            break;
        case Property::ZVelocity:
            updatedSprite.zvel = integer(-32768, 32767);
            break;
        case Property::Extra:
            updatedSprite.extra = integer(-32768, 32767);
            break;
        case Property::SpriteSlope:
            updatedSprite.setSlope(integer(-32768, 32767));
            break;
        case Property::Alignment:
            updatedSprite.setAlignment(integer(0, 3));
            break;
        default:
            changedAdditional = false;
            break;
        }
        if (changedAdditional) {
            m_document.setSprite(spriteId, updatedSprite);
            if (property == Property::Palette && m_textureResolver) {
                const int key = updatedSprite.texture * 256 + updatedSprite.palette;
                const QImage image = m_textureResolver(updatedSprite.texture, updatedSprite.palette);
                if (!image.isNull()) {
                    m_spriteTextures.insert(key, image);
                }
                for (QGraphicsItem *item : m_scene->items()) {
                    auto *spriteItem = dynamic_cast<SpriteItem *>(item);
                    if (spriteItem && item->data(spriteIdRole).toULongLong() == spriteId) {
                        spriteItem->setTexture(image);
                        break;
                    }
                }
            }
            updateProperties();
            return;
        }
        switch (property) {
        default:
            return;
        case Property::SectorLotag:
        case Property::FloorZ:
        case Property::CeilingZ:
        case Property::RoomHeight:
        case Property::FloorTexture:
        case Property::CeilingTexture:
            return;
        case Property::X:
            m_document.setSpritePositions({{spriteId, {boundedCoordinate(value), sprite.position.y()}}});
            break;
        case Property::Y:
            m_document.setSpritePositions({{spriteId, {sprite.position.x(), boundedCoordinate(value)}}});
            break;
        case Property::Z:
            m_document.setSpriteZ(spriteId, value);
            break;
        case Property::Angle:
            m_document.setSpriteAngle(spriteId, std::clamp(value, 0.0, 360.0));
            break;
        case Property::Hitag:
        case Property::Lotag: {
            const int tag = signedTag();
            if (property == Property::Hitag) {
                m_document.setSpriteHitag(spriteId, tag);
            } else {
                m_document.setSpriteLotag(spriteId, tag);
                if (sprite.texture == 1405) {
                    spriteItem->setStartTag(tag);
                }
            }
            // Tags do not affect sprite geometry. Keep the selected item and
            // let Qt finish committing the combo editor before rebuilding rows.
            QTimer::singleShot(0, this, [this] {
                updateProperties();
            });
            return;
        }
        case Property::Texture: {
            const int texture = static_cast<int>(
                std::clamp(std::llround(value), 0LL, static_cast<long long>(std::numeric_limits<short>::max())));
            m_document.setSpriteTexture(spriteId, texture);
            if (m_textureResolver) {
                const int key = texture * 256 + sprite.palette;
                const QImage image = m_textureResolver(texture, sprite.palette);
                if (!image.isNull()) {
                    m_spriteTextures.insert(key, image);
                }
            }
            break;
        }
        }
    }

    rebuildScene();
    for (QGraphicsItem *item : m_scene->items()) {
        if ((isPlayerStart && dynamic_cast<PlayerStartItem *>(item))
            || (!isPlayerStart && dynamic_cast<SpriteItem *>(item)
                && item->data(spriteIdRole).toULongLong() == spriteId)) {
            item->setSelected(true);
            break;
        }
    }
}

void MapEditor::setSpriteValues(std::size_t sprite, const MapDocument::Sprite &values)
{
    Edit edit(this, "Change sprite", continuousEditKey);
    m_document.setSprite(sprite, values);
    rebuildScene();
    updateProperties();
}

void MapEditor::setSurfaceValues(const MapDocument &values, const QString &label)
{
    if (values.vertices() != m_document.vertices() || values.sectors().size() != m_document.sectors().size()
        || values.walls().size() != m_document.walls().size()
        || values.sprites().size() != m_document.sprites().size()) {
        return;
    }
    for (std::size_t i = 0; i < values.sectors().size(); ++i) {
        if (values.sectors()[i].walls != m_document.sectors()[i].walls
            || values.sectors()[i].vertices != m_document.sectors()[i].vertices) {
            return;
        }
    }
    Edit edit(this, label, continuousEditKey);
    // Commit object properties together, retaining the real player start and topology.
    for (std::size_t i = 0; i < values.sectors().size(); ++i) {
        m_document.setSector(i, values.sectors()[i]);
    }
    for (std::size_t i = 0; i < values.walls().size(); ++i) {
        m_document.setWallSide(i, false, values.walls()[i].forwardSide);
        m_document.setWallSide(i, true, values.walls()[i].reverseSide);
    }
    for (std::size_t i = 0; i < values.sprites().size(); ++i) {
        m_document.setSprite(i, values.sprites()[i]);
    }
    rebuildScene();
    updateProperties();
}

void MapEditor::setShadeValues(const MapDocument &values)
{
    if (values.sectors().size() != m_document.sectors().size() || values.walls().size() != m_document.walls().size()
        || values.sprites().size() != m_document.sprites().size()) {
        return;
    }
    Edit edit(this, "Change shade", continuousEditKey);
    // Copy only shade values: a preview snapshot has its own camera start.
    for (std::size_t i = 0; i < values.sectors().size(); ++i) {
        auto sector = m_document.sectors()[i];
        sector.floorshade = values.sectors()[i].floorshade;
        sector.ceilingshade = values.sectors()[i].ceilingshade;
        m_document.setSector(i, sector);
    }
    for (std::size_t i = 0; i < values.walls().size(); ++i) {
        for (bool reversed : {false, true}) {
            auto side = reversed ? m_document.walls()[i].reverseSide : m_document.walls()[i].forwardSide;
            side.shade = reversed ? values.walls()[i].reverseSide.shade : values.walls()[i].forwardSide.shade;
            m_document.setWallSide(i, reversed, side);
        }
    }
    for (std::size_t i = 0; i < values.sprites().size(); ++i) {
        auto sprite = m_document.sprites()[i];
        sprite.shade = values.sprites()[i].shade;
        m_document.setSprite(i, sprite);
    }
    rebuildScene();
    updateProperties();
}

void MapEditor::setSectorValues(std::size_t sector, const MapDocument::Sector &values)
{
    Edit edit(this, "Change sector", continuousEditKey);
    m_document.setSector(sector, values);
    rebuildScene();
    updateProperties();
}
void MapEditor::setWallSideValues(std::size_t wall, bool reversed, const MapDocument::WallSide &values)
{
    Edit edit(this, "Change wall", continuousEditKey);
    m_document.setWallSide(wall, reversed, values);
    rebuildScene();
    updateProperties();
}

void MapEditor::setSectorHeight(std::size_t sector, bool floor, qreal height)
{
    Edit edit(this, "Change sector height", continuousEditKey);
    if (sector >= m_document.sectors().size()) {
        return;
    }
    if (floor) {
        m_document.setSectorFloorZ(sector, height);
    } else {
        m_document.setSectorCeilingZ(sector, height);
    }
    rebuildScene();
    updateProperties();
}

bool MapEditor::hasUnsavedChanges() const
{
    return m_referenceImage != m_savedReferenceImage || m_floatingPaste || m_recoveredDirty || !m_drawingPoints.empty()
           || !(m_document == m_savedDocument);
}

bool MapEditor::saveMap(const QString &filename, QString &error)
{
    if (!settleFloatingPaste(&error)) {
        return false;
    }
    finishPendingEdit();
    if (!m_drawingPoints.empty()) {
        error = "Finish or cancel the current drawing before saving.";
        return false;
    }
    if (!saveBuildMap(m_document, filename, error)) {
        return false;
    }
    if (!saveReferenceImage(filename, error)) {
        error = "Map saved, but reference-image settings could not be saved: " + error;
        return false;
    }
    m_savedReferenceImage = m_referenceImage;
    m_savedDocument = m_document;
    m_recoveredDirty = false;
    m_undoStack.setClean();
    return true;
}

bool MapEditor::openMap(const QString &filename, QString &error, bool asUnsavedCopy)
{
    MapDocument loaded;
    if (!loaded.openMap(filename, error)) {
        return false;
    }
    m_lastCursorPosition.reset();
    cancelFloatingPaste();
    cancelDrawing();
    m_draggingVertices = m_draggingSprites = m_draggingPlayerStart = false;
    m_spriteDragMoved = m_clickedPlayerStart = m_panning = false;
    m_draggedVertices.clear();
    m_draggedWalls.clear();
    m_draggedSectors.clear();
    m_draggedSprites.clear();
    m_wallSideReversed = false;
    finishPendingEdit();
    m_undoStack.clear();
    if (documentReplaced) {
        documentReplaced();
    }
    m_trorLayerSeed.reset();
    m_document = std::move(loaded);
    m_editingScope.reset();
    m_hiddenSectors.clear();
    m_hasPreviousScope = false;
    m_savedDocument = m_document;
    m_recoveredDirty = asUnsavedCopy;
    m_spriteTextures.clear();
    for (const auto &sprite : m_document.sprites()) {
        const int key = sprite.texture * 256 + sprite.palette;
        if (m_textureResolver && sprite.texture >= 0 && !m_spriteTextures.contains(key)) {
            m_spriteTextures.insert(key, m_textureResolver(sprite.texture, sprite.palette));
        }
    }
    rebuildScene();
    QRectF bounds(-sceneExtent, -sceneExtent, sceneExtent * 2, sceneExtent * 2);
    bounds = bounds.united(m_scene->itemsBoundingRect().adjusted(-1024, -1024, 1024, 1024));
    m_scene->setSceneRect(bounds);
    centerOn(m_document.playerStart().position);
    setCursor(Qt::CrossCursor);
    updateProperties();
    readReferenceImage(filename);
    m_savedReferenceImage = m_referenceImage;
    reportStatus("Map opened");
    return true;
}

void MapEditor::recoverDocument(const MapDocument &document, const std::vector<QPointF> &points)
{
    m_lastCursorPosition.reset();
    cancelFloatingPaste();
    finishPendingEdit();
    m_undoStack.clear();
    if (documentReplaced) {
        documentReplaced();
    }
    setMode(Mode::Draw);
    m_trorLayerSeed.reset();
    restore(Snapshot{document, Selection{{}, {}, {}, Mode::Draw, false}, std::nullopt});
    m_recoveredDirty = true;
    if (!points.empty()) {
        m_drawTool = DrawTool::Freeform;
    }
    m_drawingPoints = points;
    if (!points.empty()) {
        updatePreview(points.back());
    }
    centerOn(document.playerStart().position);
}

void MapEditor::showMapIssue(const MapCheckResult &issue)
{
    using Target = MapCheckResult::Target;
    if (issue.valid || issue.target == Target::Map) {
        return;
    }
    if (issue.target == Target::Drawing) {
        if (!m_drawingPoints.empty()) {
            centerOn(m_drawingPoints.back());
        }
        setFocus();
        return;
    }
    const auto mode = issue.target == Target::Sector ? Mode::Sectors
                      : issue.target == Target::Wall ? Mode::Lines
                                                     : Mode::Sprites;
    setMode(mode);
    m_scene->clearSelection();
    for (auto *item : m_scene->items()) {
        const int role = issue.target == Target::Sector ? sectorIdRole
                         : issue.target == Target::Wall ? wallIdRole
                                                        : spriteIdRole;
        const bool matches = issue.target == Target::PlayerStart
                                 ? dynamic_cast<PlayerStartItem *>(item) != nullptr
                                 : item->data(role).isValid() && item->data(role).toULongLong() == issue.id;
        if (matches) {
            item->setSelected(true);
            if (issue.target == Target::Wall) {
                m_wallSideReversed = issue.reversed;
            }
            centerOn(item->sceneBoundingRect().center());
            updateProperties();
            break;
        }
    }
    setFocus();
}

void MapEditor::newMap()
{
    m_lastCursorPosition.reset();
    cancelFloatingPaste();
    m_editingScope.reset();
    m_hiddenSectors.clear();
    m_hasPreviousScope = false;
    finishPendingEdit();
    m_undoStack.clear();
    if (documentReplaced) {
        documentReplaced();
    }
    cancelDrawing();
    m_trorLayerSeed.reset();
    m_document.clear();
    m_referenceImage.reset();
    m_savedReferenceImage.reset();
    referenceImageUpdated();
    m_savedDocument = m_document;
    m_recoveredDirty = false;
    rebuildScene();
    reportStatus("New map");
}

void MapEditor::setMode(Mode mode)
{
    if (mode != m_mode && !settleFloatingPaste()) {
        if (modeChanged) {
            modeChanged(m_mode);
        }
        return;
    }
    finishPendingEdit();
    ++m_historyGeneration;
    if (m_mode == mode) {
        return;
    }

    cancelDrawing();
    m_mode = mode;
    if (modeChanged) {
        modeChanged(m_mode);
    }
    clearSplitPreview();
    m_scene->clearSelection();
    setDragMode(mode == Mode::Vertices || mode == Mode::Lines || mode == Mode::Sectors || mode == Mode::Sprites
                    ? QGraphicsView::RubberBandDrag
                    : QGraphicsView::NoDrag);

    for (QGraphicsItem *item : m_scene->items()) {
        if (auto *wall = dynamic_cast<WallItem *>(item)) {
            wall->setInteractive(mode == Mode::Lines);
        } else if (auto *vertex = dynamic_cast<VertexItem *>(item)) {
            vertex->setInteractive(mode == Mode::Vertices);
        } else if (auto *sector = dynamic_cast<SectorItem *>(item)) {
            sector->setInteractive(mode == Mode::Sectors);
        } else if (auto *sprite = dynamic_cast<SpriteItem *>(item)) {
            sprite->setInteractive(mode == Mode::Sprites);
            sprite->setVisible(m_spritesVisible || mode == Mode::Sprites);
        } else if (auto *playerStart = dynamic_cast<PlayerStartItem *>(item)) {
            playerStart->setInteractive(mode == Mode::Sprites);
        }
    }
    applyEditingScope();
    updateProperties();
}

void MapEditor::setSpritesVisible(bool visible)
{
    m_spritesVisible = visible;
    for (QGraphicsItem *item : m_scene->items()) {
        if (auto *sprite = dynamic_cast<SpriteItem *>(item)) {
            sprite->setVisible(visible || m_mode == Mode::Sprites);
        }
    }
    applyEditingScope();
}

void MapEditor::setGameStartDifficulty(int difficulty)
{
    m_gameStartDifficulty = std::clamp(difficulty, 0, 3);
}

void MapEditor::setGameStartEnemiesEnabled(bool enabled)
{
    m_gameStartEnemiesEnabled = enabled;
}

void MapEditor::setGridSize(qreal size)
{
    clearSplitPreview();
    m_scene->setGridSize(size);
}

void MapEditor::reorientGridToSelectedLine()
{
    if (m_mode != Mode::Lines || m_scene->selectedItems().size() != 1) {
        return;
    }
    auto *wall = dynamic_cast<WallItem *>(m_scene->selectedItems().front());
    if (!wall || wall->line().isNull()) {
        return;
    }
    const qreal angle = std::atan2(wall->line().dy(), wall->line().dx()) * 180.0 / std::acos(-1.0);
    // Equivalent axes repeat every 90 degrees. Choose the smallest change
    // from the current orientation, including when aligning a second line.
    m_scene->setGridAngle(m_scene->gridAngle() + std::remainder(angle - m_scene->gridAngle(), 90.0));
    clearSplitPreview();
    viewport()->update();
}

void MapEditor::resetGridOrientation()
{
    m_scene->setGridAngle(0.0);
    clearSplitPreview();
    viewport()->update();
}

void MapEditor::setGridVisible(bool visible)
{
    m_scene->setGridVisible(visible);
    reportStatus(visible ? "Grid shown" : "Grid hidden");
}

bool MapEditor::isGridVisible() const
{
    return m_scene->isGridVisible();
}

void MapEditor::setZoomPercent(qreal percent)
{
    clearSplitPreview();
    const qreal currentScale = std::abs(transform().m11());
    const qreal targetScale = std::clamp(baseZoomScale * percent / 100.0, minimumZoomScale, maximumZoomScale);
    const QPointF center = mapToScene(viewport()->rect().center());
    scale(targetScale / currentScale, targetScale / currentScale);
    updateScreenSizedItems();
    centerOn(center);
    if (m_zoomCallback) {
        m_zoomCallback(targetScale / baseZoomScale * 100.0);
    }
}

void MapEditor::setZoomCallback(std::function<void(qreal)> callback)
{
    m_zoomCallback = std::move(callback);
    if (m_zoomCallback) {
        m_zoomCallback(std::abs(transform().m11()) / baseZoomScale * 100.0);
    }
}

void MapEditor::setGeometryMode(GeometryMode mode)
{
    if (m_geometryMode == mode) {
        return;
    }
    cancelExtrusion();
    m_geometryMode = mode;
    clearSplitPreview();
    if (geometryModeChanged) {
        geometryModeChanged(mode);
    }
    reportStatus(mode == GeometryMode::Connect ? "Connect: drawing and paste attach to editable geometry."
                                               : "Independent: drawing and paste keep separate geometry.");
}

std::optional<std::set<MapDocument::SectorId>> MapEditor::editingScope() const
{
    auto scope = m_editingScope;
    if (m_hiddenSectors.empty()) {
        return scope;
    }
    if (!scope) {
        scope.emplace();
        for (MapDocument::SectorId s = 0; s < m_document.sectors().size(); ++s) {
            scope->insert(s);
        }
    }
    for (auto s : m_hiddenSectors) {
        scope->erase(s);
    }
    return scope;
}

void MapEditor::hideSelectedSectors()
{
    if (!m_drawingPoints.empty() || m_floatingPaste) {
        reportStatus("Finish drawing or placing the paste before hiding sectors.");
        return;
    }
    for (auto *item : m_scene->selectedItems()) {
        if (item->data(sectorIdRole).isValid()) {
            m_hiddenSectors.insert(item->data(sectorIdRole).toULongLong());
        }
    }
    rememberScopeTopology();
    m_scene->clearSelection();
    applyEditingScope();
    reportStatus(
        QString("%1 sector(s) hidden. Sectors → Show hidden sectors restores them.").arg(m_hiddenSectors.size()));
}

void MapEditor::showHiddenSectors()
{
    m_hiddenSectors.clear();
    applyEditingScope();
}

void MapEditor::focusSelectedHeightRange()
{
    double top = std::numeric_limits<double>::infinity(), bottom = -top;
    const auto extent = [&](MapDocument::SectorId s) {
        double lo = std::numeric_limits<double>::infinity(), hi = -lo;
        for (auto v : m_document.sectors()[s].vertices) {
            const auto p = m_document.vertices()[v].position;
            lo = std::min(lo, double(PlayerClearance::surfaceZ(m_document, s, p, false)));
            hi = std::max(hi, double(PlayerClearance::surfaceZ(m_document, s, p)));
        }
        return std::pair{lo, hi};
    };
    for (auto *item : m_scene->selectedItems()) {
        if (!item->data(sectorIdRole).isValid()) {
            continue;
        }
        const auto [lo, hi] = extent(item->data(sectorIdRole).toULongLong());
        top = std::min(top, lo);
        bottom = std::max(bottom, hi);
    }
    if (!std::isfinite(top)) {
        reportStatus("Select a sector to focus its height range.");
        return;
    }
    std::set<MapDocument::SectorId> scope;
    for (MapDocument::SectorId s = 0; s < m_document.sectors().size(); ++s) {
        const auto [lo, hi] = extent(s);
        if ((lo < bottom && hi > top) || (lo == top && hi == bottom)) {
            scope.insert(s);
        }
    }
    setEditingScope(scope);
}

bool MapEditor::wallEditable(MapDocument::WallId id) const
{
    return id < m_editableWalls.size() && m_editableWalls[id];
}

bool MapEditor::vertexEditable(MapDocument::VertexId id) const
{
    return id < m_editableVertices.size() && m_editableVertices[id];
}

void MapEditor::rememberScopeTopology()
{
    m_scopeTopology.clear();
    for (const auto &sector : m_document.sectors()) {
        m_scopeTopology.push_back(sector.walls);
    }
}

bool MapEditor::setEditingScope(std::optional<std::set<MapDocument::SectorId>> sectors)
{
    if (!settleFloatingPaste()) {
        return false;
    }
    if (!m_drawingPoints.empty()) {
        reportStatus("Finish or cancel drawing before changing the editing scope.");
        return false;
    }
    finishPendingEdit();
    if (sectors && std::any_of(sectors->begin(), sectors->end(), [this](auto s) {
            return s >= m_document.sectors().size();
        })) {
        reportStatus("Invalid editing scope.");
        return false;
    }
    m_previousScope = m_editingScope;
    m_hasPreviousScope = true;
    m_editingScope = std::move(sectors);
    rememberScopeTopology();
    m_scene->clearSelection();
    clearSplitPreview();
    applyEditingScope();
    reportStatus(
        !m_editingScope ? "All sectors editable"
        : m_editingScope->empty()
            ? "Independent drawing: no existing geometry will be attached"
            : QString(
                  "Editing %1 sector(s); gray geometry cannot be selected. Portal and TROR constraints remain linked, including hidden geometry.")
                  .arg(m_editingScope->size()));
    return true;
}

void MapEditor::applyEditingScope()
{
    if (trorLayersChanged) {
        trorLayersChanged();
    }
    if (editingScopeChanged) {
        QString text = !m_editingScope           ? "All sectors"
                       : m_editingScope->empty() ? "Independent drawing"
                                                 : QString("%1 editable sector(s)").arg(m_editingScope->size());
        if (m_editingScope && m_editingScope->size() == 1) {
            const auto id = *m_editingScope->begin();
            if (id < m_document.sectors().size()) {
                const auto &s = m_document.sectors()[id];
                if (s.ceilingBunch || s.floorBunch) {
                    text += QString(" · Sector %1 · TROR ↑%2 ↓%3")
                                .arg(id)
                                .arg(s.ceilingBunch ? QString::number(*s.ceilingBunch) : "—")
                                .arg(s.floorBunch ? QString::number(*s.floorBunch) : "—");
                }
            }
        }
        if (!m_hiddenSectors.empty()) {
            text += QString(" · %1 hidden").arg(m_hiddenSectors.size());
        }
        editingScopeChanged(text);
    }
    const auto scope = editingScope();
    m_editableWalls.assign(m_document.walls().size(), !scope);
    m_editableVertices.assign(m_document.vertices().size(), !scope);
    std::vector<bool> shownWalls(m_document.walls().size(), m_hiddenSectors.empty());
    std::vector<bool> shownVertices(m_document.vertices().size(), m_hiddenSectors.empty());
    for (MapDocument::SectorId s = 0; s < m_document.sectors().size(); ++s) {
        const bool editable = !scope || scope->count(s);
        const bool shown = !m_hiddenSectors.count(s);
        for (auto w : m_document.sectors()[s].walls) {
            m_editableWalls[w] = m_editableWalls[w] || editable;
            shownWalls[w] = shownWalls[w] || shown;
        }
        for (auto v : m_document.sectors()[s].vertices) {
            m_editableVertices[v] = m_editableVertices[v] || editable;
            shownVertices[v] = shownVertices[v] || shown;
        }
    }
    const auto memberState = [&](std::optional<MapDocument::SectorId> sector, const QPointF &position) {
        if (!scope && m_hiddenSectors.empty()) {
            return std::pair{true, true};
        }
        if (sector) {
            return std::pair{!scope || scope->count(*sector) != 0, !m_hiddenSectors.count(*sector)};
        }
        const auto candidates = m_document.sectorsAt(position);
        const bool editable = !scope || (candidates.size() == 1 && scope->count(candidates.front()));
        const bool shown = candidates.empty() || std::any_of(candidates.begin(), candidates.end(), [&](auto s) {
                               return !m_hiddenSectors.count(s);
                           });
        return std::pair{editable, shown};
    };
    for (auto *item : m_scene->items()) {
        bool editable = true, visible = true;
        if (auto *wall = dynamic_cast<WallItem *>(item)) {
            const auto id = item->data(wallIdRole).toULongLong();
            editable = wallEditable(id);
            visible = shownWalls[id];
            wall->setInteractive(editable && m_mode == Mode::Lines);
        } else if (auto *vertex = dynamic_cast<VertexItem *>(item)) {
            const auto id = item->data(vertexIdRole).toULongLong();
            editable = vertexEditable(id);
            visible = shownVertices[id];
            vertex->setInteractive(editable && m_mode == Mode::Vertices);
        } else if (auto *sector = dynamic_cast<SectorItem *>(item)) {
            const auto id = item->data(sectorIdRole).toULongLong();
            editable = !scope || scope->count(id);
            visible = !m_hiddenSectors.count(id);
            sector->setInteractive(editable && m_mode == Mode::Sectors);
        } else if (auto *spriteItem = dynamic_cast<SpriteItem *>(item)) {
            const auto &sprite = m_document.sprites()[item->data(spriteIdRole).toULongLong()];
            std::tie(editable, visible) = memberState(sprite.sectorId, sprite.position);
            visible = visible && (m_spritesVisible || m_mode == Mode::Sprites);
            spriteItem->setInteractive(editable && m_mode == Mode::Sprites);
        } else if (auto *player = dynamic_cast<PlayerStartItem *>(item)) {
            std::tie(editable, visible) =
                memberState(m_document.playerStart().sectorId, m_document.playerStart().position);
            player->setInteractive(editable && m_mode == Mode::Sprites);
        } else {
            continue;
        }
        if (!editable || !visible) {
            item->setSelected(false);
        }
        item->setEnabled(editable);
        item->setOpacity(editable ? 1.0 : 0.18);
        item->setVisible(visible);
    }
    viewport()->update();
}

void MapEditor::clearEditingScope()
{
    if (setEditingScope(std::nullopt)) {
        m_hiddenSectors.clear();
        applyEditingScope();
    }
}

std::optional<MapDocument::SectorId> MapEditor::trorTarget()
{
    if (!m_drawingPoints.empty()) {
        reportStatus("Finish or cancel drawing first.");
        return std::nullopt;
    }
    finishPendingEdit();
    std::set<MapDocument::SectorId> candidates;
    for (auto *item : m_scene->selectedItems()) {
        if (dynamic_cast<SectorItem *>(item)) {
            candidates.insert(item->data(sectorIdRole).toULongLong());
        }
    }
    if (candidates.empty() && m_editingScope) {
        candidates = *m_editingScope;
    }
    if (candidates.empty()) {
        reportStatus("Select a sector in Sectors mode, or isolate its layer first.");
        return std::nullopt;
    }
    if (candidates.size() == 1) {
        return *candidates.begin();
    }
    QStringList choices;
    for (auto id : candidates) {
        const auto &s = m_document.sectors()[id];
        choices.append(QString("Sector %1 — %2").arg(id).arg(roomDimensions(m_document, s)));
    }
    bool ok = false;
    const auto choice =
        QInputDialog::getItem(this, "TROR sector", "Choose a sector on the active layer:", choices, 0, false, &ok);
    if (!ok) {
        return std::nullopt;
    }
    return *std::next(candidates.begin(), choices.indexOf(choice));
}

std::vector<MapEditor::TrorLayer> MapEditor::trorLayers()
{
    const auto &sectors = m_document.sectors();
    std::set<MapDocument::SectorId> owners;
    const auto addWall = [&](MapDocument::WallId id) {
        if (id >= m_document.walls().size()) {
            return;
        }
        const auto &wall = m_document.walls()[id];
        if (wall.forwardSector) {
            owners.insert(*wall.forwardSector);
        }
        if (wall.reverseSector) {
            owners.insert(*wall.reverseSector);
        }
    };
    const auto addObject = [&](const auto &object) {
        if (object.sectorId) {
            owners.insert(*object.sectorId);
        } else {
            const auto candidates = m_document.sectorsAt(object.position);
            owners.insert(candidates.begin(), candidates.end());
        }
    };
    for (auto *item : m_scene->selectedItems()) {
        if (dynamic_cast<SectorItem *>(item)) {
            owners.insert(item->data(sectorIdRole).toULongLong());
        } else if (dynamic_cast<WallItem *>(item)) {
            addWall(item->data(wallIdRole).toULongLong());
        } else if (dynamic_cast<VertexItem *>(item)) {
            const auto vertex = item->data(vertexIdRole).toULongLong();
            for (std::size_t id = 0; id < sectors.size(); ++id) {
                if (std::find(sectors[id].vertices.begin(), sectors[id].vertices.end(), vertex)
                    != sectors[id].vertices.end()) {
                    owners.insert(id);
                }
            }
        } else if (dynamic_cast<SpriteItem *>(item)) {
            const auto id = item->data(spriteIdRole).toULongLong();
            if (id < m_document.sprites().size()) {
                addObject(m_document.sprites()[id]);
            }
        } else if (dynamic_cast<PlayerStartItem *>(item)) {
            addObject(m_document.playerStart());
        }
    }
    if (m_mode == Mode::Sectors && !owners.empty()) {
        m_trorLayerSeed = m_sectorSelectionOrder.empty() ? *owners.begin() : m_sectorSelectionOrder.front();
    } else if (m_editingScope && !m_editingScope->empty()) {
        // Also follow the existing above/below and isolation menu commands.
        m_trorLayerSeed = *m_editingScope->begin();
    }
    if (!m_trorLayerSeed || *m_trorLayerSeed >= sectors.size()) {
        m_trorLayerSeed.reset();
        return {};
    }
    std::vector<TrorLayer> layers;
    std::map<MapDocument::SectorId, std::size_t> membership;
    const auto addLayer = [&](MapDocument::SectorId seed) {
        if (membership.count(seed)) {
            return;
        }
        TrorLayer layer;
        layer.sectors = m_document.layerSectors(seed);
        for (auto id : layer.sectors) {
            membership[id] = layers.size();
        }
        layers.push_back(std::move(layer));
    };
    addLayer(*m_trorLayerSeed);
    bool connected = false;
    for (std::size_t index = 0; index < layers.size(); ++index) {
        // Adding a neighboring layer can reallocate the vector.
        const auto members = layers[index].sectors;
        for (auto id : members) {
            for (bool floor : {false, true}) {
                const auto neighbors = m_document.verticalNeighbors(id, floor);
                connected |= !neighbors.empty();
                for (auto peer : neighbors) {
                    addLayer(peer);
                    (floor ? layers[index].below : layers[index].above).insert(peer);
                }
            }
        }
    }
    if (!connected || (!owners.empty() && std::none_of(owners.begin(), owners.end(), [&](auto id) {
            return membership.count(id);
        }))) {
        m_trorLayerSeed.reset();
        return {};
    }
    for (auto &layer : layers) {
        layer.ceilingZ = std::numeric_limits<qreal>::max();
        layer.floorZ = std::numeric_limits<qreal>::lowest();
        layer.active = m_editingScope && *m_editingScope == layer.sectors;
        for (auto id : layer.sectors) {
            const auto &sector = sectors[id];
            const auto a = m_document.vertices()[sector.vertices.front()].position;
            const auto b = m_document.vertices()[sector.vertices[sector.nextWallIndex(0)]].position;
            const auto d = b - a;
            const auto length = std::hypot(d.x(), d.y());
            for (auto vertex : sector.vertices) {
                const auto p = m_document.vertices()[vertex].position - a;
                const auto distance = length > 0 ? (d.x() * p.y() - d.y() * p.x()) / (256 * length) : 0;
                layer.ceilingZ = std::min(
                    layer.ceilingZ, sector.ceilingz + ((sector.ceilingstat & 2) ? sector.ceilingheinum * distance : 0));
                layer.floorZ = std::max(layer.floorZ,
                                        sector.floorz + ((sector.floorstat & 2) ? sector.floorheinum * distance : 0));
            }
        }
    }
    // Topological order respects branches even when sloped height ranges overlap.
    // Cyclic connections fall back to height and sector ID for a stable display.
    std::vector<TrorLayer> ordered;
    std::set<std::size_t> remaining;
    for (std::size_t i = 0; i < layers.size(); ++i) {
        remaining.insert(i);
    }
    const auto higher = [&](std::size_t a, std::size_t b) {
        return layers[a].ceilingZ != layers[b].ceilingZ ? layers[a].ceilingZ < layers[b].ceilingZ
                                                        : *layers[a].sectors.begin() < *layers[b].sectors.begin();
    };
    while (!remaining.empty()) {
        std::optional<std::size_t> next;
        for (auto i : remaining) {
            if (std::any_of(layers[i].above.begin(), layers[i].above.end(), [&](auto id) {
                    return membership.at(id) != i && remaining.count(membership.at(id));
                })) {
                continue;
            }
            if (!next || higher(i, *next)) {
                next = i;
            }
        }
        if (!next) {
            next = *std::min_element(remaining.begin(), remaining.end(), higher);
        }
        ordered.push_back(layers[*next]);
        remaining.erase(*next);
    }
    return ordered;
}

bool MapEditor::activateTrorLayer(MapDocument::SectorId seed)
{
    const auto layers = trorLayers();
    const auto layer = std::find_if(layers.begin(), layers.end(), [&](const auto &entry) {
        return entry.sectors.count(seed);
    });
    if (layer == layers.end()) {
        return false;
    }
    if (!setEditingScope(layer->sectors)) {
        return false;
    }
    m_trorLayerSeed = seed;
    if (trorLayersChanged) {
        trorLayersChanged();
    }
    return true;
}

void MapEditor::isolateCurrentLayer()
{
    const auto id = trorTarget();
    if (id) {
        setEditingScope(m_document.layerSectors(*id));
    }
}

void MapEditor::goTrorLayer(bool floor)
{
    const auto id = trorTarget();
    if (!id) {
        return;
    }
    const auto peers = m_document.verticalNeighbors(*id, floor);
    if (peers.empty()) {
        reportStatus("No TROR connection in that direction.");
        return;
    }
    std::set<MapDocument::SectorId> layer;
    for (auto peer : peers) {
        const auto component = m_document.layerSectors(peer);
        layer.insert(component.begin(), component.end());
    }
    setEditingScope(std::move(layer));
    reportStatus(QString("TROR: editing the layer %1 sector %2. Linked boundaries remain constrained.")
                     .arg(floor ? "below" : "above")
                     .arg(*id));
}

void MapEditor::extendSelectedTror(bool floor)
{
    const auto id = trorTarget();
    if (!id) {
        return;
    }
    QDialog dialog(this);
    dialog.setWindowTitle("Extend TROR sector");
    QFormLayout layout(&dialog);
    HeightSpinBox input;
    input.setRange(1, 1048576);
    input.setSingleStep(1024);
    input.setValue(32768);
    layout.addRow("Height (Build Z or Dukes, e.g. 1.5d)", &input);
    QLabel preview;
    const auto refresh = [&] { preview.setText(DukeScale::describe(input.value() / DukeScale::zPerUnit)); };
    connect(&input, &QSpinBox::valueChanged, &dialog, refresh);
    refresh();
    layout.addRow(&preview);
    layout.addRow(new QLabel("TROR resets interface X panning and linked wall lotag/extra."));
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout.addRow(&buttons);
    connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) { return; }
    const int height = input.value();
    Edit edit(this, floor ? "Extend TROR floor" : "Extend TROR ceiling");
    QString error;
    const auto created = m_document.extendTror(*id, floor, height, error);
    if (!created) {
        reportStatus(error);
        return;
    }
    m_editingScope = m_document.layerSectors(*created);
    rememberScopeTopology();
    rebuildScene();
    updateProperties();
    reportStatus(QString("TROR sector %1 created and isolated. Use Layer above/below to navigate.").arg(*created));
}

void MapEditor::connectSelectedTror()
{
    if (!m_drawingPoints.empty()) {
        reportStatus("Finish or cancel drawing first.");
        return;
    }
    finishPendingEdit();
    if (m_sectorSelectionOrder.size() != 2) {
        reportStatus("Select two matching sectors in Sectors mode first (show both layers).");
        return;
    }
    if (QMessageBox::question(
            this, "Join TROR surfaces",
            "Connect the matching floor and ceiling? Version 9 uses their X panning and the linked walls' upper lotag/lower extra fields for TROR; those values will be reset.")
        != QMessageBox::Yes) {
        return;
    }
    Edit edit(this, "Join TROR surfaces");
    QString error;
    const auto a = m_sectorSelectionOrder[0], b = m_sectorSelectionOrder[1];
    if (!m_document.connectTror(a, b, error) && !m_document.connectTror(b, a, error)) {
        reportStatus(error);
        return;
    }
    rememberScopeTopology();
    rebuildScene();
    updateProperties();
    reportStatus("TROR surfaces connected. Save will use version 9.");
}

void MapEditor::disconnectSelectedTror(bool floor)
{
    const auto id = trorTarget();
    if (!id) {
        return;
    }
    if (QMessageBox::question(
            this, "Disconnect TROR bunch",
            "Disconnect every floor and ceiling in this bunch? The rooms remain, but the connecting planes will become solid.")
        != QMessageBox::Yes) {
        return;
    }
    Edit edit(this, "Disconnect TROR bunch");
    QString error;
    if (!m_document.disconnectTror(*id, floor, error)) {
        reportStatus(error);
        return;
    }
    rebuildScene();
    updateProperties();
    reportStatus("TROR bunch disconnected; geometry preserved.");
}

void MapEditor::drawIndependentSector()
{
    setGeometryMode(GeometryMode::Independent);
    setMode(Mode::Draw);
}

void MapEditor::isolateSelectedSectors()
{
    std::set<MapDocument::SectorId> sectors;
    for (auto *item : m_scene->selectedItems()) {
        if (dynamic_cast<SectorItem *>(item)) {
            sectors.insert(item->data(sectorIdRole).toULongLong());
        }
    }
    if (sectors.empty()) {
        reportStatus("Select the sectors to isolate in Sectors mode first.");
        return;
    }
    setEditingScope(std::move(sectors));
}

void MapEditor::toggleSectorIsolation()
{
    if (m_editingScope) {
        const auto previous = m_hasPreviousScope ? m_previousScope : std::nullopt;
        setEditingScope(previous);
        m_hasPreviousScope = false;
        return;
    }
    isolateSelectedSectors();
}

void MapEditor::filterEditingHeight()
{
    QDialog dialog(this);
    dialog.setWindowTitle("Editable height range (Build Z)");
    QFormLayout layout(&dialog);
    HeightSpinBox top, bottom;
    layout.addRow(new QLabel("Enter Build Z or signed Dukes (e.g. -1.5d)."));
    for (auto *box : {&top, &bottom}) {
        box->setRange(std::numeric_limits<int>::min(), std::numeric_limits<int>::max());
    }
    top.setValue(MapDocument::Sector{}.ceilingz);
    bottom.setValue(0);
    layout.addRow("Top Z (smaller):", &top);
    layout.addRow("Bottom Z (larger):", &bottom);
    QLabel span;
    const auto refresh = [&] {
        const double gap = double(bottom.value()) - top.value();
        span.setText(gap > 0 ? DukeScale::describe(gap / DukeScale::zPerUnit) : "Invalid range");
    };
    connect(&top, &QSpinBox::valueChanged, &dialog, refresh);
    connect(&bottom, &QSpinBox::valueChanged, &dialog, refresh);
    refresh();
    layout.addRow("Span", &span);
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout.addRow(&buttons);
    connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    if (top.value() >= bottom.value()) {
        reportStatus("Top Z must be smaller than bottom Z.");
        return;
    }
    std::set<MapDocument::SectorId> sectors;
    for (std::size_t s = 0; s < m_document.sectors().size(); ++s) {
        // Conservative bounds include all sloped endpoints, not just base Z.
        double ceiling = std::numeric_limits<double>::infinity(), floor = -ceiling;
        for (const auto v : m_document.sectors()[s].vertices) {
            const auto p = m_document.vertices()[v].position;
            ceiling = std::min(ceiling, double(PlayerClearance::surfaceZ(m_document, s, p, false)));
            floor = std::max(floor, double(PlayerClearance::surfaceZ(m_document, s, p)));
        }
        if (ceiling < bottom.value() && floor > top.value()) {
            sectors.insert(s);
        }
    }
    if (sectors.empty()) {
        reportStatus("No sectors intersect that height range; scope unchanged.");
        return;
    }
    setEditingScope(std::move(sectors));
}

bool MapEditor::resolveDrawingScope(const QPointF &position)
{
    if (!m_drawingPoints.empty() || (m_mode == Mode::Draw && m_geometryMode == GeometryMode::Independent)) {
        return true;
    }
    const auto scope = editingScope();
    auto candidates = m_document.sectorsAt(position);
    candidates.erase(std::remove_if(candidates.begin(), candidates.end(),
                                    [&scope](auto s) {
                                        return scope && !scope->count(s);
                                    }),
                     candidates.end());
    if (candidates.size() < 2) {
        return true;
    }
    QStringList choices;
    for (const auto s : candidates) {
        const auto &sector = m_document.sectors()[s];
        choices.append(QString("Sector %1 — %2").arg(s).arg(roomDimensions(m_document, sector)));
    }
    bool ok = false;
    const auto choice = QInputDialog::getItem(
        this, "Choose drawing target",
        "Multiple sectors meet here. Which sector should drawing attach to?\nOther sectors will be grayed out; use Sectors → Show all sectors to reset.",
        choices, 0, false, &ok);
    return ok && setEditingScope(std::set<MapDocument::SectorId>{candidates[choices.indexOf(choice)]});
}

QList<QGraphicsItem *> MapEditor::pickItems(const QPoint &position) const
{
    if (m_resolvedPick) {
        return {m_resolvedPick};
    }
    auto hits = items(position);
    hits.removeIf([](auto *item) {
        return !item->isEnabled();
    });
    return hits;
}

bool MapEditor::resolveAmbiguousPick(const QPoint &position)
{
    QList<QGraphicsItem *> candidates;
    QStringList labels;
    const int role = m_mode == Mode::Sectors    ? sectorIdRole
                     : m_mode == Mode::Lines    ? wallIdRole
                     : m_mode == Mode::Vertices ? vertexIdRole
                                                : spriteIdRole;
    for (auto *item : items(position)) {
        if (!item->isEnabled() || !item->data(role).isValid()) {
            continue;
        }
        candidates.append(item);
        const auto id = item->data(role).toULongLong();
        QString label = QString("%1 %2")
                            .arg(m_mode == Mode::Sectors    ? "Sector"
                                 : m_mode == Mode::Lines    ? "Wall"
                                 : m_mode == Mode::Vertices ? "Vertex"
                                                            : "Sprite")
                            .arg(id);
        if (m_mode == Mode::Sectors) {
            const auto &s = m_document.sectors()[id];
            label += " — " + roomDimensions(m_document, s);
        } else if (m_mode == Mode::Sprites) {
            const auto &sprite = m_document.sprites()[id];
            label += QString(" — sector %1, Z %2")
                         .arg(sprite.sectorId ? QString::number(*sprite.sectorId) : "unassigned")
                         .arg(sprite.z);
        } else {
            QStringList owners;
            for (std::size_t s = 0; s < m_document.sectors().size(); ++s) {
                const auto &sector = m_document.sectors()[s];
                const auto &ids = m_mode == Mode::Lines ? sector.walls : sector.vertices;
                if (std::find(ids.begin(), ids.end(), id) != ids.end()) {
                    owners.append(QString("sector %1 (Z %2…%3)").arg(s).arg(sector.ceilingz).arg(sector.floorz));
                }
            }
            label += " — " + owners.join(", ");
        }
        labels.append(label);
    }
    if (candidates.size() < 2) {
        return true;
    }
    QInputDialog dialog(this);
    dialog.setWindowTitle("Choose edit target");
    dialog.setLabelText("Several objects are under the pointer. Preview a target, then choose an action:");
    dialog.setComboBoxItems(labels);
    dialog.setComboBoxEditable(false);
    // QInputDialog creates its layout lazily with its standard buttons.
    dialog.setOkButtonText("Apply");
    QComboBox operation(&dialog);
    operation.setObjectName("OverlapAction");
    operation.setAccessibleName("Action for the selected overlap target");
    operation.addItems({"Edit this sector", "Hide this sector", "Isolate this layer"});
    if (m_mode == Mode::Sectors) {
        auto *layout = qobject_cast<QVBoxLayout *>(dialog.layout());
        if (layout) {
            layout->insertWidget(layout->count() - 1, &operation);
        } else {
            dialog.layout()->addWidget(&operation);
        }
    } else {
        operation.hide();
    }
    auto *preview = m_scene->addPath({}, cosmeticPen(hoverColor, 2), QColor(80, 210, 255, 80));
    preview->setZValue(25);
    preview->setAcceptedMouseButtons(Qt::NoButton);
    const auto update = [&](const QString &text) {
        const auto index = labels.indexOf(text);
        if (index >= 0) {
            preview->setPath(candidates[index]->mapToScene(candidates[index]->shape()));
        }
    };
    connect(&dialog, &QInputDialog::textValueChanged, &dialog, update);
    update(labels.front());
    const bool accepted = dialog.exec() == QDialog::Accepted;
    delete preview;
    if (!accepted) {
        return false;
    }
    auto *target = candidates[labels.indexOf(dialog.textValue())];
    if (m_mode == Mode::Sectors && operation.currentIndex() != 0) {
        const auto id = target->data(sectorIdRole).toULongLong();
        if (operation.currentIndex() == 1) {
            m_hiddenSectors.insert(id);
            rememberScopeTopology();
            applyEditingScope();
        } else {
            setEditingScope(m_document.layerSectors(id));
        }
        return false;
    }
    m_resolvedPick = target;
    return true;
}

std::optional<QPointF> MapEditor::axisOrigin() const
{
    if (m_transformGesture && m_transformGesture->pickingPivot) {
        return m_axisPivotOrigin;
    }
    if (m_floatingPaste && (m_floatingPaste->following || m_floatingPaste->dragging)) {
        return m_floatingPaste->anchor + m_floatingPaste->dragOffset;
    }
    if (m_draggingVertices || m_draggingSprites || m_keyboardMove) {
        return m_vertexDragAnchor;
    }
    if (m_mode == Mode::Draw && m_drawTool == DrawTool::Freeform && !m_drawingPoints.empty()) {
        return m_drawingPoints.back();
    }
    return std::nullopt;
}

QPointF MapEditor::constrainPoint(QPointF point, QPointF origin, bool snap) const
{
    if (m_axisConstraint == AxisConstraint::None) {
        return snap ? m_scene->snapToGrid(point) : point;
    }
    const QPointF direction = m_axisConstraint == AxisConstraint::X ? QPointF(1, 0) : QPointF(0, 1);
    qreal distance = QPointF::dotProduct(point - origin, direction);
    if (snap) {
        // Intersect the map-axis guide with the nearest grid line. Choosing
        // the dominant grid component remains stable even on a rotated grid.
        const auto gridOrigin = m_scene->toGrid(origin);
        const auto gridDirection = m_scene->toGrid(direction);
        const bool x = std::abs(gridDirection.x()) >= std::abs(gridDirection.y());
        const qreal base = x ? gridOrigin.x() : gridOrigin.y();
        const qreal scale = x ? gridDirection.x() : gridDirection.y();
        const qreal spacing = m_scene->gridSize();
        distance = (std::round((base + distance * scale) / spacing) * spacing - base) / scale;
    }
    return origin + direction * distance;
}

void MapEditor::clearAxisConstraint()
{
    const bool wasConstrained = m_axisConstraint != AxisConstraint::None;
    m_axisConstraint = AxisConstraint::None;
    if (wasConstrained) {
        reportStatus("Axis constraint off.");
    }
    viewport()->update();
}

QPointF MapEditor::snappedPosition(const QPoint &viewportPosition, bool disableSnapping) const
{
    const QPointF scenePosition = mapToScene(viewportPosition);
    if (m_axisConstraint != AxisConstraint::None) {
        if (const auto origin = axisOrigin()) {
            if (!disableSnapping) {
                // Only snap to vertices actually on the guide; never move the
                // locked coordinate to reach a nearby off-axis vertex.
                const auto projected = constrainPoint(scenePosition, *origin, false);
                const qreal tolerance = snapRadiusPixels / std::max(std::abs(transform().m11()), 0.0001);
                QPointF nearest;
                qreal distance = tolerance;
                bool found = false;
                const auto consider = [&](QPointF p) {
                    if (QLineF(p, constrainPoint(p, *origin, false)).length() > 0.00001) {
                        return;
                    }
                    const auto d = QLineF(p, projected).length();
                    if (d <= distance) {
                        nearest = p;
                        distance = d;
                        found = true;
                    }
                };
                for (std::size_t id = 0; id < m_document.vertices().size(); ++id) {
                    if (vertexEditable(id)) {
                        consider(m_document.vertices()[id].position);
                    }
                }
                for (const auto &point : m_drawingPoints) {
                    consider(point);
                }
                // An axis-constrained drawing segment can still meet a wall
                // exactly, including a diagonal wall between grid crossings.
                if (m_mode == Mode::Draw && !found) {
                    for (std::size_t id = 0; id < m_document.walls().size(); ++id) {
                        if (!wallEditable(id)) {
                            continue;
                        }
                        const auto &wall = m_document.walls()[id];
                        const auto a = m_document.vertices()[wall.start].position;
                        const auto d = m_document.vertices()[wall.end].position - a;
                        const bool alongX = m_axisConstraint == AxisConstraint::X;
                        const auto extent = alongX ? d.y() : d.x();
                        if (std::abs(extent) < 0.00001) {
                            continue;
                        }
                        const auto t = ((alongX ? origin->y() : origin->x()) - (alongX ? a.y() : a.x())) / extent;
                        if (t >= 0 && t <= 1) {
                            consider(a + t * d);
                        }
                    }
                }
                if (found) {
                    return nearest;
                }
            }
            return constrainPoint(scenePosition, *origin, !disableSnapping);
        }
    }
    if (disableSnapping) {
        return scenePosition;
    }
    if (m_mode == Mode::Draw && m_splitWall) {
        return m_splitPosition;
    }

    const qreal sceneTolerance = snapRadiusPixels / std::max(std::abs(transform().m11()), 0.0001);
    qreal nearestDistance = sceneTolerance;
    QPointF result;
    bool foundVertex = false;
    for (std::size_t id = 0; id < m_document.vertices().size(); ++id) {
        if (!vertexEditable(id)) {
            continue;
        }
        const auto &vertex = m_document.vertices()[id];
        const qreal distance = QLineF(scenePosition, vertex.position).length();
        if (distance <= nearestDistance) {
            nearestDistance = distance;
            result = vertex.position;
            foundVertex = true;
        }
    }

    for (const QPointF &point : m_drawingPoints) {
        const qreal distance = QLineF(scenePosition, point).length();
        if (distance <= nearestDistance) {
            nearestDistance = distance;
            result = point;
            foundVertex = true;
        }
    }

    if (foundVertex) {
        return result;
    }

    return m_scene->snapToGrid(scenePosition);
}

void MapEditor::copySelectedSectors()
{
    if (m_floatingPaste) {
        m_sectorClipboard = m_floatingPaste->fragment;
        reportStatus("Floating sectors copied.");
        return;
    }
    if (m_mode != Mode::Sectors) {
        reportStatus("Switch to Sectors mode to copy sectors.");
        return;
    }
    QString error;
    MapDocument fragment;
    if (!m_document.copySectors(m_sectorSelectionOrder, fragment, error)) {
        reportStatus(error);
        return;
    }
    m_sectorClipboard = std::move(fragment);
    reportStatus(QString("%1 sector(s) copied.").arg(m_sectorClipboard->sectors().size()));
}

void MapEditor::pasteCopiedSectors()
{
    if (!m_sectorClipboard) {
        reportStatus("No copied sectors to paste.");
        return;
    }
    if (settleFloatingPaste()) {
        beginFloatingPaste(*m_sectorClipboard);
    }
}

bool MapEditor::prefabSelection(MapDocument &fragment, QString &error) const
{
    if (m_mode != Mode::Sectors || m_floatingPaste || m_sectorSelectionOrder.empty()) {
        error = "Select one or more placed sectors in Sectors mode.";
        return false;
    }
    return m_document.copySectors(m_sectorSelectionOrder, fragment, error);
}

bool MapEditor::preparePrefabInsertion(QString &error)
{
    if (!m_drawingPoints.empty()) {
        error = "Finish drawing before inserting a prefab.";
        return false;
    }
    finishPendingEdit();
    return settleFloatingPaste(&error);
}

void MapEditor::beginFloatingPaste(MapDocument fragment, EffectChannels::Mapping freshChannels)
{
    if (fragment.vertices().empty() || m_floatingPaste) {
        return;
    }
    finishPendingEdit();
    setMode(Mode::Sectors);
    clearSplitPreview();
    m_scene->clearSelection();
    FloatingSectorPaste paste;
    paste.fragment = std::move(fragment);
    paste.freshChannels = std::move(freshChannels);
    paste.anchor = paste.fragment.vertices().front().position;
    const QPoint pointer = viewport()->mapFromGlobal(QCursor::pos());
    const QPointF position = mapToScene(viewport()->rect().contains(pointer) ? pointer : viewport()->rect().center());
    paste.offset = m_scene->snapToGrid(position) - paste.anchor;
    m_floatingPaste = std::move(paste);
    updateFloatingPaste();
    setFocus(Qt::OtherFocusReason);
    reportStatus("Sectors pasted: right-drag or M to move; click outside to settle; Escape cancels.");
}

void MapEditor::updateFloatingPaste()
{
    if (!m_floatingPaste) {
        return;
    }
    if (!m_floatingPasteItem) {
        QPainterPath path;
        // Union sector fills so overlapping TROR layers remain pickable.
        for (const auto &sector : m_floatingPaste->fragment.sectors()) {
            QPainterPath outline;
            outline.setFillRule(Qt::OddEvenFill);
            for (std::size_t i = 0; i < sector.vertices.size(); ++i) {
                const auto p = m_floatingPaste->fragment.vertices()[sector.vertices[i]].position;
                if (i == 0
                    || std::find(sector.loopStarts.begin(), sector.loopStarts.end(), i) != sector.loopStarts.end()) {
                    outline.moveTo(p);
                } else {
                    outline.lineTo(p);
                }
                if (sector.nextWallIndex(i) <= i) {
                    outline.closeSubpath();
                }
            }
            path = path.united(outline);
        }
        m_floatingPasteItem = m_scene->addPath(path, cosmeticPen(QColor(255, 210, 80), 2), QColor(255, 210, 80, 55));
        m_floatingPasteItem->setFlag(QGraphicsItem::ItemIsSelectable);
        m_floatingPasteItem->setZValue(30);
        // Keep internal shared walls and sprites visible inside the group fill.
        QPainterPath details;
        for (const auto &wall : m_floatingPaste->fragment.walls()) {
            details.moveTo(m_floatingPaste->fragment.vertices()[wall.start].position);
            details.lineTo(m_floatingPaste->fragment.vertices()[wall.end].position);
        }
        for (const auto &sprite : m_floatingPaste->fragment.sprites()) {
            details.addEllipse(sprite.position, 32, 32);
            const auto angle = sprite.angle * 3.14159265358979323846 / 180;
            details.moveTo(sprite.position);
            details.lineTo(sprite.position + QPointF(std::cos(angle), std::sin(angle)) * 64);
        }
        auto *lines = new QGraphicsPathItem(details, m_floatingPasteItem);
        lines->setPen(cosmeticPen(QColor(255, 210, 80), 1));
        lines->setAcceptedMouseButtons(Qt::NoButton);
        m_floatingPasteItem->setSelected(true);
    }
    m_floatingPasteItem->setPos(m_floatingPaste->offset);
}

void MapEditor::cancelFloatingPaste()
{
    clearAxisConstraint();
    finishTransform(true);
    m_floatingPaste.reset();
    auto *item = m_floatingPasteItem;
    m_floatingPasteItem = nullptr;
    delete item;
    setCursor(Qt::CrossCursor);
    updateProperties();
}

bool MapEditor::settleFloatingPaste(QString *failure)
{
    if (!m_floatingPaste) {
        return true;
    }
    QString error;
    MapDocument candidate = m_document;
    if (!m_floatingPaste->freshChannels.empty()
        && !EffectChannels::available(m_floatingPaste->freshChannels, m_document)) {
        error = "A reserved effect channel is now in use. Cancel and insert the prefab again.";
    }
    if (!error.isEmpty() || !candidate.pasteSectors(m_floatingPaste->fragment, m_floatingPaste->offset, error,
                                m_geometryMode == GeometryMode::Connect, editingScope())) {
        if (failure) {
            *failure = error;
        }
        if (m_floatingPasteItem) {
            m_floatingPasteItem->setSelected(true);
        }
        reportStatus("Cannot settle pasted sectors: " + error);
        return false;
    }
    const auto count = m_floatingPaste->fragment.sectors().size();
    cancelFloatingPaste();
    Edit edit(this, "Paste sectors");
    if (m_editingScope) {
        for (auto id = m_document.sectors().size(); id < candidate.sectors().size(); ++id) {
            m_editingScope->insert(id);
        }
    }
    m_document = std::move(candidate);
    rememberScopeTopology();
    for (const auto &sprite : m_document.sprites()) {
        const int key = sprite.texture * 256 + sprite.palette;
        if (m_textureResolver && sprite.texture >= 0 && !m_spriteTextures.contains(key)) {
            m_spriteTextures.insert(key, m_textureResolver(sprite.texture, sprite.palette));
        }
    }
    rebuildScene();
    updateProperties();
    reportStatus(QString("%1 sector(s) placed.").arg(count));
    return true;
}

void MapEditor::rotateSelection()
{
    startTransform(false);
}
void MapEditor::mirrorSelection(bool horizontal)
{
    startTransform(true, horizontal);
}

void MapEditor::startTransform(bool mirror, bool horizontal)
{
    finishPendingEdit();
    if (m_mode == Mode::Draw) {
        reportStatus("Select geometry or sprites before transforming.");
        return;
    }
    clearSplitPreview();
    TransformGesture gesture;
    gesture.before = Snapshot{m_document, selection(), m_referenceImage};
    gesture.floating = m_floatingPaste.has_value();
    gesture.mirror = mirror;
    gesture.angle = mirror ? m_scene->gridAngle() + (horizontal ? 90 : 0) : 0;
    if (gesture.floating) {
        m_floatingPaste->following = m_floatingPaste->dragging = false;
        gesture.before.document = m_floatingPaste->fragment;
        for (std::size_t s = 0; s < gesture.before.document.sectors().size(); ++s) {
            gesture.targets.sectors.insert(s);
        }
    } else {
        for (const auto &[role, id] : gesture.before.selection.items) {
            if (role == vertexIdRole) {
                gesture.targets.vertices.insert(id);
            } else if (role == wallIdRole) {
                gesture.targets.vertices.insert(m_document.walls()[id].start);
                gesture.targets.vertices.insert(m_document.walls()[id].end);
            } else if (role == sectorIdRole) {
                gesture.targets.sectors.insert(id);
            } else if (role == spriteIdRole) {
                gesture.targets.sprites.insert(id);
            } else if (role < 0) {
                gesture.targets.playerStart = true;
            }
        }
    }
    auto vertices = gesture.targets.vertices;
    for (auto id : gesture.targets.sectors) {
        const auto &sector = gesture.before.document.sectors()[id];
        vertices.insert(sector.vertices.begin(), sector.vertices.end());
    }
    std::vector<QPointF> positions;
    for (auto id : vertices) {
        positions.push_back(gesture.before.document.vertices()[id].position);
    }
    for (auto id : gesture.targets.sprites) {
        positions.push_back(gesture.before.document.sprites()[id].position);
    }
    if (gesture.targets.playerStart) {
        positions.push_back(gesture.before.document.playerStart().position);
    }
    if (positions.empty()) {
        reportStatus("Select objects before transforming.");
        return;
    }
    auto minimum = positions.front(), maximum = minimum;
    for (const auto p : positions) {
        minimum.setX(std::min(minimum.x(), p.x()));
        minimum.setY(std::min(minimum.y(), p.y()));
        maximum.setX(std::max(maximum.x(), p.x()));
        maximum.setY(std::max(maximum.y(), p.y()));
    }
    gesture.pivot = (minimum + maximum) / 2;
    if (gesture.floating) {
        gesture.pivot += m_floatingPaste->offset;
    }
    auto *dialog = new QDialog(this, Qt::Tool);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(mirror ? "Mirror selection" : "Rotate selection");
    gesture.dialog = dialog;
    auto *layout = new QFormLayout(dialog);
    const auto spin = [dialog](qreal minimum, qreal maximum, qreal value) {
        auto *box = new QDoubleSpinBox(dialog);
        box->setRange(minimum, maximum);
        box->setDecimals(2);
        box->setValue(value);
        return box;
    };
    gesture.angleBox = spin(-36000, 36000, gesture.angle);
    gesture.angleBox->setObjectName("transformAngle");
    gesture.angleBox->setSuffix("°");
    layout->addRow(mirror ? "Mirror axis angle" : "Angle (clockwise)", gesture.angleBox);
    if (!mirror) {
        auto *row = new QHBoxLayout;
        for (int delta : {-90, 90}) {
            auto *button = new QPushButton(delta < 0 ? "−90°" : "+90°", dialog);
            row->addWidget(button);
            connect(button, &QPushButton::clicked, dialog, [this, delta] {
                if (m_transformGesture) {
                    m_transformGesture->angleBox->setValue(m_transformGesture->angle + delta);
                }
            });
        }
        layout->addRow(row);
    }
    gesture.pivotX = spin(-sceneExtent, sceneExtent, gesture.pivot.x());
    gesture.pivotY = spin(-sceneExtent, sceneExtent, gesture.pivot.y());
    gesture.pivotX->setObjectName("transformPivotX");
    gesture.pivotY->setObjectName("transformPivotY");
    layout->addRow("Pivot X", gesture.pivotX);
    layout->addRow("Pivot Y", gesture.pivotY);
    auto *pick = new QPushButton("Pick pivot in map", dialog);
    layout->addRow(pick);
    gesture.message = new QLabel(dialog);
    gesture.message->setWordWrap(true);
    gesture.message->setMinimumWidth(300);
    layout->addRow(gesture.message);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, dialog);
    layout->addRow(buttons);
    m_transformGesture = std::move(gesture);
    connect(m_transformGesture->angleBox, &QDoubleSpinBox::valueChanged, dialog, [this](double value) {
        if (!m_transformGesture) {
            return;
        }
        m_transformGesture->angle = value;
        m_transformGesture->pointerAngle.reset();
        updateTransformPreview();
    });
    const auto pivotChanged = [this] {
        if (!m_transformGesture) {
            return;
        }
        auto &g = *m_transformGesture;
        g.pivot = {g.pivotX->value(), g.pivotY->value()};
        g.pointerAngle.reset();
        updateTransformPreview();
    };
    connect(m_transformGesture->pivotX, &QDoubleSpinBox::valueChanged, dialog, pivotChanged);
    connect(m_transformGesture->pivotY, &QDoubleSpinBox::valueChanged, dialog, pivotChanged);
    connect(pick, &QPushButton::clicked, dialog, [this] {
        if (!m_transformGesture) {
            return;
        }
        clearAxisConstraint();
        m_axisPivotOrigin = m_transformGesture->pivot;
        m_axisPointer = mapFromScene(m_axisPivotOrigin);
        m_transformGesture->pickingPivot = true;
        m_transformGesture->message->setText("Click the new pivot in the map.");
        setFocus();
    });
    connect(buttons, &QDialogButtonBox::accepted, dialog, [this] {
        finishTransform(false);
    });
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    connect(dialog, &QDialog::rejected, this, [this] {
        finishTransform(true);
    });
    updateTransformPreview();
    dialog->show();
    setFocus();
}

void MapEditor::updateTransformPreview()
{
    if (!m_transformGesture) {
        return;
    }
    auto &g = *m_transformGesture;
    auto candidate = g.before.document;
    QString error;
    const auto offset = g.floating && m_floatingPaste ? m_floatingPaste->offset : QPointF{};
    g.valid = candidate.transformSelection(g.targets, g.pivot - offset, g.angle, g.mirror, error);
    if (g.valid) {
        g.preview = std::move(candidate);
    }
    if (g.pickingPivot) {
        g.message->setText("Click the pivot; X / Y restrict movement along map axes; Alt disables snapping.");
        viewport()->update();
        return;
    }
    g.message->setText(
        g.valid
            ? (g.mirror ? "Click or Enter to apply; Escape to cancel. The axis passes through the pivot."
                        : "Click or Enter to apply; Escape to cancel. Rotation snaps to 15°; Alt allows free rotation.")
            : error);
    reportStatus(g.valid ? "Transform preview: click or Enter to apply; Escape to cancel." : error);
    viewport()->update();
}

void MapEditor::finishTransform(bool cancel)
{
    if (!m_transformGesture) {
        return;
    }
    if (!cancel && !m_transformGesture->valid) {
        reportStatus(m_transformGesture->message->text());
        return;
    }
    clearAxisConstraint();
    auto gesture = std::move(*m_transformGesture);
    m_transformGesture.reset();
    gesture.dialog->close();
    if (!cancel) {
        if (gesture.floating && m_floatingPaste) {
            m_floatingPaste->fragment = std::move(gesture.preview);
            m_floatingPaste->anchor = m_floatingPaste->fragment.vertices().front().position;
            delete m_floatingPasteItem;
            m_floatingPasteItem = nullptr;
            updateFloatingPaste();
        } else {
            Edit edit(this, gesture.mirror ? "Mirror selection" : "Rotate selection");
            restore(Snapshot{std::move(gesture.preview), gesture.before.selection, gesture.before.reference});
        }
    }
    viewport()->update();
    reportStatus(cancel ? "Transform cancelled." : "Selection transformed.");
}

void MapEditor::setEffectConnectionsVisible(bool visible)
{
    m_effectConnectionsVisible = visible;
    viewport()->update();
}

void MapEditor::paintEffectConnections(QPainter *painter) const
{
    EffectLinks::Selection selected;
    selected.reversed = m_wallSideReversed;
    for (auto *item : m_scene->selectedItems()) {
        if (dynamic_cast<SpriteItem *>(item)) {
            selected.sprites.insert(item->data(spriteIdRole).toULongLong());
        } else if (dynamic_cast<WallItem *>(item)) {
            selected.walls.insert(item->data(wallIdRole).toULongLong());
        } else if (dynamic_cast<SectorItem *>(item)) {
            selected.sectors.insert(item->data(sectorIdRole).toULongLong());
        }
    }
    if (selected.sprites.empty() && selected.walls.empty() && selected.sectors.empty()) {
        return;
    }
    const auto links = EffectLinks::resolve(m_document, selected, m_hiddenSectors);
    if (links.empty()) {
        return;
    }

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    const QColor cyan(45, 230, 255);
    const qreal pixel = 1 / std::abs(transform().m11());
    auto dashed = cosmeticPen(cyan, 1.5);
    dashed.setStyle(Qt::DashLine);
    const auto outline = cosmeticPen(cyan, 2);
    std::set<size_t> filled;
    for (const auto &link : links) {
        for (const auto *end : {&link.from, &link.to}) {
            if (end->sector && *end->sector < m_document.sectors().size() && filled.insert(*end->sector).second) {
                painter->fillPath(m_document.sectorPath(*end->sector), QColor(45, 230, 255, 35));
            }
            painter->setPen(outline);
            painter->setBrush(Qt::NoBrush);
            if (end->wall) {
                if (!selected.walls.count(*end->wall)) {
                    const auto &wall = m_document.walls()[*end->wall];
                    painter->drawLine(m_document.vertices()[wall.start].position, m_document.vertices()[wall.end].position);
                }
            } else {
                painter->drawEllipse(end->position, 13 * pixel, 13 * pixel);
            }
        }

        // Keep arrowheads legible at any zoom and clear of endpoint markers.
        QLineF line(link.from.position, link.to.position);
        if (line.length() <= 26 * pixel) {
            continue;
        }
        const auto step = line.unitVector().p2() - line.p1();
        line.setPoints(line.p1() + step * (13 * pixel), line.p2() - step * (13 * pixel));
        painter->setPen(dashed);
        painter->drawLine(line);
        if (link.directed && line.length() > 8 * pixel) {
            const auto base = line.p2() - step * (8 * pixel);
            const auto wing = QPointF(-step.y(), step.x()) * (4 * pixel);
            painter->setPen(Qt::NoPen);
            painter->setBrush(cyan);
            painter->drawPolygon(QPolygonF{line.p2(), base + wing, base - wing});
        }
    }
    painter->restore();
}

void MapEditor::applyEffect(MapDocument result, const QString &label)
{
    Edit edit(this, label);
    restore({std::move(result), selection(), m_referenceImage});
}

void MapEditor::paintEffectPreview(QPainter *painter) const
{
    if (!m_effectPreview.result) {
        return;
    }
    const auto &map = *m_effectPreview.result;
    painter->save();
    const QColor green(94, 255, 158);
    auto pen = cosmeticPen(green, 2);
    pen.setStyle(Qt::DashLine);
    painter->setPen(pen);
    painter->setBrush(QColor(94, 255, 158, 42));
    for (auto id : m_effectPreview.sectors) {
        painter->drawPath(map.sectorPath(id));
    }
    const auto &sprites = map.sprites();
    const auto first = m_effectPreview.firstSprite;
    if (sprites.size() == first + 2) {
        painter->drawLine(sprites[first].position, sprites.back().position);
    }
    for (size_t i = first; i < sprites.size(); ++i) {
        const auto &sprite = sprites[i];
        painter->save();
        painter->translate(sprite.position);
        painter->scale(1 / transform().m11(), 1 / transform().m22());
        painter->setPen(cosmeticPen(green, 2));
        painter->setBrush(QColor(10, 40, 30, 210));
        painter->drawEllipse(QPointF(), 7, 7);
        const QString label = sprite.texture == 1 ? QString("SE %1").arg(static_cast<quint16>(sprite.lotag)) : "Switch";
        const QRect box(10, -26, painter->fontMetrics().horizontalAdvance(label) + 10, 22);
        painter->fillRect(box, QColor(0, 0, 0, 210));
        painter->drawText(box, Qt::AlignCenter, label);
        if (sprite.texture == 134 || sprite.lotag == 7) {
            painter->rotate(sprite.angle);
            painter->drawLine(7, 0, 21, 0);
            painter->drawLine(21, 0, 16, -4);
            painter->drawLine(21, 0, 16, 4);
        }
        painter->restore();
    }
    painter->restore();
}

void MapEditor::drawForeground(QPainter *painter, const QRectF &rect)
{
    QGraphicsView::drawForeground(painter, rect);
    if (m_stairs) {
        painter->save();
        painter->resetTransform();
        painter->setPen(QPen(Qt::white, 2));
        for (const auto &step : m_stairs->treads) {
            QLineF arrow(mapFromScene(step.front.center()), mapFromScene(step.back.center()));
            if (arrow.length() < 12) {
                continue;
            }
            if (m_stairs->treads.back().floor > m_stairs->treads.front().floor) {
                arrow = QLineF(arrow.p2(), arrow.p1());
            }
            const auto v = arrow.unitVector().p2() - arrow.p1();
            const auto n = QPointF(-v.y(), v.x());
            const auto center = arrow.center();
            painter->drawPolyline(QPolygonF{center-v*3+n*4, center+v*3, center-v*3-n*4});
            if (arrow.length() > 36 && step.front.length() * std::abs(transform().m11()) > 140) {
                painter->drawText(center + n*12, QString::number(step.floor));
            }
        }
        if (m_stairLocked) {
            const auto &steps = m_stairs->treads;
            const auto handle = [&](QPointF point, QString label) {
                const auto pos = mapFromScene(point);
                painter->setBrush(QColor(0, 115, 160));
                painter->drawEllipse(pos, 6, 6);
                painter->drawText(pos + QPoint(9, -6), label);
            };
            handle(steps.back().back.p2(), "Width");
            handle(steps.back().back.center(), "Shift");
            handle(steps[steps.size()/2].front.center(), "Bend");
        }
        painter->restore();
    }
    paintEffectPreview(painter);
    if (m_effectConnectionsVisible) {
        paintEffectConnections(painter);
    }
    if (m_startPress) {
        painter->save();
        painter->translate(snappedPosition(*m_startPress, m_startUnsnapped));
        painter->scale(1 / transform().m11(), 1 / transform().m22());
        painter->setOpacity(0.85);
        paintStart(painter, static_cast<int>(*m_startType), placementAngle(m_axisPointer), false, false);
        painter->restore();
    }
    paintReferenceHandles(painter);
    if (m_axisConstraint != AxisConstraint::None) {
        if (const auto origin = axisOrigin()) {
            painter->save();
            auto pen = cosmeticPen(QColor(255, 190, 60), 1);
            pen.setStyle(Qt::DashLine);
            painter->setPen(pen);
            if (m_axisConstraint == AxisConstraint::X) {
                painter->drawLine(QPointF(rect.left(), origin->y()), QPointF(rect.right(), origin->y()));
            } else {
                painter->drawLine(QPointF(origin->x(), rect.top()), QPointF(origin->x(), rect.bottom()));
            }
            painter->restore();
        }
    }
    if (!m_transformGesture) {
        return;
    }
    const auto &g = *m_transformGesture;
    painter->save();
    painter->setPen(cosmeticPen(g.valid ? QColor(80, 210, 255) : QColor(255, 90, 90), 2));
    const qreal size = 8 / std::abs(transform().m11());
    painter->drawLine(g.pivot - QPointF(size, 0), g.pivot + QPointF(size, 0));
    painter->drawLine(g.pivot - QPointF(0, size), g.pivot + QPointF(0, size));
    if (g.valid) {
        const auto offset = g.floating && m_floatingPaste ? m_floatingPaste->offset : QPointF{};
        painter->translate(offset);
        auto vertices = g.targets.vertices;
        for (auto id : g.targets.sectors) {
            const auto &s = g.preview.sectors()[id];
            vertices.insert(s.vertices.begin(), s.vertices.end());
        }
        for (const auto &wall : g.preview.walls()) {
            if (vertices.count(wall.start) || vertices.count(wall.end)) {
                painter->drawLine(g.preview.vertices()[wall.start].position, g.preview.vertices()[wall.end].position);
            }
        }
        const auto arrow = [&](const auto &object) {
            const auto radians = object.angle * std::acos(-1.0) / 180;
            painter->drawEllipse(object.position, size / 2, size / 2);
            painter->drawLine(object.position,
                              object.position + QPointF(std::cos(radians), std::sin(radians)) * size * 2);
        };
        for (std::size_t id = 0; id < g.preview.sprites().size(); ++id) {
            if (g.targets.sprites.count(id) || !(g.preview.sprites()[id] == g.before.document.sprites()[id])) {
                arrow(g.preview.sprites()[id]);
            }
        }
        if (g.targets.playerStart || !(g.preview.playerStart() == g.before.document.playerStart())) {
            arrow(g.preview.playerStart());
        }
    }
    painter->restore();
}

void MapEditor::moveSelection()
{
    clearAxisConstraint();
    finishTransform(true);
    if (m_floatingPaste) {
        m_floatingPaste->following = true;
        const auto pointer = viewport()->mapFromGlobal(QCursor::pos());
        m_axisPointer = viewport()->rect().contains(pointer) ? pointer : viewport()->rect().center();
        m_floatingPaste->dragStart = mapToScene(m_axisPointer);
        m_floatingPaste->dragOffset = m_floatingPaste->offset;
        setCursor(Qt::SizeAllCursor);
        setFocus(Qt::OtherFocusReason);
        return;
    }
    if (m_keyboardMove || m_mode == Mode::Draw) {
        return;
    }
    finishPendingEdit();
    const auto selected = m_scene->selectedItems();
    if (selected.empty()) {
        reportStatus("Select objects before moving them.");
        return;
    }
    clearSplitPreview();
    m_draggedVertices.clear();
    m_draggedWalls.clear();
    m_draggedSectors.clear();
    m_draggedSprites.clear();
    m_draggingPlayerStart = false;
    const auto addVertex = [this](MapDocument::VertexId id) {
        if (std::none_of(m_draggedVertices.begin(), m_draggedVertices.end(), [id](const auto &entry) {
                return entry.first == id;
            })) {
            m_draggedVertices.emplace_back(id, m_document.vertices()[id].position);
        }
    };
    for (auto *item : selected) {
        if (m_mode == Mode::Vertices && dynamic_cast<VertexItem *>(item)) {
            addVertex(item->data(vertexIdRole).toULongLong());
        } else if (m_mode == Mode::Lines && dynamic_cast<WallItem *>(item)) {
            const auto id = item->data(wallIdRole).toULongLong();
            m_draggedWalls.push_back(id);
            addVertex(m_document.walls()[id].start);
            addVertex(m_document.walls()[id].end);
        } else if (m_mode == Mode::Sectors && dynamic_cast<SectorItem *>(item)) {
            const auto id = item->data(sectorIdRole).toULongLong();
            m_draggedSectors.push_back(id);
            for (auto vertex : m_document.sectors()[id].vertices) {
                addVertex(vertex);
            }
        } else if (m_mode == Mode::Sprites && dynamic_cast<SpriteItem *>(item)) {
            const auto id = item->data(spriteIdRole).toULongLong();
            m_draggedSprites.emplace_back(id, m_document.sprites()[id].position);
        } else if (m_mode == Mode::Sprites && dynamic_cast<PlayerStartItem *>(item)) {
            m_draggingPlayerStart = true;
            m_draggedPlayerStart = m_document.playerStart().position;
        }
    }
    if (m_draggedVertices.empty() && m_draggedSprites.empty() && !m_draggingPlayerStart) {
        return;
    }
    setFocus(Qt::OtherFocusReason);
    beginEdit("Move selection");
    m_mouseEdit = m_keyboardMove = true;
    m_vertexDragDocument = m_document;
    m_draggingVertices = !m_draggedVertices.empty();
    m_draggingSprites = !m_draggedSprites.empty() || m_draggingPlayerStart;
    m_spriteDragMoved = true; // Keyboard movement never opens the texture picker.
    const QPoint pointer = viewport()->mapFromGlobal(QCursor::pos());
    m_moveAwaitingPointer = !viewport()->rect().contains(pointer);
    m_axisPointer = pointer;
    m_vertexDragStart = m_moveAwaitingPointer ? QPointF{} : mapToScene(pointer);
    // A stable anchor keeps the whole selection together when snapping.
    if (m_draggingVertices) {
        std::sort(m_draggedVertices.begin(), m_draggedVertices.end(), [](const auto &a, const auto &b) {
            return a.first < b.first;
        });
        m_vertexDragAnchor = m_draggedVertices.front().second;
    } else {
        std::sort(m_draggedSprites.begin(), m_draggedSprites.end(), [](const auto &a, const auto &b) {
            return a.first < b.first;
        });
        m_vertexDragAnchor = m_draggedSprites.empty() ? m_draggedPlayerStart : m_draggedSprites.front().second;
    }
    if (m_moveAwaitingPointer) {
        QPointF minimum, maximum;
        bool hasPosition = false;
        const auto include = [&](QPointF position) {
            if (!hasPosition) {
                minimum = maximum = position;
                hasPosition = true;
            } else {
                minimum.setX(std::min(minimum.x(), position.x()));
                minimum.setY(std::min(minimum.y(), position.y()));
                maximum.setX(std::max(maximum.x(), position.x()));
                maximum.setY(std::max(maximum.y(), position.y()));
            }
        };
        for (const auto &[id, position] : m_draggedVertices) {
            Q_UNUSED(id);
            include(position);
        }
        for (const auto &[id, position] : m_draggedSprites) {
            Q_UNUSED(id);
            include(position);
        }
        if (m_draggingPlayerStart) {
            include(m_draggedPlayerStart);
        }
        if (hasPosition) {
            const QPointF center = (minimum + maximum) / 2.0;
            QPoint viewportPosition = mapFromScene(center);
            if (!viewport()->rect().contains(viewportPosition)) {
                centerOn(center);
                viewportPosition = mapFromScene(center);
            }
            QCursor::setPos(viewport()->mapToGlobal(viewportPosition));
            m_axisPointer = viewportPosition;
            m_vertexDragStart = center;
            m_moveAwaitingPointer = false;
        }
    }
    setCursor(Qt::SizeAllCursor);
    reportStatus(
        "Move: X / Y constrains an axis; left-click or Enter confirms; Escape cancels; Alt disables snapping.");
}

void MapEditor::finishKeyboardMove(bool cancel)
{
    if (!m_keyboardMove) {
        return;
    }
    m_keyboardMove = m_moveAwaitingPointer = false;
    if (cancel && m_beforeEdit) {
        const auto before = *m_beforeEdit;
        restore(before);
    }
    finishPendingEdit();
    m_draggedVertices.clear();
    m_draggedWalls.clear();
    m_draggedSectors.clear();
    m_draggedSprites.clear();
    m_spriteDragMoved = false;
    setCursor(Qt::CrossCursor);
    if (cancel) {
        reportStatus("Move cancelled.");
    }
}

void MapEditor::placeStartingPoints(StartType type)
{
    setMode(Mode::Sprites);
    if (m_mode != Mode::Sprites || m_floatingPaste) {
        return;
    }
    setFocus(Qt::OtherFocusReason);
    setCursor(Qt::CrossCursor);
    m_startType = type;
    if (startPlacementChanged) {
        startPlacementChanged(type);
    }
    reportStatus("Click to place, drag to aim, Escape to finish.");
}

void MapEditor::cancelStartPlacement()
{
    if (m_startType) {
        m_startType.reset();
        m_startPress.reset();
        viewport()->update();
        if (startPlacementChanged) {
            startPlacementChanged(std::nullopt);
        }
        reportStatus("Starting point placement finished.");
    }
}

qreal MapEditor::placementAngle(const QPoint &pointer) const
{
    if ((pointer - *m_startPress).manhattanLength() < QApplication::startDragDistance()) {
        return 0;
    }
    // Snapping moves the origin, but should not skew the drag direction.
    const auto delta = mapToScene(pointer) - mapToScene(*m_startPress);
    return std::fmod(std::atan2(delta.y(), delta.x()) * 180 / std::acos(-1.0) + 360, 360);
}

void MapEditor::showPlacementMenu(const QPoint &pointer, bool disableSnapping)
{
    QMenu menu(this);
    auto *sprite = menu.addAction("Add sprite…");
    auto *match = menu.addAction("Add DukeMatch starting point");
    auto *coop = menu.addAction("Add cooperative starting point");
    menu.addSeparator();
    auto *player = menu.addAction("Move player start here");
    const auto *choice = menu.exec(viewport()->mapToGlobal(pointer));
    if (choice == sprite) {
        createSpriteAt(pointer, disableSnapping, Placement::PickTexture);
    } else if (choice == match || choice == coop) {
        createSpriteAt(pointer, disableSnapping, Placement::Multiplayer,
                       choice == match ? StartType::DukeMatch : StartType::Cooperative);
    } else if (choice == player) {
        createSpriteAt(pointer, disableSnapping, Placement::Player);
    }
}

void MapEditor::addSprite()
{
    if (m_mode != Mode::Sprites) {
        reportStatus("Switch to Sprites mode (T) to add a sprite.");
        return;
    }
    finishPendingEdit();
    setFocus(Qt::OtherFocusReason);
    const QPoint pointer = viewport()->mapFromGlobal(QCursor::pos());
    if (viewport()->rect().contains(pointer)) {
        createSpriteAt(pointer, QApplication::keyboardModifiers().testFlag(Qt::AltModifier), Placement::PickTexture);
    } else {
        m_addingSprite = true;
        setCursor(Qt::CrossCursor);
        reportStatus("Add sprite: click a position in the map; Escape to cancel.");
    }
}

void MapEditor::createSpriteAt(const QPoint &pointer, bool disableSnapping, Placement placement,
                               StartType type, qreal angle)
{
    const QPointF scenePosition = mapToScene(pointer);
    if (!m_scene->sceneRect().contains(scenePosition)) {
        reportStatus("Outside Build map coordinate range");
        return;
    }
    if (!resolveDrawingScope(scenePosition)) {
        return;
    }
    const QPointF position = snappedPosition(pointer, disableSnapping);
    const auto sectorId = sectorAtPosition(m_document, position, editingScope());
    if (!sectorId && !m_document.sectorsAt(position).empty()) {
        reportStatus("Sprite placement is ambiguous or outside the editing scope. Choose a sector first.");
        return;
    }
    const bool multiplayer = placement == Placement::Multiplayer;
    const bool chooseTexture = placement == Placement::PickTexture;
    if ((multiplayer || placement == Placement::Player) && !sectorId) {
        reportStatus("Choose a position inside a sector for the starting point.");
        return;
    }
    if (placement == Placement::Player) {
        Edit edit(this, "Move player start");
        const auto floor = PlayerClearance::surfaceZ(m_document, *sectorId, position);
        const auto ceiling = PlayerClearance::surfaceZ(m_document, *sectorId, position, false);
        m_document.setPlayerStartPosition(position);
        m_document.setPlayerStartSector(*sectorId);
        m_document.setPlayerStartZ(floor - std::min(6144.0, (floor - ceiling) * 0.5));
        rebuildScene();
        return;
    }
    const QString label = multiplayer ? "Add multiplayer starting point" : "Create sprite";
    Edit edit(this, label);
    // Right-click creation may be nested inside a pending move gesture.
    m_editLabel = label;
    const auto id = m_document.addSprite(position);
    auto sprite = m_document.sprites()[id];
    if (multiplayer) {
        sprite.texture = 1405;
        sprite.lotag = static_cast<int>(type);
        sprite.angle = angle;
    }
    if (sectorId) {
        sprite.sectorId = sectorId;
        sprite.z = PlayerClearance::surfaceZ(m_document, *sectorId, position);
    }
    m_document.setSprite(id, sprite);
    const auto showSprite = [this, id, chooseTexture, multiplayer] {
        rebuildScene();
        if (chooseTexture || multiplayer) {
            for (auto *item : m_scene->items()) {
                if (dynamic_cast<SpriteItem *>(item) && item->data(spriteIdRole).toULongLong() == id) {
                    item->setSelected(true);
                }
            }
        }
    };
    showSprite();
    if (chooseTexture && m_textureSelector) {
        // Paint the empty sprite before the modal picker covers the viewport.
        // Keep creation pending so cancellation leaves no sprite or undo entry.
        viewport()->repaint();
        const auto texture = m_textureSelector(std::nullopt);
        if (!texture) {
            const auto before = *m_beforeEdit;
            restore(before);
            reportStatus("Sprite creation cancelled.");
            return;
        }
        m_document.setSpriteTexture(id, texture->tile);
        m_spriteTextures.insert(texture->tile * 256, texture->image);
        showSprite();
    }
    reportStatus(multiplayer ? "Starting point placed. Click to place another, drag to aim, Escape to finish."
                             : "Sprite created");
}

void MapEditor::mousePressEvent(QMouseEvent *event)
{
    if (referenceMousePress(event)) {
        return;
    }
    m_axisPointer = event->position().toPoint();
    if (m_extrusion) {
        if (event->button() == Qt::LeftButton) {
            if (m_stairLocked) {
                const auto &steps = m_stairs->treads;
                const auto near = [&](QPointF p) { return QLineF(mapFromScene(p), m_axisPointer).length() <= 10; };
                if (near(steps.back().back.p2())) {
                    m_stairHandle = StairHandle::Width;
                } else if (near(steps.back().back.center())) {
                    m_stairHandle = StairHandle::Skew;
                } else if (near(steps[steps.size()/2].front.center())) {
                    m_stairHandle = StairHandle::Bend;
                }
                if (m_stairHandle != StairHandle::None) {
                    event->accept();
                    return;
                }
            }
            updateExtrusion(event->modifiers().testFlag(Qt::AltModifier));
            commitExtrusion();
            m_consumeLeftRelease = true;
        } else if (event->button() == Qt::RightButton) {
            cancelExtrusion();
        }
        event->accept();
        return;
    }
    // Custom right-drag handlers return before QGraphicsView can take focus.
    // Keep axis keys in the editor even after editing a property control.
    if (event->button() == Qt::RightButton) {
        setFocus(Qt::MouseFocusReason);
    }
    if (m_transformGesture && event->button() == Qt::LeftButton && !m_spaceHeld) {
        auto &gesture = *m_transformGesture;
        if (gesture.pickingPivot) {
            const auto pivot =
                snappedPosition(event->position().toPoint(), event->modifiers().testFlag(Qt::AltModifier));
            gesture.pivot = pivot;
            {
                const QSignalBlocker x(gesture.pivotX), y(gesture.pivotY);
                gesture.pivotX->setValue(pivot.x());
                gesture.pivotY->setValue(pivot.y());
            }
            gesture.pickingPivot = false;
            clearAxisConstraint();
            gesture.pointerAngle.reset();
            updateTransformPreview();
        } else {
            finishTransform(false);
        }
        m_consumeLeftRelease = true;
        event->accept();
        return;
    }
    if (m_transformGesture && event->button() != Qt::MiddleButton
        && !(m_spaceHeld && event->button() == Qt::LeftButton)) {
        event->accept();
        return;
    }

    if (m_floatingPaste && event->button() != Qt::MiddleButton && !m_spaceHeld) {
        if (m_floatingPaste->following && event->button() == Qt::LeftButton) {
            mouseMoveEvent(event);
            m_floatingPaste->following = false;
            clearAxisConstraint();
            setCursor(Qt::CrossCursor);
            m_consumeLeftRelease = true;
            event->accept();
            return;
        }
        const auto position = mapToScene(event->position().toPoint());
        const bool inside =
            m_floatingPasteItem && m_floatingPasteItem->contains(m_floatingPasteItem->mapFromScene(position));
        if (inside) {
            if (event->button() == Qt::LeftButton && event->modifiers().testFlag(Qt::ShiftModifier)) {
                settleFloatingPaste();
                m_consumeLeftRelease = true;
                event->accept();
                return;
            }
            if (event->button() == Qt::RightButton) {
                clearAxisConstraint();
                m_floatingPaste->dragging = true;
                m_floatingPaste->dragStart = position;
                m_floatingPaste->dragOffset = m_floatingPaste->offset;
                setCursor(Qt::SizeAllCursor);
            }
            event->accept();
            return;
        }
        if (!settleFloatingPaste()) {
            event->accept();
            return;
        }
    }
    if (m_keyboardMove) {
        if (event->button() == Qt::LeftButton) {
            mouseMoveEvent(event);
            finishKeyboardMove(false);
            m_consumeLeftRelease = true;
        }
        event->accept();
        return;
    }
    if (m_addingSprite) {
        if (event->button() == Qt::LeftButton) {
            m_addingSprite = false;
            m_consumeLeftRelease = true;
            createSpriteAt(event->position().toPoint(), event->modifiers().testFlag(Qt::AltModifier), Placement::PickTexture);
        }
        event->accept();
        return;
    }
    m_resolvedPick = nullptr;
    // Handle navigation before picking or drawing so Space-drag cannot edit the map.
    if (event->button() == Qt::MiddleButton || (event->button() == Qt::LeftButton && m_spaceHeld)) {
        clearSplitPreview();
        m_panning = true;
        m_panButton = event->button();
        m_lastPanPosition = event->position().toPoint();
        setFocus(Qt::MouseFocusReason);
        setCursor(Qt::ClosedHandCursor);
        event->accept();
        return;
    }
    if (m_panning) {
        event->accept();
        return;
    }
    if (m_mode == Mode::Sprites && event->button() == Qt::RightButton
        && event->modifiers().testFlag(Qt::ShiftModifier)) {
        cancelStartPlacement();
        showPlacementMenu(event->position().toPoint(), event->modifiers().testFlag(Qt::AltModifier));
        event->accept();
        return;
    }
    if (m_startType) {
        if (event->button() == Qt::LeftButton) {
            m_startPress = event->position().toPoint();
            m_startUnsnapped = event->modifiers().testFlag(Qt::AltModifier);
            viewport()->update();
        } else if (event->button() == Qt::RightButton) {
            cancelStartPlacement();
        }
        event->accept();
        return;
    }
    if (event->button() == Qt::LeftButton || event->button() == Qt::RightButton) {
        if (m_mode == Mode::Draw && event->button() == Qt::LeftButton && m_drawingPoints.empty()) {
            if (!resolveDrawingScope(mapToScene(event->position().toPoint()))) {
                event->accept();
                return;
            }
        } else if (m_mode != Mode::Draw && !resolveAmbiguousPick(event->position().toPoint())) {
            event->accept();
            return;
        }
        if (m_mode == Mode::Sprites && event->button() == Qt::RightButton) {
            const auto hits = pickItems(event->position().toPoint());
            const bool existing = std::any_of(hits.begin(), hits.end(), [](auto *item) {
                return dynamic_cast<SpriteItem *>(item) || dynamic_cast<PlayerStartItem *>(item);
            });
            if (!existing && !resolveDrawingScope(mapToScene(event->position().toPoint()))) {
                event->accept();
                return;
            }
        }
    }
    if (event->button() == Qt::RightButton) {
        finishPendingEdit();
        beginEdit(m_mode == Mode::Draw ? "Draw geometry" : "Move selection");
        m_mouseEdit = true;
    }

    if (event->button() != Qt::LeftButton) {
        clearSplitPreview();
    }

    if (event->button() == Qt::RightButton && m_mode == Mode::Sprites) {
        SpriteItem *sprite = nullptr;
        PlayerStartItem *playerStart = nullptr;
        for (QGraphicsItem *item : pickItems(event->position().toPoint())) {
            if ((sprite = dynamic_cast<SpriteItem *>(item))) {
                break;
            }
            if ((playerStart = dynamic_cast<PlayerStartItem *>(item))) {
                break;
            }
        }
        if (!sprite && !playerStart) {
            createSpriteAt(event->position().toPoint(), event->modifiers().testFlag(Qt::AltModifier), Placement::Sprite);
            event->accept();
            return;
        }

        QGraphicsItem *clickedItem =
            sprite ? static_cast<QGraphicsItem *>(sprite) : static_cast<QGraphicsItem *>(playerStart);
        if (!clickedItem->isSelected()) {
            m_scene->clearSelection();
            clickedItem->setSelected(true);
        }
        m_draggingSprites = true;
        m_spriteDragMoved = false;
        m_spriteRightPressPosition = event->position().toPoint();
        m_vertexDragStart = mapToScene(m_spriteRightPressPosition);
        m_vertexDragAnchor = sprite ? m_document.sprites()[sprite->data(spriteIdRole).toULongLong()].position
                                    : m_document.playerStart().position;
        m_clickedPlayerStart = playerStart != nullptr;
        if (sprite) {
            m_clickedSprite = static_cast<MapDocument::SpriteId>(sprite->data(spriteIdRole).toULongLong());
        }
        m_draggedSprites.clear();
        m_draggingPlayerStart = false;
        for (QGraphicsItem *selectedItem : m_scene->selectedItems()) {
            if (auto *selectedSprite = dynamic_cast<SpriteItem *>(selectedItem)) {
                const auto spriteId =
                    static_cast<MapDocument::SpriteId>(selectedSprite->data(spriteIdRole).toULongLong());
                m_draggedSprites.emplace_back(spriteId, m_document.sprites()[spriteId].position);
            } else if (dynamic_cast<PlayerStartItem *>(selectedItem)) {
                m_draggingPlayerStart = true;
                m_draggedPlayerStart = m_document.playerStart().position;
            }
        }
        event->accept();
        return;
    }

    if (event->button() == Qt::RightButton && m_mode == Mode::Vertices) {
        VertexItem *vertex = nullptr;
        for (QGraphicsItem *item : pickItems(event->position().toPoint())) {
            if ((vertex = dynamic_cast<VertexItem *>(item))) {
                break;
            }
        }
        if (vertex) {
            // Keep the group when dragging a selected vertex, otherwise move only the hit vertex.
            if (!vertex->isSelected()) {
                m_scene->clearSelection();
                vertex->setSelected(true);
            }
            m_vertexDragDocument = m_document;
            m_draggingVertices = true;
            m_vertexDragStart = mapToScene(event->position().toPoint());
            m_vertexDragAnchor = vertex->pos();
            m_draggedVertices.clear();
            for (QGraphicsItem *selectedItem : m_scene->selectedItems()) {
                if (auto *selectedVertex = dynamic_cast<VertexItem *>(selectedItem)) {
                    const auto vertexId =
                        static_cast<MapDocument::VertexId>(selectedVertex->data(vertexIdRole).toULongLong());
                    m_draggedVertices.emplace_back(vertexId, selectedVertex->pos());
                }
            }
            setCursor(Qt::ClosedHandCursor);
            event->accept();
            return;
        }
    }
    if (event->button() == Qt::RightButton && m_mode == Mode::Lines) {
        WallItem *wall = nullptr;
        for (QGraphicsItem *item : pickItems(event->position().toPoint())) {
            if ((wall = dynamic_cast<WallItem *>(item))) {
                break;
            }
        }
        if (wall && wall->isSelected()) {
            m_vertexDragDocument = m_document;
            m_draggingVertices = true;
            m_vertexDragStart = mapToScene(event->position().toPoint());
            m_draggedVertices.clear();
            m_draggedWalls.clear();

            std::vector<MapDocument::VertexId> vertexIds;
            for (QGraphicsItem *selectedItem : m_scene->selectedItems()) {
                if (auto *selectedWall = dynamic_cast<WallItem *>(selectedItem)) {
                    const auto wallId = static_cast<MapDocument::WallId>(selectedWall->data(wallIdRole).toULongLong());
                    m_draggedWalls.push_back(wallId);
                    const MapDocument::Wall &selectedDocumentWall = m_document.walls()[wallId];
                    for (MapDocument::VertexId vertexId : {selectedDocumentWall.start, selectedDocumentWall.end}) {
                        if (std::find(vertexIds.begin(), vertexIds.end(), vertexId) == vertexIds.end()) {
                            vertexIds.push_back(vertexId);
                            m_draggedVertices.emplace_back(vertexId, m_document.vertices()[vertexId].position);
                        }
                    }
                }
            }
            m_vertexDragAnchor = m_draggedVertices.front().second;
            setCursor(Qt::ClosedHandCursor);
            event->accept();
            return;
        }
    }
    if (event->button() == Qt::RightButton && m_mode == Mode::Sectors) {
        SectorItem *sector = nullptr;
        for (QGraphicsItem *item : pickItems(event->position().toPoint())) {
            if ((sector = dynamic_cast<SectorItem *>(item))) {
                break;
            }
        }
        if (sector && sector->isSelected()) {
            m_vertexDragDocument = m_document;
            m_draggingVertices = true;
            m_vertexDragStart = mapToScene(event->position().toPoint());
            m_draggedVertices.clear();
            m_draggedSectors.clear();

            std::vector<MapDocument::VertexId> vertexIds;
            for (QGraphicsItem *selectedItem : m_scene->selectedItems()) {
                if (auto *selectedSector = dynamic_cast<SectorItem *>(selectedItem)) {
                    const std::size_t sectorId =
                        static_cast<std::size_t>(selectedSector->data(sectorIdRole).toULongLong());
                    m_draggedSectors.push_back(sectorId);
                    for (MapDocument::VertexId vertexId : m_document.sectors()[sectorId].vertices) {
                        if (std::find(vertexIds.begin(), vertexIds.end(), vertexId) == vertexIds.end()) {
                            vertexIds.push_back(vertexId);
                            m_draggedVertices.emplace_back(vertexId, m_document.vertices()[vertexId].position);
                        }
                    }
                }
            }
            m_vertexDragAnchor = m_draggedVertices.front().second;
            setCursor(Qt::ClosedHandCursor);
            event->accept();
            return;
        }
    }

    if (event->button() == Qt::LeftButton) {
        if (m_mode == Mode::Sprites) {
            SpriteItem *sprite = nullptr;
            PlayerStartItem *playerStart = nullptr;
            for (QGraphicsItem *item : pickItems(event->position().toPoint())) {
                if ((sprite = dynamic_cast<SpriteItem *>(item))) {
                    break;
                }
                if ((playerStart = dynamic_cast<PlayerStartItem *>(item))) {
                    break;
                }
            }
            const bool extendSelection = event->modifiers().testFlag(Qt::ShiftModifier);
            QGraphicsItem *clickedItem =
                sprite ? static_cast<QGraphicsItem *>(sprite) : static_cast<QGraphicsItem *>(playerStart);
            if (clickedItem) {
                if (!extendSelection) {
                    m_scene->clearSelection();
                }
                clickedItem->setSelected(extendSelection ? !clickedItem->isSelected() : true);
                event->accept();
                return;
            }
            QGraphicsView::mousePressEvent(event);
            return;
        }

        if (m_mode == Mode::Vertices) {
            VertexItem *vertex = nullptr;
            for (QGraphicsItem *item : pickItems(event->position().toPoint())) {
                if ((vertex = dynamic_cast<VertexItem *>(item))) {
                    break;
                }
            }
            const bool extendSelection = event->modifiers().testFlag(Qt::ShiftModifier);

            if (vertex) {
                if (!extendSelection) {
                    m_scene->clearSelection();
                }
                vertex->setSelected(extendSelection ? !vertex->isSelected() : true);
                event->accept();
                return;
            }

            QGraphicsView::mousePressEvent(event);
            return;
        }

        if (m_mode == Mode::Lines) {
            WallItem *wall = nullptr;
            for (QGraphicsItem *item : pickItems(event->position().toPoint())) {
                if ((wall = dynamic_cast<WallItem *>(item))) {
                    break;
                }
            }
            const bool extendSelection = event->modifiers().testFlag(Qt::ShiftModifier);

            if (wall) {
                if (!extendSelection) {
                    m_scene->clearSelection();
                }
                wall->setSelected(extendSelection ? !wall->isSelected() : true);
                event->accept();
                return;
            }

            QGraphicsView::mousePressEvent(event);
            return;
        }

        if (m_mode == Mode::Sectors) {
            SectorItem *sector = nullptr;
            for (QGraphicsItem *item : pickItems(event->position().toPoint())) {
                if ((sector = dynamic_cast<SectorItem *>(item))) {
                    break;
                }
            }
            const bool extendSelection = event->modifiers().testFlag(Qt::ShiftModifier);

            if (sector) {
                if (!extendSelection) {
                    m_scene->clearSelection();
                }
                sector->setSelected(extendSelection ? !sector->isSelected() : true);
                event->accept();
                return;
            }

            QGraphicsView::mousePressEvent(event);
            return;
        }

        if (m_mode != Mode::Draw) {
            QGraphicsView::mousePressEvent(event);
            return;
        }
        if (m_drawingPoints.empty()) {
            QGraphicsItem *item = itemAt(event->position().toPoint());
            if (item && item->flags().testFlag(QGraphicsItem::ItemIsSelectable)) {
                QGraphicsView::mousePressEvent(event);
                return;
            }
        }
        const bool disableSnapping = event->modifiers().testFlag(Qt::AltModifier);
        if (!m_scene->sceneRect().contains(mapToScene(event->position().toPoint()))) {
            reportStatus("Outside Build map coordinate range");
            event->accept();
            return;
        }
        updateSplitPreview(event->position().toPoint(), disableSnapping);
        const auto point = snappedPosition(event->position().toPoint(), disableSnapping);
        if (m_drawTool == DrawTool::Freeform) {
            addDrawingPoint(point);
            clearAxisConstraint();
        } else {
            m_shapeSquare = event->modifiers().testFlag(Qt::ShiftModifier);
            if (m_drawingPoints.empty()) {
                m_drawingPoints.push_back(point);
                updatePreview(point);
            } else {
                updatePreview(point);
                finishDrawing(true, false);
            }
        }
        event->accept();
        return;
    }

    if (event->button() == Qt::RightButton && !m_drawingPoints.empty()) {
        finishDrawing(m_drawTool != DrawTool::Freeform, m_drawTool == DrawTool::Freeform);
        event->accept();
        return;
    }

    QGraphicsView::mousePressEvent(event);
}

void MapEditor::clearSplitPreview()
{
    m_splitWall.reset();
    if (m_splitPreviewItem) {
        m_splitPreviewItem->hide();
    }
}

void MapEditor::updateSplitPreview(const QPoint &position, bool disableSnapping)
{
    clearSplitPreview();
    if (m_axisConstraint != AxisConstraint::None) {
        return;
    }
    if (m_mode == Mode::Draw && m_geometryMode == GeometryMode::Independent) {
        return;
    }
    if (m_mode != Mode::Vertices && m_mode != Mode::Draw) {
        return;
    }
    const QPointF cursor = mapToScene(position);
    const qreal tolerance = snapRadiusPixels / std::abs(transform().m11());
    // Existing vertices take precedence over creating another nearby vertex.
    for (std::size_t id = 0; id < m_document.vertices().size(); ++id) {
        if (!vertexEditable(id)) {
            continue;
        }
        const auto &vertex = m_document.vertices()[id];
        if (QLineF(cursor, vertex.position).length() <= tolerance) {
            return;
        }
    }
    qreal nearest = tolerance;
    for (MapDocument::WallId id = 0; id < m_document.walls().size(); ++id) {
        if (!wallEditable(id)) {
            continue;
        }
        const auto &wall = m_document.walls()[id];
        const QPointF start = m_document.vertices()[wall.start].position;
        const QPointF delta = m_document.vertices()[wall.end].position - start;
        const qreal squaredLength = QPointF::dotProduct(delta, delta);
        if (squaredLength == 0.0) {
            continue;
        }
        qreal t = QPointF::dotProduct(cursor - start, delta) / squaredLength;
        const qreal distance = QLineF(cursor, start + std::clamp(t, 0.0, 1.0) * delta).length();
        if (distance > nearest) {
            continue;
        }
        if (!disableSnapping) {
            // Snap along the dominant axis to a grid crossing, keeping diagonal
            // and off-grid walls straight rather than bending them onto the grid.
            const QPointF gridStart = m_scene->toGrid(start);
            const QPointF gridDelta = m_scene->toGrid(delta);
            const bool useX = std::abs(gridDelta.x()) >= std::abs(gridDelta.y());
            const qreal origin = useX ? gridStart.x() : gridStart.y();
            const qreal extent = useX ? gridDelta.x() : gridDelta.y();
            const qreal grid = m_scene->gridSize();
            if (std::abs(extent) > 0.001) {
                t = (std::round((origin + t * extent) / grid) * grid - origin) / extent;
            }
        }
        if (t <= 0.0 || t >= 1.0) {
            continue;
        }
        const QPointF candidate = start + t * delta;
        if (QLineF(candidate, start).length() < 0.001 || QLineF(candidate, start + delta).length() < 0.001) {
            continue;
        }
        nearest = distance;
        m_splitWall = id;
        m_splitPosition = candidate;
    }
    if (!m_splitWall) {
        return;
    }
    if (!m_splitPreviewItem) {
        m_splitPreviewItem =
            m_scene->addEllipse(-4.5, -4.5, 9.0, 9.0, cosmeticPen(hoverColor, 1.5), QColor(80, 210, 255, 90));
        m_splitPreviewItem->setFlag(QGraphicsItem::ItemIgnoresTransformations);
        m_splitPreviewItem->setAcceptedMouseButtons(Qt::NoButton);
        m_splitPreviewItem->setZValue(25.0);
    }
    m_splitPreviewItem->setPos(m_splitPosition);
    m_splitPreviewItem->show();
}

void MapEditor::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (referenceMousePress(event)) {
        return;
    }
    if (m_transformGesture) {
        event->accept();
        return;
    }
    if (m_extrusion || m_floatingPaste || m_keyboardMove || m_addingSprite || m_startType) {
        mousePressEvent(event);
        return;
    }
    if (m_panning || (event->button() == Qt::LeftButton && m_spaceHeld)) {
        mousePressEvent(event);
        return;
    }
    if (m_mode == Mode::Vertices && event->button() == Qt::LeftButton) {
        updateSplitPreview(event->position().toPoint(), event->modifiers().testFlag(Qt::AltModifier));
        if (m_splitWall && !resolveDrawingScope(m_splitPosition)) {
            event->accept();
            return;
        }
    }
    Edit edit(this, "Split line");
    if (m_mode == Mode::Vertices && event->button() == Qt::LeftButton) {
        updateSplitPreview(event->position().toPoint(), event->modifiers().testFlag(Qt::AltModifier));
        if (m_splitWall) {
            const auto vertexId = m_document.splitWall(*m_splitWall, m_splitPosition);
            if (vertexId) {
                rememberScopeTopology();
                rebuildScene();
                for (auto *item : m_scene->items()) {
                    if (dynamic_cast<VertexItem *>(item) && item->data(vertexIdRole).toULongLong() == *vertexId) {
                        item->setSelected(true);
                        break;
                    }
                }
                reportStatus(m_document.hasTror()
                                 ? "Vertex created | Linked TROR walls split together (including hidden layers)"
                                 : "Vertex created | Line split");
            } else {
                reportStatus("Cannot split this wall without invalidating connected geometry.");
            }
            event->accept();
            return;
        }
    }
    QGraphicsView::mouseDoubleClickEvent(event);
}

void MapEditor::leaveEvent(QEvent *event)
{
    clearSplitPreview();
    QGraphicsView::leaveEvent(event);
}

void MapEditor::mouseMoveEvent(QMouseEvent *event)
{
    if (viewport()->rect().contains(event->position().toPoint())) {
        m_lastCursorPosition = mapToScene(event->position().toPoint());
    }
    if (referenceMouseMove(event)) {
        return;
    }
    m_axisPointer = event->position().toPoint();
    if (m_startPress) {
        viewport()->update();
        event->accept();
        return;
    }
    if (m_extrusion) {
        updateExtrusion(event->modifiers().testFlag(Qt::AltModifier));
        event->accept();
        return;
    }
    if (m_transformGesture && !m_panning) {
        auto &gesture = *m_transformGesture;
        if (gesture.pickingPivot) {
            const auto pivot =
                snappedPosition(event->position().toPoint(), event->modifiers().testFlag(Qt::AltModifier));
            gesture.pivot = pivot;
            const QSignalBlocker x(gesture.pivotX), y(gesture.pivotY);
            gesture.pivotX->setValue(pivot.x());
            gesture.pivotY->setValue(pivot.y());
            updateTransformPreview();
        } else if (!gesture.mirror) {
            const auto delta = mapToScene(event->position().toPoint()) - gesture.pivot;
            if (QLineF({}, delta).length() > 1) {
                const auto angle = std::atan2(delta.y(), delta.x()) * 180 / std::acos(-1.0);
                if (!gesture.pointerAngle) {
                    gesture.pointerAngle = angle;
                    gesture.pointerBase = gesture.angle;
                }
                auto value = gesture.pointerBase + angle - *gesture.pointerAngle;
                if (!event->modifiers().testFlag(Qt::AltModifier)) {
                    value = std::round(value / 15) * 15;
                }
                const QSignalBlocker blocker(gesture.angleBox);
                gesture.angleBox->setValue(value);
                gesture.angle = gesture.angleBox->value();
                updateTransformPreview();
            }
        }
        event->accept();
        return;
    }

    if (m_floatingPaste && !m_panning && (m_floatingPaste->dragging || m_floatingPaste->following)) {
        auto offset =
            m_floatingPaste->dragOffset + mapToScene(event->position().toPoint()) - m_floatingPaste->dragStart;
        offset = constrainPoint(m_floatingPaste->anchor + offset, m_floatingPaste->anchor + m_floatingPaste->dragOffset,
                                !event->modifiers().testFlag(Qt::AltModifier))
                 - m_floatingPaste->anchor;
        m_floatingPaste->offset = offset;
        updateFloatingPaste();
        event->accept();
        return;
    }
    if (m_keyboardMove && m_moveAwaitingPointer) {
        m_vertexDragStart = mapToScene(event->position().toPoint());
        m_moveAwaitingPointer = false;
    }
    if (event->buttons() == Qt::NoButton && !m_keyboardMove && !m_addingSprite) {
        updateSplitPreview(event->position().toPoint(), event->modifiers().testFlag(Qt::AltModifier));
    } else {
        clearSplitPreview();
    }
    if (m_draggingSprites) {
        const QPoint viewportDelta = event->position().toPoint() - m_spriteRightPressPosition;
        if (!m_spriteDragMoved && viewportDelta.manhattanLength() < QApplication::startDragDistance()) {
            event->accept();
            return;
        }
        m_spriteDragMoved = true;
        setCursor(Qt::ClosedHandCursor);
        QPointF delta = mapToScene(event->position().toPoint()) - m_vertexDragStart;
        delta = constrainPoint(m_vertexDragAnchor + delta, m_vertexDragAnchor,
                               (m_keyboardMove || m_axisConstraint != AxisConstraint::None)
                                   && !event->modifiers().testFlag(Qt::AltModifier))
                - m_vertexDragAnchor;
        qreal minimumX = std::numeric_limits<qreal>::max();
        qreal maximumX = std::numeric_limits<qreal>::lowest();
        qreal minimumY = std::numeric_limits<qreal>::max();
        qreal maximumY = std::numeric_limits<qreal>::lowest();
        for (const auto &[spriteId, originalPosition] : m_draggedSprites) {
            Q_UNUSED(spriteId);
            minimumX = std::min(minimumX, originalPosition.x());
            maximumX = std::max(maximumX, originalPosition.x());
            minimumY = std::min(minimumY, originalPosition.y());
            maximumY = std::max(maximumY, originalPosition.y());
        }
        if (m_draggingPlayerStart) {
            minimumX = std::min(minimumX, m_draggedPlayerStart.x());
            maximumX = std::max(maximumX, m_draggedPlayerStart.x());
            minimumY = std::min(minimumY, m_draggedPlayerStart.y());
            maximumY = std::max(maximumY, m_draggedPlayerStart.y());
        }
        const QRectF bounds = m_scene->sceneRect();
        delta.setX(std::clamp(delta.x(), bounds.left() - minimumX, bounds.right() - maximumX));
        delta.setY(std::clamp(delta.y(), bounds.top() - minimumY, bounds.bottom() - maximumY));

        std::vector<std::pair<MapDocument::SpriteId, QPointF>> positions;
        positions.reserve(m_draggedSprites.size());
        for (const auto &[spriteId, originalPosition] : m_draggedSprites) {
            positions.emplace_back(spriteId, originalPosition + delta);
        }
        m_document.setSpritePositions(positions);
        if (m_draggingPlayerStart) {
            m_document.setPlayerStartPosition(m_draggedPlayerStart + delta);
        }
        rebuildScene();
        for (QGraphicsItem *item : m_scene->items()) {
            if (auto *playerStart = dynamic_cast<PlayerStartItem *>(item)) {
                playerStart->setSelected(m_draggingPlayerStart);
                continue;
            }
            auto *sprite = dynamic_cast<SpriteItem *>(item);
            if (!sprite) {
                continue;
            }
            const auto spriteId = static_cast<MapDocument::SpriteId>(sprite->data(spriteIdRole).toULongLong());
            const bool wasDragged =
                std::any_of(m_draggedSprites.begin(), m_draggedSprites.end(), [spriteId](const auto &entry) {
                    return entry.first == spriteId;
                });
            sprite->setSelected(wasDragged);
        }
        event->accept();
        return;
    }

    if (m_draggingVertices) {
        QPointF delta = mapToScene(event->position().toPoint()) - m_vertexDragStart;
        delta = constrainPoint(m_vertexDragAnchor + delta, m_vertexDragAnchor,
                               (m_mode == Mode::Vertices || m_keyboardMove || m_axisConstraint != AxisConstraint::None)
                                   && !event->modifiers().testFlag(Qt::AltModifier))
                - m_vertexDragAnchor;
        qreal minimumX = std::numeric_limits<qreal>::max();
        qreal maximumX = std::numeric_limits<qreal>::lowest();
        qreal minimumY = std::numeric_limits<qreal>::max();
        qreal maximumY = std::numeric_limits<qreal>::lowest();
        for (const auto &[vertexId, originalPosition] : m_draggedVertices) {
            Q_UNUSED(vertexId);
            minimumX = std::min(minimumX, originalPosition.x());
            maximumX = std::max(maximumX, originalPosition.x());
            minimumY = std::min(minimumY, originalPosition.y());
            maximumY = std::max(maximumY, originalPosition.y());
        }
        const QRectF bounds = m_scene->sceneRect();
        delta.setX(std::clamp(delta.x(), bounds.left() - minimumX, bounds.right() - maximumX));
        delta.setY(std::clamp(delta.y(), bounds.top() - minimumY, bounds.bottom() - maximumY));
        std::vector<std::pair<MapDocument::VertexId, QPointF>> positions;
        positions.reserve(m_draggedVertices.size());
        for (const auto &[vertexId, originalPosition] : m_draggedVertices) {
            positions.emplace_back(vertexId, originalPosition + delta);
        }
        m_document.setVertexPositions(positions, &m_vertexDragDocument);
        rebuildScene();

        for (QGraphicsItem *item : m_scene->items()) {
            if (m_mode == Mode::Vertices) {
                auto *vertex = dynamic_cast<VertexItem *>(item);
                if (!vertex) {
                    continue;
                }
                const auto vertexId = static_cast<MapDocument::VertexId>(vertex->data(vertexIdRole).toULongLong());
                const bool wasDragged =
                    std::any_of(m_draggedVertices.begin(), m_draggedVertices.end(), [vertexId](const auto &entry) {
                        return entry.first == vertexId;
                    });
                vertex->setSelected(wasDragged);
            } else if (m_mode == Mode::Lines) {
                auto *wall = dynamic_cast<WallItem *>(item);
                if (!wall) {
                    continue;
                }
                const auto wallId = static_cast<MapDocument::WallId>(wall->data(wallIdRole).toULongLong());
                wall->setSelected(std::find(m_draggedWalls.begin(), m_draggedWalls.end(), wallId)
                                  != m_draggedWalls.end());
            } else if (m_mode == Mode::Sectors) {
                auto *sector = dynamic_cast<SectorItem *>(item);
                if (!sector) {
                    continue;
                }
                const std::size_t sectorId = static_cast<std::size_t>(sector->data(sectorIdRole).toULongLong());
                sector->setSelected(std::find(m_draggedSectors.begin(), m_draggedSectors.end(), sectorId)
                                    != m_draggedSectors.end());
            }
        }
        event->accept();
        return;
    }

    if (m_panning) {
        const QPoint delta = event->position().toPoint() - m_lastPanPosition;
        m_lastPanPosition = event->position().toPoint();
        horizontalScrollBar()->setValue(horizontalScrollBar()->value() - delta.x());
        verticalScrollBar()->setValue(verticalScrollBar()->value() - delta.y());
        event->accept();
        return;
    }

    const bool disableSnapping = event->modifiers().testFlag(Qt::AltModifier);
    QPointF position = snappedPosition(event->position().toPoint(), disableSnapping);
    const QRectF bounds = m_scene->sceneRect();
    position.setX(std::clamp(position.x(), bounds.left(), bounds.right()));
    position.setY(std::clamp(position.y(), bounds.top(), bounds.bottom()));
    m_shapeSquare = event->modifiers().testFlag(Qt::ShiftModifier);
    updatePreview(position);

    if (m_cursorStatusCallback && !m_drawingPoints.empty()) {
        const qreal length = QLineF(m_drawingPoints.back(), position).length();
        const qreal angle = QLineF(m_drawingPoints.back(), position).angle();
        m_cursorStatusCallback(QString("X %1  Y %2 | Length %3 | Angle %4°")
                                   .arg(position.x(), 0, 'f', 0)
                                   .arg(position.y(), 0, 'f', 0)
                                   .arg(length, 0, 'f', 1)
                                   .arg(angle, 0, 'f', 1));
    } else if (m_cursorStatusCallback) {
        m_cursorStatusCallback(QString("X %1  Y %2").arg(position.x(), 0, 'f', 0).arg(position.y(), 0, 'f', 0));
    }

    QGraphicsView::mouseMoveEvent(event);
}

void MapEditor::mouseReleaseEvent(QMouseEvent *event)
{
    if (m_stairHandle != StairHandle::None && event->button() == Qt::LeftButton) {
        m_axisPointer = event->position().toPoint();
        dragStairHandle();
        m_stairHandle = StairHandle::None;
        event->accept();
        return;
    }
    if (m_referenceGesture && event->button() == Qt::LeftButton) {
        referenceMouseMove(event);
        finishReferenceGesture(false);
        event->accept();
        return;
    }
    if (m_floatingPaste && event->button() == Qt::RightButton) {
        m_floatingPaste->dragging = false;
        clearAxisConstraint();
        setCursor(Qt::CrossCursor);
        event->accept();
        return;
    }
    if (m_startPress && event->button() == Qt::LeftButton) {
        const auto angle = placementAngle(event->position().toPoint());
        const auto origin = *m_startPress;
        m_startPress.reset();
        viewport()->update();
        createSpriteAt(origin, m_startUnsnapped, Placement::Multiplayer, *m_startType, angle);
        event->accept();
        return;
    }
    if (m_keyboardMove || m_addingSprite || (m_consumeLeftRelease && event->button() == Qt::LeftButton)) {
        if (event->button() == Qt::LeftButton) {
            m_consumeLeftRelease = false;
        }
        event->accept();
        return;
    }
    const auto finish = [this, event](void *) {
        if (event->button() == Qt::RightButton) {
            finishPendingEdit();
        }
    };
    std::unique_ptr<void, decltype(finish)> transaction(this, finish);

    if (event->button() == Qt::RightButton && m_draggingSprites) {
        const bool chooseTexture = !m_spriteDragMoved && !m_clickedPlayerStart;
        const MapDocument::SpriteId spriteId = m_clickedSprite;
        m_draggingSprites = false;
        m_spriteDragMoved = false;
        m_draggedSprites.clear();
        m_draggingPlayerStart = false;
        m_clickedPlayerStart = false;
        setCursor(Qt::CrossCursor);

        if (chooseTexture) {
            chooseSpriteTexture(spriteId);
        }
        event->accept();
        return;
    }

    if (event->button() == Qt::RightButton && m_draggingVertices) {
        // Preserve right-drag movement. A stationary click opens sector actions.
        if (!m_draggedSectors.empty() && !sectorContextActions.isEmpty()
            && event->position().toPoint() == mapFromScene(m_vertexDragStart)
            && m_vertexDragDocument == m_document) {
            auto *menu = new QMenu(this);
            menu->setAttribute(Qt::WA_DeleteOnClose);
            menu->addActions(sectorContextActions);
            menu->popup(event->globalPosition().toPoint());
        }
        m_draggingVertices = false;
        m_draggedVertices.clear();
        m_draggedWalls.clear();
        m_draggedSectors.clear();
        setCursor(Qt::CrossCursor);
        event->accept();
        return;
    }

    if (event->button() == m_panButton && m_panning) {
        m_panning = false;
        m_panButton = Qt::NoButton;
        setCursor(Qt::CrossCursor);
        event->accept();
        return;
    }
    QGraphicsView::mouseReleaseEvent(event);
}

void MapEditor::wheelEvent(QWheelEvent *event)
{
    clearSplitPreview();
    if (m_stairs && event->angleDelta().y()) {
        adjustStairs(Qt::Key_Plus, event->angleDelta().y() > 0 ? 1 : -1);
        event->accept();
        return;
    }
    const QPointF before = mapToScene(event->position().toPoint());
    const qreal factor = std::pow(1.0015, event->angleDelta().y());
    const qreal currentScale = std::abs(transform().m11());
    const qreal targetScale = std::clamp(currentScale * factor, minimumZoomScale, maximumZoomScale);
    scale(targetScale / currentScale, targetScale / currentScale);
    updateScreenSizedItems();
    const QPointF after = mapToScene(event->position().toPoint());
    translate(after.x() - before.x(), after.y() - before.y());
    if (m_extrusion) {
        m_axisPointer = event->position().toPoint();
        updateExtrusion(event->modifiers().testFlag(Qt::AltModifier));
    }
    if (m_zoomCallback) {
        m_zoomCallback(targetScale / baseZoomScale * 100.0);
    }
    event->accept();
}

void MapEditor::drawBackground(QPainter *painter, const QRectF &rect)
{
    m_scene->paintBackground(painter, rect);
    if (m_editingScope) {
        painter->save();
        painter->setPen(cosmeticPen(QColor(90, 90, 90), 1));
        for (std::size_t w = 0; w < m_document.walls().size(); ++w) {
            if (wallEditable(w)) {
                continue;
            }
            const auto &wall = m_document.walls()[w];
            painter->drawLine(m_document.vertices()[wall.start].position, m_document.vertices()[wall.end].position);
        }
        painter->restore();
    }
}

std::vector<MapDocument::SectorId> MapEditor::gradientChain(bool floor) const
{
    if (!canCreateHeightGradient()) { return {}; }

    using Id = MapDocument::SectorId;
    std::map<Id, std::set<Id>> neighbors;
    for (const auto id : m_sectorSelectionOrder) {
        if (id >= m_document.sectors().size()) { return {}; }
        neighbors.try_emplace(id);
    }

    const auto height = [&](Id id) {
        const auto &sector = m_document.sectors()[id];
        return floor ? sector.floorz : sector.ceilingz;
    };

    // A landing can border every step. Its center may be partway up the
    // staircase, even though its outer edge is the far left of the selection.
    const auto spatialOrder = [&] {
        std::vector<std::tuple<double, double, Id>> centers;
        QRectF bounds;
        for (auto id : m_sectorSelectionOrder) {
            QPolygonF polygon;
            for (auto vertex : m_document.sectors()[id].vertices) {
                polygon.append(m_document.vertices()[vertex].position);
            }
            const auto room = polygon.boundingRect();
            bounds = bounds.united(room);
            centers.emplace_back(room.center().x(), room.center().y(), id);
        }

        // Prefer an order that spans both gradients, so applying one does
        // not move the other gradient's landing. Break ties by footprint.
        std::vector<Id> best;
        int bestScore = 0;
        const bool vertical = bounds.height() > bounds.width();
        for (bool byY : {vertical, !vertical}) {
            std::sort(centers.begin(), centers.end(), [byY](const auto &a, const auto &b) {
                const auto &[ax, ay, ai] = a;
                const auto &[bx, by, bi] = b;
                return byY ? std::tie(ay, ax, ai) < std::tie(by, bx, bi) : a < b;
            });
            const auto &[x0, y0, first] = centers.front();
            const auto &[x1, y1, last] = centers.back();
            if ((byY ? y0 == y1 : x0 == x1) || height(first) == height(last)) { continue; }
            const auto &a = m_document.sectors()[first];
            const auto &b = m_document.sectors()[last];
            const int score = (a.floorz != b.floorz) + (a.ceilingz != b.ceilingz);
            if (score <= bestScore) { continue; }
            bestScore = score;
            best.clear();
            for (const auto &center : centers) { best.push_back(std::get<2>(center)); }
        }
        return best;
    };

    // Prefer wall connectivity for a single chain, including bends.
    std::optional<Id> start;
    for (auto &[id, adjacent] : neighbors) {
        for (const auto w : m_document.sectors()[id].walls) {
            const auto &wall = m_document.walls()[w];
            if (!wall.isTwoSided()) { continue; }
            const auto other = wall.forwardSector == id ? *wall.reverseSector : *wall.forwardSector;
            if (neighbors.count(other)) { adjacent.insert(other); }
        }
        if (adjacent.empty() || adjacent.size() > 2) { return spatialOrder(); }
        if (adjacent.size() == 1) { start = id; }
    }
    if (!start) { return spatialOrder(); }

    // Walking from either endpoint gives the same heights, even on a bend.
    std::vector<Id> chain{*start};
    while (chain.size() < neighbors.size()) {
        auto &adjacent = neighbors.at(chain.back());
        if (chain.size() > 1) { adjacent.erase(chain[chain.size() - 2]); }
        if (adjacent.empty()) { return spatialOrder(); }
        chain.push_back(*adjacent.begin());
    }
    if (height(chain.front()) == height(chain.back())) { return spatialOrder(); }
    return chain;
}

bool MapEditor::canCreateHeightGradient() const
{
    return m_mode == Mode::Sectors && !m_floatingPaste && m_sectorSelectionOrder.size() >= 3;
}

void MapEditor::createHeightGradient(bool floor)
{
    Edit edit(this, floor ? "Create floor gradient" : "Create ceiling gradient");
    const auto chain = gradientChain(floor);
    if (chain.empty()) {
        reportStatus(floor ? "Choose endpoints with different floor heights."
                           : "Choose endpoints with different ceiling heights.");
        return;
    }
    const auto height = floor ? &MapDocument::Sector::floorz : &MapDocument::Sector::ceilingz;
    const auto &sectors = m_document.sectors();
    const double first = sectors[chain.front()].*height;
    const double last = sectors[chain.back()].*height;
    const auto intervals = chain.size() - 1;
    const auto target = [&](std::size_t i) {
        // Round each absolute Build Z once, without accumulating step errors.
        return gradientHeight(first, last, i, intervals);
    };

    // Stage the entire staircase so a conflicting linked plane cannot leave a partial edit.
    auto candidate = m_document;
    for (std::size_t i = 1; i < intervals; ++i) {
        const auto id = chain[i];
        if (candidate.sectors()[id].*height == target(i)) { continue; }
        if (floor) {
            candidate.setSectorFloorZ(id, target(i));
        } else {
            candidate.setSectorCeilingZ(id, target(i));
        }
    }
    for (std::size_t i = 0; i <= intervals; ++i) {
        const auto id = chain[i];
        auto expected = sectors[id];
        if (i > 0 && i < intervals) { expected.*height = target(i); }
        if (!(candidate.sectors()[id] == expected)) {
            reportStatus("Cannot create this gradient because linked TROR planes would change another selected surface.");
            return;
        }
        if (sectors[id].*height != expected.*height
            && PlayerClearance::Gap(candidate, expected).range(candidate, expected).first < 0) {
            reportStatus(QString("Gradient would put the floor above the ceiling in sector %1.").arg(id));
            return;
        }
    }

    // No geometry changed. Keep the selection for a second gradient on the opposite surface.
    m_document = std::move(candidate);
    if (m_sectorFill == SectorFill::Clearance) { updateSectorTextures(); }
    updateProperties();
    reportStatus(QString("%1 gradient · Sector %2 (Z %3) to %4 (Z %5) · %6 per step")
        .arg(floor ? "Floor" : "Ceiling").arg(chain.front()).arg(first).arg(chain.back()).arg(last)
        .arg(DukeScale::describe(std::abs(last - first) / intervals / DukeScale::zPerUnit)));
}

bool MapEditor::canJoinSelectedSectors() const
{
    return m_mode == Mode::Sectors && m_sectorSelectionOrder.size() >= 2;
}

void MapEditor::joinSelectedSectors()
{
    Edit edit(this, "Join sectors");
    if (!isVisible() || !canJoinSelectedSectors()) {
        return;
    }
    const auto source = m_sectorSelectionOrder.front();
    QString error;
    const auto joined = m_document.joinSectors(m_sectorSelectionOrder, error);
    if (!joined) {
        reportStatus(error);
        return;
    }
    rebuildScene();
    for (auto *item : m_scene->items()) {
        if (dynamic_cast<SectorItem *>(item) && item->data(sectorIdRole).toULongLong() == *joined) {
            item->setSelected(true);
            break;
        }
    }
    updateProperties();
    reportStatus(QString("Joined sectors using properties from sector %1.").arg(source));
}

void MapEditor::alignSelectedSpritesToSurface(bool floor)
{
    Edit edit(this, floor ? "Align sprites to floor" : "Align sprites to ceiling");
    auto candidate = m_document;
    std::set<MapDocument::SpriteId> ids;
    for (auto *item : m_scene->selectedItems()) {
        if (dynamic_cast<SpriteItem *>(item)) {
            ids.insert(item->data(spriteIdRole).toULongLong());
        }
    }
    if (ids.empty()) {
        reportStatus("Select sprites to align first.");
        return;
    }
    QString error;
    for (auto id : ids) {
        if (!candidate.alignSpriteToSurface(id, floor, error)) {
            reportStatus(error);
            return;
        }
    }
    m_document = std::move(candidate);
    rebuildScene();
    for (auto *item : m_scene->items()) {
        if (dynamic_cast<SpriteItem *>(item) && ids.count(item->data(spriteIdRole).toULongLong())) {
            item->setSelected(true);
        }
    }
    updateProperties();
}

void MapEditor::stickSelectedSpriteToWall()
{
    Edit edit(this, "Stick sprite to wall");
    if (!isVisible() || m_mode != Mode::Sprites || m_scene->selectedItems().size() != 1) {
        reportStatus("Select one sprite in 2D sprite mode first.");
        return;
    }
    auto *item = dynamic_cast<SpriteItem *>(m_scene->selectedItems().front());
    if (!item) {
        reportStatus("Select a sprite, not the player start.");
        return;
    }
    const auto id = static_cast<MapDocument::SpriteId>(item->data(spriteIdRole).toULongLong());
    QString error;
    if (!m_document.stickSpriteToWall(id, error)) {
        reportStatus(error);
        return;
    }
    rebuildScene();
    for (auto *candidate : m_scene->items()) {
        if (dynamic_cast<SpriteItem *>(candidate) && candidate->data(spriteIdRole).toULongLong() == id) {
            candidate->setSelected(true);
            break;
        }
    }
    reportStatus("Sprite placed against the nearest wall.");
}

void MapEditor::chooseSpriteTexture(MapDocument::SpriteId spriteId)
{
    if (spriteId >= m_document.sprites().size() || !m_textureSelector) {
        return;
    }
    const int currentTexture = m_document.sprites()[spriteId].texture;
    const auto texture = m_textureSelector(currentTexture >= 0 ? std::optional<int>(currentTexture) : std::nullopt);
    if (!texture) {
        return;
    }
    Edit edit(this, "Change sprite texture");
    m_editLabel = "Change sprite texture";
    m_document.setSpriteTexture(spriteId, texture->tile);
    m_spriteTextures.insert(texture->tile * 256, texture->image);
    rebuildScene();
    for (auto *item : m_scene->items()) {
        if (dynamic_cast<SpriteItem *>(item) && item->data(spriteIdRole).toULongLong() == spriteId) {
            item->setSelected(true);
            break;
        }
    }
    reportStatus(QString("Sprite texture set to tile %1").arg(texture->tile));
}

bool MapEditor::canCreateStairs() const
{
    if (m_floatingPaste) {
        return false;
    }
    if (m_mode == Mode::Sectors && m_sectorSelectionOrder.size() == 1) {
        const auto id = m_sectorSelectionOrder.front();
        return id < m_document.sectors().size() && m_document.sectors()[id].walls.size() == 4;
    }
    if (m_mode != Mode::Lines || m_geometryMode != GeometryMode::Connect) {
        return false;
    }
    const auto items = m_scene->selectedItems();
    if (items.isEmpty() || items.size() > 2) {
        return false;
    }
    for (auto *item : items) {
        const auto id = item->data(wallIdRole).toULongLong();
        if (!dynamic_cast<WallItem *>(item) || id >= m_document.walls().size()) {
            return false;
        }
        const auto &wall = m_document.walls()[id];
        if (wall.forwardSector.has_value() == wall.reverseSector.has_value()) {
            return false;
        }
    }
    return true;
}

void MapEditor::startStairs()
{
    if (!canCreateStairs() || m_extrusion || m_mouseEdit || m_panning || m_transformGesture
        || m_referenceGesture || !m_drawingPoints.empty()) {
        return;
    }
    StairPlan plan;
    const auto line = [&](auto id) {
        const auto &wall = m_document.walls()[id];
        return QLineF(m_document.vertices()[wall.start].position, m_document.vertices()[wall.end].position);
    };
    const auto neighbor = [&](auto id) {
        const auto &wall = m_document.walls()[id];
        return wall.forwardSector == plan.corridor ? wall.reverseSector : wall.forwardSector;
    };

    // Prefer opposite portals, then a single entrance, then the longest run.
    MapDocument::WallId first;
    std::optional<MapDocument::WallId> last;
    if (m_mode == Mode::Sectors) {
        plan.corridor = m_sectorSelectionOrder.front();
        const auto &room = m_document.sectors()[*plan.corridor];
        const auto &w = room.walls;
        const auto score = [&](int i) {
            return std::pair{int(bool(neighbor(w[i]))) + int(bool(neighbor(w[i+2]))),
                             QLineF(line(w[i]).center(), line(w[i+2]).center()).length()};
        };
        const int axis = score(1) > score(0) ? 1 : 0;
        first = w[axis];
        last = w[axis+2];
        if (!neighbor(first) && neighbor(*last)) {
            std::swap(first, *last);
        }
    } else {
        const auto items = m_scene->selectedItems();
        first = items.front()->data(wallIdRole).toULongLong();
        if (items.size() == 2) {
            last = items.back()->data(wallIdRole).toULongLong();
            if (*last < first) {
                std::swap(first, *last);
            }
        }
    }
    plan.source = neighbor(first).value_or(plan.corridor.value_or(0));
    plan.start = line(first);
    if (last) {
        plan.destination = neighbor(*last);
        plan.end = line(*last);
        const auto a = plan.start.p2() - plan.start.p1();
        if (QPointF::dotProduct(a, plan.end.p2() - plan.end.p1()) < 0) {
            plan.end = QLineF(plan.end.p2(), plan.end.p1());
        }
    }
    for (auto id : {plan.corridor, std::optional{plan.source}, plan.destination}) {
        if (id) {
            const auto &room = m_document.sectors()[*id];
            if (room.floorBunch || room.ceilingBunch || (room.floorstat & 2) || (room.ceilingstat & 2)) {
                reportStatus("Stairs require flat sectors without linked TROR planes.");
                return;
            }
        }
    }
    if (plan.destination && neighbor(first)) {
        const auto span = m_document.sectors()[plan.source].floorz - m_document.sectors()[*plan.destination].floorz;
        plan.match = span != 0;
        if (plan.match) {
            plan.rises = std::clamp(int(std::round(std::abs(span) / 1024)), 2, 128);
        }
    }

    setFocus(Qt::ShortcutFocusReason);
    auto *preview = m_scene->addPath({}, cosmeticPen(QColor(80, 210, 255), 2));
    preview->setZValue(20);
    preview->setAcceptedMouseButtons(Qt::NoButton);
    m_extrusion = Extrusion{first, preview, {}};
    m_stairs = plan;
    m_stairBar = new QWidget(viewport());
    m_stairBar->setAutoFillBackground(true);
    auto *panel = new QVBoxLayout(m_stairBar);
    panel->setContentsMargins(5, 4, 5, 4);
    auto *layout = new QHBoxLayout;
    panel->addLayout(layout);
    m_stairInfo = new QLabel(m_stairBar);
    panel->addWidget(m_stairInfo);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->setSpacing(3);
    const auto button = [&](QString label, int key, int delta = 1) {
        auto *control = new QPushButton(label, m_stairBar);
        control->setFocusPolicy(Qt::NoFocus);
        control->setMinimumWidth(0);
        control->setFixedWidth(control->fontMetrics().horizontalAdvance(label) + 22);
        layout->addWidget(control);
        connect(control, &QPushButton::clicked, this, [this, key, delta] { adjustStairs(key, delta); });
    };
    button("−", Qt::Key_Plus, -1);
    button("+", Qt::Key_Plus);
    button("Rise −", Qt::Key_Up, -1);
    button("Rise +", Qt::Key_Up);
    button("Reverse", Qt::Key_R);
    button("Ceiling", Qt::Key_C);
    button("Level", Qt::Key_G);
    if (plan.destination) {
        button("Fit", Qt::Key_F);
    }
    if (!last) {
        button("Lock run (Space)", Qt::Key_Space);
    }
    m_stairBar->adjustSize();
    m_stairBar->move(6, 6);
    m_stairBar->show();
    updateExtrusion(false);
}

void MapEditor::adjustStairs(int key, int delta)
{
    if (!m_stairs) {
        return;
    }
    auto &p = *m_stairs;
    const bool freeEnd = !p.corridor && !p.destination;
    const double span = m_document.sectors()[p.source].floorz
                      - m_document.sectors()[p.destination.value_or(p.source)].floorz;
    if (key == Qt::Key_Plus) {
        p.rises = std::clamp(p.rises + delta, 2, 128);
    } else if (key == Qt::Key_Up) {
        if (p.match && !p.level) {
            const double target = std::max(1.0, std::abs(span) / p.rises + 256 * delta);
            p.rises = std::clamp(int(std::round(std::abs(span) / target)), 2, 128);
        } else {
            p.rise = (p.rise < 0 ? -1 : 1) * std::clamp(std::abs(p.rise) + 256 * delta, 256, 65536);
        }
    } else if (key == Qt::Key_R) {
        if (p.match) {
            p.rise = std::clamp(qRound(span / p.rises), -65536, 65536);
        }
        p.match = p.level = false;
        p.rise = -p.rise;
    } else if (key == Qt::Key_G) {
        p.level = !p.level;
    } else if (key == Qt::Key_F && p.destination && span) {
        p.match = true;
        p.level = false;
    } else if (key == Qt::Key_C) {
        using C = StairPlan::Ceiling;
        p.ceiling = p.ceiling == C::Keep ? C::Follow : p.ceiling == C::Follow && p.destination ? C::Match : C::Keep;
    } else if (freeEnd && key == Qt::Key_Space) {
        m_stairLocked = !m_stairLocked;
        m_stairHandle = StairHandle::None;
    } else if (freeEnd && key == Qt::Key_B) {
        p.bend = std::clamp(p.bend + 15 * delta, -180, 180);
    } else if (freeEnd && key == Qt::Key_W) {
        p.widthPercent = std::clamp(p.widthPercent + 10 * delta, 10, 400);
    } else if (freeEnd && key == Qt::Key_S) {
        p.skewPercent = std::clamp(p.skewPercent + 10 * delta, -400, 400);
    }
    updateStairs();
}

void MapEditor::dragStairHandle()
{
    auto &p = *m_stairs;
    const auto &edge = p.treads.back().back;
    const auto cursor = mapToScene(m_axisPointer);
    const auto across = p.start.unitVector().p2() - p.start.p1();
    if (m_stairHandle == StairHandle::Width) {
        p.widthPercent = std::clamp(qRound(200 * QLineF(cursor, edge.center()).length() / p.start.length()), 10, 400);
    } else if (m_stairHandle == StairHandle::Skew) {
        const double delta = QPointF::dotProduct(cursor - edge.center(), across);
        p.skewPercent = std::clamp(p.skewPercent + qRound(100 * delta / p.start.length()), -400, 400);
    } else {
        // The chord to a point on a circle turns through half its swept angle.
        const auto travel = p.end.center() - p.start.center();
        const double t = double(p.treads.size()/2) / p.treads.size();
        const auto chord = cursor - p.start.center() - across * (t * p.skewPercent * p.start.length() / 100);
        const double angle = std::atan2(QPointF::dotProduct(chord, across) * QLineF({}, travel).length(),
                                        QPointF::dotProduct(chord, travel));
        p.bend = std::clamp(qRound(360 * angle / (std::acos(-1.0) * t)), -180, 180);
    }
    updateStairs();
}

void MapEditor::updateStairs()
{
    auto &p = *m_stairs;
    if (!p.corridor && !p.destination) {
        p.end = p.start.translated(m_extrusion->offset);
    }
    p.generate(m_document);
    QPainterPath path;
    double gap = std::numeric_limits<double>::max();
    for (const auto &step : p.treads) {
        path.addPolygon(QPolygonF{step.front.p1(), step.front.p2(), step.back.p2(), step.back.p1(), step.front.p1()});
        gap = std::min(gap, step.floor - step.ceiling);
    }
    m_extrusion->preview->setPath(path);
    const auto rise = m_document.sectors()[p.source].floorz - p.treads.front().floor;
    const auto fit = PlayerClearance::classify(gap / 256);
    const bool high = std::abs(rise) > PlayerClearance::maxStep * 256;
    m_extrusion->preview->setBrush(fit == PlayerClearance::Fit::Standing && !high
        ? QColor(80,210,255,48) : QColor(255,120,60,95));
    const auto ceiling = p.ceiling == StairPlan::Ceiling::Keep ? "keep"
                       : p.ceiling == StairPlan::Ceiling::Follow ? "follow" : "match";
    const auto depth = QLineF(p.treads.front().front.center(), p.treads.front().back.center()).length();
    const QString info = QString("%1 treads · %2 · Depth %3 · Ceiling %4 · %5%6")
        .arg(p.treads.size()).arg(p.level ? "Level" : QString("%1 rises × %2 Z%3").arg(p.rises).arg(rise)
        .arg(p.match ? " (fit)" : "")).arg(qRound(depth)).arg(ceiling)
        .arg(PlayerClearance::label(fit)).arg(high ? " · High step" : "");
    m_stairInfo->setText(info);
    m_stairBar->adjustSize();
    reportStatus(m_stairLocked ? "Drag Width, Shift or Bend · Space unlocks · Enter applies · Esc cancels"
                               : "Wheel adjusts count · Click or Enter applies · Esc cancels");
    viewport()->update();
}

void MapEditor::clearStairs()
{
    if (m_stairBar) {
        m_stairBar->hide();
        m_stairBar->deleteLater();
        m_stairBar = nullptr;
    }
    m_stairInfo = nullptr;
    m_stairHandle = StairHandle::None;
    m_stairLocked = false;
    m_stairs.reset();
}

void MapEditor::commitStairs()
{
    MapDocument candidate;
    std::set<MapDocument::SectorId> selected;
    QString error;
    if (!m_stairs->build(m_document, m_scene->sceneRect(), editingScope(), candidate, selected, error)) {
        reportStatus(error);
        return;
    }
    Edit edit(this, "Create stairs");
    m_document = std::move(candidate);
    if (m_editingScope) {
        m_editingScope->insert(selected.begin(), selected.end());
    }
    rememberScopeTopology();
    setMode(Mode::Sectors);
    rebuildScene();
    for (auto *item : m_scene->items()) {
        if (dynamic_cast<SectorItem *>(item) && selected.count(item->data(sectorIdRole).toULongLong())) {
            item->setSelected(true);
        }
    }
    reportStatus(QString("Created %1 stair sectors").arg(selected.size()));
}

bool MapEditor::canExtrudeSelection() const
{
    if (m_mode != Mode::Lines || m_geometryMode != GeometryMode::Connect) {
        return false;
    }
    const auto selected = m_scene->selectedItems();
    if (selected.size() != 1 || !dynamic_cast<WallItem *>(selected.front())) {
        return false;
    }
    const auto id = selected.front()->data(wallIdRole).toULongLong();
    if (id >= m_document.walls().size()) {
        return false;
    }
    const auto &wall = m_document.walls()[id];
    return wall.forwardSector.has_value() != wall.reverseSector.has_value()
        && m_document.vertices()[wall.start].position != m_document.vertices()[wall.end].position;
}

void MapEditor::startExtrusion()
{
    if (m_extrusion || m_mouseEdit || m_panning || m_transformGesture || m_floatingPaste
        || m_referenceGesture || !m_drawingPoints.empty()) {
        return;
    }
    if (!canExtrudeSelection()) {
        reportStatus(m_geometryMode == GeometryMode::Connect ? "Select one single-sided wall to extrude."
                                                            : "Switch to Connect mode to extrude a wall.");
        return;
    }
    setFocus(Qt::ShortcutFocusReason);
    const auto id = m_scene->selectedItems().front()->data(wallIdRole).toULongLong();
    auto *preview = m_scene->addPath({}, cosmeticPen(QColor(80, 210, 255), 2.0), QColor(80, 210, 255, 48));
    preview->setZValue(20);
    preview->setAcceptedMouseButtons(Qt::NoButton);
    m_extrusion = Extrusion{static_cast<MapDocument::WallId>(id), preview, {}};
    updateExtrusion(false);
}

void MapEditor::updateExtrusion(bool freeDepth)
{
    if (m_stairLocked) {
        if (m_stairHandle != StairHandle::None) {
            dragStairHandle();
        }
        return;
    }
    const auto &wall = m_document.walls()[m_extrusion->wall];
    const auto a = m_document.vertices()[wall.start].position;
    const auto b = m_document.vertices()[wall.end].position;
    const auto edge = b - a;
    const auto length = QLineF(a, b).length();

    // Round one translation for both endpoints and commit exactly the displayed edge.
    const QPointF normal(-edge.y() / length, edge.x() / length);
    const auto grid = freeDepth ? 1 : m_scene->gridSize();
    const auto depth = std::round(QPointF::dotProduct(mapToScene(m_axisPointer) - a, normal) / grid) * grid;
    const QPointF offset(std::round(normal.x() * depth), std::round(normal.y() * depth));
    m_extrusion->offset = offset;
    if (m_stairs) {
        updateStairs();
        return;
    }
    QPainterPath path;
    path.addPolygon(QPolygonF{a, b, b + offset, a + offset, a});
    m_extrusion->preview->setPath(path);
    reportStatus(QString("Extrude %1 | Hold Alt for free movement | Click or Enter to confirm | Esc to cancel")
                     .arg(std::abs(depth)));
}

void MapEditor::cancelExtrusion()
{
    if (m_extrusion) {
        delete m_extrusion->preview;
        m_extrusion.reset();
        reportStatus(m_stairs ? "Stairs cancelled" : "Extrusion cancelled");
        clearStairs();
    }
}

void MapEditor::commitExtrusion()
{
    if (m_stairs) {
        commitStairs();
        return;
    }
    Edit edit(this, "Extrude wall");
    const auto oldCount = m_document.sectors().size();
    std::optional<MapDocument::WallId> outer;
    QString error;
    if (!m_document.extrudeWall(m_extrusion->wall, m_extrusion->offset,
                                m_scene->sceneRect(), editingScope(), outer, error)) {
        reportStatus(error);
        return;
    }
    if (m_editingScope) {
        m_editingScope->insert(oldCount);
    }
    rememberScopeTopology();
    rebuildScene();
    if (outer) {
        for (auto *item : m_scene->items()) {
            if (dynamic_cast<WallItem *>(item) && item->data(wallIdRole).toULongLong() == *outer) {
                item->setSelected(true);
                break;
            }
        }
    }
    reportStatus("Wall extruded");
}

bool MapEditor::event(QEvent *event)
{
    // Claim Alt before the menu bar can take focus on release and cancel the preview.
    if (m_stairs && event->type() == QEvent::ShortcutOverride
        && !(static_cast<QKeyEvent *>(event)->modifiers() & (Qt::ControlModifier | Qt::MetaModifier))) {
        event->accept();
        return true;
    }
    if (m_extrusion && event->type() == QEvent::ShortcutOverride
        && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Alt) {
        event->accept();
        return true;
    }
    return QGraphicsView::event(event);
}

void MapEditor::keyPressEvent(QKeyEvent *event)
{
    if (m_extrusion) {
        if (event->key() == Qt::Key_Escape) {
            cancelExtrusion();
        } else if (event->key() == Qt::Key_Alt) {
            updateExtrusion(true);
        } else if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
            commitExtrusion();
        } else if (m_stairs) {
            const auto key = event->key();
            adjustStairs(key == Qt::Key_Minus ? Qt::Key_Plus : key,
                         key == Qt::Key_Minus || event->modifiers().testFlag(Qt::ShiftModifier) ? -1 : 1);
        }
        event->accept();
        return;
    }
    if (m_referenceGesture) {
        if (event->key() == Qt::Key_Escape) {
            finishReferenceGesture(true);
            viewport()->update();
            reportStatus("Reference-image edit cancelled.");
        }
        event->accept();
        return;
    }
    if (m_referenceSelected && (event->key() == Qt::Key_Delete || event->key() == Qt::Key_Escape)) {
        m_referenceSelected = false;
        if (event->key() == Qt::Key_Delete) {
            Edit edit(this, "Remove reference image");
            m_referenceImage.reset();
            referenceImageUpdated();
        }
        viewport()->update();
        event->accept();
        return;
    }
    if (axisOrigin() && !(event->modifiers() & (Qt::ControlModifier | Qt::MetaModifier))
        && (event->key() == Qt::Key_X || event->key() == Qt::Key_Y)) {
        if (!event->isAutoRepeat()) {
            const auto axis = event->key() == Qt::Key_X ? AxisConstraint::X : AxisConstraint::Y;
            m_axisConstraint = m_axisConstraint == axis ? AxisConstraint::None : axis;
            clearSplitPreview();
            QMouseEvent move(QEvent::MouseMove, QPointF(m_axisPointer), QPointF(viewport()->mapToGlobal(m_axisPointer)),
                             Qt::NoButton, QApplication::mouseButtons(), event->modifiers());
            mouseMoveEvent(&move);
            reportStatus(m_axisConstraint == AxisConstraint::None ? "Axis constraint off. X / Y to constrain movement."
                         : m_axisConstraint == AxisConstraint::X
                             ? "Move along map X (Y fixed). X to unlock; Y to switch; Alt disables snapping."
                             : "Move along map Y (X fixed). Y to unlock; X to switch; Alt disables snapping.");
            viewport()->update();
        }
        event->accept();
        return;
    }
    if (m_mouseEdit && !m_keyboardMove && (m_draggingVertices || m_draggingSprites) && event->key() == Qt::Key_Escape) {
        if (m_beforeEdit) {
            const auto before = *m_beforeEdit;
            restore(before);
        }
        finishPendingEdit();
        setCursor(Qt::CrossCursor);
        event->accept();
        return;
    }
    if (m_transformGesture) {
        if (event->key() == Qt::Key_Space) {
            m_spaceHeld = true;
        } else if (event->key() == Qt::Key_Escape) {
            finishTransform(true);
        } else if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
            finishTransform(false);
        }
        event->accept();
        return;
    }

    if (m_floatingPaste) {
        if (event->key() == Qt::Key_Escape || event->key() == Qt::Key_Delete) {
            cancelFloatingPaste();
            reportStatus("Paste cancelled.");
            event->accept();
            return;
        }
        if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
            m_floatingPaste->following = false;
            m_floatingPaste->dragging = false;
            clearAxisConstraint();
            setCursor(Qt::CrossCursor);
            event->accept();
            return;
        }
    }
    if (m_mode == Mode::Sectors && event->matches(QKeySequence::Copy)) {
        copySelectedSectors();
        event->accept();
        return;
    }
    if (m_mode == Mode::Sectors && event->matches(QKeySequence::Paste)) {
        pasteCopiedSectors();
        event->accept();
        return;
    }
    if (m_startType && event->key() == Qt::Key_Escape) {
        cancelStartPlacement();
        event->accept();
        return;
    }
    if (m_keyboardMove || m_addingSprite) {
        if (event->key() == Qt::Key_Escape) {
            finishKeyboardMove(true);
            m_addingSprite = false;
        } else if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
            finishKeyboardMove(false);
        }
        event->accept();
        return;
    }
    if (m_mode == Mode::Lines && event->key() == Qt::Key_E
        && event->modifiers() == Qt::NoModifier) {
        if (!event->isAutoRepeat()) {
            startExtrusion();
        }
        event->accept();
        return;
    }

    if (m_mode == Mode::Sprites && event->modifiers() == Qt::NoModifier
        && (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)) {
        if (!event->isAutoRepeat() && !m_mouseEdit) {
            const auto selected = m_scene->selectedItems();
            if (selected.size() == 1 && dynamic_cast<SpriteItem *>(selected.front())) {
                chooseSpriteTexture(selected.front()->data(spriteIdRole).toULongLong());
            } else {
                reportStatus("Select one sprite to change its texture.");
            }
        }
        event->accept();
        return;
    }
    if (event->key() == Qt::Key_Space) {
        m_spaceHeld = true;
        event->accept();
        return;
    }
    const bool controlCopy = event->modifiers().testFlag(Qt::ControlModifier) && event->key() == Qt::Key_C;
    const bool controlPaste = event->modifiers().testFlag(Qt::ControlModifier) && event->key() == Qt::Key_V;
    if (m_mode == Mode::Sprites && controlCopy) {
        m_spriteClipboard.clear();
        std::vector<MapDocument::SpriteId> selectedIds;
        for (QGraphicsItem *item : m_scene->selectedItems()) {
            if (dynamic_cast<SpriteItem *>(item)) {
                selectedIds.push_back(static_cast<MapDocument::SpriteId>(item->data(spriteIdRole).toULongLong()));
            }
        }
        std::sort(selectedIds.begin(), selectedIds.end());
        for (const auto id : selectedIds) {
            if (id < m_document.sprites().size()) {
                m_spriteClipboard.push_back(m_document.sprites()[id]);
            }
        }
        m_spritePasteCount = 0;
        if (m_spriteClipboard.empty()) {
            reportStatus("Select one or more sprites to copy");
        } else {
            reportStatus(QString("%1 sprite(s) copied").arg(m_spriteClipboard.size()));
        }
        event->accept();
        return;
    }
    if (m_mode == Mode::Sprites && controlPaste) {
        if (m_spriteClipboard.empty()) {
            reportStatus("No copied sprites to paste");
            event->accept();
            return;
        }
        Edit edit(this, "Paste sprites");
        const qreal offset = m_scene->gridSize() * ++m_spritePasteCount;
        std::vector<MapDocument::SpriteId> pasted;
        pasted.reserve(m_spriteClipboard.size());
        for (auto sprite : m_spriteClipboard) {
            sprite.position += QPointF(offset, offset);
            const int key = sprite.texture * 256 + sprite.palette;
            if (m_textureResolver && sprite.texture >= 0 && !m_spriteTextures.contains(key)) {
                m_spriteTextures.insert(key, m_textureResolver(sprite.texture, sprite.palette));
            }
            const auto id = m_document.addSprite(sprite.position);
            m_document.setSprite(id, sprite);
            pasted.push_back(id);
        }
        rebuildScene();
        m_scene->clearSelection();
        for (QGraphicsItem *item : m_scene->items()) {
            if (!dynamic_cast<SpriteItem *>(item)) {
                continue;
            }
            const auto id = static_cast<MapDocument::SpriteId>(item->data(spriteIdRole).toULongLong());
            if (std::find(pasted.begin(), pasted.end(), id) != pasted.end()) {
                item->setSelected(true);
            }
        }
        updateProperties();
        reportStatus(QString("%1 sprite(s) pasted").arg(pasted.size()));
        event->accept();
        return;
    }

    std::unique_ptr<Edit> edit;
    if (event->key() == Qt::Key_Delete) {
        edit = std::make_unique<Edit>(this, "Delete selection");
    }
    if (event->key() == Qt::Key_Delete && m_mode == Mode::Vertices) {
        std::vector<MapDocument::VertexId> ids;
        for (auto *item : m_scene->selectedItems()) {
            if (dynamic_cast<VertexItem *>(item)) {
                ids.push_back(item->data(vertexIdRole).toULongLong());
            }
        }
        if (!ids.empty()) {
            QString error;
            if (m_document.removeVertices(ids, error)) {
                m_draggingVertices = false;
                m_draggedVertices.clear();
                rebuildScene();
                updateProperties();
                reportStatus(QString("%1 vertex/vertices deleted").arg(ids.size()));
            } else {
                reportStatus(error);
            }
        }
        event->accept();
        return;
    }

    if (event->key() == Qt::Key_Delete && m_mode == Mode::Sectors) {
        if (!m_sectorSelectionOrder.empty()) {
            const auto count = m_sectorSelectionOrder.size();
            QString error;
            if (m_document.removeSectors(m_sectorSelectionOrder, error)) {
                m_draggingVertices = false;
                m_draggedVertices.clear();
                m_draggedWalls.clear();
                m_draggedSectors.clear();
                setCursor(Qt::CrossCursor);
                rebuildScene();
                updateProperties();
                reportStatus(
                    QString(
                        "%1 sector(s) and their sprites deleted. Shared boundaries remain solid walls; move the player start if it was inside.")
                        .arg(count));
            } else {
                reportStatus(error);
            }
        }
        event->accept();
        return;
    }

    if (event->key() == Qt::Key_Delete && m_mode == Mode::Lines) {
        if (!m_document.supportsLineDeletion()) {
            reportStatus(m_document.hasTror()
                             ? "Disconnect TROR before deleting lines."
                             : "Line deletion is not yet supported for this imported map's complex effect geometry.");
            event->accept();
            return;
        }
        std::vector<MapDocument::WallId> wallIds;
        for (QGraphicsItem *item : m_scene->selectedItems()) {
            if (auto *wall = dynamic_cast<WallItem *>(item)) {
                wallIds.push_back(static_cast<MapDocument::WallId>(wall->data(wallIdRole).toULongLong()));
            }
        }
        if (!wallIds.empty()) {
            m_draggingVertices = false;
            m_draggedVertices.clear();
            m_draggedWalls.clear();
            m_draggedSectors.clear();
            setCursor(Qt::CrossCursor);
            m_document.removeWalls(wallIds);
            rebuildScene();
            updateProperties();
            reportStatus(QString("%1 line(s) deleted").arg(wallIds.size()));
        }
        event->accept();
        return;
    }
    if (event->key() == Qt::Key_Delete && m_mode == Mode::Sprites) {
        std::vector<MapDocument::SpriteId> spriteIds;
        for (QGraphicsItem *item : m_scene->selectedItems()) {
            if (auto *sprite = dynamic_cast<SpriteItem *>(item)) {
                spriteIds.push_back(static_cast<MapDocument::SpriteId>(sprite->data(spriteIdRole).toULongLong()));
            }
        }
        if (!spriteIds.empty()) {
            m_document.removeSprites(spriteIds);
            rebuildScene();
            reportStatus(QString("%1 sprite(s) deleted").arg(spriteIds.size()));
        }
        event->accept();
        return;
    }
    if (event->key() == Qt::Key_Escape && !m_drawingPoints.empty()) {
        cancelDrawing();
        event->accept();
        return;
    }
    if (event->key() == Qt::Key_Backspace && !m_drawingPoints.empty()) {
        m_drawingPoints.pop_back();
        if (m_drawingPoints.empty()) {
            cancelDrawing();
        } else {
            updatePreview(m_drawingPoints.back());
        }
        event->accept();
        return;
    }
    if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && !m_drawingPoints.empty()) {
        finishDrawing(m_drawTool != DrawTool::Freeform, m_drawTool == DrawTool::Freeform);
        event->accept();
        return;
    }
    QGraphicsView::keyPressEvent(event);
}

void MapEditor::keyReleaseEvent(QKeyEvent *event)
{
    if (m_extrusion && event->key() == Qt::Key_Alt) {
        updateExtrusion(false);
        event->accept();
        return;
    }
    if (event->key() == Qt::Key_Space) {
        if (!event->isAutoRepeat()) {
            m_spaceHeld = false;
        }
        // Finish an active pan on mouse release even if Space is released first.
        event->accept();
        return;
    }
    QGraphicsView::keyReleaseEvent(event);
}

void MapEditor::hideEvent(QHideEvent *event)
{
    finishReferenceGesture(true);
    m_referenceSelected = false;
    finishTransform(true);
    QGraphicsView::hideEvent(event);
}

void MapEditor::focusOutEvent(QFocusEvent *event)
{
    cancelExtrusion();
    finishReferenceGesture(true);
    if (m_floatingPaste) {
        m_floatingPaste->dragging = m_floatingPaste->following = false;
        clearAxisConstraint();
        setCursor(Qt::CrossCursor);
    }
    finishKeyboardMove(true);
    cancelStartPlacement();
    m_addingSprite = false;
    // A release can go to another widget after a focus change; clear held state.
    m_spaceHeld = false;
    if (m_panning) {
        m_panning = false;
        m_panButton = Qt::NoButton;
        setCursor(Qt::CrossCursor);
    }
    QGraphicsView::focusOutEvent(event);
}

void MapEditor::setDrawTool(DrawTool tool)
{
    if (m_drawTool != tool) {
        cancelDrawing();
    }
    m_drawTool = tool;
    setMode(Mode::Draw);
    reportStatus(tool == DrawTool::Freeform
                     ? "Draw: click vertices | Close: click first vertex | Cancel: Esc"
                     : "Shape: click anchor, then size | Rectangle: Shift for square | Cancel: Esc");
}

void MapEditor::setShapeSides(int sides)
{
    m_shapeSides = std::clamp(sides, 3, 128);
    if (!m_drawingPoints.empty() && m_drawTool != DrawTool::Freeform) {
        updatePreview(m_shapeCursor);
    }
}

std::vector<QPointF> MapEditor::shapePoints(const QPointF &cursor) const
{
    if (m_drawingPoints.empty()) {
        return {};
    }
    const auto anchor = m_drawingPoints.front();
    if (m_drawTool == DrawTool::Rectangle) {
        const auto a = m_scene->toGrid(anchor);
        auto delta = m_scene->toGrid(cursor) - a;
        if (m_shapeSquare) {
            const auto side = std::max(std::abs(delta.x()), std::abs(delta.y()));
            delta = QPointF(std::copysign(side, delta.x()), std::copysign(side, delta.y()));
        }
        return {anchor, m_scene->fromGrid(a + QPointF(delta.x(), 0)), m_scene->fromGrid(a + delta),
                m_scene->fromGrid(a + QPointF(0, delta.y()))};
    }
    const auto delta = cursor - anchor;
    const auto radius = std::hypot(delta.x(), delta.y());
    const auto angle = m_drawTool == DrawTool::Circle ? 0.0 : std::atan2(delta.y(), delta.x());
    std::vector<QPointF> points;
    for (int i = 0; i < m_shapeSides; ++i) {
        const auto theta = angle + 2.0 * std::acos(-1.0) * i / m_shapeSides;
        // Build coordinates are integers; do not snap individual corners to the grid.
        points.emplace_back(std::round(anchor.x() + radius * std::cos(theta)),
                            std::round(anchor.y() + radius * std::sin(theta)));
    }
    return points;
}

void MapEditor::addDrawingPoint(const QPointF &position)
{
    if (!m_drawingPoints.empty() && position == m_drawingPoints.back()) {
        return;
    }

    if (m_drawingPoints.size() >= 3 && position == m_drawingPoints.front()) {
        finishDrawing(true);
        return;
    }

    m_drawingPoints.push_back(position);
    if (m_geometryMode == GeometryMode::Connect && m_drawingPoints.size() >= 2) {
        const bool onWall =
            std::any_of(m_document.walls().begin(), m_document.walls().end(), [&](const MapDocument::Wall &wall) {
                if (!wallEditable(&wall - m_document.walls().data())) {
                    return false;
                }
                const auto a = m_document.vertices()[wall.start].position;
                const auto b = m_document.vertices()[wall.end].position;
                const auto delta = b - a, offset = position - a;
                const qreal length = std::hypot(delta.x(), delta.y());
                return length > 0 && QPointF::dotProduct(position - a, position - b) <= 0
                       && std::abs(offset.x() * delta.y() - offset.y() * delta.x()) / length <= 0.001;
            });
        if (onWall && finishDrawing(false, false)) {
            return;
        }
    }
    updatePreview(position);
}

bool MapEditor::finishDrawing(bool close, bool discardOnFailure)
{
    return commitDrawing(m_drawTool == DrawTool::Freeform ? m_drawingPoints : shapePoints(m_shapeCursor), close,
                         discardOnFailure);
}

bool MapEditor::commitDrawing(const std::vector<QPointF> &points, bool close, bool discardOnFailure)
{
    Edit edit(this, "Draw geometry");
    QString error;
    if (m_drawTool != DrawTool::Freeform) {
        qreal area = 0;
        for (std::size_t i = 0; i < points.size(); ++i) {
            const auto a = points[i], b = points[(i + 1) % points.size()];
            if (!m_scene->sceneRect().contains(a) || QLineF(a, b).length() < 1.0) {
                reportStatus("Shape is too small or outside Build map coordinate range");
                return false;
            }
            area += a.x() * b.y() - a.y() * b.x();
        }
        if (points.size() < 3 || std::abs(area) < 1.0) {
            reportStatus("Shape must have a nonzero area");
            return false;
        }
    }
    const auto oldCount = m_document.sectors().size();
    const bool sectorCreated =
        m_document.addPolyline(points, close, &error,
                               m_geometryMode == GeometryMode::Independent
                                   ? std::optional<std::set<MapDocument::SectorId>>(std::set<MapDocument::SectorId>{})
                                   : editingScope());
    if (sectorCreated && m_editingScope) {
        for (auto id = oldCount; id < m_document.sectors().size(); ++id) {
            m_editingScope->insert(id);
        }
        rememberScopeTopology();
    }
    if (sectorCreated) {
        rememberScopeTopology();
    }
    if (!sectorCreated && !discardOnFailure) {
        reportStatus(error.isEmpty() ? "Cannot create this shape" : error);
        return false;
    }
    clearAxisConstraint();
    m_drawingPoints.clear();
    rebuildScene();
    reportStatus(sectorCreated ? "Sector created" : error.isEmpty() ? "Drawing discarded" : error);
    return sectorCreated;
}

void MapEditor::cancelDrawing()
{
    clearAxisConstraint();
    finishTransform(true);
    m_drawingPoints.clear();
    if (m_previewItem) {
        m_scene->removeItem(m_previewItem);
        delete m_previewItem;
        m_previewItem = nullptr;
        m_previewLengthItem = nullptr;
    }
    reportStatus("Drawing cancelled");
}

void MapEditor::updatePreview(const QPointF &cursorPosition)
{
    if (m_drawingPoints.empty()) {
        return;
    }

    m_shapeCursor = cursorPosition;
    const auto points = m_drawTool == DrawTool::Freeform ? m_drawingPoints : shapePoints(cursorPosition);
    QPainterPath path(points.front());
    for (std::size_t index = 1; index < points.size(); ++index) {
        path.lineTo(points[index]);
    }
    if (m_drawTool == DrawTool::Freeform) {
        path.lineTo(cursorPosition);
    } else {
        path.closeSubpath();
    }

    if (!m_previewItem) {
        m_previewItem = m_scene->addPath(path, cosmeticPen(QColor(80, 210, 255), 2.0));
        m_previewItem->setZValue(20.0);
        m_previewLengthItem = new LineLengthItem(m_previewItem);
    } else {
        m_previewItem->setPath(path);
    }

    const QLineF segment(m_drawingPoints.back(), cursorPosition);
    const qreal length = segment.length();
    m_previewLengthItem->setVisible(length > 0.0);
    if (m_drawTool == DrawTool::Rectangle) {
        m_previewLengthItem->setText(QString("%1 × %2")
                                         .arg(QLineF(points[0], points[1]).length(), 0, 'f', 1)
                                         .arg(QLineF(points[1], points[2]).length(), 0, 'f', 1));
    } else if (m_drawTool != DrawTool::Freeform) {
        m_previewLengthItem->setText(QString("Radius %1 | %2 sides").arg(length, 0, 'f', 1).arg(m_shapeSides));
    } else {
        m_previewLengthItem->setText(QString::number(length, 'f', 1));
    }
    m_previewLengthItem->setPos(segment.center());
    const QRectF labelBounds = m_previewLengthItem->boundingRect();
    // Keep the label horizontal and its gap fixed in pixels at every zoom.
    const QPointF offset = std::abs(segment.dx()) >= std::abs(segment.dy())
                               ? QPointF(-labelBounds.width() / 2.0, -labelBounds.height() - 8.0)
                               : QPointF(8.0, -labelBounds.height() / 2.0);
    m_previewLengthItem->setTransform(QTransform::fromTranslate(offset.x(), offset.y()));
}

void MapEditor::setSectorFill(SectorFill fill)
{
    if (m_sectorFill == fill) {
        return;
    }
    m_sectorFill = fill;
    updateSectorTextures();
}

void MapEditor::updateSectorTextures()
{
    QMap<int, QImage> textures;
    for (QGraphicsItem *item : m_scene->items()) {
        auto *sectorItem = dynamic_cast<SectorItem *>(item);
        if (!sectorItem) {
            continue;
        }
        const auto sectorId = static_cast<std::size_t>(item->data(sectorIdRole).toULongLong());
        QImage image;
        if (m_sectorFill == SectorFill::Clearance && sectorId < m_document.sectors().size()) {
            sectorItem->setClearance({m_document, m_document.sectors()[sectorId]});
            continue;
        }
        if (m_sectorFill != SectorFill::Plain && m_textureResolver && sectorId < m_document.sectors().size()) {
            const auto &sector = m_document.sectors()[sectorId];
            const int tile = m_sectorFill == SectorFill::Floor ? sector.floorTexture : sector.ceilingTexture;
            if (!textures.contains(tile)) {
                textures.insert(tile, m_textureResolver(tile, 0));
            }
            image = textures.value(tile);
        }
        sectorItem->setTexture(image);
    }
}

void MapEditor::updateScreenSizedItems()
{
    // ItemIgnoresTransformations bypasses Qt's BSP index. A child with that
    // flag also pulls its parent into every viewport query, even when hidden.
    // Compensate for our uniform view zoom instead so markers stay pixel-sized
    // while their scene bounds remain indexed. Only zoom/rebuild needs updates.
    // A zoom changes thousands of indexed bounds. Rebuild the index once
    // instead of removing/reinserting each item in the existing tree.
    const auto indexMethod = m_scene->itemIndexMethod();
    m_scene->setItemIndexMethod(QGraphicsScene::NoIndex);
    const qreal inverseZoom = 1.0 / std::abs(transform().m11());
    for (auto *item : m_screenSizedItems) {
        item->setScale(inverseZoom);
    }
    m_scene->setItemIndexMethod(indexMethod);
}

void MapEditor::rebuildScene()
{
    m_resolvedPick = nullptr;
    if (m_editingScope || !m_hiddenSectors.empty()) {
        bool changed = m_scopeTopology.size() != m_document.sectors().size();
        for (std::size_t s = 0; !changed && s < m_scopeTopology.size(); ++s) {
            changed = m_scopeTopology[s] != m_document.sectors()[s].walls;
        }
        if (changed) {
            m_editingScope.reset();
            m_hiddenSectors.clear();
            m_hasPreviousScope = false;
        }
    }
    m_splitPreviewItem = nullptr;
    m_splitWall.reset();
    m_floatingPasteItem = nullptr;
    m_screenSizedItems.clear();
    clearStairs();
    m_extrusion.reset();
    m_scene->clear();
    m_previewItem = nullptr;
    m_previewLengthItem = nullptr;

    for (std::size_t sectorId = 0; sectorId < m_document.sectors().size(); ++sectorId) {
        const auto path = m_document.sectorPath(sectorId);
        auto *item = new SectorItem(path);
        item->setInteractive(m_mode == Mode::Sectors);
        item->setData(sectorIdRole, static_cast<qulonglong>(sectorId));
        m_scene->addItem(item);
        item->setZValue(-10.0);
    }

    for (MapDocument::WallId wallId = 0; wallId < m_document.walls().size(); ++wallId) {
        const MapDocument::Wall &wall = m_document.walls()[wallId];
        const QPointF start = m_document.vertices()[wall.start].position;
        const QPointF end = m_document.vertices()[wall.end].position;
        auto *item = new WallItem(QLineF(start, end), m_document, wallId);
        m_screenSizedItems.push_back(item->sideMarker());
        item->setInteractive(m_mode == Mode::Lines);
        item->setData(wallIdRole, static_cast<qulonglong>(wallId));
        m_scene->addItem(item);
        item->setZValue(1.0);
    }

    for (MapDocument::VertexId vertexId = 0; vertexId < m_document.vertices().size(); ++vertexId) {
        const MapDocument::Vertex &vertex = m_document.vertices()[vertexId];
        auto *item = new VertexItem(m_markerPaintCache);
        m_screenSizedItems.push_back(item);
        item->setInteractive(m_mode == Mode::Vertices);
        item->setData(vertexIdRole, static_cast<qulonglong>(vertexId));
        m_scene->addItem(item);
        item->setPos(vertex.position);
        item->setZValue(10.0);
    }

    for (MapDocument::SpriteId spriteId = 0; spriteId < m_document.sprites().size(); ++spriteId) {
        const MapDocument::Sprite &sprite = m_document.sprites()[spriteId];
        const int key = sprite.texture * 256 + sprite.palette;
        auto *item = new SpriteItem(m_spriteTextures.value(key), sprite.angle, m_markerPaintCache);
        if (sprite.texture == 1405) {
            item->setStartTag(sprite.lotag);
        }
        m_screenSizedItems.push_back(item);
        item->setInteractive(m_mode == Mode::Sprites);
        item->setVisible(m_spritesVisible || m_mode == Mode::Sprites);
        item->setData(spriteIdRole, static_cast<qulonglong>(spriteId));
        m_scene->addItem(item);
        item->setPos(sprite.position);
        item->setZValue(12.0);
    }

    auto *playerStart = new PlayerStartItem();
    m_screenSizedItems.push_back(playerStart);
    playerStart->setInteractive(m_mode == Mode::Sprites);
    m_scene->addItem(playerStart);
    playerStart->setPos(m_document.playerStart().position);
    // Build angle zero faces +X; angles increase clockwise in the Y-down view.
    // The artwork points up, so rotate it 90 degrees to face right at angle zero.
    playerStart->setRotation(m_document.playerStart().angle + 90.0);
    playerStart->setZValue(13.0);
    updateScreenSizedItems();
    updateSectorTextures();
    applyEditingScope();
    updateFloatingPaste();
}

void MapEditor::updateProperties() const
{
    if (trorLayersChanged) {
        trorLayersChanged();
    }
    std::optional<MapDocument::WallId> firstWall;
    const auto selected = m_scene->selectedItems();
    if (m_propertiesCallback && m_mode == Mode::Sectors && selected.size() == 1
        && dynamic_cast<SectorItem *>(selected.front())) {
        const auto sectorId = static_cast<std::size_t>(selected.front()->data(sectorIdRole).toULongLong());
        if (sectorId < m_document.sectors().size() && !m_document.sectors()[sectorId].walls.empty()) {
            firstWall = m_document.sectors()[sectorId].walls.front();
        }
    }
    for (auto *item : m_scene->items()) {
        if (auto *wall = dynamic_cast<WallItem *>(item)) {
            wall->setFirstWallHighlighted(firstWall && item->data(wallIdRole).toULongLong() == *firstWall);
        }
    }
    if (!m_propertiesCallback) {
        return;
    }
    if ((m_mode != Mode::Sprites && m_mode != Mode::Sectors && m_mode != Mode::Lines)
        || m_scene->selectedItems().size() != 1) {
        m_propertiesCallback(std::nullopt);
        return;
    }

    QGraphicsItem *item = m_scene->selectedItems().front();
    if (m_mode == Mode::Lines) {
        if (auto *wallItem = dynamic_cast<WallItem *>(item)) {
            const auto wallId = static_cast<MapDocument::WallId>(item->data(wallIdRole).toULongLong());
            if (wallId < m_document.walls().size()) {
                const auto &wall = m_document.walls()[wallId];
                const bool reversed = wall.isTwoSided() ? m_wallSideReversed : wall.reverseSector.has_value();
                wallItem->setEditingSide(reversed);
                SelectionProperties properties{};
                properties.wall = WallProperties{
                    reversed ? wall.reverseSide : wall.forwardSide, wall.forwardSector, wall.reverseSector, reversed,
                    QLineF(m_document.vertices()[wall.start].position, m_document.vertices()[wall.end].position)
                        .length()};
                if (wall.isTwoSided()) {
                    properties.wall->oppositeTexture = reversed ? wall.forwardSide.texture : wall.reverseSide.texture;
                }
                m_propertiesCallback(properties);
                return;
            }
        }
        m_propertiesCallback(std::nullopt);
        return;
    }
    if (m_mode == Mode::Sectors) {
        if (dynamic_cast<SectorItem *>(item)) {
            const auto sectorId = static_cast<std::size_t>(item->data(sectorIdRole).toULongLong());
            if (sectorId < m_document.sectors().size()) {
                const auto &sector = m_document.sectors()[sectorId];
                SelectionProperties properties{};
                properties.sector = sector;
                properties.sectorId = sectorId;
                m_propertiesCallback(properties);
                return;
            }
        }
        m_propertiesCallback(std::nullopt);
        return;
    }
    if (dynamic_cast<PlayerStartItem *>(item)) {
        const MapDocument::PlayerStart &playerStart = m_document.playerStart();
        m_propertiesCallback(SelectionProperties{playerStart.position.x(), playerStart.position.y(), playerStart.z,
                                                 playerStart.angle, std::nullopt, std::nullopt, std::nullopt});
        return;
    }

    auto *spriteItem = dynamic_cast<SpriteItem *>(item);
    if (spriteItem) {
        const auto spriteId = static_cast<MapDocument::SpriteId>(spriteItem->data(spriteIdRole).toULongLong());
        if (spriteId < m_document.sprites().size()) {
            const MapDocument::Sprite &sprite = m_document.sprites()[spriteId];
            m_propertiesCallback(SelectionProperties{sprite.position.x(), sprite.position.y(), sprite.z, sprite.angle,
                                                     sprite.texture, sprite.hitag, sprite.lotag, std::nullopt,
                                                     std::nullopt, sprite});
            return;
        }
    }
    m_propertiesCallback(std::nullopt);
}

void MapEditor::reportStatus(const QString &message) const
{
    if (m_statusCallback) {
        const auto suffix = m_axisConstraint == AxisConstraint::None || !axisOrigin() ? QString{}
                            : m_axisConstraint == AxisConstraint::X                   ? QString(" · X only (Y fixed)")
                                                                                      : QString(" · Y only (X fixed)");
        m_statusCallback(message + suffix);
    }
}

namespace {
const QPointF referenceHandles[] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}, {0.5, 0}, {1, 0.5}, {0.5, 1}, {0, 0.5}};
constexpr qreal maxReferenceSize = 262144;

QImage readReferencePixels(const QString &filename, QString &error)
{
    QImageReader reader(filename);
    reader.setAutoTransform(true);
    const auto size = reader.size();
    if (size.isValid() && qint64(size.width()) * size.height() > 64 * 1024 * 1024) {
        error = "Reference image exceeds 64 megapixels.";
        return {};
    }
    auto image = reader.read();
    if (image.isNull()) {
        error = "Cannot load reference image " + filename + ": " + reader.errorString();
    }
    return image;
}
}

QJsonObject ReferenceImage::metadata(const QString &directory) const
{
    return {{"file", directory.isEmpty() ? filename : QDir(directory).relativeFilePath(filename)},
            {"x", position.x()},
            {"y", position.y()},
            {"width", size.width()},
            {"height", size.height()},
            {"rotation", rotation},
            {"opacity", opacity},
            {"visible", visible}};
}

bool ReferenceImage::fromMetadata(const QJsonObject &json, const QString &directory, ReferenceImage &result,
                                  QString &error)
{
    error.clear();
    for (const auto *key : {"x", "y", "width", "height", "rotation", "opacity"}) {
        if (!json[key].isDouble() || !std::isfinite(json[key].toDouble())) {
            error = "Invalid reference-image number: " + QString(key);
            return false;
        }
    }
    ReferenceImage value;
    value.filename = json["file"].toString();
    if (value.filename.isEmpty()) {
        error = "Reference-image filename is missing.";
        return false;
    }
    value.filename = QFileInfo(QDir(directory).absoluteFilePath(value.filename)).absoluteFilePath();
    value.position = {json["x"].toDouble(), json["y"].toDouble()};
    value.size = {json["width"].toDouble(), json["height"].toDouble()};
    value.rotation = json["rotation"].toDouble();
    value.opacity = json["opacity"].toDouble();
    value.visible = json["visible"].toBool(true);
    if (std::abs(value.position.x()) > sceneExtent || std::abs(value.position.y()) > sceneExtent
        || value.size.width() < 1 || value.size.height() < 1 || value.size.width() > maxReferenceSize
        || value.size.height() > maxReferenceSize || std::abs(value.rotation) > 360 || value.opacity < 0
        || value.opacity > 1) {
        error = "Reference-image placement is outside the supported range.";
        return false;
    }
    // Retain placement even when the external file is missing, so loading and
    // saving a map on another machine never silently discards the reference.
    value.image = readReferencePixels(value.filename, error);
    result = std::move(value);
    return true;
}

void MapEditor::referenceImageUpdated()
{
    if (!m_referenceImage) {
        m_referenceSelected = false;
    }
    m_scene->invalidate(m_scene->sceneRect(), QGraphicsScene::BackgroundLayer);
    viewport()->update();
}

QJsonObject MapEditor::referenceImageMetadata() const
{
    return m_referenceImage ? m_referenceImage->metadata() : QJsonObject{};
}

bool MapEditor::restoreReferenceImage(const QJsonObject &metadata, QString &error)
{
    error.clear();
    if (metadata.isEmpty()) {
        m_referenceImage.reset();
    } else {
        ReferenceImage reference;
        if (!ReferenceImage::fromMetadata(metadata, {}, reference, error)) {
            return false;
        }
        m_referenceImage = std::move(reference);
    }
    referenceImageUpdated();
    return true;
}

bool MapEditor::loadReferenceImage(const QString &filename, QString &error)
{
    error.clear();
    auto image = readReferencePixels(filename, error);
    if (image.isNull()) {
        return false;
    }
    if (!m_drawingPoints.empty() || m_floatingPaste) {
        error = "Finish drawing or placing geometry before loading an image.";
        return false;
    }
    finishPendingEdit();
    Edit edit(this, "Load reference image");
    ReferenceImage reference;
    if (m_referenceImage && m_referenceImage->image.isNull()) {
        // Relinking a missing file keeps its alignment with the map.
        reference = *m_referenceImage;
        reference.visible = true;
    } else {
        const auto view = mapToScene(viewport()->rect()).boundingRect();
        const auto bounds = (view.size() * 0.8).boundedTo(QSizeF(maxReferenceSize, maxReferenceSize));
        reference.size = QSizeF(image.size()).scaled(bounds, Qt::KeepAspectRatio);
        if (reference.size.width() < 1 || reference.size.height() < 1) {
            error = "Image dimensions are too narrow for the current view.";
            return false;
        }
        reference.position = view.center() - QPointF(reference.size.width(), reference.size.height()) / 2;
        reference.position.setX(std::clamp(reference.position.x(), -sceneExtent, sceneExtent));
        reference.position.setY(std::clamp(reference.position.y(), -sceneExtent, sceneExtent));
    }
    reference.filename = QFileInfo(filename).absoluteFilePath();
    reference.image = image;
    m_referenceImage = std::move(reference);
    referenceImageUpdated();
    selectReferenceImage();
    return true;
}

bool MapEditor::saveReferenceImage(const QString &mapFilename, QString &error) const
{
    const QString filename = mapFilename + ".dukebuilder.json";
    if (!m_referenceImage && !QFileInfo::exists(filename)) {
        return true;
    }
    QJsonObject json{{"version", 1},
                     {"referenceImage",
                      m_referenceImage ? QJsonValue(m_referenceImage->metadata(QFileInfo(mapFilename).absolutePath()))
                                       : QJsonValue::Null}};
    QSaveFile file(filename);
    const auto bytes = QJsonDocument(json).toJson();
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        error = file.errorString();
        return false;
    }
    return true;
}

void MapEditor::readReferenceImage(const QString &mapFilename)
{
    m_referenceImage.reset();
    m_referenceSelected = false;
    QFile file(mapFilename + ".dukebuilder.json");
    QString error;
    if (file.exists()) {
        if (!file.open(QIODevice::ReadOnly)) {
            error = file.errorString();
        } else if (file.size() > 65536) {
            error = "Reference-image metadata exceeds 64 KiB.";
        } else {
            QJsonParseError parse;
            const auto doc = QJsonDocument::fromJson(file.readAll(), &parse);
            const auto json = doc.object();
            if (parse.error != QJsonParseError::NoError || !doc.isObject() || json["version"].toInt() != 1) {
                error = "Unsupported or invalid reference-image metadata.";
            } else if (!json["referenceImage"].isNull()) {
                ReferenceImage reference;
                if (ReferenceImage::fromMetadata(json["referenceImage"].toObject(),
                                                 QFileInfo(mapFilename).absolutePath(), reference, error)) {
                    m_referenceImage = std::move(reference);
                }
            }
        }
    }
    referenceImageUpdated();
    if (!error.isEmpty()) {
        if (referenceImageWarning) {
            referenceImageWarning(error);
        } else {
            reportStatus(error);
        }
    }
}

void MapEditor::selectReferenceImage()
{
    if (!m_referenceImage || !m_drawingPoints.empty() || m_floatingPaste) {
        return;
    }
    finishPendingEdit();
    if (m_mode == Mode::Draw) {
        setMode(Mode::Vertices);
    }
    m_scene->clearSelection();
    m_referenceSelected = true;
    setFocus();
    viewport()->update();
    reportStatus("Reference image selected. Drag to move, drag edges to resize, or press Delete to remove.");
}

void MapEditor::paintReferenceHandles(QPainter *painter)
{
    if (!m_referenceSelected || !m_referenceImage) {
        return;
    }
    painter->save();
    painter->setPen(cosmeticPen(QColor(255, 210, 80), 1.5));
    const auto transform = m_referenceImage->transform();
    painter->setBrush(Qt::NoBrush);
    painter->drawPolygon(transform.map(QPolygonF(QRectF(0, 0, 1, 1))));
    const qreal radius = 5 / std::abs(this->transform().m11());
    painter->setBrush(QColor(255, 210, 80));
    for (const auto &handle : referenceHandles) {
        const auto point = transform.map(handle);
        painter->drawRect(QRectF(point - QPointF(radius, radius), QSizeF(radius * 2, radius * 2)));
    }
    painter->restore();
}

bool MapEditor::referenceMousePress(QMouseEvent *event)
{
    if (!m_referenceImage || event->button() != Qt::LeftButton || m_spaceHeld || m_panning
        || m_mode == Mode::Draw || m_transformGesture || m_keyboardMove || m_floatingPaste
        || m_extrusion || m_addingSprite || m_startType || m_mouseEdit) {
        return false;
    }

    const bool selected = m_referenceSelected;
    m_referenceSelected = false;
    if (selected) {
        viewport()->update();
    }
    // Leave ordinary geometry picks and extended selections to the active tool.
    if (!event->modifiers().testFlag(Qt::AltModifier)) {
        if (event->modifiers() != Qt::NoModifier || !m_referenceImage->visible || m_referenceImage->image.isNull()) {
            return false;
        }
        for (auto *item : items(event->position().toPoint())) {
            if (item->isEnabled() && item->flags().testFlag(QGraphicsItem::ItemIsSelectable)) {
                return false;
            }
        }
    }

    // Test the entire edge in screen pixels, including rotated legacy images.
    const auto point = mapToScene(event->position().toPoint());
    const auto local = m_referenceImage->transform().inverted().map(point);
    const auto size = m_referenceImage->size * std::abs(transform().m11());
    const qreal dx = 9 / size.width();
    const qreal dy = 9 / size.height();
    if (!QRectF(0, 0, 1, 1).adjusted(-dx, -dy, dx, dy).contains(local)) {
        return false;
    }
    const auto edge = [](qreal coordinate, qreal tolerance) {
        if (std::min(coordinate, 1 - coordinate) <= tolerance) {
            return coordinate < 0.5 ? 0.0 : 1.0;
        }
        return 0.5;
    };
    const QPointF handle(edge(local.x(), dx), edge(local.y(), dy));
    const bool resize = handle != QPointF(0.5, 0.5);
    selectReferenceImage();
    if (resize || selected || event->modifiers().testFlag(Qt::AltModifier)) {
        beginEdit(resize ? "Resize reference image" : "Move reference image");
        m_referenceGesture = ReferenceGesture{*m_referenceImage, point, resize ? std::optional(handle) : std::nullopt};
    }
    event->accept();
    return true;
}

bool MapEditor::referenceMouseMove(QMouseEvent *event)
{
    if (!m_referenceGesture) {
        return false;
    }
    const auto &g = *m_referenceGesture;
    auto reference = g.before;
    const auto point = mapToScene(event->position().toPoint());
    if (point == g.start) {
        m_referenceImage = g.before;
        referenceImageUpdated();
        event->accept();
        return true;
    }
    if (!g.handle) {
        reference.position += point - g.start;
        if (!event->modifiers().testFlag(Qt::AltModifier)) {
            reference.position = m_scene->snapToGrid(reference.position);
        }
    } else {
        // Project the drag onto the handle axis, fixing the opposite corner or edge midpoint.
        const auto opposite = QPointF(1, 1) - *g.handle;
        const auto anchor = g.before.transform().map(opposite);
        const auto axis = g.before.transform().map(*g.handle) - anchor;
        const auto minimum = 1 / std::min(reference.size.width(), reference.size.height());
        const auto scale = std::max(minimum, 1 + QPointF::dotProduct(point - g.start, axis)
                                                    / QPointF::dotProduct(axis, axis));
        reference.size *= scale;
        reference.position = anchor + (reference.position - anchor) * scale;
    }
    if (std::abs(reference.position.x()) <= sceneExtent && std::abs(reference.position.y()) <= sceneExtent
        && reference.size.width() <= maxReferenceSize && reference.size.height() <= maxReferenceSize) {
        m_referenceImage = std::move(reference);
        referenceImageUpdated();
    }
    event->accept();
    return true;
}

void MapEditor::finishReferenceGesture(bool cancel)
{
    if (!m_referenceGesture) {
        return;
    }
    const auto before = m_referenceGesture->before;
    m_referenceGesture.reset();
    if (cancel) {
        m_referenceImage = before;
        referenceImageUpdated();
    }
    endEdit();
}
