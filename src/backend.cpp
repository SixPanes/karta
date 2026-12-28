#include "backend.h"
#include "portalfilepicker.h"
#include "richcontent.h"

#include <QClipboard>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLineF>
#include <QMimeData>
#include <QRegularExpression>
#include <QSaveFile>
#include <QUrl>
#include <QUuid>
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <fcntl.h>
#include <functional>
#include <limits>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {
constexpr int kMaxHistory = 100;
constexpr double kGridSize = 20.0;
constexpr double kAlignTolerance = 6.0;

QString canonicalCanvasStateDir() {
    const QString override = qEnvironmentVariable("KARTA_STATE_DIR").trimmed();
    if (!override.isEmpty())
        return override;
    const QString xdgState = qEnvironmentVariable("XDG_STATE_HOME").trimmed();
    if (!xdgState.isEmpty() && QDir::isAbsolutePath(xdgState))
        return xdgState + QStringLiteral("/karta-cli");
    return QDir::homePath() + QStringLiteral("/.local/state/karta-cli");
}

QString canonicalKartaConfigDir() {
    const QString override = qEnvironmentVariable("KARTA_CONFIG_DIR").trimmed();
    if (!override.isEmpty())
        return override;
    const QString xdgConfig = qEnvironmentVariable("XDG_CONFIG_HOME").trimmed();
    if (!xdgConfig.isEmpty() && QDir::isAbsolutePath(xdgConfig))
        return xdgConfig + QStringLiteral("/karta");
    return QDir::homePath() + QStringLiteral("/.config/karta");
}

QString kartaClipsDataDir() {
    const QString xdgData = qEnvironmentVariable("XDG_DATA_HOME").trimmed();
    if (!xdgData.isEmpty() && QDir::isAbsolutePath(xdgData))
        return xdgData + QStringLiteral("/karta/clips");
    return QDir::homePath() + QStringLiteral("/.local/share/karta/clips");
}

QSize smartMediaCardSize(const QString &localPath) {
    const QString kind = RichContent::classifyFile(localPath);
    if (kind == QStringLiteral("image") || kind == QStringLiteral("gif")) {
        QImageReader reader(localPath);
        const QSize imgSize = reader.size();
        if (imgSize.isValid() && imgSize.width() > 0 && imgSize.height() > 0) {
            constexpr double maxW = 360.0;
            constexpr double maxH = 320.0;
            constexpr double minW = 140.0;
            constexpr double minH = 100.0;
            double w = imgSize.width();
            double h = imgSize.height();
            const double scaleDown = std::min(maxW / w, maxH / h);
            if (scaleDown < 1.0) {
                w *= scaleDown;
                h *= scaleDown;
            }
            if (w < minW && h < minH) {
                const double scaleUp = std::max(minW / w, minH / h);
                w = std::min(maxW, w * scaleUp);
                h = std::min(maxH, h * scaleUp);
            }
            return QSize(std::clamp(static_cast<int>(std::round(w)), 140, 360),
                         std::clamp(static_cast<int>(std::round(h)), 100, 320));
        }
        return QSize(280, 180);
    }
    if (kind == QStringLiteral("video"))
        return QSize(360, 240);
    if (kind == QStringLiteral("audio"))
        return QSize(300, 100);
    return QSize(280, 180);
}

QString trustedCanvasStorePath() {
    return canonicalKartaConfigDir() + QStringLiteral("/trusted.json");
}

QString canonicalCanvasLockPath(const QString &path) {
    QString resolved = QFileInfo(path).canonicalFilePath();
    if (resolved.isEmpty())
        resolved = QFileInfo(path).absoluteFilePath();
    const QByteArray digest =
        QCryptographicHash::hash(resolved.toUtf8(), QCryptographicHash::Sha256).toHex().left(16);
    return canonicalCanvasStateDir() + QLatin1Char('/') + QString::fromLatin1(digest) + QStringLiteral(".lock");
}

class NonBlockingCanvasLock {
public:
    explicit NonBlockingCanvasLock(const QString &canvasPath) {
        const QString dirPath = canonicalCanvasStateDir();
        QDir().mkpath(dirPath);
        const QByteArray dirUtf8 = QFile::encodeName(dirPath);
        ::chmod(dirUtf8.constData(), 0700);

        const QString lockPath = canonicalCanvasLockPath(canvasPath);
        const QByteArray lockUtf8 = QFile::encodeName(lockPath);
        m_fd = ::open(lockUtf8.constData(), O_CREAT | O_RDWR, 0600);
        if (m_fd < 0)
            return;
        ::fchmod(m_fd, 0600);
        if (::flock(m_fd, LOCK_EX | LOCK_NB) == 0) {
            m_locked = true;
        } else {
            m_busy = (errno == EWOULDBLOCK || errno == EAGAIN);
            ::close(m_fd);
            m_fd = -1;
        }
    }

    ~NonBlockingCanvasLock() {
        if (m_fd >= 0) {
            if (m_locked)
                ::flock(m_fd, LOCK_UN);
            ::close(m_fd);
        }
    }

    bool isLocked() const { return m_locked; }
    bool isBusy() const { return m_busy; }

private:
    int m_fd = -1;
    bool m_locked = false;
    bool m_busy = false;
};

double snapValue(double v) {
    return std::round(v / kGridSize) * kGridSize;
}

QString oppositeSide(const QString &side) {
    if (side == "left") return QStringLiteral("right");
    if (side == "right") return QStringLiteral("left");
    if (side == "top") return QStringLiteral("bottom");
    if (side == "bottom") return QStringLiteral("top");
    return QStringLiteral("left");
}

QString nodeTitle(const CanvasNode &n) {
    if (n.type == "group")
        return n.label.isEmpty() ? QStringLiteral("Group") : n.label;
    if (n.type == "link")
        return n.url;
    if (n.type == "file")
        return QFileInfo(n.file).fileName() + n.subpath;
    const QString trimmed = n.text.trimmed();
    const int nl = trimmed.indexOf('\n');
    QString firstLine = (nl >= 0 ? trimmed.left(nl) : trimmed).trimmed();
    while (firstLine.startsWith('#'))
        firstLine.remove(0, 1);
    firstLine = firstLine.trimmed();
    return firstLine.isEmpty() ? QStringLiteral("Empty card") : firstLine;
}

QString nodeSubtitle(const CanvasNode &n) {
    if (n.type == "file")
        return n.file;
    if (n.type == "link")
        return QStringLiteral("Link");
    if (n.type == "group")
        return QStringLiteral("Group");
    const QString trimmed = n.text.trimmed();
    const int nl = trimmed.indexOf('\n');
    return nl >= 0 ? trimmed.mid(nl + 1).trimmed().left(80) : QString();
}

QVariantMap makeGuide(const QString &orientation, double pos, double start, double end) {
    return {
        {"orientation", orientation},
        {"pos", pos},
        {"start", std::min(start, end) - 24.0},
        {"end", std::max(start, end) + 24.0},
    };
}

int scoreFieldMatch(const QString &haystackLower, const QString &needleLower) {
    if (haystackLower.isEmpty() || needleLower.isEmpty())
        return 0;
    if (haystackLower == needleLower)
        return 140;
    if (haystackLower.startsWith(needleLower))
        return 110;

    const int pos = haystackLower.indexOf(needleLower);
    if (pos >= 0) {
        const bool boundary = (pos == 0) || !haystackLower.at(pos - 1).isLetterOrNumber();
        return 85 + (boundary ? 12 : 0) - std::min(30, pos / 2);
    }

    // Fuzzy subsequence match
    int hi = 0;
    int firstMatch = -1;
    int lastMatch = -1;
    int prevMatch = -2;
    int consecutive = 0;
    int boundaryHits = 0;
    for (int ni = 0; ni < needleLower.size(); ++ni) {
        const QChar target = needleLower.at(ni);
        int found = -1;
        while (hi < haystackLower.size()) {
            if (haystackLower.at(hi) == target) {
                found = hi;
                ++hi;
                break;
            }
            ++hi;
        }
        if (found < 0)
            return 0;
        if (firstMatch < 0)
            firstMatch = found;
        lastMatch = found;
        if (found == prevMatch + 1)
            ++consecutive;
        if (found == 0 || !haystackLower.at(found - 1).isLetterOrNumber())
            ++boundaryHits;
        prevMatch = found;
    }

    const int gap = std::max(0, lastMatch - firstMatch - static_cast<int>(needleLower.size()) + 1);
    const int score = 20 + std::min(25, consecutive * 4) + std::min(15, boundaryHits * 5) - std::min(15, gap / 3);
    return std::max(10, score);
}

int scoreNodeForQuery(const CanvasNode &n, const QString &qLower, const QStringList &tokens) {
    const QString title = nodeTitle(n).toLower();
    const QString label = n.label.toLower();
    const QString file = (n.file + n.subpath).toLower();
    const QString url = n.url.toLower();
    const QString id = n.id.toLower();
    const QString text = n.text.toLower();

    auto bestSingleScore = [&](const QString &tok) -> int {
        int best = scoreFieldMatch(title, tok) * 3;
        best = std::max(best, scoreFieldMatch(label, tok) * 2);
        best = std::max(best, scoreFieldMatch(file, tok) * 2);
        best = std::max(best, scoreFieldMatch(url, tok) * 2);
        best = std::max(best, scoreFieldMatch(id, tok) * 2);
        best = std::max(best, scoreFieldMatch(text, tok));
        return best;
    };

    if (tokens.size() <= 1)
        return bestSingleScore(qLower);

    int total = 0;
    for (const QString &tok : tokens) {
        const int s = bestSingleScore(tok);
        if (s == 0)
            return 0;
        total += s;
    }
    const int phraseBonus = bestSingleScore(qLower);
    return total + phraseBonus;
}

} // namespace

NodeModel::NodeModel(Backend *backend) : QAbstractListModel(backend), m_backend(backend) {}

int NodeModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : m_backend->nodes().size();
}

QVariant NodeModel::data(const QModelIndex &index, int role) const {
    const auto &nodes = m_backend->nodes();
    if (!index.isValid() || index.row() < 0 || index.row() >= nodes.size())
        return {};
    const CanvasNode &n = nodes.at(index.row());
    switch (role) {
    case IdRole: return n.id;
    case TypeRole: return n.type;
    case XRole: return n.x;
    case YRole: return n.y;
    case WidthRole: return n.width;
    case HeightRole: return n.height;
    case ColorRole: return n.color;
    case ResolvedColorRole: return n.color.isEmpty() ? QString() : CanvasDocument::resolveColor(n.color, QColor()).name();
    case TextRole: return n.text;
    case FileRole: return n.file;
    case SubpathRole: return n.subpath;
    case UrlRole: return n.url;
    case LabelRole: return n.label;
    case BackgroundRole: return n.background;
    case BackgroundStyleRole: return n.backgroundStyle;
    case ShortIdRole: return n.id.left(6);
    case SelectedRole: return m_backend->isNodeSelected(n.id);
    case ZOrderRole: return n.type == "group" ? index.row() : 1000 + index.row();
    }
    return {};
}

QHash<int, QByteArray> NodeModel::roleNames() const {
    return {
        {IdRole, "nodeId"},
        {TypeRole, "nodeType"},
        {XRole, "nodeX"},
        {YRole, "nodeY"},
        {WidthRole, "nodeWidth"},
        {HeightRole, "nodeHeight"},
        {ColorRole, "nodeColor"},
        {ResolvedColorRole, "resolvedColor"},
        {TextRole, "nodeText"},
        {FileRole, "nodeFile"},
        {SubpathRole, "nodeSubpath"},
        {UrlRole, "nodeUrl"},
        {LabelRole, "nodeLabel"},
        {BackgroundRole, "nodeBackground"},
        {BackgroundStyleRole, "nodeBackgroundStyle"},
        {ShortIdRole, "shortId"},
        {SelectedRole, "isSelected"},
        {ZOrderRole, "zOrder"},
    };
}

void NodeModel::notifyReset() {
    beginResetModel();
    endResetModel();
}

void NodeModel::notifyNodeChanged(int row, const QList<int> &roles) {
    if (row < 0 || row >= rowCount())
        return;
    const QModelIndex idx = index(row);
    emit dataChanged(idx, idx, roles);
}

void NodeModel::beginInsert(int row) {
    beginInsertRows(QModelIndex(), row, row);
}

void NodeModel::endInsert() {
    endInsertRows();
}

void NodeModel::beginRemove(int row) {
    beginRemoveRows(QModelIndex(), row, row);
}

void NodeModel::endRemove() {
    endRemoveRows();
}

Backend::Backend(std::unique_ptr<FilePicker> picker, QObject *parent)
    : QObject(parent),
      m_picker(picker ? std::move(picker) : std::make_unique<PortalFilePicker>(this)),
      m_nodeModel(this) {
    m_history.append(m_snapshot);

    m_fileReloadDebounce.setSingleShot(true);
    m_fileReloadDebounce.setInterval(120);
    connect(&m_fileWatcher, &QFileSystemWatcher::fileChanged, this, [this] { m_fileReloadDebounce.start(); });
    connect(&m_fileWatcher, &QFileSystemWatcher::directoryChanged, this, [this] { m_fileReloadDebounce.start(); });
    connect(&m_fileReloadDebounce, &QTimer::timeout, this, &Backend::onWatchedFileChanged);

    m_autoSaveDebounce.setSingleShot(true);
    m_autoSaveDebounce.setInterval(400);
    connect(&m_autoSaveDebounce, &QTimer::timeout, this, &Backend::autoSaveIfBacked);

    m_linkedFileDebounce.setSingleShot(true);
    m_linkedFileDebounce.setInterval(150);
    connect(&m_linkedFileWatcher, &QFileSystemWatcher::fileChanged, this, [this] { m_linkedFileDebounce.start(); });
    connect(&m_linkedFileDebounce, &QTimer::timeout, this, &Backend::onLinkedFileChanged);
}

QString Backend::fileName() const {
    if (m_filePath.isEmpty())
        return tr("Untitled.canvas");
    return QFileInfo(m_filePath).fileName();
}

QString Backend::selectedEdgeId() const {
    return m_selectedEdges.size() == 1 ? *m_selectedEdges.begin() : QString();
}

QString Backend::selectedEdgeLabel() const {
    if (m_selectedEdges.size() != 1)
        return {};
    const CanvasEdge *e = findEdge(*m_selectedEdges.begin());
    return e ? e->label : QString();
}

