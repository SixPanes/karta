#pragma once

#include <QColor>
#include <QQuickPaintedItem>

class GridCanvasItem : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(double panX READ panX WRITE setPanX NOTIFY viewChanged)
    Q_PROPERTY(double panY READ panY WRITE setPanY NOTIFY viewChanged)
    Q_PROPERTY(double zoom READ zoom WRITE setZoom NOTIFY viewChanged)
    Q_PROPERTY(QColor dotColor READ dotColor WRITE setDotColor NOTIFY viewChanged)

public:
    explicit GridCanvasItem(QQuickItem *parent = nullptr);

    double panX() const { return m_panX; }
    void setPanX(double v);

    double panY() const { return m_panY; }
    void setPanY(double v);

    double zoom() const { return m_zoom; }
    void setZoom(double v);

    QColor dotColor() const { return m_dotColor; }
    void setDotColor(const QColor &c);

    void paint(QPainter *painter) override;

signals:
    void viewChanged();

private:
    double m_panX = 0.0;
    double m_panY = 0.0;
    double m_zoom = 1.0;
    QColor m_dotColor = QColor("#2a2a30");
};
