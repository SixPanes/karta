// Portal file picker pattern adapted from Omacut (MIT, David Heinemeier Hansson).
#include "portalfilepicker.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusReply>
#include <QFileInfo>
#include <QUrl>

namespace {

struct FilterRule {
    uint type;
    QString pattern;
};

struct PortalFilter {
    QString label;
    QList<FilterRule> rules;
};

const QDBusArgument &operator<<(QDBusArgument &arg, const FilterRule &rule) {
    arg.beginStructure();
    arg << rule.type << rule.pattern;
    arg.endStructure();
    return arg;
}

const QDBusArgument &operator>>(const QDBusArgument &arg, FilterRule &rule) {
    arg.beginStructure();
    arg >> rule.type >> rule.pattern;
    arg.endStructure();
    return arg;
}

const QDBusArgument &operator<<(QDBusArgument &arg, const PortalFilter &filter) {
    arg.beginStructure();
    arg << filter.label << filter.rules;
    arg.endStructure();
    return arg;
}

const QDBusArgument &operator>>(const QDBusArgument &arg, PortalFilter &filter) {
    arg.beginStructure();
    arg >> filter.label >> filter.rules;
    arg.endStructure();
    return arg;
}

void registerPortalTypes() {
    static bool registered = false;
    if (registered)
        return;
    qDBusRegisterMetaType<FilterRule>();
    qDBusRegisterMetaType<QList<FilterRule>>();
    qDBusRegisterMetaType<PortalFilter>();
    qDBusRegisterMetaType<QList<PortalFilter>>();
    registered = true;
}

QByteArray encodePortalFolder(const QString &dir) {
    if (dir.isEmpty())
        return {};
    QByteArray bytes = QFileInfo(dir).absoluteFilePath().toUtf8();
    bytes.append('\0');
    return bytes;
}

} // namespace

Q_DECLARE_METATYPE(FilterRule)
Q_DECLARE_METATYPE(PortalFilter)

PortalFilePicker::PortalFilePicker(QObject *parent) : FilePicker(parent) {
    registerPortalTypes();
}

void PortalFilePicker::openCanvas(const QString &title, const QString &startDir, Callback callback) {
    QVariantMap options;
    const QList<PortalFilter> filters{
        {tr("Obsidian Canvas"), {{0, "*.canvas"}}},
        {tr("All Files"), {{0, "*"}}},
    };
    options.insert("filters", QVariant::fromValue(filters));
    if (!startDir.isEmpty())
        options.insert("current_folder", encodePortalFolder(startDir));
    invoke("OpenFile", title, options, std::move(callback));
}

void PortalFilePicker::saveCanvas(const QString &title, const QString &startDir, const QString &suggestedName,
                                  Callback callback) {
    QVariantMap options;
    const QList<PortalFilter> filters{
        {tr("Obsidian Canvas"), {{0, "*.canvas"}}},
        {tr("All Files"), {{0, "*"}}},
    };
    options.insert("filters", QVariant::fromValue(filters));
    if (!suggestedName.isEmpty())
        options.insert("current_name", suggestedName);
    if (!startDir.isEmpty())
        options.insert("current_folder", encodePortalFolder(startDir));
    invoke("SaveFile", title, options, std::move(callback));
}

void PortalFilePicker::openAnyFile(const QString &title, const QString &startDir, Callback callback) {
    QVariantMap options;
    const QList<PortalFilter> filters{
        {tr("Markdown & Notes"), {{0, "*.md"}, {0, "*.txt"}, {0, "*.canvas"}}},
        {tr("Images"), {{0, "*.png"}, {0, "*.jpg"}, {0, "*.jpeg"}, {0, "*.webp"}, {0, "*.svg"}}},
        {tr("All Files"), {{0, "*"}}},
    };
    options.insert("filters", QVariant::fromValue(filters));
    if (!startDir.isEmpty())
        options.insert("current_folder", encodePortalFolder(startDir));
    invoke("OpenFile", title, options, std::move(callback));
}

void PortalFilePicker::invoke(const QString &method, const QString &title, const QVariantMap &options,
                              Callback callback) {
    auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        if (callback)
            callback({}, tr("D-Bus session bus is not available."));
        return;
    }

    QDBusInterface portal("org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop",
                          "org.freedesktop.portal.FileChooser", bus);
    if (!portal.isValid()) {
        if (callback)
            callback({}, tr("File chooser portal (xdg-desktop-portal) is not available."));
        return;
    }

    QDBusReply<QDBusObjectPath> reply = portal.call(method, QString(), title, options);
    if (!reply.isValid()) {
        if (callback)
            callback({}, tr("Portal request failed: %1").arg(reply.error().message()));
        return;
    }

    const QString requestPath = reply.value().path();
    if (requestPath.isEmpty()) {
        if (callback)
            callback({}, tr("Portal request returned an empty handle path."));
        return;
    }

    m_pendingCallbacks.insert(requestPath, std::move(callback));
    bus.connect("org.freedesktop.portal.Desktop", requestPath, "org.freedesktop.portal.Request", "Response",
                this, SLOT(onPortalResponse(uint,QVariantMap)));
}

void PortalFilePicker::onPortalResponse(uint response, const QVariantMap &results) {
    const QString requestPath = calledFromDBus() ? message().path() : QString();
    if (requestPath.isEmpty())
        return;

    QDBusConnection::sessionBus().disconnect("org.freedesktop.portal.Desktop", requestPath,
                                             "org.freedesktop.portal.Request", "Response", this,
                                             SLOT(onPortalResponse(uint,QVariantMap)));

    auto it = m_pendingCallbacks.find(requestPath);
    if (it == m_pendingCallbacks.end())
        return;
    auto cb = std::move(it.value());
    m_pendingCallbacks.erase(it);
    if (!cb)
        return;

    if (response != 0) {
        // Response 1 is user cancel; 2 is other failure.
        cb({}, {});
        return;
    }

    const QStringList uris = results.value("uris").toStringList();
    if (uris.isEmpty()) {
        cb({}, {});
        return;
    }

    const QUrl url(uris.first());
    cb(url.isLocalFile() ? url.toLocalFile() : uris.first(), {});
}
