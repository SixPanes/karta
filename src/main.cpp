// karta — lightweight Obsidian JSON Canvas (.canvas) editor & CLI for Omarchy.

#include <QGuiApplication>
#include <QIcon>
#include <QKeySequence>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTimer>
#include <QUrl>

#ifdef CANVAS_HAS_WEBENGINE
#include <QtWebEngineQuick>
#endif

#include <climits>
#include <cstdio>
#include <cstring>
#include <string>
#include <unistd.h>
#include <vector>

#include "backend.h"
#include "cli.h"
#include "edgecanvasitem.h"
#include "gridcanvasitem.h"
#include "markdowneditor/livemarkdownhighlighter.h"
#include "markdowneditor/markdownblockops.h"
#include "theme.h"
#include "translator.h"

namespace {

bool isKartaCliVerb(const char *arg) {
    static constexpr const char *kVerbs[] = {
        "read", "get", "add", "update", "link", "unlink",
        "group", "tidy", "move", "remove", "undo", "--skill",
    };
    for (const char *verb : kVerbs) {
        if (std::strcmp(arg, verb) == 0)
            return true;
    }
    return false;
}

int execKartaCli(int argc, char *argv[]) {
    std::vector<char *> execArgs;
    execArgs.reserve(static_cast<size_t>(argc) + 1);
    char progName[] = "karta-cli";
    execArgs.push_back(progName);
    for (int i = 1; i < argc; ++i)
        execArgs.push_back(argv[i]);
    execArgs.push_back(nullptr);

    // 1. Prefer installed karta-cli on PATH
    ::execvp("karta-cli", execArgs.data());

    // 2. Dev-tree fallback: <exe_dir>/../cli/karta-cli
    char exeBuf[PATH_MAX];
    const ssize_t len = ::readlink("/proc/self/exe", exeBuf, sizeof(exeBuf) - 1);
    std::string fallbackPath;
    if (len > 0) {
        exeBuf[len] = '\0';
        std::string exePath(exeBuf);
        const size_t slash = exePath.find_last_of('/');
        if (slash != std::string::npos) {
            fallbackPath = exePath.substr(0, slash) + "/../cli/karta-cli";
            ::execv(fallbackPath.c_str(), execArgs.data());
        }
    }

    std::fprintf(stderr, "karta: failed to execute karta-cli (not found on PATH%s%s)\n",
                 fallbackPath.empty() ? "" : " or at ",
                 fallbackPath.empty() ? "" : fallbackPath.c_str());
    return 127;
}

bool shortcutMatches(const QObject *shortcut, const QKeySequence &target) {
    if (QKeySequence(shortcut->property("sequence").toString()) == target)
        return true;
    const QVariantList seqs = shortcut->property("sequences").toList();
    for (const QVariant &v : seqs) {
        if (v.canConvert<QKeySequence>() && v.value<QKeySequence>() == target)
            return true;
        if (QKeySequence(v.toString()) == target)
            return true;
    }
    return false;
}

} // namespace

int main(int argc, char *argv[]) {
    // Dual-mode CLI pass-through before constructing Qt / WebEngine (zero GUI overhead).
    if (argc >= 2 && isKartaCliVerb(argv[1]))
        return execKartaCli(argc, argv);

    int cliExit = 0;
    QString fileToOpen;
    if (Cli::handle(argc, argv, &cliExit, &fileToOpen))
        return cliExit;

    // Use safe CPU FFmpeg decode by default to prevent Intel i915 VA-API 4K GPU hangs
    // and libvdpau_nvidia.so probe spam. Opt into HW decode via KARTA_HW_VIDEO=1 or
    // setting QT_FFMPEG_DECODING_HW_DEVICE_TYPES explicitly (e.g. "vaapi").
    if (qEnvironmentVariable("KARTA_HW_VIDEO") != QLatin1String("1")) {
        if (!qEnvironmentVariableIsSet("QT_FFMPEG_DECODING_HW_DEVICE_TYPES"))
            qputenv("QT_FFMPEG_DECODING_HW_DEVICE_TYPES", "");
        if (!qEnvironmentVariableIsSet("QT_FFMPEG_ENCODING_HW_DEVICE_TYPES"))
            qputenv("QT_FFMPEG_ENCODING_HW_DEVICE_TYPES", "");
    }

#ifdef CANVAS_HAS_WEBENGINE
    if (qEnvironmentVariable("QT_QPA_PLATFORM") == "offscreen" && qEnvironmentVariableIsEmpty("QTWEBENGINE_CHROMIUM_FLAGS"))
        qputenv("QTWEBENGINE_CHROMIUM_FLAGS", "--no-sandbox --disable-gpu");
    QtWebEngineQuick::initialize();
#endif

    QGuiApplication app(argc, argv);
    app.setApplicationName("Karta");
    app.setApplicationDisplayName("Karta");
    app.setApplicationVersion("0.1.0");

    // Matches the window to karta.desktop, so the compositor (Wayland app_id)
    // and the launcher pick up the installed icon.
    app.setDesktopFileName("karta");
    app.setWindowIcon(QIcon::fromTheme("karta"));

    QQuickStyle::setStyle("Material");

    Translator translator;
    app.installTranslator(&translator);

    Theme theme;
    Backend backend;
    if (!fileToOpen.isEmpty())
        backend.loadFromFile(fileToOpen);

    qmlRegisterType<GridCanvasItem>("Canvas", 1, 0, "GridCanvas");
    qmlRegisterType<EdgeCanvasItem>("Canvas", 1, 0, "EdgeCanvas");
    qmlRegisterType<LiveMarkdownHighlighter>("MarkdownEditor", 1, 0, "LiveMarkdownHighlighter");
    qmlRegisterType<MarkdownBlockOps>("MarkdownEditor", 1, 0, "MarkdownBlockOps");

    QQmlApplicationEngine engine;
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
#ifdef CANVAS_HAS_WEBENGINE
    engine.rootContext()->setContextProperty("webEngineAvailable", true);
#else
    engine.rootContext()->setContextProperty("webEngineAvailable", false);
#endif
    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;

    if (const QString shot = qEnvironmentVariable("OMARCHY_LOOK_SCREENSHOT"); !shot.isEmpty()) {
        const QStringList size = qEnvironmentVariable("OMARCHY_LOOK_SIZE").split('x');
        if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()); window && size.size() == 2)
            window->resize(size[0].toInt(), size[1].toInt());
        const QStringList keys = qEnvironmentVariable("OMARCHY_LOOK_KEYS").split(' ', Qt::SkipEmptyParts);
        for (int i = 0; i < keys.size(); ++i) {
            QTimer::singleShot(800 + i * 300, &app, [&engine, key = QKeySequence(keys[i])] {
                for (QObject *shortcut : engine.rootObjects().constFirst()->findChildren<QObject *>()) {
                    if (qstrcmp(shortcut->metaObject()->className(), "QQuickShortcut") == 0
                        && shortcut->property("enabled").toBool()
                        && shortcutMatches(shortcut, key)) {
                        QMetaObject::invokeMethod(shortcut, "activated");
                        break;
                    }
                }
            });
        }
        const int delay = qEnvironmentVariableIsSet("OMARCHY_LOOK_DELAY_MS")
                              ? qEnvironmentVariableIntValue("OMARCHY_LOOK_DELAY_MS")
                              : 1500;
        QTimer::singleShot(800 + keys.size() * 300 + delay, &app, [&engine, shot] {
            if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()))
                window->grabWindow().save(shot);
            QCoreApplication::quit();
        });
    }

    return app.exec();
}