QString Backend::selectedEdgeArrowStyle() const {
    if (m_selectedEdges.size() != 1)
        return QStringLiteral("→");
    const CanvasEdge *e = findEdge(*m_selectedEdges.begin());
    if (!e)
        return QStringLiteral("→");
    const bool fromArrow = (e->fromEnd == "arrow");
    const bool toArrow = (e->toEnd != "none");
    if (fromArrow && toArrow)
        return QStringLiteral("↔");
    if (!fromArrow && !toArrow)
        return QStringLiteral("—");
    if (fromArrow && !toArrow)
        return QStringLiteral("←");
    return QStringLiteral("→");
}

QString Backend::singleSelectedNodeId() const {
    return m_selectedNodes.size() == 1 ? *m_selectedNodes.begin() : QString();
}

QString Backend::singleSelectedNodeType() const {
    const QString id = singleSelectedNodeId();
    if (id.isEmpty())
        return {};
    const CanvasNode *n = findNode(id);
    return n ? n->type : QString();
}

QString Backend::singleSelectedShortId() const {
    const QString id = singleSelectedNodeId();
    return id.isEmpty() ? QString() : id.left(6);
}

QString Backend::selectedColor() const {
    if (m_selectedNodes.isEmpty() && m_selectedEdges.isEmpty())
        return {};
    bool first = true;
    QString common;
    for (const QString &id : m_selectedNodes) {
        const CanvasNode *n = findNode(id);
        if (!n)
            continue;
        if (first) {
            common = n->color;
            first = false;
        } else if (n->color != common) {
            return QStringLiteral("mixed");
        }
    }
    for (const QString &id : m_selectedEdges) {
        const CanvasEdge *e = findEdge(id);
        if (!e)
            continue;
        if (first) {
            common = e->color;
            first = false;
        } else if (e->color != common) {
            return QStringLiteral("mixed");
        }
    }
    return common;
}

void Backend::setSnapToGrid(bool snap) {
    if (m_snapToGrid == snap)
        return;
    m_snapToGrid = snap;
    emit snapChanged();
}

QVariantList Backend::minimapNodes() const {
    QVariantList out;
    out.reserve(m_snapshot.nodes.size());
    for (const CanvasNode &n : m_snapshot.nodes) {
        out.append(QVariantMap{
            {"x", n.x},
            {"y", n.y},
            {"width", n.width},
            {"height", n.height},
            {"color", n.color.isEmpty() ? QString() : CanvasDocument::resolveColor(n.color, QColor()).name()},
            {"isGroup", n.type == "group"},
            {"isSelected", m_selectedNodes.contains(n.id)},
        });
    }
    return out;
}

const CanvasNode *Backend::findNode(const QString &id) const {
    const int idx = indexOfNode(id);
    return idx >= 0 ? &m_snapshot.nodes.at(idx) : nullptr;
}

const CanvasEdge *Backend::findEdge(const QString &id) const {
    const int idx = indexOfEdge(id);
    return idx >= 0 ? &m_snapshot.edges.at(idx) : nullptr;
}

int Backend::indexOfNode(const QString &id) const {
    for (int i = 0; i < m_snapshot.nodes.size(); ++i) {
        if (m_snapshot.nodes.at(i).id == id)
            return i;
    }
    return -1;
}

int Backend::indexOfEdge(const QString &id) const {
    for (int i = 0; i < m_snapshot.edges.size(); ++i) {
        if (m_snapshot.edges.at(i).id == id)
            return i;
    }
    return -1;
}

void Backend::pushSnapshot() {
    if (m_historyIndex + 1 < m_history.size()) {
        if (m_savedHistoryIndex > m_historyIndex)
            m_savedHistoryIndex = -1;
        m_history.resize(m_historyIndex + 1);
    }
    m_history.append(m_snapshot);
    if (m_history.size() > kMaxHistory) {
        m_history.removeFirst();
        if (m_savedHistoryIndex > 0)
            --m_savedHistoryIndex;
        else
            m_savedHistoryIndex = -1;
    }
    m_historyIndex = m_history.size() - 1;
    setDirty(m_historyIndex != m_savedHistoryIndex);
    emit historyChanged();
    emit graphChanged();
    syncLinkedFileWatches();

    if (!m_filePath.isEmpty() && m_dirty && !m_autoSavePaused)
        m_autoSaveDebounce.start();
}

void Backend::setDirty(bool dirty) {
    if (m_dirty == dirty)
        return;
    m_dirty = dirty;
    emit dirtyChanged();
}

void Backend::setError(const QString &message) {
    m_lastError = message;
    emit errorChanged();
}

void Backend::clearError() {
    if (!m_lastError.isEmpty()) {
        m_lastError.clear();
        emit errorChanged();
    }
}

void Backend::clearGuides() {
    if (!m_activeGuides.isEmpty()) {
        m_activeGuides.clear();
        emit guidesChanged();
    }
}

QString Backend::startDirectory() const {
    if (!m_filePath.isEmpty())
        return QFileInfo(m_filePath).absolutePath();
    return QDir::homePath();
}

QString Backend::findObsidianVaultRoot() const {
    if (m_filePath.isEmpty())
        return {};
    QDir dir(startDirectory());
    while (true) {
        if (QFileInfo(dir.filePath(QStringLiteral(".obsidian"))).isDir())
            return dir.absolutePath();
        if (!dir.cdUp())
            break;
    }
    return {};
}

QString Backend::obsidianAttachmentFolder(const QString &vaultRoot) const {
    if (vaultRoot.isEmpty())
        return {};
    QFile f(QDir(vaultRoot).filePath(QStringLiteral(".obsidian/app.json")));
    if (!f.open(QIODevice::ReadOnly))
        return {};
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject())
        return {};
    return doc.object().value(QStringLiteral("attachmentFolderPath")).toString().trimmed();
}

QString Backend::defaultAttachmentDir() const {
    if (m_filePath.isEmpty())
        return kartaClipsDataDir();
    const QString vaultRoot = findObsidianVaultRoot();
    if (!vaultRoot.isEmpty()) {
        const QString attach = obsidianAttachmentFolder(vaultRoot);
        if (!attach.isEmpty()) {
            if (attach == QStringLiteral("./") || attach.startsWith(QStringLiteral("./")))
                return QDir(startDirectory()).filePath(attach);
            return QDir(vaultRoot).filePath(attach);
        }
    }
    return startDirectory();
}

QString Backend::makeRelativeIfUnderCanvas(const QString &path) const {
    if (m_filePath.isEmpty() || path.isEmpty())
        return path;
    const QDir baseDir(QFileInfo(m_filePath).absolutePath());
    const QString rel = baseDir.relativeFilePath(path);
    if (!rel.startsWith(".."))
        return rel;
    const QString vaultRoot = findObsidianVaultRoot();
    if (!vaultRoot.isEmpty()) {
        const QString vaultRel = QDir(vaultRoot).relativeFilePath(path);
        if (!vaultRel.startsWith(".."))
            return vaultRel;
    }
    return path;
}

bool Backend::isExternalFile(const QString &filePath) const {
    const QString resolved = resolveLocalFilePath(filePath);
    if (resolved.isEmpty() || !QFileInfo::exists(resolved))
        return false;
    QString canon = QFileInfo(resolved).canonicalFilePath();
    if (canon.isEmpty())
        canon = QFileInfo(resolved).absoluteFilePath();
    if (m_filePath.isEmpty())
        return true;
    const QDir canvasDir(startDirectory());
    if (!canvasDir.relativeFilePath(canon).startsWith(".."))
        return false;
    const QString vaultRoot = findObsidianVaultRoot();
    if (!vaultRoot.isEmpty() && !QDir(vaultRoot).relativeFilePath(canon).startsWith(".."))
        return false;
    return true;
}

namespace {
QByteArray fileSha256Hex(const QString &path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    QCryptographicHash hasher(QCryptographicHash::Sha256);
    while (!f.atEnd())
        hasher.addData(f.read(65536));
    return hasher.result().toHex();
}
} // namespace

int Backend::externalAssetCount() const {
    int count = 0;
    for (const CanvasNode &n : m_snapshot.nodes) {
        if (n.type == QLatin1String("file") && isExternalFile(n.file))
            ++count;
        else if (n.type == QLatin1String("group") && !n.background.isEmpty() && isExternalFile(n.background))
            ++count;
    }
    return count;
}

QString Backend::copyExternalFileToLocal(const QString &sourcePath, const QString &destDir, QString *outError) const {
    const QFileInfo srcInfo(sourcePath);
    if (!srcInfo.exists() || !srcInfo.isFile()) {
        if (outError)
            *outError = tr("Source file not found: %1").arg(sourcePath);
        return {};
    }

    if (!QDir().mkpath(destDir)) {
        if (outError)
            *outError = tr("Could not create folder: %1").arg(destDir);
        return {};
    }

    const QString base = srcInfo.completeBaseName();
    const QString suffix = srcInfo.suffix();
    const QByteArray srcHash = fileSha256Hex(sourcePath);

    QString destPath;
    for (int i = 1; i < 10000; ++i) {
        const QString name = (i == 1)
                                 ? srcInfo.fileName()
                                 : (suffix.isEmpty()
                                        ? QStringLiteral("%1-%2").arg(base).arg(i)
                                        : QStringLiteral("%1-%2.%3").arg(base).arg(i).arg(suffix));
        const QString candidate = QDir(destDir).filePath(name);
        if (!QFileInfo::exists(candidate)) {
            destPath = candidate;
            break;
        }
        if (!srcHash.isEmpty() && fileSha256Hex(candidate) == srcHash)
            return makeRelativeIfUnderCanvas(candidate);
    }

    if (destPath.isEmpty()) {
        if (outError)
            *outError = tr("Could not find an available filename in %1").arg(destDir);
        return {};
    }

    if (!QFile::copy(sourcePath, destPath)) {
        if (outError)
            *outError = tr("Could not copy %1").arg(srcInfo.fileName());
        return {};
    }

    return makeRelativeIfUnderCanvas(destPath);
}

bool Backend::collectNodeAsset(const QString &nodeId) {
    if (m_filePath.isEmpty()) {
        emit toastRequested(tr("Save the canvas first to collect assets"));
        return false;
    }

    const int row = indexOfNode(nodeId);
    if (row < 0)
        return false;

    CanvasNode &n = m_snapshot.nodes[row];
    const bool isFileNode = (n.type == QLatin1String("file"));
    const bool isGroupBg = (n.type == QLatin1String("group") && !n.background.isEmpty());
    if (!isFileNode && !isGroupBg)
        return false;

    const QString &rawRef = isFileNode ? n.file : n.background;
    if (!isExternalFile(rawRef))
        return false;

    const QString resolved = resolveLocalFilePath(rawRef);
    QString err;
    const QString relDest = copyExternalFileToLocal(resolved, defaultAttachmentDir(), &err);
    if (relDest.isEmpty()) {
        setError(err.isEmpty() ? tr("Could not collect asset") : err);
        return false;
    }

    if (isFileNode) {
        n.file = relDest;
        m_nodeModel.notifyNodeChanged(row, {NodeModel::FileRole});
    } else {
        n.background = relDest;
        m_nodeModel.notifyNodeChanged(row, {NodeModel::BackgroundRole});
    }
    pushSnapshot();
    emit toastRequested(tr("Collected %1").arg(QFileInfo(relDest).fileName()));
    return true;
}

int Backend::collectExternalAssets() {
    if (m_filePath.isEmpty()) {
        emit toastRequested(tr("Save the canvas first to collect assets"));
        return 0;
    }

    const QString destDir = defaultAttachmentDir();
    QHash<QString, QString> cache; // canonical source -> relative destination
    int collected = 0;
    int failed = 0;
    QString lastErr;

    for (int i = 0; i < m_snapshot.nodes.size(); ++i) {
        CanvasNode &n = m_snapshot.nodes[i];
        const bool isFileNode = (n.type == QLatin1String("file") && isExternalFile(n.file));
        const bool isGroupBg = (n.type == QLatin1String("group") && !n.background.isEmpty() && isExternalFile(n.background));
        if (!isFileNode && !isGroupBg)
            continue;

        const QString &rawRef = isFileNode ? n.file : n.background;
        const QString resolved = resolveLocalFilePath(rawRef);
        QString canon = QFileInfo(resolved).canonicalFilePath();
        if (canon.isEmpty())
            canon = QFileInfo(resolved).absoluteFilePath();

        QString relDest;
        if (cache.contains(canon)) {
            relDest = cache.value(canon);
        } else {
            QString err;
            relDest = copyExternalFileToLocal(resolved, destDir, &err);
            if (relDest.isEmpty()) {
                ++failed;
                lastErr = err;
                continue;
            }
            cache.insert(canon, relDest);
        }

        if (isFileNode) {
            n.file = relDest;
            m_nodeModel.notifyNodeChanged(i, {NodeModel::FileRole});
        } else {
            n.background = relDest;
            m_nodeModel.notifyNodeChanged(i, {NodeModel::BackgroundRole});
        }
        ++collected;
    }

    if (collected > 0)
        pushSnapshot();

    if (failed > 0) {
        setError(lastErr.isEmpty() ? tr("Failed to collect %1 asset(s)").arg(failed) : lastErr);
        if (collected > 0)
            emit toastRequested(tr("Collected %n asset(s) (%1 failed)", "", collected).arg(failed));
    } else if (collected > 0) {
        emit toastRequested(tr("Collected %n asset(s)", "", collected));
    }
    return collected;
}

void Backend::newCanvas() {
    m_autoSaveDebounce.stop();
    m_snapshot = CanvasSnapshot{};
    m_history.clear();
    m_history.append(m_snapshot);
    m_historyIndex = 0;
    m_savedHistoryIndex = 0;
    m_selectedNodes.clear();
    m_selectedEdges.clear();
    m_filePath.clear();
    m_lastDiskBytes.clear();
    m_sessionApprovedNodes.clear();
    m_canvasTrusted = false;
    m_trustPromptDismissed = false;
    clearGuides();
    watchActiveFile();
    syncLinkedFileWatches();
    m_nodeModel.notifyReset();
    setDirty(false);
    clearError();
    emit documentChanged();
    emit historyChanged();
    emit graphChanged();
    emit selectionChanged();
    emit trustChanged();
}

