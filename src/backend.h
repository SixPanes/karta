#pragma once

#include "canvasdocument.h"
#include "filepicker.h"

#include <QAbstractListModel>
#include <QFileSystemWatcher>
#include <QHash>
#include <QObject>
#include <QPointF>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>
#include <memory>

class Backend;

class NodeModel : public QAbstractListModel {
    Q_OBJECT

public:
    enum Roles {
        IdRole = Qt::UserRole + 1,
        TypeRole,
        XRole,
        YRole,
        WidthRole,
        HeightRole,
        ColorRole,
        ResolvedColorRole,
        TextRole,
        FileRole,
        SubpathRole,
        UrlRole,
        LabelRole,
        BackgroundRole,
        BackgroundStyleRole,
        ShortIdRole,
        SelectedRole,
        ZOrderRole
    };

    explicit NodeModel(Backend *backend);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    void notifyReset();
    void notifyNodeChanged(int row, const QList<int> &roles = {});
    void beginInsert(int row);
    void endInsert();
    void beginRemove(int row);
    void endRemove();

private:
    Backend *m_backend;
};

class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject *nodeModel READ nodeModel CONSTANT)
    Q_PROPERTY(QString filePath READ filePath NOTIFY documentChanged)
    Q_PROPERTY(QString fileName READ fileName NOTIFY documentChanged)
    Q_PROPERTY(bool dirty READ dirty NOTIFY dirtyChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY historyChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY historyChanged)
    Q_PROPERTY(int nodeCount READ nodeCount NOTIFY graphChanged)
    Q_PROPERTY(int edgeCount READ edgeCount NOTIFY graphChanged)
    Q_PROPERTY(int selectedNodeCount READ selectedNodeCount NOTIFY selectionChanged)
    Q_PROPERTY(int selectedEdgeCount READ selectedEdgeCount NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedEdgeId READ selectedEdgeId NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedEdgeLabel READ selectedEdgeLabel NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedEdgeArrowStyle READ selectedEdgeArrowStyle NOTIFY selectionChanged)
    Q_PROPERTY(QString singleSelectedNodeId READ singleSelectedNodeId NOTIFY selectionChanged)
    Q_PROPERTY(QString singleSelectedNodeType READ singleSelectedNodeType NOTIFY selectionChanged)
    Q_PROPERTY(QString singleSelectedShortId READ singleSelectedShortId NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedColor READ selectedColor NOTIFY selectionChanged)
    Q_PROPERTY(bool snapToGrid READ snapToGrid WRITE setSnapToGrid NOTIFY snapChanged)
    Q_PROPERTY(QVariantList activeGuides READ activeGuides NOTIFY guidesChanged)
    Q_PROPERTY(QVariantList minimapNodes READ minimapNodes NOTIFY graphChanged)
    Q_PROPERTY(int linkedFileRevision READ linkedFileRevision NOTIFY linkedFilesChanged)
    Q_PROPERTY(int externalAssetCount READ externalAssetCount NOTIFY graphChanged)
    Q_PROPERTY(bool canvasHasWebContent READ canvasHasWebContent NOTIFY graphChanged)
    Q_PROPERTY(bool canvasTrusted READ canvasTrusted NOTIFY trustChanged)
    Q_PROPERTY(bool trustPromptVisible READ trustPromptVisible NOTIFY trustChanged)
    Q_PROPERTY(bool editingActive READ editingActive WRITE setEditingActive NOTIFY editingActiveChanged)
    Q_PROPERTY(bool autoSavePaused READ autoSavePaused WRITE setAutoSavePaused NOTIFY autoSavePausedChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY errorChanged)

