// SPDX-License-Identifier: GPL-3.0-or-later
// FolderWorker (internal to DesktopFolder): watches and reads one folder on a thread of its own, which runs a private
// GLib main context (so GIO's monitors work whatever event loop the shell has).
// Owns: the thread, the context, a GFileMonitor on the folder (WATCH_MOVES: renames come as renames) and one on its
// parent (the folder deleted, or made again), a GCancellable for every blocking call.
// Exposes: batches handed to the sink, ON THE WORKER THREAD: one complete listing (never a partial one), then changes
// in which only the names an event named are read again, coalesced over kCoalesceMs; Missing when the folder isn't there.
// Fails: a folder that can't be listed gives a Failed batch with GIO's message; a file that can't be read is left out.
// Lifetime: the destructor cancels what runs and joins the thread (the sink is never called after it returns).
#pragma once

#include "FileEntry.h"

#include <QByteArray>
#include <QList>
#include <QString>

#include <functional>
#include <memory>
#include <utility>

class QThread;

namespace Oblio::Core {

struct FolderBatch {
    enum class Kind { Listing, Changes, Missing, Failed };
    Kind kind = Kind::Changes;
    QList<FileEntry> entries;                         // Listing: all of them; Changes: new or changed
    QList<QByteArray> removed;                        // names gone
    QList<std::pair<QByteArray, FileEntry>> renamed;  // from -> the entry under its new name
    QString error;
};

class FolderWorker
{
public:
    using Sink = std::function<void(FolderBatch &&)>;
    // events seen within this many ms go out as one batch (one frame at 60 Hz)
    static constexpr int kCoalesceMs = 16;

    FolderWorker(const QString &path, const QString &thumbnailDir, Sink sink);
    FolderWorker(const FolderWorker &) = delete;
    FolderWorker &operator=(const FolderWorker &) = delete;
    FolderWorker(FolderWorker &&) = delete;
    FolderWorker &operator=(FolderWorker &&) = delete;
    ~FolderWorker();

    // thread-safe: read one name again (a change GIO doesn't report: GVfs metadata, a thumbnail made)
    void refresh(const QByteArray &name);

    struct State;

private:
    std::unique_ptr<State> m_state;
    std::unique_ptr<QThread> m_thread;
};

} // namespace Oblio::Core