void Backend::openFile() {
    m_picker->openCanvas(tr("Open Canvas"), startDirectory(), [this](const QString &path, const QString &error) {
        if (!error.isEmpty()) {
            setError(error);
            setAutoSavePaused(false);
            return;
        }
        if (!path.isEmpty()) {
            if (!loadFromFile(path))
                setAutoSavePaused(false);
        } else {
            setAutoSavePaused(false);
        }
    });
}

bool Backend::loadFromFile(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        setError(tr("Could not open %1: %2").arg(path, file.errorString()));
        return false;
    }
    const QByteArray data = file.readAll();
    CanvasSnapshot loaded;
    QString parseError;
    if (!CanvasDocument::fromJson(data, &loaded, &parseError)) {
        setError(tr("Invalid canvas file %1: %2").arg(path, parseError));
        return false;
    }

    m_autoSaveDebounce.stop();
    m_snapshot = loaded;
    m_history.clear();
    m_history.append(m_snapshot);
    m_historyIndex = 0;
    m_savedHistoryIndex = 0;
    m_selectedNodes.clear();
    m_selectedEdges.clear();
    m_filePath = QFileInfo(path).absoluteFilePath();
    m_lastDiskBytes = data;
    m_autoSavePaused = false;
    m_sessionApprovedNodes.clear();
    m_trustPromptDismissed = false;
    refreshTrustState();
    clearGuides();
    watchActiveFile();
    syncLinkedFileWatches();
    m_nodeModel.notifyReset();
    setDirty(false);
    clearError();
    emit documentChanged();
    emit historyChanged();
    emit graphChanged();
    emit selectionChanged();
    emit trustChanged();
    return true;
}

void Backend::save() {
    if (m_filePath.isEmpty()) {
        saveAs();
        return;
    }
    if (saveToFile(m_filePath))
        emit toastRequested(tr("Saved"));
}

void Backend::saveAs() {
    const QString suggested = m_filePath.isEmpty() ? QStringLiteral("untitled.canvas") : QFileInfo(m_filePath).fileName();
    m_picker->saveCanvas(tr("Save Canvas"), startDirectory(), suggested,
                         [this](const QString &path, const QString &error) {
        if (!error.isEmpty()) {
            setError(error);
            return;
        }
        if (path.isEmpty())
            return;
        QString target = path;
        if (!target.endsWith(".canvas", Qt::CaseInsensitive))
            target += ".canvas";
        if (saveToFile(target))
            emit toastRequested(tr("Saved"));
    });
}

bool Backend::saveToFile(const QString &path) {
    m_autoSaveDebounce.stop();
    QString resolvedTarget = QFileInfo(path).canonicalFilePath();
    if (resolvedTarget.isEmpty())
        resolvedTarget = QFileInfo(path).absoluteFilePath();

    QString activeResolved = m_filePath.isEmpty() ? QString() : QFileInfo(m_filePath).canonicalFilePath();
    if (activeResolved.isEmpty())
        activeResolved = m_filePath;
    const bool savingActiveFile = (!m_filePath.isEmpty() && resolvedTarget == activeResolved);

    NonBlockingCanvasLock lock(resolvedTarget);
    if (!lock.isLocked()) {
        if (lock.isBusy()) {
            setError(tr("Another process is currently saving this file. Save paused."));
            emit saveConflictDetected();
            emit toastRequested(tr("File is busy — save paused"));
        } else {
            setError(tr("Could not acquire save lock for %1").arg(path));
        }
        return false;
    }

    if (savingActiveFile && !m_lastDiskBytes.isNull()) {
        QFile current(resolvedTarget);
        if (!current.open(QIODevice::ReadOnly)) {
            setError(tr("File changed or became unavailable on disk. Save paused to avoid overwriting external edits."));
            emit saveConflictDetected();
            emit toastRequested(tr("External changes detected — save paused"));
            return false;
        }
        const QByteArray diskBytes = current.readAll();
        if (diskBytes != m_lastDiskBytes) {
            setError(tr("File changed on disk. Save paused to avoid overwriting external edits."));
            emit saveConflictDetected();
            emit toastRequested(tr("External changes detected — save paused"));
            return false;
        }
    }

    QSaveFile file(resolvedTarget);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly)) {
        setError(tr("Could not save %1: %2").arg(path, file.errorString()));
        return false;
    }
    const QByteArray json = CanvasDocument::toJson(m_snapshot);
    if (file.write(json) != json.size() || !file.commit()) {
        setError(tr("Failed writing %1: %2").arg(path, file.errorString()));
        return false;
    }
    const QString absPath = QFileInfo(path).absoluteFilePath();
    const bool pathChanged = (m_filePath != absPath);
    m_filePath = absPath;
    m_lastDiskBytes = json;
    m_savedHistoryIndex = m_historyIndex;
    watchActiveFile();
    setDirty(false);
    clearError();
    if (pathChanged) {
        m_sessionApprovedNodes.clear();
        m_trustPromptDismissed = false;
        refreshTrustState();
        emit documentChanged();
        emit graphChanged();
        emit trustChanged();
    }
    return true;
}

void Backend::autoSaveIfBacked() {
    m_autoSaveDebounce.stop();
    if (!m_filePath.isEmpty() && m_dirty && !m_autoSavePaused)
        saveToFile(m_filePath);
}

void Backend::flushEditors() {
    emit flushEditorsRequested();
}

void Backend::setAutoSavePaused(bool paused) {
    if (m_autoSavePaused == paused)
        return;
    m_autoSavePaused = paused;
    if (m_autoSavePaused) {
        m_autoSaveDebounce.stop();
    } else if (!m_filePath.isEmpty() && m_dirty) {
        m_autoSaveDebounce.start();
    }
    emit autoSavePausedChanged();
}

void Backend::setEditingActive(bool active) {
    if (m_editingActive == active)
        return;
    m_editingActive = active;
    emit editingActiveChanged();
    if (!m_editingActive && !m_dirty && !m_filePath.isEmpty())
        m_fileReloadDebounce.start();
}

bool Backend::canvasHasWebContent() const {
    for (const CanvasNode &n : m_snapshot.nodes) {
        if (n.type == "link")
            return true;
        if (n.type == "text" && textNeedsWebView(n.text))
            return true;
        if (n.type == "file") {
            const QString k = fileKind(n.file);
            if (k == "html" || k == "pdf")
                return true;
        }
    }
    return false;
}

QString Backend::canonicalPathForTrust(const QString &path) const {
    if (path.isEmpty())
        return {};
    const QString canon = QFileInfo(path).canonicalFilePath();
    return canon.isEmpty() ? QFileInfo(path).absoluteFilePath() : canon;
}

QStringList Backend::loadTrustedPaths() const {
    QFile f(trustedCanvasStorePath());
    if (!f.open(QIODevice::ReadOnly))
        return {};
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isArray())
        return {};
    QStringList out;
    for (const QJsonValue &v : doc.array()) {
        if (v.isString())
            out.append(v.toString());
    }
    return out;
}

bool Backend::saveTrustedPaths(const QStringList &paths) const {
    const QString dirPath = canonicalKartaConfigDir();
    QDir().mkpath(dirPath);
    ::chmod(QFile::encodeName(dirPath).constData(), 0700);

    QStringList unique;
    for (const QString &p : paths) {
        if (!p.isEmpty() && !unique.contains(p))
            unique.append(p);
    }
    std::sort(unique.begin(), unique.end());

    const QString storePath = trustedCanvasStorePath();
    QSaveFile f(storePath);
    f.setDirectWriteFallback(false);
    if (!f.open(QIODevice::WriteOnly))
        return false;
    const QByteArray bytes = QJsonDocument(QJsonArray::fromStringList(unique)).toJson(QJsonDocument::Indented);
    if (f.write(bytes) != bytes.size() || !f.commit())
        return false;
    ::chmod(QFile::encodeName(storePath).constData(), 0600);
    return true;
}

void Backend::refreshTrustState() {
    if (m_filePath.isEmpty()) {
        m_canvasTrusted = false;
        return;
    }
    const QString canon = canonicalPathForTrust(m_filePath);
    m_canvasTrusted = loadTrustedPaths().contains(canon);
}

void Backend::trustActiveCanvas() {
    if (m_filePath.isEmpty())
        return;
    QStringList paths = loadTrustedPaths();
    const QString canon = canonicalPathForTrust(m_filePath);
    if (!paths.contains(canon))
        paths.append(canon);
    if (!saveTrustedPaths(paths)) {
        setError(tr("Could not save trusted canvas list."));
        return;
    }
    m_canvasTrusted = true;
    m_trustPromptDismissed = true;
    emit trustChanged();
}

void Backend::forgetCanvasTrust() {
    if (m_filePath.isEmpty())
        return;
    QStringList paths = loadTrustedPaths();
    const QString canon = canonicalPathForTrust(m_filePath);
    paths.removeAll(canon);
    if (!saveTrustedPaths(paths)) {
        setError(tr("Could not save trusted canvas list."));
        return;
    }
    m_canvasTrusted = false;
    m_trustPromptDismissed = false;
    m_sessionApprovedNodes.clear();
    emit trustChanged();
}

void Backend::keepActiveCanvasSafe() {
    m_trustPromptDismissed = true;
    emit trustChanged();
}

bool Backend::isNodeWebApproved(const QString &nodeId) const {
    return m_canvasTrusted || m_sessionApprovedNodes.contains(nodeId);
}

void Backend::approveNodeWebForSession(const QString &nodeId) {
    if (nodeId.isEmpty() || m_sessionApprovedNodes.contains(nodeId))
        return;
    m_sessionApprovedNodes.insert(nodeId);
    emit trustChanged();
}

void Backend::watchActiveFile() {
    const QStringList existing = m_fileWatcher.files() + m_fileWatcher.directories();
    if (!existing.isEmpty())
        m_fileWatcher.removePaths(existing);
    if (m_filePath.isEmpty())
        return;

    const QString dir = QFileInfo(m_filePath).absolutePath();
    if (QFileInfo::exists(dir))
        m_fileWatcher.addPath(dir);
    if (QFileInfo::exists(m_filePath))
        m_fileWatcher.addPath(m_filePath);
}

void Backend::onWatchedFileChanged() {
    if (m_filePath.isEmpty())
        return;
    watchActiveFile();

    QFile file(m_filePath);
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QByteArray data = file.readAll();
    if (data == m_lastDiskBytes || m_dirty || m_editingActive)
        return;

    CanvasSnapshot loaded;
    if (!CanvasDocument::fromJson(data, &loaded))
        return;

    m_autoSaveDebounce.stop();
    const QSet<QString> prevNodes = m_selectedNodes;
    const QSet<QString> prevEdges = m_selectedEdges;
    QHash<QString, QString> prevNodeContent;
    for (const CanvasNode &n : m_snapshot.nodes)
        prevNodeContent.insert(n.id, n.type + QLatin1Char('|') + n.url + QLatin1Char('|') + n.file + QLatin1Char('|') + n.text);
    m_lastDiskBytes = data;
    m_snapshot = loaded;
    m_history.clear();
    m_history.append(m_snapshot);
    m_historyIndex = 0;
    m_savedHistoryIndex = 0;
    m_selectedNodes.clear();
    m_selectedEdges.clear();
    bool trustRevoked = false;
    for (const CanvasNode &n : m_snapshot.nodes) {
        if (prevNodes.contains(n.id))
            m_selectedNodes.insert(n.id);
        const QString sig = n.type + QLatin1Char('|') + n.url + QLatin1Char('|') + n.file + QLatin1Char('|') + n.text;
        if (m_sessionApprovedNodes.contains(n.id) && prevNodeContent.value(n.id) != sig) {
            m_sessionApprovedNodes.remove(n.id);
            trustRevoked = true;
        }
    }
    for (const CanvasEdge &e : m_snapshot.edges) {
        if (prevEdges.contains(e.id))
            m_selectedEdges.insert(e.id);
    }
    clearGuides();
    m_nodeModel.notifyReset();
    syncLinkedFileWatches();
    setDirty(false);
    if (trustRevoked)
        emit trustChanged();
    emit fileReloaded();
    emit historyChanged();
    emit graphChanged();
    emit selectionChanged();
}

void Backend::undo() {
    if (!canUndo())
        return;
    --m_historyIndex;
    m_snapshot = m_history.at(m_historyIndex);
    m_selectedNodes.clear();
    m_selectedEdges.clear();
    clearGuides();
    m_nodeModel.notifyReset();
    syncLinkedFileWatches();
    setDirty(m_historyIndex != m_savedHistoryIndex);
    emit historyChanged();
    emit graphChanged();
    emit selectionChanged();
    if (!m_filePath.isEmpty() && m_dirty && !m_autoSavePaused)
        m_autoSaveDebounce.start();
}

void Backend::redo() {
    if (!canRedo())
        return;
    ++m_historyIndex;
    m_snapshot = m_history.at(m_historyIndex);
    m_selectedNodes.clear();
    m_selectedEdges.clear();
    clearGuides();
    m_nodeModel.notifyReset();
    syncLinkedFileWatches();
    setDirty(m_historyIndex != m_savedHistoryIndex);
    emit historyChanged();
    emit graphChanged();
    emit selectionChanged();
    if (!m_filePath.isEmpty() && m_dirty && !m_autoSavePaused)
        m_autoSaveDebounce.start();
}

void Backend::beginInteraction() {
    m_inInteraction = true;
}

void Backend::commitInteraction() {
    clearGuides();
    if (!m_inInteraction)
        return;
    m_inInteraction = false;
    pushSnapshot();
}

void Backend::selectNode(const QString &id, bool additive) {
    if (!additive) {
        const QSet<QString> prevNodes = m_selectedNodes;
        m_selectedNodes.clear();
        m_selectedEdges.clear();
        if (!id.isEmpty())
            m_selectedNodes.insert(id);
        for (const QString &oldId : prevNodes) {
            const int row = indexOfNode(oldId);
            if (row >= 0)
                m_nodeModel.notifyNodeChanged(row, {NodeModel::SelectedRole});
        }
        const int row = indexOfNode(id);
        if (row >= 0)
            m_nodeModel.notifyNodeChanged(row, {NodeModel::SelectedRole});
    } else if (!id.isEmpty()) {
        if (m_selectedNodes.contains(id))
            m_selectedNodes.remove(id);
        else
            m_selectedNodes.insert(id);
        const int row = indexOfNode(id);
        if (row >= 0)
            m_nodeModel.notifyNodeChanged(row, {NodeModel::SelectedRole});
    }
    emit selectionChanged();
}

