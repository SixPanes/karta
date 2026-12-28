#include <QAbstractTextDocumentLayout>
#include <QClipboard>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQmlError>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSaveFile>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextFragment>
#include <QWheelEvent>
#include <QtTest>
#include <algorithm>
#include <cmath>
#include <fcntl.h>
#include <memory>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#include "canvas_tests.h"

#include "backend.h"
#include "canvasdocument.h"
#include "edgecanvasitem.h"
#include "filepicker.h"
#include "gridcanvasitem.h"
#include "markdowneditor/livemarkdownhighlighter.h"
#include "markdowneditor/markdownblockops.h"
#include "richcontent.h"
#include "theme.h"
#include "translator.h"

namespace {

class FakeFilePicker : public FilePicker {
public:
    QString nextOpenPath;
    QString nextSavePath;
    QString nextAnyPath;

    void openCanvas(const QString &, const QString &, Callback cb) override { cb(nextOpenPath, {}); }
    void saveCanvas(const QString &, const QString &, const QString &, Callback cb) override { cb(nextSavePath, {}); }
    void openAnyFile(const QString &, const QString &, Callback cb) override { cb(nextAnyPath, {}); }
};

QQuickItem *findNodeItem(QQuickWindow *win, const QString &nodeId) {
    QList<QQuickItem *> stack{win->contentItem()};
    while (!stack.isEmpty()) {
        QQuickItem *cur = stack.takeLast();
        if (cur->property("nodeId").toString() == nodeId)
            return cur;
        stack.append(cur->childItems());
    }
    return nullptr;
}

QQuickItem *findItemByObjectName(QQuickItem *root, const QString &name) {
    if (!root)
        return nullptr;
    QList<QQuickItem *> stack{root};
    while (!stack.isEmpty()) {
        QQuickItem *cur = stack.takeLast();
        if (cur->objectName() == name)
            return cur;
        stack.append(cur->childItems());
    }
    return nullptr;
}

} // namespace

void CanvasTests::initTestCase() {
    if (qEnvironmentVariable("KARTA_HW_VIDEO") != QLatin1String("1")) {
        if (!qEnvironmentVariableIsSet("QT_FFMPEG_DECODING_HW_DEVICE_TYPES"))
            qputenv("QT_FFMPEG_DECODING_HW_DEVICE_TYPES", "");
        if (!qEnvironmentVariableIsSet("QT_FFMPEG_ENCODING_HW_DEVICE_TYPES"))
            qputenv("QT_FFMPEG_ENCODING_HW_DEVICE_TYPES", "");
    }
    QQuickStyle::setStyle("Material");
    qmlRegisterType<GridCanvasItem>("Canvas", 1, 0, "GridCanvas");
    qmlRegisterType<EdgeCanvasItem>("Canvas", 1, 0, "EdgeCanvas");
    qmlRegisterType<LiveMarkdownHighlighter>("MarkdownEditor", 1, 0, "LiveMarkdownHighlighter");
    qmlRegisterType<MarkdownBlockOps>("MarkdownEditor", 1, 0, "MarkdownBlockOps");
}

void CanvasTests::documentRoundTripsJsonCanvas() {
    const QByteArray sample = R"({
        "x_custom": 42,
        "nodes": [
            {"id": "g1", "type": "group", "x": -20, "y": -30, "width": 500, "height": 300, "label": "Ideas", "color": "6"},
            {"id": "n1", "type": "text", "x": 0, "y": 0, "width": 220, "height": 120, "text": "Hello Canvas", "color": "3"},
            {"id": "n2", "type": "link", "x": 260, "y": 10, "width": 200, "height": 90, "url": "https://jsoncanvas.org"},
            {"id": "n3", "type": "file", "x": 10, "y": 150, "width": 200, "height": 100, "file": "notes/readme.md", "subpath": "#Intro"}
        ],
        "edges": [
            {"id": "e1", "fromNode": "n1", "fromSide": "right", "toNode": "n2", "toSide": "left", "toEnd": "arrow", "label": "spec", "color": "4"}
        ]
    })";

    CanvasSnapshot snap;
    QString err;
    QVERIFY2(CanvasDocument::fromJson(sample, &snap, &err), qPrintable(err));
    QCOMPARE(snap.nodes.size(), 4);
    QCOMPARE(snap.edges.size(), 1);
    QCOMPARE(snap.extraRoot.value("x_custom").toInt(), 42);

    const QByteArray out = CanvasDocument::toJson(snap);
    QVERIFY(CanvasDocument::validate(out).valid);

    CanvasSnapshot reloaded;
    QVERIFY(CanvasDocument::fromJson(out, &reloaded));
    QCOMPARE(reloaded.nodes.size(), 4);
    QCOMPARE(reloaded.nodes[1].text, QString("Hello Canvas"));
    QCOMPARE(reloaded.nodes[2].url, QString("https://jsoncanvas.org"));
    QCOMPARE(reloaded.nodes[3].subpath, QString("#Intro"));
    QCOMPARE(reloaded.edges[0].label, QString("spec"));
    QCOMPARE(reloaded.extraRoot.value("x_custom").toInt(), 42);
}

void CanvasTests::documentValidatesSpec() {
    QVERIFY(CanvasDocument::validate(R"({"nodes":[],"edges":[]})").valid);
    QVERIFY(!CanvasDocument::validate("not json").valid);
    QVERIFY(!CanvasDocument::validate(R"({"nodes":[{"id":"a","type":"bogus","x":0,"y":0,"width":10,"height":10}]})").valid);
    QVERIFY(!CanvasDocument::validate(R"({"nodes":[{"id":"a","type":"text","x":0,"y":0,"width":10,"height":10,"text":"x"}],"edges":[{"id":"e1","fromNode":"a","toNode":"missing"}]})").valid);
}

void CanvasTests::backendAddMoveResizeUndoRedo() {
    Backend backend(std::make_unique<FakeFilePicker>());
    QCOMPARE(backend.nodeCount(), 0);
    QVERIFY(!backend.dirty());

    const QString n1 = backend.addTextNode(100, 100, "First");
    QCOMPARE(backend.nodeCount(), 1);
    QVERIFY(backend.dirty());
    QVERIFY(backend.canUndo());

    backend.beginInteraction();
    backend.moveSelectedNodes(40, -20);
    backend.commitInteraction();
    QCOMPARE(backend.findNode(n1)->x, 100 - 130 + 40);

    backend.resizeNode(n1, 10, 20, 300, 180);
    QCOMPARE(backend.findNode(n1)->width, 300.0);

    backend.setSelectedColor("2");
    QCOMPARE(backend.findNode(n1)->color, QString("2"));

    const QString g1 = backend.addGroupNode(0, 0, "Wrap");
    QVERIFY(backend.findNode(g1)->width > 200);

    backend.duplicateSelected();
    QCOMPARE(backend.nodeCount(), 3);

    backend.undo();
    QCOMPARE(backend.nodeCount(), 2);
    backend.redo();
    QCOMPARE(backend.nodeCount(), 3);

    backend.selectAll();
    backend.deleteSelected();
    QCOMPARE(backend.nodeCount(), 0);
}

void CanvasTests::backendSavesAndLoadsWithInjectedPicker() {
    QTemporaryDir dir;
    const QString target = dir.filePath("board.canvas");

    auto picker = std::make_unique<FakeFilePicker>();
    picker->nextSavePath = target;
    picker->nextOpenPath = target;

    Backend backend(std::move(picker));
    const QString a = backend.addTextNode(0, 0, "Alpha");
    const QString b = backend.addTextNode(340, 0, "Beta");
    backend.addEdge(a, "right", b, "left");
    backend.saveAs();

    QVERIFY(QFile::exists(target));
    QVERIFY(!backend.dirty());
    QCOMPARE(backend.fileName(), QString("board.canvas"));

    auto picker2 = std::make_unique<FakeFilePicker>();
    picker2->nextOpenPath = target;
    Backend backend2(std::move(picker2));
    backend2.openFile();
    QCOMPARE(backend2.nodeCount(), 2);
    QCOMPARE(backend2.edgeCount(), 1);
    QVERIFY(!backend2.dirty());
}

void CanvasTests::backendHitTestsEdgesAndPorts() {
    Backend backend(std::make_unique<FakeFilePicker>());
    const QString a = backend.addTextNode(0, 0, "A");
    const QString b = backend.addTextNode(400, 0, "B");
    const QString e = backend.addEdge(a, "right", b, "left");
    QVERIFY(!e.isEmpty());

    const QString hit = backend.hitTestEdge(200, 0, 12.0);
    QCOMPARE(hit, e);
    QVERIFY(backend.hitTestEdge(200, 200, 12.0).isEmpty());

    backend.cycleEdgeArrows(e);
    QCOMPARE(backend.findEdge(e)->fromEnd, QString("arrow"));
    QCOMPARE(backend.findEdge(e)->toEnd, QString("arrow"));

    const QVariantMap snap = backend.nearestPortAt(270, 0, a, 20.0);
    QCOMPARE(snap.value("nodeId").toString(), b);
    QCOMPARE(snap.value("side").toString(), QString("left"));
}

void CanvasTests::backendWatchesExternalFileChanges() {
    QTemporaryDir dir;
    const QString path = dir.filePath("live.canvas");
    write(path, R"({"nodes":[{"id":"n1","type":"text","x":0,"y":0,"width":200,"height":100,"text":"Before"}],"edges":[]})");

    Backend backend(std::make_unique<FakeFilePicker>());
    QVERIFY(backend.loadFromFile(path));
    QCOMPARE(backend.nodeCount(), 1);
    QCOMPARE(backend.findNode("n1")->text, QString("Before"));

    write(path, R"({"nodes":[{"id":"n1","type":"text","x":0,"y":0,"width":200,"height":100,"text":"After"},{"id":"n2","type":"text","x":240,"y":0,"width":200,"height":100,"text":"Added"}],"edges":[]})");
    QTRY_COMPARE(backend.nodeCount(), 2);
    QCOMPARE(backend.findNode("n1")->text, QString("After"));
    QVERIFY(!backend.dirty());
}

void CanvasTests::backendRejectsLossyCanvas_data() {
    QTest::addColumn<QByteArray>("invalid");
    QTest::addColumn<QString>("field");
    QTest::newRow("nodes-object") << QByteArray(R"({"nodes":{"a":{"text":"keep"}}})") << QString("nodes");
    QTest::newRow("edges-null") << QByteArray(R"({"edges":null})") << QString("edges");
    QTest::newRow("mixed-nodes") << QByteArray(R"({"nodes":[{"id":"a","text":"keep"},42]})") << QString("nodes[1]");
    QTest::newRow("mixed-edges") << QByteArray(R"({"edges":[{"id":"e","fromNode":"a","toNode":"b"},null]})") << QString("edges[1]");
}

void CanvasTests::backendRejectsLossyCanvas() {
    QFETCH(QByteArray, invalid);
    QFETCH(QString, field);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath("active.canvas");
    const QString other = dir.filePath("other.canvas");
    write(path, R"({"nodes":[{"id":"original","type":"text","text":"Before"}]})");
    write(other, invalid);
    Backend backend;
    QVERIFY(backend.loadFromFile(path));
    QVERIFY(!backend.loadFromFile(other));
    QVERIFY(backend.lastError().contains(field));
    QCOMPARE(backend.filePath(), path);

    QSignalSpy reloads(&backend, &Backend::fileReloaded);
    write(path, invalid);
    QTest::qWait(300); // Allow the 120 ms watcher debounce to run while clean.
    QCOMPARE(reloads.count(), 0);
    QVERIFY(backend.findNode("original"));
    QSignalSpy conflicts(&backend, &Backend::saveConflictDetected);
    backend.setNodeText("original", "Unrelated edit");
    QTRY_VERIFY_WITH_TIMEOUT(!conflicts.isEmpty(), 2000);
    QVERIFY(backend.dirty());
    for (const QString &target : {path, other}) {
        QFile file(target);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), invalid);
    }
}

void CanvasTests::documentPreservesExtensionsWithOmittedArrays() {
    CanvasSnapshot snapshot;
    QVERIFY(CanvasDocument::fromJson(R"({"vendor":true,"nodes":[{"id":"a","custom":42}]})", &snapshot));
    const QJsonObject root = QJsonDocument::fromJson(CanvasDocument::toJson(snapshot)).object();
    QVERIFY(root.value("vendor").toBool());
    QCOMPARE(root.value("nodes").toArray().at(0).toObject().value("custom").toInt(), 42);
    QVERIFY(snapshot.edges.isEmpty());
    QVERIFY(CanvasDocument::fromJson(R"({"edges":[{"id":"e","custom":true}]})", &snapshot));
    QVERIFY(snapshot.nodes.isEmpty());
    QVERIFY(snapshot.edges.first().extra.value("custom").toBool());
}

void CanvasTests::backendAutoSavesWhenBacked() {
    QTemporaryDir dir;
    const QString path = dir.filePath("auto.canvas");
    write(path, R"({"nodes":[{"id":"n1","type":"text","x":0,"y":0,"width":200,"height":100,"text":"Init"}],"edges":[]})");

    Backend backend(std::make_unique<FakeFilePicker>());
    QVERIFY(backend.loadFromFile(path));
    backend.setNodeText("n1", "Edited");
    QVERIFY(backend.dirty());

    backend.autoSaveIfBacked();
    QVERIFY(!backend.dirty());

    QFile f(path);
    QVERIFY(f.open(QIODevice::ReadOnly));
    CanvasSnapshot reloaded;
    QVERIFY(CanvasDocument::fromJson(f.readAll(), &reloaded));
    QCOMPARE(reloaded.nodes.first().text, QString("Edited"));
}

void CanvasTests::backendSelectsGroupWithContents() {
    Backend backend(std::make_unique<FakeFilePicker>());
    const QString inside1 = backend.addTextNode(100, 100, "In 1");
    const QString inside2 = backend.addTextNode(160, 160, "In 2");
    backend.selectNode(inside1, false);
    backend.selectNode(inside2, true);
    const QString groupId = backend.addGroupNode(0, 0, "Grp");
    const QString outside = backend.addTextNode(900, 900, "Out");

    backend.clearSelection();
    backend.selectGroupWithContents(groupId);
    QCOMPARE(backend.selectedNodeCount(), 3);
    QVERIFY(backend.isNodeSelected(groupId));
    QVERIFY(backend.isNodeSelected(inside1));
    QVERIFY(backend.isNodeSelected(inside2));
    QVERIFY(!backend.isNodeSelected(outside));
}

void CanvasTests::backendSnapsAndEmitsAlignmentGuides() {
    Backend backend(std::make_unique<FakeFilePicker>());
    const QString anchor = backend.addTextNode(130, 70, "Anchor"); // x=0, y=0
    const QString mover = backend.addTextNode(400, 300, "Mover");
    backend.selectNode(mover, false);

    const double origX = backend.findNode(mover)->x;
    const double origY = backend.findNode(mover)->y;
    const double targetX = backend.findNode(anchor)->x; // 0

    backend.beginMove(mover, false);
    backend.updateMove((targetX + 3.0) - origX, 200.0 - origY, false);
    QCOMPARE(backend.findNode(mover)->x, targetX);
    QVERIFY(!backend.activeGuides().isEmpty());
    backend.endMove();
    QVERIFY(backend.activeGuides().isEmpty());
}

void CanvasTests::backendDragsGroupWithContents() {
    Backend backend(std::make_unique<FakeFilePicker>());
    const QString child = backend.addTextNode(200, 200, "Child");
    const QString grp = backend.addGroupNode(0, 0, "Box");
    const double childOrigX = backend.findNode(child)->x;
    const double grpOrigX = backend.findNode(grp)->x;

    backend.selectNode(grp, false);
    backend.beginMove(grp, true);
    backend.updateMove(100.0, 0.0, true);
    backend.endMove();

    QCOMPARE(backend.findNode(grp)->x, grpOrigX + 100.0);
    QCOMPARE(backend.findNode(child)->x, childOrigX + 100.0);
}

void CanvasTests::backendBranchesFromPort() {
    Backend backend(std::make_unique<FakeFilePicker>());
    const QString root = backend.addTextNode(0, 0, "Root");
    const QString child = backend.branchFromPort(root, "right", 300.0, 0.0);
    QVERIFY(!child.isEmpty());
    QCOMPARE(backend.nodeCount(), 2);
    QCOMPARE(backend.edgeCount(), 1);
    QCOMPARE(backend.edges().first().fromNode, root);
    QCOMPARE(backend.edges().first().toNode, child);
    QCOMPARE(backend.edges().first().fromSide, QString("right"));
    QCOMPARE(backend.edges().first().toSide, QString("left"));
}

void CanvasTests::backendCopiesAndPastesCanvasAndText() {
    Backend backend(std::make_unique<FakeFilePicker>());
    const QString a = backend.addTextNode(0, 0, "One");
    const QString b = backend.addTextNode(300, 0, "Two");
    backend.addEdge(a, "right", b, "left");
    backend.selectAll();
    QVERIFY(backend.copySelectedToClipboard());
    QCOMPARE(backend.pasteFromClipboard(500, 400), 2);
    QCOMPARE(backend.nodeCount(), 4);
    QCOMPARE(backend.edgeCount(), 2);

    QCOMPARE(backend.pasteText("https://omarchy.org", 0, 500), 1);
    QCOMPARE(backend.nodes().last().type, QString("link"));

    QCOMPARE(backend.pasteText("Plain note", 0, 700), 1);
    QCOMPARE(backend.nodes().last().type, QString("text"));
}

void CanvasTests::backendAlignsAndTidiesLayout() {
    Backend backend(std::make_unique<FakeFilePicker>());
    const QString a = backend.addTextNode(10, 15, "A");
    const QString b = backend.addTextNode(320, 45, "B");
    const QString c = backend.addTextNode(640, 25, "C");
    backend.addEdge(a, "bottom", b, "top");

    backend.selectAll();
    backend.alignSelected("top");
    QCOMPARE(backend.findNode(a)->y, backend.findNode(b)->y);
    QCOMPARE(backend.findNode(b)->y, backend.findNode(c)->y);

    backend.tidyLayout();
    QCOMPARE(backend.findNode(a)->x, std::round(backend.findNode(a)->x / 20.0) * 20.0);
    QCOMPARE(backend.edges().first().fromSide, QString("right"));
    QCOMPARE(backend.edges().first().toSide, QString("left"));
}

void CanvasTests::backendSearchesNodesAndAdjustsZOrder() {
    Backend backend(std::make_unique<FakeFilePicker>());
    const QString a = backend.addTextNode(0, 0, "Alpha Architecture");
    const QString b = backend.addTextNode(100, 0, "Beta Build");
    QCOMPARE(backend.searchNodes("alpha").size(), 1);
    QCOMPARE(backend.searchNodes("alpha").first().toMap().value("id").toString(), a);

    backend.selectNode(a, false);
    backend.bringSelectedForward();
    QCOMPARE(backend.nodes().last().id, a);
    backend.sendSelectedBackward();
    QCOMPARE(backend.nodes().first().id, a);
    Q_UNUSED(b);
}

void CanvasTests::backendDropsExternalFilesAndUrls() {
    QTemporaryDir dir;
    const QString filePath = dir.filePath("note.md");
    write(filePath, "# Note\n");

    Backend backend(std::make_unique<FakeFilePicker>());
    const int created = backend.dropExternalData(
        {QUrl::fromLocalFile(filePath).toString(), "https://jsoncanvas.org"},
        QString(), 200, 200);
    QCOMPARE(created, 2);
    QCOMPARE(backend.nodeCount(), 2);
    QCOMPARE(backend.nodes().at(0).type, QString("file"));
    QCOMPARE(backend.nodes().at(1).type, QString("link"));
}

void CanvasTests::backendDebouncedAutoSaveOnMutation() {
    QTemporaryDir dir;
    const QString path = dir.filePath("debounce.canvas");
    write(path, R"({"nodes":[],"edges":[]})");

    Backend backend(std::make_unique<FakeFilePicker>());
    QVERIFY(backend.loadFromFile(path));
    backend.addTextNode(0, 0, "Auto");
    QVERIFY(backend.dirty());
    QTRY_VERIFY_WITH_TIMEOUT(!backend.dirty(), 2000);
}

void CanvasTests::themeFallsBack() {
    QTemporaryDir dir;
    Theme theme(dir.path());
    QCOMPARE(theme.accent(), QString("#FFD60A"));
    QCOMPARE(theme.accentForeground(), QString("black"));
    QVERIFY(!theme.light());
}

void CanvasTests::themeReadsAccent() {
    QTemporaryDir dir;
    QDir(dir.path()).mkpath("theme");
    write(dir.path() + "/theme/colors.toml", "accent = \"#112233\"\n");

    Theme theme(dir.path());
    QCOMPARE(theme.accent(), QString("#112233"));
    QCOMPARE(theme.accentForeground(), QString("white"));
}

void CanvasTests::themeReadsFullPaletteAndLightMode() {
    QTemporaryDir dir;
    QDir(dir.path()).mkpath("theme");
    write(dir.path() + "/theme/colors.toml",
          "mode = \"light\"\naccent = \"#1e66f5\"\nbackground = \"#eff1f5\"\nforeground = \"#4c4f69\"\n");

    Theme theme(dir.path());
    QVERIFY(theme.light());
    QCOMPARE(theme.background(), QColor("#eff1f5"));
    QCOMPARE(theme.foreground(), QColor("#4c4f69"));
    QCOMPARE(theme.accent(), QString("#1E66F5"));
}

