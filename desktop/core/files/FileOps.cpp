// SPDX-License-Identifier: GPL-3.0-or-later
#include "FileOps.h"

#include "FileEntry.h"

#include <QElapsedTimer>
#include <QFile>
#include <QLoggingCategory>
#include <QRegularExpression>
#include <QSaveFile>
#include <QThread>

#include <cerrno>
#include <csignal>
#include <sys/stat.h>
#include <unistd.h>

#include <vector>

using namespace Qt::StringLiterals;

namespace Oblio::Core {

Q_STATIC_LOGGING_CATEGORY(lcOps, "oblio.core.files", QtWarningMsg)

namespace {

// a name taken many times over ("x (2)" ... ) stops here
constexpr int kMaxTries = 1000;
constexpr qint64 kProgressMs = 100; // at most 10 progress reports a second
constexpr guint32 kReadBits = 0444;
constexpr guint32 kReadToExec = 2;      // r bits shifted onto x bits
constexpr const char *kGroup = "Desktop Entry";

Gio::Ref<GFile> fileFor(const QString &item)
{
    if (item.startsWith(u"file:"_s)) {
        return Gio::Ref<GFile>(g_file_new_for_uri(item.toUtf8().constData()));
    }
    return Gio::Ref<GFile>(g_file_new_for_path(QFile::encodeName(item).constData()));
}

QString pathOf(GFile *file)
{
    return QFile::decodeName(Gio::Chars(g_file_get_path(file)).get());
}

QByteArray baseName(GFile *file)
{
    return {Gio::Chars(g_file_get_basename(file)).get()};
}

bool exists(GFile *file)
{
    return g_file_query_file_type(file, G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS, nullptr) != G_FILE_TYPE_UNKNOWN;
}

bool isDir(GFile *file)
{
    return g_file_query_file_type(file, G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS, nullptr) == G_FILE_TYPE_DIRECTORY;
}

// the ONE free-name rule, on the name's bytes: "base (N).ext" like Files; folders have no extension
Gio::Ref<GFile> freeChild(GFile *dir, const QByteArray &name, bool folder)
{
    Gio::Ref<GFile> child(g_file_get_child(dir, name.constData()));
    if (!exists(child.get())) {
        return child;
    }
    const qsizetype dot = folder ? -1 : name.lastIndexOf('.');
    const QByteArray base = dot > 0 ? name.left(dot) : name;
    const QByteArray ext = dot > 0 ? name.mid(dot) : QByteArray();
    for (int i = 2; i < kMaxTries; ++i) {
        child.reset(g_file_get_child(dir, (base + " (" + QByteArray::number(i) + ')' + ext).constData()));
        if (!exists(child.get())) {
            return child;
        }
    }
    return child;
}

bool inside(GFile *item, GFile *within)
{
    const Gio::Ref<GFile> parent(g_file_get_parent(item));
    return parent && g_file_equal(parent.get(), within) != FALSE;
}

// removes a file or a whole folder (symlinks themselves, never what they point at)
bool deleteTree(GFile *file, GCancellable *cancel, Gio::Error &error)
{
    if (isDir(file)) {
        const Gio::Ref<GFileEnumerator> children(g_file_enumerate_children(
            file, G_FILE_ATTRIBUTE_STANDARD_NAME, G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS, cancel, error.out()));
        if (!children) {
            return false;
        }
        for (;;) {
            GFile *child = nullptr;
            if (g_file_enumerator_iterate(children.get(), nullptr, &child, cancel, error.out()) == FALSE) {
                return false;
            }
            if (child == nullptr) {
                break;
            }
            if (!deleteTree(child, cancel, error)) {
                return false;
            }
        }
    }
    return g_file_delete(file, cancel, error.out()) != FALSE;
}

} // namespace

// the jobs, run one at a time on FileOps' thread
class FileWorker : public QObject
{
    Q_OBJECT

public:
    struct Job {
        int id = 0;
        FileOps::Kind kind = FileOps::Kind::Copy;
        QStringList items;
        QString dir;
        QString name;
        bool flag = false;
        Gio::Shared<GCancellable> cancel;
    };