void Backend::selectGroupWithContents(const QString &groupId) {
    const CanvasNode *group = findNode(groupId);
    if (!group || group->type != "group") {
        selectNode(groupId, false);
        return;
    }

    const QSet<QString> prevNodes = m_selectedNodes;
    m_selectedNodes.clear();
    m_selectedEdges.clear();

    const QRectF bounds = group->rect();
    for (const CanvasNode &n : m_snapshot.nodes) {
        if (n.id == groupId || bounds.contains(n.rect().center()))
            m_selectedNodes.insert(n.id);
    }

    for (const QString &oldId : prevNodes) {
        const int row = indexOfNode(oldId);
        if (row >= 0)
            m_nodeModel.notifyNodeChanged(row, {NodeModel::SelectedRole});
    }
    for (const QString &newId : m_selectedNodes) {
        const int row = indexOfNode(newId);
        if (row >= 0)
            m_nodeModel.notifyNodeChanged(row, {NodeModel::SelectedRole});
    }
    emit selectionChanged();
}

void Backend::selectEdge(const QString &id, bool additive) {
    if (!additive) {
        const QSet<QString> prevNodes = m_selectedNodes;
        m_selectedNodes.clear();
        m_selectedEdges.clear();
        if (!id.isEmpty())
            m_selectedEdges.insert(id);
        for (const QString &oldId : prevNodes) {
            const int row = indexOfNode(oldId);
            if (row >= 0)
                m_nodeModel.notifyNodeChanged(row, {NodeModel::SelectedRole});
        }
    } else if (!id.isEmpty()) {
        if (m_selectedEdges.contains(id))
            m_selectedEdges.remove(id);
        else
            m_selectedEdges.insert(id);
    }
    emit selectionChanged();
}

void Backend::selectInRect(double x, double y, double w, double h, bool additive) {
    const QRectF box = QRectF(x, y, w, h).normalized();
    if (!additive) {
        m_selectedNodes.clear();
        m_selectedEdges.clear();
    }
    for (int i = 0; i < m_snapshot.nodes.size(); ++i) {
        const CanvasNode &n = m_snapshot.nodes.at(i);
        if (box.intersects(n.rect()))
            m_selectedNodes.insert(n.id);
    }
    for (int i = 0; i < m_snapshot.nodes.size(); ++i)
        m_nodeModel.notifyNodeChanged(i, {NodeModel::SelectedRole});
    emit selectionChanged();
}

void Backend::selectAll() {
    m_selectedNodes.clear();
    m_selectedEdges.clear();
    for (int i = 0; i < m_snapshot.nodes.size(); ++i) {
        m_selectedNodes.insert(m_snapshot.nodes.at(i).id);
        m_nodeModel.notifyNodeChanged(i, {NodeModel::SelectedRole});
    }
    emit selectionChanged();
}

void Backend::clearSelection() {
    if (m_selectedNodes.isEmpty() && m_selectedEdges.isEmpty())
        return;
    const QSet<QString> prev = m_selectedNodes;
    m_selectedNodes.clear();
    m_selectedEdges.clear();
    for (const QString &id : prev) {
        const int row = indexOfNode(id);
        if (row >= 0)
            m_nodeModel.notifyNodeChanged(row, {NodeModel::SelectedRole});
    }
    emit selectionChanged();
}

QString Backend::addTextNode(double centerX, double centerY, const QString &text) {
    CanvasNode node;
    node.id = CanvasDocument::generateId();
    node.type = "text";
    node.width = 260;
    node.height = 140;
    node.x = std::round(centerX - node.width * 0.5);
    node.y = std::round(centerY - node.height * 0.5);
    node.text = text;

    const int row = m_snapshot.nodes.size();
    m_nodeModel.beginInsert(row);
    m_snapshot.nodes.append(node);
    m_nodeModel.endInsert();
    selectNode(node.id, false);
    pushSnapshot();
    return node.id;
}

QString Backend::addGroupNode(double centerX, double centerY, const QString &label) {
    CanvasNode node;
    node.id = CanvasDocument::generateId();
    node.type = "group";
    node.label = label.isEmpty() ? tr("Group") : label;

    bool wrappedSelection = false;
    if (!m_selectedNodes.isEmpty()) {
        QRectF bounds;
        bool first = true;
        for (const CanvasNode &n : m_snapshot.nodes) {
            if (!m_selectedNodes.contains(n.id))
                continue;
            bounds = first ? n.rect() : bounds.united(n.rect());
            first = false;
        }
        if (!first) {
            constexpr double pad = 28.0;
            constexpr double topPad = 42.0;
            node.x = std::round(bounds.left() - pad);
            node.y = std::round(bounds.top() - topPad);
            node.width = std::round(bounds.width() + pad * 2);
            node.height = std::round(bounds.height() + pad + topPad);
            wrappedSelection = true;
        }
    }
    if (!wrappedSelection) {
        node.width = 380;
        node.height = 240;
        node.x = std::round(centerX - node.width * 0.5);
        node.y = std::round(centerY - node.height * 0.5);
    }

    const int row = m_snapshot.nodes.size();
    m_nodeModel.beginInsert(row);
    m_snapshot.nodes.append(node);
    m_nodeModel.endInsert();
    selectNode(node.id, false);
    pushSnapshot();
    return node.id;
}

QString Backend::addLinkNode(double centerX, double centerY, const QString &url) {
    CanvasNode node;
    node.id = CanvasDocument::generateId();
    node.type = "link";
    node.width = 280;
    node.height = 110;
    node.x = std::round(centerX - node.width * 0.5);
    node.y = std::round(centerY - node.height * 0.5);
    node.url = url.isEmpty() ? QStringLiteral("https://") : url;

    const int row = m_snapshot.nodes.size();
    m_nodeModel.beginInsert(row);
    m_snapshot.nodes.append(node);
    m_nodeModel.endInsert();
    selectNode(node.id, false);
    pushSnapshot();
    return node.id;
}

QString Backend::addFileNode(double centerX, double centerY, const QString &file) {
    CanvasNode node;
    node.id = CanvasDocument::generateId();
    node.type = "file";
    const QString resolved = resolveLocalFilePath(file);
    const QSize sz = smartMediaCardSize(resolved);
    node.width = sz.width();
    node.height = sz.height();
    node.x = std::round(centerX - node.width * 0.5);
    node.y = std::round(centerY - node.height * 0.5);
    node.file = makeRelativeIfUnderCanvas(file);

    const int row = m_snapshot.nodes.size();
    m_nodeModel.beginInsert(row);
    m_snapshot.nodes.append(node);
    m_nodeModel.endInsert();
    selectNode(node.id, false);
    pushSnapshot();
    return node.id;
}

void Backend::pickAndAddFileNode(double centerX, double centerY) {
    m_picker->openAnyFile(tr("Insert File Card"), startDirectory(),
                          [this, centerX, centerY](const QString &path, const QString &error) {
        if (!error.isEmpty()) {
            setError(error);
            return;
        }
        if (!path.isEmpty())
            addFileNode(centerX, centerY, path);
    });
}

void Backend::moveNode(const QString &id, double x, double y) {
    const int row = indexOfNode(id);
    if (row < 0)
        return;
    CanvasNode &n = m_snapshot.nodes[row];
    n.x = x;
    n.y = y;
    m_nodeModel.notifyNodeChanged(row, {NodeModel::XRole, NodeModel::YRole});
    if (!m_inInteraction)
        pushSnapshot();
    else
        emit graphChanged();
}

void Backend::moveSelectedNodes(double dx, double dy) {
    if (m_selectedNodes.isEmpty())
        return;
    for (int i = 0; i < m_snapshot.nodes.size(); ++i) {
        CanvasNode &n = m_snapshot.nodes[i];
        if (!m_selectedNodes.contains(n.id))
            continue;
        n.x += dx;
        n.y += dy;
        m_nodeModel.notifyNodeChanged(i, {NodeModel::XRole, NodeModel::YRole});
    }
    if (!m_inInteraction)
        pushSnapshot();
    else
        emit graphChanged();
}

void Backend::beginMove(const QString &draggedNodeId, bool moveGroupContents) {
    m_moveOrigPos.clear();
    m_movePrimaryId = draggedNodeId;

    QSet<QString> movingIds = m_selectedNodes;
    if (!draggedNodeId.isEmpty())
        movingIds.insert(draggedNodeId);

    // If dragging a single group, include nodes whose centers lie inside it.
    if (moveGroupContents && movingIds.size() == 1) {
        const CanvasNode *grp = findNode(*movingIds.begin());
        if (grp && grp->type == "group") {
            const QRectF bounds = grp->rect();
            for (const CanvasNode &n : m_snapshot.nodes) {
                if (n.id != grp->id && bounds.contains(n.rect().center()))
                    movingIds.insert(n.id);
            }
        }
    }

    for (const CanvasNode &n : m_snapshot.nodes) {
        if (movingIds.contains(n.id))
            m_moveOrigPos.insert(n.id, QPointF(n.x, n.y));
    }

    if (m_movePrimaryId.isEmpty() && !m_moveOrigPos.isEmpty())
        m_movePrimaryId = m_moveOrigPos.cbegin().key();

    beginInteraction();
}

void Backend::updateMove(double totalDx, double totalDy, bool bypassSnap) {
    if (m_moveOrigPos.isEmpty())
        return;

    const CanvasNode *primary = findNode(m_movePrimaryId);
    if (!primary)
        return;
    const QPointF origPrimary = m_moveOrigPos.value(m_movePrimaryId);
    double candX = origPrimary.x() + totalDx;
    double candY = origPrimary.y() + totalDy;

    QVariantList guides;

    if (m_snapToGrid && !bypassSnap) {
        const double pW = primary->width;
        const double pH = primary->height;
        double bestDx = kAlignTolerance + 1.0;
        double bestDy = kAlignTolerance + 1.0;
        double snapX = candX;
        double snapY = candY;
        QVariantMap bestXGuide;
        QVariantMap bestYGuide;

        const double candXs[3] = {candX, candX + pW * 0.5, candX + pW};
        const double candYs[3] = {candY, candY + pH * 0.5, candY + pH};

        for (const CanvasNode &other : m_snapshot.nodes) {
            if (m_moveOrigPos.contains(other.id))
                continue;
            const double otherXs[3] = {other.x, other.x + other.width * 0.5, other.x + other.width};
            const double otherYs[3] = {other.y, other.y + other.height * 0.5, other.y + other.height};

            for (int i = 0; i < 3; ++i) {
                for (int j = 0; j < 3; ++j) {
                    const double diff = otherXs[j] - candXs[i];
                    if (std::abs(diff) <= kAlignTolerance && std::abs(diff) < bestDx) {
                        bestDx = std::abs(diff);
                        snapX = candX + diff;
                        bestXGuide = makeGuide("v", otherXs[j], std::min(candY, other.y), std::max(candY + pH, other.y + other.height));
                    }
                }
            }
            for (int i = 0; i < 3; ++i) {
                for (int j = 0; j < 3; ++j) {
                    const double diff = otherYs[j] - candYs[i];
                    if (std::abs(diff) <= kAlignTolerance && std::abs(diff) < bestDy) {
                        bestDy = std::abs(diff);
                        snapY = candY + diff;
                        bestYGuide = makeGuide("h", otherYs[j], std::min(candX, other.x), std::max(candX + pW, other.x + other.width));
                    }
                }
            }
        }

        if (!bestXGuide.isEmpty()) {
            candX = snapX;
            guides.append(bestXGuide);
        } else {
            candX = snapValue(candX);
        }

        if (!bestYGuide.isEmpty()) {
            candY = snapY;
            guides.append(bestYGuide);
        } else {
            candY = snapValue(candY);
        }
    }

    const double appliedDx = candX - origPrimary.x();
    const double appliedDy = candY - origPrimary.y();

    for (int i = 0; i < m_snapshot.nodes.size(); ++i) {
        CanvasNode &n = m_snapshot.nodes[i];
        auto it = m_moveOrigPos.constFind(n.id);
        if (it == m_moveOrigPos.cend())
            continue;
        n.x = it->x() + appliedDx;
        n.y = it->y() + appliedDy;
        m_nodeModel.notifyNodeChanged(i, {NodeModel::XRole, NodeModel::YRole});
    }

    if (guides != m_activeGuides) {
        m_activeGuides = guides;
        emit guidesChanged();
    }
    emit graphChanged();
}

void Backend::endMove() {
    clearGuides();
    bool moved = false;
    for (auto it = m_moveOrigPos.cbegin(); it != m_moveOrigPos.cend(); ++it) {
        const CanvasNode *n = findNode(it.key());
        if (n && (!qFuzzyCompare(n->x + 1.0, it->x() + 1.0) || !qFuzzyCompare(n->y + 1.0, it->y() + 1.0))) {
            moved = true;
            break;
        }
    }
    m_moveOrigPos.clear();
    m_movePrimaryId.clear();

    if (moved) {
        commitInteraction();
    } else {
        m_inInteraction = false;
    }
}

void Backend::nudgeSelected(double dx, double dy) {
    if (m_selectedNodes.isEmpty() || (qFuzzyIsNull(dx) && qFuzzyIsNull(dy)))
        return;
    moveSelectedNodes(dx, dy);
}

void Backend::resizeNode(const QString &id, double x, double y, double width, double height) {
    const int row = indexOfNode(id);
    if (row < 0)
        return;
    CanvasNode &n = m_snapshot.nodes[row];
    const double minW = (n.type == "group") ? 160.0 : 120.0;
    const double minH = (n.type == "group") ? 100.0 : 60.0;
    n.x = x;
    n.y = y;
    n.width = std::max(minW, width);
    n.height = std::max(minH, height);
    m_nodeModel.notifyNodeChanged(row, {NodeModel::XRole, NodeModel::YRole, NodeModel::WidthRole, NodeModel::HeightRole});
    if (!m_inInteraction)
        pushSnapshot();
    else
        emit graphChanged();
}

