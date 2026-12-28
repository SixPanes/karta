#include "canvasdocument.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QLineF>
#include <QRegularExpression>
#include <QSet>
#include <QUuid>
#include <algorithm>
#include <cmath>

namespace {

const QStringList kNodeTypes = {"text", "file", "link", "group"};
const QStringList kSides = {"top", "right", "bottom", "left"};
const QStringList kEnds = {"none", "arrow"};
const QStringList kBackgroundStyles = {"cover", "ratio", "repeat"};

bool isValidCanvasColor(const QString &color) {
    static const QStringList kPresetColors = {"1", "2", "3", "4", "5", "6"};
    if (kPresetColors.contains(color))
        return true;
    static const QRegularExpression kHexColor(QStringLiteral(R"(^#[0-9A-Fa-f]{6}\z)"));
    return kHexColor.match(color).hasMatch();
}

QPointF sideNormal(const QString &side) {
    if (side == "top")
        return {0, -1};
    if (side == "right")
        return {1, 0};
    if (side == "bottom")
        return {0, 1};
    if (side == "left")
        return {-1, 0};
    return {0, 0};
}

QString autoSideBetween(const CanvasNode &from, const CanvasNode &to) {
    const QPointF a = from.rect().center();
    const QPointF b = to.rect().center();
    const double dx = b.x() - a.x();
    const double dy = b.y() - a.y();
    if (std::abs(dx) >= std::abs(dy))
        return dx >= 0 ? "right" : "left";
    return dy >= 0 ? "bottom" : "top";
}

double pointToSegmentDist(const QPointF &p, const QPointF &a, const QPointF &b) {
    const QPointF ab = b - a;
    const double len2 = ab.x() * ab.x() + ab.y() * ab.y();
    if (len2 <= 1e-6)
        return QLineF(p, a).length();
    const double t = std::clamp(((p.x() - a.x()) * ab.x() + (p.y() - a.y()) * ab.y()) / len2, 0.0, 1.0);
    const QPointF proj(a.x() + t * ab.x(), a.y() + t * ab.y());
    return QLineF(p, proj).length();
}

} // namespace

QPointF CanvasNode::portPoint(const QString &side) const {
    if (side == "top")
        return {x + width * 0.5, y};
    if (side == "right")
        return {x + width, y + height * 0.5};
    if (side == "bottom")
        return {x + width * 0.5, y + height};
    if (side == "left")
        return {x, y + height * 0.5};
    return {x + width * 0.5, y + height * 0.5};
}

QString CanvasNode::nearestSide(const QPointF &point) const {
    QString best = "right";
    double bestDist = 1e18;
    for (const QString &s : kSides) {
        const double d = QLineF(point, portPoint(s)).length();
        if (d < bestDist) {
            bestDist = d;
            best = s;
        }
    }
    return best;
}

QString CanvasDocument::generateId() {
    return QUuid::createUuid().toString(QUuid::Id128).left(16);
}

QColor CanvasDocument::resolveColor(const QString &colorValue, const QColor &fallback) {
    if (colorValue == "1")
        return QColor("#fb464c");
    if (colorValue == "2")
        return QColor("#e9973f");
    if (colorValue == "3")
        return QColor("#e0de71");
    if (colorValue == "4")
        return QColor("#44cf6e");
    if (colorValue == "5")
        return QColor("#53dfdd");
    if (colorValue == "6")
        return QColor("#a882ff");
    if (colorValue.startsWith('#')) {
        const QColor c(colorValue);
        if (c.isValid())
            return c;
    }
    return fallback;
}

