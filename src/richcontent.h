#pragma once

#include <QSet>
#include <QString>
#include <QVariantMap>

struct RichPalette {
    QString background = "#0e0e10";
    QString surface = "#18181d";
    QString foreground = "#e8e8ee";
    QString muted = "#8a8a98";
    QString accent = "#FFD60A";
    QString border = "#2e2e38";
    QString codeBackground = "rgba(255, 255, 255, 0.09)";
    QString codeForeground = "#e8e8ee";
    QString selectionBackground = "#e8e8ee";
    QString selectionForeground = "#0e0e10";
    bool light = false;

    static RichPalette fromVariantMap(const QVariantMap &map);
};

class RichContent {
public:
    static QString classifyFile(const QString &filePath);
    static bool needsWebEngine(const QString &text);
    static QString extractMarkdownSubpath(const QString &markdown, const QString &subpath);
    static QString resolveWikiOrFilePath(const QString &target, const QString &baseDir);

    static QString markdownToRichText(const QString &markdown, const QString &baseDir,
                                      const RichPalette &palette, int depth = 0,
                                      bool interactiveTasks = false);
    static QString toggleMarkdownTask(const QString &markdown, int taskIndex, bool *toggled = nullptr);
    static QString buildWebDocument(const QString &markdown, const QString &baseDir,
                                    const RichPalette &palette);
};
