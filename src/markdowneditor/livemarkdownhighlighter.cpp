#include "livemarkdownhighlighter.h"

#include <QRegularExpression>
#include <QSet>
#include <QTextBlock>
#include <QTextDocument>
#include <algorithm>
#include <cmath>

namespace {

constexpr int kStateNormal = 0;
constexpr int kStateFenceBacktick = 1;
constexpr int kStateFenceTilde = 2;

qreal headingPixelSize(int level, qreal basePx) {
    const qreal scale = basePx / 16.0;
    switch (level) {
    case 1: return std::round(22.0 * scale);
    case 2: return std::round(19.0 * scale);
    case 3: return std::round(17.0 * scale);
    default: return std::round(16.0 * scale);
    }
}

void setPixelSize(QTextCharFormat &fmt, qreal px) {
    fmt.setProperty(QTextFormat::FontPixelSize, static_cast<int>(std::round(px)));
}

bool isBlockInRange(int blockNum, int cursorBlock, int selStart, int selEnd) {
    if (blockNum < 0)
        return false;
    if (blockNum == cursorBlock)
        return true;
    if (selStart >= 0 && selEnd >= 0) {
        const int lo = std::min(selStart, selEnd);
        const int hi = std::max(selStart, selEnd);
        if (blockNum >= lo && blockNum <= hi)
            return true;
    }
    return false;
}

} // namespace

LiveMarkdownHighlighter::LiveMarkdownHighlighter(QObject *parent)
    : QSyntaxHighlighter(parent) {}

void LiveMarkdownHighlighter::setQuickDocument(QQuickTextDocument *doc) {
    if (m_quickDoc == doc)
        return;
    m_quickDoc = doc;
    setDocument(doc ? doc->textDocument() : nullptr);
    emit documentChanged();
}

void LiveMarkdownHighlighter::setCursorBlock(int block) {
    if (m_cursorBlock == block)
        return;
    const int oldCursor = m_cursorBlock;
    m_cursorBlock = block;
    rehighlightSelectionDelta(oldCursor, m_selectionStartBlock, m_selectionEndBlock,
                              m_cursorBlock, m_selectionStartBlock, m_selectionEndBlock);
    emit cursorBlockChanged();
}

void LiveMarkdownHighlighter::setSelectionStartBlock(int block) {
    if (m_selectionStartBlock == block)
        return;
    const int oldStart = m_selectionStartBlock;
    m_selectionStartBlock = block;
    rehighlightSelectionDelta(m_cursorBlock, oldStart, m_selectionEndBlock,
                              m_cursorBlock, m_selectionStartBlock, m_selectionEndBlock);
    emit selectionChanged();
}

void LiveMarkdownHighlighter::setSelectionEndBlock(int block) {
    if (m_selectionEndBlock == block)
        return;
    const int oldEnd = m_selectionEndBlock;
    m_selectionEndBlock = block;
    rehighlightSelectionDelta(m_cursorBlock, m_selectionStartBlock, oldEnd,
                              m_cursorBlock, m_selectionStartBlock, m_selectionEndBlock);
    emit selectionChanged();
}

void LiveMarkdownHighlighter::setForeground(const QColor &c) {
    if (m_foreground == c) return;
    m_foreground = c;
    emit styleChanged();
    rehighlight();
}

void LiveMarkdownHighlighter::setMuted(const QColor &c) {
    if (m_muted == c) return;
    m_muted = c;
    emit styleChanged();
    rehighlight();
}

void LiveMarkdownHighlighter::setAccent(const QColor &c) {
    if (m_accent == c) return;
    m_accent = c;
    emit styleChanged();
    rehighlight();
}

void LiveMarkdownHighlighter::setCodeBackground(const QColor &c) {
    if (m_codeBackground == c) return;
    m_codeBackground = c;
    emit styleChanged();
    rehighlight();
}

void LiveMarkdownHighlighter::setCodeForeground(const QColor &c) {
    if (m_codeForeground == c) return;
    m_codeForeground = c;
    emit styleChanged();
    rehighlight();
}

void LiveMarkdownHighlighter::setBasePixelSize(qreal px) {
    if (qFuzzyCompare(m_basePixelSize, px)) return;
    m_basePixelSize = std::max(8.0, px);
    emit styleChanged();
    rehighlight();
}

