// SPDX-License-Identifier: GPL-3.0-or-later
// UserInfo: the lookup against getpwuid_r itself, the GECOS parsing, the async publishing, a missing account.
#include "UserInfo.h"

#include <QSignalSpy>
#include <QTest>

#include <pwd.h>
#include <unistd.h>

using namespace Qt::StringLiterals;
using Oblio::Core::UserInfo;

namespace {
// no account has this uid: (uid_t)-1 is reserved, this one just below it
constexpr uid_t kMissingUid = static_cast<uid_t>(-2);
constexpr int kTimeoutMs = 5000;
} // namespace

class TestUserInfo : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void init() { QTest::failOnWarning(); }

    void gecos_data()
    {
        QTest::addColumn<QString>("gecos");
        QTest::addColumn<QString>("fullName");
        QTest::newRow("plain") << u"Ada Lovelace"_s << u"Ada Lovelace"_s;
        QTest::newRow("fields") << u"Ada Lovelace,Room 1,555,,"_s << u"Ada Lovelace"_s;
        QTest::newRow("spaces") << u"  Ada  ,x"_s << u"Ada"_s;
        QTest::newRow("empty") << QString() << QString();
        QTest::newRow("only commas") << u",,,"_s << QString();
        QTest::newRow("no name") << u",Room 1"_s << QString();
        QTest::newRow("non-ascii") << u"Ștefan Țăran,,"_s << u"Ștefan Țăran"_s;
    }
    void gecos()
    {
        QFETCH(QString, gecos);
        QFETCH(QString, fullName);
        QCOMPARE(UserInfo::fullNameFromGecos(gecos), fullName);
    }

    void lookupMatchesPasswd()
    {
        const passwd *pw = ::getpwuid(::geteuid());
        QVERIFY(pw != nullptr);
        const UserInfo::Entry entry = UserInfo::lookup(UserInfo::Uid{::geteuid()});
        QCOMPARE(entry.error, UserInfo::Error::None);
        QCOMPARE(entry.name, QString::fromLocal8Bit(pw->pw_name));
        QCOMPARE(entry.home, QString::fromLocal8Bit(pw->pw_dir));
        QCOMPARE(entry.fullName, UserInfo::fullNameFromGecos(QString::fromLocal8Bit(pw->pw_gecos)));
    }

    // a few more accounts, so a GECOS full name is seen even when this user has none
    void lookupOthers()
    {
        constexpr int kAccounts = 20;
        QList<uid_t> uids;
        ::setpwent();
        for (const passwd *pw = ::getpwent(); pw != nullptr && uids.size() < kAccounts; pw = ::getpwent()) {
            uids.append(pw->pw_uid);
        }
        ::endpwent();
        QVERIFY(!uids.isEmpty());
        for (const uid_t uid : std::as_const(uids)) {
            const passwd *pw = ::getpwuid(uid);
            QVERIFY(pw != nullptr);
            const UserInfo::Entry entry = UserInfo::lookup(UserInfo::Uid{uid});
            QCOMPARE(entry.name, QString::fromLocal8Bit(pw->pw_name));
            QCOMPARE(entry.fullName, UserInfo::fullNameFromGecos(QString::fromLocal8Bit(pw->pw_gecos)));
        }
    }

    void lookupMissing()
    {
        const UserInfo::Entry entry = UserInfo::lookup(UserInfo::Uid{kMissingUid});
        QCOMPARE(entry.error, UserInfo::Error::NotFound);
        QVERIFY(entry.name.isEmpty());
    }

    // the object starts empty and publishes the entry once, from the GUI thread
    void publishes()
    {
        UserInfo info;
        QCOMPARE(info.available(), false);
        QSignalSpy available(&info, &UserInfo::availableChanged);
        QSignalSpy name(&info, &UserInfo::nameChanged);
        QSignalSpy error(&info, &UserInfo::errorChanged);
        QVERIFY(available.wait(kTimeoutMs));
        QCOMPARE(info.available(), true);
        QCOMPARE(info.error(), UserInfo::Error::None);
        QCOMPARE(info.name(), QString::fromLocal8Bit(::getpwuid(::geteuid())->pw_name));
        QCOMPARE(name.count(), 1);
        QCOMPARE(error.count(), 0);
        QVERIFY(!info.home().isEmpty());
    }

    void missingAccount()
    {
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"no passwd entry for uid"_s));
        UserInfo info(UserInfo::Uid{kMissingUid});
        QSignalSpy error(&info, &UserInfo::errorChanged);
        QVERIFY(error.wait(kTimeoutMs));
        QCOMPARE(info.error(), UserInfo::Error::NotFound);
        QCOMPARE(info.available(), false);
        QVERIFY(info.name().isEmpty());
    }

    // destroyed before its answer arrives: the answer is dropped (ASan sees a use after free otherwise)
    void destroyedEarly()
    {
        constexpr int kDropped = 50;
        for (int i = 0; i < kDropped; ++i) {
            auto *info = new UserInfo;
            delete info;
        }
        UserInfo last;
        QSignalSpy available(&last, &UserInfo::availableChanged);
        QVERIFY(available.wait(kTimeoutMs));
    }
};

QTEST_GUILESS_MAIN(TestUserInfo)
#include "tst_userinfo.moc"
