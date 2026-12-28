// Theme watching follows Omacut (MIT, David Heinemeier Hansson).
#include "theme.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStandardPaths>
#include <algorithm>
#include <cmath>

namespace {

const QHash<QString, QColor> &fallbackColors() {
    static const QHash<QString, QColor> colors{
        {"accent", QColor("#FFD60A")},
        {"background", QColor("#0e0e10")},
        {"foreground", QColor("#e8e8ee")},
        {"selection", QColor("#3a3a40")},
        {"muted", QColor("#6c6c78")},
        {"red", QColor("#fb464c")},
        {"green", QColor("#44cf6e")},
        {"yellow", QColor("#e0de71")},
        {"orange", QColor("#e9973f")},
        {"blue", QColor("#7aa2f7")},
        {"magenta", QColor("#a882ff")},
        {"cyan", QColor("#53dfdd")},
    };
    return colors;
}

const QList<QStringList> &aliases() {
    static const QList<QStringList> list{
        {"background", "bg", "color0"},
        {"foreground", "fg", "color7"},
        {"red", "color1"},
        {"green", "color2"},
        {"yellow", "color3"},
        {"blue", "color4"},
        {"magenta", "color5", "purple"},
        {"cyan", "color6"},
        {"muted", "color8", "dark_foreground"},
        {"selection", "selection_background", "color8", "background"},
        {"orange", "yellow"},
    };
    return list;
}

double luminance(const QColor &c) {
    auto linear = [](double v) { return v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4); };
    return .2126 * linear(c.redF()) + .7152 * linear(c.greenF()) + .0722 * linear(c.blueF());
}

QColor blendColors(const QColor &a, const QColor &b, double t) {
    const double u = 1.0 - t;
    return QColor::fromRgbF(
        std::clamp(a.redF() * u + b.redF() * t, 0.0, 1.0),
        std::clamp(a.greenF() * u + b.greenF() * t, 0.0, 1.0),
        std::clamp(a.blueF() * u + b.blueF() * t, 0.0, 1.0),
        1.0);
}

} // namespace

Theme::Theme(const QString &directory, QObject *parent, const QString &hyprctl, const QString &hyprlandEvents)
    : QObject(parent),
      m_directory(directory.isEmpty() ? QDir::homePath() + "/.local/state/omarchy/current" : directory) {
    m_colors = fallbackColors();

    m_debounce.setSingleShot(true);
    m_debounce.setInterval(80);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this] { m_debounce.start(); });
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, [this] { m_debounce.start(); });
    connect(&m_debounce, &QTimer::timeout, this, &Theme::reload);

    const bool hyprland = directory.isEmpty() && !qEnvironmentVariableIsEmpty("HYPRLAND_INSTANCE_SIGNATURE");
    m_hyprctl = !hyprctl.isEmpty() ? hyprctl : hyprland ? QStandardPaths::findExecutable("hyprctl") : QString();
    m_roundingTimeout.setSingleShot(true);
    m_roundingTimeout.setInterval(500);
    connect(&m_roundingTimeout, &QTimer::timeout, &m_roundingProcess, &QProcess::kill);
    connect(&m_roundingProcess, &QProcess::errorOccurred, this, [this] { m_roundingTimeout.stop(); });
    connect(&m_roundingProcess, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        m_roundingTimeout.stop();
        const auto value = QJsonDocument::fromJson(m_roundingProcess.readAllStandardOutput()).object().value("int");
        if (code == 0 && status == QProcess::NormalExit && value.isDouble() && value.toInt(-1) >= 0
            && value.toInt() != m_radius) {
            m_radius = value.toInt();
            emit changed();
        }
        if (m_roundingAgain) {
            m_roundingAgain = false;
            refreshRounding();
        }
    });

    const QString events = !hyprlandEvents.isEmpty() ? hyprlandEvents
                         : hyprland ? qEnvironmentVariable("XDG_RUNTIME_DIR") + "/hypr/"
                                          + qEnvironmentVariable("HYPRLAND_INSTANCE_SIGNATURE") + "/.socket2.sock"
                                    : QString();
    connect(&m_events, &QLocalSocket::readyRead, this, [this] {
        while (m_events.canReadLine()) {
            if (m_events.readLine().startsWith("configreloaded>>"))
                refreshRounding();
        }
    });
    connect(&m_events, &QLocalSocket::connected, this, [this] {
        m_reconnect.setInterval(1000);
        refreshRounding();
    });
    m_reconnect.setSingleShot(true);
    m_reconnect.setInterval(1000);
    connect(&m_events, &QLocalSocket::disconnected, &m_reconnect, qOverload<>(&QTimer::start));
    connect(&m_events, &QLocalSocket::errorOccurred, &m_reconnect, qOverload<>(&QTimer::start));
    connect(&m_reconnect, &QTimer::timeout, this, [this, events] {
        m_reconnect.setInterval(std::min(m_reconnect.interval() * 2, 60000));
        m_events.abort();
        m_events.connectToServer(events, QIODevice::ReadOnly);
    });
    if (!events.isEmpty())
        m_events.connectToServer(events, QIODevice::ReadOnly);

    refreshRounding();
    reload();
}

