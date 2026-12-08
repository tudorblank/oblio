// SPDX-License-Identifier: GPL-3.0-or-later
// UserInfo (QML singleton): who is logged in, from the passwd database (NSS: files, LDAP, sssd...).
// Owns: one lookup of the effective user, started when it is made, run on Qt's thread pool (NSS can block).
// Exposes: name, fullName (the first GECOS field), home; `available` once the entry is in; `error`.
// Fails: error NotFound (no entry for the uid) or LookupFailed (NSS error), a warning in oblio.core.user; the
// strings stay empty and `available` false.
// Reload: a new engine makes a new UserInfo and a new lookup; an answer for a destroyed one is dropped.
#pragma once

#include <QFutureWatcher>
#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

#include <sys/types.h>

namespace Oblio::Core {

class UserInfo : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QString name READ name NOTIFY nameChanged FINAL)
    Q_PROPERTY(QString fullName READ fullName NOTIFY fullNameChanged FINAL)
    Q_PROPERTY(QString home READ home NOTIFY homeChanged FINAL)
    Q_PROPERTY(bool available READ available NOTIFY availableChanged FINAL)
    Q_PROPERTY(Error error READ error NOTIFY errorChanged FINAL)

public:
    enum class Error { None, NotFound, LookupFailed };
    Q_ENUM(Error)

    enum class Uid : uid_t {};

    // what one lookup found
    struct Entry {
        QString name;
        QString fullName;
        QString home;
        Error error = Error::None;
        int code = 0; // the errno of a failed lookup
    };

    // the effective user (what QML gets)
    explicit UserInfo(QObject *parent = nullptr);
    // any account (tests)
    explicit UserInfo(Uid uid, QObject *parent = nullptr);

    [[nodiscard]] QString name() const { return m_entry.name; }
    [[nodiscard]] QString fullName() const { return m_entry.fullName; }
    [[nodiscard]] QString home() const { return m_entry.home; }
    [[nodiscard]] bool available() const { return m_available; }
    [[nodiscard]] Error error() const { return m_entry.error; }

    // blocking (NSS): the passwd entry of uid; call it off the GUI thread
    [[nodiscard]] static Entry lookup(Uid uid);
    // the full name in a GECOS field: its first comma-separated part, trimmed
    [[nodiscard]] static QString fullNameFromGecos(const QString &gecos);

Q_SIGNALS:
    void nameChanged();
    void fullNameChanged();
    void homeChanged();
    void availableChanged();
    void errorChanged();

private:
    void apply(const Entry &entry);

    Uid m_uid;
    // the lookup's answer comes back through it; destroyed with this object, so a late answer is dropped
    QFutureWatcher<Entry> m_lookup;
    Entry m_entry;
    bool m_available = false;
};

} // namespace Oblio::Core
