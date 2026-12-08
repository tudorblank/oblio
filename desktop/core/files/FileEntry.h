// SPDX-License-Identifier: GPL-3.0-or-later
// FileEntry: what the desktop shows of one file, read with one GIO query (the attributes Files reads), and what a
// launcher (.desktop) says about itself (GKeyFile with GLib's locale rules, validity from GDesktopAppInfo).
// Owns: nothing (values). Reading blocks (file system, GVfs metadata over D-Bus): call it off the GUI thread.
// Fails: read() gives no entry when the file is gone; a launcher that can't be read or isn't valid has kind None
// (it shows as a plain file).
#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <gio/gio.h>

#include <optional>

namespace Oblio::Core {

struct Launcher {
    enum class Kind { None, App, Link };
    Kind kind = Kind::None;
    QString name;       // in the user's language when it has one
    QString nameKey;    // the key that name came from: Name or Name[xx]
    QString icon;       // a theme name or an absolute path
    QString url;        // Type=Link
    bool takesFiles = false; // Exec has %f %F %u %U (without one GLib adds the files anyway and most apps refuse)
    bool operator==(const Launcher &) const = default;
};

struct FileEntry {
    QByteArray rawName; // the name's bytes: the entry's identity in its folder
    QString path;
    QString uri;        // exact, also for names that aren't valid UTF-8
    QString name;       // the name as text
    QString display;    // as Files shows it
    QString contentType;
    QStringList icons;  // theme icon names, most specific first
    QString thumb;      // a picture to draw for it: a valid shared thumbnail or one made by Thumbnails
    qint64 size = 0;
    qint64 modifiedUsec = 0;
    bool isDir = false;
    bool hidden = false;
    bool canExecute = false;
    bool marked = false; // metadata::trusted ("Allow Launching")
    bool wantsThumbnail = false; // a video with no picture yet
    Launcher launcher;

    [[nodiscard]] bool isLauncher() const;
    // D1: a launcher runs only when executable AND marked trusted
    [[nodiscard]] bool trusted() const { return isLauncher() && canExecute && marked; }
    [[nodiscard]] QVariantMap toMap() const;
    bool operator==(const FileEntry &) const = default;
};

namespace FileReader {

// the attributes one query reads
extern const char *const kAttributes;
// the prefix of FileOps' hidden work folders: never shown
inline constexpr QByteArrayView kPartPrefix = ".oblio-part-";
// launchers bigger than this aren't read (a crafted one could be huge)
inline constexpr qint64 kMaxLauncherBytes = qint64{256} * 1024;

// blocking: the entry for a file (a broken symlink too); none when it's gone. thumbnailDir: where Thumbnails puts
// the ones it makes ("" for none)
[[nodiscard]] std::optional<FileEntry> read(GFile *file, const QString &thumbnailDir, GCancellable *cancel);
// an entry from an info that has kAttributes
[[nodiscard]] FileEntry fromInfo(GFile *file, GFileInfo *info, const QString &thumbnailDir);
// blocking: a launcher file
[[nodiscard]] Launcher readLauncher(GFile *file);
[[nodiscard]] Launcher launcherFrom(GKeyFile *keys);
[[nodiscard]] bool takesFiles(const QString &exec);
// the file Thumbnails makes for a video: <md5 of its URI>-<modification usec>.png
[[nodiscard]] QString madeThumbnailName(const QString &uri, qint64 modifiedUsec);

} // namespace FileReader
} // namespace Oblio::Core