void Backend::setNodeWidth(const QString &id, double width) {
    const CanvasNode *n = findNode(id);
    if (!n)
        return;
    resizeNode(id, n->x, n->y, width, n->height);
    autoSaveIfBacked();
}

void Backend::resizeNodeWithSnap(const QString &id, double origX, double origY, double origW, double origH,
                                 double dx, double dy, bool left, bool top, bool right, bool bottom,
                                 bool bypassSnap) {
    const int row = indexOfNode(id);
    if (row < 0)
        return;
    CanvasNode &n = m_snapshot.nodes[row];
    const double minW = (n.type == "group") ? 160.0 : 120.0;
    const double minH = (n.type == "group") ? 100.0 : 60.0;

    double newLeft = origX + (left ? dx : 0.0);
    double newRight = origX + origW + (right ? dx : 0.0);
    double newTop = origY + (top ? dy : 0.0);
    double newBottom = origY + origH + (bottom ? dy : 0.0);

    QVariantList guides;

    if (m_snapToGrid && !bypassSnap) {
        auto snapEdgeX = [&](double val, double minY, double maxY) {
            double best = kAlignTolerance + 1.0;
            double snapped = val;
            QVariantMap g;
            for (const CanvasNode &other : m_snapshot.nodes) {
                if (other.id == id) continue;
                for (double ox : {other.x, other.x + other.width}) {
                    const double d = std::abs(ox - val);
                    if (d <= kAlignTolerance && d < best) {
                        best = d;
                        snapped = ox;
                        g = makeGuide("v", ox, std::min(minY, other.y), std::max(maxY, other.y + other.height));
                    }
                }
            }
            if (!g.isEmpty()) {
                guides.append(g);
                return snapped;
            }
            return snapValue(val);
        };
        auto snapEdgeY = [&](double val, double minX, double maxX) {
            double best = kAlignTolerance + 1.0;
            double snapped = val;
            QVariantMap g;
            for (const CanvasNode &other : m_snapshot.nodes) {
                if (other.id == id) continue;
                for (double oy : {other.y, other.y + other.height}) {
                    const double d = std::abs(oy - val);
                    if (d <= kAlignTolerance && d < best) {
                        best = d;
                        snapped = oy;
                        g = makeGuide("h", oy, std::min(minX, other.x), std::max(maxX, other.x + other.width));
                    }
                }
            }
            if (!g.isEmpty()) {
                guides.append(g);
                return snapped;
            }
            return snapValue(val);
        };

        if (left) newLeft = snapEdgeX(newLeft, newTop, newBottom);
        if (right) newRight = snapEdgeX(newRight, newTop, newBottom);
        if (top) newTop = snapEdgeY(newTop, newLeft, newRight);
        if (bottom) newBottom = snapEdgeY(newBottom, newLeft, newRight);
    }

    if (newRight - newLeft < minW) {
        if (left && !right)
            newLeft = newRight - minW;
        else
            newRight = newLeft + minW;
    }
    if (newBottom - newTop < minH) {
        if (top && !bottom)
            newTop = newBottom - minH;
        else
            newBottom = newTop + minH;
    }

    n.x = newLeft;
    n.y = newTop;
    n.width = newRight - newLeft;
    n.height = newBottom - newTop;
    m_nodeModel.notifyNodeChanged(row, {NodeModel::XRole, NodeModel::YRole, NodeModel::WidthRole, NodeModel::HeightRole});

    if (guides != m_activeGuides) {
        m_activeGuides = guides;
        emit guidesChanged();
    }
    if (!m_inInteraction)
        pushSnapshot();
    else
        emit graphChanged();
}

void Backend::setNodeText(const QString &id, const QString &text) {
    const int row = indexOfNode(id);
    if (row < 0 || m_snapshot.nodes[row].text == text)
        return;
    m_snapshot.nodes[row].text = text;
    m_nodeModel.notifyNodeChanged(row, {NodeModel::TextRole});
    pushSnapshot();
}

void Backend::setNodeLabel(const QString &id, const QString &label) {
    const int row = indexOfNode(id);
    if (row < 0 || m_snapshot.nodes[row].label == label)
        return;
    m_snapshot.nodes[row].label = label;
    m_nodeModel.notifyNodeChanged(row, {NodeModel::LabelRole});
    pushSnapshot();
}

void Backend::setNodeUrl(const QString &id, const QString &url) {
    const int row = indexOfNode(id);
    if (row < 0 || m_snapshot.nodes[row].url == url)
        return;
    m_snapshot.nodes[row].url = url;
    m_nodeModel.notifyNodeChanged(row, {NodeModel::UrlRole});
    pushSnapshot();
}

void Backend::setNodeFile(const QString &id, const QString &file, const QString &subpath) {
    const int row = indexOfNode(id);
    if (row < 0)
        return;
    if (m_snapshot.nodes[row].file == file && m_snapshot.nodes[row].subpath == subpath)
        return;
    m_snapshot.nodes[row].file = file;
    m_snapshot.nodes[row].subpath = subpath;
    m_nodeModel.notifyNodeChanged(row, {NodeModel::FileRole, NodeModel::SubpathRole});
    pushSnapshot();
}

void Backend::setSelectedColor(const QString &color) {
    if (m_selectedNodes.isEmpty() && m_selectedEdges.isEmpty())
        return;
    bool changed = false;
    for (int i = 0; i < m_snapshot.nodes.size(); ++i) {
        if (m_selectedNodes.contains(m_snapshot.nodes[i].id) && m_snapshot.nodes[i].color != color) {
            m_snapshot.nodes[i].color = color;
            m_nodeModel.notifyNodeChanged(i, {NodeModel::ColorRole, NodeModel::ResolvedColorRole});
            changed = true;
        }
    }
    for (int i = 0; i < m_snapshot.edges.size(); ++i) {
        if (m_selectedEdges.contains(m_snapshot.edges[i].id) && m_snapshot.edges[i].color != color) {
            m_snapshot.edges[i].color = color;
            changed = true;
        }
    }
    if (changed) {
        emit selectionChanged();
        pushSnapshot();
    }
}

void Backend::deleteSelected() {
    if (m_selectedNodes.isEmpty() && m_selectedEdges.isEmpty())
        return;

    const QSet<QString> removedNodes = m_selectedNodes;
    for (int i = m_snapshot.edges.size() - 1; i >= 0; --i) {
        const CanvasEdge &e = m_snapshot.edges.at(i);
        if (m_selectedEdges.contains(e.id) || removedNodes.contains(e.fromNode) || removedNodes.contains(e.toNode))
            m_snapshot.edges.removeAt(i);
    }

    for (int i = m_snapshot.nodes.size() - 1; i >= 0; --i) {
        if (removedNodes.contains(m_snapshot.nodes.at(i).id)) {
            m_nodeModel.beginRemove(i);
            m_snapshot.nodes.removeAt(i);
            m_nodeModel.endRemove();
        }
    }

    m_selectedNodes.clear();
    m_selectedEdges.clear();
    emit selectionChanged();
    pushSnapshot();
}

void Backend::duplicateSelected() {
    if (m_selectedNodes.isEmpty())
        return;

    bool first = true;
    double minX = 0, maxX = 0;
    for (const CanvasNode &orig : m_snapshot.nodes) {
        if (!m_selectedNodes.contains(orig.id))
            continue;
        if (first) {
            minX = orig.x;
            maxX = orig.x + orig.width;
            first = false;
        } else {
            minX = std::min(minX, orig.x);
            maxX = std::max(maxX, orig.x + orig.width);
        }
    }
    const double shiftX = (maxX - minX) + 80.0;
    duplicateSelectedWithOffset(shiftX, 0.0);
}

void Backend::duplicateSelectedWithOffset(double dx, double dy) {
    if (m_selectedNodes.isEmpty())
        return;

    QHash<QString, QString> idMap;
    QSet<QString> newSelection;
    const QList<CanvasNode> currentNodes = m_snapshot.nodes;

    for (const CanvasNode &orig : currentNodes) {
        if (!m_selectedNodes.contains(orig.id))
            continue;
        CanvasNode copy = orig;
        copy.id = CanvasDocument::generateId();
        copy.x = std::round(copy.x + dx);
        copy.y = std::round(copy.y + dy);
        idMap.insert(orig.id, copy.id);
        newSelection.insert(copy.id);

        const int row = m_snapshot.nodes.size();
        m_nodeModel.beginInsert(row);
        m_snapshot.nodes.append(copy);
        m_nodeModel.endInsert();
    }

    const QList<CanvasEdge> currentEdges = m_snapshot.edges;
    for (const CanvasEdge &origEdge : currentEdges) {
        if (idMap.contains(origEdge.fromNode) && idMap.contains(origEdge.toNode)) {
            CanvasEdge copyEdge = origEdge;
            copyEdge.id = CanvasDocument::generateId();
            copyEdge.fromNode = idMap.value(origEdge.fromNode);
            copyEdge.toNode = idMap.value(origEdge.toNode);
            m_snapshot.edges.append(copyEdge);
        }
    }

    const QSet<QString> oldSel = m_selectedNodes;
    m_selectedNodes = newSelection;
    m_selectedEdges.clear();
    for (const QString &oldId : oldSel) {
        const int row = indexOfNode(oldId);
        if (row >= 0)
            m_nodeModel.notifyNodeChanged(row, {NodeModel::SelectedRole});
    }
    for (const QString &newId : newSelection) {
        const int row = indexOfNode(newId);
        if (row >= 0)
            m_nodeModel.notifyNodeChanged(row, {NodeModel::SelectedRole});
    }
    emit selectionChanged();
    pushSnapshot();
    autoSaveIfBacked();
}

QVariantList Backend::selectedNodeRects() const {
    QVariantList out;
    for (const CanvasNode &n : m_snapshot.nodes) {
        if (!m_selectedNodes.contains(n.id))
            continue;
        out.append(QVariantMap{
            {"id", n.id},
            {"x", n.x},
            {"y", n.y},
            {"w", n.width},
            {"h", n.height},
            {"isGroup", n.type == "group"}
        });
    }
    return out;
}

QVariantMap Backend::snapOffsetForNode(const QString &id, double dx, double dy, bool bypassSnap) const {
    const CanvasNode *n = findNode(id);
    if (!n || !m_snapToGrid || bypassSnap)
        return QVariantMap{{"dx", std::round(dx)}, {"dy", std::round(dy)}};
    const double sx = snapValue(n->x + dx) - n->x;
    const double sy = snapValue(n->y + dy) - n->y;
    return QVariantMap{{"dx", sx}, {"dy", sy}};
}

QString Backend::branchFromPort(const QString &fromNodeId, const QString &fromSide, double dropX, double dropY) {
    if (!findNode(fromNodeId))
        return {};
    const QString toSide = oppositeSide(fromSide);

    CanvasNode node;
    node.id = CanvasDocument::generateId();
    node.type = "text";
    node.width = 260;
    node.height = 140;

    if (toSide == "left") {
        node.x = dropX;
        node.y = dropY - node.height * 0.5;
    } else if (toSide == "right") {
        node.x = dropX - node.width;
        node.y = dropY - node.height * 0.5;
    } else if (toSide == "top") {
        node.x = dropX - node.width * 0.5;
        node.y = dropY;
    } else {
        node.x = dropX - node.width * 0.5;
        node.y = dropY - node.height;
    }

    if (m_snapToGrid) {
        node.x = snapValue(node.x);
        node.y = snapValue(node.y);
    } else {
        node.x = std::round(node.x);
        node.y = std::round(node.y);
    }

    const int row = m_snapshot.nodes.size();
    m_nodeModel.beginInsert(row);
    m_snapshot.nodes.append(node);
    m_nodeModel.endInsert();

    CanvasEdge edge;
    edge.id = CanvasDocument::generateId();
    edge.fromNode = fromNodeId;
    edge.fromSide = fromSide;
    edge.toNode = node.id;
    edge.toSide = toSide;
    edge.toEnd = "arrow";
    m_snapshot.edges.append(edge);

    selectNode(node.id, false);
    pushSnapshot();
    return node.id;
}

QString Backend::branchFromSide(const QString &fromNodeId, const QString &fromSide) {
    const CanvasNode *n = findNode(fromNodeId);
    if (!n)
        return {};
    constexpr double gap = 80.0;
    const QString side = fromSide.isEmpty() ? QStringLiteral("right") : fromSide;
    double dropX = n->x + n->width + gap;
    double dropY = n->y + n->height * 0.5;
    if (side == "left") {
        dropX = n->x - gap;
        dropY = n->y + n->height * 0.5;
    } else if (side == "top") {
        dropX = n->x + n->width * 0.5;
        dropY = n->y - gap;
    } else if (side == "bottom") {
        dropX = n->x + n->width * 0.5;
        dropY = n->y + n->height + gap;
    }
    return branchFromPort(fromNodeId, side, dropX, dropY);
}

QString Backend::branchFromSelected() {
    const QString id = singleSelectedNodeId();
    if (id.isEmpty())
        return {};
    return branchFromSide(id, QStringLiteral("right"));
}

bool Backend::copySelectedToClipboard() {
    if (m_selectedNodes.isEmpty())
        return false;
    CanvasSnapshot sub;
    for (const CanvasNode &n : m_snapshot.nodes) {
        if (m_selectedNodes.contains(n.id))
            sub.nodes.append(n);
    }
    for (const CanvasEdge &e : m_snapshot.edges) {
        if (m_selectedNodes.contains(e.fromNode) && m_selectedNodes.contains(e.toNode))
            sub.edges.append(e);
    }
    if (QClipboard *cb = QGuiApplication::clipboard())
        cb->setText(QString::fromUtf8(CanvasDocument::toJson(sub)));
    emit toastRequested(tr("Copied %n nodes", "", sub.nodes.size()));
    return true;
}

bool Backend::cutSelectedToClipboard() {
    if (!copySelectedToClipboard())
        return false;
    deleteSelected();
    return true;
}

