// SPDX-License-Identifier: GPL-3.0-or-later
// UserDirs (QML singleton): the user's Desktop folder, from the XDG user dirs (user-dirs.dirs, read by Qt), followed
// when that file changes.
// Owns: a QFileSystemWatcher on the config folder and on user-dirs.dirs (tools replace it by renaming).
// Exposes: desktop ("" when it points at home itself: no Desktop folder).
// Fails: an unreadable or missing user-dirs.dirs gives Qt's default (~/Desktop).
// Reload: a new engine makes a new one.
#pragma once

#include <QFileSystemWatcher>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

namespace Oblio::Core {

class UserDirs : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QString desktop READ desktop NOTIFY desktopChanged FINAL)

public:
    explicit UserDirs(QObject *parent = nullptr);

    [[nodiscard]] QString desktop() const { return m_desktop; }
    // what the Desktop folder is now ("" for none)
    [[nodiscard]] static QString readDesktop();

Q_SIGNALS:
    void desktopChanged();

private:
    void update();

    // a file written in place is read once the writing settles (a read mid-write sees half of it)
    static constexpr int kSettleMs = 100;
    QFileSystemWatcher m_watcher;
    QTimer m_settle;
    QString m_file;
    QString m_desktop;
};

} // namespace Oblio::Core
