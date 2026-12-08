// SPDX-License-Identifier: GPL-3.0-or-later
// DesktopFolder (QML element, one per Desktop service): the files of one folder as a list model, read with GIO the
// way Files reads them, kept current from GIO's file monitor.
// Owns: a FolderWorker (its thread watches and reads the folder) while active, and Thumbnails (videos' pictures).
// Exposes: one row per file (roles below); rows appear only after a COMPLETE listing (status Ready), then change one
// by one: a changed file's row is read again alone, a renamed file keeps its row (renamed signal), a removed one
// stays `gone` for removeDelay ms (so a view can fade it) and then goes. `changed(paths)` names every path a batch
// touched (get(path) has the new state, or nothing). Files FileOps is still writing (.oblio-part-*) never show.
// Fails: status Missing (no such folder: watched until it's made), Failed (can't be listed: `error`, a warning in
// oblio.core.files). Neither drops anything a view keeps by name: only a Ready listing says a file is gone.
// Reload: a new engine makes a new one; the old one's worker is stopped and joined when it is destroyed.
#pragma once

#include "FileEntry.h"

#include <QAbstractListModel>
#include <QHash>
#include <QList>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

#include <memory>

namespace Oblio::Core {

class FolderWorker;
struct FolderBatch;
class Thumbnails;

class DesktopFolder : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString path READ path WRITE setPath NOTIFY pathChanged FINAL)
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged FINAL)
    Q_PROPERTY(int removeDelay READ removeDelay WRITE setRemoveDelay NOTIFY removeDelayChanged FINAL)
    Q_PROPERTY(QString thumbnailDir READ thumbnailDir WRITE setThumbnailDir NOTIFY thumbnailDirChanged FINAL)
    Q_PROPERTY(Status status READ status NOTIFY statusChanged FINAL)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged FINAL)
    Q_PROPERTY(int count READ count NOTIFY countChanged FINAL)

public:
    enum class Status { Idle, Loading, Ready, Missing, Failed };
    Q_ENUM(Status)

    enum class Role {
        PathRole = Qt::UserRole + 1,
        UriRole,
        NameRole,
        DisplayRole,
        IsDirRole,
        HiddenRole,
        CanExecuteRole,
        TrustedRole,
        IsLauncherRole,
        SizeRole,
        ModifiedRole, // usec
        ContentTypeRole,
        IconsRole,
        ThumbnailRole,
        LauncherNameRole,
        LauncherIconRole,
        LauncherTakesFilesRole,
        GoneRole,
    };
    Q_ENUM(Role)
    [[nodiscard]] static constexpr int role(Role r) { return static_cast<int>(r); }

    explicit DesktopFolder(QObject *parent = nullptr);
    DesktopFolder(const DesktopFolder &) = delete;
    DesktopFolder &operator=(const DesktopFolder &) = delete;
    DesktopFolder(DesktopFolder &&) = delete;
    DesktopFolder &operator=(DesktopFolder &&) = delete;
    ~DesktopFolder() override;

    [[nodiscard]] QString path() const { return m_path; }
    void setPath(const QString &path);
    [[nodiscard]] bool active() const { return m_active; }
    void setActive(bool active);
    [[nodiscard]] int removeDelay() const { return m_removeDelay; }
    void setRemoveDelay(int ms);
    [[nodiscard]] QString thumbnailDir() const { return m_thumbnailDir; }
    void setThumbnailDir(const QString &dir);
    [[nodiscard]] Status status() const { return m_status; }
    [[nodiscard]] QString error() const { return m_error; }
    [[nodiscard]] int count() const { return static_cast<int>(m_rows.size()); }

    [[nodiscard]] int rowCount(const QModelIndex &parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex &index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    // a file's state as a map (FileEntry::toMap + gone), or an empty map
    Q_INVOKABLE [[nodiscard]] QVariantMap get(const QString &path) const;
    // every file's (gone ones left out), by path: for a whole new listing
    Q_INVOKABLE [[nodiscard]] QVariantMap all() const;
    Q_INVOKABLE [[nodiscard]] int indexOf(const QString &path) const;
    // read one file again (a change no monitor reports: its "Allow Launching" mark)
    Q_INVOKABLE void refresh(const QString &path);

Q_SIGNALS:
    void pathChanged();
    void activeChanged();
    void removeDelayChanged();
    void thumbnailDirChanged();
    void statusChanged();
    void errorChanged();
    void countChanged();
    // after a complete listing was applied
    void listed();
    // a file renamed, inside the folder: same row, new path (sent before `changed` names both)
    void renamed(const QString &from, const QString &to);
    // the paths one batch added, changed, made gone or removed
    void changed(const QStringList &paths);

private:
    struct Row {
        FileEntry entry;
        bool gone = false;
        qint64 removeAt = 0; // msecs since epoch, while gone
    };

    void restart();
    void apply(quint64 generation, const FolderBatch &batch);
    void applyListing(const QList<FileEntry> &entries, QStringList &touched);
    void upsert(const FileEntry &entry, QStringList &touched);
    void markGone(int row, QStringList &touched);
    void removeDue();
    void scheduleRemoval();
    void dropRows(QList<int> rows);
    void reindex();
    void setStatus(Status status, const QString &error = {});
    void wantThumbnail(const FileEntry &entry);

    QString m_path;
    bool m_active = false;
    int m_removeDelay = 0;
    QString m_thumbnailDir;
    Status m_status = Status::Idle;
    QString m_error;
    QList<Row> m_rows;
    QHash<QByteArray, int> m_byName;
    QHash<QString, int> m_byPath;
    QTimer m_removal;
    // setting path, active and the thumbnail folder in a row restarts once
    QTimer m_restart;
    // batches of an older worker (before a restart) are dropped
    quint64 m_generation = 0;
    std::unique_ptr<FolderWorker> m_worker;
    std::unique_ptr<Thumbnails> m_thumbnails;
};

} // namespace Oblio::Core
