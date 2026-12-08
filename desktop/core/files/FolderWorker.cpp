// SPDX-License-Identifier: GPL-3.0-or-later
#include "FolderWorker.h"

#include "Gio.h"

#include <QFile>
#include <QLoggingCategory>
#include <QSet>
#include <QThread>

#include <vector>

namespace Oblio::Core {

Q_STATIC_LOGGING_CATEGORY(lcFolder, "oblio.core.files", QtWarningMsg)

struct FolderWorker::State {
    QByteArray path;
    QByteArray name;
    QString thumbnailDir;
    Sink sink;
    GMainContext *context = g_main_context_new();
    GMainLoop *loop = g_main_loop_new(context, FALSE);
    GCancellable *cancel = g_cancellable_new();
    Gio::Ref<GFile> dir;
    Gio::Ref<GFileMonitor> folderMonitor;
    Gio::Ref<GFileMonitor> parentMonitor;
    // what the events since the last batch named
    std::vector<std::pair<QByteArray, QByteArray>> renames;
    QList<QByteArray> queries;
    QSet<QByteArray> queued;
    // the folder's .hidden list, read here: GLib keeps its own copy for seconds after the file changes
    QSet<QByteArray> hiddenList;
    bool relist = false;
    GSource *flushSource = nullptr;

    State() = default;
    State(const State &) = delete;
    State &operator=(const State &) = delete;
    State(State &&) = delete;
    State &operator=(State &&) = delete;
    ~State()
    {
        g_object_unref(cancel);
        g_main_loop_unref(loop);
        g_main_context_unref(context);
    }

    [[nodiscard]] bool cancelled() const { return g_cancellable_is_cancelled(cancel) != FALSE; }

    void start()
    {
        dir.reset(g_file_new_for_path(path.constData()));
        name = QByteArray(Gio::Chars(g_file_get_basename(dir.get())).get());
        const Gio::Ref<GFile> parent(g_file_get_parent(dir.get()));
        if (parent) {
            Gio::Error error;
            parentMonitor.reset(g_file_monitor_directory(parent.get(), G_FILE_MONITOR_WATCH_MOVES, cancel, error.out()));
            if (parentMonitor) {
                g_signal_connect(parentMonitor.get(), "changed", G_CALLBACK(&State::onParentEvent), this);
            } else if (!error.is(G_IO_ERROR_CANCELLED)) {
                qCWarning(lcFolder) << "can't watch" << QFile::decodeName(path) << "for being made again:" << error.message();
            }
        }
        appear();
    }

    // the folder is there (or should be): watch it, then list it (events during the listing wait in the context)
    void appear()
    {
        folderMonitor.reset();
        if (g_file_query_file_type(dir.get(), G_FILE_QUERY_INFO_NONE, cancel) != G_FILE_TYPE_DIRECTORY) {
            sinkKind(FolderBatch::Kind::Missing);
            return;
        }
        Gio::Error error;
        folderMonitor.reset(g_file_monitor_directory(dir.get(), G_FILE_MONITOR_WATCH_MOVES, cancel, error.out()));
        if (!folderMonitor) {
            if (!error.is(G_IO_ERROR_CANCELLED)) {
                qCWarning(lcFolder) << "can't watch" << QFile::decodeName(path) << error.message();
            }
        } else {
            g_signal_connect(folderMonitor.get(), "changed", G_CALLBACK(&State::onFolderEvent), this);
        }
        list();
    }

    void gone()
    {
        folderMonitor.reset();
        clearPending();
        sinkKind(FolderBatch::Kind::Missing);
    }

    void sinkKind(FolderBatch::Kind kind, const QString &error = {})
    {
        if (cancelled()) {
            return;
        }
        FolderBatch batch;
        batch.kind = kind;
        batch.error = error;
        sink(std::move(batch));
    }

    void clearPending()
    {
        renames.clear();
        queries.clear();
        queued.clear();
        relist = false;
        if (flushSource != nullptr) {
            g_source_destroy(flushSource);
            g_source_unref(flushSource);
            flushSource = nullptr;
        }
    }