int Backend::pasteFromClipboard(double targetX, double targetY) {
    QClipboard *cb = QGuiApplication::clipboard();
    if (!cb)
        return 0;

    const QMimeData *mime = cb->mimeData();
    if (mime && mime->hasUrls()) {
        QStringList urls;
        for (const QUrl &u : mime->urls()) {
            if (u.isLocalFile() || u.scheme() == QLatin1String("http") || u.scheme() == QLatin1String("https"))
                urls.append(u.toString());
        }
        if (!urls.isEmpty())
            return dropExternalData(urls, {}, targetX, targetY);
    }

    if (mime && mime->hasImage()) {
        const QImage img = cb->image();
        if (!img.isNull()) {
            const QString targetDir = defaultAttachmentDir();
            QDir().mkpath(targetDir);
            const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
            const QString randHex = QUuid::createUuid().toString(QUuid::Id128).left(4);
            const QString outPath = QDir(targetDir).filePath(
                QStringLiteral("paste-%1-%2.png").arg(stamp, randHex));
            if (img.save(outPath, "PNG"))
                return dropExternalData({QUrl::fromLocalFile(outPath).toString()}, {}, targetX, targetY);
        }
    }

    const QString text = cb->text();
    const QString trimmed = text.trimmed();
    if (!trimmed.isEmpty()) {
        const QStringList rawLines = trimmed.split(QRegularExpression(QStringLiteral(R"(\r?\n)")), Qt::SkipEmptyParts);
        QStringList fileUrls;
        bool allFiles = !rawLines.isEmpty();
        for (QString line : rawLines) {
            line = line.trimmed();
            if (line.size() >= 2 && ((line.startsWith('"') && line.endsWith('"'))
                                     || (line.startsWith('\'') && line.endsWith('\'')))) {
                line = line.mid(1, line.size() - 2);
            }
            if (line.startsWith(QStringLiteral("~/")))
                line = QDir::homePath() + line.mid(1);

            const QUrl u(line);
            if (u.isLocalFile()) {
                fileUrls.append(u.toString());
            } else if (QFileInfo(line).isFile()) {
                fileUrls.append(QUrl::fromLocalFile(QFileInfo(line).absoluteFilePath()).toString());
            } else {
                allFiles = false;
                break;
            }
        }
        if (allFiles && !fileUrls.isEmpty())
            return dropExternalData(fileUrls, {}, targetX, targetY);
    }

    return pasteText(text, targetX, targetY);
}

int Backend::pasteText(const QString &text, double targetX, double targetY) {
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty())
        return 0;

    CanvasSnapshot parsed;
    if (trimmed.startsWith('{') && CanvasDocument::fromJson(trimmed.toUtf8(), &parsed) && !parsed.nodes.isEmpty()) {
        QRectF bounds = parsed.nodes.first().rect();
        for (int i = 1; i < parsed.nodes.size(); ++i)
            bounds = bounds.united(parsed.nodes.at(i).rect());

        double dx = targetX - bounds.center().x();
        double dy = targetY - bounds.center().y();
        if (m_snapToGrid) {
            dx = snapValue(dx);
            dy = snapValue(dy);
        }

        QHash<QString, QString> idMap;
        const QSet<QString> prevSel = m_selectedNodes;
        m_selectedNodes.clear();
        m_selectedEdges.clear();

        for (CanvasNode n : parsed.nodes) {
            const QString oldId = n.id;
            n.id = CanvasDocument::generateId();
            n.x = std::round(n.x + dx);
            n.y = std::round(n.y + dy);
            idMap.insert(oldId, n.id);
            m_selectedNodes.insert(n.id);

            const int row = m_snapshot.nodes.size();
            m_nodeModel.beginInsert(row);
            m_snapshot.nodes.append(n);
            m_nodeModel.endInsert();
        }
        for (CanvasEdge e : parsed.edges) {
            if (idMap.contains(e.fromNode) && idMap.contains(e.toNode)) {
                e.id = CanvasDocument::generateId();
                e.fromNode = idMap.value(e.fromNode);
                e.toNode = idMap.value(e.toNode);
                m_snapshot.edges.append(e);
            }
        }
        for (const QString &oldId : prevSel) {
            const int row = indexOfNode(oldId);
            if (row >= 0)
                m_nodeModel.notifyNodeChanged(row, {NodeModel::SelectedRole});
        }
        emit selectionChanged();
        pushSnapshot();
        return parsed.nodes.size();
    }

    static const QRegularExpression urlRe(QStringLiteral(R"(^https?://\S+$)"),
                                          QRegularExpression::CaseInsensitiveOption);
    if (urlRe.match(trimmed).hasMatch()) {
        addLinkNode(targetX, targetY, trimmed);
        return 1;
    }

    const int lines = trimmed.count('\n') + 1;
    CanvasNode node;
    node.id = CanvasDocument::generateId();
    node.type = "text";
    node.width = 260;
    node.height = std::clamp(80.0 + lines * 22.0, 140.0, 280.0);
    node.x = std::round(targetX - node.width * 0.5);
    node.y = std::round(targetY - node.height * 0.5);
    if (m_snapToGrid) {
        node.x = snapValue(node.x);
        node.y = snapValue(node.y);
    }
    node.text = text;

    const int row = m_snapshot.nodes.size();
    m_nodeModel.beginInsert(row);
    m_snapshot.nodes.append(node);
    m_nodeModel.endInsert();
    selectNode(node.id, false);
    pushSnapshot();
    return 1;
}

void Backend::copyTextToClipboard(const QString &text) {
    if (QClipboard *cb = QGuiApplication::clipboard())
        cb->setText(text);
    emit toastRequested(tr("Copied %1").arg(text));
}

int Backend::dropExternalData(const QStringList &urls, const QString &plainText, double dropX, double dropY) {
    if (urls.isEmpty() && plainText.trimmed().isEmpty())
        return 0;

    int created = 0;
    QSet<QString> newSelection;
    const QSet<QString> prevSel = m_selectedNodes;

    for (const QString &raw : urls) {
        const QUrl url(raw);
        const double offset = created * 28.0;
        CanvasNode node;
        node.id = CanvasDocument::generateId();

        if (url.isLocalFile() || QFileInfo::exists(raw)) {
            const QString local = url.isLocalFile() ? url.toLocalFile() : raw;
            node.type = "file";
            const QSize sz = smartMediaCardSize(local);
            node.width = sz.width();
            node.height = sz.height();
            node.file = makeRelativeIfUnderCanvas(local);
        } else if (url.scheme() == "http" || url.scheme() == "https") {
            node.type = "link";
            node.width = 280;
            node.height = 110;
            node.url = raw;
        } else {
            continue;
        }

        node.x = std::round(dropX - node.width * 0.5 + offset);
        node.y = std::round(dropY - node.height * 0.5 + offset);
        if (m_snapToGrid) {
            node.x = snapValue(node.x);
            node.y = snapValue(node.y);
        }

        const int row = m_snapshot.nodes.size();
        m_nodeModel.beginInsert(row);
        m_snapshot.nodes.append(node);
        m_nodeModel.endInsert();
        newSelection.insert(node.id);
        ++created;
    }

    if (created == 0 && !plainText.trimmed().isEmpty())
        return pasteText(plainText, dropX, dropY);

    if (created > 0) {
        m_selectedNodes = newSelection;
        m_selectedEdges.clear();
        for (const QString &oldId : prevSel) {
            const int row = indexOfNode(oldId);
            if (row >= 0)
                m_nodeModel.notifyNodeChanged(row, {NodeModel::SelectedRole});
        }
        emit selectionChanged();
        pushSnapshot();
    }
    return created;
}

QVariantList Backend::searchNodes(const QString &query) const {
    const QString q = query.trimmed().toLower();
    auto toEntry = [](const CanvasNode &n) {
        return QVariantMap{
            {"id", n.id},
            {"type", n.type},
            {"title", nodeTitle(n)},
            {"subtitle", nodeSubtitle(n)},
            {"resolvedColor", n.color.isEmpty() ? QString() : CanvasDocument::resolveColor(n.color, QColor()).name()},
            {"shortId", n.id.left(6)},
            {"x", n.x},
            {"y", n.y},
            {"width", n.width},
            {"height", n.height},
        };
    };

    if (q.isEmpty()) {
        QVariantList out;
        out.reserve(m_snapshot.nodes.size());
        for (const CanvasNode &n : m_snapshot.nodes)
            out.append(toEntry(n));
        return out;
    }

    const QStringList tokens = q.split(QRegularExpression(QStringLiteral(R"(\s+)")), Qt::SkipEmptyParts);
    struct ScoredNode {
        int score = 0;
        const CanvasNode *node = nullptr;
    };
    QVector<ScoredNode> scored;
    scored.reserve(m_snapshot.nodes.size());
    for (const CanvasNode &n : m_snapshot.nodes) {
        const int s = scoreNodeForQuery(n, q, tokens);
        if (s > 0)
            scored.append({s, &n});
    }
    std::stable_sort(scored.begin(), scored.end(), [](const ScoredNode &a, const ScoredNode &b) {
        return a.score > b.score;
    });

    QVariantList out;
    out.reserve(scored.size());
    for (const ScoredNode &sn : scored)
        out.append(toEntry(*sn.node));
    return out;
}

QVariantMap Backend::nodeBounds(const QString &id) const {
    const CanvasNode *n = findNode(id);
    if (!n)
        return {{"empty", true}};
    return {
        {"empty", false},
        {"x", n->x},
        {"y", n->y},
        {"width", n->width},
        {"height", n->height},
    };
}

QVariantMap Backend::selectionBounds() const {
    if (m_selectedNodes.isEmpty())
        return {{"empty", true}};
    QRectF bounds;
    bool first = true;
    for (const CanvasNode &n : m_snapshot.nodes) {
        if (!m_selectedNodes.contains(n.id))
            continue;
        bounds = first ? n.rect() : bounds.united(n.rect());
        first = false;
    }
    if (first)
        return {{"empty", true}};
    return {
        {"empty", false},
        {"x", bounds.x()},
        {"y", bounds.y()},
        {"width", bounds.width()},
        {"height", bounds.height()},
    };
}

void Backend::bringSelectedForward() {
    if (m_selectedNodes.isEmpty())
        return;
    bool changed = false;
    for (int i = m_snapshot.nodes.size() - 2; i >= 0; --i) {
        const CanvasNode &cur = m_snapshot.nodes.at(i);
        const CanvasNode &next = m_snapshot.nodes.at(i + 1);
        if (m_selectedNodes.contains(cur.id) && !m_selectedNodes.contains(next.id)
            && (cur.type == "group") == (next.type == "group")) {
            m_snapshot.nodes.swapItemsAt(i, i + 1);
            changed = true;
        }
    }
    if (changed) {
        m_nodeModel.notifyReset();
        pushSnapshot();
    }
}

void Backend::sendSelectedBackward() {
    if (m_selectedNodes.isEmpty())
        return;
    bool changed = false;
    for (int i = 1; i < m_snapshot.nodes.size(); ++i) {
        const CanvasNode &cur = m_snapshot.nodes.at(i);
        const CanvasNode &prev = m_snapshot.nodes.at(i - 1);
        if (m_selectedNodes.contains(cur.id) && !m_selectedNodes.contains(prev.id)
            && (cur.type == "group") == (prev.type == "group")) {
            m_snapshot.nodes.swapItemsAt(i, i - 1);
            changed = true;
        }
    }
    if (changed) {
        m_nodeModel.notifyReset();
        pushSnapshot();
    }
}

void Backend::alignSelected(const QString &mode) {
    QList<int> indices;
    for (int i = 0; i < m_snapshot.nodes.size(); ++i) {
        if (m_selectedNodes.contains(m_snapshot.nodes.at(i).id))
            indices.append(i);
    }
    if (indices.size() < 2)
        return;

    QRectF bounds = m_snapshot.nodes.at(indices.first()).rect();
    for (int idx : indices)
        bounds = bounds.united(m_snapshot.nodes.at(idx).rect());

    if (mode == "left") {
        for (int idx : indices)
            m_snapshot.nodes[idx].x = bounds.left();
    } else if (mode == "centerH") {
        const double cx = bounds.center().x();
        for (int idx : indices)
            m_snapshot.nodes[idx].x = std::round(cx - m_snapshot.nodes[idx].width * 0.5);
    } else if (mode == "right") {
        for (int idx : indices)
            m_snapshot.nodes[idx].x = bounds.right() - m_snapshot.nodes[idx].width;
    } else if (mode == "top") {
        for (int idx : indices)
            m_snapshot.nodes[idx].y = bounds.top();
    } else if (mode == "centerV") {
        const double cy = bounds.center().y();
        for (int idx : indices)
            m_snapshot.nodes[idx].y = std::round(cy - m_snapshot.nodes[idx].height * 0.5);
    } else if (mode == "bottom") {
        for (int idx : indices)
            m_snapshot.nodes[idx].y = bounds.bottom() - m_snapshot.nodes[idx].height;
    } else if (mode == "distributeH" && indices.size() >= 3) {
        std::sort(indices.begin(), indices.end(), [this](int a, int b) {
            return m_snapshot.nodes.at(a).x < m_snapshot.nodes.at(b).x;
        });
        double totalW = 0;
        for (int idx : indices)
            totalW += m_snapshot.nodes.at(idx).width;
        const double gap = (bounds.width() - totalW) / (indices.size() - 1);
        double curX = bounds.left();
        for (int idx : indices) {
            m_snapshot.nodes[idx].x = std::round(curX);
            curX += m_snapshot.nodes[idx].width + gap;
        }
    } else if (mode == "distributeV" && indices.size() >= 3) {
        std::sort(indices.begin(), indices.end(), [this](int a, int b) {
            return m_snapshot.nodes.at(a).y < m_snapshot.nodes.at(b).y;
        });
        double totalH = 0;
        for (int idx : indices)
            totalH += m_snapshot.nodes.at(idx).height;
        const double gap = (bounds.height() - totalH) / (indices.size() - 1);
        double curY = bounds.top();
        for (int idx : indices) {
            m_snapshot.nodes[idx].y = std::round(curY);
            curY += m_snapshot.nodes[idx].height + gap;
        }
    } else {
        return;
    }

    for (int idx : indices)
        m_nodeModel.notifyNodeChanged(idx, {NodeModel::XRole, NodeModel::YRole});
    pushSnapshot();
}

