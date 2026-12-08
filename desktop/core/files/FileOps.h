// SPDX-License-Identifier: GPL-3.0-or-later
// FileOps (QML singleton): file jobs with GIO, the way Files does them, one at a time, in order, on a thread of their
// own: copy, move, trash, erase (for good), rename, new folder or file, a launcher's trust and its shown name.
// Items are absolute paths or file:// URIs (a URI keeps names that aren't valid UTF-8 exact).
// Owns: the worker thread and its queue; per job a GCancellable.
// Exposes: each call returns a job id at once (or 0 when refused). Names are made free ("name (2).ext", like Files)
// when the job runs, never before (the ONE free-name rule): placed(job, source, target) tells the final path just
// before the file appears there; progress(job, done, total) in bytes at most 10 times a second; finished(job, kind,
// ok, failed, message) once per job. Copies (and moves to another disk) are written into a hidden
// `.oblio-part-<pid>-XXXXXX` folder in the target and renamed into place when complete: nothing half-written ever
// shows under a real name.
// Fails: finished with ok false, the names that failed and GIO's first message; trash and erase refuse items outside
// `within`; a warning in oblio.core.files.
// Lifetime: cancel(job) stops one; the destructor (a shell reload, quit) cancels all, removes their part folders and
// joins the thread. A killed shell leaves only a hidden part folder: sweep(dir) removes those of dead processes.
#pragma once

#include "Gio.h"

#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

#include <memory>

class QThread;

namespace Oblio::Core {

class FileWorker;

class FileOps : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(int pending READ pending NOTIFY pendingChanged FINAL)

public:
    enum class Kind { Copy, Move, Trash, Erase, Rename, MakeFolder, MakeFile, SetTrusted, SetLauncherName, Sweep };
    Q_ENUM(Kind)

    explicit FileOps(QObject *parent = nullptr);
    FileOps(const FileOps &) = delete;
    FileOps &operator=(const FileOps &) = delete;
    FileOps(FileOps &&) = delete;
    FileOps &operator=(FileOps &&) = delete;
    ~FileOps() override;

    [[nodiscard]] int pending() const { return static_cast<int>(m_jobs.size()); }

    // into dir, under free names (a move within one disk is a rename; a move into the folder it's in is skipped)
    Q_INVOKABLE int copy(const QStringList &items, const QString &dir);
    Q_INVOKABLE int move(const QStringList &items, const QString &dir);
    // only items right inside `within`
    Q_INVOKABLE int trash(const QStringList &items, const QString &within);
    Q_INVOKABLE int erase(const QStringList &items, const QString &within);
    // a new name in the same folder; fails when the name is taken or has a /
    Q_INVOKABLE int rename(const QString &item, const QString &name);
    // name made free first
    Q_INVOKABLE int makeFolder(const QString &dir, const QString &name);
    Q_INVOKABLE int makeFile(const QString &dir, const QString &name);
    // trusted: executable for whoever can read it, and metadata::trusted (GNOME's mark); off: the mark removed
    Q_INVOKABLE int setTrusted(const QString &launcher, bool trusted);
    // one key ("Name" or "Name[xx]") of its [Desktop Entry], written to a new file that replaces it (mode kept)
    Q_INVOKABLE int setLauncherName(const QString &launcher, const QString &key, const QString &name);
    // removes part folders of processes that are gone
    Q_INVOKABLE int sweep(const QString &dir);
    Q_INVOKABLE void cancel(int job);

    // the name `name` gets in dir: itself when free, else "base (N).ext" (folders: no extension)
    [[nodiscard]] static QString freeName(const QString &dir, const QString &name, bool isDir);

Q_SIGNALS:
    void pendingChanged();
    void placed(int job, const QString &source, const QString &target);
    void progress(int job, double done, double total);
    void finished(int job, Oblio::Core::FileOps::Kind kind, bool ok, const QStringList &failed, const QString &message);

private:
    int submit(Kind kind, const QStringList &items, const QString &dir, const QString &name = {}, bool flag = false);
    void done(int job, Kind kind, bool ok, const QStringList &failed, const QString &message);

    std::unique_ptr<QThread> m_thread;
    FileWorker *m_worker = nullptr; // lives in m_thread, deleted when it finishes
    QHash<int, Gio::Shared<GCancellable>> m_jobs; // queued or running, by id
    int m_next = 0;
};

} // namespace Oblio::Core
