#include "markdownblockops.h"

#include <QRegularExpression>
#include <QStringList>
#include <QTextBlock>
#include <QTextBlockFormat>
#include <QTextCursor>
#include <algorithm>

MarkdownBlockOps::MarkdownBlockOps(QObject *parent)
    : QObject(parent) {}

QVariantMap MarkdownBlockOps::blockRangeAtLine(const QString &text, int line) const {
    const QStringList lines = text.split(QLatin1Char('\n'));
    if (lines.isEmpty() || line < 0 || line >= lines.size())
        return QVariantMap{{"startLine", line}, {"endLine", line}};

    static const QRegularExpression fenceRe(QStringLiteral(R"(^\s*(`{3,}|~{3,}))"));
    bool inFence = false;
    QChar fenceChar;
    int fenceStart = -1;

    for (int i = 0; i < lines.size(); ++i) {
        const auto m = fenceRe.match(lines.at(i));
        if (!inFence) {
            if (m.hasMatch()) {
                inFence = true;
                fenceChar = m.captured(1).at(0);
                fenceStart = i;
            }
        } else {
            if (m.hasMatch() && m.captured(1).at(0) == fenceChar) {
                if (line >= fenceStart && line <= i)
                    return QVariantMap{{"startLine", fenceStart}, {"endLine", i}};
                inFence = false;
                fenceStart = -1;
            }
        }
    }

    // Unclosed fence extends to EOF
    if (inFence && line >= fenceStart)
        return QVariantMap{{"startLine", fenceStart}, {"endLine", static_cast<int>(lines.size() - 1)}};

    return QVariantMap{{"startLine", line}, {"endLine", line}};
}

int MarkdownBlockOps::moveBlockRange(QQuickTextDocument *doc, int srcStartLine, int srcEndLine, int targetLine) const {
    return moveBlockRange(doc ? doc->textDocument() : nullptr, srcStartLine, srcEndLine, targetLine);
}

int MarkdownBlockOps::moveBlockRange(QTextDocument *doc, int srcStartLine, int srcEndLine, int targetLine) const {
    if (!doc)
        return srcStartLine;

    const QString plain = doc->toPlainText();
    QStringList lines = plain.split(QLatin1Char('\n'));
    const int n = static_cast<int>(lines.size());
    if (n <= 1 || srcStartLine < 0 || srcEndLine < srcStartLine || srcEndLine >= n)
        return srcStartLine;

    targetLine = std::clamp(targetLine, 0, n);
    // No-op if dropping inside or directly adjacent to the source range
    if (targetLine >= srcStartLine && targetLine <= srcEndLine + 1)
        return srcStartLine;

    const int count = srcEndLine - srcStartLine + 1;
    QStringList moved;
    moved.reserve(count);
    for (int i = srcStartLine; i <= srcEndLine; ++i)
        moved.append(lines.at(i));

    lines.remove(srcStartLine, count);
    int insertAt = targetLine;
    if (targetLine > srcEndLine)
        insertAt -= count;
    insertAt = std::clamp(insertAt, 0, static_cast<int>(lines.size()));

    for (int i = 0; i < moved.size(); ++i)
        lines.insert(insertAt + i, moved.at(i));

    const QString nextText = lines.join(QLatin1Char('\n'));
    QTextCursor cursor(doc);
    cursor.beginEditBlock();
    cursor.select(QTextCursor::Document);
    cursor.insertText(nextText);
    cursor.endEditBlock();

    return insertAt;
}

void MarkdownBlockOps::applyDocumentLayout(QQuickTextDocument *doc, qreal lineHeightPercent,
                                           qreal paragraphSpacing, qreal headingSpacing) const {
    applyDocumentLayout(doc ? doc->textDocument() : nullptr, lineHeightPercent, paragraphSpacing, headingSpacing);
}