void CanvasTests::themeFollowsHyprlandRounding() {
    QTemporaryDir dir;
    const QString response = dir.filePath("response.json");
    const QString command = dir.filePath("hyprctl");
    const QString sockPath = dir.filePath("hypr.sock");
    write(command, "#!/bin/sh\ncat '" + response.toUtf8() + "'\n");
    QVERIFY(QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
    write(response, "{\"int\":0}");

    QLocalServer server;
    QVERIFY(server.listen(sockPath));

    Theme theme(dir.path(), nullptr, command, sockPath);
    QTRY_VERIFY(server.hasPendingConnections());
    QLocalSocket *conn = server.nextPendingConnection();
    QVERIFY(conn != nullptr);
    QCOMPARE(theme.radius(), 0);

    write(response, "{\"int\":8}");
    conn->write("configreloaded>>\n");
    conn->flush();
    QTRY_COMPARE(theme.radius(), 8);
}

void CanvasTests::translatorFallsBackToEnglish() {
    QTemporaryDir dir;
    Translator translator(dir.path() + "/language", dir.path());
    QCOMPARE(translator.language(), QString("en"));
    QVERIFY(translator.translate("Main", "Save").isNull());
}

void CanvasTests::translatorFollowsTheLanguageFile() {
    QTemporaryDir dir;
    write(dir.path() + "/language", "pt-BR\n");
    write(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})");
    write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})");

    Translator translator(dir.path() + "/language", dir.path());
    QCOMPARE(translator.language(), QString("pt-BR"));
    QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
    QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
    QVERIFY(translator.translate("Main", "Quit").isNull());
}

void CanvasTests::translatorPicksPluralForms() {
    QTemporaryDir dir;
    write(dir.path() + "/language", "ru\n");
    write(dir.path() + "/en.json", R"({"%n nodes": {"one": "%n node", "other": "%n nodes"}})");
    write(dir.path() + "/ru.json", R"({"%n nodes": {"one": "%n узел", "few": "%n узла", "many": "%n узлов", "other": "%n узла"}})");

    Translator translator(dir.path() + "/language", dir.path());
    QCOMPARE(translator.translate("Main", "%n nodes", nullptr, 21), QString("%n узел"));
    QCOMPARE(translator.translate("Main", "%n nodes", nullptr, 22), QString("%n узла"));
    QCOMPARE(translator.translate("Main", "%n nodes", nullptr, 25), QString("%n узлов"));
}

void CanvasTests::qmlMainLoadsAndRendersOffscreen() {
    QTemporaryDir dir;
    Translator translator(dir.path() + "/language");
    Theme theme(dir.path());
    Backend backend(std::make_unique<FakeFilePicker>());

    const QString n1 = backend.addTextNode(-180, -60, "# Architecture\n\n- C++17 / Qt Quick\n- JSON Canvas 1.0\n- Live Omarchy theme");
    backend.selectNode(n1, false);
    backend.setSelectedColor("3");

    const QString n2 = backend.addTextNode(180, -80, "Keyboard-first\n\n- **Space** New card\n- **G** Group\n- **1–6** Color");
    backend.selectNode(n2, false);
    backend.setSelectedColor("5");

    const QString n3 = backend.addLinkNode(180, 120, "https://jsoncanvas.org/spec/1.0/");
    const QString e1 = backend.addEdge(n1, "right", n2, "left");
    backend.setEdgeLabel(e1, "flow");
    backend.addEdge(n2, "bottom", n3, "top");

    backend.selectNode(n2, false);
    backend.selectNode(n3, true);
    backend.addGroupNode(0, 0, "Workflow");
    backend.selectNode(n1, false);

    qmlRegisterType<GridCanvasItem>("Canvas", 1, 0, "GridCanvas");
    qmlRegisterType<EdgeCanvasItem>("Canvas", 1, 0, "EdgeCanvas");

    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.rootContext()->setContextProperty("webEngineAvailable", false);
    engine.load(QUrl("qrc:/Main.qml"));

    QVERIFY(!engine.rootObjects().isEmpty());
    auto *win = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(win != nullptr);
    QMetaObject::invokeMethod(win, "fitToContent");
    QTest::qWait(100);

    const QImage img = win->grabWindow();
    QVERIFY(!img.isNull());
    const QString shotPath = qEnvironmentVariable("CANVAS_SCREENSHOT_PATH");
    if (!shotPath.isEmpty())
        QVERIFY(img.save(shotPath));
}

void CanvasTests::qmlMainLoadsWithoutWarnings() {
    QTemporaryDir dir;
    Translator translator(dir.path() + "/language");
    Theme theme(dir.path());
    Backend backend(std::make_unique<FakeFilePicker>());
    backend.addTextNode(0, 0, "Hello");

    qmlRegisterType<GridCanvasItem>("Canvas", 1, 0, "GridCanvas");
    qmlRegisterType<EdgeCanvasItem>("Canvas", 1, 0, "EdgeCanvas");

    QQmlApplicationEngine engine;
    QList<QQmlError> warnings;
    QObject::connect(&engine, &QQmlEngine::warnings, &engine, [&warnings](const QList<QQmlError> &w) {
        warnings.append(w);
    });
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.rootContext()->setContextProperty("webEngineAvailable", false);
    engine.load(QUrl("qrc:/Main.qml"));

    QVERIFY(!engine.rootObjects().isEmpty());
    QTest::qWait(50);
    QVERIFY2(warnings.isEmpty(), qPrintable(warnings.isEmpty() ? QString() : warnings.first().toString()));
}

void CanvasTests::qmlEdgeDragCreatesEdge() {
    QTemporaryDir dir;
    Translator translator(dir.path() + "/language");
    Theme theme(dir.path());
    Backend backend(std::make_unique<FakeFilePicker>());

    const QString n1 = backend.addTextNode(0, 0, "Source");
    const QString n2 = backend.addTextNode(400, 0, "Target");
    QCOMPARE(backend.edgeCount(), 0);

    qmlRegisterType<GridCanvasItem>("Canvas", 1, 0, "GridCanvas");
    qmlRegisterType<EdgeCanvasItem>("Canvas", 1, 0, "EdgeCanvas");

    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.rootContext()->setContextProperty("webEngineAvailable", false);
    engine.load(QUrl("qrc:/Main.qml"));

    QVERIFY(!engine.rootObjects().isEmpty());
    auto *win = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(win != nullptr);
    QTest::qWait(50);

    QQuickItem *firstNode = findNodeItem(win, n1);
    QVERIFY(firstNode != nullptr);

    const QVariantMap targetPort = backend.portPosition(n2, "left");
    QMetaObject::invokeMethod(firstNode, "startEdgeDrag",
                              Q_ARG(QString, n1), Q_ARG(QString, "right"),
                              Q_ARG(double, 130.0), Q_ARG(double, 0.0));
    QMetaObject::invokeMethod(firstNode, "updateEdgeDrag",
                              Q_ARG(double, targetPort.value("x").toDouble()),
                              Q_ARG(double, targetPort.value("y").toDouble()));
    QMetaObject::invokeMethod(firstNode, "endEdgeDrag",
                              Q_ARG(double, targetPort.value("x").toDouble()),
                              Q_ARG(double, targetPort.value("y").toDouble()));

    QCOMPARE(backend.edgeCount(), 1);
    QCOMPARE(backend.edges().first().fromNode, n1);
    QCOMPARE(backend.edges().first().toNode, n2);
}

void CanvasTests::qmlQuickBranchOnEmptyDrop() {
    QTemporaryDir dir;
    Translator translator(dir.path() + "/language");
    Theme theme(dir.path());
    Backend backend(std::make_unique<FakeFilePicker>());

    const QString n1 = backend.addTextNode(0, 0, "Source");

    qmlRegisterType<GridCanvasItem>("Canvas", 1, 0, "GridCanvas");
    qmlRegisterType<EdgeCanvasItem>("Canvas", 1, 0, "EdgeCanvas");

    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.rootContext()->setContextProperty("webEngineAvailable", false);
    engine.load(QUrl("qrc:/Main.qml"));

    QVERIFY(!engine.rootObjects().isEmpty());
    auto *win = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(win != nullptr);
    QTest::qWait(50);

    QQuickItem *firstNode = findNodeItem(win, n1);
    QVERIFY(firstNode != nullptr);

    QMetaObject::invokeMethod(firstNode, "startEdgeDrag",
                              Q_ARG(QString, n1), Q_ARG(QString, "right"),
                              Q_ARG(double, 130.0), Q_ARG(double, 0.0));
    QMetaObject::invokeMethod(firstNode, "updateEdgeDrag",
                              Q_ARG(double, 320.0), Q_ARG(double, 0.0));
    QMetaObject::invokeMethod(firstNode, "endEdgeDrag",
                              Q_ARG(double, 320.0), Q_ARG(double, 0.0));

    QCOMPARE(backend.nodeCount(), 2);
    QCOMPARE(backend.edgeCount(), 1);
}

void CanvasTests::qmlResizeFromEdgesAndCornersWithoutPriorSelection() {
    QTemporaryDir dir;
    Translator translator(dir.path() + "/language");
    Theme theme(dir.path());
    Backend backend(std::make_unique<FakeFilePicker>());
    backend.setSnapToGrid(false);

    // Card at x=100, y=100, w=260, h=140 -> unselected initially
    const QString id = backend.addTextNode(230, 170, "Resize me");
    backend.clearSelection();
    QVERIFY(!backend.isNodeSelected(id));

    qmlRegisterType<GridCanvasItem>("Canvas", 1, 0, "GridCanvas");
    qmlRegisterType<EdgeCanvasItem>("Canvas", 1, 0, "EdgeCanvas");

    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.rootContext()->setContextProperty("webEngineAvailable", false);
    engine.load(QUrl("qrc:/Main.qml"));

    QVERIFY(!engine.rootObjects().isEmpty());
    auto *win = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(win != nullptr);
    win->setProperty("panX", 0.0);
    win->setProperty("panY", 0.0);
    win->setProperty("zoom", 1.0);
    QTest::qWait(50);

    QQuickItem *nodeItem = findNodeItem(win, id);
    QVERIFY(nodeItem != nullptr);

    auto dragLocal = [&](QPointF startLocal, QPointF delta) {
        const QPoint p0 = nodeItem->mapToScene(startLocal).toPoint();
        const QPoint p1 = (nodeItem->mapToScene(startLocal) + delta).toPoint();
        QTest::mousePress(win, Qt::LeftButton, Qt::NoModifier, p0);
        QTest::mouseMove(win, p1);
        QTest::mouseRelease(win, Qt::LeftButton, Qt::NoModifier, p1);
        QTest::qWait(20);
    };

    // 1. Plain click on right edge (no drag) selects without creating an undo step
    const QPoint clickPt = nodeItem->mapToScene(QPointF(260, 25)).toPoint();
    QTest::mousePress(win, Qt::LeftButton, Qt::NoModifier, clickPt);
    QTest::mouseRelease(win, Qt::LeftButton, Qt::NoModifier, clickPt);
    QVERIFY(backend.isNodeSelected(id));
    QCOMPARE(backend.findNode(id)->width, 260.0);

    // Clear selection again so next drag starts unselected
    backend.clearSelection();
    QVERIFY(!backend.isNodeSelected(id));

    // 2. Drag right edge (away from center port) -> grows width, keeps x=100
    dragLocal(QPointF(260, 25), QPointF(40, 0));
    QVERIFY(backend.isNodeSelected(id));
    QCOMPARE(backend.findNode(id)->x, 100.0);
    QCOMPARE(backend.findNode(id)->width, 300.0);

    // 3. Drag left edge -> shifts x left, grows width, keeps right edge at 400
    dragLocal(QPointF(0, 25), QPointF(-20, 0));
    QCOMPARE(backend.findNode(id)->x, 80.0);
    QCOMPARE(backend.findNode(id)->width, 320.0);

    // 4. Drag top edge -> shifts y up, grows height, keeps bottom edge at 240
    dragLocal(QPointF(40, 0), QPointF(0, -20));
    QCOMPARE(backend.findNode(id)->y, 80.0);
    QCOMPARE(backend.findNode(id)->height, 160.0);

    // 5. Drag bottom-left corner -> shifts x left, grows width & height
    dragLocal(QPointF(0, 160), QPointF(-20, 30));
    QCOMPARE(backend.findNode(id)->x, 60.0);
    QCOMPARE(backend.findNode(id)->width, 340.0);
    QCOMPARE(backend.findNode(id)->height, 190.0);
}

void CanvasTests::richContentDetectsIframesAndHtmlBlocks() {
    QVERIFY(!RichContent::needsWebEngine("# Plain heading\n\n- item 1\n```cpp\nint x = 0;\n```"));
    QVERIFY(RichContent::needsWebEngine("<iframe src=\"https://example.com\"></iframe>"));
    QVERIFY(RichContent::needsWebEngine("Hello\n```html\n<div class=\"card\">Hi</div>\n```"));
    QVERIFY(RichContent::needsWebEngine("```svg\n<svg viewBox=\"0 0 10 10\"></svg>\n```"));
    QVERIFY(!RichContent::needsWebEngine("```markdown\n<iframe src=\"ignored\"></iframe>\n```"));
}

void CanvasTests::richContentRendersMarkdownTablesWikilinksAndEmbeds() {
    QTemporaryDir dir;
    write(dir.path() + "/note.md", "# Note\n\n## Section\nEmbedded body\n\n## Next\nOther\n");

    const RichPalette pal;
    const QString md = "| A | B |\n|---|---|\n| 1 | 2 |\n\n- [x] Done\n- [ ] Todo\n\nSee [[note#Section|My Note]] and ![[note#Section]]\n";
    const QString html = RichContent::markdownToRichText(md, dir.path(), pal);

    QVERIFY(html.contains("<table>"));
    QVERIFY(html.contains("class=\"task-done\""));
    QVERIFY(html.contains("class=\"task-todo\""));
    QCOMPARE(html.count(QStringLiteral("data:image/svg+xml;base64,")), 2);
    QVERIFY(html.contains("canvas-wiki://"));
    QVERIFY(html.contains("Embedded body"));
    QVERIFY(!html.contains("Other"));
}

void CanvasTests::richContentBuildsLiveWebDocumentWithUnwrappedHtmlBlocks() {
    QTemporaryDir dir;
    const RichPalette pal;
    const QString md = "# Header\n\n```html\n<button id=\"go\">Click</button>\n```\n\n<iframe srcdoc=\"<p>Hi</p>\"></iframe>\n";
    const QString doc = RichContent::buildWebDocument(md, dir.path(), pal);

    QVERIFY(doc.contains("<!doctype html>"));
    QVERIFY(doc.contains("<div class=\"live-html\"><button id=\"go\">Click</button>"));
    QVERIFY(doc.contains("<iframe srcdoc=\"<p>Hi</p>\"></iframe>"));
}

void CanvasTests::richContentExtractsMarkdownSubpathAndBlockId() {
    const QString md = "# Top\nIntro\n\n## Alpha\nAlpha body\n### Sub\nSub body\n\n## Beta\nBeta body ^block123\n";

    const QString alpha = RichContent::extractMarkdownSubpath(md, "#Alpha");
    QVERIFY(alpha.contains("Alpha body"));
    QVERIFY(alpha.contains("Sub body"));
    QVERIFY(!alpha.contains("Beta body"));

    const QString block = RichContent::extractMarkdownSubpath(md, "#^block123");
    QCOMPARE(block, QString("Beta body"));
}

