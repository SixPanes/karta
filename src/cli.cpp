#include "cli.h"
#include "canvasdocument.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <cstdio>

namespace {

void printOut(const QByteArray &bytes) {
    std::fwrite(bytes.constData(), 1, static_cast<size_t>(bytes.size()), stdout);
    std::fputc('\n', stdout);
}

void printErr(const QString &msg) {
    const QByteArray utf8 = msg.toUtf8();
    std::fwrite(utf8.constData(), 1, static_cast<size_t>(utf8.size()), stderr);
    std::fputc('\n', stderr);
}

int cmdCheck(const QString &path, bool jsonOut) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (jsonOut) {
            QJsonObject obj{{"valid", false}, {"errors", QJsonArray{f.errorString()}}};
            printOut(QJsonDocument(obj).toJson(QJsonDocument::Compact));
        }
        printErr(QString("karta check: cannot open %1: %2").arg(path, f.errorString()));
        return 1;
    }
    const ValidationResult res = CanvasDocument::validate(f.readAll());
    if (jsonOut) {
        QJsonObject obj{
            {"valid", res.valid},
            {"nodes", res.nodeCount},
            {"edges", res.edgeCount},
            {"errors", QJsonArray::fromStringList(res.errors)},
        };
        printOut(QJsonDocument(obj).toJson(QJsonDocument::Compact));
    } else if (res.valid) {
        printOut(QString("OK (%1 nodes, %2 edges)").arg(res.nodeCount).arg(res.edgeCount).toUtf8());
    }
    if (!res.valid) {
        for (const QString &err : res.errors)
            printErr(err);
        return 1;
    }
    return 0;
}

int cmdStats(const QString &path, bool jsonOut) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        printErr(QString("karta stats: cannot open %1: %2").arg(path, f.errorString()));
        return 1;
    }
    const QByteArray data = f.readAll();
    const ValidationResult res = CanvasDocument::validate(data);
    if (!res.valid) {
        for (const QString &err : res.errors)
            printErr(err);
        return 1;
    }
    const QJsonObject s = CanvasDocument::stats(data);
    if (jsonOut) {
        printOut(QJsonDocument(s).toJson(QJsonDocument::Compact));
    } else {
        printOut(QString("nodes: %1 (text: %2, file: %3, link: %4, group: %5), edges: %6")
                     .arg(s.value("nodes").toInt())
                     .arg(s.value("text").toInt())
                     .arg(s.value("file").toInt())
                     .arg(s.value("link").toInt())
                     .arg(s.value("group").toInt())
                     .arg(s.value("edges").toInt())
                     .toUtf8());
    }
    return 0;
}

int cmdCreate(const QString &path, bool jsonOut) {
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
        if (QFileInfo::exists(path))
            printErr(QString("karta create: file already exists: %1").arg(path));
        else
            printErr(QString("karta create: cannot write %1: %2").arg(path, f.errorString()));
        return 1;
    }
    const QByteArray empty = CanvasDocument::toJson(CanvasSnapshot{});
    if (f.write(empty) != empty.size() || !f.flush()) {
        f.close();
        QFile::remove(path);
        printErr(QString("karta create: write failed for %1").arg(path));
        return 1;
    }
    f.close();
    if (jsonOut) {
        printOut(QJsonDocument(QJsonObject{{"created", path}}).toJson(QJsonDocument::Compact));
    } else {
        printOut(QString("Created %1").arg(path).toUtf8());
    }
    return 0;
}

} // namespace

namespace Cli {

bool handle(int argc, char *argv[], int *exitCode, QString *fileToOpen) {
    QStringList args;
    for (int i = 1; i < argc; ++i)
        args << QString::fromLocal8Bit(argv[i]);

    if (args.isEmpty())
        return false;

    const QString cmd = args.first();
    if (cmd == "open") {
        if (args.size() > 1 && fileToOpen)
            *fileToOpen = args.at(1);
        return false;
    }

    if (cmd == "--help" || cmd == "-h" || cmd == "help") {
        printOut("Usage:\n"
                 "  karta [open] [file.canvas]\n"
                 "  karta check <file.canvas> [--json]\n"
                 "  karta stats <file.canvas> [--json]\n"
                 "  karta create <file.canvas> [--json]\n"
                 "  karta --skill\n"
                 "  karta <read|get|add|update|link|unlink|group|tidy|move|remove|undo> [args...]");
        *exitCode = 0;
        return true;
    }

    if (cmd == "--version" || cmd == "-V") {
        printOut("karta 0.1.0");
        *exitCode = 0;
        return true;
    }

    if (cmd == "check" || cmd == "stats" || cmd == "create") {
        bool showHelp = false;
        bool unknownFlag = false;
        QString badFlag;
        bool localJson = false;
        QStringList localPositional;
        for (int i = 1; i < args.size(); ++i) {
            const QString &a = args.at(i);
            if (a == "--help" || a == "-h") {
                showHelp = true;
            } else if (a == "--json") {
                localJson = true;
            } else if (a.startsWith('-')) {
                unknownFlag = true;
                badFlag = a;
            } else {
                localPositional << a;
            }
        }
        if (showHelp) {
            if (cmd == "check")
                printOut("Usage: karta check <file.canvas> [--json]");
            else if (cmd == "stats")
                printOut("Usage: karta stats <file.canvas> [--json]");
            else
                printOut("Usage: karta create <file.canvas> [--json]");
            *exitCode = 0;
            return true;
        }
        if (unknownFlag) {
            printErr(QString("karta %1: unknown option: %2").arg(cmd, badFlag));
            *exitCode = 2;
            return true;
        }
        if (localPositional.isEmpty()) {
            printErr(QString("karta %1: missing file path").arg(cmd));
            *exitCode = 2;
            return true;
        }
        if (localPositional.size() > 1) {
            printErr(QString("karta %1: unexpected extra argument: %2").arg(cmd, localPositional.at(1)));
            *exitCode = 2;
            return true;
        }
        qputenv("QT_QPA_PLATFORM", "offscreen");
        QCoreApplication app(argc, argv);
        const QString target = localPositional.first();
        if (cmd == "check") *exitCode = cmdCheck(target, localJson);
        else if (cmd == "stats") *exitCode = cmdStats(target, localJson);
        else *exitCode = cmdCreate(target, localJson);
        return true;
    }

    // Treat a single non-flag argument as a file path to open in the GUI.
    if (!cmd.startsWith('-')) {
        if (fileToOpen)
            *fileToOpen = cmd;
        return false;
    }

    printErr(QString("Unknown option: %1").arg(cmd));
    *exitCode = 1;
    return true;
}

} // namespace Cli
