// SPDX-License-Identifier: GPL-3.0-or-later
#include "Launch.h"

#include "FileEntry.h"
#include "Gio.h"

#include <gio/gdesktopappinfo.h>

#include <QDBusConnection>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QFile>
#include <QFutureWatcher>
#include <QLoggingCategory>
#include <QUrl>
#include <QtConcurrent/QtConcurrentRun>

#include <ranges>
#include <vector>

using namespace Qt::StringLiterals;

namespace Oblio::Core {

Q_STATIC_LOGGING_CATEGORY(lcLaunch, "oblio.core.files", QtWarningMsg)

namespace {

Gio::Ref<GFile> fileFor(const QString &item)
{
    if (item.startsWith(u"file:"_s)) {
        return Gio::Ref<GFile>(g_file_new_for_uri(item.toUtf8().constData()));
    }
    return Gio::Ref<GFile>(g_file_new_for_path(QFile::encodeName(item).constData()));
}

QByteArray uriOf(const QString &item)
{
    const Gio::Ref<GFile> file = fileFor(item);
    return {Gio::Chars(g_file_get_uri(file.get())).get()};
}

// a GList of URIs for GIO; the bytes live in `keep`
struct UriList {
    std::vector<QByteArray> keep;
    GList *list = nullptr;
    explicit UriList(const QStringList &items)
    {
        keep.reserve(static_cast<size_t>(items.size()));
        for (const QString &item : items) {
            keep.push_back(uriOf(item));
        }
        for (QByteArray &uri : std::views::reverse(keep)) {
            list = g_list_prepend(list, uri.data());
        }
    }
    UriList(const UriList &) = delete;
    UriList &operator=(const UriList &) = delete;
    UriList(UriList &&) = delete;
    UriList &operator=(UriList &&) = delete;
    ~UriList() { g_list_free(list); }
};

QString launchUris(GAppInfo *app, const QStringList &items)
{
    const UriList uris(items);
    const Gio::Ref<GAppLaunchContext> context(g_app_launch_context_new());
    Gio::Error error;
    if (g_app_info_launch_uris(app, uris.list, context.get(), error.out()) == FALSE) {
        return error.message();
    }
    return {};
}

} // namespace

Launch::Launch(QObject *parent)
    : QObject(parent)
{
}

void Launch::async(Action action, const QString &subject, std::function<QString()> work)
{
    // one watcher per call, owned by this: destroyed with it, so a late answer is dropped
    auto *watcher = new QFutureWatcher<QString>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, action, subject] {
        const QString message = watcher->result();
        watcher->deleteLater();
        if (!message.isEmpty()) {
            qCWarning(lcLaunch) << action << subject << "failed:" << message;
            Q_EMIT failed(action, subject, message);
        }
    });
    watcher->setFuture(QtConcurrent::run(std::move(work)));
}

void Launch::open(const QStringList &items)
{
    for (const QString &item : items) {
        async(Action::Open, item, [item] {
            const Gio::Ref<GAppLaunchContext> context(g_app_launch_context_new());
            Gio::Error error;
            if (g_app_info_launch_default_for_uri(uriOf(item).constData(), context.get(), error.out()) == FALSE) {
                return error.message();
            }
            return QString();
        });
    }
}

void Launch::launch(const QString &launcher, const QStringList &files, Consent consent)
{
    async(Action::Launch, launcher, [launcher, files, consent]() -> QString {
        const Gio::Ref<GFile> file = fileFor(launcher);
        if (consent == Consent::Checked) {
            const auto entry = FileReader::read(file.get(), {}, nullptr);
            if (!entry || !entry->trusted()) {
                return u"This launcher isn't marked as trusted"_s;
            }
        }
        const Gio::Chars path(g_file_get_path(file.get()));
        if (!path) {
            return u"Only local launchers run"_s;
        }
        const Launcher info = FileReader::readLauncher(file.get());
        if (info.kind == Launcher::Kind::Link) {
            const Gio::Ref<GAppLaunchContext> context(g_app_launch_context_new());
            Gio::Error error;
            return g_app_info_launch_default_for_uri(info.url.toUtf8().constData(), context.get(), error.out()) == FALSE
                ? error.message()
                : QString();
        }
        const Gio::Ref<GDesktopAppInfo> app(g_desktop_app_info_new_from_filename(path.get()));
        if (!app || info.kind != Launcher::Kind::App) {
            return u"It isn't a launcher that can run"_s;
        }
        return launchUris(G_APP_INFO(app.get()), files);
    });
}

