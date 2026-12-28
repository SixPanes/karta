#include "richcontent.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QUrl>
#include <algorithm>
#include <md4c-html.h>
#include <md4c.h>

namespace {

constexpr unsigned kMdParserFlags = MD_DIALECT_GITHUB | MD_FLAG_TASKLISTS | MD_FLAG_TABLES
                                    | MD_FLAG_STRIKETHROUGH | MD_FLAG_PERMISSIVEAUTOLINKS;

QString colorOrDefault(const QVariantMap &map, const QString &key, const QString &fallback) {
    const QString val = map.value(key).toString();
    return val.isEmpty() ? fallback : val;
}

QString normalizeHeading(QString text) {
    text = text.trimmed();
    while (text.endsWith('#'))
        text.chop(1);
    text = text.trimmed().toLower();
    text.replace(QRegularExpression(QStringLiteral(R"(\s+)")), QStringLiteral(" "));
    return text;
}

QString renderMd4cHtml(const QString &markdown) {
    const QByteArray utf8 = markdown.toUtf8();
    QByteArray out;
    out.reserve(utf8.size() * 2);

    auto callback = [](const MD_CHAR *chunk, MD_SIZE size, void *userdata) {
        static_cast<QByteArray *>(userdata)->append(chunk, static_cast<int>(size));
    };

    md_html(utf8.constData(), static_cast<MD_SIZE>(utf8.size()), callback, &out, kMdParserFlags, 0);
    return QString::fromUtf8(out);
}

QString taskCheckboxImg(bool checked, const RichPalette &palette) {
    const QString svg = checked
        ? QStringLiteral(
              "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"15\" height=\"15\" viewBox=\"0 0 16 16\">"
              "<rect x=\"1.25\" y=\"1.25\" width=\"13.5\" height=\"13.5\" rx=\"3\" fill=\"%1\" stroke=\"%1\" stroke-width=\"1.5\"/>"
              "<path d=\"M4.2 8.2 L6.9 10.9 L11.8 5.4\" fill=\"none\" stroke=\"%2\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\"/>"
              "</svg>")
              .arg(palette.accent, palette.background)
        : QStringLiteral(
              "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"15\" height=\"15\" viewBox=\"0 0 16 16\">"
              "<rect x=\"1.25\" y=\"1.25\" width=\"13.5\" height=\"13.5\" rx=\"3\" fill=\"none\" stroke=\"%1\" stroke-width=\"1.5\"/>"
              "</svg>")
              .arg(palette.muted);
    const QByteArray b64 = svg.toUtf8().toBase64();
    return QStringLiteral(
               "<img src=\"data:image/svg+xml;base64,%1\" width=\"15\" height=\"15\" style=\"vertical-align:middle;\"/>")
        .arg(QString::fromLatin1(b64));
}

QString rewriteRelativeAndWikiLinks(QString html, bool webMode, bool interactiveTasks, const RichPalette &palette) {
    // Rewrite relative <a href="..."> to canvas-file://
    static const QRegularExpression hrefRe(QStringLiteral(R"re(<a\s+href="([^"]+)")re"),
                                           QRegularExpression::CaseInsensitiveOption);
    QString result;
    result.reserve(html.size() + 64);
    int lastPos = 0;
    auto it = hrefRe.globalMatch(html);
    while (it.hasNext()) {
        const auto m = it.next();
        result.append(html.mid(lastPos, m.capturedStart(1) - lastPos));
        const QString href = m.captured(1);
        const bool isAbsolute = href.startsWith("http://", Qt::CaseInsensitive)
                                || href.startsWith("https://", Qt::CaseInsensitive)
                                || href.startsWith("mailto:", Qt::CaseInsensitive)
                                || href.startsWith("canvas-wiki://", Qt::CaseInsensitive)
                                || href.startsWith("canvas-file://", Qt::CaseInsensitive)
                                || href.startsWith("file://", Qt::CaseInsensitive)
                                || href.startsWith('#');
        if (isAbsolute) {
            result.append(href);
        } else {
            result.append(QStringLiteral("canvas-file://") + QString::fromUtf8(QUrl::toPercentEncoding(href)));
        }
        lastPos = m.capturedEnd(1);
    }
    result.append(html.mid(lastPos));
    html = result;

    if (!webMode) {
        // Qt RichText doesn't render <input type="checkbox"> nicely, so replace with crisp glyphs.
        // Number checkboxes sequentially in document order when interactiveTasks is enabled.
        static const QRegularExpression checkboxRe(
            QStringLiteral(R"re(<input\s+[^>]*type="checkbox"[^>]*>)re"),
            QRegularExpression::CaseInsensitiveOption);
        QString out;
        out.reserve(html.size() + 64);
        int lastIdx = 0;
        int taskIdx = 0;
        auto cbIt = checkboxRe.globalMatch(html);
        while (cbIt.hasNext()) {
            const auto m = cbIt.next();
            out.append(html.mid(lastIdx, m.capturedStart() - lastIdx));
            const bool isChecked = m.captured(0).contains(QStringLiteral("checked"), Qt::CaseInsensitive);
            const QString img = taskCheckboxImg(isChecked, palette);
            if (interactiveTasks) {
                const QString cls = isChecked ? QStringLiteral("task-done") : QStringLiteral("task-todo");
                out.append(QStringLiteral(
                               "<a href=\"canvas-task://%1\" class=\"%2\" style=\"text-decoration:none;\">%3</a> ")
                               .arg(taskIdx++)
                               .arg(cls, img));
            } else {
                const QString cls = isChecked ? QStringLiteral("task-done") : QStringLiteral("task-todo");
                out.append(QStringLiteral("<span class=\"%1\">%2</span> ").arg(cls, img));
            }
            lastIdx = m.capturedEnd();
        }
        out.append(html.mid(lastIdx));
        html = out;

        // Qt RichText ignores CSS `list-style-type: none` on <ul>/<li> and still draws a
        // bullet dot (or clips checkboxes when pushed negative). Convert task-list items
        // into non-list block containers with clean hanging indent (margin-left:26px,
        // text-indent:-22px) while preserving genuine <ul> bullets for any sibling plain <li>s.
        static const QRegularExpression listTagRe(
            QStringLiteral(R"re(<ul(?:\s[^>]*)?>|</ul>|<li(?:\s[^>]*)?>|</li>)re"),
            QRegularExpression::CaseInsensitiveOption);

        auto convertTaskLists = [&](const QString &input) -> QString {
            // Iteratively convert the innermost <ul>...</ul> that contains a task-list-item.
            QString cur = input;
            for (int guard = 0; guard < 64; ++guard) {
                QList<int> ulStarts;
                int targetStart = -1;
                int targetEnd = -1;
                int targetOpenEnd = -1;
                auto it = listTagRe.globalMatch(cur);
                while (it.hasNext()) {
                    const auto m = it.next();
                    const QString tok = m.captured(0);
                    if (tok.startsWith(QLatin1String("<ul"), Qt::CaseInsensitive)) {
                        ulStarts.append(m.capturedStart());
                    } else if (tok.compare(QLatin1String("</ul>"), Qt::CaseInsensitive) == 0) {
                        if (!ulStarts.isEmpty()) {
                            const int s = ulStarts.takeLast();
                            const int e = m.capturedEnd();
                            const int openEnd = cur.indexOf(QLatin1Char('>'), s) + 1;
                            const QString inner = cur.mid(openEnd, m.capturedStart() - openEnd);
                            if (inner.contains(QLatin1String("class=\"task-list-item\""))) {
                                targetStart = s;
                                targetOpenEnd = openEnd;
                                targetEnd = e;
                                break;
                            }
                        }
                    }
                }
                if (targetStart < 0)
                    break;

                const QString inner = cur.mid(targetOpenEnd, (targetEnd - 5) - targetOpenEnd);
                // Extract direct child <li>...</li> items at depth 0 inside this <ul>
                struct ChildItem {
                    bool isTask = false;
                    QString body;
                };
                QList<ChildItem> items;
                int depth = 0;
                int liStart = -1;
                int liBodyStart = -1;
                bool liIsTask = false;
                auto liIt = listTagRe.globalMatch(inner);
                while (liIt.hasNext()) {
                    const auto m = liIt.next();
                    const QString tok = m.captured(0);
                    if (tok.startsWith(QLatin1String("<ul"), Qt::CaseInsensitive)) {
                        ++depth;
                    } else if (tok.compare(QLatin1String("</ul>"), Qt::CaseInsensitive) == 0) {
                        --depth;
                    } else if (depth == 0 && tok.startsWith(QLatin1String("<li"), Qt::CaseInsensitive)) {
                        liStart = m.capturedStart();
                        liBodyStart = m.capturedEnd();
                        liIsTask = tok.contains(QLatin1String("task-list-item"));
                    } else if (depth == 0 && tok.compare(QLatin1String("</li>"), Qt::CaseInsensitive) == 0 && liStart >= 0) {
                        items.append(ChildItem{liIsTask, inner.mid(liBodyStart, m.capturedStart() - liBodyStart)});
                        liStart = -1;
                    }
                }

                if (items.isEmpty())
                    break;

                QString replacement;
                bool inPlainUl = false;
                bool inTaskDiv = false;
                for (const ChildItem &ci : items) {
                    if (ci.isTask) {
                        if (inPlainUl) {
                            replacement.append(QStringLiteral("</ul>"));
                            inPlainUl = false;
                        }
                        if (!inTaskDiv) {
                            replacement.append(QStringLiteral("<div class=\"task-list\" style=\"margin: 4px 0 8px 0;\">"));
                            inTaskDiv = true;
                        }
                        // Keep nested sublists outside <p> so HTML stays strictly valid
                        int splitPos = -1;
                        for (const auto &marker : {QLatin1String("<div class=\"task-list\""),
                                                   QLatin1String("<ul"),
                                                   QLatin1String("<ol")}) {
                            const int idx = ci.body.indexOf(marker, 0, Qt::CaseInsensitive);
                            if (idx >= 0 && (splitPos < 0 || idx < splitPos))
                                splitPos = idx;
                        }
                        const QString head = (splitPos >= 0) ? ci.body.left(splitPos) : ci.body;
                        const QString tail = (splitPos >= 0) ? ci.body.mid(splitPos) : QString();
                        replacement.append(QStringLiteral(
                            "<p class=\"task-list-item\" style=\"margin: 0 0 6px 26px; text-indent: -22px; line-height: 152%;\">"));
                        replacement.append(head);
                        replacement.append(QStringLiteral("</p>"));
                        if (!tail.isEmpty()) {
                            replacement.append(QStringLiteral("<div style=\"margin-left: 20px;\">"))
                                .append(tail)
                                .append(QStringLiteral("</div>"));
                        }
                    } else {
                        if (inTaskDiv) {
                            replacement.append(QStringLiteral("</div>"));
                            inTaskDiv = false;
                        }
                        if (!inPlainUl) {
                            replacement.append(QStringLiteral("<ul>"));
                            inPlainUl = true;
                        }
                        replacement.append(QStringLiteral("<li>")).append(ci.body).append(QStringLiteral("</li>"));
                    }
                }
                if (inPlainUl) replacement.append(QStringLiteral("</ul>"));
                if (inTaskDiv) replacement.append(QStringLiteral("</div>"));

                cur.replace(targetStart, targetEnd - targetStart, replacement);
            }
            return cur;
        };
        html = convertTaskLists(html);
    }
    return html;
}

QString preprocessMarkdown(QString text, const QString &baseDir, const RichPalette &palette,
                           int depth, QSet<QString> &visited, bool forWeb) {
    // 1. Handle Obsidian embeds: ![[target|alias]] or ![[target#subpath]]
    static const QRegularExpression embedRe(QStringLiteral(R"re(!\[\[([^\]\|]+?)(?:\|([^\]]*))?\]\])re"));
    {
        QString out;
        int lastPos = 0;
        auto it = embedRe.globalMatch(text);
        while (it.hasNext()) {
            const auto m = it.next();
            out.append(text.mid(lastPos, m.capturedStart() - lastPos));
            const QString rawTarget = m.captured(1).trimmed();
            const QString alias = m.captured(2).trimmed();

            const int hashIdx = rawTarget.indexOf('#');
            const QString pathPart = (hashIdx >= 0 ? rawTarget.left(hashIdx) : rawTarget).trimmed();
            const QString subpathPart = (hashIdx >= 0 ? rawTarget.mid(hashIdx) : QString()).trimmed();
            const QString resolved = RichContent::resolveWikiOrFilePath(pathPart, baseDir);

            if (!resolved.isEmpty()) {
                const QString kind = RichContent::classifyFile(resolved);
                if (kind == "image" || kind == "gif") {
                    const QString fileUrl = QUrl::fromLocalFile(resolved).toString();
                    out.append(QStringLiteral("\n<img src=\"%1\" alt=\"%2\" style=\"max-width:100%;\">\n")
                                   .arg(fileUrl.toHtmlEscaped(),
                                        (alias.isEmpty() ? QFileInfo(resolved).fileName() : alias).toHtmlEscaped()));
                } else if (kind == "markdown" && depth < 2 && !visited.contains(resolved)) {
                    QFile f(resolved);
                    if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
                        visited.insert(resolved);
                        QString embeddedMd = QString::fromUtf8(f.read(65536));
                        if (!subpathPart.isEmpty())
                            embeddedMd = RichContent::extractMarkdownSubpath(embeddedMd, subpathPart);
                        const QString nestedDir = QFileInfo(resolved).absolutePath();
                        const QString nestedPre = preprocessMarkdown(embeddedMd, nestedDir, palette, depth + 1, visited, forWeb);
                        const QString nestedBody = rewriteRelativeAndWikiLinks(renderMd4cHtml(nestedPre), forWeb, false, palette);
                        const QString encodedTarget = QString::fromUtf8(QUrl::toPercentEncoding(rawTarget));
                        const QString headerTitle = alias.isEmpty() ? rawTarget : alias;
                        out.append(QStringLiteral(
                            "\n<div class=\"embed-box\">"
                            "<div class=\"embed-header\"><a href=\"canvas-wiki://%1\">%2</a></div>"
                            "%3</div>\n")
                                       .arg(encodedTarget, headerTitle.toHtmlEscaped(), nestedBody));
                        visited.remove(resolved);
                    }
                } else {
                    const QString encoded = QString::fromUtf8(QUrl::toPercentEncoding(rawTarget));
                    out.append(QStringLiteral("<a href=\"canvas-wiki://%1\">%2</a>")
                                   .arg(encoded, (alias.isEmpty() ? rawTarget : alias).toHtmlEscaped()));
                }
            } else {
                const QString encoded = QString::fromUtf8(QUrl::toPercentEncoding(rawTarget));
                out.append(QStringLiteral("<a href=\"canvas-wiki://%1\">%2</a>")
                               .arg(encoded, (alias.isEmpty() ? rawTarget : alias).toHtmlEscaped()));
            }
            lastPos = m.capturedEnd();
        }
        out.append(text.mid(lastPos));
        text = out;
    }

    // 2. Handle Obsidian wikilinks: [[target|alias]] or [[target]]
    static const QRegularExpression wikiRe(QStringLiteral(R"re(\[\[([^\]\|]+?)(?:\|([^\]]*))?\]\])re"));
    {
        QString out;
        int lastPos = 0;
        auto it = wikiRe.globalMatch(text);
        while (it.hasNext()) {
            const auto m = it.next();
            out.append(text.mid(lastPos, m.capturedStart() - lastPos));
            const QString target = m.captured(1).trimmed();
            const QString alias = m.captured(2).trimmed();
            const QString display = alias.isEmpty() ? target : alias;
            const QString encoded = QString::fromUtf8(QUrl::toPercentEncoding(target));
            out.append(QStringLiteral("<a href=\"canvas-wiki://%1\">%2</a>")
                           .arg(encoded, display.toHtmlEscaped()));
            lastPos = m.capturedEnd();
        }
        out.append(text.mid(lastPos));
        text = out;
    }

    return text;
}

} // namespace

RichPalette RichPalette::fromVariantMap(const QVariantMap &map) {
    RichPalette p;
    p.background = colorOrDefault(map, QStringLiteral("background"), p.background);
    p.surface = colorOrDefault(map, QStringLiteral("surface"), p.surface);
    p.foreground = colorOrDefault(map, QStringLiteral("foreground"), p.foreground);
    p.muted = colorOrDefault(map, QStringLiteral("muted"), p.muted);
    p.accent = colorOrDefault(map, QStringLiteral("accent"), p.accent);
    p.border = colorOrDefault(map, QStringLiteral("border"), p.border);
    p.codeBackground = colorOrDefault(map, QStringLiteral("codeBackground"), p.codeBackground);
    p.codeForeground = colorOrDefault(map, QStringLiteral("codeForeground"), p.foreground);
    p.selectionBackground = colorOrDefault(map, QStringLiteral("selectionBackground"), p.foreground);
    p.selectionForeground = colorOrDefault(map, QStringLiteral("selectionForeground"), p.background);
    p.light = map.value(QStringLiteral("light"), false).toBool();
    return p;
}

QString RichContent::classifyFile(const QString &filePath) {
    const QString ext = QFileInfo(filePath).suffix().toLower();
    if (ext == "gif")
        return QStringLiteral("gif");
    if (ext == "png" || ext == "jpg" || ext == "jpeg" || ext == "webp" || ext == "avif" || ext == "svg" || ext == "bmp")
        return QStringLiteral("image");
    if (ext == "md" || ext == "markdown")
        return QStringLiteral("markdown");
    if (ext == "html" || ext == "htm")
        return QStringLiteral("html");
    if (ext == "pdf")
        return QStringLiteral("pdf");
    if (ext == "mp4" || ext == "m4v" || ext == "webm" || ext == "mkv" || ext == "mov")
        return QStringLiteral("video");
    if (ext == "mp3" || ext == "wav" || ext == "ogg" || ext == "opus" || ext == "aac" || ext == "flac" || ext == "m4a")
        return QStringLiteral("audio");
    if (ext == "txt" || ext == "json" || ext == "toml" || ext == "yaml" || ext == "yml"
        || ext == "ini" || ext == "conf" || ext == "csv" || ext == "xml" || ext == "css"
        || ext == "js" || ext == "ts" || ext == "py" || ext == "cpp" || ext == "h"
        || ext == "hpp" || ext == "c" || ext == "rs" || ext == "go" || ext == "sh"
        || ext == "qml" || ext == "pro" || ext == "cmake")
        return QStringLiteral("text");
    return QStringLiteral("unknown");
}

bool RichContent::needsWebEngine(const QString &text) {
    if (text.isEmpty())
        return false;

    static const QRegularExpression htmlFenceRe(
        QStringLiteral(R"re(^(`{3,}|~{3,})\s*(html|htm|svg)\b)re"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression anyFenceRe(
        QStringLiteral(R"re(^(`{3,}|~{3,}))re"));
    static const QRegularExpression embedTagRe(
        QStringLiteral(R"re(<(iframe|script|style|svg|canvas|video|audio|form|embed|object)\b)re"),
        QRegularExpression::CaseInsensitiveOption);

    const QStringList lines = text.split('\n');
    bool inFence = false;
    QString fenceChar;
    int fenceLen = 0;

    for (const QString &rawLine : lines) {
        const QString trimmed = rawLine.trimmed();
        if (!inFence) {
            if (htmlFenceRe.match(trimmed).hasMatch())
                return true;
            const auto fm = anyFenceRe.match(trimmed);
            if (fm.hasMatch()) {
                inFence = true;
                fenceChar = fm.captured(1).left(1);
                fenceLen = fm.captured(1).length();
                continue;
            }
            if (embedTagRe.match(rawLine).hasMatch())
                return true;
        } else {
            if (trimmed.startsWith(fenceChar.repeated(fenceLen))
                && trimmed.mid(fenceLen).trimmed().isEmpty()) {
                inFence = false;
            }
        }
    }
    return false;
}

QString RichContent::extractMarkdownSubpath(const QString &markdown, const QString &subpath) {
    QString target = subpath.trimmed();
    if (target.isEmpty())
        return markdown;
    if (target.startsWith('#'))
        target.remove(0, 1);
    target = target.trimmed();
    if (target.isEmpty())
        return markdown;

    const QStringList lines = markdown.split('\n');

    // Block reference: #^block-id
    if (target.startsWith('^')) {
        const QString blockMarker = target;
        for (int i = 0; i < lines.size(); ++i) {
            const QString trimmed = lines.at(i).trimmed();
            if (trimmed.endsWith(blockMarker)) {
                QString block = trimmed.left(trimmed.length() - blockMarker.length()).trimmed();
                return block.isEmpty() ? trimmed : block;
            }
        }
        return markdown;
    }

    const QString normTarget = normalizeHeading(target);
    static const QRegularExpression headingRe(QStringLiteral(R"(^(#{1,6})\s+(.+)$)"));
    static const QRegularExpression fenceRe(QStringLiteral(R"(^(`{3,}|~{3,}))"));

    bool inFence = false;
    int startLine = -1;
    int startLevel = 0;
    int endLine = lines.size();

    for (int i = 0; i < lines.size(); ++i) {
        const QString trimmed = lines.at(i).trimmed();
        if (fenceRe.match(trimmed).hasMatch()) {
            inFence = !inFence;
            continue;
        }
        if (inFence)
            continue;

        const auto m = headingRe.match(trimmed);
        if (!m.hasMatch())
            continue;

        const int level = m.captured(1).length();
        const QString headingText = normalizeHeading(m.captured(2));
        if (startLine < 0) {
            if (headingText == normTarget) {
                startLine = i;
                startLevel = level;
            }
        } else if (level <= startLevel) {
            endLine = i;
            break;
        }
    }

    if (startLine < 0)
        return markdown;

    return lines.mid(startLine, endLine - startLine).join('\n').trimmed();
}

QString RichContent::resolveWikiOrFilePath(const QString &target, const QString &baseDir) {
    const QString cleaned = target.trimmed();
    if (cleaned.isEmpty() || baseDir.isEmpty())
        return {};

    const QDir dir(baseDir);
    const QString direct = QFileInfo(cleaned).isAbsolute() ? cleaned : dir.filePath(cleaned);
    if (QFileInfo::exists(direct) && QFileInfo(direct).isFile())
        return QFileInfo(direct).canonicalFilePath();

    if (!cleaned.contains('.')) {
        const QString withMd = dir.filePath(cleaned + QStringLiteral(".md"));
        if (QFileInfo::exists(withMd) && QFileInfo(withMd).isFile())
            return QFileInfo(withMd).canonicalFilePath();
    }

    // Case-insensitive search up to depth 2 in baseDir
    const QString targetName = QFileInfo(cleaned).fileName();
    const QString targetWithMd = targetName.contains('.') ? targetName : (targetName + QStringLiteral(".md"));

    QDirIterator it(baseDir, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString candidate = it.next();
        const QString rel = dir.relativeFilePath(candidate);
        if (rel.count('/') > 2)
            continue;
        const QString fn = QFileInfo(candidate).fileName();
        if (fn.compare(targetName, Qt::CaseInsensitive) == 0
            || fn.compare(targetWithMd, Qt::CaseInsensitive) == 0) {
            return QFileInfo(candidate).canonicalFilePath();
        }
    }
    return {};
}

QString RichContent::markdownToRichText(const QString &markdown, const QString &baseDir,
                                        const RichPalette &palette, int depth, bool interactiveTasks) {
    QSet<QString> visited;
    const QString pre = preprocessMarkdown(markdown, baseDir, palette, depth, visited, false);
    const QString body = rewriteRelativeAndWikiLinks(renderMd4cHtml(pre), false, interactiveTasks && depth == 0, palette);

    const QString style = QStringLiteral(
        "<style>"
        "body { color: %1; font-size: 16px; line-height: 152%; }"
        "h1 { font-size: 22px; font-weight: 600; margin: 6px 0 8px 0; }"
        "h2 { font-size: 19px; font-weight: 600; margin: 6px 0 7px 0; }"
        "h3, h4, h5, h6 { font-size: 16px; font-weight: 600; margin: 5px 0 6px 0; }"
        "p { margin: 0 0 8px 0; line-height: 152%; }"
        "ul, ol { margin: 4px 0 8px 0; }"
        "li { margin: 0 0 6px 0; line-height: 152%; }"
        "a { color: %2; text-decoration: none; }"
        "code { background-color: %3; color: %6; padding: 2px 5px; font-family: monospace; font-size: 14px; }"
        "pre { background-color: %3; color: %6; padding: 9px; margin: 6px 0 8px 0; font-family: monospace; font-size: 13px; }"
        "blockquote { margin: 6px 0 8px 0; padding-left: 10px; color: %4; line-height: 152%; }"
        "table { border-collapse: collapse; margin: 6px 0; }"
        "th, td { border: 1px solid %5; padding: 5px 9px; font-size: 14px; }"
        "th { background-color: %3; font-weight: 600; }"
        ".task-done, .task-todo { text-decoration: none; }"
        "li.task-list-item { list-style-type: none; }"
        ".embed-box { background-color: %3; border: 1px solid %5; padding: 6px 8px; margin: 6px 0; }"
        ".embed-header { font-size: 12px; font-weight: 600; margin-bottom: 4px; }"
        "</style>")
                              .arg(palette.foreground, palette.accent, palette.codeBackground,
                                   palette.muted, palette.border, palette.codeForeground);

    return style + body;
}

QString RichContent::toggleMarkdownTask(const QString &markdown, int taskIndex, bool *toggled) {
    if (toggled)
        *toggled = false;
    if (taskIndex < 0 || markdown.isEmpty())
        return markdown;

    struct TaskParseContext {
        int targetIndex = 0;
        int currentIndex = 0;
        bool found = false;
        MD_OFFSET offset = 0;
        MD_CHAR mark = ' ';
    } ctx;
    ctx.targetIndex = taskIndex;

    MD_PARSER parser{};
    parser.abi_version = 0;
    parser.flags = kMdParserFlags;
    parser.enter_block = [](MD_BLOCKTYPE type, void *detail, void *userdata) -> int {
        if (type == MD_BLOCK_LI && detail) {
            const auto *li = static_cast<const MD_BLOCK_LI_DETAIL *>(detail);
            if (li->is_task) {
                auto *c = static_cast<TaskParseContext *>(userdata);
                if (c->currentIndex == c->targetIndex) {
                    c->found = true;
                    c->offset = li->task_mark_offset;
                    c->mark = li->task_mark;
                    return 1; // short-circuit
                }
                ++c->currentIndex;
            }
        }
        return 0;
    };
    parser.leave_block = [](MD_BLOCKTYPE, void *, void *) -> int { return 0; };
    parser.enter_span = [](MD_SPANTYPE, void *, void *) -> int { return 0; };
    parser.leave_span = [](MD_SPANTYPE, void *, void *) -> int { return 0; };
    parser.text = [](MD_TEXTTYPE, const MD_CHAR *, MD_SIZE, void *) -> int { return 0; };

    QByteArray utf8 = markdown.toUtf8();
    md_parse(utf8.constData(), static_cast<MD_SIZE>(utf8.size()), &parser, &ctx);

    if (ctx.found && ctx.offset < static_cast<MD_OFFSET>(utf8.size())) {
        utf8[static_cast<int>(ctx.offset)] = (ctx.mark == 'x' || ctx.mark == 'X') ? ' ' : 'x';
        if (toggled)
            *toggled = true;
        return QString::fromUtf8(utf8);
    }
    return markdown;
}

QString RichContent::buildWebDocument(const QString &markdown, const QString &baseDir,
                                      const RichPalette &palette) {
    static const QRegularExpression htmlFenceStartRe(
        QStringLiteral(R"re(^(`{3,}|~{3,})\s*(html|htm|svg)\b.*$)re"),
        QRegularExpression::CaseInsensitiveOption);

    const QStringList lines = markdown.split('\n');
    QString htmlBody;
    QString mdChunk;
    bool inHtmlFence = false;
    QString fenceChar;
    int fenceLen = 0;
    QString htmlBlock;

    auto flushMd = [&]() {
        if (mdChunk.isEmpty())
            return;
        QSet<QString> visited;
        const QString pre = preprocessMarkdown(mdChunk, baseDir, palette, 0, visited, true);
        htmlBody.append(rewriteRelativeAndWikiLinks(renderMd4cHtml(pre), true, false, palette));
        mdChunk.clear();
    };

    for (const QString &line : lines) {
        const QString trimmed = line.trimmed();
        if (!inHtmlFence) {
            const auto m = htmlFenceStartRe.match(trimmed);
            if (m.hasMatch()) {
                flushMd();
                inHtmlFence = true;
                fenceChar = m.captured(1).left(1);
                fenceLen = m.captured(1).length();
                htmlBlock.clear();
            } else {
                mdChunk.append(line).append('\n');
            }
        } else {
            if (trimmed.startsWith(fenceChar.repeated(fenceLen))
                && trimmed.mid(fenceLen).trimmed().isEmpty()) {
                inHtmlFence = false;
                htmlBody.append(QStringLiteral("<div class=\"live-html\">")).append(htmlBlock).append(QStringLiteral("</div>\n"));
            } else {
                htmlBlock.append(line).append('\n');
            }
        }
    }
    if (inHtmlFence && !htmlBlock.isEmpty())
        htmlBody.append(QStringLiteral("<div class=\"live-html\">")).append(htmlBlock).append(QStringLiteral("</div>\n"));
    flushMd();

    const QString scheme = palette.light ? QStringLiteral("light") : QStringLiteral("dark");
    return QStringLiteral(
        "<!doctype html><html><head><meta charset=\"utf-8\">"
        "<style>"
        ":root { color-scheme: %1; }"
        "::selection { background: %9; color: %10; }"
        "html, body { margin: 0; padding: 0; height: 100%; background: transparent; color: %2; "
        "font-family: system-ui, -apple-system, sans-serif; font-size: 16px; line-height: 1.52; }"
        "::-webkit-scrollbar { width: 6px; height: 6px; }"
        "::-webkit-scrollbar-track { background: transparent; }"
        "::-webkit-scrollbar-thumb { background: rgba(128,128,140,0.35); border-radius: 3px; }"
        "body { padding: 12px; box-sizing: border-box; }"
        "h1 { font-size: 22px; margin: 0 0 8px 0; } h2 { font-size: 19px; margin: 6px 0; } h3 { font-size: 16px; margin: 4px 0; }"
        "p { margin: 0 0 8px 0; }"
        "li { margin: 0 0 6px 0; }"
        "a { color: %3; text-decoration: none; } a:hover { text-decoration: underline; }"
        "code, pre { background: %4; color: %2; border: 1px solid %6; border-radius: 5px; font-family: monospace; font-size: 13px; }"
        "code { padding: 2px 5px; } pre { padding: 8px 10px; overflow-x: auto; }"
        "blockquote { margin: 6px 0; padding-left: 10px; border-left: 3px solid %3; color: %5; }"
        "table { width: 100%; border-collapse: collapse; margin: 6px 0; font-size: 13px; }"
        "th, td { border: 1px solid %6; padding: 5px 8px; text-align: left; }"
        "th { background: %4; }"
        "iframe { width: 100%; min-height: 140px; border: 0; border-radius: 6px; background: %7; display: block; }"
        "img, svg { max-width: 100%; height: auto; }"
        ".live-html { margin: 4px 0; }"
        ".embed-box { background: %4; border: 1px solid %6; border-radius: 6px; padding: 8px 10px; margin: 6px 0; }"
        ".embed-header { font-size: 12px; font-weight: 600; margin-bottom: 4px; }"
        "</style></head><body>%8</body></html>")
        .arg(scheme, palette.foreground, palette.accent, palette.codeBackground,
             palette.muted, palette.border, palette.background, htmlBody,
             palette.selectionBackground, palette.selectionForeground);
}