void CanvasTests::backendActivatesFileAndWikiLinks() {
    QTemporaryDir dir;
    const QString boardPath = dir.filePath("board.canvas");
    const QString notePath = dir.filePath("details.md");
    write(notePath, "# Details\n\n## Architecture\nLayers here\n");
    write(boardPath, R"({"nodes":[{"id":"n1","type":"text","x":0,"y":0,"width":260,"height":140,"text":"[[details#Architecture]]"}],"edges":[]})");

    Backend backend(std::make_unique<FakeFilePicker>());
    QVERIFY(backend.loadFromFile(boardPath));
    QCOMPARE(backend.nodeCount(), 1);

    QVERIFY(backend.activateLink("n1", "canvas-wiki://details%23Architecture"));
    QCOMPARE(backend.nodeCount(), 2);
    QCOMPARE(backend.edgeCount(), 1);
    QCOMPARE(backend.nodes().at(1).type, QString("file"));
    QCOMPARE(backend.nodes().at(1).file, QString("details.md"));
    QCOMPARE(backend.nodes().at(1).subpath, QString("#Architecture"));

    // Activating the same link again focuses the existing card instead of duplicating
    QVERIFY(backend.activateLink("n1", "canvas-wiki://details%23Architecture"));
    QCOMPARE(backend.nodeCount(), 2);
}

void CanvasTests::backendWatchesLinkedFilesLive() {
    QTemporaryDir dir;
    const QString boardPath = dir.filePath("board.canvas");
    const QString notePath = dir.filePath("linked.md");
    write(notePath, "# Linked\n\nVersion 1\n");
    write(boardPath, R"({"nodes":[{"id":"f1","type":"file","x":0,"y":0,"width":260,"height":180,"file":"linked.md"}],"edges":[]})");

    Backend backend(std::make_unique<FakeFilePicker>());
    QVERIFY(backend.loadFromFile(boardPath));
    const int initialRev = backend.linkedFileRevision();
    QVERIFY(backend.readFileContent("linked.md").contains("Version 1"));

    write(notePath, "# Linked\n\nVersion 2\n");
    QTRY_VERIFY(backend.linkedFileRevision() > initialRev);
    QVERIFY(backend.readFileContent("linked.md").contains("Version 2"));
}

void CanvasTests::qmlRichCardsLoadWithoutWarnings() {
    QTemporaryDir dir;
    Translator translator(dir.path() + "/language");
    Theme theme(dir.path());
    Backend backend(std::make_unique<FakeFilePicker>());

    const QString notePath = dir.filePath("readme.md");
    write(notePath, "# Readme\n\n- [x] Ready\n");
    const QString boardPath = dir.filePath("rich.canvas");
    write(boardPath, R"({"nodes":[],"edges":[]})");
    QVERIFY(backend.loadFromFile(boardPath));

    backend.addTextNode(0, 0, "# Rich\n\n| K | V |\n|---|---|\n| a | b |\n\n[[readme]]");
    backend.addTextNode(320, 0, "```html\n<div>Live</div>\n```");
    backend.addLinkNode(0, 220, "https://jsoncanvas.org");
    backend.addFileNode(320, 220, "readme.md");

    qmlRegisterType<GridCanvasItem>("Canvas", 1, 0, "GridCanvas");
    qmlRegisterType<EdgeCanvasItem>("Canvas", 1, 0, "EdgeCanvas");

    QQmlApplicationEngine engine;
    QList<QQmlError> warnings;
    QObject::connect(&engine, &QQmlEngine::warnings, &engine, [&warnings](const QList<QQmlError> &w) {
        warnings.append(w);
    });
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.rootContext()->setContextProperty("webEngineAvailable", false);
    engine.load(QUrl("qrc:/Main.qml"));

    QVERIFY(!engine.rootObjects().isEmpty());
    QTest::qWait(80);
    QVERIFY2(warnings.isEmpty(), qPrintable(warnings.isEmpty() ? QString() : warnings.first().toString()));
}

void CanvasTests::richContentTogglesMarkdownTasks() {
    QTemporaryDir dir;
    write(dir.path() + "/embed.md", "- [ ] Embedded task\n");

    const QString md =
        "# Æble — café\n\n"
        "- [ ] First\n"
        "  * [x] Nested done\n"
        "+ [X] Upper X\n"
        "1. [ ] Ordered\n"
        "> - [ ] Quoted\n\n"
        "```markdown\n"
        "- [ ] Fenced fake\n"
        "```\n\n"
        "    - [ ] Indented code fake\n\n"
        "![[embed]]\n";

    bool toggled = false;
    QString updated = RichContent::toggleMarkdownTask(md, 0, &toggled);
    QVERIFY(toggled);
    QVERIFY(updated.contains("- [x] First"));

    updated = RichContent::toggleMarkdownTask(updated, 1, &toggled);
    QVERIFY(toggled);
    QVERIFY(updated.contains("  * [ ] Nested done"));

    updated = RichContent::toggleMarkdownTask(updated, 2, &toggled);
    QVERIFY(toggled);
    QVERIFY(updated.contains("+ [ ] Upper X"));

    updated = RichContent::toggleMarkdownTask(updated, 3, &toggled);
    QVERIFY(toggled);
    QVERIFY(updated.contains("1. [x] Ordered"));

    updated = RichContent::toggleMarkdownTask(updated, 4, &toggled);
    QVERIFY(toggled);
    QVERIFY(updated.contains("> - [x] Quoted"));

    // Out-of-range indices leave markdown untouched (code blocks and embed ignored)
    const QString unchangedAfterCode = RichContent::toggleMarkdownTask(updated, 5, &toggled);
    QVERIFY(!toggled);
    QCOMPARE(unchangedAfterCode, updated);

    const QString unchangedNeg = RichContent::toggleMarkdownTask(updated, -1, &toggled);
    QVERIFY(!toggled);
    QCOMPARE(unchangedNeg, updated);

    QVERIFY(updated.contains("- [ ] Fenced fake"));
    QVERIFY(updated.contains("    - [ ] Indented code fake"));

    const RichPalette pal;
    const QString interactiveHtml = RichContent::markdownToRichText(md, dir.path(), pal, 0, true);
    QVERIFY(interactiveHtml.contains("canvas-task://0"));
    QVERIFY(interactiveHtml.contains("canvas-task://4"));
    QVERIFY(!interactiveHtml.contains("canvas-task://5"));
    QVERIFY(interactiveHtml.contains("Embedded task"));

    const QString staticHtml = RichContent::markdownToRichText(md, dir.path(), pal, 0, false);
    QVERIFY(!staticHtml.contains("canvas-task://"));
}

void CanvasTests::backendTogglesTaskUndoRedoAndAutoSaves() {
    QTemporaryDir dir;
    const QString path = dir.filePath("todos.canvas");
    write(path, R"({"nodes":[{"id":"t1","type":"text","x":0,"y":0,"width":260,"height":140,"text":"- [ ] Ship checklist\n- [x] Existing"}],"edges":[]})");

    Backend backend(std::make_unique<FakeFilePicker>());
    QVERIFY(backend.loadFromFile(path));

    QVERIFY(backend.activateLink("t1", "canvas-task://0"));
    QCOMPARE(backend.findNode("t1")->text, QString("- [x] Ship checklist\n- [x] Existing"));
    QVERIFY(backend.dirty());

    backend.undo();
    QCOMPARE(backend.findNode("t1")->text, QString("- [ ] Ship checklist\n- [x] Existing"));

    backend.redo();
    QCOMPARE(backend.findNode("t1")->text, QString("- [x] Ship checklist\n- [x] Existing"));

    // 400ms debounced auto-save persists to disk
    QTRY_VERIFY_WITH_TIMEOUT(!backend.dirty(), 1500);
    QFile f(path);
    QVERIFY(f.open(QIODevice::ReadOnly));
    CanvasSnapshot reloaded;
    QVERIFY(CanvasDocument::fromJson(f.readAll(), &reloaded));
    QCOMPARE(reloaded.nodes.first().text, QString("- [x] Ship checklist\n- [x] Existing"));
}

void CanvasTests::qmlClickChecklistTogglesWithoutEditing() {
    QTemporaryDir dir;
    Translator translator(dir.path() + "/language");
    Theme theme(dir.path());
    Backend backend(std::make_unique<FakeFilePicker>());
    backend.setSnapToGrid(false);

    const QString id = backend.addTextNode(230, 170, "- [ ] Buy milk\n- [x] Ship code");
    backend.clearSelection();

    qmlRegisterType<GridCanvasItem>("Canvas", 1, 0, "GridCanvas");
    qmlRegisterType<EdgeCanvasItem>("Canvas", 1, 0, "EdgeCanvas");

    QQmlApplicationEngine engine;
    QList<QQmlError> warnings;
    QObject::connect(&engine, &QQmlEngine::warnings, &engine, [&warnings](const QList<QQmlError> &w) {
        warnings.append(w);
    });
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.rootContext()->setContextProperty("webEngineAvailable", false);
    engine.load(QUrl("qrc:/Main.qml"));

    QVERIFY(!engine.rootObjects().isEmpty());
    auto *win = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(win != nullptr);
    win->setProperty("panX", 0.0);
    win->setProperty("panY", 0.0);
    win->setProperty("zoom", 1.0);
    QTest::qWait(80);
    QVERIFY2(warnings.isEmpty(), qPrintable(warnings.isEmpty() ? QString() : warnings.first().toString()));

    QQuickItem *nodeItem = findNodeItem(win, id);
    QVERIFY(nodeItem != nullptr);
    QQuickItem *textView = findItemByObjectName(nodeItem, "cardTextView");
    QVERIFY(textView != nullptr);

    QPointF hitLocal(-1, -1);
    for (qreal y = 2.0; y < textView->height() && hitLocal.x() < 0; y += 2.0) {
        for (qreal x = 2.0; x < textView->width(); x += 2.0) {
            QString link;
            QMetaObject::invokeMethod(textView, "linkAt", Q_RETURN_ARG(QString, link),
                                      Q_ARG(qreal, x), Q_ARG(qreal, y));
            if (link == "canvas-task://0") {
                hitLocal = QPointF(x, y);
                break;
            }
        }
    }
    QVERIFY2(hitLocal.x() >= 0, "Could not locate canvas-task://0 link geometry on cardTextView");

    const QPoint scenePt = textView->mapToScene(hitLocal).toPoint();
    QTest::mouseClick(win, Qt::LeftButton, Qt::NoModifier, scenePt);
    QTest::qWait(30);
    QCOMPARE(backend.findNode(id)->text, QString("- [x] Buy milk\n- [x] Ship code"));
    QCOMPARE(win->property("editingNodeId").toString(), QString());

    QTest::mouseClick(win, Qt::LeftButton, Qt::NoModifier, scenePt);
    QTest::qWait(30);
    QCOMPARE(backend.findNode(id)->text, QString("- [ ] Buy milk\n- [x] Ship code"));
    QCOMPARE(win->property("editingNodeId").toString(), QString());
}

void CanvasTests::backendFuzzySearchRanksMatches() {
    Backend backend(std::make_unique<FakeFilePicker>());
    const QString bodyOnly = backend.addTextNode(0, 0, "Overview\nLater mention of architecture details");
    const QString titleHit = backend.addTextNode(300, 0, "# Architecture Plan\nSummary");
    const QString todoFile = backend.addFileNode(600, 0, "todos.canvas");
    const QString authCard = backend.addTextNode(900, 0, "Fix the OAuth login bug");
    const QString grp = backend.addGroupNode(0, 300, "Sprint Backlog");
    const QString link = backend.addLinkNode(300, 300, "https://jsoncanvas.org/docs");

    // Title match ranks above body-only match
    const QVariantList archRes = backend.searchNodes("architecture");
    QCOMPARE(archRes.size(), 2);
    QCOMPARE(archRes.first().toMap().value("id").toString(), titleHit);
    QCOMPARE(archRes.last().toMap().value("id").toString(), bodyOnly);

    // Fuzzy subsequence matches file name
    const QVariantList fuzzyRes = backend.searchNodes("tdc");
    QVERIFY(!fuzzyRes.isEmpty());
    QCOMPARE(fuzzyRes.first().toMap().value("id").toString(), todoFile);

    // Multi-token match across words
    const QVariantList multiRes = backend.searchNodes("auth bug");
    QCOMPARE(multiRes.size(), 1);
    QCOMPARE(multiRes.first().toMap().value("id").toString(), authCard);

    // Group label, URL, and short ID
    QCOMPARE(backend.searchNodes("backlog").first().toMap().value("id").toString(), grp);
    QCOMPARE(backend.searchNodes("jsoncanvas").first().toMap().value("id").toString(), link);
    QCOMPARE(backend.searchNodes(authCard.left(6)).first().toMap().value("id").toString(), authCard);
}

void CanvasTests::qmlSearchNextPrevNavigatesMatches() {
    QTemporaryDir dir;
    Translator translator(dir.path() + "/language");
    Theme theme(dir.path());
    Backend backend(std::make_unique<FakeFilePicker>());

    const QString n1 = backend.addTextNode(0, 0, "Task One");
    const QString n2 = backend.addTextNode(1200, 0, "Task Two");
    const QString n3 = backend.addTextNode(2400, 0, "Task Three");
    backend.clearSelection();

    qmlRegisterType<GridCanvasItem>("Canvas", 1, 0, "GridCanvas");
    qmlRegisterType<EdgeCanvasItem>("Canvas", 1, 0, "EdgeCanvas");

    QQmlApplicationEngine engine;
    QList<QQmlError> warnings;
    QObject::connect(&engine, &QQmlEngine::warnings, &engine, [&warnings](const QList<QQmlError> &w) {
        warnings.append(w);
    });
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.rootContext()->setContextProperty("webEngineAvailable", false);
    engine.load(QUrl("qrc:/Main.qml"));

    QVERIFY(!engine.rootObjects().isEmpty());
    auto *win = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(win != nullptr);
    QTest::qWait(50);

    win->setProperty("searchOpen", true);
    QTest::qWait(30);

    QQuickItem *overlay = findItemByObjectName(win->contentItem(), "searchOverlay");
    QQuickItem *input = findItemByObjectName(win->contentItem(), "searchInput");
    QVERIFY(overlay != nullptr);
    QVERIFY(input != nullptr);

    input->setProperty("text", "Task");
    QTest::qWait(30);
    QCOMPARE(overlay->property("results").toList().size(), 3);
    QCOMPARE(overlay->property("currentIndex").toInt(), 0);
    QCOMPARE(backend.singleSelectedNodeId(), n1);
    QVERIFY(win->property("searchOpen").toBool());

    QMetaObject::invokeMethod(overlay, "stepNext");
    QTest::qWait(30);
    QCOMPARE(overlay->property("currentIndex").toInt(), 1);
    QCOMPARE(backend.singleSelectedNodeId(), n2);
    QVERIFY(win->property("searchOpen").toBool());

    QMetaObject::invokeMethod(overlay, "stepNext");
    QTest::qWait(30);
    QCOMPARE(overlay->property("currentIndex").toInt(), 2);
    QCOMPARE(backend.singleSelectedNodeId(), n3);

    QMetaObject::invokeMethod(overlay, "stepPrev");
    QTest::qWait(30);
    QCOMPARE(overlay->property("currentIndex").toInt(), 1);
    QCOMPARE(backend.singleSelectedNodeId(), n2);
    QVERIFY(win->property("searchOpen").toBool());

    QMetaObject::invokeMethod(overlay, "activateCurrent");
    QTest::qWait(20);
    QVERIFY(!win->property("searchOpen").toBool());
    QVERIFY2(warnings.isEmpty(), qPrintable(warnings.isEmpty() ? QString() : warnings.first().toString()));
}

void CanvasTests::qmlTabQuickBranchAndFineNudge() {
    QTemporaryDir dir;
    Translator translator(dir.path() + "/language");
    Theme theme(dir.path());
    Backend backend(std::make_unique<FakeFilePicker>());
    backend.setSnapToGrid(false);

    const QString rootId = backend.addTextNode(230, 170, "Root"); // x=100, y=100
    backend.selectNode(rootId, false);

    qmlRegisterType<GridCanvasItem>("Canvas", 1, 0, "GridCanvas");
    qmlRegisterType<EdgeCanvasItem>("Canvas", 1, 0, "EdgeCanvas");

    QQmlApplicationEngine engine;
    QList<QQmlError> warnings;
    QObject::connect(&engine, &QQmlEngine::warnings, &engine, [&warnings](const QList<QQmlError> &w) {
        warnings.append(w);
    });
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.rootContext()->setContextProperty("webEngineAvailable", false);
    engine.load(QUrl("qrc:/Main.qml"));

    QVERIFY(!engine.rootObjects().isEmpty());
    auto *win = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(win != nullptr);
    win->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(win, 1000) || true);
    QTest::qWait(50);

    const double origX = backend.findNode(rootId)->x;
    const double origY = backend.findNode(rootId)->y;

    QTest::keyClick(win, Qt::Key_Right);
    QTest::qWait(20);
    QCOMPARE(backend.findNode(rootId)->x, origX + 10.0);

    QTest::keyClick(win, Qt::Key_Down, Qt::ShiftModifier);
    QTest::qWait(20);
    QCOMPARE(backend.findNode(rootId)->y, origY + 1.0);

    QTest::keyClick(win, Qt::Key_Tab);
    QTest::qWait(40);
    QCOMPARE(backend.nodeCount(), 2);
    QCOMPARE(backend.edgeCount(), 1);
    const QString spawnedId = backend.singleSelectedNodeId();
    QVERIFY(!spawnedId.isEmpty());
    QVERIFY(spawnedId != rootId);
    QCOMPARE(win->property("editingNodeId").toString(), spawnedId);
    QVERIFY2(warnings.isEmpty(), qPrintable(warnings.isEmpty() ? QString() : warnings.first().toString()));
}

void CanvasTests::backendReloadPreservesSurvivingSelection() {
    QTemporaryDir dir;
    const QString path = dir.filePath("sync.canvas");
    write(path, R"({"nodes":[{"id":"n1","type":"text","x":0,"y":0,"width":200,"height":100,"text":"One"},{"id":"n2","type":"text","x":240,"y":0,"width":200,"height":100,"text":"Two"}],"edges":[]})");

    Backend backend(std::make_unique<FakeFilePicker>());
    QVERIFY(backend.loadFromFile(path));
    backend.selectNode("n1", false);
    backend.selectNode("n2", true);
    QCOMPARE(backend.selectedNodeCount(), 2);

    QSignalSpy reloadedSpy(&backend, &Backend::fileReloaded);

    QSaveFile save(path);
    QVERIFY(save.open(QIODevice::WriteOnly));
    const QByteArray nextJson = R"({"nodes":[{"id":"n1","type":"text","x":0,"y":0,"width":200,"height":100,"text":"One updated"},{"id":"n3","type":"text","x":480,"y":0,"width":200,"height":100,"text":"Three"}],"edges":[]})";
    QCOMPARE(save.write(nextJson), nextJson.size());
    QVERIFY(save.commit());

    QTRY_COMPARE(reloadedSpy.count(), 1);
    QCOMPARE(backend.nodeCount(), 2);
    QCOMPARE(backend.findNode("n1")->text, QString("One updated"));
    QVERIFY(backend.isNodeSelected("n1"));
    QVERIFY(!backend.isNodeSelected("n2"));
    QVERIFY(!backend.dirty());
}

void CanvasTests::themeCardSurfaceAndSelectionColors() {
    QTemporaryDir dir;
    QDir(dir.path()).mkpath("theme");
    write(dir.path() + "/theme/colors.toml",
          "mode = \"dark\"\n"
          "accent = \"#81a1c1\"\n"
          "background = \"#2e3440\"\n"
          "dark_background = \"#222730\"\n"
          "darker_background = \"#191c23\"\n"
          "yellow = \"#ebcb8b\"\n"
          "red = \"#bf616a\"\n");

    Theme theme(dir.path());
    QCOMPARE(theme.resolveNodeColor("3"), QColor("#ebcb8b"));
    QCOMPARE(theme.resolveNodeColor("1"), QColor("#bf616a"));

    const QColor baseSurface = theme.surface();
    QVERIFY(baseSurface.lightnessF() < 0.28);
    const QColor edgeCol = theme.edgeStroke();
    QVERIFY(edgeCol.lightnessF() > theme.canvasBackground().lightnessF());
    QVERIFY(edgeCol.lightnessF() < theme.foreground().lightnessF());

    const QColor yellowCard = theme.tintedCardSurface(theme.resolveNodeColor("3"));
    QVERIFY(yellowCard != baseSurface);
    QVERIFY(yellowCard.lightnessF() < 0.30);

    const QString codeCss = theme.codeBackgroundCss();
    QVERIFY(codeCss.startsWith("rgba("));
    QVERIFY(!codeCss.contains("#000000"));
    QVERIFY(!codeCss.contains("#121318"));

    const QColor selBg = theme.selectionBackground();
    QVERIFY(selBg.isValid());
    QCOMPARE(selBg.alpha(), 255);
    QCOMPARE(selBg.rgb(), theme.foreground().rgb());
    QCOMPARE(theme.selectionForeground(), theme.canvasBackground());

    // Group surface is subtly lifted above card background (theme.canvasBackground)
    const QColor grpBg = theme.groupSurface();
    QVERIFY(grpBg.isValid());
    QVERIFY(grpBg != theme.canvasBackground());
    QVERIFY(grpBg.lightnessF() > theme.canvasBackground().lightnessF());
    QVERIFY(grpBg.lightnessF() < theme.foreground().lightnessF());

    // Light-mode inverted selection (dark ink bg, light card background fg)
    QTemporaryDir lightDir;
    QDir(lightDir.path()).mkpath("theme");
    write(lightDir.path() + "/theme/colors.toml",
          "mode = \"light\"\n"
          "accent = \"#1e66f5\"\n"
          "background = \"#eff1f5\"\n"
          "foreground = \"#4c4f69\"\n");
    Theme lightTheme(lightDir.path());
    QCOMPARE(lightTheme.selectionBackground().rgb(), lightTheme.foreground().rgb());
    QCOMPARE(lightTheme.selectionForeground(), lightTheme.canvasBackground());
    QVERIFY(lightTheme.selectionBackground().lightnessF() < lightTheme.selectionForeground().lightnessF());
    QVERIFY(lightTheme.groupSurface() != lightTheme.canvasBackground());
}

void CanvasTests::richContentUsesSoftTranslucentCodeBackground() {
    QTemporaryDir dir;
    RichPalette pal;
    pal.foreground = "#d8dee9";
    pal.accent = "#81a1c1";
    pal.border = "#434c5e";
    pal.codeBackground = "rgba(255, 255, 255, 0.09)";
    pal.codeForeground = "#d8dee9";

    const QString html = RichContent::markdownToRichText("Press `Ctrl+F` now\n\n```sh\necho hi\n```\n", dir.path(), pal);
    QVERIFY(!html.contains("#121318"));
    QVERIFY(!html.contains("#000000"));
    QVERIFY(!html.contains("rgba(0, 0, 0, 0.28)"));
    QVERIFY(html.contains("rgba(255, 255, 255, 0.09)"));

    QTextDocument doc;
    doc.setHtml(html);
    bool foundCodeFrag = false;
    QColor codeBg;
    for (QTextBlock block = doc.begin(); block.isValid() && !foundCodeFrag; block = block.next()) {
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment frag = it.fragment();
            if (frag.text().contains("Ctrl+F")) {
                codeBg = frag.charFormat().background().color();
                foundCodeFrag = true;
                break;
            }
        }
    }
    QVERIFY(foundCodeFrag);
    QVERIFY2(codeBg.isValid() && codeBg.alpha() > 0 && codeBg.alpha() < 200 && codeBg.lightnessF() > 0.5,
             qPrintable(QString("Unexpected code bg: valid=%1 rgba=(%2,%3,%4,%5)")
                            .arg(codeBg.isValid())
                            .arg(codeBg.red())
                            .arg(codeBg.green())
                            .arg(codeBg.blue())
                            .arg(codeBg.alpha())));
}

void CanvasTests::qmlLinkCardInteractiveMode() {
    QTemporaryDir dir;
    Translator translator(dir.path() + "/language");
    Theme theme(dir.path());
    Backend backend(std::make_unique<FakeFilePicker>());
    backend.setSnapToGrid(false);

    const QString linkId = backend.addLinkNode(240, 200, "https://jsoncanvas.org/spec/1.0/");
    backend.resizeNode(linkId, 100, 100, 320, 220);
    const QString otherId = backend.addTextNode(640, 200, "Other card");
    backend.clearSelection();

    qmlRegisterType<GridCanvasItem>("Canvas", 1, 0, "GridCanvas");
    qmlRegisterType<EdgeCanvasItem>("Canvas", 1, 0, "EdgeCanvas");

    QQmlApplicationEngine engine;
    QList<QQmlError> warnings;
    QObject::connect(&engine, &QQmlEngine::warnings, &engine, [&warnings](const QList<QQmlError> &w) {
        warnings.append(w);
    });
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.rootContext()->setContextProperty("webEngineAvailable", false);
    engine.load(QUrl("qrc:/Main.qml"));

    QVERIFY(!engine.rootObjects().isEmpty());
    auto *win = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(win != nullptr);
    win->setProperty("panX", 0.0);
    win->setProperty("panY", 0.0);
    win->setProperty("zoom", 1.0);
    win->requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(win, 1000) || true);
    QTest::qWait(60);

    QQuickItem *linkNode = findNodeItem(win, linkId);
    QVERIFY(linkNode != nullptr);
    linkNode->setProperty("testWebPreviewMode", true);
    QTest::qWait(40);

    QQuickItem *interactBtn = findItemByObjectName(linkNode, "linkInteractButton");
    QQuickItem *overlay = findItemByObjectName(linkNode, "webInteractOverlay");
    QVERIFY(interactBtn != nullptr);
    QVERIFY(overlay != nullptr);

    // A: Single click on Interact button while unselected enters interactive mode & selects
    QTest::mouseClick(win, Qt::LeftButton, Qt::NoModifier,
                      interactBtn->mapToScene(QPointF(interactBtn->width() * 0.5, interactBtn->height() * 0.5)).toPoint());
    QTest::qWait(30);
    QCOMPARE(win->property("interactiveNodeId").toString(), linkId);
    QCOMPARE(backend.singleSelectedNodeId(), linkId);

    // B: Escape exits interactive mode
    QTest::keyClick(win, Qt::Key_Escape);
    QTest::qWait(30);
    QCOMPARE(win->property("interactiveNodeId").toString(), QString());

    // C: Already selected -> single click inside web viewport enters interactive mode immediately
    const QPoint overlayCenter = overlay->mapToScene(QPointF(overlay->width() * 0.5, overlay->height() * 0.5)).toPoint();
    QTest::mouseClick(win, Qt::LeftButton, Qt::NoModifier, overlayCenter);
    QTest::qWait(30);
    QCOMPARE(win->property("interactiveNodeId").toString(), linkId);

    // D: Selecting another card auto-exits interactive mode
    backend.selectNode(otherId, false);
    QTest::qWait(30);
    QCOMPARE(win->property("interactiveNodeId").toString(), QString());

    // E: Unselected -> double-click inside web viewport enters interactive mode directly
    backend.clearSelection();
    QTest::qWait(20);
    QTest::mouseDClick(win, Qt::LeftButton, Qt::NoModifier, overlayCenter);
    QTest::qWait(30);
    QCOMPARE(win->property("interactiveNodeId").toString(), linkId);

    // F: Clicking "Done (Esc)" pill exits interactive mode
    QQuickItem *donePill = findItemByObjectName(linkNode, "exitInteractivePill");
    QVERIFY(donePill != nullptr);
    QTest::mouseClick(win, Qt::LeftButton, Qt::NoModifier,
                      donePill->mapToScene(QPointF(donePill->width() * 0.5, donePill->height() * 0.5)).toPoint());
    QTest::qWait(30);
    QCOMPARE(win->property("interactiveNodeId").toString(), QString());

    QVERIFY2(warnings.isEmpty(), qPrintable(warnings.isEmpty() ? QString() : warnings.first().toString()));
}

