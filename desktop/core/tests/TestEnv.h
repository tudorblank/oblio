// SPDX-License-Identifier: GPL-3.0-or-later
// Shared by the files tests: GIO without GVfs (no session bus, nothing written to the user's metadata), and the user's
// folders (trash, config) inside one temporary home, set before anything reads them (GLib caches them).
#pragma once

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <cstdio>

namespace TestEnv {

inline QTemporaryDir &home()
{
    static QTemporaryDir dir;
    return dir;
}

inline void setUp()
{
    const QByteArray h = QFile::encodeName(home().path());
    qputenv("GIO_USE_VFS", "local");
    qputenv("GIO_USE_VOLUME_MONITOR", "unix");
    qputenv("GSETTINGS_BACKEND", "memory");
    qputenv("HOME", h);
    qputenv("XDG_DATA_HOME", h + "/.local/share");
    qputenv("XDG_CONFIG_HOME", h + "/.config");
    qputenv("XDG_CACHE_HOME", h + "/.cache");
    QDir(home().path()).mkpath(QStringLiteral(".local/share"));
    QDir(home().path()).mkpath(QStringLiteral(".config"));
}

// writes a file whose name is raw bytes (any but '/' and NUL)
inline bool writeRaw(const QString &dir, const QByteArray &name, const QByteArray &contents = "x")
{
    const QByteArray path = QFile::encodeName(dir) + '/' + name;
    FILE *file = std::fopen(path.constData(), "wb");
    if (file == nullptr) {
        return false;
    }
    const bool ok = std::fwrite(contents.constData(), 1, static_cast<size_t>(contents.size()), file)
        == static_cast<size_t>(contents.size());
    return std::fclose(file) == 0 && ok;
}

} // namespace TestEnv
