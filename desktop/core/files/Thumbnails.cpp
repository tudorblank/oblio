// SPDX-License-Identifier: GPL-3.0-or-later
#include "Thumbnails.h"

#include <QDir>
#include <QFile>
#include <QLoggingCategory>
#include <QtConcurrent/QtConcurrentRun>

#include <csignal>
#include <sys/prctl.h>

using namespace Qt::StringLiterals;

namespace Oblio::Core {

Q_STATIC_LOGGING_CATEGORY(lcThumbnails, "oblio.core.files", QtWarningMsg)

namespace {
const QString kPart = u".part"_s;
} // namespace

Thumbnails::Thumbnails(QObject *parent)
    : QObject(parent)
{
}

Thumbnails::~Thumbnails()
{
    stop();
    m_prune.waitForFinished();
}

void Thumbnails::setDir(const QString &dir)
{
    clear();
    m_known.clear();
    m_dir = dir;
}

void Thumbnails::want(const FileEntry &entry)
{
    if (m_dir.isEmpty()) {
        return;
    }
    const QString out = m_dir + u'/' + FileReader::madeThumbnailName(entry.uri, entry.modifiedUsec);
    if (m_known.contains(out)) {
        return;
    }
    m_known.insert(out);
    m_queue.push_back({entry.rawName, entry.path, out});
    next();
}

void Thumbnails::clear()
{
    for (const Job &job : m_queue) {
        m_known.remove(job.out);
    }
    m_queue.clear();
    stop();
}

void Thumbnails::stop()
{
    if (m_process == nullptr) {
        return;
    }
    m_process->disconnect(this);
    m_process->kill();
    m_process->waitForFinished();
    delete m_process;
    m_process = nullptr;
    QFile::remove(m_running.out + kPart);
    m_known.remove(m_running.out);
}

void Thumbnails::next()
{
    if (m_process != nullptr || m_queue.empty()) {
        return;
    }
    m_running = m_queue.front();
    m_queue.pop_front();
    QDir().mkpath(m_dir);
    m_process = new QProcess(this);
    // ends with the shell (Quickshell leaves children running otherwise)
    m_process->setChildProcessModifier([] { ::prctl(PR_SET_PDEATHSIG, SIGTERM); });
    m_process->setStandardOutputFile(QProcess::nullDevice());
    m_process->setStandardErrorFile(QProcess::nullDevice());
    connect(m_process, &QProcess::finished, this, &Thumbnails::finished);
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            qCWarning(lcThumbnails) << "can't run ffmpegthumbnailer:" << m_process->errorString();
            finished(-1, QProcess::CrashExit);
        }
    });
    m_process->start(u"ffmpegthumbnailer"_s, {u"-i"_s, m_running.path, u"-o"_s, m_running.out + kPart, u"-s"_s,
                                             QString::number(kSize), u"-c"_s, u"png"_s});
}

void Thumbnails::finished(int code, QProcess::ExitStatus status)
{
    const QString part = m_running.out + kPart;
    bool ok = status == QProcess::NormalExit && code == 0 && QFile(part).size() > 0;
    if (ok) {
        QFile::remove(m_running.out);
        ok = QFile::rename(part, m_running.out);
    }
    if (!ok) {
        // known stays set: not tried again
        QFile::remove(part);
    }
    m_process->deleteLater();
    m_process = nullptr;
    if (ok) {
        Q_EMIT made(m_running.name);
    }
    next();
}

void Thumbnails::prune(const QSet<QString> &keep)
{
    if (m_dir.isEmpty() || m_prune.isRunning()) {
        return;
    }
    QSet<QString> busy = keep;
    for (const Job &job : m_queue) {
        busy.insert(QFileInfo(job.out).fileName());
    }
    if (m_process != nullptr) {
        busy.insert(QFileInfo(m_running.out).fileName());
    }
    m_prune = QtConcurrent::run([dir = m_dir, busy] {
        const QStringList files = QDir(dir).entryList({u"*.png"_s, u"*.png.part"_s}, QDir::Files);
        for (const QString &file : files) {
            const QString made = file.endsWith(kPart) ? file.chopped(kPart.size()) : file;
            if (!busy.contains(made)) {
                QFile::remove(dir + u'/' + file);
            }
        }
    });
}

} // namespace Oblio::Core