bool LiveMarkdownHighlighter::isBlockActive(int blockNumber) const {
    return isBlockInRange(blockNumber, m_cursorBlock, m_selectionStartBlock, m_selectionEndBlock);
}

void LiveMarkdownHighlighter::rehighlightBlockIfValid(int blockNumber) {
    if (blockNumber < 0 || !document())
        return;
    const QTextBlock b = document()->findBlockByNumber(blockNumber);
    if (b.isValid()) {
        ++m_partialRehighlightCount;
        rehighlightBlock(b);
        // Ensure QQuickTextEdit's scene-graph layout/repaint immediately picks up
        // char-format visibility changes even when plain text did not change.
        document()->markContentsDirty(b.position(), std::max(1, b.length()));
    }
}

void LiveMarkdownHighlighter::rehighlightSelectionDelta(int oldCursor, int oldStart, int oldEnd,
                                                        int newCursor, int newStart, int newEnd) {
    if (!document())
        return;

    QSet<int> candidates;
    if (oldCursor >= 0) candidates.insert(oldCursor);
    if (newCursor >= 0) candidates.insert(newCursor);

    auto addRange = [&candidates](int s, int e) {
        if (s < 0 || e < 0)
            return;
        const int lo = std::min(s, e);
        const int hi = std::max(s, e);
        // Clamp safety bound in case of enormous selections
        if (hi - lo <= 512) {
            for (int i = lo; i <= hi; ++i)
                candidates.insert(i);
        }
    };
    addRange(oldStart, oldEnd);
    addRange(newStart, newEnd);

    for (int blockNum : candidates) {
        const bool wasActive = isBlockInRange(blockNum, oldCursor, oldStart, oldEnd);
        const bool nowActive = isBlockInRange(blockNum, newCursor, newStart, newEnd);
        if (wasActive != nowActive)
            rehighlightBlockIfValid(blockNum);
    }
}

QTextCharFormat LiveMarkdownHighlighter::hiddenTokenFormat() const {
    QTextCharFormat fmt;
    fmt.setForeground(Qt::transparent);
    fmt.setFontPointSize(0.1);
    return fmt;
}

QTextCharFormat LiveMarkdownHighlighter::revealedTokenFormat(qreal pixelSize) const {
    QTextCharFormat fmt;
    fmt.setForeground(m_muted);
    setPixelSize(fmt, pixelSize > 0.0 ? pixelSize : m_basePixelSize);
    return fmt;
}

QTextCharFormat LiveMarkdownHighlighter::inlineCodeFormat(qreal pixelSize) const {
    QTextCharFormat fmt;
    fmt.setForeground(m_codeForeground);
    fmt.setBackground(m_codeBackground);
    fmt.setFontFamilies({QStringLiteral("monospace")});
    const qreal target = (pixelSize > 0.0) ? std::max(11.0, pixelSize - 2.0) : std::max(11.0, m_basePixelSize - 2.0);
    setPixelSize(fmt, target);
    return fmt;
}

