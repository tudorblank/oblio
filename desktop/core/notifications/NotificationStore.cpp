// SPDX-License-Identifier: GPL-3.0-or-later
#include "NotificationStore.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonValue>
#include <QLoggingCategory>
#include <QMultiHash>
#include <QSaveFile>
#include <QtConcurrent/QtConcurrentRun>

using namespace Qt::StringLiterals;

namespace Oblio::Core {

Q_STATIC_LOGGING_CATEGORY(lcStore, "oblio.core.notifications", QtWarningMsg)

namespace {

// the stores alive in this process by path: a reload's new store asks the old one to write first (GUI thread only)
QMultiHash<QString, NotificationStore *> &stores()
{
    static QMultiHash<QString, NotificationStore *> live;
    return live;
}

QJsonObject history(const QJsonArray &items = {}, double readAt = 0)
{
    return QJsonObject{{u"items"_s, items}, {u"readAt"_s, readAt}};
}

// entries the shell can use: objects with a string key and a numeric time
QJsonArray usable(const QJsonArray &items, qsizetype &dropped)
{
    QJsonArray kept;
    for (const auto &item : items) {
        const QJsonObject entry = item.toObject();
        if (item.isObject() && entry.value(u"key"_s).isString() && entry.value(u"time"_s).isDouble()) {
            kept.append(entry);
        } else {
            ++dropped;
        }
    }
    return kept;
}

// what the file holds
QJsonObject snapshot(const QJsonArray &items, double readAt)
{
    QJsonObject object = history(items, readAt);
    object.insert(u"version"_s, NotificationStore::kVersion);
    return object;
}

QByteArray bytes(const QJsonObject &snapshot)
{
    return QJsonDocument(snapshot).toJson(QJsonDocument::Compact);
}

} // namespace

NotificationStore::NotificationStore(QObject *parent)
    : QObject(parent)
{
    m_delay.setSingleShot(true);
    m_delay.setInterval(kSaveDelayMs);
    connect(&m_delay, &QTimer::timeout, this, &NotificationStore::startWrite);
    // a stale "finished" of an earlier write can arrive while the next one runs: only a finished one is taken
    connect(&m_writer, &QFutureWatcher<QString>::finished, this, [this] {
        if (m_writing && m_writer.isFinished()) {
            finishWrite(m_writer.result(), true);
        }
    });
}

NotificationStore::~NotificationStore()
{
    flush();
    stores().remove(m_path, this);
}

void NotificationStore::setPath(const QString &path)
{
    if (path == m_path) {
        return;
    }
    flush();
    stores().remove(m_path, this);
    m_path = path;
    if (!m_path.isEmpty()) {
        stores().insert(m_path, this);
    }
    setStatus(Status::NotLoaded);
    Q_EMIT pathChanged();
}

void NotificationStore::setStatus(Status status, const QString &backupPath)
{
    if (status == m_status && backupPath == m_backupPath) {
        return;
    }
    m_status = status;
    m_backupPath = backupPath;
    m_warnedHeld = false;
    Q_EMIT statusChanged();
}

QJsonObject NotificationStore::load()
{
    if (m_path.isEmpty()) {
        qCWarning(lcStore) << "load without a path";
        return history();
    }
    // a reload: the old engine's store is still alive and may hold changes from its last moments
    const QList<NotificationStore *> others = stores().values(m_path);
    for (NotificationStore *other : others) {
        if (other != this) {
            other->flush();
        }
    }
    QFile file(m_path);
    if (!file.exists()) {
        setStatus(Status::Missing);
        return history();
    }
    if (!file.open(QIODevice::ReadOnly)) {
        qCWarning(lcStore) << m_path << "can't be read (" << file.errorString()
                           << "): the history starts empty and the file is left alone";
        setStatus(Status::Unreadable);
        return history();
    }
    const QByteArray contents = file.read(kMaxBytes + 1);
    file.close();
    QString problem;
    QJsonParseError parsed{};
    const QJsonDocument document = QJsonDocument::fromJson(contents, &parsed);
    const QJsonObject root = document.object();
    if (contents.size() > kMaxBytes) {
        problem = u"over %1 bytes"_s.arg(kMaxBytes);
    } else if (parsed.error != QJsonParseError::NoError) {
        problem = parsed.errorString();
    } else if (!document.isObject()) {
        problem = u"not a JSON object"_s;
    } else if (!root.value(u"items"_s).isArray()) {
        problem = u"no items list"_s;
    } else if (root.contains(u"version"_s) && !root.value(u"version"_s).isDouble()) {
        problem = u"a version that isn't a number"_s;
    }
    if (!problem.isEmpty()) {
        const QString backup = moveAside();
        if (backup.isEmpty()) {
            setStatus(Status::Unreadable);
            return history();
        }
        qCWarning(lcStore) << m_path << "doesn't parse (" << problem << "): moved to" << backup
                           << "and the history starts empty";
        setStatus(Status::Corrupt, backup);
        return history();
    }
    qsizetype dropped = 0;
    const QJsonArray items = usable(root.value(u"items"_s).toArray(), dropped);
    if (dropped > 0) {
        qCWarning(lcStore) << m_path << ":" << dropped << "entries without a key or time were left out";
    }
    // no version: the format before versions, which is version 1's
    const int version = root.value(u"version"_s).toInt(kVersion);
    if (version > kVersion) {
        qCWarning(lcStore) << m_path << "is version" << version << "(this Oblio knows" << kVersion
                           << "): read, never written";
        setStatus(Status::Newer);
    } else {
        setStatus(Status::Loaded);
    }
    return history(items, root.value(u"readAt"_s).toDouble(0));
}

QString NotificationStore::moveAside()
{
    const QString stamp = QDateTime::currentDateTime().toString(u"yyyyMMdd-HHmmss"_s);
    const QString base = m_path + u".bak-"_s + stamp;
    constexpr int kTries = 100;
    for (int i = 1; i <= kTries; ++i) {
        QString name = i == 1 ? base : base + u'-' + QString::number(i);
        // rename never replaces an existing file
        if (QFile::exists(name)) {
            continue;
        }
        QFile file(m_path);
        if (file.rename(name)) {
            return name;
        }
        qCWarning(lcStore) << m_path << "doesn't parse and can't be moved aside (" << file.errorString()
                           << "): left alone, never written";
        return {};
    }
    qCWarning(lcStore) << m_path << "doesn't parse and every backup name is taken: left alone, never written";
    return {};
}

void NotificationStore::save(const QJsonArray &items, double readAt)
{
    if (m_status == Status::NotLoaded) {
        qCWarning(lcStore) << "save before load: ignored (it would replace a file nobody read)";
        return;
    }
    if (held()) {
        if (!m_warnedHeld) {
            qCWarning(lcStore) << m_path << "is held (a newer version or unreadable): the history isn't saved";
            m_warnedHeld = true;
        }
        return;
    }
    m_pending = snapshot(items, readAt);
    if (!m_delay.isActive()) {
        m_delay.start();
    }
}

QByteArray NotificationStore::encode(const QJsonArray &items, double readAt)
{
    return bytes(snapshot(items, readAt));
}

QString NotificationStore::write(const QString &path, const QByteArray &bytes)
{
    const QFileInfo info(path);
    if (!QDir().mkpath(info.absolutePath())) {
        return u"can't make "_s + info.absolutePath();
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        return file.errorString();
    }
    return {};
}

void NotificationStore::startWrite()
{
    if (!m_pending || m_writing) {
        return;
    }
    QJsonObject object = *m_pending;
    m_pending.reset();
    m_writing = true;
    m_writer.setFuture(QtConcurrent::run([path = m_path, object] { return write(path, bytes(object)); }));
}

void NotificationStore::finishWrite(const QString &error, bool next)
{
    m_writing = false;
    if (!error.isEmpty()) {
        qCWarning(lcStore) << "the history couldn't be written to" << m_path << ":" << error;
        Q_EMIT saveFailed(error);
    }
    Q_EMIT written();
    if (next && m_pending && !m_delay.isActive()) {
        startWrite();
    }
}

void NotificationStore::flush()
{
    m_delay.stop();
    if (m_writing) {
        m_writer.waitForFinished();
        finishWrite(m_writer.result(), false);
    }
    if (m_pending) {
        const QByteArray contents = bytes(*m_pending);
        m_pending.reset();
        finishWrite(write(m_path, contents), false);
    }
}

} // namespace Oblio::Core
