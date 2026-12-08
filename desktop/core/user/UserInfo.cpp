// SPDX-License-Identifier: GPL-3.0-or-later
#include "UserInfo.h"

#include <QFile>
#include <QLoggingCategory>
#include <QtConcurrent/QtConcurrentRun>

#include <cerrno>
#include <pwd.h>
#include <unistd.h>

#include <utility>
#include <vector>

namespace Oblio::Core {

Q_STATIC_LOGGING_CATEGORY(lcUser, "oblio.core.user", QtWarningMsg)

namespace {

// getpwuid_r's buffer: its suggested size (or this when it has none), doubled while too small, up to a limit
// no real entry reaches
constexpr std::size_t kDefaultBuffer = 4096;
constexpr std::size_t kMaxBuffer = std::size_t{1} << 20U;

std::size_t suggestedBuffer()
{
    const long size = ::sysconf(_SC_GETPW_R_SIZE_MAX);
    return size > 0 ? static_cast<std::size_t>(size) : kDefaultBuffer;
}

// getpwuid_r(3): these, or 0 with no result, mean "no such user"
bool isMissing(int code)
{
    return code == 0 || code == ENOENT || code == ESRCH || code == EBADF || code == EPERM;
}

} // namespace

UserInfo::UserInfo(QObject *parent)
    : UserInfo(Uid{::geteuid()}, parent)
{
}

UserInfo::UserInfo(Uid uid, QObject *parent)
    : QObject(parent)
    , m_uid(uid)
{
    connect(&m_lookup, &QFutureWatcher<Entry>::finished, this, [this] { apply(m_lookup.result()); });
    m_lookup.setFuture(QtConcurrent::run(&UserInfo::lookup, uid));
}

UserInfo::Entry UserInfo::lookup(Uid uid)
{
    std::vector<char> buffer(suggestedBuffer());
    passwd pw{};
    passwd *found = nullptr;
    int code = 0;
    while ((code = ::getpwuid_r(static_cast<uid_t>(uid), &pw, buffer.data(), buffer.size(), &found)) == ERANGE
           && buffer.size() < kMaxBuffer) {
        buffer.resize(buffer.size() * 2);
    }
    Entry entry;
    if (found == nullptr) {
        entry.error = isMissing(code) ? Error::NotFound : Error::LookupFailed;
        entry.code = code;
        return entry;
    }
    entry.name = QString::fromLocal8Bit(pw.pw_name);
    entry.fullName = fullNameFromGecos(QString::fromLocal8Bit(pw.pw_gecos));
    entry.home = QFile::decodeName(pw.pw_dir);
    return entry;
}

QString UserInfo::fullNameFromGecos(const QString &gecos)
{
    return gecos.section(u',', 0, 0).trimmed();
}

void UserInfo::apply(const Entry &entry)
{
    if (entry.error == Error::NotFound) {
        qCWarning(lcUser) << "no passwd entry for uid" << static_cast<uid_t>(m_uid);
    } else if (entry.error == Error::LookupFailed) {
        qCWarning(lcUser) << "passwd lookup for uid" << static_cast<uid_t>(m_uid) << "failed:"
                          << qt_error_string(entry.code);
    }
    const Entry old = std::exchange(m_entry, entry);
    if (old.name != m_entry.name) {
        Q_EMIT nameChanged();
    }
    if (old.fullName != m_entry.fullName) {
        Q_EMIT fullNameChanged();
    }
    if (old.home != m_entry.home) {
        Q_EMIT homeChanged();
    }
    if (old.error != m_entry.error) {
        Q_EMIT errorChanged();
    }
    const bool available = m_entry.error == Error::None;
    if (available != m_available) {
        m_available = available;
        Q_EMIT availableChanged();
    }
}

} // namespace Oblio::Core
