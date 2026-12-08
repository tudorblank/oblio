// SPDX-License-Identifier: GPL-3.0-or-later
#include "UserDirs.h"

#include <QDir>
#include <QFile>
#include <QStandardPaths>

using namespace Qt::StringLiterals;

namespace Oblio::Core {

UserDirs::UserDirs(QObject *parent)
    : QObject(parent)
    , m_desktop(readDesktop())
{
    const QString config = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    m_watcher.addPath(config);
    m_file = config + u"/user-dirs.dirs"_s;
    m_watcher.addPath(m_file);
    m_settle.setSingleShot(true);
    m_settle.setInterval(kSettleMs);
    connect(&m_settle, &QTimer::timeout, this, &UserDirs::update);
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, &m_settle, qOverload<>(&QTimer::start));
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, &m_settle, qOverload<>(&QTimer::start));
}

QString UserDirs::readDesktop()
{
    // Qt reads user-dirs.dirs again on every call
    QString path = QDir::cleanPath(QStandardPaths::writableLocation(QStandardPaths::DesktopLocation));
    return path == QDir::cleanPath(QDir::homePath()) ? QString() : path;
}

void UserDirs::update()
{
    // a file replaced by a rename drops out of the watch: watch the new one (once the old one has dropped out)
    if (!m_watcher.files().contains(m_file) && QFile::exists(m_file)) {
        m_watcher.addPath(m_file);
    }
    const QString desktop = readDesktop();
    if (desktop != m_desktop) {
        m_desktop = desktop;
        Q_EMIT desktopChanged();
    }
}

} // namespace Oblio::Core
