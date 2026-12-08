// SPDX-License-Identifier: GPL-3.0-or-later
// NotificationStore (QML element, one per Notifications service): the notification history's file.
// Owns: one JSON file { version, items, readAt }. Nobody else writes it, so it isn't watched.
// Exposes: load(), synchronous, once at start (about 25 KB at the shell's 100-entry cap, parsed in 0.3 ms, measured;
//   a file over kMaxBytes counts as broken); save(items, readAt) keeps a snapshot and writes the newest one at most
//   once per kSaveDelayMs, on Qt's thread pool, with QSaveFile (a killed shell leaves the old file or the new one,
//   never half of one); status, held, backupPath.
// Fails: a file that doesn't parse is renamed to <name>.bak-YYYYMMDD-HHMMSS (never over another file) and the history
//   starts empty; a newer version or an unreadable file is left as it is and never written (held); a failed write
//   emits saveFailed. Each with a warning in oblio.core.notifications.
// Reload: the new engine's store makes the old one write what it still holds before it reads the file; a destroyed
//   store waits for its running write and writes its last snapshot. A killed shell (SIGTERM runs no destructors) loses
//   at most the last kSaveDelayMs of changes.
#pragma once

#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <optional>

namespace Oblio::Core {

class NotificationStore : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString path READ path WRITE setPath NOTIFY pathChanged FINAL)
    Q_PROPERTY(Status status READ status NOTIFY statusChanged FINAL)
    Q_PROPERTY(bool held READ held NOTIFY statusChanged FINAL)
    Q_PROPERTY(QString backupPath READ backupPath NOTIFY statusChanged FINAL)

public:
    // what load() found: Missing = no file yet (a first start), Corrupt = moved to backupPath, Newer = written by a
    // newer Oblio, Unreadable = no permission or an I/O error; the last two are held
    enum class Status { NotLoaded, Missing, Loaded, Corrupt, Newer, Unreadable };
    Q_ENUM(Status)

    static constexpr int kVersion = 1;
    // a burst of notifications (20 in 153 ms, measured) is one or two writes
    static constexpr int kSaveDelayMs = 100;
    // 100 entries are about 25 KB; far past that it isn't a history this store wrote
    static constexpr qint64 kMaxBytes = qint64{4} * 1024 * 1024;

    explicit NotificationStore(QObject *parent = nullptr);
    ~NotificationStore() override;
    NotificationStore(const NotificationStore &) = delete;
    NotificationStore &operator=(const NotificationStore &) = delete;
    NotificationStore(NotificationStore &&) = delete;
    NotificationStore &operator=(NotificationStore &&) = delete;

    [[nodiscard]] QString path() const { return m_path; }
    void setPath(const QString &path);
    [[nodiscard]] Status status() const { return m_status; }
    [[nodiscard]] bool held() const { return m_status == Status::Newer || m_status == Status::Unreadable; }
    [[nodiscard]] QString backupPath() const { return m_backupPath; }

    // { items: [entries with a string key and a numeric time, newest first] (a JSON array), readAt: ms }; empty ones
    // when there is no usable file
    Q_INVOKABLE QVariantMap load();
    // keeps this as the newest history; written within kSaveDelayMs unless held
    Q_INVOKABLE void save(const QJsonArray &items, double readAt);
    // writes a waiting snapshot now and waits for it (a reload's handover, destruction, tests)
    void flush();

    // the file's contents for a history (what save() writes)
    [[nodiscard]] static QByteArray encode(const QJsonArray &items, double readAt);
    // blocking: writes bytes to path with QSaveFile; the error, empty when it worked
    [[nodiscard]] static QString write(const QString &path, const QByteArray &bytes);

Q_SIGNALS:
    void pathChanged();
    void statusChanged();
    // a write failed; the snapshot stays the newest and is written again with the next save
    void saveFailed(const QString &message);
    // a write finished (failed or not)
    void written();

private:
    void setStatus(Status status, const QString &backupPath = {});
    [[nodiscard]] QString moveAside();
    void startWrite();
    // next: start the write of a snapshot that came in meanwhile
    void finishWrite(const QString &error, bool next);

    QString m_path;
    Status m_status = Status::NotLoaded;
    QString m_backupPath;
    std::optional<QJsonObject> m_pending; // the newest snapshot not written yet
    QTimer m_delay;
    // the running write's error; destroyed with this object (the destructor waits for it first)
    QFutureWatcher<QString> m_writer;
    bool m_writing = false;
    bool m_warnedHeld = false;
};

} // namespace Oblio::Core