void Backend::tidyCanvas() {
    if (m_snapshot.nodes.isEmpty())
        return;

    auto sortByRowBands = [](QList<int> &ids, auto getRect, auto getId, double bandThreshold) {
        if (ids.size() <= 1)
            return;
        // Strict weak ordering pass by (y, x, id)
        std::sort(ids.begin(), ids.end(), [&](int a, int b) {
            const QRectF ra = getRect(a);
            const QRectF rb = getRect(b);
            if (ra.y() != rb.y())
                return ra.y() < rb.y();
            if (ra.x() != rb.x())
                return ra.x() < rb.x();
            return getId(a) < getId(b);
        });
        // Assign strictly monotonic integer row bands, then sort by (band, x, id)
        QHash<int, int> rowBand;
        int currentBand = 0;
        double bandAnchorY = getRect(ids.first()).y();
        for (int id : ids) {
            const double y = getRect(id).y();
            if (y - bandAnchorY > bandThreshold) {
                ++currentBand;
                bandAnchorY = y;
            }
            rowBand.insert(id, currentBand);
        }
        std::sort(ids.begin(), ids.end(), [&](int a, int b) {
            const int ba = rowBand.value(a);
            const int bb = rowBand.value(b);
            if (ba != bb)
                return ba < bb;
            const QRectF ra = getRect(a);
            const QRectF rb = getRect(b);
            if (ra.x() != rb.x())
                return ra.x() < rb.x();
            return getId(a) < getId(b);
        });
    };

    auto clampCardWidth = [](double w) -> double {
        if (w < 380.0) return 320.0;
        if (w <= 520.0) return 440.0;
        return 600.0;
    };

    // 1. Collect groups and detect card + nested-group membership BEFORE clamping widths
    QList<int> groupIndices;
    for (int i = 0; i < m_snapshot.nodes.size(); ++i) {
        if (m_snapshot.nodes.at(i).type == "group")
            groupIndices.append(i);
    }

    QHash<int, int> parentGroup;          // child group idx -> smallest containing parent group idx
    QHash<int, QList<int>> groupChildren; // group idx -> direct member card & child group indices
    QSet<int> groupedNodes;

    for (int gi : groupIndices) {
        const CanvasNode &g = m_snapshot.nodes.at(gi);
        const QRectF gr = g.rect();
        const double selfArea = g.width * g.height;
        int bestParent = -1;
        double bestArea = std::numeric_limits<double>::max();
        for (int pi : groupIndices) {
            if (pi == gi)
                continue;
            const QRectF pr = m_snapshot.nodes.at(pi).rect();
            const double pArea = pr.width() * pr.height();
            if (pArea > selfArea && pr.contains(gr) && pArea < bestArea) {
                bestArea = pArea;
                bestParent = pi;
            }
        }
        if (bestParent >= 0) {
            parentGroup.insert(gi, bestParent);
            groupChildren[bestParent].append(gi);
            groupedNodes.insert(gi);
        }
    }

    for (int i = 0; i < m_snapshot.nodes.size(); ++i) {
        const CanvasNode &c = m_snapshot.nodes.at(i);
        if (c.type == "group")
            continue;
        const QPointF center = c.rect().center();
        int bestGroup = -1;
        double bestArea = std::numeric_limits<double>::max();
        for (int gi : groupIndices) {
            const QRectF gr = m_snapshot.nodes.at(gi).rect();
            if (gr.contains(center)) {
                const double area = gr.width() * gr.height();
                if (area < bestArea) {
                    bestArea = area;
                    bestGroup = gi;
                }
            }
        }
        if (bestGroup >= 0) {
            groupChildren[bestGroup].append(i);
            groupedNodes.insert(i);
        }
    }

    // 2. Clamp non-group card widths to nearest preset (320 / 440 / 600)
    for (int i = 0; i < m_snapshot.nodes.size(); ++i) {
        CanvasNode &n = m_snapshot.nodes[i];
        if (n.type != "group")
            n.width = clampCardWidth(n.width);
    }

    // Recursive subtree shifter for groups and their nested descendants
    std::function<void(int, double, double)> shiftSubtree = [&](int idx, double dx, double dy) {
        m_snapshot.nodes[idx].x += dx;
        m_snapshot.nodes[idx].y += dy;
        if (m_snapshot.nodes.at(idx).type == "group") {
            for (int child : groupChildren.value(idx))
                shiftSubtree(child, dx, dy);
        }
    };

    // Helper: monotonic positive de-overlap for a set of rects with required gaps
    auto resolveOverlaps = [&](QList<int> &ids, auto getRect, auto shiftBy, auto gapBetween) {
        sortByRowBands(
            ids,
            getRect,
            [this](int idx) { return m_snapshot.nodes.at(idx).id; },
            32.0);
        for (int pass = 0; pass < 6; ++pass) {
            bool moved = false;
            for (int i = 0; i < ids.size(); ++i) {
                for (int j = i + 1; j < ids.size(); ++j) {
                    const QRectF ri = getRect(ids[i]);
                    const QRectF rj = getRect(ids[j]);
                    const double gap = gapBetween(ids[i], ids[j]);
                    const double overlapX = std::min(ri.right(), rj.right()) - std::max(ri.left(), rj.left()) + gap;
                    const double overlapY = std::min(ri.bottom(), rj.bottom()) - std::max(ri.top(), rj.top()) + gap;
                    if (overlapX > 0.0 && overlapY > 0.0) {
                        if (overlapX <= overlapY) {
                            const double pushX = (ri.right() + gap) - rj.left();
                            if (pushX > 0.0) {
                                shiftBy(ids[j], std::ceil(pushX), 0.0);
                                moved = true;
                            }
                        } else {
                            const double pushY = (ri.bottom() + gap) - rj.top();
                            if (pushY > 0.0) {
                                shiftBy(ids[j], 0.0, std::ceil(pushY));
                                moved = true;
                            }
                        }
                    }
                }
            }
            if (!moved)
                break;
        }
    };

    // 3. Process groups bottom-up (innermost first) and auto-fit group frames
    auto groupDepth = [&](int gi) {
        int depth = 0;
        int cur = gi;
        QSet<int> visited;
        while (parentGroup.contains(cur) && !visited.contains(cur)) {
            visited.insert(cur);
            cur = parentGroup.value(cur);
            ++depth;
        }
        return depth;
    };
    std::sort(groupIndices.begin(), groupIndices.end(), [&](int a, int b) {
        const int da = groupDepth(a);
        const int db = groupDepth(b);
        if (da != db)
            return da > db; // deepest first
        return m_snapshot.nodes.at(a).id < m_snapshot.nodes.at(b).id;
    });

    constexpr double kInnerGap = 24.0;
    constexpr double kPadSide = 24.0;
    constexpr double kPadBottom = 24.0;
    constexpr double kPadTop = 52.0;

    for (int gi : groupIndices) {
        QList<int> children = groupChildren.value(gi);
        if (children.isEmpty())
            continue;
        resolveOverlaps(
            children,
            [this](int idx) { return m_snapshot.nodes.at(idx).rect(); },
            shiftSubtree,
            [](int, int) { return kInnerGap; });

        double minX = m_snapshot.nodes.at(children.first()).x;
        double minY = m_snapshot.nodes.at(children.first()).y;
        double maxX = minX + m_snapshot.nodes.at(children.first()).width;
        double maxY = minY + m_snapshot.nodes.at(children.first()).height;
        for (int mi : children) {
            const CanvasNode &m = m_snapshot.nodes.at(mi);
            minX = std::min(minX, m.x);
            minY = std::min(minY, m.y);
            maxX = std::max(maxX, m.x + m.width);
            maxY = std::max(maxY, m.y + m.height);
        }
        CanvasNode &g = m_snapshot.nodes[gi];
        g.x = std::round(minX - kPadSide);
        g.y = std::round(minY - kPadTop);
        g.width = std::round((maxX - minX) + kPadSide * 2.0);
        g.height = std::round((maxY - minY) + kPadTop + kPadBottom);
    }

    // 4. De-overlap top-level entities rigidly (root groups with subtrees + ungrouped cards)
    QList<int> topLevel;
    for (int gi : groupIndices) {
        if (!parentGroup.contains(gi))
            topLevel.append(gi);
    }
    for (int i = 0; i < m_snapshot.nodes.size(); ++i) {
        if (m_snapshot.nodes.at(i).type != "group" && !groupedNodes.contains(i))
            topLevel.append(i);
    }
    resolveOverlaps(
        topLevel,
        [this](int idx) { return m_snapshot.nodes.at(idx).rect(); },
        shiftSubtree,
        [this](int a, int b) {
            const bool anyGroup = (m_snapshot.nodes.at(a).type == "group")
                               || (m_snapshot.nodes.at(b).type == "group");
            return anyGroup ? 140.0 : 80.0;
        });

    // 5. Re-route every edge's fromSide / toSide to the optimal facing port orbs
    for (CanvasEdge &e : m_snapshot.edges) {
        const CanvasNode *from = findNode(e.fromNode);
        const CanvasNode *to = findNode(e.toNode);
        if (!from || !to)
            continue;
        const QPointF fc = from->rect().center();
        const QPointF tc = to->rect().center();
        const double dx = tc.x() - fc.x();
        const double dy = tc.y() - fc.y();
        if (std::abs(dx) >= std::abs(dy)) {
            e.fromSide = (dx >= 0) ? QStringLiteral("right") : QStringLiteral("left");
            e.toSide = (dx >= 0) ? QStringLiteral("left") : QStringLiteral("right");
        } else {
            e.fromSide = (dy >= 0) ? QStringLiteral("bottom") : QStringLiteral("top");
            e.toSide = (dy >= 0) ? QStringLiteral("top") : QStringLiteral("bottom");
        }
    }

    // 6. Keep groups ordered before cards (larger/outer groups before nested inner groups)
    QList<CanvasNode> groups;
    QList<CanvasNode> others;
    for (const CanvasNode &n : m_snapshot.nodes) {
        if (n.type == "group")
            groups.append(n);
        else
            others.append(n);
    }
    std::sort(groups.begin(), groups.end(), [](const CanvasNode &a, const CanvasNode &b) {
        const double areaA = a.width * a.height;
        const double areaB = b.width * b.height;
        if (areaA != areaB)
            return areaA > areaB;
        return a.id < b.id;
    });
    m_snapshot.nodes = groups + others;

    m_nodeModel.notifyReset();
    pushSnapshot();
    autoSaveIfBacked();
    emit toastRequested(tr("Tidied canvas"));
}

void Backend::tidyLayout() {
    QList<int> targets;
    int targetGroupIdx = -1;

    if (m_selectedNodes.size() >= 2) {
        for (int i = 0; i < m_snapshot.nodes.size(); ++i) {
            const CanvasNode &n = m_snapshot.nodes.at(i);
            if (m_selectedNodes.contains(n.id) && n.type != "group")
                targets.append(i);
        }
    } else if (m_selectedNodes.size() == 1) {
        const int selIdx = indexOfNode(*m_selectedNodes.begin());
        if (selIdx >= 0 && m_snapshot.nodes.at(selIdx).type == "group") {
            targetGroupIdx = selIdx;
            const QRectF gRect = m_snapshot.nodes.at(selIdx).rect();
            for (int i = 0; i < m_snapshot.nodes.size(); ++i) {
                const CanvasNode &n = m_snapshot.nodes.at(i);
                if (n.type != "group" && gRect.contains(n.rect().center()))
                    targets.append(i);
            }
        }
    }

    if (targets.isEmpty() && targetGroupIdx < 0) {
        for (int i = 0; i < m_snapshot.nodes.size(); ++i) {
            if (m_snapshot.nodes.at(i).type != "group")
                targets.append(i);
        }
    }

    if (targets.size() < 2 && targetGroupIdx < 0)
        return;

    if (!targets.isEmpty()) {
        std::sort(targets.begin(), targets.end(), [this](int a, int b) {
            const CanvasNode &na = m_snapshot.nodes.at(a);
            const CanvasNode &nb = m_snapshot.nodes.at(b);
            if (na.y != nb.y)
                return na.y < nb.y;
            if (na.x != nb.x)
                return na.x < nb.x;
            return na.id < nb.id;
        });
        QHash<int, int> rowBand;
        int currentBand = 0;
        double bandAnchorY = m_snapshot.nodes.at(targets.first()).y;
        for (int idx : targets) {
            const double y = m_snapshot.nodes.at(idx).y;
            if (y - bandAnchorY > 48.0) {
                ++currentBand;
                bandAnchorY = y;
            }
            rowBand.insert(idx, currentBand);
        }
        std::sort(targets.begin(), targets.end(), [this, &rowBand](int a, int b) {
            const int ba = rowBand.value(a);
            const int bb = rowBand.value(b);
            if (ba != bb)
                return ba < bb;
            const CanvasNode &na = m_snapshot.nodes.at(a);
            const CanvasNode &nb = m_snapshot.nodes.at(b);
            if (na.x != nb.x)
                return na.x < nb.x;
            return na.id < nb.id;
        });

        double anchorX = m_snapshot.nodes.at(targets.first()).x;
        double anchorY = m_snapshot.nodes.at(targets.first()).y;
        for (int idx : targets) {
            anchorX = std::min(anchorX, m_snapshot.nodes.at(idx).x);
            anchorY = std::min(anchorY, m_snapshot.nodes.at(idx).y);
        }
        anchorX = snapValue(anchorX);
        anchorY = snapValue(anchorY);

        const int cols = std::max(1, static_cast<int>(std::ceil(std::sqrt(static_cast<double>(targets.size())))));
        constexpr double gap = 28.0;
        double curX = anchorX;
        double curY = anchorY;
        double rowHeight = 0.0;

        QSet<QString> tidiedIds;
        for (int i = 0; i < targets.size(); ++i) {
            if (i > 0 && (i % cols) == 0) {
                curX = anchorX;
                curY = snapValue(curY + rowHeight + gap);
                rowHeight = 0.0;
            }
            CanvasNode &n = m_snapshot.nodes[targets.at(i)];
            n.x = snapValue(curX);
            n.y = snapValue(curY);
            tidiedIds.insert(n.id);
            m_nodeModel.notifyNodeChanged(targets.at(i), {NodeModel::XRole, NodeModel::YRole});
            curX += n.width + gap;
            rowHeight = std::max(rowHeight, n.height);
        }

        if (targetGroupIdx >= 0) {
            QRectF bounds = m_snapshot.nodes.at(targets.first()).rect();
            for (int i = 1; i < targets.size(); ++i)
                bounds = bounds.united(m_snapshot.nodes.at(targets.at(i)).rect());
            constexpr double pad = 28.0;
            constexpr double topPad = 44.0;
            CanvasNode &grp = m_snapshot.nodes[targetGroupIdx];
            grp.x = std::round(bounds.left() - pad);
            grp.y = std::round(bounds.top() - topPad);
            grp.width = std::round(bounds.width() + pad * 2);
            grp.height = std::round(bounds.height() + pad + topPad);
            m_nodeModel.notifyNodeChanged(targetGroupIdx, {NodeModel::XRole, NodeModel::YRole, NodeModel::WidthRole, NodeModel::HeightRole});
        }

        for (CanvasEdge &e : m_snapshot.edges) {
            if (!tidiedIds.contains(e.fromNode) || !tidiedIds.contains(e.toNode))
                continue;
            const CanvasNode *from = findNode(e.fromNode);
            const CanvasNode *to = findNode(e.toNode);
            if (!from || !to)
                continue;
            const QPointF d = to->rect().center() - from->rect().center();
            if (std::abs(d.x()) >= std::abs(d.y())) {
                e.fromSide = d.x() >= 0 ? QStringLiteral("right") : QStringLiteral("left");
                e.toSide = oppositeSide(e.fromSide);
            } else {
                e.fromSide = d.y() >= 0 ? QStringLiteral("bottom") : QStringLiteral("top");
                e.toSide = oppositeSide(e.fromSide);
            }
        }
    }

    pushSnapshot();
    emit toastRequested(tr("Tidied layout"));
}