    void run(const Job &job);

Q_SIGNALS:
    void placed(int job, const QString &source, const QString &target);
    void progress(int job, double done, double total);
    void finished(int job, Oblio::Core::FileOps::Kind kind, bool ok, const QStringList &failed, const QString &message);

private:
    struct Run {
        FileWorker *worker;
        const Job *job;
        GCancellable *cancel;
        QStringList failed;
        QString message;
        qint64 done = 0;
        qint64 total = 0;
        qint64 fileDone = 0; // of the file being copied
        QElapsedTimer reported;
    };

    static void fail(Run &run, const QString &item, const Gio::Error &error);
    void transfer(Run &run, const QString &item, GFile *dir, bool move);
    bool copyTree(Run &run, GFile *source, GFile *target, Gio::Error &error);
    bool land(Run &run, const QString &item, GFile *from, GFile *dir, const QByteArray &name, bool folder,
              Gio::Error &error);
    void report(Run &run, bool force);
    static void onBytes(goffset current, goffset total, gpointer data);
    void trustLauncher(Run &run, GFile *file, bool on);
    static void setName(Run &run, GFile *file, const QString &key, const QString &name);
    void sweep(Run &run, GFile *dir);
};

void FileWorker::fail(Run &run, const QString &item, const Gio::Error &error)
{
    run.failed.append(item);
    if (run.message.isEmpty()) {
        run.message = error.message();
    }
    if (!error.is(G_IO_ERROR_CANCELLED)) {
        qCWarning(lcOps) << "file job" << run.job->id << "failed for" << item << error.message();
    }
}

void FileWorker::run(const Job &job)
{
    Run run{.worker = this, .job = &job, .cancel = job.cancel.get(), .failed = {}, .message = {}, .done = 0, .total = 0, .fileDone = 0, .reported = {}};
    run.reported.start();
    const Gio::Ref<GFile> dir = job.dir.isEmpty() ? Gio::Ref<GFile>() : fileFor(job.dir);
    if (job.kind == FileOps::Kind::Copy || job.kind == FileOps::Kind::Move) {
        for (const QString &item : job.items) {
            const Gio::Ref<GFile> file = fileFor(item);
            guint64 bytes = 0;
            g_file_measure_disk_usage(file.get(), G_FILE_MEASURE_APPARENT_SIZE, run.cancel, nullptr, nullptr, &bytes,
                                      nullptr, nullptr, nullptr);
            run.total += static_cast<qint64>(bytes);
        }
    }
    for (const QString &item : job.items) {
        if (g_cancellable_is_cancelled(run.cancel) != FALSE) {
            run.failed.append(item);
            continue;
        }
        const Gio::Ref<GFile> file = fileFor(item);
        Gio::Error error;
        switch (job.kind) {
        case FileOps::Kind::Copy:
        case FileOps::Kind::Move:
            transfer(run, item, dir.get(), job.kind == FileOps::Kind::Move);
            break;
        case FileOps::Kind::Trash:
        case FileOps::Kind::Erase: {
            if (!inside(file.get(), dir.get())) {
                g_set_error_literal(error.out(), G_IO_ERROR, G_IO_ERROR_PERMISSION_DENIED, "not in the folder it was asked for");
                fail(run, item, error);
                break;
            }
            const bool ok = job.kind == FileOps::Kind::Trash ? g_file_trash(file.get(), run.cancel, error.out()) != FALSE
                                                             : deleteTree(file.get(), run.cancel, error);
            if (!ok) {
                fail(run, item, error);
            }
            break;
        }
        case FileOps::Kind::Rename: {
            static const QRegularExpression bad(u"^\\.{1,2}$|/"_s);
            if (job.name.isEmpty() || bad.match(job.name).hasMatch()) {
                g_set_error_literal(error.out(), G_IO_ERROR, G_IO_ERROR_INVALID_FILENAME, "A name can't have / in it");
                fail(run, item, error);
                break;
            }
            const Gio::Ref<GFile> renamed(
                g_file_set_display_name(file.get(), job.name.toUtf8().constData(), run.cancel, error.out()));
            if (!renamed) {
                fail(run, item, error);
            }
            break;
        }
        case FileOps::Kind::MakeFolder:
        case FileOps::Kind::MakeFile: {
            const bool folder = job.kind == FileOps::Kind::MakeFolder;
            bool ok = false;
            for (int i = 0; i < kMaxTries && !ok; ++i) {
                const Gio::Ref<GFile> target = freeChild(file.get(), QFile::encodeName(job.name), folder);
                Q_EMIT placed(job.id, QString(), pathOf(target.get()));
                if (folder) {
                    ok = g_file_make_directory(target.get(), run.cancel, error.out()) != FALSE;
                } else {
                    const Gio::Ref<GFileOutputStream> out(
                        g_file_create(target.get(), G_FILE_CREATE_NONE, run.cancel, error.out()));
                    ok = out && g_output_stream_close(G_OUTPUT_STREAM(out.get()), run.cancel, error.out()) != FALSE;
                }
                if (!ok && !error.is(G_IO_ERROR_EXISTS)) {
                    break;
                }
            }
            if (!ok) {
                fail(run, job.name, error);
            }
            break;
        }
        case FileOps::Kind::SetTrusted:
            trustLauncher(run, file.get(), job.flag);
            break;
        case FileOps::Kind::SetLauncherName:
            setName(run, file.get(), job.dir, job.name);
            break;
        case FileOps::Kind::Sweep:
            sweep(run, file.get());
            break;
        }
    }
    report(run, true);
    Q_EMIT finished(job.id, job.kind, run.failed.isEmpty(), run.failed,
                    g_cancellable_is_cancelled(run.cancel) != FALSE && run.message.isEmpty() ? u"Stopped"_s : run.message);
}

void FileWorker::transfer(Run &run, const QString &item, GFile *dir, bool move)
{
    const Gio::Ref<GFile> source = fileFor(item);
    Gio::Error error;
    if (g_file_equal(source.get(), dir) != FALSE || g_file_has_prefix(dir, source.get()) != FALSE) {
        g_set_error_literal(error.out(), G_IO_ERROR, G_IO_ERROR_WOULD_RECURSE, "can't go into itself");
        fail(run, item, error);
        return;
    }
    if (!exists(source.get())) {
        g_set_error_literal(error.out(), G_IO_ERROR, G_IO_ERROR_NOT_FOUND, "it's gone");
        fail(run, item, error);
        return;
    }
    const QByteArray name = baseName(source.get());
    const bool folder = isDir(source.get());
    guint64 bytes = 0;
    g_file_measure_disk_usage(source.get(), G_FILE_MEASURE_APPARENT_SIZE, run.cancel, nullptr, nullptr, &bytes, nullptr,
                              nullptr, nullptr);
    if (move && inside(source.get(), dir)) {
        // already there
        run.done += static_cast<qint64>(bytes);
        return;
    }
    if (move) {
        // one disk: a rename (with a fresh free name when one got taken meanwhile)
        if (land(run, item, source.get(), dir, name, folder, error)) {
            run.done += static_cast<qint64>(bytes);
            report(run, false);
            return;
        }
        if (!error.is(G_IO_ERROR_NOT_SUPPORTED) && !error.is(G_IO_ERROR_WOULD_RECURSE)
            && !error.is(G_IO_ERROR_WOULD_MERGE)) {
            fail(run, item, error);
            return;
        }
        error.clear();
    }
    // a copy (or a move to another disk): whole into a hidden part folder first, then renamed into place
    QByteArray part = QFile::encodeName(pathOf(dir)) + '/' + FileReader::kPartPrefix.toByteArray()
        + QByteArray::number(::getpid()) + "-XXXXXX";
    if (g_mkdtemp_full(part.data(), S_IRWXU) == nullptr) {
        g_set_error(error.out(), G_IO_ERROR, g_io_error_from_errno(errno), "can't write there: %s", g_strerror(errno));
        fail(run, item, error);
        return;
    }
    const Gio::Ref<GFile> partDir(g_file_new_for_path(part.constData()));
    const Gio::Ref<GFile> staged(g_file_get_child(partDir.get(), "x"));
    bool ok = copyTree(run, source.get(), staged.get(), error) && land(run, item, staged.get(), dir, name, folder, error);
    if (ok && move) {
        ok = deleteTree(source.get(), run.cancel, error);
    }
    Gio::Error cleanup;
    deleteTree(partDir.get(), nullptr, cleanup);
    if (!ok) {
        fail(run, item, error);
    }
}

// renames `from` to a free name in dir; placed first (the folder's watch then finds its spot booked)
bool FileWorker::land(Run &run, const QString &item, GFile *from, GFile *dir, const QByteArray &name, bool folder,
                      Gio::Error &error)
{
    for (int i = 0; i < kMaxTries; ++i) {
        const Gio::Ref<GFile> target = freeChild(dir, name, folder);
        Q_EMIT placed(run.job->id, item, pathOf(target.get()));
        if (g_file_move(from, target.get(),
                        static_cast<GFileCopyFlags>(G_FILE_COPY_NOFOLLOW_SYMLINKS | G_FILE_COPY_NO_FALLBACK_FOR_MOVE),
                        run.cancel, nullptr, nullptr, error.out())
            != FALSE) {
            return true;
        }
        if (!error.is(G_IO_ERROR_EXISTS)) {
            return false;
        }
    }
    return false;
}

bool FileWorker::copyTree(Run &run, GFile *source, GFile *target, Gio::Error &error)
{
    const GFileType type = g_file_query_file_type(source, G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS, run.cancel);
    if (type == G_FILE_TYPE_DIRECTORY) {
        if (g_file_make_directory(target, run.cancel, error.out()) == FALSE) {
            return false;
        }
        const Gio::Ref<GFileEnumerator> children(g_file_enumerate_children(
            source, G_FILE_ATTRIBUTE_STANDARD_NAME, G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS, run.cancel, error.out()));
        if (!children) {
            return false;
        }
        for (;;) {
            GFileInfo *info = nullptr;
            GFile *child = nullptr;
            if (g_file_enumerator_iterate(children.get(), &info, &child, run.cancel, error.out()) == FALSE) {
                return false;
            }
            if (child == nullptr) {
                break;
            }
            const Gio::Ref<GFile> into(g_file_get_child(target, g_file_info_get_name(info)));
            if (!copyTree(run, child, into.get(), error)) {
                return false;
            }
        }
        // the folder's own mode and times, once its contents are in
        g_file_copy_attributes(source, target,
                               static_cast<GFileCopyFlags>(G_FILE_COPY_NOFOLLOW_SYMLINKS | G_FILE_COPY_ALL_METADATA),
                               run.cancel, nullptr);
        return true;
    }
    run.fileDone = 0;
    const bool ok = g_file_copy(source, target,
                                static_cast<GFileCopyFlags>(G_FILE_COPY_NOFOLLOW_SYMLINKS | G_FILE_COPY_ALL_METADATA),
                                run.cancel, &FileWorker::onBytes, &run, error.out())
        != FALSE;
    run.done += run.fileDone;
    run.fileDone = 0;
    report(run, false);
    return ok;
}

void FileWorker::onBytes(goffset current, goffset /*total*/, gpointer data)
{
    auto *run = static_cast<Run *>(data);
    run->fileDone = current;
    run->worker->report(*run, false);
}

void FileWorker::report(Run &run, bool force)
{
    if (run.job->kind != FileOps::Kind::Copy && run.job->kind != FileOps::Kind::Move) {
        return;
    }
    if (!force && run.reported.elapsed() < kProgressMs) {
        return;
    }
    run.reported.restart();
    Q_EMIT progress(run.job->id, static_cast<double>(run.done + run.fileDone), static_cast<double>(run.total));
}

void FileWorker::trustLauncher(Run &run, GFile *file, bool on)
{
    Gio::Error error;
    if (on) {
        const Gio::Ref<GFileInfo> info(
            g_file_query_info(file, G_FILE_ATTRIBUTE_UNIX_MODE, G_FILE_QUERY_INFO_NONE, run.cancel, error.out()));
        if (!info) {
            fail(run, pathOf(file), error);
            return;
        }
        const guint32 mode = g_file_info_get_attribute_uint32(info.get(), G_FILE_ATTRIBUTE_UNIX_MODE);
        const guint32 wanted = mode | ((mode & kReadBits) >> kReadToExec);
        if (wanted != mode
            && g_file_set_attribute_uint32(file, G_FILE_ATTRIBUTE_UNIX_MODE, wanted, G_FILE_QUERY_INFO_NONE, run.cancel,
                                           error.out())
                == FALSE) {
            fail(run, pathOf(file), error);
            return;
        }
    }
    // GNOME's mark: a string "true", removed when untrusted (GVfs keeps it; a plain local GIO can't)
    const bool ok = on ? g_file_set_attribute_string(file, "metadata::trusted", "true", G_FILE_QUERY_INFO_NONE,
                                                     run.cancel, error.out())
                             != FALSE
                       : g_file_set_attribute(file, "metadata::trusted", G_FILE_ATTRIBUTE_TYPE_INVALID, nullptr,
                                              G_FILE_QUERY_INFO_NONE, run.cancel, error.out())
                             != FALSE;
    if (!ok) {
        fail(run, pathOf(file), error);
    }
}

void FileWorker::setName(Run &run, GFile *file, const QString &key, const QString &name)
{
    static const QRegularExpression valid(u"^Name(\\[[A-Za-z0-9_@.-]+\\])?$"_s);
    Gio::Error error;
    if (!valid.match(key).hasMatch() || name.trimmed().isEmpty()) {
        g_set_error_literal(error.out(), G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "not a launcher name");
        fail(run, pathOf(file), error);
        return;
    }
    const QString path = pathOf(file);
    std::unique_ptr<GKeyFile, decltype(&g_key_file_unref)> keys(g_key_file_new(), &g_key_file_unref);
    if (g_key_file_load_from_file(keys.get(), QFile::encodeName(path).constData(),
                                  static_cast<GKeyFileFlags>(G_KEY_FILE_KEEP_COMMENTS | G_KEY_FILE_KEEP_TRANSLATIONS),
                                  error.out())
            == FALSE
        || g_key_file_has_group(keys.get(), kGroup) == FALSE) {
        if (!error.isSet()) {
            g_set_error_literal(error.out(), G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "not a launcher");
        }
        fail(run, path, error);
        return;
    }
    g_key_file_set_string(keys.get(), kGroup, key.toUtf8().constData(), name.trimmed().toUtf8().constData());
    gsize length = 0;
    const Gio::Chars data(g_key_file_to_data(keys.get(), &length, nullptr));
    // a new file renamed over it: never half written, its mode kept (QSaveFile copies it)
    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly) || out.write(data.get(), static_cast<qint64>(length)) != static_cast<qint64>(length)
        || !out.commit()) {
        g_set_error(error.out(), G_IO_ERROR, G_IO_ERROR_FAILED, "%s", qPrintable(out.errorString()));
        fail(run, path, error);
    }
}