bool CanvasDocument::fromJson(const QByteArray &data, CanvasSnapshot *out, QString *errorMessage) {
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorMessage)
            *errorMessage = parseError.error != QJsonParseError::NoError
                                ? parseError.errorString()
                                : QStringLiteral("Root JSON value must be an object");
        return false;
    }

    const QJsonObject root = doc.object();
    CanvasSnapshot snap;

    for (auto it = root.begin(); it != root.end(); ++it) {
        if (it.key() != "nodes" && it.key() != "edges")
            snap.extraRoot.insert(it.key(), it.value());
    }

    if (root.contains("nodes") && !root.value("nodes").isArray()) {
        if (errorMessage)
            *errorMessage = QStringLiteral("'nodes' must be an array");
        return false;
    }
    const QJsonArray nodesArr = root.value("nodes").toArray();
    for (qsizetype i = 0; i < nodesArr.size(); ++i) {
        const QJsonValue val = nodesArr.at(i);
        if (!val.isObject()) {
            if (errorMessage)
                *errorMessage = QStringLiteral("nodes[%1] must be an object").arg(i);
            return false;
        }
        const QJsonObject obj = val.toObject();
        CanvasNode node;
        node.id = obj.value("id").toString();
        if (node.id.isEmpty())
            node.id = generateId();
        node.type = obj.value("type").toString("text");
        node.x = obj.value("x").toDouble();
        node.y = obj.value("y").toDouble();
        const double rawW = obj.value("width").toDouble(260);
        const double rawH = obj.value("height").toDouble(140);
        node.width = rawW > 0.0 ? rawW : 260.0;
        node.height = rawH > 0.0 ? rawH : 140.0;
        node.color = obj.value("color").toString();
        node.text = obj.value("text").toString();
        node.file = obj.value("file").toString();
        node.subpath = obj.value("subpath").toString();
        node.url = obj.value("url").toString();
        node.label = obj.value("label").toString();
        node.background = obj.value("background").toString();
        node.backgroundStyle = obj.value("backgroundStyle").toString();

        static const QSet<QString> knownNodeKeys = {
            "id", "type", "x", "y", "width", "height", "color",
            "text", "file", "subpath", "url", "label", "background", "backgroundStyle"
        };
        for (auto it = obj.begin(); it != obj.end(); ++it) {
            if (!knownNodeKeys.contains(it.key()))
                node.extra.insert(it.key(), it.value());
        }
        snap.nodes.append(node);
    }

    if (root.contains("edges") && !root.value("edges").isArray()) {
        if (errorMessage)
            *errorMessage = QStringLiteral("'edges' must be an array");
        return false;
    }
    const QJsonArray edgesArr = root.value("edges").toArray();
    for (qsizetype i = 0; i < edgesArr.size(); ++i) {
        const QJsonValue val = edgesArr.at(i);
        if (!val.isObject()) {
            if (errorMessage)
                *errorMessage = QStringLiteral("edges[%1] must be an object").arg(i);
            return false;
        }
        const QJsonObject obj = val.toObject();
        CanvasEdge edge;
        edge.id = obj.value("id").toString();
        if (edge.id.isEmpty())
            edge.id = generateId();
        edge.fromNode = obj.value("fromNode").toString();
        edge.fromSide = obj.value("fromSide").toString();
        edge.fromEnd = obj.value("fromEnd").toString();
        edge.toNode = obj.value("toNode").toString();
        edge.toSide = obj.value("toSide").toString();
        edge.toEnd = obj.value("toEnd").toString();
        edge.color = obj.value("color").toString();
        edge.label = obj.value("label").toString();

        static const QSet<QString> knownEdgeKeys = {
            "id", "fromNode", "fromSide", "fromEnd", "toNode", "toSide", "toEnd", "color", "label"
        };
        for (auto it = obj.begin(); it != obj.end(); ++it) {
            if (!knownEdgeKeys.contains(it.key()))
                edge.extra.insert(it.key(), it.value());
        }
        snap.edges.append(edge);
    }

    if (out)
        *out = snap;
    return true;
}

QByteArray CanvasDocument::toJson(const CanvasSnapshot &snapshot) {
    QJsonObject root = snapshot.extraRoot;

    // Keep group nodes at the start of the array so they render behind cards
    // in Obsidian and match the `canvas` CLI z-index convention.
    QList<CanvasNode> orderedNodes;
    orderedNodes.reserve(snapshot.nodes.size());
    for (const CanvasNode &n : snapshot.nodes) {
        if (n.type == "group")
            orderedNodes.append(n);
    }
    for (const CanvasNode &n : snapshot.nodes) {
        if (n.type != "group")
            orderedNodes.append(n);
    }

    QJsonArray nodesArr;
    for (const CanvasNode &n : orderedNodes) {
        QJsonObject obj = n.extra;
        obj.insert("id", n.id);
        obj.insert("type", n.type);
        obj.insert("x", std::round(n.x));
        obj.insert("y", std::round(n.y));
        obj.insert("width", std::round(n.width));
        obj.insert("height", std::round(n.height));
        if (!n.color.isEmpty())
            obj.insert("color", n.color);

        if (n.type == "text") {
            obj.insert("text", n.text);
        } else if (n.type == "file") {
            obj.insert("file", n.file);
            if (!n.subpath.isEmpty())
                obj.insert("subpath", n.subpath);
        } else if (n.type == "link") {
            obj.insert("url", n.url);
        } else if (n.type == "group") {
            if (!n.label.isEmpty())
                obj.insert("label", n.label);
            if (!n.background.isEmpty())
                obj.insert("background", n.background);
            if (!n.backgroundStyle.isEmpty())
                obj.insert("backgroundStyle", n.backgroundStyle);
        }
        nodesArr.append(obj);
    }

    QJsonArray edgesArr;
    for (const CanvasEdge &e : snapshot.edges) {
        QJsonObject obj = e.extra;
        obj.insert("id", e.id);
        obj.insert("fromNode", e.fromNode);
        if (!e.fromSide.isEmpty())
            obj.insert("fromSide", e.fromSide);
        if (!e.fromEnd.isEmpty())
            obj.insert("fromEnd", e.fromEnd);
        obj.insert("toNode", e.toNode);
        if (!e.toSide.isEmpty())
            obj.insert("toSide", e.toSide);
        if (!e.toEnd.isEmpty())
            obj.insert("toEnd", e.toEnd);
        if (!e.color.isEmpty())
            obj.insert("color", e.color);
        if (!e.label.isEmpty())
            obj.insert("label", e.label);
        edgesArr.append(obj);
    }

    root.insert("nodes", nodesArr);
    root.insert("edges", edgesArr);
    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}