void CanvasTests::qmlUniformCardAndGroupSurfacesWithColoredOutlines() {
    QTemporaryDir dir;
    QDir(dir.path()).mkpath("theme");
    write(dir.path() + "/theme/colors.toml",
          "mode = \"dark\"\n"
          "accent = \"#81a1c1\"\n"
          "background = \"#2e3440\"\n"
          "dark_background = \"#222730\"\n"
          "darker_background = \"#191c23\"\n"
          "yellow = \"#ebcb8b\"\n"
          "red = \"#bf616a\"\n");

    Translator translator(dir.path() + "/language");
    Theme theme(dir.path());
    Backend backend(std::make_unique<FakeFilePicker>());

    const QString plainId = backend.addTextNode(0, 0, "Plain");
    const QString coloredId = backend.addTextNode(360, 0, "Yellow outline");
    backend.selectNode(coloredId, false);
    backend.setSelectedColor("3");
    const QString edgeId = backend.addEdge(plainId, "right", coloredId, "left");
    backend.selectEdge(edgeId, false);
    backend.setSelectedColor("3");
    backend.clearSelection();
    const QString groupId = backend.addGroupNode(0, 300, "Red group");
    backend.selectNode(groupId, false);
    backend.setSelectedColor("1");
    backend.clearSelection();

    qmlRegisterType<GridCanvasItem>("Canvas", 1, 0, "GridCanvas");
    qmlRegisterType<EdgeCanvasItem>("Canvas", 1, 0, "EdgeCanvas");

    QQmlApplicationEngine engine;
    QList<QQmlError> warnings;
    QObject::connect(&engine, &QQmlEngine::warnings, &engine, [&warnings](const QList<QQmlError> &w) {
        warnings.append(w);
    });
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.rootContext()->setContextProperty("webEngineAvailable", false);
    engine.load(QUrl("qrc:/Main.qml"));

    QVERIFY(!engine.rootObjects().isEmpty());
    auto *win = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(win != nullptr);
    QTest::qWait(60);

    QQuickItem *plainSurface = findItemByObjectName(findNodeItem(win, plainId), "cardSurface");
    QQuickItem *coloredSurface = findItemByObjectName(findNodeItem(win, coloredId), "cardSurface");
    QQuickItem *groupSurface = findItemByObjectName(findNodeItem(win, groupId), "cardSurface");
    QVERIFY(plainSurface != nullptr);
    QVERIFY(coloredSurface != nullptr);
    QVERIFY(groupSurface != nullptr);

    QCOMPARE(plainSurface->property("color").value<QColor>(), theme.canvasBackground());
    QCOMPARE(coloredSurface->property("color").value<QColor>(), plainSurface->property("color").value<QColor>());
    QCOMPARE(coloredSurface->property("border").value<QObject *>()->property("color").value<QColor>(), QColor("#ebcb8b"));

    const QColor gCol = groupSurface->property("color").value<QColor>();
    QCOMPARE(gCol, theme.groupSurface());
    QVERIFY(gCol != plainSurface->property("color").value<QColor>());
    QCOMPARE(groupSurface->property("border").value<QObject *>()->property("color").value<QColor>(), QColor("#bf616a"));

    QQuickItem *edgeCanvas = findItemByObjectName(win->contentItem(), "edgeCanvas");
    QVERIFY(edgeCanvas != nullptr);
    QCOMPARE(edgeCanvas->property("canvasTheme").value<QObject *>(), static_cast<QObject *>(&theme));
    QCOMPARE(edgeCanvas->property("labelBgColor").value<QColor>(), theme.surface());

    // Selecting colored card shows crisp foreground outer ring + glow while preserving inner colored border
    backend.selectNode(coloredId, false);
    QTest::qWait(20);
    QQuickItem *coloredNode = findNodeItem(win, coloredId);
    QQuickItem *selRing = findItemByObjectName(coloredNode, "selectionRing");
    QQuickItem *selGlow = findItemByObjectName(coloredNode, "selectionGlow");
    QVERIFY(selRing != nullptr);
    QVERIFY(selGlow != nullptr);
    QVERIFY(selRing->isVisible());
    QVERIFY(selGlow->isVisible());
    QCOMPARE(selRing->property("border").value<QObject *>()->property("color").value<QColor>(), theme.foreground());
    const QColor glowCol = selGlow->property("color").value<QColor>();
    QCOMPARE(glowCol.rgb(), theme.foreground().rgb());
    QVERIFY(glowCol.alpha() > 0 && glowCol.alpha() < 80);
    QCOMPARE(coloredSurface->property("border").value<QObject *>()->property("color").value<QColor>(), QColor("#ebcb8b"));

    // Marquee selection box uses subtle foreground border + translucent fill
    QQuickItem *marqueeBox = findItemByObjectName(win->contentItem(), "marqueeBox");
    QVERIFY(marqueeBox != nullptr);
    const QColor marqueeFill = marqueeBox->property("color").value<QColor>();
    const QColor marqueeBorder = marqueeBox->property("border").value<QObject *>()->property("color").value<QColor>();
    QCOMPARE(marqueeFill.rgb(), theme.foreground().rgb());
    QVERIFY(marqueeFill.alpha() > 0 && marqueeFill.alpha() < 60);
    QCOMPARE(marqueeBorder.rgb(), theme.foreground().rgb());
    QVERIFY(marqueeBorder.alpha() > 120 && marqueeBorder.alpha() < 200);

    QVERIFY2(warnings.isEmpty(), qPrintable(warnings.isEmpty() ? QString() : warnings.first().toString()));
}