void FileWorker::sweep(Run &run, GFile *dir)
{
    Gio::Error error;
    const Gio::Ref<GFileEnumerator> children(g_file_enumerate_children(
        dir, G_FILE_ATTRIBUTE_STANDARD_NAME, G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS, run.cancel, error.out()));
    if (!children) {
        return;
    }
    std::vector<Gio::Ref<GFile>> stale;
    for (;;) {
        GFileInfo *info = nullptr;
        GFile *child = nullptr;
        if (g_file_enumerator_iterate(children.get(), &info, &child, run.cancel, error.out()) == FALSE
            || child == nullptr) {
            break;
        }
        const QByteArray name(g_file_info_get_name(info));
        if (!name.startsWith(FileReader::kPartPrefix)) {
            continue;
        }
        // .oblio-part-<pid>-XXXXXX: the process that made it is gone
        bool number = false;
        const int pid = name.mid(FileReader::kPartPrefix.size()).split('-').value(0).toInt(&number);
        if (number && pid != ::getpid() && ::kill(pid, 0) != 0 && errno == ESRCH) {
            stale.emplace_back(static_cast<GFile *>(g_object_ref(child)));
        }
    }
    for (const auto &file : std::as_const(stale)) {
        if (!deleteTree(file.get(), run.cancel, error)) {
            fail(run, pathOf(file.get()), error);
        }
    }
}

