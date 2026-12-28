#pragma once

#include "filepicker.h"

#include <QDBusContext>
#include <QDBusVariant>
#include <QHash>
#include <QList>
#include <QPair>

// Opens and saves files through org.freedesktop.portal.FileChooser over D-Bus
// (following Omacut's portal file picker pattern).
class PortalFilePicker : public FilePicker, protected QDBusContext {
    Q_OBJECT

public:
    explicit PortalFilePicker(QObject *parent = nullptr);

    void openCanvas(const QString &title, const QString &startDir, Callback callback) override;
    void saveCanvas(const QString &title, const QString &startDir, const QString &suggestedName,
                    Callback callback) override;
    void openAnyFile(const QString &title, const QString &startDir, Callback callback) override;

private slots:
    void onPortalResponse(uint response, const QVariantMap &results);

private:
    void invoke(const QString &method, const QString &title, const QVariantMap &options, Callback callback);

    QHash<QString, Callback> m_pendingCallbacks;
};
