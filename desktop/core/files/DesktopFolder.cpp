// SPDX-License-Identifier: GPL-3.0-or-later
#include "DesktopFolder.h"

#include "FolderWorker.h"
#include "Thumbnails.h"

#include <QDateTime>
#include <QSet>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace Oblio::Core {

namespace {

QList<int> changedRoles(const FileEntry &a, const FileEntry &b)
{
    using R = DesktopFolder::Role;
    QList<int> roles;
    const auto check = [&roles](bool differs, R role) {
        if (differs) {
            roles.append(DesktopFolder::role(role));
        }
    };
    check(a.path != b.path, R::PathRole);
    check(a.uri != b.uri, R::UriRole);
    check(a.name != b.name, R::NameRole);
    check(a.display != b.display, R::DisplayRole);
    check(a.isDir != b.isDir, R::IsDirRole);
    check(a.hidden != b.hidden, R::HiddenRole);
    check(a.canExecute != b.canExecute, R::CanExecuteRole);
    check(a.trusted() != b.trusted(), R::TrustedRole);
    check(a.isLauncher() != b.isLauncher(), R::IsLauncherRole);
    check(a.size != b.size, R::SizeRole);
    check(a.modifiedUsec != b.modifiedUsec, R::ModifiedRole);
    check(a.contentType != b.contentType, R::ContentTypeRole);
    check(a.icons != b.icons, R::IconsRole);
    check(a.thumb != b.thumb, R::ThumbnailRole);
    check(a.launcher.name != b.launcher.name, R::LauncherNameRole);
    check(a.launcher.icon != b.launcher.icon, R::LauncherIconRole);
    check(a.launcher.takesFiles != b.launcher.takesFiles, R::LauncherTakesFilesRole);
    return roles;
}

} // namespace

DesktopFolder::DesktopFolder(QObject *parent)
    : QAbstractListModel(parent)
    , m_thumbnails(std::make_unique<Thumbnails>())
{
    m_removal.setSingleShot(true);
    connect(&m_removal, &QTimer::timeout, this, &DesktopFolder::removeDue);
    m_restart.setSingleShot(true);
    m_restart.setInterval(0);
    connect(&m_restart, &QTimer::timeout, this, &DesktopFolder::restart);
    connect(m_thumbnails.get(), &Thumbnails::made, this, [this](const QByteArray &name) {
        if (m_worker) {
            m_worker->refresh(name);
        }
    });
}

DesktopFolder::~DesktopFolder()
{
    // joins the worker: no batch is sent after this
    m_worker.reset();
}

void DesktopFolder::setPath(const QString &path)
{
    if (path == m_path) {
        return;
    }
    m_path = path;
    Q_EMIT pathChanged();
    m_restart.start();
}

void DesktopFolder::setActive(bool active)
{
    if (active == m_active) {
        return;
    }
    m_active = active;
    Q_EMIT activeChanged();
    m_restart.start();
}

void DesktopFolder::setRemoveDelay(int ms)
{
    ms = std::max(0, ms);
    if (ms == m_removeDelay) {
        return;
    }
    m_removeDelay = ms;
    Q_EMIT removeDelayChanged();
}

void DesktopFolder::setThumbnailDir(const QString &dir)
{
    if (dir == m_thumbnailDir) {
        return;
    }
    m_thumbnailDir = dir;
    m_thumbnails->setDir(dir);
    Q_EMIT thumbnailDirChanged();
    m_restart.start();
}

void DesktopFolder::restart()
{
    ++m_generation;
    m_worker.reset();
    m_thumbnails->clear();
    m_removal.stop();
    if (!m_rows.isEmpty()) {
        beginResetModel();
        m_rows.clear();
        m_byName.clear();
        m_byPath.clear();
        endResetModel();
        Q_EMIT countChanged();
    }
    if (!m_active || m_path.isEmpty()) {
        setStatus(Status::Idle);
        return;
    }
    setStatus(Status::Loading);
    const quint64 generation = m_generation;
    m_worker = std::make_unique<FolderWorker>(m_path, m_thumbnailDir, [this, generation](FolderBatch &&batch) {
        // on the worker thread; `this` outlives the worker (its destructor joins it)
        QMetaObject::invokeMethod(
            this, [this, generation, batch = std::move(batch)] { apply(generation, batch); }, Qt::QueuedConnection);
    });
}

