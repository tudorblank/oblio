// SPDX-License-Identifier: GPL-3.0-or-later
// Thumbnails (internal to DesktopFolder): pictures for videos that have no valid shared thumbnail, made by
// ffmpegthumbnailer into the shell's own cache folder (GLib takes the ones it writes for the shared cache as invalid).
// A process, not the library: a codec that crashes takes down only its process, never the shell.
// Owns: one ffmpegthumbnailer at a time (it dies with the shell: PR_SET_PDEATHSIG), the queue, a prune job.
// Exposes: made(name) once <dir>/<md5(uri)>-<mtime usec>.png is in place (written as .part, then renamed).
// Fails: a video it can't read is remembered and not tried again (no picture: its icon shows).
// Lifetime: the destructor kills the running one and removes its .part.
#pragma once

#include "FileEntry.h"

#include <QFuture>
#include <QObject>
#include <QProcess>
#include <QSet>

#include <deque>

namespace Oblio::Core {

class Thumbnails : public QObject
{
    Q_OBJECT

public:
    // the size ffmpegthumbnailer makes (px, the longer side)
    static constexpr int kSize = 256;

    explicit Thumbnails(QObject *parent = nullptr);
    Thumbnails(const Thumbnails &) = delete;
    Thumbnails &operator=(const Thumbnails &) = delete;
    Thumbnails(Thumbnails &&) = delete;
    Thumbnails &operator=(Thumbnails &&) = delete;
    ~Thumbnails() override;

    void setDir(const QString &dir);
    // a video's picture, unless it's queued, being made or failed before
    void want(const FileEntry &entry);
    // drops the queue and stops the running one
    void clear();
    // removes made pictures not named in keep (off the GUI thread)
    void prune(const QSet<QString> &keep);

Q_SIGNALS:
    void made(const QByteArray &name);

private:
    struct Job {
        QByteArray name;
        QString path;
        QString out;
    };
    void next();
    void stop();
    void finished(int code, QProcess::ExitStatus status);

    QString m_dir;
    std::deque<Job> m_queue;
    QSet<QString> m_known; // queued, made or failed: by output file
    QProcess *m_process = nullptr;
    Job m_running;
    QFuture<void> m_prune;
};

} // namespace Oblio::Core
