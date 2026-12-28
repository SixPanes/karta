#pragma once

#include <QColor>
#include <QQuickTextDocument>
#include <QSyntaxHighlighter>

class LiveMarkdownHighlighter : public QSyntaxHighlighter {
    Q_OBJECT
    Q_PROPERTY(QQuickTextDocument *document READ quickDocument WRITE setQuickDocument NOTIFY documentChanged)
    Q_PROPERTY(int cursorBlock READ cursorBlock WRITE setCursorBlock NOTIFY cursorBlockChanged)
    Q_PROPERTY(int selectionStartBlock READ selectionStartBlock WRITE setSelectionStartBlock NOTIFY selectionChanged)
    Q_PROPERTY(int selectionEndBlock READ selectionEndBlock WRITE setSelectionEndBlock NOTIFY selectionChanged)
    Q_PROPERTY(QColor foreground READ foreground WRITE setForeground NOTIFY styleChanged)
    Q_PROPERTY(QColor muted READ muted WRITE setMuted NOTIFY styleChanged)
    Q_PROPERTY(QColor accent READ accent WRITE setAccent NOTIFY styleChanged)
    Q_PROPERTY(QColor codeBackground READ codeBackground WRITE setCodeBackground NOTIFY styleChanged)
    Q_PROPERTY(QColor codeForeground READ codeForeground WRITE setCodeForeground NOTIFY styleChanged)
    Q_PROPERTY(qreal basePixelSize READ basePixelSize WRITE setBasePixelSize NOTIFY styleChanged)

public:
    explicit LiveMarkdownHighlighter(QObject *parent = nullptr);

    QQuickTextDocument *quickDocument() const { return m_quickDoc; }
    void setQuickDocument(QQuickTextDocument *doc);

    int cursorBlock() const { return m_cursorBlock; }
    void setCursorBlock(int block);

    int selectionStartBlock() const { return m_selectionStartBlock; }
    void setSelectionStartBlock(int block);

    int selectionEndBlock() const { return m_selectionEndBlock; }
    void setSelectionEndBlock(int block);

    QColor foreground() const { return m_foreground; }
    void setForeground(const QColor &c);

    QColor muted() const { return m_muted; }
    void setMuted(const QColor &c);

    QColor accent() const { return m_accent; }
    void setAccent(const QColor &c);

    QColor codeBackground() const { return m_codeBackground; }
    void setCodeBackground(const QColor &c);

    QColor codeForeground() const { return m_codeForeground; }
    void setCodeForeground(const QColor &c);

    qreal basePixelSize() const { return m_basePixelSize; }
    void setBasePixelSize(qreal px);

    bool isBlockActive(int blockNumber) const;

    // For tests & diagnostics: tracks how many times rehighlightBlock() ran on cursor/selection changes
    int partialRehighlightCount() const { return m_partialRehighlightCount; }

signals:
    void documentChanged();
    void cursorBlockChanged();
    void selectionChanged();
    void styleChanged();

protected:
    void highlightBlock(const QString &text) override;

private:
    void rehighlightBlockIfValid(int blockNumber);
    void rehighlightSelectionDelta(int oldCursor, int oldStart, int oldEnd,
                                   int newCursor, int newStart, int newEnd);
    QTextCharFormat hiddenTokenFormat() const;
    QTextCharFormat revealedTokenFormat(qreal pixelSize = -1.0) const;
    QTextCharFormat inlineCodeFormat(qreal pixelSize = -1.0) const;
    void applyInlineRules(const QString &text, bool active, qreal headingPx);

    QQuickTextDocument *m_quickDoc = nullptr;
    int m_cursorBlock = -1;
    int m_selectionStartBlock = -1;
    int m_selectionEndBlock = -1;
    int m_partialRehighlightCount = 0;

    QColor m_foreground{"#e8e8ee"};
    QColor m_muted{"#8a8a98"};
    QColor m_accent{"#81a1c1"};
    QColor m_codeBackground{255, 255, 255, 23};
    QColor m_codeForeground{"#e8e8ee"};
    qreal m_basePixelSize = 16.0;
};
