// SPDX-License-Identifier: GPL-3.0-or-later
#include "FileEntry.h"

#include "Gio.h"

#include <gio/gdesktopappinfo.h>

#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>

#include <span>

using namespace Qt::StringLiterals;

namespace Oblio::Core {

namespace {

constexpr const char *kGroup = "Desktop Entry";
constexpr qint64 kUsecPerSec = 1000000;

QString keyString(GKeyFile *keys, const char *key)
{
    const Gio::Chars value(g_key_file_get_string(keys, kGroup, key, nullptr));
    return Gio::text(value.get());
}

QString localeString(GKeyFile *keys, const char *key)
{
    const Gio::Chars value(g_key_file_get_locale_string(keys, kGroup, key, nullptr, nullptr));
    return Gio::text(value.get());
}

QStringList iconNames(GFileInfo *info)
{
    GIcon *icon = g_file_info_get_icon(info);
    QStringList names;
    if (icon != nullptr && G_IS_THEMED_ICON(icon)) {
        const char *const *list = g_themed_icon_get_names(G_THEMED_ICON(icon));
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast): g_strv_length takes a non-const strv but only reads it
        for (const char *name : std::span(list, g_strv_length(const_cast<char **>(list)))) {
            names.append(QString::fromUtf8(name));
        }
    }
    return names;
}

} // namespace

bool FileEntry::isLauncher() const
{
    return !isDir && rawName.endsWith(".desktop");
}

QVariantMap FileEntry::toMap() const
{
    QVariantMap launcherMap;
    if (launcher.kind != Launcher::Kind::None) {
        launcherMap = {
            {u"name"_s, launcher.name},
            {u"nameKey"_s, launcher.nameKey},
            {u"icon"_s, launcher.icon},
            {u"takesFiles"_s, launcher.takesFiles},
            {u"link"_s, launcher.kind == Launcher::Kind::Link},
        };
    }
    return {
        {u"path"_s, path},
        {u"uri"_s, uri},
        {u"name"_s, name},
        {u"display"_s, display},
        {u"hidden"_s, hidden},
        {u"exec"_s, canExecute},
        {u"trusted"_s, trusted()},
        {u"size"_s, static_cast<double>(size)},
        // usec: also the pictures' cache key (two changes within a second differ)
        {u"modified"_s, static_cast<double>(modifiedUsec)},
        {u"icons"_s, icons},
        {u"type"_s, contentType},
        {u"thumb"_s, thumb},
        {u"isDir"_s, isDir},
        {u"launcher"_s, launcherMap.isEmpty() ? QVariant() : QVariant(launcherMap)},
    };
}