FileOps::FileOps(QObject *parent)
    : QObject(parent)
    , m_thread(std::make_unique<QThread>())
    , m_worker(new FileWorker)
{
    m_thread->setObjectName(u"oblio-fileops"_s);
    m_worker->moveToThread(m_thread.get());
    connect(m_thread.get(), &QThread::finished, m_worker, &QObject::deleteLater);
    connect(m_worker, &FileWorker::placed, this, &FileOps::placed);
    connect(m_worker, &FileWorker::progress, this, &FileOps::progress);
    connect(m_worker, &FileWorker::finished, this, &FileOps::done);
    m_thread->start();
}

FileOps::~FileOps()
{
    for (const auto &cancel : std::as_const(m_jobs)) {
        g_cancellable_cancel(cancel.get());
    }
    // the running job stops at its next read or write and removes its part folder; queued ones never start
    m_thread->quit();
    m_thread->wait();
}

int FileOps::submit(Kind kind, const QStringList &items, const QString &dir, const QString &name, bool flag)
{
    if (items.isEmpty()) {
        return 0;
    }
    const int id = ++m_next;
    Gio::Shared<GCancellable> cancel(g_cancellable_new());
    m_jobs.insert(id, cancel);
    Q_EMIT pendingChanged();
    FileWorker::Job job{id, kind, items, dir, name, flag, cancel};
    QMetaObject::invokeMethod(m_worker, [worker = m_worker, job] { worker->run(job); }, Qt::QueuedConnection);
    return id;
}

