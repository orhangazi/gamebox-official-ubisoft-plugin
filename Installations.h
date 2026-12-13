#pragma once
#include <QDir>
#include <QSettings>
#include <QRegularExpression>
#include <QVariantList>
#include <QSet>

namespace Ubisoft {
inline bool productId(const QString &id) {
    static const QRegularExpression numeric("^[1-9][0-9]{0,9}$");
    return numeric.match(id).hasMatch();
}

inline QString ubisoftInstallPath(const QString &id) {
    if (!productId(id)) return {};
    for (const auto view : {QSettings::Registry32Format,QSettings::Registry64Format}) {
        const QSettings game("HKEY_LOCAL_MACHINE\\SOFTWARE\\Ubisoft\\Launcher\\Installs\\"+id,view);
        const auto path=QDir::fromNativeSeparators(game.value("InstallDir").toString());
        if (!QDir::isAbsolutePath(path) || !QFileInfo(path).isDir()) continue;
        if (QFileInfo(QDir(path).filePath("uplay_download.state")).exists()) continue;
        return QDir::cleanPath(path);
    }
    return {};
}

inline QVariantList scan() {
    QVariantList games;
    QSet<QString> seen;
    for (const auto view : {QSettings::Registry32Format,QSettings::Registry64Format}) {
        const QSettings installs("HKEY_LOCAL_MACHINE\\SOFTWARE\\Ubisoft\\Launcher\\Installs",view);
        for (const QString &id : installs.childGroups()) {
            if (seen.contains(id)) continue;
            const auto path=ubisoftInstallPath(id);
            if (path.isEmpty()) continue;
            const QSettings program("HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Uplay Install "+id,view);
            const auto name=program.value("DisplayName",QFileInfo(path).fileName()).toString();
            games.append(QVariantMap{{"app_id",id},{"name",name},{"installed_path",path}});
            seen.insert(id);
        }
    }
    return games;
}
}