QString Backend::addEdge(const QString &fromNode, const QString &fromSide,
                         const QString &toNode, const QString &toSide) {
    if (fromNode.isEmpty() || toNode.isEmpty() || fromNode == toNode)
        return {};
    if (!findNode(fromNode) || !findNode(toNode))
        return {};

    CanvasEdge edge;
    edge.id = CanvasDocument::generateId();
    edge.fromNode = fromNode;
    edge.fromSide = fromSide;
    edge.toNode = toNode;
    edge.toSide = toSide;
    edge.toEnd = "arrow";
    m_snapshot.edges.append(edge);
    selectEdge(edge.id, false);
    pushSnapshot();
    return edge.id;
}

void Backend::setEdgeLabel(const QString &id, const QString &label) {
    const int idx = indexOfEdge(id);
    if (idx < 0 || m_snapshot.edges[idx].label == label)
        return;
    m_snapshot.edges[idx].label = label;
    emit selectionChanged();
    pushSnapshot();
}

void Backend::cycleEdgeArrows(const QString &id) {
    const int idx = indexOfEdge(id);
    if (idx < 0)
        return;
    CanvasEdge &e = m_snapshot.edges[idx];
    const bool fromArrow = (e.fromEnd == "arrow");
    const bool toArrow = (e.toEnd != "none");

    // Cycle: -> (to) -> <-> (both) -> -- (none) -> <- (from) -> -> (to)
    if (!fromArrow && toArrow) {
        e.fromEnd = "arrow";
        e.toEnd = "arrow";
    } else if (fromArrow && toArrow) {
        e.fromEnd = "none";
        e.toEnd = "none";
    } else if (!fromArrow && !toArrow) {
        e.fromEnd = "arrow";
        e.toEnd = "none";
    } else {
        e.fromEnd = "none";
        e.toEnd = "arrow";
    }
    emit selectionChanged();
    pushSnapshot();
}

void Backend::reverseEdge(const QString &id) {
    const int idx = indexOfEdge(id);
    if (idx < 0)
        return;
    CanvasEdge &e = m_snapshot.edges[idx];
    std::swap(e.fromNode, e.toNode);
    std::swap(e.fromSide, e.toSide);
    emit selectionChanged();
    pushSnapshot();
}

QString Backend::hitTestEdge(double canvasX, double canvasY, double tolerance) const {
    const QPointF pt(canvasX, canvasY);
    double bestDist = tolerance;
    QString bestId;
    for (const CanvasEdge &e : m_snapshot.edges) {
        const CanvasNode *from = findNode(e.fromNode);
        const CanvasNode *to = findNode(e.toNode);
        if (!from || !to)
            continue;
        const double d = CanvasDocument::distanceToEdge(e, *from, *to, pt);
        if (d <= bestDist) {
            bestDist = d;
            bestId = e.id;
        }
    }
    return bestId;
}

QVariantMap Backend::portPosition(const QString &nodeId, const QString &side) const {
    const CanvasNode *n = findNode(nodeId);
    if (!n)
        return {};
    const QPointF p = n->portPoint(side);
    return {{"x", p.x()}, {"y", p.y()}};
}

QVariantMap Backend::nearestPortAt(double canvasX, double canvasY, const QString &excludeNodeId,
                                   double maxDist) const {
    const QPointF pt(canvasX, canvasY);
    double bestDist = maxDist;
    QString bestNode;
    QString bestSide;
    QPointF bestPoint;

    for (int i = m_snapshot.nodes.size() - 1; i >= 0; --i) {
        const CanvasNode &n = m_snapshot.nodes.at(i);
        if (n.id == excludeNodeId)
            continue;
        for (const char *side : {"top", "right", "bottom", "left"}) {
            const QPointF p = n.portPoint(side);
            const double d = QLineF(pt, p).length();
            if (d <= bestDist) {
                bestDist = d;
                bestNode = n.id;
                bestSide = side;
                bestPoint = p;
            }
        }
        // Also snap to nearest side if pointer is inside a node's bounds
        if (bestNode.isEmpty() && n.rect().contains(pt)) {
            const QString s = n.nearestSide(pt);
            bestNode = n.id;
            bestSide = s;
            bestPoint = n.portPoint(s);
            break;
        }
    }

    if (bestNode.isEmpty())
        return {};
    return {{"nodeId", bestNode}, {"side", bestSide}, {"x", bestPoint.x()}, {"y", bestPoint.y()}};
}

QVariantMap Backend::contentBounds() const {
    if (m_snapshot.nodes.isEmpty())
        return {{"empty", true}};
    QRectF bounds = m_snapshot.nodes.first().rect();
    for (int i = 1; i < m_snapshot.nodes.size(); ++i)
        bounds = bounds.united(m_snapshot.nodes.at(i).rect());
    return {
        {"empty", false},
        {"x", bounds.x()},
        {"y", bounds.y()},
        {"width", bounds.width()},
        {"height", bounds.height()},
    };
}

QString Backend::resolveLocalFilePath(const QString &filePath) const {
    if (filePath.isEmpty())
        return {};
    if (!QFileInfo(filePath).isRelative())
        return filePath;

    const QString canvasRel = QDir(startDirectory()).filePath(filePath);
    if (QFileInfo::exists(canvasRel))
        return canvasRel;

    const QString vaultRoot = findObsidianVaultRoot();
    if (!vaultRoot.isEmpty()) {
        const QString vaultRel = QDir(vaultRoot).filePath(filePath);
        if (QFileInfo::exists(vaultRel))
            return vaultRel;

        const QString attach = obsidianAttachmentFolder(vaultRoot);
        if (!attach.isEmpty()) {
            const QString attachBase = (attach == QStringLiteral("./") || attach.startsWith(QStringLiteral("./")))
                                           ? QDir(startDirectory()).filePath(attach)
                                           : QDir(vaultRoot).filePath(attach);
            const QString attachRel = QDir(attachBase).filePath(filePath);
            if (QFileInfo::exists(attachRel))
                return attachRel;
        }
    }
    return canvasRel;
}

void Backend::syncLinkedFileWatches() {
    QSet<QString> desired;
    for (const CanvasNode &n : m_snapshot.nodes) {
        if (n.type == "file" && !n.file.isEmpty()) {
            const QString p = resolveLocalFilePath(n.file);
            if (QFileInfo::exists(p) && QFileInfo(p).isFile())
                desired.insert(QFileInfo(p).canonicalFilePath());
        } else if (n.type == "group" && !n.background.isEmpty()) {
            const QString p = resolveLocalFilePath(n.background);
            if (QFileInfo::exists(p) && QFileInfo(p).isFile())
                desired.insert(QFileInfo(p).canonicalFilePath());
        }
    }

    const QStringList current = m_linkedFileWatcher.files();
    QStringList toRemove;
    for (const QString &p : current) {
        if (!desired.contains(p))
            toRemove.append(p);
        else
            desired.remove(p);
    }
    if (!toRemove.isEmpty())
        m_linkedFileWatcher.removePaths(toRemove);
    for (const QString &p : desired)
        m_linkedFileWatcher.addPath(p);
}

void Backend::onLinkedFileChanged() {
    // Re-arm paths after atomic editor replacements, then bump revision.
    const QStringList existing = m_linkedFileWatcher.files();
    if (!existing.isEmpty())
        m_linkedFileWatcher.removePaths(existing);
    syncLinkedFileWatches();
    ++m_linkedFileRevision;
    emit linkedFilesChanged();
}

QString Backend::readFilePreview(const QString &filePath) const {
    return readFileContent(filePath);
}

QString Backend::readFileContent(const QString &filePath, const QString &subpath, int maxBytes) const {
    const QString resolved = resolveLocalFilePath(filePath);
    if (resolved.isEmpty())
        return {};
    QFile f(resolved);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
        return {};
    QString content = QString::fromUtf8(f.read(std::max(1024, maxBytes)));
    if (!subpath.isEmpty() && RichContent::classifyFile(resolved) == "markdown")
        content = RichContent::extractMarkdownSubpath(content, subpath);
    return content;
}

QString Backend::resolveFileUrl(const QString &filePath) const {
    const QString resolved = resolveLocalFilePath(filePath);
    if (resolved.isEmpty() || !QFileInfo::exists(resolved))
        return {};
    return QUrl::fromLocalFile(QFileInfo(resolved).absoluteFilePath()).toString();
}

QString Backend::fileKind(const QString &filePath) const {
    return RichContent::classifyFile(filePath);
}

bool Backend::textNeedsWebView(const QString &text) const {
    return RichContent::needsWebEngine(text);
}

QString Backend::canvasBaseUrl() const {
    return QUrl::fromLocalFile(startDirectory() + QLatin1Char('/')).toString();
}

QString Backend::renderMarkdownRichText(const QString &text, const QVariantMap &palette,
                                        bool interactiveTasks) const {
    return RichContent::markdownToRichText(text, startDirectory(), RichPalette::fromVariantMap(palette),
                                           0, interactiveTasks);
}

QString Backend::renderWebCardHtml(const QString &text, const QVariantMap &palette) const {
    return RichContent::buildWebDocument(text, startDirectory(), RichPalette::fromVariantMap(palette));
}

bool Backend::toggleNodeTask(const QString &nodeId, int taskIndex) {
    const int row = indexOfNode(nodeId);
    if (row < 0 || m_snapshot.nodes[row].type != "text")
        return false;
    bool toggled = false;
    const QString updated = RichContent::toggleMarkdownTask(m_snapshot.nodes[row].text, taskIndex, &toggled);
    if (!toggled || updated == m_snapshot.nodes[row].text)
        return false;
    m_snapshot.nodes[row].text = updated;
    m_nodeModel.notifyNodeChanged(row, {NodeModel::TextRole});
    pushSnapshot();
    return true;
}

bool Backend::activateLink(const QString &sourceNodeId, const QString &href) {
    if (href.startsWith(QStringLiteral("canvas-task://"), Qt::CaseInsensitive)) {
        bool ok = false;
        const int idx = href.mid(14).toInt(&ok);
        return ok ? toggleNodeTask(sourceNodeId, idx) : false;
    }
    if (href.startsWith("http://", Qt::CaseInsensitive)
        || href.startsWith("https://", Qt::CaseInsensitive)
        || href.startsWith("mailto:", Qt::CaseInsensitive)) {
        QDesktopServices::openUrl(QUrl(href));
        return true;
    }

    QString rawTarget = href;
    if (rawTarget.startsWith("canvas-wiki://", Qt::CaseInsensitive))
        rawTarget = QUrl::fromPercentEncoding(rawTarget.mid(14).toUtf8());
    else if (rawTarget.startsWith("canvas-file://", Qt::CaseInsensitive))
        rawTarget = QUrl::fromPercentEncoding(rawTarget.mid(14).toUtf8());

    const int hashIdx = rawTarget.indexOf('#');
    const QString pathPart = (hashIdx >= 0 ? rawTarget.left(hashIdx) : rawTarget).trimmed();
    const QString subpathPart = (hashIdx >= 0 ? rawTarget.mid(hashIdx) : QString()).trimmed();

    const QString resolved = RichContent::resolveWikiOrFilePath(pathPart, startDirectory());
    if (resolved.isEmpty()) {
        emit toastRequested(tr("File not found: %1").arg(pathPart));
        return false;
    }

    const QString targetCanon = QFileInfo(resolved).canonicalFilePath();
    for (const CanvasNode &n : m_snapshot.nodes) {
        if (n.type != "file")
            continue;
        const QString existingResolved = resolveLocalFilePath(n.file);
        if (!existingResolved.isEmpty()
            && QFileInfo(existingResolved).canonicalFilePath() == targetCanon
            && n.subpath == subpathPart) {
            selectNode(n.id, false);
            emit focusNodeRequested(n.id);
            return true;
        }
    }

    CanvasNode node;
    node.id = CanvasDocument::generateId();
    node.type = "file";
    node.width = 340;
    node.height = 240;
    node.file = makeRelativeIfUnderCanvas(resolved);
    node.subpath = subpathPart;

    if (const CanvasNode *src = findNode(sourceNodeId)) {
        node.x = std::round(src->x + src->width + 60.0);
        node.y = std::round(src->y);
    } else {
        node.x = -170;
        node.y = -120;
    }

    const int row = m_snapshot.nodes.size();
    m_nodeModel.beginInsert(row);
    m_snapshot.nodes.append(node);
    m_nodeModel.endInsert();

    if (!sourceNodeId.isEmpty() && findNode(sourceNodeId)) {
        CanvasEdge edge;
        edge.id = CanvasDocument::generateId();
        edge.fromNode = sourceNodeId;
        edge.fromSide = QStringLiteral("right");
        edge.toNode = node.id;
        edge.toSide = QStringLiteral("left");
        edge.toEnd = QStringLiteral("arrow");
        m_snapshot.edges.append(edge);
    }

    selectNode(node.id, false);
    pushSnapshot();
    emit focusNodeRequested(node.id);
    emit toastRequested(tr("Opened %1").arg(QFileInfo(resolved).fileName()));
    return true;
}
