#pragma once
#include <QString>
#ifdef Q_OS_WIN
#include <QCoreApplication>
#include <QFileInfo>
#include <QStandardPaths>
#endif

inline QString mediaTool(const QString &name)
{
#ifdef Q_OS_WIN
    const QString bundled = QCoreApplication::applicationDirPath() + "/media/" + name + ".exe";
    if (QFileInfo(bundled).isFile())
        return bundled;
    // Resolve a development install explicitly. Never start a bare executable
    // name from a working directory that may belong to an opened video.
    const auto installed = QStandardPaths::findExecutable(name + ".exe");
    return installed.isEmpty() ? bundled : installed;
#else
    return name;
#endif
}
