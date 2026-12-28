#pragma once

#include <QObject>
#include <QQuickTextDocument>
#include <QString>
#include <QTextDocument>
#include <QVariantMap>

class MarkdownBlockOps : public QObject {
    Q_OBJECT

public:
    explicit MarkdownBlockOps(QObject *parent = nullptr);

    Q_INVOKABLE QVariantMap blockRangeAtLine(const QString &text, int line) const;
    Q_INVOKABLE int moveBlockRange(QQuickTextDocument *doc, int srcStartLine, int srcEndLine, int targetLine) const;
    int moveBlockRange(QTextDocument *doc, int srcStartLine, int srcEndLine, int targetLine) const;

    Q_INVOKABLE void applyDocumentLayout(QQuickTextDocument *doc, qreal lineHeightPercent = 152.0,
                                         qreal paragraphSpacing = 6.0, qreal headingSpacing = 8.0) const;
    void applyDocumentLayout(QTextDocument *doc, qreal lineHeightPercent = 152.0,
                             qreal paragraphSpacing = 6.0, qreal headingSpacing = 8.0) const;

    Q_INVOKABLE int handleSmartEnter(QQuickTextDocument *doc, int cursorPos) const;
    int handleSmartEnter(QTextDocument *doc, int cursorPos) const;

    Q_INVOKABLE QVariantMap indentSelection(QQuickTextDocument *doc, int selStart, int selEnd, bool outdent) const;
    QVariantMap indentSelection(QTextDocument *doc, int selStart, int selEnd, bool outdent) const;

    Q_INVOKABLE bool toggleCheckboxAtLine(QQuickTextDocument *doc, int line) const;
    bool toggleCheckboxAtLine(QTextDocument *doc, int line) const;
};
