#include "gridcanvasitem.h"

#include <QPainter>
#include <algorithm>
#include <cmath>

GridCanvasItem::GridCanvasItem(QQuickItem *parent) : QQuickPaintedItem(parent) {
    setRenderTarget(QQuickPaintedItem::FramebufferObject);
    setAntialiasing(true);
}

void GridCanvasItem::setPanX(double v) {
    if (qFuzzyCompare(m_panX, v)) return;
    m_panX = v;
    emit viewChanged();
    update();
}

void GridCanvasItem::setPanY(double v) {
    if (qFuzzyCompare(m_panY, v)) return;
    m_panY = v;
    emit viewChanged();
    update();
}

void GridCanvasItem::setZoom(double v) {
    if (qFuzzyCompare(m_zoom, v)) return;
    m_zoom = v;
    emit viewChanged();
    update();
}

void GridCanvasItem::setDotColor(const QColor &c) {
    if (m_dotColor == c) return;
    m_dotColor = c;
    emit viewChanged();
    update();
}

void GridCanvasItem::paint(QPainter *painter) {
    const double w = width();
    const double h = height();
    if (w <= 0 || h <= 0 || m_zoom <= 0)
        return;

    painter->setRenderHint(QPainter::Antialiasing, true);

    double worldStep = 20.0;
    double step = worldStep * m_zoom;
    while (step < 12.0) {
        step *= 2.0;
        worldStep *= 2.0;
    }
    while (step > 48.0) {
        step *= 0.5;
        worldStep *= 0.5;
    }

    const int minIx = static_cast<int>(std::floor(-m_panX / step));
    const int maxIx = static_cast<int>(std::ceil((w - m_panX) / step));
    const int minIy = static_cast<int>(std::floor(-m_panY / step));
    const int maxIy = static_cast<int>(std::ceil((h - m_panY) / step));

    QColor minorColor = m_dotColor;
    QColor majorColor = m_dotColor;
    majorColor.setAlphaF(std::min(1.0, minorColor.alphaF() * 1.55));

    const double minorR = std::clamp(0.95 * std::sqrt(m_zoom), 0.75, 1.5);
    const double majorR = std::clamp(1.45 * std::sqrt(m_zoom), 1.05, 2.2);

    painter->setPen(Qt::NoPen);
    for (int ix = minIx; ix <= maxIx; ++ix) {
        const double x = m_panX + ix * step;
        const bool majorX = (ix % 5) == 0;
        for (int iy = minIy; iy <= maxIy; ++iy) {
            const double y = m_panY + iy * step;
            const bool major = majorX && ((iy % 5) == 0);
            painter->setBrush(major ? majorColor : minorColor);
            const double r = major ? majorR : minorR;
            painter->drawEllipse(QPointF(x, y), r, r);
        }
    }
}