    void readHiddenList()
    {
        hiddenList.clear();
        const Gio::Ref<GFile> file(g_file_get_child(dir.get(), ".hidden"));
        char *raw = nullptr;
        gsize length = 0;
        if (g_file_load_contents(file.get(), cancel, &raw, &length, nullptr, nullptr) == FALSE) {
            return;
        }
        const Gio::Chars contents(raw);
        const QList<QByteArray> lines = QByteArray(raw, static_cast<qsizetype>(length)).split('\n');
        for (const QByteArray &line : lines) {
            if (!line.isEmpty()) {
                hiddenList.insert(line);
            }
        }
    }

    // hidden as GLib means it (a dot name or listed in .hidden), from the fresh list
    [[nodiscard]] FileEntry withHidden(FileEntry entry) const
    {
        entry.hidden = entry.rawName.startsWith('.') || hiddenList.contains(entry.rawName);
        return entry;
    }

    void list()
    {
        clearPending();
        readHiddenList();
        Gio::Error error;
        const Gio::Ref<GFileEnumerator> children(
            g_file_enumerate_children(dir.get(), FileReader::kAttributes, G_FILE_QUERY_INFO_NONE, cancel, error.out()));
        FolderBatch batch;
        batch.kind = FolderBatch::Kind::Listing;
        while (children) {
            GFileInfo *info = nullptr;
            GFile *child = nullptr;
            if (g_file_enumerator_iterate(children.get(), &info, &child, cancel, error.out()) == FALSE || info == nullptr) {
                break;
            }
            if (!QByteArrayView(g_file_info_get_name(info)).startsWith(FileReader::kPartPrefix)) {
                batch.entries.append(withHidden(FileReader::fromInfo(child, info, thumbnailDir)));
            }
        }
        if (cancelled()) {
            return;
        }
        if (error.isSet()) {
            // a partial listing is never published: it would drop the icons (and spots) it missed
            qCWarning(lcFolder) << "can't list" << QFile::decodeName(path) << error.message();
            sinkKind(error.is(G_IO_ERROR_NOT_FOUND) ? FolderBatch::Kind::Missing : FolderBatch::Kind::Failed,
                     error.message());
            return;
        }
        sink(std::move(batch));
    }

    void query(const QByteArray &child)
    {
        if (child.startsWith(FileReader::kPartPrefix)) {
            return;
        }
        if (child == ".hidden") {
            relist = true;
        } else if (!queued.contains(child)) {
            queued.insert(child);
            queries.append(child);
        }
        schedule();
    }

    void rename(const QByteArray &from, const QByteArray &to)
    {
        if (from.startsWith(FileReader::kPartPrefix)) {
            query(to);
            return;
        }
        if (to.startsWith(FileReader::kPartPrefix)) {
            query(from);
            return;
        }
        // a chain (a -> b, then b -> c) is one rename a -> c
        for (auto &[first, last] : renames) {
            if (last == from) {
                last = to;
                schedule();
                return;
            }
        }
        // made and renamed within one batch: the rename reads it
        if (queued.remove(from)) {
            queries.removeOne(from);
        }
        renames.emplace_back(from, to);
        schedule();
    }

    void schedule()
    {
        if (flushSource != nullptr) {
            return;
        }
        flushSource = g_timeout_source_new(FolderWorker::kCoalesceMs);
        g_source_set_callback(flushSource, &State::onFlush, this, nullptr);
        g_source_attach(flushSource, context);
    }

    [[nodiscard]] std::optional<FileEntry> read(const QByteArray &child) const
    {
        const Gio::Ref<GFile> file(g_file_get_child(dir.get(), child.constData()));
        auto entry = FileReader::read(file.get(), thumbnailDir, cancel);
        if (entry) {
            entry = withHidden(*std::move(entry));
        }
        return entry;
    }

    void flush()
    {
        if (relist) {
            list();
            return;
        }
        FolderBatch batch;
        QSet<QByteArray> done;
        for (const auto &[from, to] : renames) {
            if (auto entry = read(to)) {
                batch.renamed.append({from, *std::move(entry)});
            } else {
                batch.removed.append(from);
            }
            done.insert(to);
        }
        for (const QByteArray &child : std::as_const(queries)) {
            if (done.contains(child)) {
                continue;
            }
            if (auto entry = read(child)) {
                batch.entries.append(*std::move(entry));
            } else {
                batch.removed.append(child);
            }
        }
        renames.clear();
        queries.clear();
        queued.clear();
        if (!cancelled()) {
            sink(std::move(batch));
        }
    }

