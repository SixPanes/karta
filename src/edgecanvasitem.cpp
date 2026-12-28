#include "edgecanvasitem.h"
#include "backend.h"
#include "canvasdocument.h"
#include "theme.h"

#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <algorithm>
#include <cmath>

namespace {

QPointF normalForSide(const QString &side) {
    if (side == "top") return {0, -1};
    if (side == "right") return {1, 0};
    if (side == "bottom") return {0, 1};
    if (side == "left") return {-1, 0};
    return {0, 0};
}

QString oppositeSide(const QString &side) {
    if (side == "left") return QStringLiteral("right");
    if (side == "right") return QStringLiteral("left");
    if (side == "top") return QStringLiteral("bottom");
    if (side == "bottom") return QStringLiteral("top");
    return QStringLiteral("left");
}

void drawArrowHead(QPainter *painter, const QPointF &tip, const QPointF &dirSource, const QColor &color, double size) {
    QPointF d = tip - dirSource;
    const double len = std::hypot(d.x(), d.y());
    if (len < 1e-4)
        return;
    d /= len;
    const QPointF perp(-d.y(), d.x());
    const QPointF base = tip - d * size;
    QPolygonF tri;
    tri << tip << (base + perp * (size * 0.48)) << (base - perp * (size * 0.48));
    painter->save();
    painter->setPen(Qt::NoPen);
    painter->setBrush(color);
    painter->drawPolygon(tri);
    painter->restore();
}

} // namespace

EdgeCanvasItem::EdgeCanvasItem(QQuickItem *parent) : QQuickPaintedItem(parent) {
    setRenderTarget(QQuickPaintedItem::Image);
    setAntialiasing(true);
}

QObject *EdgeCanvasItem::canvasBackend() const {
    return m_backend;
}

void EdgeCanvasItem::setCanvasBackend(QObject *obj) {
    auto *b = qobject_cast<Backend *>(obj);
    if (m_backend == b)
        return;
    if (m_backend)
        disconnect(m_backend, nullptr, this, nullptr);
    m_backend = b;
    if (m_backend) {
        connect(m_backend, &Backend::graphChanged, this, [this] { update(); });
        connect(m_backend, &Backend::selectionChanged, this, [this] { update(); });
        connect(m_backend, &Backend::guidesChanged, this, [this] {
            if (m_drawGuides)
                update();
        });
    }
    emit backendChanged();
    update();
}

QObject *EdgeCanvasItem::canvasTheme() const {
    return m_theme;
}

void EdgeCanvasItem::setCanvasTheme(QObject *obj) {
    auto *t = qobject_cast<Theme *>(obj);
    if (m_theme == t)
        return;
    if (m_theme)
        disconnect(m_theme, nullptr, this, nullptr);
    m_theme = t;
    if (m_theme)
        connect(m_theme, &Theme::changed, this, [this] { update(); });
    emit viewChanged();
    update();
}

void EdgeCanvasItem::setPanX(double v) {
    if (qFuzzyCompare(m_panX, v)) return;
    m_panX = v;
    emit viewChanged();
    update();
}

void EdgeCanvasItem::setPanY(double v) {
    if (qFuzzyCompare(m_panY, v)) return;
    m_panY = v;
    emit viewChanged();
    update();
}

void EdgeCanvasItem::setZoom(double v) {
    if (qFuzzyCompare(m_zoom, v)) return;
    m_zoom = v;
    emit viewChanged();
    update();
}

void EdgeCanvasItem::setAccentColor(const QColor &c) {
    if (m_accentColor == c) return;
    m_accentColor = c;
    emit viewChanged();
    update();
}

void EdgeCanvasItem::setDefaultStrokeColor(const QColor &c) {
    if (m_defaultStrokeColor == c) return;
    m_defaultStrokeColor = c;
    emit viewChanged();
    update();
}

void EdgeCanvasItem::setLabelBgColor(const QColor &c) {
    if (m_labelBgColor == c) return;
    m_labelBgColor = c;
    emit viewChanged();
    update();
}

void EdgeCanvasItem::setLabelBorderColor(const QColor &c) {
    if (m_labelBorderColor == c) return;
    m_labelBorderColor = c;
    emit viewChanged();
    update();
}

void EdgeCanvasItem::setLabelTextColor(const QColor &c) {
    if (m_labelTextColor == c) return;
    m_labelTextColor = c;
    emit viewChanged();
    update();
}

void EdgeCanvasItem::setHoveredEdgeId(const QString &id) {
    if (m_hoveredEdgeId == id) return;
    m_hoveredEdgeId = id;
    emit viewChanged();
    update();
}