void CanvasTests::qmlWheelZoomsAndCtrlWheelPans() {
    QTemporaryDir dir;
    Translator translator(dir.path() + "/language");
    Theme theme(dir.path());
    Backend backend(std::make_unique<FakeFilePicker>());

    qmlRegisterType<GridCanvasItem>("Canvas", 1, 0, "GridCanvas");
    qmlRegisterType<EdgeCanvasItem>("Canvas", 1, 0, "EdgeCanvas");

    QQmlApplicationEngine engine;
    QList<QQmlError> warnings;
    QObject::connect(&engine, &QQmlEngine::warnings, &engine, [&warnings](const QList<QQmlError> &w) {
        warnings.append(w);
    });
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.rootContext()->setContextProperty("webEngineAvailable", false);
    engine.load(QUrl("qrc:/Main.qml"));

    QVERIFY(!engine.rootObjects().isEmpty());
    auto *win = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(win != nullptr);
    win->setProperty("panX", 0.0);
    win->setProperty("panY", 0.0);
    win->setProperty("zoom", 1.0);
    QTest::qWait(50);

    const QPointF center(win->width() * 0.5, win->height() * 0.5);
    auto sendWheel = [&](QPoint pixelDelta, QPoint angleDelta, Qt::KeyboardModifiers mods) {
        QWheelEvent ev(center, win->mapToGlobal(center), pixelDelta, angleDelta,
                       Qt::NoButton, mods, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(win, &ev);
        QTest::qWait(10);
    };

    // 1. Bare wheel up zooms in (~1.12)
    sendWheel(QPoint(0, 0), QPoint(0, 120), Qt::NoModifier);
    const double zoomedIn = win->property("zoom").toDouble();
    QVERIFY(zoomedIn > 1.05);
    QVERIFY(qAbs(zoomedIn - 1.12) < 0.01);

    // 2. Bare pixel-delta wheel down zooms out
    sendWheel(QPoint(0, -60), QPoint(0, 0), Qt::NoModifier);
    const double zoomedOut = win->property("zoom").toDouble();
    QVERIFY(zoomedOut < zoomedIn);
    QVERIFY(qAbs(zoomedOut - 1.0) < 0.01);

    // 3. Ctrl+wheel pans vertically without changing zoom
    const double zBeforePan = win->property("zoom").toDouble();
    const double panY0 = win->property("panY").toDouble();
    sendWheel(QPoint(0, 0), QPoint(0, 120), Qt::ControlModifier);
    QCOMPARE(win->property("zoom").toDouble(), zBeforePan);
    QCOMPARE(win->property("panY").toDouble(), panY0 + 60.0);

    // 4. Ctrl+Shift+wheel pans horizontally without changing panY or zoom
    const double panX0 = win->property("panX").toDouble();
    const double panY1 = win->property("panY").toDouble();
    sendWheel(QPoint(0, 0), QPoint(0, 120), Qt::ControlModifier | Qt::ShiftModifier);
    QCOMPARE(win->property("zoom").toDouble(), zBeforePan);
    QCOMPARE(win->property("panY").toDouble(), panY1);
    QCOMPARE(win->property("panX").toDouble(), panX0 + 60.0);

    // 5. Ctrl+horizontal wheel pans horizontally without changing zoom
    const double panX1 = win->property("panX").toDouble();
    sendWheel(QPoint(0, 0), QPoint(-120, 0), Qt::ControlModifier);
    QCOMPARE(win->property("zoom").toDouble(), zBeforePan);
    QCOMPARE(win->property("panX").toDouble(), panX1 - 60.0);

    QVERIFY2(warnings.isEmpty(), qPrintable(warnings.isEmpty() ? QString() : warnings.first().toString()));
}

void CanvasTests::richContentCheckboxesUseIdenticalFixedMetrics() {
    QTemporaryDir dir;
    RichPalette pal;
    pal.background = "#2e3440";
    pal.foreground = "#d8dee9";
    pal.muted = "#667080";
    pal.accent = "#81a1c1";
    pal.border = "#434c5e";
    pal.selectionBackground = "#d8dee9";
    pal.selectionForeground = "#2e3440";

    const QString html = RichContent::markdownToRichText("- [ ] Open\n- [x] Done\n- Plain sibling\n", dir.path(), pal, 0, true);
    QVERIFY(html.contains("font-size: 16px;"));
    QVERIFY(html.contains("line-height: 152%;"));
    QVERIFY(!html.contains(QString::fromUtf8("☑")));
    QVERIFY(!html.contains(QString::fromUtf8("☐")));
    QCOMPARE(html.count(QStringLiteral("data:image/svg+xml;base64,")), 2);
    QCOMPARE(html.count(QStringLiteral("width=\"15\" height=\"15\"")), 2);
    // Task items render in non-list <div class="task-list"> with hanging indent & safe left
    // clearance (26px - 22px = 4px + doc margin), while plain sibling items stay in a real <ul>.
    QCOMPARE(html.count(QStringLiteral("<div class=\"task-list\"")), 1);
    QCOMPARE(html.count(QStringLiteral("<p class=\"task-list-item\" style=\"margin: 0 0 6px 26px; text-indent: -22px; line-height: 152%;\">")), 2);
    QCOMPARE(html.count(QStringLiteral("<ul>")), 1);
    QVERIFY(html.contains(QStringLiteral("<li>Plain sibling</li>")));

    const QString webHtml = RichContent::buildWebDocument("Hello\n", dir.path(), pal);
    QVERIFY(webHtml.contains("::selection { background: #d8dee9; color: #2e3440; }"));
    QVERIFY(webHtml.contains("font-size: 16px;"));
    QVERIFY(webHtml.contains("line-height: 1.52;"));
}

void CanvasTests::qmlFloatingHeaderWidthHeightAndFocus() {
    QTemporaryDir themeDir;
    QDir(themeDir.path()).mkpath("theme");
    write(themeDir.path() + "/theme/colors.toml",
          "mode = \"dark\"\n"
          "accent = \"#81a1c1\"\n"
          "background = \"#2e3440\"\n"
          "dark_background = \"#222730\"\n"
          "darker_background = \"#191c23\"\n"
          "foreground = \"#d8dee9\"\n");

    Theme theme(themeDir.path());
    Translator translator(themeDir.path());
    Backend backend;
    const QString cardId = backend.addTextNode(100, 100, "# Long Card\n\n- [ ] Item 1\n- [ ] Item 2\n");
    const QString groupId = backend.addGroupNode(500, 100, "Group A");

    QQmlApplicationEngine engine;
    QList<QQmlError> warnings;
    QObject::connect(&engine, &QQmlApplicationEngine::warnings, &engine, [&](const QList<QQmlError> &w) {
        warnings.append(w);
    });
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.rootContext()->setContextProperty("webEngineAvailable", false);
    engine.load(QUrl("qrc:/Main.qml"));

    QVERIFY(!engine.rootObjects().isEmpty());
    auto *win = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(win != nullptr);
    QTest::qWait(60);

    // 1. Single-select text card -> floating header shows card buttons (not tidy)
    backend.selectNode(cardId, false);
    QTest::qWait(30);
    QQuickItem *cardNode = findNodeItem(win, cardId);
    QVERIFY(cardNode != nullptr);
    QQuickItem *cardHdr = findItemByObjectName(cardNode, "cardFloatingHeader");
    QVERIFY(cardHdr != nullptr);
    QVERIFY(cardHdr->isVisible());
    QVERIFY(findItemByObjectName(cardHdr, "hdrColorBtn")->isVisible());
    QVERIFY(findItemByObjectName(cardHdr, "hdrWidthBtn")->isVisible());
    QVERIFY(findItemByObjectName(cardHdr, "hdrFullHeightBtn")->isVisible());
    QVERIFY(findItemByObjectName(cardHdr, "hdrFocusBtn")->isVisible());
    QVERIFY(findItemByObjectName(cardHdr, "hdrDuplicateBtn")->isVisible());
    QVERIFY(findItemByObjectName(cardHdr, "hdrIdBtn")->isVisible());
    QVERIFY(findItemByObjectName(cardHdr, "hdrDeleteBtn")->isVisible());
    QVERIFY(!findItemByObjectName(cardHdr, "hdrTidyBtn")->isVisible());

    // Bottom bar is HIDDEN on single-node selection
    QQuickItem *bottomBar = findItemByObjectName(win->contentItem(), "bottomSelectionBar");
    QVERIFY(bottomBar != nullptr);
    QVERIFY(!bottomBar->isVisible());

    // 2. Width preset is undoable (note: undo resets the Repeater model, so re-fetch delegates after)
    const double origW = backend.findNode(cardId)->width;
    backend.setNodeWidth(cardId, 600);
    QCOMPARE(backend.findNode(cardId)->width, 600.0);
    backend.undo();
    QCOMPARE(backend.findNode(cardId)->width, origW);

    // 3. Single-select group -> floating header shows Color + Tidy + ID + Delete
    backend.selectNode(groupId, false);
    QTest::qWait(30);
    cardNode = findNodeItem(win, cardId);
    QVERIFY(cardNode != nullptr);
    cardHdr = findItemByObjectName(cardNode, "cardFloatingHeader");
    QVERIFY(cardHdr != nullptr);
    QVERIFY(!cardHdr->isVisible());
    QVERIFY(!bottomBar->isVisible());
    QQuickItem *grpNode = findNodeItem(win, groupId);
    QVERIFY(grpNode != nullptr);
    QQuickItem *grpHdr = findItemByObjectName(grpNode, "cardFloatingHeader");
    QVERIFY(grpHdr != nullptr);
    QVERIFY(grpHdr->isVisible());
    QVERIFY(findItemByObjectName(grpHdr, "hdrColorBtn")->isVisible());
    QVERIFY(findItemByObjectName(grpHdr, "hdrTidyBtn")->isVisible());
    QVERIFY(findItemByObjectName(grpHdr, "hdrIdBtn")->isVisible());
    QVERIFY(findItemByObjectName(grpHdr, "hdrDeleteBtn")->isVisible());
    QVERIFY(!findItemByObjectName(grpHdr, "hdrWidthBtn")->isVisible());
    QVERIFY(!findItemByObjectName(grpHdr, "hdrFullHeightBtn")->isVisible());
    QVERIFY(!findItemByObjectName(grpHdr, "hdrFocusBtn")->isVisible());
    QVERIFY(!findItemByObjectName(grpHdr, "hdrDuplicateBtn")->isVisible());

    // 3b. Multi-select -> bottom bar shows Color, Group, Duplicate, Delete (icon-only)
    backend.selectNode(cardId, true);
    QTest::qWait(30);
    QVERIFY(bottomBar->isVisible());
    QVERIFY(findItemByObjectName(bottomBar, "barColorBtn")->isVisible());
    QVERIFY(findItemByObjectName(bottomBar, "barGroupBtn")->isVisible());
    QVERIFY(findItemByObjectName(bottomBar, "barDuplicateBtn")->isVisible());
    QVERIFY(findItemByObjectName(bottomBar, "barDeleteBtn")->isVisible());
    QVERIFY(!findItemByObjectName(bottomBar, "barEdgeLabelBtn")->isVisible());

    // 3c. Directional branchFromSide (80px gap, undoable)
    backend.setSnapToGrid(false);
    const CanvasNode src = *backend.findNode(cardId);
    const QString bTop = backend.branchFromSide(cardId, "top");
    QVERIFY(!bTop.isEmpty());
    QCOMPARE(backend.findNode(bTop)->y + backend.findNode(bTop)->height, src.y - 80.0);
    backend.undo();
    QVERIFY(backend.findNode(bTop) == nullptr);
    const QString bRight = backend.branchFromSide(cardId, "right");
    QVERIFY(!bRight.isEmpty());
    QCOMPARE(backend.findNode(bRight)->x, src.x + src.width + 80.0);
    backend.undo();
    backend.setSnapToGrid(true);

    // 4. Focus overlay opens cleanly and Escape closes it
    QQuickItem *focusOverlay = findItemByObjectName(win->contentItem(), "focusOverlay");
    QVERIFY(focusOverlay != nullptr);
    QVERIFY(!focusOverlay->isVisible());
    win->setProperty("focusedNodeId", cardId);
    QTest::qWait(30);
    QVERIFY(focusOverlay->isVisible());
    QTest::keyClick(win, Qt::Key_Escape);
    QTest::qWait(20);
    QVERIFY(!focusOverlay->isVisible());

    // 5. Search input has high-contrast inverted selection color (never black on dark theme)
    QQuickItem *searchInput = findItemByObjectName(win->contentItem(), "searchInput");
    QVERIFY(searchInput != nullptr);
    QCOMPARE(searchInput->property("selectionColor").value<QColor>(), theme.selectionBackground());
    QCOMPARE(searchInput->property("selectedTextColor").value<QColor>(), theme.selectionForeground());
    QVERIFY(searchInput->property("selectionColor").value<QColor>().lightnessF() > 0.7);

    QVERIFY2(warnings.isEmpty(), qPrintable(warnings.isEmpty() ? QString() : warnings.first().toString()));
}

void CanvasTests::backendDuplicateSpacingAndOffset() {
    Backend backend;
    const QString a = backend.addTextNode(130, 70, "Card A");
    const CanvasNode origA = *backend.findNode(a);

    // Single-node duplicate shifts right by width + 80px, same y
    backend.selectNode(a, false);
    backend.duplicateSelected();
    QCOMPARE(backend.nodeCount(), 2);
    const QString copyId = backend.singleSelectedNodeId();
    QVERIFY(!copyId.isEmpty() && copyId != a);
    const CanvasNode *copyA = backend.findNode(copyId);
    QVERIFY(copyA != nullptr);
    QCOMPARE(copyA->x, origA.x + origA.width + 80.0);
    QCOMPARE(copyA->y, origA.y);

    // Multi-node duplicate shifts whole group right by bboxWidth + 80px
    backend.selectAll();
    const double bboxW = (copyA->x + copyA->width) - origA.x;
    backend.duplicateSelected();
    QCOMPARE(backend.nodeCount(), 4);
    QCOMPARE(backend.selectedNodeCount(), 2);
    const QVariantMap selB = backend.selectionBounds();
    QCOMPARE(selB.value("x").toDouble(), origA.x + bboxW + 80.0);

    // Offset duplicate keeps originals stationary and is undoable
    backend.selectNode(a, false);
    const int beforeCount = backend.nodeCount();
    backend.duplicateSelectedWithOffset(120.0, 60.0);
    QCOMPARE(backend.nodeCount(), beforeCount + 1);
    const CanvasNode *offCopy = backend.findNode(backend.singleSelectedNodeId());
    QVERIFY(offCopy != nullptr);
    QCOMPARE(offCopy->x, origA.x + 120.0);
    QCOMPARE(offCopy->y, origA.y + 60.0);
    QCOMPARE(backend.findNode(a)->x, origA.x);
    QCOMPARE(backend.findNode(a)->y, origA.y);
    backend.undo();
    QCOMPARE(backend.nodeCount(), beforeCount);
}

void CanvasTests::backendTidyCanvasClampsDeoverlapsAndReroutes() {
    Backend backend;
    const QString g = backend.addGroupNode(300, 300, "Group");
    backend.resizeNode(g, 0, 0, 400, 300);

    const QString m1 = backend.addTextNode(120, 120, "M1");
    backend.resizeNode(m1, 20, 40, 300, 120); // clamps -> 320
    const QString m2 = backend.addTextNode(150, 130, "M2");
    backend.resizeNode(m2, 60, 60, 420, 120); // overlaps m1, clamps -> 440

    const QString solo = backend.addTextNode(200, 200, "Solo");
    backend.resizeNode(solo, 360, 80, 560, 140); // overlaps group edge (center outside), clamps -> 600

    const QString edgeId = backend.addEdge(m1, "top", solo, "bottom");
    QVERIFY(!edgeId.isEmpty());

    const CanvasNode origM1 = *backend.findNode(m1);
    backend.tidyCanvas();

    // 1. Widths clamped to nearest preset (320 / 440 / 600)
    QCOMPARE(backend.findNode(m1)->width, 320.0);
    QCOMPARE(backend.findNode(m2)->width, 440.0);
    QCOMPARE(backend.findNode(solo)->width, 600.0);

    // 2. Members no longer overlap inside group
    const QRectF r1 = backend.findNode(m1)->rect();
    const QRectF r2 = backend.findNode(m2)->rect();
    QVERIFY(!r1.intersects(r2));

    // 3. Group auto-fits members with top clearance & padding
    const QRectF gr = backend.findNode(g)->rect();
    QVERIFY(gr.left() <= std::min(r1.left(), r2.left()) - 23.0);
    QVERIFY(gr.top() <= std::min(r1.top(), r2.top()) - 51.0);
    QVERIFY(gr.right() >= std::max(r1.right(), r2.right()) + 23.0);
    QVERIFY(gr.bottom() >= std::max(r1.bottom(), r2.bottom()) + 23.0);

    // 4. Standalone card does not overlap group (at least 140px gap)
    const QRectF rs = backend.findNode(solo)->rect();
    QVERIFY(!rs.intersects(gr));
    QVERIFY(rs.left() >= gr.right() + 140.0 || rs.top() >= gr.bottom() + 140.0
            || gr.left() >= rs.right() + 140.0 || gr.top() >= rs.bottom() + 140.0);

    // 5. Edge sides updated away from bogus top->bottom if horizontal
    const CanvasEdge *e = backend.findEdge(edgeId);
    QVERIFY(e != nullptr);
    QVERIFY(!e->fromSide.isEmpty() && !e->toSide.isEmpty());

    // 6. Single undo reverts the entire tidy cleanly
    backend.undo();
    QCOMPARE(backend.findNode(m1)->width, origM1.width);
    QCOMPARE(backend.findNode(m1)->x, origM1.x);
    QCOMPARE(backend.findNode(m1)->y, origM1.y);
}

void CanvasTests::qmlCtrlDragDuplicateGhostAndTidyButton() {
    QTemporaryDir themeDir;
    QDir(themeDir.path()).mkpath("theme");
    write(themeDir.path() + "/theme/colors.toml",
          "mode = \"dark\"\n"
          "accent = \"#81a1c1\"\n"
          "background = \"#2e3440\"\n"
          "darker_background = \"#191c23\"\n"
          "foreground = \"#d8dee9\"\n");

    Theme theme(themeDir.path());
    Translator translator(themeDir.path());
    Backend backend;
    const QString a = backend.addTextNode(200, 200, "Original");
    const CanvasNode orig = *backend.findNode(a);

    QQmlApplicationEngine engine;
    QList<QQmlError> warnings;
    QObject::connect(&engine, &QQmlApplicationEngine::warnings, &engine, [&](const QList<QQmlError> &w) {
        warnings.append(w);
    });
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.rootContext()->setContextProperty("webEngineAvailable", false);
    engine.load(QUrl("qrc:/Main.qml"));

    QVERIFY(!engine.rootObjects().isEmpty());
    auto *win = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(win != nullptr);
    QTest::qWait(60);

    // Top bar Tidy Canvas icon button is visible
    QQuickItem *tidyBtn = findItemByObjectName(win->contentItem(), "tidyCanvasButton");
    QVERIFY(tidyBtn != nullptr);
    QVERIFY(tidyBtn->isVisible());

    // Ctrl+Drag shows outline-only ghost and drops duplicate while keeping original stationary
    QQuickItem *nodeItem = findNodeItem(win, a);
    QVERIFY(nodeItem != nullptr);
    QQuickItem *ghost = findItemByObjectName(win->contentItem(), "duplicateGhostOverlay");
    QVERIFY(ghost != nullptr);
    QVERIFY(!ghost->isVisible());

    const QPointF startScene = nodeItem->mapToScene(QPointF(nodeItem->width() * 0.5, nodeItem->height() * 0.5));
    const QPointF endScene = startScene + QPointF(100, 40);

    QTest::mousePress(win, Qt::LeftButton, Qt::ControlModifier, startScene.toPoint());
    QTest::mouseMove(win, endScene.toPoint(), 20);
    QTest::qWait(20);
    QVERIFY(ghost->isVisible());
    // Original card stayed stationary during Ctrl+Drag
    QCOMPARE(backend.findNode(a)->x, orig.x);
    QCOMPARE(backend.findNode(a)->y, orig.y);

    QTest::mouseRelease(win, Qt::LeftButton, Qt::ControlModifier, endScene.toPoint());
    QTest::qWait(30);
    QVERIFY(!ghost->isVisible());
    QCOMPARE(backend.nodeCount(), 2);
    QCOMPARE(backend.findNode(a)->x, orig.x);
    QCOMPARE(backend.findNode(a)->y, orig.y);
    const CanvasNode *dup = backend.findNode(backend.singleSelectedNodeId());
    QVERIFY(dup != nullptr && dup->id != a);
    QVERIFY(dup->x > orig.x + 50.0);

    QVERIFY2(warnings.isEmpty(), qPrintable(warnings.isEmpty() ? QString() : warnings.first().toString()));
}

void CanvasTests::liveMarkdownHighlighterHidesAndRevealsSyntax() {
    QTextDocument doc;
    doc.setPlainText("# Heading\n"
                     "Some **bold** and `code`\n"
                     "- [x] Task item\n");

    LiveMarkdownHighlighter hl;
    hl.setForeground(QColor("#d8dee9"));
    hl.setMuted(QColor("#667080"));
    hl.setAccent(QColor("#81a1c1"));
    hl.setCodeBackground(QColor(255, 255, 255, 23));
    hl.setCodeForeground(QColor("#d8dee9"));
    hl.setBasePixelSize(16.0);
    hl.setDocument(&doc);
    hl.rehighlight();

    auto formatAt = [](const QTextBlock &block, int pos) -> QTextCharFormat {
        const auto ranges = block.layout()->formats();
        for (const auto &r : ranges) {
            if (pos >= r.start && pos < r.start + r.length)
                return r.format;
        }
        return {};
    };

    // 1. Inactive heading line hides `# ` token and styles heading scaled + bold
    const QTextBlock hBlock = doc.findBlockByNumber(0);
    const QTextCharFormat hTok = formatAt(hBlock, 0);
    QCOMPARE(hTok.foreground().color(), QColor(Qt::transparent));
    QVERIFY(hTok.fontPointSize() <= 0.2);
    const QTextCharFormat hBody = formatAt(hBlock, 2);
    QVERIFY(hBody.fontWeight() >= QFont::DemiBold);
    QCOMPARE(hBody.intProperty(QTextFormat::FontPixelSize), 22);

    // 2. Inactive line hides `**` and `` ` `` tokens, keeps bold & code background
    const QTextBlock pBlock = doc.findBlockByNumber(1);
    QCOMPARE(formatAt(pBlock, 5).foreground().color(), QColor(Qt::transparent)); // **
    QVERIFY(formatAt(pBlock, 5).fontPointSize() <= 0.2);
    QCOMPARE(formatAt(pBlock, 7).fontWeight(), static_cast<int>(QFont::Bold)); // bold
    QCOMPARE(formatAt(pBlock, 18).foreground().color(), QColor(Qt::transparent)); // `
    QCOMPARE(formatAt(pBlock, 19).background().color(), QColor(255, 255, 255, 23)); // code

    // 3. Moving cursorBlock from -1 -> 0 -> 1 only rehighlights changed blocks
    const int before = hl.partialRehighlightCount();
    hl.setCursorBlock(0);
    QCOMPARE(hl.partialRehighlightCount() - before, 1);
    const QTextCharFormat hTokActive = formatAt(doc.findBlockByNumber(0), 0);
    QCOMPARE(hTokActive.foreground().color(), QColor("#667080"));
    QVERIFY(hTokActive.fontPointSize() <= 0.0 || hTokActive.intProperty(QTextFormat::FontPixelSize) >= 16);

    const int mid = hl.partialRehighlightCount();
    hl.setCursorBlock(1);
    QCOMPARE(hl.partialRehighlightCount() - mid, 2); // only old (0) and new (1)
    QCOMPARE(formatAt(doc.findBlockByNumber(0), 0).foreground().color(), QColor(Qt::transparent));
    QCOMPARE(formatAt(doc.findBlockByNumber(1), 5).foreground().color(), QColor("#667080"));
}

void CanvasTests::markdownBlockOpsMovesRangesAndUndoes() {
    MarkdownBlockOps ops;
    const QString sample = "# Title\n"
                           "- First\n"
                           "- Second\n"
                           "```sh\n"
                           "echo hi\n"
                           "```\n"
                           "End";

    // Single-line range for heading & list item
    const QVariantMap hRange = ops.blockRangeAtLine(sample, 0);
    QCOMPARE(hRange.value("startLine").toInt(), 0);
    QCOMPARE(hRange.value("endLine").toInt(), 0);

    // Full enclosing range for fenced code block
    const QVariantMap fRange = ops.blockRangeAtLine(sample, 4);
    QCOMPARE(fRange.value("startLine").toInt(), 3);
    QCOMPARE(fRange.value("endLine").toInt(), 5);

    QTextDocument doc;
    doc.setPlainText(sample);

    // Move fenced code block (lines 3..5) to line 1 (right under # Title)
    const int newStart = ops.moveBlockRange(&doc, 3, 5, 1);
    QCOMPARE(newStart, 1);
    QCOMPARE(doc.toPlainText(),
             QString("# Title\n```sh\necho hi\n```\n- First\n- Second\nEnd"));

    // Full undo restores original document cleanly
    doc.undo();
    QCOMPARE(doc.toPlainText(), sample);

    // Redo re-applies cleanly
    doc.redo();
    QCOMPARE(doc.toPlainText(),
             QString("# Title\n```sh\necho hi\n```\n- First\n- Second\nEnd"));

    // No-op when dropping inside source range
    const int same = ops.moveBlockRange(&doc, 1, 3, 2);
    QCOMPARE(same, 1);
}

void CanvasTests::qmlLiveMarkdownEditorWiresCursorAndHandle() {
    QTemporaryDir themeDir;
    QDir(themeDir.path()).mkpath("theme");
    write(themeDir.path() + "/theme/colors.toml",
          "mode = \"dark\"\n"
          "accent = \"#81a1c1\"\n"
          "background = \"#2e3440\"\n"
          "darker_background = \"#191c23\"\n"
          "foreground = \"#d8dee9\"\n");

    Theme theme(themeDir.path());
    Translator translator(themeDir.path());
    Backend backend;
    const QString cardId = backend.addTextNode(200, 200, "# Hello\n\n- [ ] Task\n");

    QQmlApplicationEngine engine;
    QList<QQmlError> warnings;
    QObject::connect(&engine, &QQmlApplicationEngine::warnings, &engine, [&](const QList<QQmlError> &w) {
        warnings.append(w);
    });
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.rootContext()->setContextProperty("webEngineAvailable", false);
    engine.load(QUrl("qrc:/Main.qml"));

    QVERIFY(!engine.rootObjects().isEmpty());
    auto *win = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(win != nullptr);
    QTest::qWait(60);

    // Open inline card edit mode -> LiveMarkdownEditor is active
    win->setProperty("editingNodeId", cardId);
    QTest::qWait(40);
    QQuickItem *cardNode = findNodeItem(win, cardId);
    QVERIFY(cardNode != nullptr);
    QQuickItem *inlineEd = findItemByObjectName(cardNode, "inlineMarkdownEditor");
    QVERIFY(inlineEd != nullptr);
    QVERIFY(inlineEd->isVisible());
    QQuickItem *inlineTe = findItemByObjectName(inlineEd, "liveMarkdownTextEdit");
    QVERIFY(inlineTe != nullptr);
    QVERIFY(findItemByObjectName(inlineEd, "blockDragHandle") != nullptr);

    // Regression test: moving cursor onto a `- [x] **foo**` line MUST reveal `- [x] ` and `**`
    // while keeping another inactive checklist line's `- [x] ` collapsed (0.1pt transparent).
    backend.setNodeText(cardId, "- [x] **First** item\n- [x] Second item\n");
    QMetaObject::invokeMethod(inlineEd, "setContent", Q_ARG(QVariant, QString("- [x] **First** item\n- [x] Second item\n")));
    inlineTe->forceActiveFocus();
    inlineTe->setProperty("cursorPosition", 4); // inside line 0
    QTest::qWait(40);

    auto *qdoc = inlineTe->property("textDocument").value<QQuickTextDocument *>();
    QVERIFY(qdoc != nullptr && qdoc->textDocument() != nullptr);
    auto fmtAt = [](const QTextBlock &b, int pos) -> QTextCharFormat {
        if (!b.isValid() || !b.layout())
            return {};
        for (const auto &r : b.layout()->formats()) {
            if (pos >= r.start && pos < r.start + r.length)
                return r.format;
        }
        return {};
    };
    const QTextBlock activeLine = qdoc->textDocument()->findBlockByNumber(0);
    const QTextBlock inactiveLine = qdoc->textDocument()->findBlockByNumber(1);
    const QTextCharFormat activePrefix = fmtAt(activeLine, 0);
    const QTextCharFormat activeBoldTok = fmtAt(activeLine, 6);
    const QTextCharFormat inactivePrefix = fmtAt(inactiveLine, 0);
    QVERIFY2(activePrefix.foreground().color() != QColor(Qt::transparent),
             "Active checklist line `- [x] ` prefix must be visible!");
    QVERIFY2(activePrefix.fontPointSize() <= 0.0 || activePrefix.fontPointSize() > 1.0,
             "Active checklist line `- [x] ` prefix must not be 0.1pt!");
    QVERIFY2(activeBoldTok.foreground().color() != QColor(Qt::transparent),
             "Active line `**` token must be visible!");
    QCOMPARE(inactivePrefix.foreground().color(), QColor(Qt::transparent));
    QVERIFY(inactivePrefix.fontPointSize() <= 0.2);

    // Exit inline edit and open Focus overlay edit mode -> LiveMarkdownEditor active there too
    win->setProperty("editingNodeId", QString());
    win->setProperty("focusedNodeId", cardId);
    win->setProperty("focusEditing", true);
    QTest::qWait(40);
    QQuickItem *focusEd = findItemByObjectName(win->contentItem(), "focusMarkdownEditor");
    QVERIFY(focusEd != nullptr);
    QVERIFY(focusEd->isVisible());
    QVERIFY(findItemByObjectName(focusEd, "liveMarkdownTextEdit") != nullptr);

    QVERIFY2(warnings.isEmpty(), qPrintable(warnings.isEmpty() ? QString() : warnings.first().toString()));
}

void CanvasTests::liveMarkdownNestedBoldCodeAndPerRowChecklist() {
    QTextDocument doc;
    doc.setPlainText("**Unlimited `REC` (`[R]`):**\n"
                     "- [x] Checked item\n"
                     "- Bullet item\n");

    LiveMarkdownHighlighter hl;
    hl.setForeground(QColor("#d8dee9"));
    hl.setMuted(QColor("#667080"));
    hl.setAccent(QColor("#81a1c1"));
    hl.setCodeBackground(QColor(255, 255, 255, 23));
    hl.setCodeForeground(QColor("#d8dee9"));
    hl.setBasePixelSize(16.0);
    hl.setDocument(&doc);
    hl.rehighlight();

    auto formatAt = [](const QTextBlock &block, int pos) -> QTextCharFormat {
        const auto ranges = block.layout()->formats();
        for (const auto &r : ranges) {
            if (pos >= r.start && pos < r.start + r.length)
                return r.format;
        }
        return {};
    };

    // 1. Nested backticks inside **bold** stay collapsed on inactive line
    const QTextBlock b0 = doc.findBlockByNumber(0);
    const QString t0 = b0.text();
    const int tickIdx = t0.indexOf('`');
    QVERIFY(tickIdx >= 0);
    QCOMPARE(formatAt(b0, tickIdx).foreground().color(), QColor(Qt::transparent));
    QVERIFY(formatAt(b0, tickIdx).fontPointSize() <= 0.2);
    // Code interior keeps codeBackground AND bold weight
    QCOMPARE(formatAt(b0, tickIdx + 1).background().color(), QColor(255, 255, 255, 23));
    QCOMPARE(formatAt(b0, tickIdx + 1).fontWeight(), static_cast<int>(QFont::Bold));

    // Active line reveals backtick delimiter in muted color
    hl.setCursorBlock(0);
    QCOMPARE(formatAt(doc.findBlockByNumber(0), tickIdx).foreground().color(), QColor("#667080"));

    // 2. Inactive checklist hides `- [x] ` prefix and keeps checked text with ZERO strikethrough
    const QTextBlock b1 = doc.findBlockByNumber(1);
    QCOMPARE(formatAt(b1, 0).foreground().color(), QColor(Qt::transparent));
    QVERIFY(formatAt(b1, 0).fontPointSize() <= 0.2);
    QVERIFY(!formatAt(b1, 6).fontStrikeOut());

    // Active checklist row reveals raw `- [x] `
    hl.setCursorBlock(1);
    QCOMPARE(formatAt(doc.findBlockByNumber(1), 0).foreground().color(), QColor("#81a1c1"));

    // 3. Inactive bullet hides `- ` prefix; active reveals it
    const QTextBlock b2 = doc.findBlockByNumber(2);
    QCOMPARE(formatAt(b2, 0).foreground().color(), QColor(Qt::transparent));
    hl.setCursorBlock(2);
    QCOMPARE(formatAt(doc.findBlockByNumber(2), 0).foreground().color(), QColor("#81a1c1"));
}

void CanvasTests::markdownBlockOpsLayoutAndSmartLists() {
    MarkdownBlockOps ops;

    // 1. Document layout applies 152% line height + bottom margin (8 heading / 6 body)
    //    without corrupting QTextDocument's editBlock depth (subsequent edits must still
    //    emit contentsChanged and undo cleanly!).
    QTextDocument layoutDoc;
    layoutDoc.setPlainText("# Heading\n- [ ] Task\nParagraph");
    layoutDoc.setModified(false);
    ops.applyDocumentLayout(&layoutDoc, 152.0, 6.0, 8.0);
    QVERIFY(!layoutDoc.isModified());
    QVERIFY(!layoutDoc.isUndoAvailable());
    QCOMPARE(layoutDoc.findBlockByNumber(0).blockFormat().lineHeight(), 152.0);
    QCOMPARE(layoutDoc.findBlockByNumber(0).blockFormat().lineHeightType(),
             static_cast<int>(QTextBlockFormat::ProportionalHeight));
    QCOMPARE(layoutDoc.findBlockByNumber(0).blockFormat().bottomMargin(), 8.0);
    QCOMPARE(layoutDoc.findBlockByNumber(1).blockFormat().bottomMargin(), 6.0);
    QCOMPARE(layoutDoc.findBlockByNumber(1).blockFormat().leftMargin(), 22.0);
    QCOMPARE(layoutDoc.findBlockByNumber(2).blockFormat().leftMargin(), 0.0);

    int contentsChangedCount = 0;
    QObject::connect(&layoutDoc, &QTextDocument::contentsChanged, &layoutDoc, [&]() {
        ++contentsChangedCount;
    });
    QTextCursor postCursor(&layoutDoc);
    postCursor.movePosition(QTextCursor::End);
    postCursor.insertText("!");
    QVERIFY2(contentsChangedCount > 0, "applyDocumentLayout must not leave editBlock depth wedged!");
    QVERIFY(layoutDoc.toPlainText().endsWith("Paragraph!"));
    layoutDoc.undo();
    QCOMPARE(layoutDoc.toPlainText(), QString("# Heading\n- [ ] Task\nParagraph"));

    // 2. Smart Enter on checklist -> new unchecked item -> second Enter cancels empty marker
    QTextDocument taskDoc;
    taskDoc.setPlainText("- [x] First");
    const int p1 = ops.handleSmartEnter(&taskDoc, taskDoc.characterCount() - 1);
    QVERIFY(p1 >= 0);
    QCOMPARE(taskDoc.toPlainText(), QString("- [x] First\n- [ ] "));
    const int p2 = ops.handleSmartEnter(&taskDoc, p1);
    QVERIFY(p2 >= 0);
    QCOMPARE(taskDoc.toPlainText(), QString("- [x] First\n"));
    taskDoc.undo();
    QCOMPARE(taskDoc.toPlainText(), QString("- [x] First\n- [ ] "));
    taskDoc.undo();
    QCOMPARE(taskDoc.toPlainText(), QString("- [x] First"));

    // 3. Smart Enter on numbered list auto-increments (1. -> 2.)
    QTextDocument numDoc;
    numDoc.setPlainText("1. One");
    QVERIFY(ops.handleSmartEnter(&numDoc, numDoc.characterCount() - 1) >= 0);
    QCOMPARE(numDoc.toPlainText(), QString("1. One\n2. "));

    // 4. Smart Enter on bullet list preserves marker & indent
    QTextDocument bulletDoc;
    bulletDoc.setPlainText("  * Item");
    QVERIFY(ops.handleSmartEnter(&bulletDoc, bulletDoc.characterCount() - 1) >= 0);
    QCOMPARE(bulletDoc.toPlainText(), QString("  * Item\n  * "));

    // 5. Tab indents 2 spaces; Shift+Tab outdents up to 2 spaces (undoable)
    QTextDocument indentDoc;
    indentDoc.setPlainText("- A\n- B");
    const QVariantMap ind = ops.indentSelection(&indentDoc, 0, indentDoc.characterCount() - 1, false);
    QCOMPARE(indentDoc.toPlainText(), QString("  - A\n  - B"));
    ops.indentSelection(&indentDoc, ind.value("start").toInt(), ind.value("end").toInt(), true);
    QCOMPARE(indentDoc.toPlainText(), QString("- A\n- B"));
    indentDoc.undo();
    QCOMPARE(indentDoc.toPlainText(), QString("  - A\n  - B"));

    // 6. toggleCheckboxAtLine flips [ ] <-> [x]
    QVERIFY(ops.toggleCheckboxAtLine(&taskDoc, 0));
    QCOMPARE(taskDoc.toPlainText(), QString("- [ ] First"));
    QVERIFY(ops.toggleCheckboxAtLine(&taskDoc, 0));
    QCOMPARE(taskDoc.toPlainText(), QString("- [x] First"));
}

void CanvasTests::qmlEditModeAndViewModeVisualRegression() {
    QTemporaryDir themeDir;
    QDir(themeDir.path()).mkpath("theme");
    write(themeDir.path() + "/theme/colors.toml",
          "mode = \"dark\"\n"
          "accent = \"#81a1c1\"\n"
          "background = \"#2e3440\"\n"
          "darker_background = \"#191c23\"\n"
          "foreground = \"#d8dee9\"\n");

    Theme theme(themeDir.path());
    Translator translator(themeDir.path());
    Backend backend;
    const QString md = "# Hello World\n"
                       "- [x] **Hyprland `0.57.2` Fix:** Wrapped checklist text\n"
                       "- [ ] Unchecked item\n"
                       "asdfasdfasdfasdfasdfasdfasdfasdfasdfasdfasdfasdfasdfasdfasdf";
    const QString cardId = backend.addTextNode(120, 120, md);
    backend.resizeNode(cardId, 120, 120, 360, 360);

    QQmlApplicationEngine engine;
    QList<QQmlError> warnings;
    QObject::connect(&engine, &QQmlApplicationEngine::warnings, &engine, [&](const QList<QQmlError> &w) {
        warnings.append(w);
    });
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.rootContext()->setContextProperty("webEngineAvailable", false);
    engine.load(QUrl("qrc:/Main.qml"));

    QVERIFY(!engine.rootObjects().isEmpty());
    auto *win = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(win != nullptr);
    QTest::qWait(80);

    QQuickItem *card = findNodeItem(win, cardId);
    QVERIFY(card != nullptr);
    QQuickItem *cardTextView = findItemByObjectName(card, "cardTextView");
    QVERIFY(cardTextView != nullptr);

    // 1. View mode: cardTextView uses Text.Wrap (WrapAtWordBoundaryOrAnywhere) so long unbroken tokens wrap inside card
    QCOMPARE(cardTextView->property("wrapMode").toInt(), static_cast<int>(QTextOption::WrapAtWordBoundaryOrAnywhere));
    QVERIFY2(cardTextView->property("contentWidth").toReal() <= cardTextView->width() + 2.0,
             "Long unbroken token must wrap within cardTextView width!");

    // Helper: count bright foreground-like pixels in a scene-space rect of a grabbed window image
    auto countVisiblePixels = [](const QImage &img, const QRectF &sceneRect, const QColor &bg) -> int {
        const qreal dpr = img.devicePixelRatio();
        const int x1 = std::clamp(int(std::floor(sceneRect.left() * dpr)), 0, img.width() - 1);
        const int y1 = std::clamp(int(std::floor(sceneRect.top() * dpr)), 0, img.height() - 1);
        const int x2 = std::clamp(int(std::ceil(sceneRect.right() * dpr)), 0, img.width() - 1);
        const int y2 = std::clamp(int(std::ceil(sceneRect.bottom() * dpr)), 0, img.height() - 1);
        int count = 0;
        for (int y = y1; y <= y2; ++y) {
            for (int x = x1; x <= x2; ++x) {
                const QColor c = img.pixelColor(x, y);
                const int diff = std::abs(c.red() - bg.red())
                                 + std::abs(c.green() - bg.green())
                                 + std::abs(c.blue() - bg.blue());
                if (diff > 60)
                    ++count;
            }
        }
        return count;
    };

    const QColor cardBg = theme.canvasBackground();

    // 2. View mode grab: verify unchecked checkbox has intact left-stroke pixels (not clipped!)
    const QImage viewImg = win->grabWindow();
    QVERIFY(!viewImg.isNull());
    const QPointF tvTopLeft = cardTextView->mapToScene(QPointF(0, 0));
    const QPointF tvBotRight = cardTextView->mapToScene(QPointF(cardTextView->width(), cardTextView->height()));
    const QRectF tvScene(tvTopLeft, tvBotRight);
    QVERIFY2(countVisiblePixels(viewImg, tvScene, cardBg) > 500, "View mode card must render text pixels!");

    // In the left strip of cardTextView (x in [2..24] local), both checkboxes should have clean
    // vertical stroke pixels with clear dark margin at x=0..2 (never clipped at x=0).
    const QRectF cbStrip(cardTextView->mapToScene(QPointF(2, 30)),
                         cardTextView->mapToScene(QPointF(24, 180)));
    QVERIFY2(countVisiblePixels(viewImg, cbStrip, cardBg) > 60,
             "View mode checkboxes must render intact inside left strip!");

    // 3. Enter edit mode and verify EVERY line renders visible foreground pixels (never blank!)
    win->setProperty("editingNodeId", cardId);
    QTest::qWait(80);
    QQuickItem *ed = findItemByObjectName(card, "inlineMarkdownEditor");
    QVERIFY(ed != nullptr && ed->isVisible());
    QQuickItem *te = findItemByObjectName(ed, "liveMarkdownTextEdit");
    QVERIFY(te != nullptr && te->isVisible());
    auto *qdoc = te->property("textDocument").value<QQuickTextDocument *>();
    QVERIFY(qdoc != nullptr && qdoc->textDocument() != nullptr);

    const QImage editEndImg = win->grabWindow();
    QVERIFY(!editEndImg.isNull());
    for (int blockNum = 0; blockNum < 4; ++blockNum) {
        const QTextBlock b = qdoc->textDocument()->findBlockByNumber(blockNum);
        QVERIFY(b.isValid());
        const QRectF br = qdoc->textDocument()->documentLayout()->blockBoundingRect(b);
        const QRectF sceneBand(te->mapToScene(br.topLeft()), te->mapToScene(br.bottomRight()));
        const int px = countVisiblePixels(editEndImg, sceneBand, cardBg);
        QVERIFY2(px > 40,
                 qPrintable(QString("Edit mode block %1 rendered only %2 visible pixels (text vanished!)")
                                .arg(blockNum).arg(px)));
    }

    // 4. Move cursor to line 0 (`# Hello World`) and verify the `# ` prefix actually paints on screen!
    const QTextBlock b0 = qdoc->textDocument()->findBlockByNumber(0);
    const QRectF b0Rect = qdoc->textDocument()->documentLayout()->blockBoundingRect(b0);
    // Capture line 0 left 20px while line 0 is INACTIVE (cursor at end -> line 3)
    const QRectF hashSceneRect(te->mapToScene(QPointF(0, b0Rect.top())),
                               te->mapToScene(QPointF(20, b0Rect.bottom())));
    const QImage line0InactiveCrop = editEndImg.copy(
        QRectF(hashSceneRect.topLeft() * editEndImg.devicePixelRatio(),
               hashSceneRect.bottomRight() * editEndImg.devicePixelRatio()).toAlignedRect());

    te->forceActiveFocus();
    te->setProperty("cursorPosition", 4); // line 0
    QTest::qWait(80);
    const QImage editLine0Img = win->grabWindow();
    const QImage line0ActiveCrop = editLine0Img.copy(
        QRectF(hashSceneRect.topLeft() * editLine0Img.devicePixelRatio(),
               hashSceneRect.bottomRight() * editLine0Img.devicePixelRatio()).toAlignedRect());
    QVERIFY2(line0ActiveCrop != line0InactiveCrop,
             "Moving cursor to heading line 0 must visually repaint `# ` on screen!");

    // 5. Move cursor to line 1 (`- [x] **Hyprland ...`) and verify `- [x] ` visibly paints on screen!
    const QTextBlock b1 = qdoc->textDocument()->findBlockByNumber(1);
    const QRectF b1Rect = qdoc->textDocument()->documentLayout()->blockBoundingRect(b1);
    const QRectF taskSceneRect(te->mapToScene(QPointF(20, b1Rect.top())),
                               te->mapToScene(QPointF(90, b1Rect.top() + 26)));
    const QImage line1InactiveCrop = editLine0Img.copy(
        QRectF(taskSceneRect.topLeft() * editLine0Img.devicePixelRatio(),
               taskSceneRect.bottomRight() * editLine0Img.devicePixelRatio()).toAlignedRect());

    te->setProperty("cursorPosition", 20); // line 1
    QTest::qWait(80);
    const QImage editLine1Img = win->grabWindow();
    const QImage line1ActiveCrop = editLine1Img.copy(
        QRectF(taskSceneRect.topLeft() * editLine1Img.devicePixelRatio(),
               taskSceneRect.bottomRight() * editLine1Img.devicePixelRatio()).toAlignedRect());
    QVERIFY2(line1ActiveCrop != line1InactiveCrop,
             "Moving cursor to checklist line 1 must visually repaint `- [x] ` on screen!");
    QVERIFY2(countVisiblePixels(editLine1Img, taskSceneRect, cardBg) > 30,
             "Revealed `- [x] ` prefix on line 1 must have visible foreground pixels!");

    QVERIFY2(warnings.isEmpty(), qPrintable(warnings.isEmpty() ? QString() : warnings.first().toString()));
}

void CanvasTests::backendUndoThenNewEditStaysDirtyAndAutoSaves() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath("undo-branch.canvas");

    Backend backend;
    const QString id = backend.addTextNode(100, 100, "State A");
    QVERIFY(backend.saveToFile(path));
    QVERIFY(!backend.dirty());

    // Edit B and save B (m_savedHistoryIndex == 2)
    backend.setNodeText(id, "State B");
    QVERIFY(backend.dirty());
    QVERIFY(backend.saveToFile(path));
    QVERIFY(!backend.dirty());

    // Undo back to A (before 400ms autosave fires)
    backend.undo();
    QCOMPARE(backend.findNode(id)->text, QStringLiteral("State A"));
    QVERIFY(backend.dirty());

    // New edit C truncates the saved branch B; must remain dirty and autosave C!
    backend.setNodeText(id, "State C");
    QCOMPARE(backend.findNode(id)->text, QStringLiteral("State C"));
    QVERIFY2(backend.dirty(), "Editing after undoing past a saved state must keep dirty == true");

    QTRY_VERIFY_WITH_TIMEOUT(!backend.dirty(), 1500);
    QFile savedFile(path);
    QVERIFY(savedFile.open(QIODevice::ReadOnly));
    CanvasSnapshot onDisk;
    QString err;
    QVERIFY2(CanvasDocument::fromJson(savedFile.readAll(), &onDisk, &err), qPrintable(err));
    QCOMPARE(onDisk.nodes.size(), 1);
    QCOMPARE(onDisk.nodes.first().text, QStringLiteral("State C"));
}