ValidationResult CanvasDocument::validate(const QByteArray &data) {
    ValidationResult res;
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        res.errors << QString("Invalid JSON: %1").arg(parseError.errorString());
        return res;
    }
    if (!doc.isObject()) {
        res.errors << QStringLiteral("Root value must be a JSON object");
        return res;
    }

    const QJsonObject root = doc.object();
    QSet<QString> nodeIds;

    if (root.contains("nodes")) {
        if (!root.value("nodes").isArray()) {
            res.errors << QStringLiteral("'nodes' must be an array");
        } else {
            const QJsonArray nodes = root.value("nodes").toArray();
            res.nodeCount = nodes.size();
            for (int i = 0; i < nodes.size(); ++i) {
                if (!nodes[i].isObject()) {
                    res.errors << QString("nodes[%1] must be an object").arg(i);
                    continue;
                }
                const QJsonObject n = nodes[i].toObject();
                const QString id = n.value("id").toString();
                if (id.isEmpty())
                    res.errors << QString("nodes[%1] missing string 'id'").arg(i);
                else if (nodeIds.contains(id))
                    res.errors << QString("Duplicate node id '%1'").arg(id);
                else
                    nodeIds.insert(id);

                const QString type = n.value("type").toString();
                if (!kNodeTypes.contains(type))
                    res.errors << QString("nodes[%1] has invalid type '%2'").arg(i).arg(type);

                for (const char *numKey : {"x", "y", "width", "height"}) {
                    const QJsonValue v = n.value(numKey);
                    if (!v.isDouble()) {
                        res.errors << QString("nodes[%1] missing numeric '%2'").arg(i).arg(numKey);
                    } else {
                        const double d = v.toDouble();
                        if (!std::isfinite(d) || std::floor(d) != d)
                            res.errors << QString("nodes[%1] '%2' must be an integer").arg(i).arg(numKey);
                    }
                }
                if (n.value("width").toDouble() <= 0 || n.value("height").toDouble() <= 0)
                    res.errors << QString("nodes[%1] width and height must be positive").arg(i);

                if (n.contains("color")) {
                    const QJsonValue colorVal = n.value("color");
                    if (!colorVal.isString() || !isValidCanvasColor(colorVal.toString()))
                        res.errors << QString("nodes[%1] has invalid color '%2'").arg(i).arg(colorVal.toVariant().toString());
                }

                if (type == "group" && n.contains("backgroundStyle")) {
                    const QJsonValue styleVal = n.value("backgroundStyle");
                    if (!styleVal.isString() || !kBackgroundStyles.contains(styleVal.toString()))
                        res.errors << QString("nodes[%1] has invalid backgroundStyle '%2'").arg(i).arg(styleVal.toVariant().toString());
                }

                if (type == "text" && !n.value("text").isString())
                    res.errors << QString("nodes[%1] (text) missing string 'text'").arg(i);
                if (type == "file" && !n.value("file").isString())
                    res.errors << QString("nodes[%1] (file) missing string 'file'").arg(i);
                if (type == "link" && !n.value("url").isString())
                    res.errors << QString("nodes[%1] (link) missing string 'url'").arg(i);
            }
        }
    }

    if (root.contains("edges")) {
        if (!root.value("edges").isArray()) {
            res.errors << QStringLiteral("'edges' must be an array");
        } else {
            const QJsonArray edges = root.value("edges").toArray();
            res.edgeCount = edges.size();
            QSet<QString> edgeIds;
            for (int i = 0; i < edges.size(); ++i) {
                if (!edges[i].isObject()) {
                    res.errors << QString("edges[%1] must be an object").arg(i);
                    continue;
                }
                const QJsonObject e = edges[i].toObject();
                const QString id = e.value("id").toString();
                if (id.isEmpty())
                    res.errors << QString("edges[%1] missing string 'id'").arg(i);
                else if (edgeIds.contains(id))
                    res.errors << QString("Duplicate edge id '%1'").arg(id);
                else
                    edgeIds.insert(id);

                const QString fromNode = e.value("fromNode").toString();
                const QString toNode = e.value("toNode").toString();
                if (fromNode.isEmpty() || !nodeIds.contains(fromNode))
                    res.errors << QString("edges[%1] references unknown fromNode '%2'").arg(i).arg(fromNode);
                if (toNode.isEmpty() || !nodeIds.contains(toNode))
                    res.errors << QString("edges[%1] references unknown toNode '%2'").arg(i).arg(toNode);

                const QString fromSide = e.value("fromSide").toString();
                if (!fromSide.isEmpty() && !kSides.contains(fromSide))
                    res.errors << QString("edges[%1] invalid fromSide '%2'").arg(i).arg(fromSide);
                const QString toSide = e.value("toSide").toString();
                if (!toSide.isEmpty() && !kSides.contains(toSide))
                    res.errors << QString("edges[%1] invalid toSide '%2'").arg(i).arg(toSide);

                const QString fromEnd = e.value("fromEnd").toString();
                if (!fromEnd.isEmpty() && !kEnds.contains(fromEnd))
                    res.errors << QString("edges[%1] invalid fromEnd '%2'").arg(i).arg(fromEnd);
                const QString toEnd = e.value("toEnd").toString();
                if (!toEnd.isEmpty() && !kEnds.contains(toEnd))
                    res.errors << QString("edges[%1] invalid toEnd '%2'").arg(i).arg(toEnd);

                if (e.contains("color")) {
                    const QJsonValue colorVal = e.value("color");
                    if (!colorVal.isString() || !isValidCanvasColor(colorVal.toString()))
                        res.errors << QString("edges[%1] has invalid color '%2'").arg(i).arg(colorVal.toVariant().toString());
                }
            }
        }
    }

    res.valid = res.errors.isEmpty();
    return res;
}