void EdgeCanvasItem::setDraftOnly(bool v) {
    if (m_draftOnly == v) return;
    m_draftOnly = v;
    emit viewChanged();
    update();
}

void EdgeCanvasItem::setDrawGuides(bool v) {
    if (m_drawGuides == v) return;
    m_drawGuides = v;
    emit viewChanged();
    update();
}

void EdgeCanvasItem::setDraftShowsNewCardGhost(bool v) {
    if (m_draftShowsNewCardGhost == v) return;
    m_draftShowsNewCardGhost = v;
    emit draftChanged();
    update();
}

void EdgeCanvasItem::setDraftActive(bool v) {
    if (m_draftActive == v) return;
    m_draftActive = v;
    emit draftChanged();
    update();
}

void EdgeCanvasItem::setDraftFromX(double v) {
    if (qFuzzyCompare(m_draftFromX, v)) return;
    m_draftFromX = v;
    emit draftChanged();
    update();
}

void EdgeCanvasItem::setDraftFromY(double v) {
    if (qFuzzyCompare(m_draftFromY, v)) return;
    m_draftFromY = v;
    emit draftChanged();
    update();
}

void EdgeCanvasItem::setDraftFromSide(const QString &s) {
    if (m_draftFromSide == s) return;
    m_draftFromSide = s;
    emit draftChanged();
    update();
}

void EdgeCanvasItem::setDraftToX(double v) {
    if (qFuzzyCompare(m_draftToX, v)) return;
    m_draftToX = v;
    emit draftChanged();
    update();
}

void EdgeCanvasItem::setDraftToY(double v) {
    if (qFuzzyCompare(m_draftToY, v)) return;
    m_draftToY = v;
    emit draftChanged();
    update();
}

void EdgeCanvasItem::setDraftToSide(const QString &s) {
    if (m_draftToSide == s) return;
    m_draftToSide = s;
    emit draftChanged();
    update();
}