void DesktopFolder::apply(quint64 generation, const FolderBatch &batch)
{
    if (generation != m_generation) {
        return;
    }
    QStringList touched;
    switch (batch.kind) {
    case FolderBatch::Kind::Listing:
        applyListing(batch.entries, touched);
        setStatus(Status::Ready);
        break;
    case FolderBatch::Kind::Missing:
        for (int row = 0; row < m_rows.size(); ++row) {
            markGone(row, touched);
        }
        setStatus(Status::Missing);
        break;
    case FolderBatch::Kind::Failed:
        setStatus(Status::Failed, batch.error);
        break;
    case FolderBatch::Kind::Changes:
        for (const auto &[from, entry] : batch.renamed) {
            const int row = m_byName.value(from, -1);
            const int over = m_byName.value(entry.rawName, -1);
            if (row < 0) {
                upsert(entry, touched);
                continue;
            }
            if (over >= 0 && over != row) {
                // renamed over another file: that one is gone at once
                touched.append(m_rows.at(over).entry.path);
                dropRows({over});
            }
            const int at = m_byName.value(from);
            Row &r = *std::next(m_rows.begin(), at);
            const QString old = r.entry.path;
            const QList<int> roles = changedRoles(r.entry, entry);
            r.entry = entry;
            r.gone = false;
            reindex();
            Q_EMIT dataChanged(index(at), index(at), roles + QList<int>{role(Role::GoneRole)});
            Q_EMIT renamed(old, entry.path);
            touched << old << entry.path;
            wantThumbnail(entry);
        }
        for (const FileEntry &entry : batch.entries) {
            upsert(entry, touched);
        }
        for (const QByteArray &name : batch.removed) {
            const int row = m_byName.value(name, -1);
            if (row >= 0) {
                markGone(row, touched);
            }
        }
        removeDue();
        break;
    }
    if (batch.kind == FolderBatch::Kind::Listing) {
        QSet<QString> keep;
        for (const Row &r : std::as_const(m_rows)) {
            if (r.entry.contentType.startsWith(u"video/"_s)) {
                keep.insert(FileReader::madeThumbnailName(r.entry.uri, r.entry.modifiedUsec));
            }
        }
        m_thumbnails->prune(keep);
    }
    if (!touched.isEmpty()) {
        touched.removeDuplicates();
        Q_EMIT changed(touched);
    }
    if (batch.kind == FolderBatch::Kind::Listing) {
        Q_EMIT listed();
    }
}

void DesktopFolder::applyListing(const QList<FileEntry> &entries, QStringList &touched)
{
    QSet<QByteArray> names;
    names.reserve(entries.size());
    for (const FileEntry &entry : entries) {
        names.insert(entry.rawName);
    }
    for (int row = 0; row < m_rows.size(); ++row) {
        if (!names.contains(m_rows.at(row).entry.rawName) && !m_rows.at(row).gone) {
            markGone(row, touched);
        }
    }
    // new files as one block (a first listing of 5k files is one insert)
    QList<FileEntry> fresh;
    for (const FileEntry &entry : entries) {
        if (m_byName.contains(entry.rawName)) {
            upsert(entry, touched);
        } else {
            fresh.append(entry);
        }
    }
    if (!fresh.isEmpty()) {
        const auto first = static_cast<int>(m_rows.size());
        beginInsertRows({}, first, first + static_cast<int>(fresh.size()) - 1);
        for (const FileEntry &entry : std::as_const(fresh)) {
            m_rows.append(Row{entry});
            touched.append(entry.path);
        }
        reindex();
        endInsertRows();
        Q_EMIT countChanged();
        for (const FileEntry &entry : std::as_const(fresh)) {
            wantThumbnail(entry);
        }
    }
    removeDue();
}

void DesktopFolder::upsert(const FileEntry &entry, QStringList &touched)
{
    const int row = m_byName.value(entry.rawName, -1);
    if (row < 0) {
        const auto at = static_cast<int>(m_rows.size());
        beginInsertRows({}, at, at);
        m_rows.append(Row{entry});
        m_byName.insert(entry.rawName, at);
        m_byPath.insert(entry.path, at);
        endInsertRows();
        Q_EMIT countChanged();
        touched.append(entry.path);
        wantThumbnail(entry);
        return;
    }
    Row &r = *std::next(m_rows.begin(), row);
    QList<int> roles = changedRoles(r.entry, entry);
    if (r.gone) {
        r.gone = false;
        roles.append(role(Role::GoneRole));
    }
    if (roles.isEmpty()) {
        return;
    }
    r.entry = entry;
    Q_EMIT dataChanged(index(row), index(row), roles);
    touched.append(entry.path);
    wantThumbnail(entry);
}

void DesktopFolder::markGone(int row, QStringList &touched)
{
    Row &r = *std::next(m_rows.begin(), row);
    if (r.gone) {
        return;
    }
    r.gone = true;
    r.removeAt = QDateTime::currentMSecsSinceEpoch() + m_removeDelay;
    touched.append(r.entry.path);
    Q_EMIT dataChanged(index(row), index(row), {role(Role::GoneRole)});
    scheduleRemoval();
}

void DesktopFolder::scheduleRemoval()
{
    qint64 next = -1;
    for (const Row &r : std::as_const(m_rows)) {
        if (r.gone && (next < 0 || r.removeAt < next)) {
            next = r.removeAt;
        }
    }
    if (next < 0) {
        m_removal.stop();
        return;
    }
    m_removal.start(static_cast<int>(std::max<qint64>(0, next - QDateTime::currentMSecsSinceEpoch())));
}