Theme::~Theme() {
    m_events.disconnect();
    m_roundingProcess.disconnect();
    if (m_roundingProcess.state() != QProcess::NotRunning) {
        m_roundingProcess.kill();
        m_roundingProcess.waitForFinished(1000);
    }
}

void Theme::refreshRounding() {
    if (m_hyprctl.isEmpty())
        return;
    if (m_roundingProcess.state() != QProcess::NotRunning) {
        m_roundingAgain = true;
        return;
    }
    m_roundingProcess.start(m_hyprctl, {"-j", "getoption", "decoration:rounding"});
    m_roundingTimeout.start();
}

QColor Theme::color(const QString &key) const {
    return m_colors.value(key, fallbackColors().value(key));
}

QString Theme::accent() const {
    return color("accent").name(QColor::HexRgb).toUpper();
}

QString Theme::accentForeground() const {
    return luminance(color("accent")) > .179 ? QStringLiteral("black") : QStringLiteral("white");
}

QColor Theme::canvasBackground() const {
    if (m_colors.contains("darker_background"))
        return m_colors.value("darker_background");
    const QColor bg = background();
    if (m_light)
        return bg;
    return blendColors(bg, QColor("#000000"), 0.25);
}

QColor Theme::barBackground() const {
    if (m_colors.contains("dark_background"))
        return m_colors.value("dark_background");
    const QColor bg = background();
    if (m_light)
        return blendColors(bg, foreground(), 0.04);
    return blendColors(bg, QColor("#000000"), 0.14);
}

QColor Theme::surface() const {
    const QColor bg = background();
    if (m_light)
        return blendColors(bg, QColor("#ffffff"), 0.72);
    if (m_colors.contains("dark_background"))
        return blendColors(m_colors.value("dark_background"), bg, 0.38);
    return blendColors(bg, QColor("#ffffff"), 0.045);
}

QColor Theme::groupSurface() const {
    return blendColors(canvasBackground(), foreground(), m_light ? 0.045 : 0.065);
}

QColor Theme::surfaceElevated() const {
    const QColor bg = background();
    if (m_light)
        return blendColors(bg, QColor("#ffffff"), 0.85);
    if (m_colors.contains("lighter_background"))
        return blendColors(bg, m_colors.value("lighter_background"), 0.52);
    return blendColors(bg, QColor("#ffffff"), 0.085);
}

QColor Theme::surfaceBorder() const {
    const QColor bg = background();
    const QColor fg = foreground();
    return blendColors(bg, fg, m_light ? 0.14 : 0.15);
}

QColor Theme::mutedForeground() const {
    if (m_colors.contains("dark_foreground") && !m_light)
        return m_colors.value("dark_foreground");
    return blendColors(background(), foreground(), 0.56);
}

QColor Theme::gridDot() const {
    return blendColors(canvasBackground(), foreground(), m_light ? 0.16 : 0.13);
}

QColor Theme::edgeStroke() const {
    return blendColors(canvasBackground(), foreground(), m_light ? 0.34 : 0.32);
}

QColor Theme::dangerBackground() const {
    const QColor red = color("red");
    return blendColors(canvasBackground(), red, m_light ? 0.16 : 0.24);
}

QColor Theme::dangerForeground() const {
    const QColor red = color("red");
    return blendColors(red, foreground(), m_light ? 0.15 : 0.45);
}