void EdgeCanvasItem::paint(QPainter *painter) {
    if (!m_backend || m_zoom <= 0)
        return;

    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->translate(m_panX, m_panY);
    painter->scale(m_zoom, m_zoom);

    if (!m_draftOnly) {
        for (const CanvasEdge &e : m_backend->edges()) {
            const CanvasNode *from = m_backend->findNode(e.fromNode);
            const CanvasNode *to = m_backend->findNode(e.toNode);
            if (!from || !to)
                continue;

            QPointF p0, c1, c2, p3;
            CanvasDocument::resolveEdgeEndpoints(e, *from, *to, &p0, &c1, &c2, &p3);

            const bool selected = m_backend->isEdgeSelected(e.id);
            const bool hovered = (e.id == m_hoveredEdgeId) && !selected;
            const bool hasExplicitColor = !e.color.isEmpty();
            QColor baseColor = m_defaultStrokeColor;
            if (hasExplicitColor) {
                QColor resolved = m_theme ? m_theme->resolveNodeColor(e.color) : QColor();
                if (!resolved.isValid())
                    resolved = CanvasDocument::resolveColor(e.color, m_defaultStrokeColor);
                baseColor = resolved;
            }
            const QColor selectedStroke = m_theme ? m_theme->foreground() : m_labelTextColor;
            QColor strokeColor = selected ? selectedStroke : baseColor;
            if (!selected && hasExplicitColor)
                strokeColor.setAlphaF(hovered ? 0.96 : 0.82);

            QPainterPath path(p0);
            path.cubicTo(c1, c2, p3);

            if (selected || hovered) {
                QColor haloColor = selected ? selectedStroke : strokeColor;
                haloColor.setAlphaF(selected ? 0.22 : 0.16);
                QPen haloPen(haloColor, selected ? 6.5 : 5.0);
                haloPen.setCapStyle(Qt::RoundCap);
                painter->setPen(haloPen);
                painter->setBrush(Qt::NoBrush);
                painter->drawPath(path);
            }

            QPen pen(strokeColor, selected ? 2.6 : (hovered ? 2.4 : 2.0));
            pen.setCapStyle(Qt::RoundCap);
            painter->setPen(pen);
            painter->setBrush(Qt::NoBrush);
            painter->drawPath(path);

            if (e.toEnd != "none")
                drawArrowHead(painter, p3, CanvasDocument::cubicPoint(p0, c1, c2, p3, 0.94), strokeColor, 14.5);
            if (e.fromEnd == "arrow")
                drawArrowHead(painter, p0, CanvasDocument::cubicPoint(p0, c1, c2, p3, 0.06), strokeColor, 14.5);

            if (!e.label.isEmpty()) {
                const QPointF mid = CanvasDocument::cubicPoint(p0, c1, c2, p3, 0.5);
                QFont f = painter->font();
                f.setPixelSize(12);
                painter->setFont(f);
                const QFontMetricsF fm(f);
                const QRectF textRect = fm.boundingRect(e.label);
                const QRectF pill(mid.x() - textRect.width() * 0.5 - 8,
                                  mid.y() - textRect.height() * 0.5 - 4,
                                  textRect.width() + 16,
                                  textRect.height() + 8);
                const QColor pillBorder = selected
                                              ? selectedStroke
                                              : (hasExplicitColor
                                                     ? QColor(baseColor.red(), baseColor.green(), baseColor.blue(), 158)
                                                     : m_labelBorderColor);
                painter->setPen(QPen(pillBorder, 1.0));
                painter->setBrush(m_labelBgColor);
                painter->drawRoundedRect(pill, 6, 6);
                painter->setPen(m_labelTextColor);
                painter->drawText(pill, Qt::AlignCenter, e.label);
            }
        }
    }

    if (m_drawGuides) {
        const QVariantList guides = m_backend->activeGuides();
        if (!guides.isEmpty()) {
            const double invZ = 1.0 / m_zoom;
            QColor guideColor = m_accentColor;
            guideColor.setAlphaF(0.75);
            QPen guidePen(guideColor, 1.0 * invZ, Qt::DashLine);
            painter->setPen(guidePen);
            painter->setBrush(Qt::NoBrush);

            const double tick = 4.0 * invZ;
            for (const QVariant &v : guides) {
                const QVariantMap g = v.toMap();
                const QString ori = g.value("orientation").toString();
                const double pos = g.value("pos").toDouble();
                const double start = g.value("start").toDouble();
                const double end = g.value("end").toDouble();
                if (ori == "v") {
                    painter->drawLine(QPointF(pos, start), QPointF(pos, end));
                    painter->drawLine(QPointF(pos - tick, start), QPointF(pos + tick, start));
                    painter->drawLine(QPointF(pos - tick, end), QPointF(pos + tick, end));
                } else {
                    painter->drawLine(QPointF(start, pos), QPointF(end, pos));
                    painter->drawLine(QPointF(start, pos - tick), QPointF(start, pos + tick));
                    painter->drawLine(QPointF(end, pos - tick), QPointF(end, pos + tick));
                }
            }
        }
    }

    if (m_draftActive) {
        const QPointF p0(m_draftFromX, m_draftFromY);
        const QPointF p3(m_draftToX, m_draftToY);
        const double dist = QLineF(p0, p3).length();
        const double offset = std::clamp(dist * 0.4, 36.0, 160.0);
        const QPointF c1 = p0 + normalForSide(m_draftFromSide) * offset;
        const QPointF toNormal = m_draftToSide.isEmpty() ? (p0 - p3) / std::max(dist, 1.0) : normalForSide(m_draftToSide);
        const QPointF c2 = p3 + toNormal * offset;

        QPainterPath draftPath(p0);
        draftPath.cubicTo(c1, c2, p3);
        QPen draftPen(m_accentColor, 2.0, Qt::DashLine);
        draftPen.setCapStyle(Qt::RoundCap);
        painter->setPen(draftPen);
        painter->setBrush(Qt::NoBrush);
        painter->drawPath(draftPath);
        drawArrowHead(painter, p3, CanvasDocument::cubicPoint(p0, c1, c2, p3, 0.92), m_accentColor, 14.5);

        if (!m_draftToSide.isEmpty()) {
            QColor ringFill = m_accentColor;
            ringFill.setAlphaF(0.24);
            painter->setPen(QPen(m_accentColor, 2.0));
            painter->setBrush(ringFill);
            painter->drawEllipse(p3, 8.0, 8.0);
        } else if (m_draftShowsNewCardGhost && dist >= 40.0) {
            const QString toSide = oppositeSide(m_draftFromSide);
            constexpr double gw = 260.0;
            constexpr double gh = 140.0;
            double gx = p3.x();
            double gy = p3.y();
            if (toSide == "left") {
                gy -= gh * 0.5;
            } else if (toSide == "right") {
                gx -= gw;
                gy -= gh * 0.5;
            } else if (toSide == "top") {
                gx -= gw * 0.5;
            } else {
                gx -= gw * 0.5;
                gy -= gh;
            }
            QColor ghostFill = m_accentColor;
            ghostFill.setAlphaF(0.08);
            QColor ghostBorder = m_accentColor;
            ghostBorder.setAlphaF(0.65);
            painter->setPen(QPen(ghostBorder, 1.5, Qt::DashLine));
            painter->setBrush(ghostFill);
            painter->drawRoundedRect(QRectF(gx, gy, gw, gh), 10.0, 10.0);
        }
    }
}
