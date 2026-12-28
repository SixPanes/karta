#pragma once

#include <QColor>
#include <QFileSystemWatcher>
#include <QHash>
#include <QLocalSocket>
#include <QObject>
#include <QProcess>
#include <QTimer>
#include <QVariantMap>

class Theme : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString accent READ accent NOTIFY changed)
    Q_PROPERTY(QString accentForeground READ accentForeground NOTIFY changed)
    Q_PROPERTY(int radius READ radius NOTIFY changed)
    Q_PROPERTY(bool light READ light NOTIFY changed)
    Q_PROPERTY(QColor background READ background NOTIFY changed)
    Q_PROPERTY(QColor foreground READ foreground NOTIFY changed)
    Q_PROPERTY(QColor canvasBackground READ canvasBackground NOTIFY changed)
    Q_PROPERTY(QColor barBackground READ barBackground NOTIFY changed)
    Q_PROPERTY(QColor surface READ surface NOTIFY changed)
    Q_PROPERTY(QColor groupSurface READ groupSurface NOTIFY changed)
    Q_PROPERTY(QColor surfaceElevated READ surfaceElevated NOTIFY changed)
    Q_PROPERTY(QColor surfaceBorder READ surfaceBorder NOTIFY changed)
    Q_PROPERTY(QColor mutedForeground READ mutedForeground NOTIFY changed)
    Q_PROPERTY(QColor gridDot READ gridDot NOTIFY changed)
    Q_PROPERTY(QColor edgeStroke READ edgeStroke NOTIFY changed)
    Q_PROPERTY(QColor dangerBackground READ dangerBackground NOTIFY changed)
    Q_PROPERTY(QColor dangerForeground READ dangerForeground NOTIFY changed)
    Q_PROPERTY(QString codeBackgroundCss READ codeBackgroundCss NOTIFY changed)
    Q_PROPERTY(QColor codeForeground READ codeForeground NOTIFY changed)
    Q_PROPERTY(QColor selectionBackground READ selectionBackground NOTIFY changed)
    Q_PROPERTY(QColor selectionForeground READ selectionForeground NOTIFY changed)
    Q_PROPERTY(QVariantMap colors READ colors NOTIFY changed)

public:
    explicit Theme(const QString &currentDirectory = {}, QObject *parent = nullptr,
                   const QString &hyprctl = {}, const QString &hyprlandEvents = {});
    ~Theme() override;

    QString accent() const;
    QString accentForeground() const;
    int radius() const { return m_radius; }
    bool light() const { return m_light; }

    QColor background() const { return color("background"); }
    QColor foreground() const { return color("foreground"); }
    QColor canvasBackground() const;
    QColor barBackground() const;
    QColor surface() const;
    QColor groupSurface() const;
    QColor surfaceElevated() const;
    QColor surfaceBorder() const;
    QColor mutedForeground() const;
    QColor gridDot() const;
    QColor edgeStroke() const;
    QColor dangerBackground() const;
    QColor dangerForeground() const;
    QString codeBackgroundCss() const;
    QColor codeForeground() const;
    QColor selectionBackground() const;
    QColor selectionForeground() const;
    QVariantMap colors() const;

    Q_INVOKABLE QColor contrastForeground(const QColor &bg) const;
    Q_INVOKABLE QColor tintedCardSurface(const QColor &tint) const;
    Q_INVOKABLE QColor resolveNodeColor(const QString &colorValue) const;

    struct Palette {
        QHash<QString, QColor> colors;
        bool light = false;
    };
    static Palette readThemeColors(const QString &path);
    static QString readAccent(const QString &path);

signals:
    void changed();

private:
    QColor color(const QString &key) const;
    void reload();
    void refreshRounding();

    QString m_directory;
    QHash<QString, QColor> m_colors;
    bool m_light = false;
    QFileSystemWatcher m_watcher;
    QTimer m_debounce;
    QString m_hyprctl;
    int m_radius = 0;
    bool m_roundingAgain = false;
    QProcess m_roundingProcess;
    QTimer m_roundingTimeout;
    QLocalSocket m_events;
    QTimer m_reconnect;
};