void LiveMarkdownHighlighter::highlightBlock(const QString &text) {
    const int blockNum = currentBlock().blockNumber();
    const bool active = isBlockActive(blockNum);
    const int prevState = previousBlockState();

    // Base body format
    QTextCharFormat baseFmt;
    baseFmt.setForeground(m_foreground);
    setPixelSize(baseFmt, m_basePixelSize);
    setFormat(0, text.size(), baseFmt);

    static const QRegularExpression fenceRe(QStringLiteral(R"(^\s*(`{3,}|~{3,})(.*)$)"));
    const auto fenceMatch = fenceRe.match(text);

    // Inside a fenced code block
    if (prevState == kStateFenceBacktick || prevState == kStateFenceTilde) {
        const QChar expected = (prevState == kStateFenceBacktick) ? QLatin1Char('`') : QLatin1Char('~');
        if (fenceMatch.hasMatch() && fenceMatch.captured(1).at(0) == expected) {
            // Closing fence
            setCurrentBlockState(kStateNormal);
            setFormat(0, text.size(), active ? revealedTokenFormat(m_basePixelSize - 2.0) : hiddenTokenFormat());
        } else {
            // Interior code line
            setCurrentBlockState(prevState);
            setFormat(0, text.size(), inlineCodeFormat(m_basePixelSize));
        }
        return;
    }

    // Opening fence line
    if (fenceMatch.hasMatch()) {
        const int nextState = (fenceMatch.captured(1).at(0) == QLatin1Char('`'))
                                  ? kStateFenceBacktick
                                  : kStateFenceTilde;
        setCurrentBlockState(nextState);
        setFormat(0, text.size(), active ? revealedTokenFormat(m_basePixelSize - 2.0) : hiddenTokenFormat());
        return;
    }

    setCurrentBlockState(kStateNormal);

    // Headings (# .. ######)
    static const QRegularExpression headingRe(QStringLiteral(R"(^(#{1,6})(\s+)(.*)$)"));
    if (const auto hm = headingRe.match(text); hm.hasMatch()) {
        const int level = hm.capturedLength(1);
        const qreal px = headingPixelSize(level, m_basePixelSize);
        QTextCharFormat hFmt;
        hFmt.setForeground(m_foreground);
        hFmt.setFontWeight(QFont::DemiBold);
        setPixelSize(hFmt, px);
        setFormat(0, text.size(), hFmt);

        const int markerLen = hm.capturedLength(1) + hm.capturedLength(2);
        setFormat(0, markerLen, active ? revealedTokenFormat(px) : hiddenTokenFormat());
        applyInlineRules(text, active, px);
        return;
    }

    // Blockquotes (> )
    static const QRegularExpression quoteRe(QStringLiteral(R"(^(\s*>\s?)(.*)$)"));
    if (const auto qm = quoteRe.match(text); qm.hasMatch()) {
        QTextCharFormat qFmt;
        qFmt.setForeground(m_muted);
        qFmt.setFontItalic(true);
        setPixelSize(qFmt, m_basePixelSize);
        setFormat(0, text.size(), qFmt);
        setFormat(0, qm.capturedLength(1), active ? revealedTokenFormat(m_basePixelSize) : hiddenTokenFormat());
        applyInlineRules(text, active, m_basePixelSize);
        return;
    }

    // Checklists (- [ ] / - [x])
    static const QRegularExpression taskRe(QStringLiteral(R"(^(\s*[-*]\s+)(\[[ xX]\])(\s+))"));
    if (const auto tm = taskRe.match(text); tm.hasMatch()) {
        const bool checked = tm.captured(2).contains(QLatin1Char('x'), Qt::CaseInsensitive);
        const int prefixLen = tm.capturedLength(0);
        if (active) {
            QTextCharFormat markerFmt;
            markerFmt.clearProperty(QTextFormat::FontPointSize);
            markerFmt.setForeground(checked ? m_accent : m_muted);
            markerFmt.setFontFamilies({QStringLiteral("monospace")});
            setPixelSize(markerFmt, std::max(12.0, m_basePixelSize - 1.0));
            setFormat(0, prefixLen, markerFmt);
        } else {
            // Inactive row: collapse raw `- [ ] ` / `- [x] ` prefix so overlay checkbox renders cleanly
            setFormat(0, prefixLen, hiddenTokenFormat());
        }
        applyInlineRules(text, active, m_basePixelSize);
        return;
    }

    // Unordered & ordered lists
    static const QRegularExpression unorderedListRe(QStringLiteral(R"(^(\s*[-*]\s+))"));
    if (const auto ulm = unorderedListRe.match(text); ulm.hasMatch()) {
        if (active) {
            QTextCharFormat bulletFmt;
            bulletFmt.setForeground(m_accent);
            setPixelSize(bulletFmt, m_basePixelSize);
            setFormat(0, ulm.capturedLength(1), bulletFmt);
        } else {
            // Inactive row: collapse raw `- ` / `* ` prefix so clean bullet dot overlay renders
            setFormat(0, ulm.capturedLength(1), hiddenTokenFormat());
        }
        applyInlineRules(text, active, m_basePixelSize);
        return;
    }
    static const QRegularExpression orderedListRe(QStringLiteral(R"(^(\s*\d+\.\s+))"));
    if (const auto olm = orderedListRe.match(text); olm.hasMatch()) {
        QTextCharFormat bulletFmt;
        bulletFmt.setForeground(m_accent);
        setPixelSize(bulletFmt, m_basePixelSize);
        setFormat(0, olm.capturedLength(1), bulletFmt);
    }

    applyInlineRules(text, active, m_basePixelSize);
}