public:
    explicit Backend(std::unique_ptr<FilePicker> picker = nullptr, QObject *parent = nullptr);

    QObject *nodeModel() { return &m_nodeModel; }
    QString filePath() const { return m_filePath; }
    QString fileName() const;
    bool dirty() const { return m_dirty; }
    bool canUndo() const { return m_historyIndex > 0; }
    bool canRedo() const { return m_historyIndex + 1 < m_history.size(); }
    int nodeCount() const { return m_snapshot.nodes.size(); }
    int edgeCount() const { return m_snapshot.edges.size(); }
    int selectedNodeCount() const { return m_selectedNodes.size(); }
    int selectedEdgeCount() const { return m_selectedEdges.size(); }
    QString selectedEdgeId() const;
    QString selectedEdgeLabel() const;
    QString selectedEdgeArrowStyle() const;
    QString singleSelectedNodeId() const;
    QString singleSelectedNodeType() const;
    QString singleSelectedShortId() const;
    QString selectedColor() const;
    bool snapToGrid() const { return m_snapToGrid; }
    void setSnapToGrid(bool snap);
    QVariantList activeGuides() const { return m_activeGuides; }
    QVariantList minimapNodes() const;
    int linkedFileRevision() const { return m_linkedFileRevision; }
    int externalAssetCount() const;
    bool canvasHasWebContent() const;
    bool canvasTrusted() const { return m_canvasTrusted; }
    bool trustPromptVisible() const { return !m_filePath.isEmpty() && canvasHasWebContent() && !m_canvasTrusted && !m_trustPromptDismissed; }
    bool editingActive() const { return m_editingActive; }
    void setEditingActive(bool active);
    bool autoSavePaused() const { return m_autoSavePaused; }
    void setAutoSavePaused(bool paused);
    QString lastError() const { return m_lastError; }

    const QList<CanvasNode> &nodes() const { return m_snapshot.nodes; }
    const QList<CanvasEdge> &edges() const { return m_snapshot.edges; }
    bool isNodeSelected(const QString &id) const { return m_selectedNodes.contains(id); }
    bool isEdgeSelected(const QString &id) const { return m_selectedEdges.contains(id); }
    const CanvasNode *findNode(const QString &id) const;
    const CanvasEdge *findEdge(const QString &id) const;

    // File operations
    Q_INVOKABLE void newCanvas();
    Q_INVOKABLE void openFile();
    Q_INVOKABLE bool loadFromFile(const QString &path);
    Q_INVOKABLE void save();
    Q_INVOKABLE void saveAs();
    Q_INVOKABLE bool saveToFile(const QString &path);
    Q_INVOKABLE void autoSaveIfBacked();
    Q_INVOKABLE void flushEditors();
    Q_INVOKABLE void trustActiveCanvas();
    Q_INVOKABLE void forgetCanvasTrust();
    Q_INVOKABLE void keepActiveCanvasSafe();
    Q_INVOKABLE bool isNodeWebApproved(const QString &nodeId) const;
    Q_INVOKABLE void approveNodeWebForSession(const QString &nodeId);
    Q_INVOKABLE void clearError();

    // History
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    Q_INVOKABLE void beginInteraction();
    Q_INVOKABLE void commitInteraction();

    // Selection
    Q_INVOKABLE void selectNode(const QString &id, bool additive = false);
    Q_INVOKABLE void selectGroupWithContents(const QString &groupId);
    Q_INVOKABLE void selectEdge(const QString &id, bool additive = false);
    Q_INVOKABLE void selectInRect(double x, double y, double w, double h, bool additive = false);
    Q_INVOKABLE void selectAll();
    Q_INVOKABLE void clearSelection();

    // Node mutations
    Q_INVOKABLE QString addTextNode(double centerX, double centerY, const QString &text = {});
    Q_INVOKABLE QString addGroupNode(double centerX, double centerY, const QString &label = {});
    Q_INVOKABLE QString addLinkNode(double centerX, double centerY, const QString &url = {});
    Q_INVOKABLE QString addFileNode(double centerX, double centerY, const QString &file = {});
    Q_INVOKABLE void pickAndAddFileNode(double centerX, double centerY);

    Q_INVOKABLE void moveNode(const QString &id, double x, double y);
    Q_INVOKABLE void moveSelectedNodes(double dx, double dy);
    Q_INVOKABLE void beginMove(const QString &draggedNodeId, bool moveGroupContents = true);
    Q_INVOKABLE void updateMove(double totalDx, double totalDy, bool bypassSnap = false);
    Q_INVOKABLE void endMove();
    Q_INVOKABLE void nudgeSelected(double dx, double dy);

    Q_INVOKABLE void resizeNode(const QString &id, double x, double y, double width, double height);
    Q_INVOKABLE void setNodeWidth(const QString &id, double width);
    Q_INVOKABLE void resizeNodeWithSnap(const QString &id, double origX, double origY, double origW, double origH,
                                        double dx, double dy, bool left, bool top, bool right, bool bottom,
                                        bool bypassSnap = false);
    Q_INVOKABLE void setNodeText(const QString &id, const QString &text);
    Q_INVOKABLE void setNodeLabel(const QString &id, const QString &label);
    Q_INVOKABLE void setNodeUrl(const QString &id, const QString &url);
    Q_INVOKABLE void setNodeFile(const QString &id, const QString &file, const QString &subpath = {});
    Q_INVOKABLE void setSelectedColor(const QString &color);
    Q_INVOKABLE void deleteSelected();
    Q_INVOKABLE void duplicateSelected();
    Q_INVOKABLE void duplicateSelectedWithOffset(double dx, double dy);
    Q_INVOKABLE QVariantList selectedNodeRects() const;
    Q_INVOKABLE QVariantMap snapOffsetForNode(const QString &id, double dx, double dy, bool bypassSnap = false) const;

    // Quick-branch
    Q_INVOKABLE QString branchFromPort(const QString &fromNodeId, const QString &fromSide,
                                       double dropX, double dropY);
    Q_INVOKABLE QString branchFromSide(const QString &fromNodeId, const QString &fromSide);
    Q_INVOKABLE QString branchFromSelected();

    // Clipboard & external drop
    Q_INVOKABLE bool copySelectedToClipboard();
    Q_INVOKABLE bool cutSelectedToClipboard();
    Q_INVOKABLE int pasteFromClipboard(double targetX, double targetY);
    Q_INVOKABLE int pasteText(const QString &text, double targetX, double targetY);
    Q_INVOKABLE void copyTextToClipboard(const QString &text);
    Q_INVOKABLE int dropExternalData(const QStringList &urls, const QString &plainText,
                                     double dropX, double dropY);

    // Search, layout & z-order
    Q_INVOKABLE QVariantList searchNodes(const QString &query) const;
    Q_INVOKABLE QVariantMap nodeBounds(const QString &id) const;
    Q_INVOKABLE QVariantMap selectionBounds() const;
    Q_INVOKABLE void bringSelectedForward();
    Q_INVOKABLE void sendSelectedBackward();
    Q_INVOKABLE void alignSelected(const QString &mode);
    Q_INVOKABLE void tidyLayout();
    Q_INVOKABLE void tidyCanvas();

    // Edge mutations & queries
    Q_INVOKABLE QString addEdge(const QString &fromNode, const QString &fromSide,
                                const QString &toNode, const QString &toSide);
    Q_INVOKABLE void setEdgeLabel(const QString &id, const QString &label);
    Q_INVOKABLE void cycleEdgeArrows(const QString &id);
    Q_INVOKABLE void reverseEdge(const QString &id);
    Q_INVOKABLE QString hitTestEdge(double canvasX, double canvasY, double tolerance = 10.0) const;
    Q_INVOKABLE QVariantMap portPosition(const QString &nodeId, const QString &side) const;
    Q_INVOKABLE QVariantMap nearestPortAt(double canvasX, double canvasY, const QString &excludeNodeId = {},
                                          double maxDist = 28.0) const;

    // Viewport helper: bounding box of all nodes (or empty if no nodes)
    Q_INVOKABLE QVariantMap contentBounds() const;

    // File node & rich content helpers
    Q_INVOKABLE QString readFilePreview(const QString &filePath) const;
    Q_INVOKABLE QString readFileContent(const QString &filePath, const QString &subpath = {}, int maxBytes = 65536) const;
    Q_INVOKABLE QString resolveFileUrl(const QString &filePath) const;
    Q_INVOKABLE QString resolveLocalFilePath(const QString &filePath) const;
    Q_INVOKABLE bool isExternalFile(const QString &filePath) const;
    Q_INVOKABLE bool collectNodeAsset(const QString &nodeId);
    Q_INVOKABLE int collectExternalAssets();
    Q_INVOKABLE QString fileKind(const QString &filePath) const;
    Q_INVOKABLE bool textNeedsWebView(const QString &text) const;
    Q_INVOKABLE QString canvasBaseUrl() const;
    Q_INVOKABLE QString renderMarkdownRichText(const QString &text, const QVariantMap &palette,
                                               bool interactiveTasks = false) const;
    Q_INVOKABLE QString renderWebCardHtml(const QString &text, const QVariantMap &palette) const;
    Q_INVOKABLE bool toggleNodeTask(const QString &nodeId, int taskIndex);
    Q_INVOKABLE bool activateLink(const QString &sourceNodeId, const QString &href);