namespace FileReader {

const char *const kAttributes =
    "standard::name,standard::display-name,standard::is-hidden,standard::size,standard::type,standard::content-type,"
    "standard::icon,access::can-execute,time::modified,time::modified-usec,thumbnail::path,thumbnail::is-valid,"
    "metadata::trusted";

std::optional<FileEntry> read(GFile *file, const QString &thumbnailDir, GCancellable *cancel)
{
    Gio::Error error;
    Gio::Ref<GFileInfo> info(g_file_query_info(file, kAttributes, G_FILE_QUERY_INFO_NONE, cancel, error.out()));
    if (!info && error.is(G_IO_ERROR_NOT_FOUND)) {
        // a broken symlink: the link itself
        info.reset(g_file_query_info(file, kAttributes, G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS, cancel, error.out()));
    }
    if (!info) {
        return std::nullopt;
    }
    return fromInfo(file, info.get(), thumbnailDir);
}

FileEntry fromInfo(GFile *file, GFileInfo *info, const QString &thumbnailDir)
{
    FileEntry e;
    e.rawName = QByteArray(g_file_info_get_name(info));
    const Gio::Chars path(g_file_get_path(file));
    const Gio::Chars uri(g_file_get_uri(file));
    e.path = QFile::decodeName(path.get());
    e.uri = Gio::text(uri.get());
    e.name = QFile::decodeName(e.rawName);
    // a line break shows as ↵ (as gio prints it): a crafted name can't fake a second line under the icon
    e.display = Gio::text(g_file_info_get_display_name(info)).replace(u"\r\n"_s, u" ↵ "_s).replace(u'\n', u" ↵ "_s).replace(u'\r', u" ↵ "_s);
    e.hidden = g_file_info_get_is_hidden(info) != FALSE;
    e.isDir = g_file_info_get_file_type(info) == G_FILE_TYPE_DIRECTORY;
    e.size = g_file_info_get_size(info);
    e.modifiedUsec = static_cast<qint64>(g_file_info_get_attribute_uint64(info, G_FILE_ATTRIBUTE_TIME_MODIFIED)) * kUsecPerSec
        + g_file_info_get_attribute_uint32(info, G_FILE_ATTRIBUTE_TIME_MODIFIED_USEC);
    e.contentType = Gio::text(g_file_info_get_content_type(info));
    e.icons = iconNames(info);
    e.canExecute = g_file_info_get_attribute_boolean(info, G_FILE_ATTRIBUTE_ACCESS_CAN_EXECUTE) != FALSE;
    const Gio::Chars trusted(g_file_info_get_attribute_as_string(info, "metadata::trusted"));
    e.marked = trusted && g_ascii_strcasecmp(trusted.get(), "true") == 0;

    const char *thumb = g_file_info_get_attribute_byte_string(info, G_FILE_ATTRIBUTE_THUMBNAIL_PATH);
    if (thumb != nullptr && g_file_info_get_attribute_boolean(info, G_FILE_ATTRIBUTE_THUMBNAIL_IS_VALID) != FALSE) {
        e.thumb = QFile::decodeName(thumb);
    } else if (e.contentType.startsWith(u"video/"_s) && !thumbnailDir.isEmpty()) {
        const QString made = thumbnailDir + u'/' + madeThumbnailName(e.uri, e.modifiedUsec);
        if (QFileInfo(made).size() > 0) {
            e.thumb = made;
        } else {
            e.wantsThumbnail = true;
        }
    }
    if (e.isLauncher() && e.size <= kMaxLauncherBytes) {
        e.launcher = readLauncher(file);
    }
    return e;
}

Launcher readLauncher(GFile *file)
{
    char *raw = nullptr;
    gsize length = 0;
    if (g_file_load_contents(file, nullptr, &raw, &length, nullptr, nullptr) == FALSE) {
        return {};
    }
    const Gio::Chars contents(raw);
    std::unique_ptr<GKeyFile, decltype(&g_key_file_unref)> keys(g_key_file_new(), &g_key_file_unref);
    if (g_key_file_load_from_data(keys.get(), contents.get(), length, G_KEY_FILE_NONE, nullptr) == FALSE) {
        return {};
    }
    return launcherFrom(keys.get());
}

Launcher launcherFrom(GKeyFile *keys)
{
    Launcher l;
    const QString type = keyString(keys, "Type");
    if (type == u"Link"_s) {
        l.url = keyString(keys, "URL");
        if (l.url.isEmpty()) {
            return {};
        }
        l.kind = Launcher::Kind::Link;
    } else if (type == u"Application"_s) {
        // GLib's own checks (Desktop Entry first, TryExec found), plus: not Hidden, a command to run
        const Gio::Ref<GDesktopAppInfo> app(g_desktop_app_info_new_from_keyfile(keys));
        if (!app || g_desktop_app_info_get_is_hidden(app.get()) != FALSE
            || g_app_info_get_executable(G_APP_INFO(app.get())) == nullptr) {
            return {};
        }
        l.kind = Launcher::Kind::App;
        l.takesFiles = takesFiles(keyString(keys, "Exec"));
    } else {
        return {};
    }
    l.name = localeString(keys, "Name");
    const Gio::Chars locale(g_key_file_get_locale_for_key(keys, kGroup, "Name", nullptr));
    // GLib says "C" for the untranslated key
    const bool translated = locale && g_strcmp0(locale.get(), "C") != 0;
    l.nameKey = translated ? u"Name[%1]"_s.arg(QString::fromUtf8(locale.get())) : u"Name"_s;
    l.icon = localeString(keys, "Icon");
    return l;
}

bool takesFiles(const QString &exec)
{
    for (qsizetype i = 0; i + 1 < exec.size(); ++i) {
        if (exec.at(i) != u'%') {
            continue;
        }
        const QChar code = exec.at(++i);
        if (code == u'f' || code == u'F' || code == u'u' || code == u'U') {
            return true;
        }
    }
    return false;
}

QString madeThumbnailName(const QString &uri, qint64 modifiedUsec)
{
    const QByteArray md5 = QCryptographicHash::hash(uri.toUtf8(), QCryptographicHash::Md5).toHex();
    return u"%1-%2.png"_s.arg(QString::fromLatin1(md5)).arg(modifiedUsec);
}

} // namespace FileReader
} // namespace Oblio::Core