void CanvasTests::backendSaveDetectsExternalDiskModification() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath("conflict.canvas");

    Backend backend;
    const QString id = backend.addTextNode(0, 0, "Initial");
    QVERIFY(backend.saveToFile(path));
    QVERIFY(!backend.dirty());

    // Make a local unsaved edit
    backend.setNodeText(id, "Local GUI Edit");
    QVERIFY(backend.dirty());

    // Externally modify the file on disk (simulating karta-cli writing concurrently)
    CanvasSnapshot external;
    CanvasNode extNode;
    extNode.id = id;
    extNode.type = "text";
    extNode.x = 0;
    extNode.y = 0;
    extNode.width = 250;
    extNode.height = 120;
    extNode.text = "External CLI Edit";
    external.nodes.append(extNode);
    const QByteArray externalBytes = CanvasDocument::toJson(external);
    write(path, externalBytes);

    QSignalSpy conflictSpy(&backend, &Backend::saveConflictDetected);
    QVERIFY(!backend.saveToFile(path));
    QCOMPARE(conflictSpy.count(), 1);
    QVERIFY(!backend.lastError().isEmpty());
    QVERIFY(backend.dirty());

    // External edit on disk must not have been clobbered
    QFile check(path);
    QVERIFY(check.open(QIODevice::ReadOnly));
    QCOMPARE(check.readAll(), externalBytes);
}

void CanvasTests::backendTidyCanvasStrictWeakOrderingNestedAndMembership() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath("tidy-nested.canvas");

    // 1. Actual intransitive-trap coordinates (2,0), (1,30), (0,60) + nested group
    //    + width-clamp boundary card (center shifts 360 -> 420 across group right edge 400)
    //    + two partially overlapping sibling groups that must stay siblings (not nest)
    const QByteArray raw = R"({
        "nodes": [
            {"id": "outer", "type": "group", "x": 0, "y": 0, "width": 700, "height": 500, "label": "Outer"},
            {"id": "inner", "type": "group", "x": 40, "y": 80, "width": 400, "height": 260, "label": "Inner"},
            {"id": "in_card", "type": "text", "x": 60, "y": 140, "width": 200, "height": 100, "text": "Inside inner"},
            {"id": "trap_a", "type": "text", "x": 902, "y": 0, "width": 200, "height": 100, "text": "Trap A"},
            {"id": "trap_b", "type": "text", "x": 901, "y": 30, "width": 200, "height": 100, "text": "Trap B"},
            {"id": "trap_c", "type": "text", "x": 900, "y": 60, "width": 200, "height": 100, "text": "Trap C"},
            {"id": "edge_g", "type": "group", "x": 0, "y": 700, "width": 400, "height": 220, "label": "EdgeG"},
            {"id": "edge_c", "type": "text", "x": 260, "y": 760, "width": 200, "height": 100, "text": "Right edge"},
            {"id": "sib_a", "type": "group", "x": 0, "y": 1200, "width": 600, "height": 400, "label": "SibA"},
            {"id": "sib_b", "type": "group", "x": 350, "y": 1300, "width": 400, "height": 200, "label": "SibB"}
        ],
        "edges": []
    })";
    write(path, raw);

    Backend backend;
    QVERIFY(backend.loadFromFile(path));
    backend.tidyCanvas();

    const CanvasNode *outer = backend.findNode("outer");
    const CanvasNode *inner = backend.findNode("inner");
    const CanvasNode *inCard = backend.findNode("in_card");
    const CanvasNode *edgeG = backend.findNode("edge_g");
    const CanvasNode *edgeC = backend.findNode("edge_c");
    const CanvasNode *sibA = backend.findNode("sib_a");
    const CanvasNode *sibB = backend.findNode("sib_b");
    QVERIFY(outer && inner && inCard && edgeG && edgeC && sibA && sibB);

    // Nested inner group stays inside outer group, and inner card stays inside inner group
    QVERIFY(outer->rect().contains(inner->rect()));
    QVERIFY(inner->rect().contains(inCard->rect().center()));
    // Card whose center was inside edge_g before width clamp remains inside edge_g after clamp
    QVERIFY(edgeG->rect().contains(edgeC->rect().center()));
    // Partially overlapping sibling groups must NOT be nested or intersect after tidy
    QVERIFY(!sibA->rect().intersects(sibB->rect()));
}

void CanvasTests::backendModelInsertRemoveSignalOrder() {
    Backend backend;
    auto *model = qobject_cast<QAbstractItemModel *>(backend.nodeModel());
    QVERIFY(model != nullptr);

    int preInsertCount = -1;
    int postInsertCount = -1;
    int preRemoveCount = -1;
    int postRemoveCount = -1;

    connect(model, &QAbstractItemModel::rowsAboutToBeInserted, this, [&](const QModelIndex &, int, int) {
        preInsertCount = model->rowCount();
    });
    connect(model, &QAbstractItemModel::rowsInserted, this, [&](const QModelIndex &, int, int) {
        postInsertCount = model->rowCount();
    });
    connect(model, &QAbstractItemModel::rowsAboutToBeRemoved, this, [&](const QModelIndex &, int, int) {
        preRemoveCount = model->rowCount();
    });
    connect(model, &QAbstractItemModel::rowsRemoved, this, [&](const QModelIndex &, int, int) {
        postRemoveCount = model->rowCount();
    });

    const QString id = backend.addTextNode(100, 100, "Hello");
    QCOMPARE(preInsertCount, 0);
    QCOMPARE(postInsertCount, 1);

    backend.selectNode(id, false);
    backend.deleteSelected();
    QCOMPARE(preRemoveCount, 1);
    QCOMPARE(postRemoveCount, 0);
}

void CanvasTests::backendEmptyGroupUsesExplicitCoordinates() {
    Backend backend;
    const QString gid = backend.addGroupNode(640, 480, "Empty");
    const CanvasNode *g = backend.findNode(gid);
    QVERIFY(g != nullptr);
    QCOMPARE(g->width, 380.0);
    QCOMPARE(g->height, 240.0);
    QCOMPARE(g->x, 640.0 - 190.0);
    QCOMPARE(g->y, 480.0 - 120.0);
}

void CanvasTests::backendReverseEdgeKeepsSingleArrowDirection() {
    Backend backend;
    const QString a = backend.addTextNode(0, 0, "A");
    const QString b = backend.addTextNode(400, 0, "B");
    const QString eid = backend.addEdge(a, "right", b, "left");
    QVERIFY(!eid.isEmpty());

    const CanvasEdge *before = backend.findEdge(eid);
    QVERIFY(before != nullptr);
    QCOMPARE(before->fromNode, a);
    QCOMPARE(before->toNode, b);
    QCOMPARE(before->fromEnd, QString());
    QCOMPARE(before->toEnd, QStringLiteral("arrow"));

    backend.reverseEdge(eid);
    const CanvasEdge *after = backend.findEdge(eid);
    QVERIFY(after != nullptr);
    QCOMPARE(after->fromNode, b);
    QCOMPARE(after->toNode, a);
    QCOMPARE(after->fromSide, QStringLiteral("left"));
    QCOMPARE(after->toSide, QStringLiteral("right"));
    QVERIFY2(after->fromEnd != QStringLiteral("arrow"),
             "Reversing a single-ended arrow must not turn it bidirectional");
    QCOMPARE(after->toEnd, QStringLiteral("arrow"));
    QCOMPARE(backend.selectedEdgeArrowStyle(), QStringLiteral("→"));
}

void CanvasTests::documentValidationChecksIntegersColorAndBackgroundStyle() {
    // Fractional x rejected
    const QByteArray frac = R"({
        "nodes": [{"id": "n1", "type": "text", "x": 12.5, "y": 0, "width": 100, "height": 80, "text": "Hi"}],
        "edges": []
    })";
    QVERIFY(!CanvasDocument::validate(frac).valid);

    // Invalid backgroundStyle rejected
    const QByteArray badBg = R"({
        "nodes": [{"id": "g1", "type": "group", "x": 0, "y": 0, "width": 200, "height": 200, "backgroundStyle": "stretch"}],
        "edges": []
    })";
    QVERIFY(!CanvasDocument::validate(badBg).valid);

    // Invalid color rejected on node and edge
    const QByteArray badColor = R"({
        "nodes": [{"id": "n1", "type": "text", "x": 0, "y": 0, "width": 100, "height": 80, "color": "notacolor", "text": "Hi"}],
        "edges": []
    })";
    QVERIFY(!CanvasDocument::validate(badColor).valid);

    const QByteArray badEdgeColor = R"({
        "nodes": [
            {"id": "n1", "type": "text", "x": 0, "y": 0, "width": 100, "height": 80, "text": "A"},
            {"id": "n2", "type": "text", "x": 200, "y": 0, "width": 100, "height": 80, "text": "B"}
        ],
        "edges": [{"id": "e1", "fromNode": "n1", "toNode": "n2", "color": "99"}]
    })";
    QVERIFY(!CanvasDocument::validate(badEdgeColor).valid);

    // Trailing newline in hex color rejected
    const QByteArray newlineHex = R"({
        "nodes": [{"id": "n1", "type": "text", "x": 0, "y": 0, "width": 100, "height": 80, "color": "#11AAFF\n", "text": "Hi"}],
        "edges": []
    })";
    QVERIFY(!CanvasDocument::validate(newlineHex).valid);

    // Valid small node (< 40) passes validation and is NOT clamped on load
    const QByteArray small = R"({
        "nodes": [{"id": "s1", "type": "text", "x": 0, "y": 0, "width": 24, "height": 20, "color": "#11AAFF", "text": "Tiny"}],
        "edges": []
    })";
    QVERIFY(CanvasDocument::validate(small).valid);
    CanvasSnapshot snap;
    QVERIFY(CanvasDocument::fromJson(small, &snap));
    QCOMPARE(snap.nodes.size(), 1);
    QCOMPARE(snap.nodes.first().width, 24.0);
    QCOMPARE(snap.nodes.first().height, 20.0);
}

void CanvasTests::backendSavePausesWhenCliHoldsCanonicalLock() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString stateDir = dir.filePath("state");
    const QString path = dir.filePath("locked.canvas");
    qputenv("KARTA_STATE_DIR", stateDir.toUtf8());
    const auto cleanupEnv = qScopeGuard([] { qunsetenv("KARTA_STATE_DIR"); });

    Backend backend;
    const QString id = backend.addTextNode(0, 0, "Initial");
    QVERIFY(backend.saveToFile(path));
    const QByteArray savedBytes = [&] {
        QFile f(path);
        const bool ok = f.open(QIODevice::ReadOnly);
        Q_UNUSED(ok);
        return f.readAll();
    }();

    // Acquire the exact same canonical lock file that karta-cli uses
    QDir().mkpath(stateDir);
    const QString canonical = QFileInfo(path).canonicalFilePath();
    const QByteArray hash =
        QCryptographicHash::hash(canonical.toUtf8(), QCryptographicHash::Sha256).toHex().left(16);
    const QString lockPath = stateDir + "/" + QString::fromLatin1(hash) + ".lock";
    const int fd = ::open(QFile::encodeName(lockPath).constData(), O_CREAT | O_RDWR, 0600);
    QVERIFY(fd >= 0);
    QCOMPARE(::flock(fd, LOCK_EX | LOCK_NB), 0);

    backend.setNodeText(id, "GUI Edit");
    QVERIFY(backend.dirty());
    QSignalSpy conflictSpy(&backend, &Backend::saveConflictDetected);
    QVERIFY(!backend.saveToFile(path));
    QCOMPARE(conflictSpy.count(), 1);
    QVERIFY(backend.dirty());
    QVERIFY(!backend.lastError().isEmpty());

    // Disk must be unchanged while locked
    QFile check(path);
    QVERIFY(check.open(QIODevice::ReadOnly));
    QCOMPARE(check.readAll(), savedBytes);
    check.close();

    // Release lock -> save succeeds cleanly
    ::flock(fd, LOCK_UN);
    ::close(fd);
    QVERIFY(backend.saveToFile(path));
    QVERIFY(!backend.dirty());
}