void LiveMarkdownHighlighter::applyInlineRules(const QString &text, bool active, qreal px) {
    const QTextCharFormat tokFmt = active ? revealedTokenFormat(px) : hiddenTokenFormat();

    // Order matters: apply bold/italic/strikethrough/links FIRST, and inline code LAST
    // so backtick delimiters stay collapsed and code pill styling always wins when nested
    // inside **bold** or *italic* spans (e.g. `**Unlimited `● REC` (`[R]`):**`).

    // 1. Bold (**...** or __...__)
    static const QRegularExpression boldRe(QStringLiteral(R"((\*\*|__)(?=\S)(.+?)(?<=\S)\1)"));
    auto boldIt = boldRe.globalMatch(text);
    while (boldIt.hasNext()) {
        const auto m = boldIt.next();
        const int tokLen = m.capturedLength(1);
        QTextCharFormat bFmt = format(m.capturedStart(2));
        bFmt.setFontWeight(QFont::Bold);
        bFmt.setForeground(m_foreground);
        setPixelSize(bFmt, px);
        setFormat(m.capturedStart(1), tokLen, tokFmt);
        setFormat(m.capturedStart(2), m.capturedLength(2), bFmt);
        setFormat(m.capturedEnd(0) - tokLen, tokLen, tokFmt);
    }

    // 2. Italic (*...* or _..._) — avoid colliding with ** / __ or snake_case identifiers
    static const QRegularExpression italicRe(QStringLiteral(R"((?<!\*)\*(?!\*)([^\*\n]+?)(?<!\*)\*(?!\*)|(?<![\w_])_(?!_)([^_\n]+?)(?<!_)_(?![\w_]))"));
    auto italicIt = italicRe.globalMatch(text);
    while (italicIt.hasNext()) {
        const auto m = italicIt.next();
        const int innerGroup = m.capturedLength(1) > 0 ? 1 : 2;
        QTextCharFormat iFmt = format(m.capturedStart(innerGroup));
        iFmt.setFontItalic(true);
        iFmt.setForeground(m_foreground);
        setPixelSize(iFmt, px);
        setFormat(m.capturedStart(0), 1, tokFmt);
        setFormat(m.capturedStart(innerGroup), m.capturedLength(innerGroup), iFmt);
        setFormat(m.capturedEnd(0) - 1, 1, tokFmt);
    }

    // 3. Strikethrough (~~...~~)
    static const QRegularExpression strikeRe(QStringLiteral(R"((~~)(?=\S)(.+?)(?<=\S)(~~))"));
    auto strikeIt = strikeRe.globalMatch(text);
    while (strikeIt.hasNext()) {
        const auto m = strikeIt.next();
        QTextCharFormat sFmt;
        sFmt.setFontStrikeOut(true);
        sFmt.setForeground(m_muted);
        setPixelSize(sFmt, px);
        setFormat(m.capturedStart(1), 2, tokFmt);
        setFormat(m.capturedStart(2), m.capturedLength(2), sFmt);
        setFormat(m.capturedStart(3), 2, tokFmt);
    }

    // 4. Links ([label](url))
    static const QRegularExpression linkRe(QStringLiteral(R"((\[)([^\]]+)(\]\([^\)]+\)))"));
    auto linkIt = linkRe.globalMatch(text);
    while (linkIt.hasNext()) {
        const auto m = linkIt.next();
        setFormat(m.capturedStart(1), m.capturedLength(1), tokFmt);
        QTextCharFormat lFmt;
        lFmt.setForeground(m_accent);
        lFmt.setFontUnderline(true);
        setPixelSize(lFmt, px);
        setFormat(m.capturedStart(2), m.capturedLength(2), lFmt);
        setFormat(m.capturedStart(3), m.capturedLength(3), tokFmt);
    }

    // 5. Inline code (`...`) — applied LAST so nested backticks inside bold/italic stay hidden
    static const QRegularExpression codeRe(QStringLiteral(R"((`)([^`]+)(`))"));
    auto codeIt = codeRe.globalMatch(text);
    while (codeIt.hasNext()) {
        const auto m = codeIt.next();
        setFormat(m.capturedStart(1), m.capturedLength(1), tokFmt);
        QTextCharFormat cFmt = inlineCodeFormat(px);
        // Preserve bold weight if nested inside **...**
        if (format(m.capturedStart(2)).fontWeight() >= QFont::Bold)
            cFmt.setFontWeight(QFont::Bold);
        setFormat(m.capturedStart(2), m.capturedLength(2), cFmt);
        setFormat(m.capturedStart(3), m.capturedLength(3), tokFmt);
    }
}