QString Theme::codeBackgroundCss() const {
    return m_light ? QStringLiteral("rgba(0, 0, 0, 0.06)") : QStringLiteral("rgba(255, 255, 255, 0.09)");
}

QColor Theme::codeForeground() const {
    return foreground();
}

QColor Theme::selectionBackground() const {
    QColor fg = foreground();
    fg.setAlphaF(1.0);
    return fg;
}

QColor Theme::selectionForeground() const {
    return canvasBackground();
}

QVariantMap Theme::colors() const {
    QVariantMap out;
    for (auto it = m_colors.cbegin(); it != m_colors.cend(); ++it)
        out.insert(it.key(), it.value());
    return out;
}

QColor Theme::contrastForeground(const QColor &bg) const {
    return luminance(bg) > .179 ? QColor("#111114") : QColor("#f6f6fa");
}

QColor Theme::tintedCardSurface(const QColor &tint) const {
    if (!tint.isValid())
        return surface();
    return blendColors(surface(), tint, m_light ? 0.09 : 0.11);
}

QColor Theme::resolveNodeColor(const QString &colorValue) const {
    if (colorValue == "1") return color("red");
    if (colorValue == "2") return color("orange");
    if (colorValue == "3") return color("yellow");
    if (colorValue == "4") return color("green");
    if (colorValue == "5") return color("cyan");
    if (colorValue == "6") return color("magenta");
    if (colorValue.startsWith('#')) {
        const QColor c(colorValue);
        if (c.isValid())
            return c;
    }
    return {};
}

Theme::Palette Theme::readThemeColors(const QString &path) {
    Palette palette;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return palette;

    static const QRegularExpression entry(
        R"re(^\s*([a-z0-9_]+)\s*=\s*(["']?)(#[0-9a-fA-F]{6}|light|dark)\2\s*(#.*)?$)re");
    QHash<QString, QString> modes;
    while (!file.atEnd()) {
        const auto match = entry.match(QString::fromUtf8(file.readLine()).trimmed());
        if (!match.hasMatch())
            continue;
        const QString key = match.captured(1);
        const QString value = match.captured(3);
        if (value.startsWith('#'))
            palette.colors.insert(key, QColor(value));
        else
            modes.insert(key, value);
    }

    for (const QStringList &chain : aliases()) {
        if (palette.colors.contains(chain.first()))
            continue;
        for (int i = 1; i < chain.size(); ++i) {
            if (palette.colors.contains(chain.at(i))) {
                palette.colors.insert(chain.first(), palette.colors.value(chain.at(i)));
                break;
            }
        }
    }

    const QFileInfo info(path);
    if (modes.contains("mode"))
        palette.light = (modes.value("mode") == "light");
    else if (QFileInfo::exists(info.absolutePath() + "/light.mode"))
        palette.light = true;
    else if (palette.colors.contains("background"))
        palette.light = luminance(palette.colors.value("background")) > 0.5;

    return palette;
}

QString Theme::readAccent(const QString &path) {
    const Palette p = readThemeColors(path);
    if (p.colors.contains("accent"))
        return p.colors.value("accent").name(QColor::HexRgb).toUpper();
    return QStringLiteral("#FFD60A");
}

void Theme::reload() {
    refreshRounding();
    const auto paths = m_watcher.files() + m_watcher.directories();
    if (!paths.isEmpty())
        m_watcher.removePaths(paths);

    QString ancestor = m_directory;
    while (!QFileInfo::exists(ancestor) && ancestor != "/")
        ancestor = QFileInfo(ancestor).absolutePath();
    QStringList candidates{ancestor, QFileInfo(ancestor).absolutePath(), m_directory,
                           m_directory + "/theme", m_directory + "/theme/colors.toml"};
    candidates.removeDuplicates();
    for (const auto &path : candidates)
        if (QFileInfo::exists(path))
            m_watcher.addPath(path);

    const Palette parsed = readThemeColors(m_directory + "/theme/colors.toml");
    QHash<QString, QColor> merged = fallbackColors();
    for (auto it = parsed.colors.cbegin(); it != parsed.colors.cend(); ++it)
        merged.insert(it.key(), it.value());

    if (merged != m_colors || parsed.light != m_light) {
        m_colors = merged;
        m_light = parsed.light;
        emit changed();
    }
}