void CanvasTests::qmlLiveMarkdownEditorSkipsFencedChecklists() {
    QQmlEngine engine;
    QQmlComponent component(&engine, QUrl("qrc:/markdowneditor/LiveMarkdownEditor.qml"));
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));
    std::unique_ptr<QObject> obj(component.create());
    QVERIFY(obj != nullptr);

    obj->setProperty("text", QStringLiteral(
        "- [ ] Real task\n"
        "```markdown\n"
        "- [ ] Fenced task\n"
        "- Fenced bullet\n"
        "```\n"
        "~~~\n"
        "- [x] Tilde fenced task\n"
        "~~~\n"
        "- Real bullet\n"));

    QQuickItem *root = qobject_cast<QQuickItem *>(obj.get());
    QVERIFY(root != nullptr);
    QQuickItem *overlay = nullptr;
    QList<QQuickItem *> stack{root};
    while (!stack.isEmpty()) {
        QQuickItem *cur = stack.takeLast();
        if (cur->property("listItems").isValid()) {
            overlay = cur;
            break;
        }
        for (QQuickItem *child : cur->childItems())
            stack.append(child);
    }
    QVERIFY2(overlay != nullptr, "Could not locate listOverlayLayer");
    const QVariantList items = overlay->property("listItems").toList();
    QCOMPARE(items.size(), 2);
    QCOMPARE(items.at(0).toMap().value("kind").toString(), QStringLiteral("task"));
    QCOMPARE(items.at(0).toMap().value("line").toInt(), 0);
    QCOMPARE(items.at(1).toMap().value("kind").toString(), QStringLiteral("bullet"));
    QCOMPARE(items.at(1).toMap().value("line").toInt(), 8);
}

void CanvasTests::backendTrustStorePersistenceAndGating() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString cfgDir = dir.filePath("config");
    qputenv("KARTA_CONFIG_DIR", cfgDir.toUtf8());
    const auto cleanup = qScopeGuard([] { qunsetenv("KARTA_CONFIG_DIR"); });

    // 1. Plain Markdown canvas -> no prompt
    const QString plainPath = dir.filePath("plain.canvas");
    write(plainPath, R"({
        "nodes": [{"id": "t1", "type": "text", "x": 0, "y": 0, "width": 200, "height": 100, "text": "# Hello"}],
        "edges": []
    })");
    Backend plainBackend;
    QVERIFY(plainBackend.loadFromFile(plainPath));
    QVERIFY(!plainBackend.canvasHasWebContent());
    QVERIFY(!plainBackend.trustPromptVisible());

    // 2. Canvas with live HTML / link card -> prompt shown, gated until approved
    const QString webPath = dir.filePath("web.canvas");
    write(webPath, R"({
        "nodes": [
            {"id": "h1", "type": "text", "x": 0, "y": 0, "width": 300, "height": 200, "text": "<iframe src=\"https://example.com\"></iframe>"},
            {"id": "l1", "type": "link", "x": 400, "y": 0, "width": 280, "height": 110, "url": "https://example.com"}
        ],
        "edges": []
    })");
    Backend backend;
    QVERIFY(backend.loadFromFile(webPath));
    QVERIFY(backend.canvasHasWebContent());
    QVERIFY(!backend.canvasTrusted());
    QVERIFY(backend.trustPromptVisible());
    QVERIFY(!backend.isNodeWebApproved("h1"));
    QVERIFY(!backend.isNodeWebApproved("l1"));

    // Keep Safe hides banner without trusting
    backend.keepActiveCanvasSafe();
    QVERIFY(!backend.trustPromptVisible());
    QVERIFY(!backend.canvasTrusted());
    QVERIFY(!backend.isNodeWebApproved("h1"));

    // Session approval unlocks only the clicked node
    backend.approveNodeWebForSession("h1");
    QVERIFY(backend.isNodeWebApproved("h1"));
    QVERIFY(!backend.isNodeWebApproved("l1"));

    // Trust Always persists with 0700 dir / 0600 file and survives reload
    backend.trustActiveCanvas();
    QVERIFY(backend.canvasTrusted());
    QVERIFY(!backend.trustPromptVisible());
    QVERIFY(backend.isNodeWebApproved("l1"));

    struct stat dirSt {};
    QCOMPARE(::stat(QFile::encodeName(cfgDir).constData(), &dirSt), 0);
    QCOMPARE(static_cast<int>(dirSt.st_mode & 0777), 0700);
    const QString storePath = cfgDir + "/trusted.json";
    struct stat fileSt {};
    QCOMPARE(::stat(QFile::encodeName(storePath).constData(), &fileSt), 0);
    QCOMPARE(static_cast<int>(fileSt.st_mode & 0777), 0600);

    Backend reloaded;
    QVERIFY(reloaded.loadFromFile(webPath));
    QVERIFY(reloaded.canvasTrusted());
    QVERIFY(!reloaded.trustPromptVisible());
    QVERIFY(reloaded.isNodeWebApproved("l1"));
}

void CanvasTests::backendDuplicateClonesInternalEdgesOnly() {
    Backend backend;
    const QString a = backend.addTextNode(0, 0, "A");
    const QString b = backend.addTextNode(320, 0, "B");
    const QString c = backend.addTextNode(640, 0, "C");
    const QString eInternal = backend.addEdge(a, "right", b, "left");
    const QString eExternal = backend.addEdge(b, "right", c, "left");
    QVERIFY(!eInternal.isEmpty() && !eExternal.isEmpty());

    backend.selectNode(a, false);
    backend.selectNode(b, true);
    backend.duplicateSelected();

    QCOMPARE(backend.nodeCount(), 5);
    QCOMPARE(backend.edgeCount(), 3);

    int clonedInternalCount = 0;
    for (const CanvasEdge &e : backend.edges()) {
        if (e.id != eInternal && e.id != eExternal) {
            QVERIFY(e.fromNode != a && e.fromNode != b && e.fromNode != c);
            QVERIFY(e.toNode != a && e.toNode != b && e.toNode != c);
            ++clonedInternalCount;
        }
    }
    QCOMPARE(clonedInternalCount, 1);

    // Also verify duplicateSelectedWithOffset (used by Ctrl+Drag) preserves internal edges only
    backend.selectNode(a, false);
    backend.selectNode(b, true);
    backend.duplicateSelectedWithOffset(120, 120);
    QCOMPARE(backend.nodeCount(), 7);
    QCOMPARE(backend.edgeCount(), 4);
}

void CanvasTests::backendFlushEditorsSignal() {
    Backend backend;
    QSignalSpy spy(&backend, &Backend::flushEditorsRequested);
    backend.flushEditors();
    QCOMPARE(spy.count(), 1);
}

void CanvasTests::qmlWatcherPreservesActiveInlineDraftOnExternalEdit() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath("draft-race.canvas");
    const QString stateDir = dir.filePath("state");
    qputenv("KARTA_STATE_DIR", stateDir.toUtf8());
    const auto cleanup = qScopeGuard([] { qunsetenv("KARTA_STATE_DIR"); });

    Backend backend;
    const QString id = backend.addTextNode(100, 100, "x");
    QVERIFY(backend.saveToFile(path));

    Theme theme;
    Translator translator;
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("webEngineAvailable", false);
    engine.load(QUrl("qrc:/Main.qml"));
    QVERIFY(!engine.rootObjects().isEmpty());
    QQuickWindow *win = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(win != nullptr);

    // Enter inline edit mode on the card
    win->setProperty("editingNodeId", id);
    QTRY_VERIFY(backend.editingActive());

    // Locate the active inline editor and type draft "y" without flushing to backend (dirty stays false)
    QQuickItem *inlineEditor = nullptr;
    QList<QQuickItem *> stack{win->contentItem()};
    while (!stack.isEmpty()) {
        QQuickItem *cur = stack.takeLast();
        if (cur->objectName() == QStringLiteral("inlineMarkdownEditor") && cur->isVisible()) {
            inlineEditor = cur;
            break;
        }
        for (QQuickItem *child : cur->childItems())
            stack.append(child);
    }
    QVERIFY(inlineEditor != nullptr);
    QVERIFY(QMetaObject::invokeMethod(inlineEditor, "setContent", Q_ARG(QVariant, QStringLiteral("y"))));
    QVERIFY(!backend.dirty());

    // Atomically replace same node text on disk with "external"
    CanvasSnapshot extSnap;
    CanvasNode extNode = *backend.findNode(id);
    extNode.text = QStringLiteral("external");
    extSnap.nodes.append(extNode);
    const QByteArray extBytes = CanvasDocument::toJson(extSnap);
    write(path, extBytes);

    // Wait past the 120ms file watcher debounce — active editor must NOT be reset or closed!
    QTest::qWait(350);
    QCOMPARE(win->property("editingNodeId").toString(), id);
    QCOMPARE(backend.findNode(id)->text, QStringLiteral("x"));

    // Committing/flushing draft "y" and attempting save must detect conflict and preserve "external" on disk
    QSignalSpy conflictSpy(&backend, &Backend::saveConflictDetected);
    backend.flushEditors();
    QCOMPARE(backend.findNode(id)->text, QStringLiteral("y"));
    QVERIFY(backend.dirty());
    QVERIFY(!backend.saveToFile(path));
    QCOMPARE(conflictSpy.count(), 1);

    QFile check(path);
    QVERIFY(check.open(QIODevice::ReadOnly));
    QCOMPARE(check.readAll(), extBytes);
}

void CanvasTests::qmlNewAndCloseFlushActiveInlineDraftBeforeDirtyCheck() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath("close-draft.canvas");

    Backend backend;
    const QString id = backend.addTextNode(100, 100, "x");
    QVERIFY(backend.saveToFile(path));

    Theme theme;
    Translator translator;
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("webEngineAvailable", false);
    engine.load(QUrl("qrc:/Main.qml"));
    QVERIFY(!engine.rootObjects().isEmpty());
    QQuickWindow *win = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(win != nullptr);

    win->setProperty("editingNodeId", id);
    QTRY_VERIFY(backend.editingActive());

    QQuickItem *inlineEditor = nullptr;
    QList<QQuickItem *> stack{win->contentItem()};
    while (!stack.isEmpty()) {
        QQuickItem *cur = stack.takeLast();
        if (cur->objectName() == QStringLiteral("inlineMarkdownEditor") && cur->isVisible()) {
            inlineEditor = cur;
            break;
        }
        for (QQuickItem *child : cur->childItems())
            stack.append(child);
    }
    QVERIFY(inlineEditor != nullptr);
    QVERIFY(QMetaObject::invokeMethod(inlineEditor, "setContent", Q_ARG(QVariant, QStringLiteral("y"))));
    QVERIFY(!backend.dirty());

    // 1. window.close() must flush the inline draft, mark dirty, block close, AND pause autosave past 400ms
    QCloseEvent closeEv;
    QCoreApplication::sendEvent(win, &closeEv);
    QCOMPARE(win->property("pendingAction").toString(), QStringLiteral("quit"));
    QVERIFY(!closeEv.isAccepted());
    QCOMPARE(backend.findNode(id)->text, QStringLiteral("y"));
    QVERIFY(backend.dirty());
    QVERIFY(backend.autoSavePaused());

    // Wait well past the 400ms autosave timer while dialog is open -> disk must still hold "x"!
    QTest::qWait(600);
    QVERIFY(backend.dirty());
    QFile midCheck(path);
    QVERIFY(midCheck.open(QIODevice::ReadOnly));
    CanvasSnapshot midSnap;
    QVERIFY(CanvasDocument::fromJson(midCheck.readAll(), &midSnap));
    QCOMPARE(midSnap.nodes.first().text, QStringLiteral("x"));
    midCheck.close();

    // Cancel resumes autosave cleanly and saves "y"
    backend.setAutoSavePaused(false);
    QTRY_VERIFY_WITH_TIMEOUT(!backend.dirty(), 1500);
    QFile cancelCheck(path);
    QVERIFY(cancelCheck.open(QIODevice::ReadOnly));
    CanvasSnapshot cancelSnap;
    QVERIFY(CanvasDocument::fromJson(cancelCheck.readAll(), &cancelSnap));
    QCOMPARE(cancelSnap.nodes.first().text, QStringLiteral("y"));
    cancelCheck.close();

    // 2. Enter draft "z", trigger requestNew(), wait past 400ms -> disk must still hold "y"
    win->setProperty("editingNodeId", id);
    QTRY_VERIFY(backend.editingActive());
    QVERIFY(QMetaObject::invokeMethod(inlineEditor, "setContent", Q_ARG(QVariant, QStringLiteral("z"))));
    QVERIFY(!backend.dirty());
    QVERIFY(QMetaObject::invokeMethod(win, "requestNew"));
    QVERIFY(backend.dirty());
    QVERIFY(backend.autoSavePaused());
    QTest::qWait(600);
    QVERIFY(backend.dirty());
    QFile afterNewWait(path);
    QVERIFY(afterNewWait.open(QIODevice::ReadOnly));
    CanvasSnapshot afterNewSnap;
    QVERIFY(CanvasDocument::fromJson(afterNewWait.readAll(), &afterNewSnap));
    QCOMPARE(afterNewSnap.nodes.first().text, QStringLiteral("y"));
    QCOMPARE(backend.nodeCount(), 1);
    QCOMPARE(backend.findNode(id)->text, QStringLiteral("z"));
}

void CanvasTests::qmlTilingResizeRefitsUntilUserNavigates() {
    Backend backend;
    backend.addTextNode(0, 0, "Left");
    backend.addTextNode(1100, 500, "Right");

    Theme theme;
    Translator translator;
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("webEngineAvailable", false);
    engine.load(QUrl("qrc:/Main.qml"));
    QVERIFY(!engine.rootObjects().isEmpty());
    QQuickWindow *win = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(win != nullptr);

    QTest::qWait(80);
    const double initialZoom = win->property("zoom").toDouble();
    win->resize(1280, 1024);
    QTest::qWait(80);
    const double tiledZoom = win->property("zoom").toDouble();
    QVERIFY2(tiledZoom > initialZoom, "Resize before user navigation must refit to the larger tiled window");

    // Once user navigates, resizing must NOT reset their camera
    QVERIFY(QMetaObject::invokeMethod(win, "zoomAt", Q_ARG(QVariant, 1.25), Q_ARG(QVariant, 640.0), Q_ARG(QVariant, 512.0)));
    const double userZoom = win->property("zoom").toDouble();
    QVERIFY(win->property("hasUserNavigated").toBool());
    win->resize(900, 700);
    QTest::qWait(80);
    QVERIFY(qAbs(win->property("zoom").toDouble() - userZoom) < 0.001);
}

void CanvasTests::backendForgetTrustAndFocusPlaceholder() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString cfgDir = dir.filePath("config");
    qputenv("KARTA_CONFIG_DIR", cfgDir.toUtf8());
    const auto cleanup = qScopeGuard([] { qunsetenv("KARTA_CONFIG_DIR"); });

    const QString webPath = dir.filePath("web-focus.canvas");
    write(webPath, R"({
        "nodes": [
            {"id": "l1", "type": "link", "x": 0, "y": 0, "width": 280, "height": 110, "url": "https://example.com"}
        ],
        "edges": []
    })");

    Backend backend;
    QVERIFY(backend.loadFromFile(webPath));
    backend.trustActiveCanvas();
    QVERIFY(backend.canvasTrusted());

    // Revoke approval before mounting QML to avoid a remote load in this offline test.
    QSignalSpy trustChanges(&backend, &Backend::trustChanged);
    backend.forgetCanvasTrust();
    QVERIFY(!backend.canvasTrusted());
    QVERIFY(backend.trustPromptVisible());
    QVERIFY(!backend.isNodeWebApproved("l1"));
    QCOMPARE(trustChanges.count(), 1);

    Theme theme;
    Translator translator;
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("webEngineAvailable", true);
    engine.load(QUrl("qrc:/Main.qml"));
    QVERIFY(!engine.rootObjects().isEmpty());
    QQuickWindow *win = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(win != nullptr);

    // Focus mode on unapproved link card shows safe placeholder with Interact button
    win->setProperty("focusedNodeId", QStringLiteral("l1"));
    QTest::qWait(40);
    QQuickItem *placeholder = nullptr;
    QList<QQuickItem *> stack{win->contentItem()};
    while (!stack.isEmpty()) {
        QQuickItem *cur = stack.takeLast();
        if (cur->objectName() == QStringLiteral("focusSafePlaceholder")) {
            placeholder = cur;
            break;
        }
        for (QQuickItem *child : cur->childItems())
            stack.append(child);
    }
    QVERIFY(placeholder != nullptr);
    QVERIFY(placeholder->isVisible());

    // Reloading confirms trust was actually removed from disk
    Backend reloaded;
    QVERIFY(reloaded.loadFromFile(webPath));
    QVERIFY(!reloaded.canvasTrusted());
}

void CanvasTests::qmlConflictBannerAndNarrowToolbar() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString cfgDir = dir.filePath("config");
    qputenv("KARTA_CONFIG_DIR", cfgDir.toUtf8());
    const auto cleanup = qScopeGuard([] { qunsetenv("KARTA_CONFIG_DIR"); });
    const QString longPath = dir.filePath("a-very-long-canvas-filename-for-narrow-toolbar-overflow-testing.canvas");
    write(longPath, R"({
        "nodes": [{"id": "l1", "type": "link", "x": 0, "y": 0, "width": 280, "height": 110, "url": "https://example.com"}],
        "edges": []
    })");

    Backend backend;
    QVERIFY(backend.loadFromFile(longPath));
    backend.trustActiveCanvas();
    backend.addTextNode(400, 0, "Dirty edit"); // dirty == true + trusted == true
    QVERIFY(backend.dirty());
    QVERIFY(backend.canvasTrusted());

    Theme theme;
    Translator translator;
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("webEngineAvailable", false);
    engine.load(QUrl("qrc:/Main.qml"));
    QVERIFY(!engine.rootObjects().isEmpty());
    QQuickWindow *win = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(win != nullptr);

    QQuickItem *saveAsBtn = nullptr;
    QQuickItem *topBarRow = nullptr;
    QList<QQuickItem *> stack{win->contentItem()};
    while (!stack.isEmpty()) {
        QQuickItem *cur = stack.takeLast();
        if (cur->objectName() == QStringLiteral("errorSaveAsButton"))
            saveAsBtn = cur;
        if (cur->objectName() == QStringLiteral("topBarRow"))
            topBarRow = cur;
        for (QQuickItem *child : cur->childItems())
            stack.append(child);
    }
    QVERIFY(saveAsBtn != nullptr);
    QVERIFY(topBarRow != nullptr);

    for (const int w : {640, 760}) {
        win->resize(w, 480);
        QTest::qWait(60);
        for (QQuickItem *child : topBarRow->childItems()) {
            if (!child->isVisible() || child->width() <= 0)
                continue;
            const double rightEdge = child->mapToScene(QPointF(child->width(), 0)).x();
            QVERIFY2(rightEdge <= w + 0.5,
                     qPrintable(QString("Top bar child clipped at width %1: right=%2").arg(w).arg(rightEdge)));
        }
    }
}

