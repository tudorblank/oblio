// SPDX-License-Identifier: GPL-3.0-or-later
// NetworkModel (QML, made only by Connectivity): the Wi-Fi networks in range, strongest first, one row per iwd network
// object (keyed by its path: two networks with one name and different security are two rows).
// Roles: path, name, security (Security), strength (0..4 bars), known (saved), connected.
// Changes arrive as the smallest model changes (removed, moved, inserted rows; dataChanged with only the roles that
// changed), never a reset. Reload: made and destroyed with its Connectivity.
#pragma once

#include <QAbstractListModel>
#include <QList>
#include <QString>
#include <QtQml/qqmlregistration.h>

namespace Oblio::Core {

class NetworkModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("the networks come from Connectivity.networks")
    Q_PROPERTY(int count READ count NOTIFY countChanged FINAL)

public:
    // Psk covers WEP too: both take a password; Enterprise (8021x) needs a setup Oblio doesn't offer
    enum class Security { Open, Psk, Enterprise };
    Q_ENUM(Security)

    enum class Role { PathRole = Qt::UserRole + 1, NameRole, SecurityRole, StrengthRole, KnownRole, ConnectedRole };
    Q_ENUM(Role)
    [[nodiscard]] static constexpr int role(Role r) { return static_cast<int>(r); }

    struct Row {
        QString path;
        QString name;
        Security security = Security::Psk;
        int strength = 0;
        bool known = false;
        bool connected = false;
    };

    using QAbstractListModel::QAbstractListModel;

    [[nodiscard]] int rowCount(const QModelIndex &parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex &index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;
    [[nodiscard]] int count() const { return static_cast<int>(m_rows.size()); }
    [[nodiscard]] const QList<Row> &rows() const { return m_rows; }

    // makes the rows equal to rows (paths unique) with the smallest changes
    void apply(const QList<Row> &rows);

    [[nodiscard]] static Security securityOf(const QString &iwdType);

Q_SIGNALS:
    void countChanged();

private:
    void update(qsizetype at, const Row &row);

    QList<Row> m_rows;
};

} // namespace Oblio::Core
