#pragma once

#include <QObject>
#include <QString>
#include <functional>

// Abstract file picker so production uses xdg-desktop-portal and tests can
// inject a deterministic fake without touching D-Bus.
class FilePicker : public QObject {
    Q_OBJECT

public:
    using Callback = std::function<void(const QString &path, const QString &error)>;

    explicit FilePicker(QObject *parent = nullptr) : QObject(parent) {}
    ~FilePicker() override = default;

    virtual void openCanvas(const QString &title, const QString &startDir, Callback callback) = 0;
    virtual void saveCanvas(const QString &title, const QString &startDir, const QString &suggestedName,
                            Callback callback) = 0;
    virtual void openAnyFile(const QString &title, const QString &startDir, Callback callback) = 0;
};