void Launch::openWith(const QString &appId, const QStringList &items)
{
    const QString id = appId.endsWith(u".desktop"_s) ? appId : appId + u".desktop"_s;
    async(Action::OpenWith, appId, [id, items]() -> QString {
        const Gio::Ref<GDesktopAppInfo> app(g_desktop_app_info_new(id.toUtf8().constData()));
        if (!app) {
            return u"No app “%1” is installed"_s.arg(id);
        }
        return launchUris(G_APP_INFO(app.get()), items);
    });
}

QVariantList Launch::appsFor(const QString &contentType) const
{
    QVariantList apps;
    if (contentType.isEmpty()) {
        return apps;
    }
    GList *all = g_app_info_get_all_for_type(contentType.toUtf8().constData());
    for (GList *it = all; it != nullptr; it = it->next) {
        auto *app = static_cast<GAppInfo *>(it->data);
        if (g_app_info_should_show(app) == FALSE || g_app_info_get_id(app) == nullptr) {
            continue;
        }
        apps.append(QVariantMap{
            {u"id"_s, QString::fromUtf8(g_app_info_get_id(app))},
            {u"name"_s, QString::fromUtf8(g_app_info_get_name(app))},
        });
    }
    g_list_free_full(all, g_object_unref);
    return apps;
}

void Launch::showInFiles(const QStringList &items)
{
    QStringList uris;
    uris.reserve(items.size());
    for (const QString &item : items) {
        uris.append(QString::fromUtf8(uriOf(item)));
    }
    QDBusMessage call = QDBusMessage::createMethodCall(u"org.freedesktop.FileManager1"_s, u"/org/freedesktop/FileManager1"_s,
                                                       u"org.freedesktop.FileManager1"_s, u"ShowItems"_s);
    call << uris << QString();
    const QString subject = items.value(0);
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        const QString message = bus.lastError().message();
        qCWarning(lcLaunch) << "show in Files failed:" << message;
        QMetaObject::invokeMethod(
            this, [this, subject, message] { Q_EMIT failed(Action::ShowInFiles, subject, message); }, Qt::QueuedConnection);
        return;
    }
    auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(call), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, subject](QDBusPendingCallWatcher *self) {
        const QDBusPendingReply<> reply = *self;
        self->deleteLater();
        if (reply.isError()) {
            qCWarning(lcLaunch) << "show in Files failed:" << reply.error().message();
            Q_EMIT failed(Action::ShowInFiles, subject, reply.error().message());
        }
    });
}

void Launch::run(const QStringList &command, const QString &dir)
{
    if (command.isEmpty()) {
        Q_EMIT failed(Action::Run, QString(), u"Nothing to run"_s);
        return;
    }
    async(Action::Run, command.first(), [command, dir]() -> QString {
        std::vector<QByteArray> args;
        args.reserve(static_cast<size_t>(command.size()));
        for (const QString &arg : command) {
            args.push_back(QFile::encodeName(arg));
        }
        std::vector<char *> argv;
        argv.reserve(args.size() + 1);
        for (QByteArray &arg : args) {
            argv.push_back(arg.data());
        }
        argv.push_back(nullptr);
        const QByteArray where = QFile::encodeName(dir);
        Gio::Error error;
        // not reaped here: GLib double-forks, the app is nobody's child but init's (it outlives the shell)
        if (g_spawn_async(where.isEmpty() ? nullptr : where.constData(), argv.data(), nullptr, G_SPAWN_SEARCH_PATH,
                          nullptr, nullptr, nullptr, error.out())
            == FALSE) {
            return error.message();
        }
        return {};
    });
}

} // namespace Oblio::Core