void FileOps::done(int job, Kind kind, bool ok, const QStringList &failed, const QString &message)
{
    m_jobs.remove(job);
    Q_EMIT pendingChanged();
    Q_EMIT finished(job, kind, ok, failed, message);
}

int FileOps::copy(const QStringList &items, const QString &dir) { return submit(Kind::Copy, items, dir); }
int FileOps::move(const QStringList &items, const QString &dir) { return submit(Kind::Move, items, dir); }
int FileOps::trash(const QStringList &items, const QString &within)
{
    return within.isEmpty() ? 0 : submit(Kind::Trash, items, within);
}
int FileOps::erase(const QStringList &items, const QString &within)
{
    return within.isEmpty() ? 0 : submit(Kind::Erase, items, within);
}
int FileOps::rename(const QString &item, const QString &name) { return submit(Kind::Rename, {item}, {}, name); }
int FileOps::makeFolder(const QString &dir, const QString &name) { return submit(Kind::MakeFolder, {dir}, {}, name); }
int FileOps::makeFile(const QString &dir, const QString &name) { return submit(Kind::MakeFile, {dir}, {}, name); }
int FileOps::setTrusted(const QString &launcher, bool trusted)
{
    return submit(Kind::SetTrusted, {launcher}, {}, {}, trusted);
}
int FileOps::setLauncherName(const QString &launcher, const QString &key, const QString &name)
{
    return submit(Kind::SetLauncherName, {launcher}, key, name);
}
int FileOps::sweep(const QString &dir) { return dir.isEmpty() ? 0 : submit(Kind::Sweep, {dir}, {}); }

void FileOps::cancel(int job)
{
    const auto found = m_jobs.constFind(job);
    if (found != m_jobs.constEnd()) {
        g_cancellable_cancel(found->get());
    }
}

QString FileOps::freeName(const QString &dir, const QString &name, bool isDir)
{
    const Gio::Ref<GFile> folder = fileFor(dir);
    const Gio::Ref<GFile> child = freeChild(folder.get(), QFile::encodeName(name), isDir);
    return QFile::decodeName(baseName(child.get()));
}

} // namespace Oblio::Core

#include "FileOps.moc"