void MarkdownBlockOps::applyDocumentLayout(QTextDocument *doc, qreal lineHeightPercent,
                                           qreal paragraphSpacing, qreal headingSpacing) const {
    if (!doc)
        return;

    static const QRegularExpression headingRe(QStringLiteral(R"(^#{1,6}\s+)"));
    static const QRegularExpression listPrefixRe(QStringLiteral(R"(^(\s*)[-*]\s+(?:\[[ xX]\]\s+)?)"));

    struct BlockPatch {
        int position;
        qreal bottomMargin;
        qreal leftMargin;
    };
    QList<BlockPatch> patches;

    for (QTextBlock b = doc->begin(); b.isValid(); b = b.next()) {
        const QString t = b.text();
        const bool isHeading = headingRe.match(t).hasMatch();
        const auto listMatch = listPrefixRe.match(t);
        const bool isBulletOrTask = listMatch.hasMatch();
        const qreal targetBottom = isHeading ? headingSpacing : paragraphSpacing;
        const qreal targetLeft = isBulletOrTask
                                     ? (22.0 + std::min<qreal>(listMatch.captured(1).length() * 7.0, 56.0))
                                     : 0.0;

        const QTextBlockFormat bf = b.blockFormat();
        const bool needLineH = !qFuzzyCompare(bf.lineHeight(), lineHeightPercent)
                               || bf.lineHeightType() != QTextBlockFormat::ProportionalHeight;
        const bool needBottom = !qFuzzyCompare(bf.bottomMargin(), targetBottom);
        const bool needLeft = !qFuzzyCompare(bf.leftMargin(), targetLeft);

        if (needLineH || needBottom || needLeft)
            patches.append(BlockPatch{b.position(), targetBottom, targetLeft});
    }

    if (patches.isEmpty())
        return;

    const bool wasModified = doc->isModified();
    const bool undoWasEnabled = doc->isUndoRedoEnabled();
    const bool hasUndoHistory = doc->isUndoAvailable();

    // If there is no undo history yet (initial load), apply layout without creating
    // a spurious undo entry; otherwise fold it into the previous edit block with
    // strictly matched begin/join + end calls so editBlock depth never underflows.
    if (!hasUndoHistory && undoWasEnabled)
        doc->setUndoRedoEnabled(false);

    QTextCursor c(doc);
    if (hasUndoHistory)
        c.joinPreviousEditBlock();
    else
        c.beginEditBlock();

    for (const BlockPatch &p : patches) {
        c.setPosition(p.position);
        QTextBlockFormat fmt;
        fmt.setLineHeight(lineHeightPercent, QTextBlockFormat::ProportionalHeight);
        fmt.setBottomMargin(p.bottomMargin);
        fmt.setLeftMargin(p.leftMargin);
        c.mergeBlockFormat(fmt);
    }

    c.endEditBlock();

    if (!hasUndoHistory && undoWasEnabled)
        doc->setUndoRedoEnabled(true);
    if (!wasModified)
        doc->setModified(false);
}

int MarkdownBlockOps::handleSmartEnter(QQuickTextDocument *doc, int cursorPos) const {
    return handleSmartEnter(doc ? doc->textDocument() : nullptr, cursorPos);
}

int MarkdownBlockOps::handleSmartEnter(QTextDocument *doc, int cursorPos) const {
    if (!doc)
        return -1;

    QTextCursor cursor(doc);
    cursor.setPosition(std::clamp(cursorPos, 0, std::max(0, doc->characterCount() - 1)));
    const QTextBlock block = cursor.block();
    const QString text = block.text();
    const int col = cursor.positionInBlock();

    // 1. Checklist: <indent>- [ ] text or <indent>- [x] text
    static const QRegularExpression taskRe(QStringLiteral(R"(^(\s*)([-*])\s+\[[ xX]\]\s+(.*)$)"));
    if (const auto m = taskRe.match(text); m.hasMatch()) {
        const QString indent = m.captured(1);
        const QString marker = m.captured(2);
        const QString body = m.captured(3);
        if (!body.trimmed().isEmpty() && col < m.capturedStart(3))
            return -1;
        cursor.beginEditBlock();
        if (body.trimmed().isEmpty()) {
            // Cancel empty checklist marker
            cursor.setPosition(block.position());
            cursor.setPosition(block.position() + text.length(), QTextCursor::KeepAnchor);
            cursor.insertText(indent);
            cursor.endEditBlock();
            return cursor.position();
        }
        cursor.setPosition(block.position() + col);
        const QString insertion = QStringLiteral("\n") + indent + marker + QStringLiteral(" [ ] ");
        cursor.insertText(insertion);
        cursor.endEditBlock();
        return cursor.position();
    }

    // 2. Numbered list: <indent>N. text
    static const QRegularExpression numRe(QStringLiteral(R"(^(\s*)(\d+)\.\s+(.*)$)"));
    if (const auto m = numRe.match(text); m.hasMatch()) {
        const QString indent = m.captured(1);
        const int num = m.captured(2).toInt();
        const QString body = m.captured(3);
        if (!body.trimmed().isEmpty() && col < m.capturedStart(3))
            return -1;
        cursor.beginEditBlock();
        if (body.trimmed().isEmpty()) {
            cursor.setPosition(block.position());
            cursor.setPosition(block.position() + text.length(), QTextCursor::KeepAnchor);
            cursor.insertText(indent);
            cursor.endEditBlock();
            return cursor.position();
        }
        cursor.setPosition(block.position() + col);
        const QString insertion = QStringLiteral("\n%1%2. ").arg(indent).arg(num + 1);
        cursor.insertText(insertion);
        cursor.endEditBlock();
        return cursor.position();
    }

    // 3. Bullet list: <indent>- text or <indent>* text
    static const QRegularExpression bulletRe(QStringLiteral(R"(^(\s*)([-*])\s+(.*)$)"));
    if (const auto m = bulletRe.match(text); m.hasMatch()) {
        const QString indent = m.captured(1);
        const QString marker = m.captured(2);
        const QString body = m.captured(3);
        if (!body.trimmed().isEmpty() && col < m.capturedStart(3))
            return -1;
        cursor.beginEditBlock();
        if (body.trimmed().isEmpty()) {
            cursor.setPosition(block.position());
            cursor.setPosition(block.position() + text.length(), QTextCursor::KeepAnchor);
            cursor.insertText(indent);
            cursor.endEditBlock();
            return cursor.position();
        }
        cursor.setPosition(block.position() + col);
        const QString insertion = QStringLiteral("\n") + indent + marker + QStringLiteral(" ");
        cursor.insertText(insertion);
        cursor.endEditBlock();
        return cursor.position();
    }

    return -1;
}