void CanvasTests::qmlLiveMarkdownEditorRightClickPreservesSelection() {
    QQmlEngine engine;
    QQmlComponent component(&engine, QUrl("qrc:/markdowneditor/LiveMarkdownEditor.qml"));
    QVERIFY2(component.isReady(), qPrintable(component.errorString()));
    std::unique_ptr<QObject> obj(component.create());
    QVERIFY(obj != nullptr);

    QQuickWindow win;
    win.resize(400, 300);
    QQuickItem *root = qobject_cast<QQuickItem *>(obj.get());
    QVERIFY(root != nullptr);
    root->setParentItem(win.contentItem());
    root->setWidth(400);
    root->setHeight(300);
    obj->setProperty("text", QStringLiteral("Hello world from Karta"));
    win.show();
    QTest::qWait(40);

    QQuickItem *textEdit = nullptr;
    QQuickItem *ctxArea = nullptr;
    QObject *ctxMenu = nullptr;
    QList<QQuickItem *> stack{root};
    while (!stack.isEmpty()) {
        QQuickItem *cur = stack.takeLast();
        if (cur->objectName() == QStringLiteral("liveMarkdownTextEdit"))
            textEdit = cur;
        if (cur->objectName() == QStringLiteral("editorContextMenuArea"))
            ctxArea = cur;
        for (QQuickItem *child : cur->childItems())
            stack.append(child);
    }
    QVERIFY(textEdit != nullptr);
    QVERIFY(ctxArea != nullptr);
    ctxMenu = textEdit->findChild<QObject *>(QStringLiteral("editorContextMenu"));
    QVERIFY(ctxMenu != nullptr);

    // Select "world"
    QVERIFY(QMetaObject::invokeMethod(textEdit, "select", Q_ARG(int, 6), Q_ARG(int, 11)));
    QCOMPARE(textEdit->property("selectedText").toString(), QStringLiteral("world"));

    // Right-click inside the editor -> selection MUST stay intact and menu must open
    const QPointF pt = ctxArea->mapToScene(QPointF(20, 12));
    QMouseEvent press(QEvent::MouseButtonPress, pt, pt, Qt::RightButton, Qt::RightButton, Qt::NoModifier);
    QCoreApplication::sendEvent(&win, &press);
    QTest::qWait(20);

    QCOMPARE(textEdit->property("selectedText").toString(), QStringLiteral("world"));
    QVERIFY(ctxMenu->property("visible").toBool());

    // Seed clipboard with sentinel, click Copy menu item, verify clipboard receives "world"
    QGuiApplication::clipboard()->setText(QStringLiteral("sentinel"));
    auto findMenuItem = [&](const char *name) -> QObject * {
        return ctxMenu->findChild<QObject *>(QString::fromLatin1(name));
    };
    QObject *copyItem = findMenuItem("editorMenuCopy");
    QObject *cutItem = findMenuItem("editorMenuCut");
    QObject *pasteItem = findMenuItem("editorMenuPaste");
    QObject *selectAllItem = findMenuItem("editorMenuSelectAll");
    QVERIFY(copyItem && cutItem && pasteItem && selectAllItem);
    QVERIFY(copyItem->property("enabled").toBool());
    QVERIFY(QMetaObject::invokeMethod(copyItem, "triggered"));
    QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("world"));

    // Cut removes "world" and keeps it on clipboard
    QVERIFY(QMetaObject::invokeMethod(cutItem, "triggered"));
    QCOMPARE(textEdit->property("text").toString(), QStringLiteral("Hello  from Karta"));
    QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("world"));

    // Select All + Paste replaces entire text with clipboard contents
    QVERIFY(QMetaObject::invokeMethod(selectAllItem, "triggered"));
    QCOMPARE(textEdit->property("selectedText").toString(), QStringLiteral("Hello  from Karta"));
    QVERIFY(QMetaObject::invokeMethod(textEdit, "paste"));
    QCOMPARE(textEdit->property("text").toString(), QStringLiteral("world"));
}

void CanvasTests::backendObsidianVaultPathResolution() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString vault = dir.filePath("MyVault");
    const QString canvasDir = vault + "/Boards";
    const QString attachDir = vault + "/Assets/Media";
    const QString outsideDir = dir.filePath("Outside");
    QDir().mkpath(vault + "/.obsidian");
    QDir().mkpath(canvasDir);
    QDir().mkpath(attachDir);
    QDir().mkpath(outsideDir);

    write(vault + "/.obsidian/app.json", R"({"attachmentFolderPath": "Assets/Media"})");
    write(canvasDir + "/local.md", "local");
    write(vault + "/root-note.md", "root");
    write(attachDir + "/clip.png", "png");
    write(outsideDir + "/ext.md", "ext");

    const QString canvasPath = canvasDir + "/board.canvas";
    write(canvasPath, R"({"nodes": [], "edges": []})");

    Backend backend;
    QVERIFY(backend.loadFromFile(canvasPath));

    // Resolve order: canvas-relative -> vault-relative -> attachmentFolderPath
    QCOMPARE(QFileInfo(backend.resolveLocalFilePath("local.md")).canonicalFilePath(),
             QFileInfo(canvasDir + "/local.md").canonicalFilePath());
    QCOMPARE(QFileInfo(backend.resolveLocalFilePath("root-note.md")).canonicalFilePath(),
             QFileInfo(vault + "/root-note.md").canonicalFilePath());
    QCOMPARE(QFileInfo(backend.resolveLocalFilePath("clip.png")).canonicalFilePath(),
             QFileInfo(attachDir + "/clip.png").canonicalFilePath());

    // Relative storage prefers canvas-relative, then vault-relative, else absolute
    const QString idLocal = backend.addFileNode(0, 0, canvasDir + "/local.md");
    const QString idVault = backend.addFileNode(200, 0, vault + "/root-note.md");
    const QString idExt = backend.addFileNode(400, 0, outsideDir + "/ext.md");
    QCOMPARE(backend.findNode(idLocal)->file, QStringLiteral("local.md"));
    QCOMPARE(backend.findNode(idVault)->file, QStringLiteral("root-note.md"));
    QVERIFY(QFileInfo(backend.findNode(idExt)->file).isAbsolute());

    // isExternalFile
    QVERIFY(!backend.isExternalFile("local.md"));
    QVERIFY(!backend.isExternalFile("root-note.md"));
    QVERIFY(!backend.isExternalFile("clip.png"));
    QVERIFY(backend.isExternalFile(outsideDir + "/ext.md"));
}

void CanvasTests::backendUnifiedPasteAndMediaSizing() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString canvasPath = dir.filePath("paste.canvas");
    write(canvasPath, R"({"nodes": [], "edges": []})");

    // Create a 400x200 test PNG -> should size proportionally to 360x180
    const QString imgPath = dir.filePath("wide.png");
    QImage wide(400, 200, QImage::Format_ARGB32);
    wide.fill(Qt::red);
    QVERIFY(wide.save(imgPath, "PNG"));

    Backend backend;
    QVERIFY(backend.loadFromFile(canvasPath));

    // New media extension classification
    QCOMPARE(backend.fileKind("pic.avif"), QStringLiteral("image"));
    QCOMPARE(backend.fileKind("clip.m4v"), QStringLiteral("video"));
    QCOMPARE(backend.fileKind("voice.opus"), QStringLiteral("audio"));
    QCOMPARE(backend.fileKind("song.aac"), QStringLiteral("audio"));

    // 1. Existing local file path text (with quotes) -> creates file card sized proportionally
    QClipboard *cb = QGuiApplication::clipboard();
    QVERIFY(cb != nullptr);
    cb->setText(QStringLiteral("\"%1\"").arg(imgPath));
    QCOMPARE(backend.pasteFromClipboard(100, 100), 1);
    const CanvasNode *n1 = backend.findNode(backend.singleSelectedNodeId());
    QVERIFY(n1 != nullptr);
    QCOMPARE(n1->type, QStringLiteral("file"));
    QCOMPARE(n1->file, QStringLiteral("wide.png"));
    QCOMPARE(n1->width, 360.0);
    QCOMPARE(n1->height, 180.0);

    // 2. Non-existent path -> stays plain text card
    cb->setText(dir.filePath("does-not-exist.png"));
    QCOMPARE(backend.pasteFromClipboard(300, 100), 1);
    const CanvasNode *n2 = backend.findNode(backend.singleSelectedNodeId());
    QVERIFY(n2 != nullptr);
    QCOMPARE(n2->type, QStringLiteral("text"));

    // 3. Raw QImage on clipboard -> saves paste-*.png next to canvas
    QImage rawImg(120, 120, QImage::Format_ARGB32);
    rawImg.fill(Qt::blue);
    cb->setImage(rawImg);
    QCOMPARE(backend.pasteFromClipboard(500, 100), 1);
    const CanvasNode *n3 = backend.findNode(backend.singleSelectedNodeId());
    QVERIFY(n3 != nullptr);
    QCOMPARE(n3->type, QStringLiteral("file"));
    QVERIFY(n3->file.startsWith(QStringLiteral("paste-")));
    QVERIFY(n3->file.endsWith(QStringLiteral(".png")));
    QVERIFY(QFileInfo::exists(dir.filePath(n3->file)));

    // 4. Video and audio smart sizes
    const QString vidId = backend.addFileNode(0, 300, dir.filePath("movie.m4v"));
    const QString audId = backend.addFileNode(400, 300, dir.filePath("track.opus"));
    QCOMPARE(backend.findNode(vidId)->width, 360.0);
    QCOMPARE(backend.findNode(vidId)->height, 240.0);
    QCOMPARE(backend.findNode(audId)->width, 300.0);
    QCOMPARE(backend.findNode(audId)->height, 100.0);
}

void CanvasTests::qmlEdgeToEdgeMediaCardAndFocusVideo() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString imgPath = dir.filePath("sample.png");
    QImage img(200, 150, QImage::Format_ARGB32);
    img.fill(Qt::green);
    QVERIFY(img.save(imgPath, "PNG"));
    const QString canvasPath = dir.filePath("media.canvas");
    write(canvasPath, R"({"nodes": [], "edges": []})");

    Backend backend;
    QVERIFY(backend.loadFromFile(canvasPath));
    // One 16x16 black VP8 frame in WebM. Exercise the real decoder without an external codec tool.
    const QString videoPath = dir.filePath("demo.webm");
    write(videoPath, QByteArray::fromBase64(
        "GkXfo59ChoEBQveBAULygQRC84EIQoKEd2VibUKHgQJChYECGFOAZwEAAAAAAAG6EU2bdLpNu4tTq4QVSalmU6yBoU27"
        "i1OrhBZUrmtTrIHGTbuMU6uEElTDZ1OsggEiTbuMU6uEHFO7a1OsggGk7AEAAAAAAABZAAAAAAAAAAAAAAAAAAAAAAAA"
        "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA"
        "AAAVSalmoCrXsYMPQkBNgIRMYXZmV0GETGF2ZkSJiECPQAAAAAAAFlSua9euAQAAAAAAAE7XgQFzxYgAAAAAAAAAAZyB"
        "ACK1nIN1bmSIgQCGhVZfVlA4g4EBI+ODhDuaygDgkLCBELqBEJqBAlWwhFW5gQFV7oEA7AEAAAAAAAACAAASVMNn0HNz"
        "zWPAi2PFiAAAAAAAAAABZ8iYRaOHRU5DT0RFUkSHi0xhdmMgbGlidnB4Z8ihRaOIRFVSQVRJT05Eh5MwMDowMDowMS4w"
        "MDAwMDAwMDAAH0O2dajngQCjo4EAAIAQAgCdASoQABAAAEcIhYWImYSIAgIADA1gAP7/q1CAHFO7a5G7j7OBALeK94EB"
        "8YIBd/CBAw=="));
    backend.addFileNode(0, 0, imgPath);
    const QString vidId = backend.addFileNode(420, 0, videoPath);

    Theme theme;
    Translator translator;
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("webEngineAvailable", false);
    engine.load(QUrl("qrc:/Main.qml"));
    QVERIFY(!engine.rootObjects().isEmpty());
    QQuickWindow *win = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(win != nullptr);
    QTest::qWait(50);

    int floatingTitlesVisible = 0;
    QQuickItem *focusMediaLoader = nullptr;
    QQuickItem *onCanvasMediaView = nullptr;
    QList<QQuickItem *> stack{win->contentItem()};
    while (!stack.isEmpty()) {
        QQuickItem *cur = stack.takeLast();
        if (cur->objectName() == QStringLiteral("mediaFloatingTitle") && cur->isVisible()) {
            ++floatingTitlesVisible;
            QVERIFY(cur->y() < 0);
        }
        if (cur->objectName() == QStringLiteral("focusMediaLoader"))
            focusMediaLoader = cur;
        if (cur->objectName() == QStringLiteral("mediaCardView") && cur->isVisible())
            onCanvasMediaView = cur;
        for (QQuickItem *child : cur->childItems())
            stack.append(child);
    }
    QVERIFY(floatingTitlesVisible >= 2);
    QVERIFY(focusMediaLoader != nullptr);
    QVERIFY(onCanvasMediaView != nullptr);

    // Video card MUST start unactivated (lazy: zero MediaPlayer loaded on canvas open)
    QQuickItem *innerLoader = findItemByObjectName(onCanvasMediaView, "mediaPlayerLoader");
    QQuickItem *playBadge = findItemByObjectName(onCanvasMediaView, "mediaCenterPlayBadge");
    QQuickItem *stopBtn = findItemByObjectName(onCanvasMediaView, "mediaStopUnloadBtn");
    QVERIFY(innerLoader != nullptr);
    QVERIFY(playBadge != nullptr);
    QVERIFY(stopBtn != nullptr);
    QVERIFY(!onCanvasMediaView->property("activated").toBool());
    QVERIFY(!innerLoader->property("active").toBool());
    QVERIFY(playBadge->isVisible());

    // Clicking ▶ activates playback lazily; clicking ■ stops & unloads cleanly
    const QPointF playPt = playBadge->mapToScene(QPointF(playBadge->width() * 0.5, playBadge->height() * 0.5));
    QTest::mouseClick(win, Qt::LeftButton, Qt::NoModifier, playPt.toPoint());
    QTRY_VERIFY(onCanvasMediaView->property("activated").toBool());
    QTRY_VERIFY(innerLoader->property("active").toBool());

    const QPointF stopPt = stopBtn->mapToScene(QPointF(stopBtn->width() * 0.5, stopBtn->height() * 0.5));
    QTest::mouseClick(win, Qt::LeftButton, Qt::NoModifier, stopPt.toPoint());
    QTRY_VERIFY(!onCanvasMediaView->property("activated").toBool());
    QTRY_VERIFY(!innerLoader->property("active").toBool());

    // Re-activate on canvas, then open Focus -> on-canvas unloads cleanly while Focus mounts lazy player
    QVERIFY(QMetaObject::invokeMethod(onCanvasMediaView, "activateAndPlay"));
    QTRY_VERIFY(onCanvasMediaView->property("activated").toBool());
    win->setProperty("focusedNodeId", vidId);
    QTRY_VERIFY(focusMediaLoader->property("active").toBool());
    QTRY_VERIFY(!onCanvasMediaView->property("activated").toBool());
    QObject *focusItem = focusMediaLoader->property("item").value<QObject *>();
    QVERIFY(focusItem != nullptr);
    QVERIFY(!focusItem->property("activated").toBool());

    // Closing Focus unloads focusMediaLoader completely
    win->setProperty("focusedNodeId", QString());
    QTRY_VERIFY(!focusMediaLoader->property("active").toBool());
}

void CanvasTests::backendCollectExternalAssetsAndDedup() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    // 1. Untitled canvas refuses cleanly with friendly toast
    {
        Backend untitled;
        QSignalSpy toastSpy(&untitled, &Backend::toastRequested);
        QVERIFY(!untitled.collectNodeAsset("missing"));
        QCOMPARE(untitled.collectExternalAssets(), 0);
        QCOMPARE(toastSpy.count(), 2);
    }

    // 2. Outside vault: copies right next to .canvas, deduplicates identical SHA-256, avoids clobbering different content
    const QString boardDir = dir.filePath("Standalone");
    const QString extDir = dir.filePath("External");
    QDir().mkpath(boardDir);
    QDir().mkpath(extDir);

    write(extDir + "/photo.png", "SAME_BYTES");
    write(boardDir + "/photo.png", "SAME_BYTES"); // identical -> reuse without -2
    write(extDir + "/doc.md", "EXTERNAL_NEW");
    write(boardDir + "/doc.md", "EXISTING_DIFFERENT"); // different -> must copy as doc-2.md!
    write(extDir + "/shared.png", "SHARED_BYTES");

    const QString canvasPath = boardDir + "/board.canvas";
    write(canvasPath, R"({"nodes": [], "edges": []})");

    Backend backend;
    QVERIFY(backend.loadFromFile(canvasPath));
    const QString idPhoto = backend.addFileNode(0, 0, extDir + "/photo.png");
    const QString idDoc = backend.addFileNode(300, 0, extDir + "/doc.md");
    const QString idShared1 = backend.addFileNode(600, 0, extDir + "/shared.png");
    const QString idShared2 = backend.addFileNode(900, 0, extDir + "/shared.png");
    QCOMPARE(backend.externalAssetCount(), 4);

    // Single-node collect on photo.png reuses existing identical local file
    QVERIFY(backend.collectNodeAsset(idPhoto));
    QCOMPARE(backend.findNode(idPhoto)->file, QStringLiteral("photo.png"));
    QVERIFY(!QFileInfo::exists(boardDir + "/photo-2.png"));
    QCOMPARE(backend.externalAssetCount(), 3);

    // Batch collect handles doc.md -> doc-2.md (no clobber) and shared.png -> single copy shared across 2 cards
    QCOMPARE(backend.collectExternalAssets(), 3);
    QCOMPARE(backend.externalAssetCount(), 0);
    QCOMPARE(backend.findNode(idDoc)->file, QStringLiteral("doc-2.md"));
    QCOMPARE(backend.findNode(idShared1)->file, QStringLiteral("shared.png"));
    QCOMPARE(backend.findNode(idShared2)->file, QStringLiteral("shared.png"));
    QVERIFY(!QFileInfo::exists(boardDir + "/shared-2.png"));
    // Existing unrelated doc.md must be untouched
    QFile origDoc(boardDir + "/doc.md");
    QVERIFY(origDoc.open(QIODevice::ReadOnly));
    QCOMPARE(origDoc.readAll(), QByteArray("EXISTING_DIFFERENT"));

    // Single undo restores all 3 batch-collected cards back to external paths
    backend.undo();
    QCOMPARE(backend.externalAssetCount(), 3);

    // 3. Inside .obsidian vault: copies into attachmentFolderPath and stores vault-relative path
    const QString vault = dir.filePath("Vault");
    const QString vCanvasDir = vault + "/Boards";
    const QString vAttach = vault + "/Assets";
    QDir().mkpath(vault + "/.obsidian");
    QDir().mkpath(vCanvasDir);
    QDir().mkpath(vAttach);
    write(vault + "/.obsidian/app.json", R"({"attachmentFolderPath": "Assets"})");
    write(extDir + "/clip.png", "VAULT_CLIP");
    const QString vCanvasPath = vCanvasDir + "/v.canvas";
    write(vCanvasPath, R"({"nodes": [], "edges": []})");

    Backend vBackend;
    QVERIFY(vBackend.loadFromFile(vCanvasPath));
    const QString idClip = vBackend.addFileNode(0, 0, extDir + "/clip.png");
    QCOMPARE(vBackend.externalAssetCount(), 1);
    QVERIFY(vBackend.collectNodeAsset(idClip));
    QCOMPARE(vBackend.externalAssetCount(), 0);
    QCOMPARE(vBackend.findNode(idClip)->file, QStringLiteral("Assets/clip.png"));
    QVERIFY(QFileInfo::exists(vAttach + "/clip.png"));
}

void CanvasTests::qmlExternalAssetPillsAndNarrowToolbar() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString cfgDir = dir.filePath("config");
    qputenv("KARTA_CONFIG_DIR", cfgDir.toUtf8());
    const auto cleanup = qScopeGuard([] { qunsetenv("KARTA_CONFIG_DIR"); });

    const QString boardDir = dir.filePath("Board");
    const QString extDir = dir.filePath("Ext");
    QDir().mkpath(boardDir);
    QDir().mkpath(extDir);

    const QString extImg = extDir + "/pic.png";
    QImage img(160, 120, QImage::Format_ARGB32);
    img.fill(Qt::cyan);
    QVERIFY(img.save(extImg, "PNG"));
    write(extDir + "/note.md", "# External Note");

    const QString longCanvas = boardDir + "/a-very-long-canvas-filename-with-external-assets-and-trust.canvas";
    write(longCanvas, R"({
        "nodes": [{"id": "l1", "type": "link", "x": 0, "y": 0, "width": 280, "height": 110, "url": "https://example.com"}],
        "edges": []
    })");

    Backend backend;
    QVERIFY(backend.loadFromFile(longCanvas));
    backend.trustActiveCanvas();
    backend.addFileNode(360, 0, extImg);
    backend.addFileNode(700, 0, extDir + "/note.md");
    QCOMPARE(backend.externalAssetCount(), 2);
    QVERIFY(backend.dirty());
    QVERIFY(backend.canvasTrusted());

    Theme theme;
    Translator translator;
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("webEngineAvailable", false);
    engine.load(QUrl("qrc:/Main.qml"));
    QVERIFY(!engine.rootObjects().isEmpty());
    QQuickWindow *win = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QVERIFY(win != nullptr);
    QTest::qWait(60);

    QQuickItem *collectPill = nullptr;
    QQuickItem *topBarRow = nullptr;
    int extPillsVisible = 0;
    QList<QQuickItem *> stack{win->contentItem()};
    while (!stack.isEmpty()) {
        QQuickItem *cur = stack.takeLast();
        if (cur->objectName() == QStringLiteral("collectAssetsPill"))
            collectPill = cur;
        if (cur->objectName() == QStringLiteral("topBarRow"))
            topBarRow = cur;
        if ((cur->objectName() == QStringLiteral("mediaExtPill")
             || cur->objectName() == QStringLiteral("fileExtPill"))
            && cur->isVisible()) {
            ++extPillsVisible;
        }
        for (QQuickItem *child : cur->childItems())
            stack.append(child);
    }
    QVERIFY(collectPill != nullptr && collectPill->isVisible());
    QVERIFY(topBarRow != nullptr);
    QCOMPARE(extPillsVisible, 2);

    // Narrow toolbar non-overlap at 640px and 760px with dirty + trusted + external pill
    for (const int w : {640, 760}) {
        win->resize(w, 480);
        QTest::qWait(60);
        for (QQuickItem *child : topBarRow->childItems()) {
            if (!child->isVisible() || child->width() <= 0)
                continue;
            const double rightEdge = child->mapToScene(QPointF(child->width(), 0)).x();
            QVERIFY2(rightEdge <= w + 0.5,
                     qPrintable(QString("Top bar child clipped at width %1: right=%2").arg(w).arg(rightEdge)));
        }
    }
}

void CanvasTests::write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(contents), contents.size());
}

QTEST_MAIN(CanvasTests)