signals:
    void documentChanged();
    void fileReloaded();
    void dirtyChanged();
    void historyChanged();
    void graphChanged();
    void selectionChanged();
    void snapChanged();
    void guidesChanged();
    void errorChanged();
    void linkedFilesChanged();
    void trustChanged();
    void editingActiveChanged();
    void autoSavePausedChanged();
    void flushEditorsRequested();
    void saveConflictDetected();
    void requestEditNode(const QString &nodeId);
    void focusNodeRequested(const QString &nodeId);
    void toastRequested(const QString &message);

private:
    int indexOfNode(const QString &id) const;
    int indexOfEdge(const QString &id) const;
    void pushSnapshot();
    void setDirty(bool dirty);
    void setError(const QString &message);
    void clearGuides();
    QString startDirectory() const;
    QString findObsidianVaultRoot() const;
    QString obsidianAttachmentFolder(const QString &vaultRoot) const;
    QString defaultAttachmentDir() const;
    QString makeRelativeIfUnderCanvas(const QString &path) const;
    QString copyExternalFileToLocal(const QString &sourcePath, const QString &destDir, QString *outError) const;
    void watchActiveFile();
    void onWatchedFileChanged();
    void syncLinkedFileWatches();
    void onLinkedFileChanged();
    void refreshTrustState();
    QString canonicalPathForTrust(const QString &path) const;
    QStringList loadTrustedPaths() const;
    bool saveTrustedPaths(const QStringList &paths) const;

    std::unique_ptr<FilePicker> m_picker;
    NodeModel m_nodeModel;
    CanvasSnapshot m_snapshot;
    QVector<CanvasSnapshot> m_history;
    int m_historyIndex = 0;
    int m_savedHistoryIndex = 0;
    bool m_inInteraction = false;

    bool m_snapToGrid = true;
    QString m_movePrimaryId;
    QHash<QString, QPointF> m_moveOrigPos;
    QVariantList m_activeGuides;

    QSet<QString> m_selectedNodes;
    QSet<QString> m_selectedEdges;
    QString m_filePath;
    QByteArray m_lastDiskBytes;
    QFileSystemWatcher m_fileWatcher;
    QTimer m_fileReloadDebounce;
    QFileSystemWatcher m_linkedFileWatcher;
    QTimer m_linkedFileDebounce;
    int m_linkedFileRevision = 0;
    QTimer m_autoSaveDebounce;
    bool m_dirty = false;
    bool m_editingActive = false;
    bool m_autoSavePaused = false;
    bool m_canvasTrusted = false;
    bool m_trustPromptDismissed = false;
    QSet<QString> m_sessionApprovedNodes;
    QString m_lastError;
};