void DesktopFolder::removeDue()
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    QList<int> due;
    QStringList touched;
    for (int row = 0; row < m_rows.size(); ++row) {
        if (m_rows.at(row).gone && m_rows.at(row).removeAt <= now) {
            due.append(row);
            touched.append(m_rows.at(row).entry.path);
        }
    }
    if (!due.isEmpty()) {
        dropRows(due);
        Q_EMIT changed(touched);
    }
    scheduleRemoval();
}

void DesktopFolder::dropRows(QList<int> rows)
{
    std::ranges::sort(rows, std::greater<>());
    for (const int row : std::as_const(rows)) {
        beginRemoveRows({}, row, row);
        m_rows.removeAt(row);
        endRemoveRows();
    }
    reindex();
    Q_EMIT countChanged();
}

void DesktopFolder::reindex()
{
    m_byName.clear();
    m_byPath.clear();
    m_byName.reserve(m_rows.size());
    m_byPath.reserve(m_rows.size());
    for (int row = 0; row < m_rows.size(); ++row) {
        m_byName.insert(m_rows.at(row).entry.rawName, row);
        m_byPath.insert(m_rows.at(row).entry.path, row);
    }
}

void DesktopFolder::setStatus(Status status, const QString &error)
{
    if (error != m_error) {
        m_error = error;
        Q_EMIT errorChanged();
    }
    if (status != m_status) {
        m_status = status;
        Q_EMIT statusChanged();
    }
}

void DesktopFolder::wantThumbnail(const FileEntry &entry)
{
    if (entry.wantsThumbnail) {
        m_thumbnails->want(entry);
    }
}

int DesktopFolder::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
}

QVariant DesktopFolder::data(const QModelIndex &index, int role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid | CheckIndexOption::ParentIsInvalid)) {
        return {};
    }
    const Row &r = m_rows.at(index.row());
    const FileEntry &e = r.entry;
    if (role == Qt::DisplayRole) {
        return e.display;
    }
    switch (static_cast<Role>(role)) {
    case Role::DisplayRole: return e.display;
    case Role::PathRole: return e.path;
    case Role::UriRole: return e.uri;
    case Role::NameRole: return e.name;
    case Role::IsDirRole: return e.isDir;
    case Role::HiddenRole: return e.hidden;
    case Role::CanExecuteRole: return e.canExecute;
    case Role::TrustedRole: return e.trusted();
    case Role::IsLauncherRole: return e.isLauncher();
    case Role::SizeRole: return static_cast<double>(e.size);
    case Role::ModifiedRole: return static_cast<double>(e.modifiedUsec);
    case Role::ContentTypeRole: return e.contentType;
    case Role::IconsRole: return e.icons;
    case Role::ThumbnailRole: return e.thumb;
    case Role::LauncherNameRole: return e.launcher.name;
    case Role::LauncherIconRole: return e.launcher.icon;
    case Role::LauncherTakesFilesRole: return e.launcher.takesFiles;
    case Role::GoneRole: return r.gone;
    }
    return {};
}

QHash<int, QByteArray> DesktopFolder::roleNames() const
{
    return {
        {role(Role::PathRole), "path"},
        {role(Role::UriRole), "uri"},
        {role(Role::NameRole), "name"},
        {role(Role::DisplayRole), "display"},
        {role(Role::IsDirRole), "isDir"},
        {role(Role::HiddenRole), "hidden"},
        {role(Role::CanExecuteRole), "canExecute"},
        {role(Role::TrustedRole), "trusted"},
        {role(Role::IsLauncherRole), "isLauncher"},
        {role(Role::SizeRole), "size"},
        {role(Role::ModifiedRole), "modified"},
        {role(Role::ContentTypeRole), "contentType"},
        {role(Role::IconsRole), "icons"},
        {role(Role::ThumbnailRole), "thumbnail"},
        {role(Role::LauncherNameRole), "launcherName"},
        {role(Role::LauncherIconRole), "launcherIcon"},
        {role(Role::LauncherTakesFilesRole), "launcherTakesFiles"},
        {role(Role::GoneRole), "gone"},
    };
}

QVariantMap DesktopFolder::get(const QString &path) const
{
    const int row = m_byPath.value(path, -1);
    if (row < 0) {
        return {};
    }
    QVariantMap map = m_rows.at(row).entry.toMap();
    map.insert(u"gone"_s, m_rows.at(row).gone);
    return map;
}

QVariantMap DesktopFolder::all() const
{
    QVariantMap map;
    for (const Row &r : std::as_const(m_rows)) {
        if (!r.gone) {
            QVariantMap entry = r.entry.toMap();
            entry.insert(u"gone"_s, false);
            map.insert(r.entry.path, entry);
        }
    }
    return map;
}

int DesktopFolder::indexOf(const QString &path) const
{
    return m_byPath.value(path, -1);
}

void DesktopFolder::refresh(const QString &path)
{
    const int row = m_byPath.value(path, -1);
    if (row >= 0 && m_worker) {
        m_worker->refresh(m_rows.at(row).entry.rawName);
    }
}

} // namespace Oblio::Core