    static gboolean onFlush(gpointer data)
    {
        auto *self = static_cast<State *>(data);
        g_source_unref(self->flushSource);
        self->flushSource = nullptr;
        self->flush();
        return G_SOURCE_REMOVE;
    }

    static QByteArray baseName(GFile *file)
    {
        return file != nullptr ? QByteArray(Gio::Chars(g_file_get_basename(file)).get()) : QByteArray();
    }

    static void onFolderEvent(GFileMonitor * /*monitor*/, GFile *file, GFile *other, GFileMonitorEvent event,
                              gpointer data)
    {
        auto *self = static_cast<State *>(data);
        if (g_file_equal(file, self->dir.get()) != FALSE) {
            if (event == G_FILE_MONITOR_EVENT_DELETED || event == G_FILE_MONITOR_EVENT_MOVED_OUT
                || event == G_FILE_MONITOR_EVENT_RENAMED || event == G_FILE_MONITOR_EVENT_UNMOUNTED) {
                self->gone();
            }
            return;
        }
        switch (event) {
        case G_FILE_MONITOR_EVENT_RENAMED:
            self->rename(baseName(file), baseName(other));
            break;
        case G_FILE_MONITOR_EVENT_UNMOUNTED:
            self->gone();
            break;
        case G_FILE_MONITOR_EVENT_PRE_UNMOUNT:
            break;
        default:
            // created, deleted, changed, attributes, moved in or out: read that one name again
            self->query(baseName(file));
            break;
        }
    }

    static void onParentEvent(GFileMonitor * /*monitor*/, GFile *file, GFile *other, GFileMonitorEvent event,
                              gpointer data)
    {
        auto *self = static_cast<State *>(data);
        const bool was = baseName(file) == self->name;
        const bool now = event == G_FILE_MONITOR_EVENT_RENAMED && baseName(other) == self->name;
        switch (event) {
        case G_FILE_MONITOR_EVENT_CREATED:
        case G_FILE_MONITOR_EVENT_MOVED_IN:
            if (was) {
                self->appear();
            }
            break;
        case G_FILE_MONITOR_EVENT_DELETED:
        case G_FILE_MONITOR_EVENT_MOVED_OUT:
            if (was) {
                self->gone();
            }
            break;
        case G_FILE_MONITOR_EVENT_RENAMED:
            if (was) {
                self->gone();
            } else if (now) {
                self->appear();
            }
            break;
        default:
            break;
        }
    }

    static gboolean onQuit(gpointer data)
    {
        g_main_loop_quit(static_cast<GMainLoop *>(data));
        return G_SOURCE_REMOVE;
    }

    struct Refresh {
        State *state;
        QByteArray name;
    };
    static gboolean onRefresh(gpointer data)
    {
        const auto *request = static_cast<Refresh *>(data);
        request->state->query(request->name);
        return G_SOURCE_REMOVE;
    }
    static void freeRefresh(gpointer data) { delete static_cast<Refresh *>(data); }

    void attach(GSourceFunc function, gpointer data, GDestroyNotify destroy) const
    {
        GSource *source = g_idle_source_new();
        g_source_set_callback(source, function, data, destroy);
        g_source_attach(source, context);
        g_source_unref(source);
    }

    void run()
    {
        g_main_context_push_thread_default(context);
        start();
        g_main_loop_run(loop);
        clearPending();
        folderMonitor.reset();
        parentMonitor.reset();
        dir.reset();
        g_main_context_pop_thread_default(context);
    }
};

FolderWorker::FolderWorker(const QString &path, const QString &thumbnailDir, Sink sink)
    : m_state(std::make_unique<State>())
{
    m_state->path = QFile::encodeName(path);
    m_state->thumbnailDir = thumbnailDir;
    m_state->sink = std::move(sink);
    m_thread.reset(QThread::create([state = m_state.get()] { state->run(); }));
    m_thread->setObjectName(QStringLiteral("oblio-folder"));
    m_thread->start();
}

FolderWorker::~FolderWorker()
{
    g_cancellable_cancel(m_state->cancel);
    // a source, not g_main_loop_quit: the loop may not run yet (still listing), and a quit before run is lost
    m_state->attach(&State::onQuit, m_state->loop, nullptr);
    m_thread->wait();
}

void FolderWorker::refresh(const QByteArray &name)
{
    m_state->attach(&State::onRefresh, new State::Refresh{m_state.get(), name}, &State::freeRefresh);
}

} // namespace Oblio::Core
