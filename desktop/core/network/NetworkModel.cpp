// SPDX-License-Identifier: GPL-3.0-or-later
#include "NetworkModel.h"

#include <QSet>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace Oblio::Core {

int NetworkModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : count();
}

QVariant NetworkModel::data(const QModelIndex &index, int role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid | CheckIndexOption::ParentIsInvalid)) {
        return {};
    }
    const Row &row = m_rows.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
    case NameRole:
        return row.name;
    case PathRole:
        return row.path;
    case SecurityRole:
        return static_cast<int>(row.security);
    case StrengthRole:
        return row.strength;
    case KnownRole:
        return row.known;
    case ConnectedRole:
        return row.connected;
    default:
        return {};
    }
}

QHash<int, QByteArray> NetworkModel::roleNames() const
{
    return {{PathRole, "path"},         {NameRole, "name"}, {SecurityRole, "security"}, {StrengthRole, "strength"},
            {KnownRole, "known"},       {ConnectedRole, "connected"}};
}

NetworkModel::Security NetworkModel::securityOf(const QString &iwdType)
{
    if (iwdType == u"open"_s) {
        return Security::Open;
    }
    return iwdType == u"8021x"_s ? Security::Enterprise : Security::Psk;
}

void NetworkModel::update(qsizetype at, const Row &row)
{
    Row &old = m_rows[at];
    QList<int> roles;
    if (old.name != row.name) {
        roles << NameRole << Qt::DisplayRole;
    }
    if (old.security != row.security) {
        roles << SecurityRole;
    }
    if (old.strength != row.strength) {
        roles << StrengthRole;
    }
    if (old.known != row.known) {
        roles << KnownRole;
    }
    if (old.connected != row.connected) {
        roles << ConnectedRole;
    }
    if (roles.isEmpty()) {
        return;
    }
    old = row;
    const QModelIndex changed = index(static_cast<int>(at));
    Q_EMIT dataChanged(changed, changed, roles);
}

void NetworkModel::apply(const QList<Row> &rows)
{
    const qsizetype before = m_rows.size();
    QSet<QString> wanted;
    wanted.reserve(rows.size());
    for (const Row &row : rows) {
        wanted.insert(row.path);
    }
    for (auto at = m_rows.size() - 1; at >= 0; --at) {
        if (!wanted.contains(m_rows.at(at).path)) {
            beginRemoveRows({}, static_cast<int>(at), static_cast<int>(at));
            m_rows.removeAt(at);
            endRemoveRows();
        }
    }
    for (qsizetype at = 0; at < rows.size(); ++at) {
        const Row &row = rows.at(at);
        if (at < m_rows.size() && m_rows.at(at).path == row.path) {
            update(at, row);
            continue;
        }
        const auto found = std::find_if(m_rows.cbegin() + at, m_rows.cend(),
                                        [&row](const Row &old) { return old.path == row.path; });
        if (found != m_rows.cend()) {
            const auto from = static_cast<int>(found - m_rows.cbegin());
            beginMoveRows({}, from, from, {}, static_cast<int>(at));
            m_rows.move(from, at);
            endMoveRows();
            update(at, row);
        } else {
            beginInsertRows({}, static_cast<int>(at), static_cast<int>(at));
            m_rows.insert(at, row);
            endInsertRows();
        }
    }
    if (m_rows.size() != before) {
        Q_EMIT countChanged();
    }
}

} // namespace Oblio::Core