QVariantMap MarkdownBlockOps::indentSelection(QQuickTextDocument *doc, int selStart, int selEnd, bool outdent) const {
    return indentSelection(doc ? doc->textDocument() : nullptr, selStart, selEnd, outdent);
}

QVariantMap MarkdownBlockOps::indentSelection(QTextDocument *doc, int selStart, int selEnd, bool outdent) const {
    if (!doc)
        return QVariantMap{{"start", selStart}, {"end", selEnd}};

    const int maxPos = std::max(0, doc->characterCount() - 1);
    const int lo = std::clamp(std::min(selStart, selEnd), 0, maxPos);
    const int hi = std::clamp(std::max(selStart, selEnd), 0, maxPos);

    const QTextBlock startBlock = doc->findBlock(lo);
    const QTextBlock endBlock = doc->findBlock(hi);
    if (!startBlock.isValid() || !endBlock.isValid())
        return QVariantMap{{"start", selStart}, {"end", selEnd}};

    int newStart = lo;
    int newEnd = hi;

    QTextCursor cursor(doc);
    cursor.beginEditBlock();
    for (QTextBlock b = startBlock; b.isValid(); b = b.next()) {
        const int bPos = b.position();
        const QString t = b.text();
        if (!outdent) {
            cursor.setPosition(bPos);
            cursor.insertText(QStringLiteral("  "));
            if (b == startBlock)
                newStart += 2;
            newEnd += 2;
        } else {
            int removeCount = 0;
            while (removeCount < 2 && removeCount < t.length() && t.at(removeCount) == QLatin1Char(' '))
                ++removeCount;
            if (removeCount > 0) {
                cursor.setPosition(bPos);
                cursor.setPosition(bPos + removeCount, QTextCursor::KeepAnchor);
                cursor.removeSelectedText();
                if (b == startBlock)
                    newStart = std::max(bPos, newStart - removeCount);
                newEnd = std::max(newStart, newEnd - removeCount);
            }
        }
        if (b == endBlock)
            break;
    }
    cursor.endEditBlock();

    return QVariantMap{{"start", newStart}, {"end", newEnd}};
}

bool MarkdownBlockOps::toggleCheckboxAtLine(QQuickTextDocument *doc, int line) const {
    return toggleCheckboxAtLine(doc ? doc->textDocument() : nullptr, line);
}

bool MarkdownBlockOps::toggleCheckboxAtLine(QTextDocument *doc, int line) const {
    if (!doc || line < 0)
        return false;
    const QTextBlock block = doc->findBlockByNumber(line);
    if (!block.isValid())
        return false;

    static const QRegularExpression taskRe(QStringLiteral(R"(^(\s*[-*]\s+\[)([ xX])(\]\s+))"));
    const auto m = taskRe.match(block.text());
    if (!m.hasMatch())
        return false;

    const bool wasChecked = (m.captured(2).compare(QLatin1String("x"), Qt::CaseInsensitive) == 0);
    const int markPos = block.position() + m.capturedStart(2);
    QTextCursor cursor(doc);
    cursor.beginEditBlock();
    cursor.setPosition(markPos);
    cursor.setPosition(markPos + 1, QTextCursor::KeepAnchor);
    cursor.insertText(wasChecked ? QStringLiteral(" ") : QStringLiteral("x"));
    cursor.endEditBlock();
    return true;
}
