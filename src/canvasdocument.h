#pragma once

#include <QByteArray>
#include <QColor>
#include <QJsonObject>
#include <QList>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QStringList>

struct CanvasNode {
    QString id;
    QString type = "text"; // text | file | link | group
    double x = 0;
    double y = 0;
    double width = 260;
    double height = 140;
    QString color; // "", "1".."6", or "#RRGGBB"

    // Type-specific fields
    QString text;            // type == "text"
    QString file;            // type == "file"
    QString subpath;         // type == "file"
    QString url;             // type == "link"
    QString label;           // type == "group"
    QString background;      // type == "group"
    QString backgroundStyle; // type == "group"

    // Preserves unknown fields when round-tripping existing .canvas files.
    QJsonObject extra;

    QRectF rect() const { return QRectF(x, y, width, height); }
    QPointF portPoint(const QString &side) const;
    QString nearestSide(const QPointF &point) const;
};

struct CanvasEdge {
    QString id;
    QString fromNode;
    QString fromSide; // top | right | bottom | left | ""
    QString fromEnd;  // none | arrow | ""
    QString toNode;
    QString toSide;   // top | right | bottom | left | ""
    QString toEnd;    // none | arrow | "" (defaults to arrow in JSON Canvas)
    QString color;
    QString label;

    QJsonObject extra;
};

struct CanvasSnapshot {
    QList<CanvasNode> nodes;
    QList<CanvasEdge> edges;
    QJsonObject extraRoot;
};

struct ValidationResult {
    bool valid = false;
    QStringList errors;
    int nodeCount = 0;
    int edgeCount = 0;
};

class CanvasDocument {
public:
    static QString generateId();
    static QColor resolveColor(const QString &colorValue, const QColor &fallback);

    static bool fromJson(const QByteArray &data, CanvasSnapshot *out, QString *errorMessage = nullptr);
    static QByteArray toJson(const CanvasSnapshot &snapshot);

    static ValidationResult validate(const QByteArray &data);
    static QJsonObject stats(const QByteArray &data);

    // Geometry helpers for edges (cubic Bezier between node ports).
    static void resolveEdgeEndpoints(const CanvasEdge &edge, const CanvasNode &from, const CanvasNode &to,
                                     QPointF *p0, QPointF *c1, QPointF *c2, QPointF *p3,
                                     QString *effectiveFromSide = nullptr, QString *effectiveToSide = nullptr);
    static QPointF cubicPoint(const QPointF &p0, const QPointF &c1, const QPointF &c2, const QPointF &p3, double t);
    static double distanceToEdge(const CanvasEdge &edge, const CanvasNode &from, const CanvasNode &to,
                                 const QPointF &point);
};