QJsonObject CanvasDocument::stats(const QByteArray &data) {
    CanvasSnapshot snap;
    if (!fromJson(data, &snap))
        return {};
    int textCount = 0, fileCount = 0, linkCount = 0, groupCount = 0;
    for (const CanvasNode &n : snap.nodes) {
        if (n.type == "text") ++textCount;
        else if (n.type == "file") ++fileCount;
        else if (n.type == "link") ++linkCount;
        else if (n.type == "group") ++groupCount;
    }
    return {
        {"nodes", snap.nodes.size()},
        {"edges", snap.edges.size()},
        {"text", textCount},
        {"file", fileCount},
        {"link", linkCount},
        {"group", groupCount},
    };
}

void CanvasDocument::resolveEdgeEndpoints(const CanvasEdge &edge, const CanvasNode &from, const CanvasNode &to,
                                            QPointF *p0, QPointF *c1, QPointF *c2, QPointF *p3,
                                            QString *effectiveFromSide, QString *effectiveToSide) {
    const QString fSide = edge.fromSide.isEmpty() ? autoSideBetween(from, to) : edge.fromSide;
    const QString tSide = edge.toSide.isEmpty() ? autoSideBetween(to, from) : edge.toSide;

    const QPointF start = from.portPoint(fSide);
    const QPointF end = to.portPoint(tSide);
    const double dist = QLineF(start, end).length();
    const double offset = std::clamp(dist * 0.4, 36.0, 160.0);

    if (p0) *p0 = start;
    if (p3) *p3 = end;
    if (c1) *c1 = start + sideNormal(fSide) * offset;
    if (c2) *c2 = end + sideNormal(tSide) * offset;
    if (effectiveFromSide) *effectiveFromSide = fSide;
    if (effectiveToSide) *effectiveToSide = tSide;
}

QPointF CanvasDocument::cubicPoint(const QPointF &p0, const QPointF &c1, const QPointF &c2, const QPointF &p3,
                                     double t) {
    const double u = 1.0 - t;
    return u * u * u * p0 + 3.0 * u * u * t * c1 + 3.0 * u * t * t * c2 + t * t * t * p3;
}

double CanvasDocument::distanceToEdge(const CanvasEdge &edge, const CanvasNode &from, const CanvasNode &to,
                                        const QPointF &point) {
    QPointF p0, c1, c2, p3;
    resolveEdgeEndpoints(edge, from, to, &p0, &c1, &c2, &p3);
    constexpr int kSteps = 24;
    QPointF prev = p0;
    double best = 1e18;
    for (int i = 1; i <= kSteps; ++i) {
        const QPointF cur = cubicPoint(p0, c1, c2, p3, static_cast<double>(i) / kSteps);
        best = std::min(best, pointToSegmentDist(point, prev, cur));
        prev = cur;
    }
    return best;
}
