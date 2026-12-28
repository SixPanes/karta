#pragma once

#include <QColor>
#include <QQuickPaintedItem>

class Backend;
class Theme;

class EdgeCanvasItem : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QObject *canvasBackend READ canvasBackend WRITE setCanvasBackend NOTIFY backendChanged)
    Q_PROPERTY(QObject *canvasTheme READ canvasTheme WRITE setCanvasTheme NOTIFY viewChanged)
    Q_PROPERTY(double panX READ panX WRITE setPanX NOTIFY viewChanged)
    Q_PROPERTY(double panY READ panY WRITE setPanY NOTIFY viewChanged)
    Q_PROPERTY(double zoom READ zoom WRITE setZoom NOTIFY viewChanged)
    Q_PROPERTY(QColor accentColor READ accentColor WRITE setAccentColor NOTIFY viewChanged)
    Q_PROPERTY(QColor defaultStrokeColor READ defaultStrokeColor WRITE setDefaultStrokeColor NOTIFY viewChanged)
    Q_PROPERTY(QColor labelBgColor READ labelBgColor WRITE setLabelBgColor NOTIFY viewChanged)
    Q_PROPERTY(QColor labelBorderColor READ labelBorderColor WRITE setLabelBorderColor NOTIFY viewChanged)
    Q_PROPERTY(QColor labelTextColor READ labelTextColor WRITE setLabelTextColor NOTIFY viewChanged)
    Q_PROPERTY(QString hoveredEdgeId READ hoveredEdgeId WRITE setHoveredEdgeId NOTIFY viewChanged)
    Q_PROPERTY(bool draftOnly READ draftOnly WRITE setDraftOnly NOTIFY viewChanged)
    Q_PROPERTY(bool drawGuides READ drawGuides WRITE setDrawGuides NOTIFY viewChanged)
    Q_PROPERTY(bool draftShowsNewCardGhost READ draftShowsNewCardGhost WRITE setDraftShowsNewCardGhost NOTIFY draftChanged)
    Q_PROPERTY(bool draftActive READ draftActive WRITE setDraftActive NOTIFY draftChanged)
    Q_PROPERTY(double draftFromX READ draftFromX WRITE setDraftFromX NOTIFY draftChanged)
    Q_PROPERTY(double draftFromY READ draftFromY WRITE setDraftFromY NOTIFY draftChanged)
    Q_PROPERTY(QString draftFromSide READ draftFromSide WRITE setDraftFromSide NOTIFY draftChanged)
    Q_PROPERTY(double draftToX READ draftToX WRITE setDraftToX NOTIFY draftChanged)
    Q_PROPERTY(double draftToY READ draftToY WRITE setDraftToY NOTIFY draftChanged)
    Q_PROPERTY(QString draftToSide READ draftToSide WRITE setDraftToSide NOTIFY draftChanged)

public:
    explicit EdgeCanvasItem(QQuickItem *parent = nullptr);

    QObject *canvasBackend() const;
    void setCanvasBackend(QObject *obj);

    QObject *canvasTheme() const;
    void setCanvasTheme(QObject *obj);

    double panX() const { return m_panX; }
    void setPanX(double v);

    double panY() const { return m_panY; }
    void setPanY(double v);

    double zoom() const { return m_zoom; }
    void setZoom(double v);

    QColor accentColor() const { return m_accentColor; }
    void setAccentColor(const QColor &c);

    QColor defaultStrokeColor() const { return m_defaultStrokeColor; }
    void setDefaultStrokeColor(const QColor &c);

    QColor labelBgColor() const { return m_labelBgColor; }
    void setLabelBgColor(const QColor &c);

    QColor labelBorderColor() const { return m_labelBorderColor; }
    void setLabelBorderColor(const QColor &c);

    QColor labelTextColor() const { return m_labelTextColor; }
    void setLabelTextColor(const QColor &c);

    QString hoveredEdgeId() const { return m_hoveredEdgeId; }
    void setHoveredEdgeId(const QString &id);

    bool draftOnly() const { return m_draftOnly; }
    void setDraftOnly(bool v);

    bool drawGuides() const { return m_drawGuides; }
    void setDrawGuides(bool v);

    bool draftShowsNewCardGhost() const { return m_draftShowsNewCardGhost; }
    void setDraftShowsNewCardGhost(bool v);

    bool draftActive() const { return m_draftActive; }
    void setDraftActive(bool v);

    double draftFromX() const { return m_draftFromX; }
    void setDraftFromX(double v);

    double draftFromY() const { return m_draftFromY; }
    void setDraftFromY(double v);

    QString draftFromSide() const { return m_draftFromSide; }
    void setDraftFromSide(const QString &s);

    double draftToX() const { return m_draftToX; }
    void setDraftToX(double v);

    double draftToY() const { return m_draftToY; }
    void setDraftToY(double v);

    QString draftToSide() const { return m_draftToSide; }
    void setDraftToSide(const QString &s);

    void paint(QPainter *painter) override;

signals:
    void backendChanged();
    void viewChanged();
    void draftChanged();

private:
    Backend *m_backend = nullptr;
    Theme *m_theme = nullptr;
    double m_panX = 0.0;
    double m_panY = 0.0;
    double m_zoom = 1.0;
    QColor m_accentColor = QColor("#FFD60A");
    QColor m_defaultStrokeColor = QColor("#787886");
    QColor m_labelBgColor = QColor("#18181c");
    QColor m_labelBorderColor = QColor("#383842");
    QColor m_labelTextColor = QColor("#e8e8ee");
    QString m_hoveredEdgeId;
    bool m_draftOnly = false;
    bool m_drawGuides = false;
    bool m_draftShowsNewCardGhost = false;

    bool m_draftActive = false;
    double m_draftFromX = 0.0;
    double m_draftFromY = 0.0;
    QString m_draftFromSide = "right";
    double m_draftToX = 0.0;
    double m_draftToY = 0.0;
    QString m_draftToSide;
};
