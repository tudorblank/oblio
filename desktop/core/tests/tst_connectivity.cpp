// SPDX-License-Identifier: GPL-3.0-or-later
// Connectivity and NetworkModel against a mock iwd + networkd on a private bus (NetworkMock.h): never the system bus.
// The process starts with dead system and session bus addresses, so nothing can reach the real ones; every test
// checks that the instance is on the mock bus before it acts.
#include "Connectivity.h"
#include "NetworkMock.h"

#include <QAbstractItemModelTester>
#include <QDBusObjectPath>
#include <QDBusPendingCall>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTest>

using namespace Qt::StringLiterals;
using Oblio::Core::Connectivity;
using Oblio::Core::NetworkModel;
using Error = Oblio::Core::Connectivity::Error;
using Phase = Oblio::Core::Connectivity::Phase;
using WifiState = Oblio::Core::Connectivity::WifiState;

namespace {

constexpr int kWaitMs = 5000;
constexpr int kSettleMs = 100; // long enough for the mock to have answered anything already sent
constexpr int kLateMs = 200;
constexpr int kEarlyOnes = 5;
// signals in 100ths of a dBm (iwd's unit), and the bars they show
constexpr int kStrongest = -4000; // 4
constexpr int kStronger = -5000;  // 4
constexpr int kStrong = -5500;    // 4
constexpr int kEdge = -6000;      // 4, right at the threshold
constexpr int kGood = -6500;      // 3
constexpr int kFair = -7000;      // 2
constexpr int kWeak = -8000;      // 1
const char *const kDeadBus = "unix:path=/nonexistent/oblio-test-bus";

QString netPath(const QString &ssid, const QString &type)
{
    return u"/net/connman/iwd/0/4/"_s + QString::fromLatin1(ssid.toUtf8().toHex()) + u'_' + type;
}

int rowOf(const NetworkModel *model, const QString &path)
{
    for (int i = 0; i < model->rowCount(); ++i) {
        if (model->rows().at(i).path == path) {
            return i;
        }
    }
    return -1;
}

QVariant role(const NetworkModel *model, const QString &path, NetworkModel::Role which)
{
    const int row = rowOf(model, path);
    return row < 0 ? QVariant() : model->data(model->index(row), NetworkModel::role(which));
}

} // namespace

class TestConnectivity : public QObject
{
    Q_OBJECT

    std::unique_ptr<NetworkMock> m_mock;

    // a Connectivity on the mock bus; aborts the whole run if it isn't there (an action must never reach a real iwd)
    std::unique_ptr<Connectivity> make(bool waitAvailable = true)
    {
        qputenv("OBLIO_NETWORK_BUS", m_mock->address().toUtf8());
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"on the test bus"_s));
        auto c = std::make_unique<Connectivity>();
        if (c->testBus() != m_mock->address() || !m_mock->address().startsWith(u"unix:path=/tmp/"_s)) {
            qFatal("not on the mock bus: refusing to go on");
        }
        new QAbstractItemModelTester(c->networks(), QAbstractItemModelTester::FailureReportingMode::QtTest, c.get());
        if (waitAvailable) {
            [&c] { QTRY_VERIFY_WITH_TIMEOUT(c->available(), kWaitMs); }();
        }
        return c;
    }

    void add(const QString &ssid, const QString &type, int signal, const QString &password = {}, bool hidden = false,
             bool known = false)
    {
        const QDBusMessage reply = m_mock->control(u"AddNetwork"_s, {ssid, type, signal, password, hidden, known});
        QCOMPARE(reply.type(), QDBusMessage::ReplyMessage);
    }

    // a control call that must succeed
    void tell(const QString &method, const QVariantList &args = {})
    {
        QCOMPARE(m_mock->control(method, args).type(), QDBusMessage::ReplyMessage);
    }

    // a scan, and the list it brings
    void scan(Connectivity *c)
    {
        QSignalSpy scanning(c, &Connectivity::scanningChanged);
        c->scan();
        QTRY_COMPARE_WITH_TIMEOUT(scanning.count(), 2, kWaitMs);
    }

    void connectAndWait(Connectivity *c, const QString &path, const QString &password = {})
    {
        QSignalSpy failed(c, &Connectivity::actionFailed);
        c->connectNetwork(path, password);
        QTRY_COMPARE_WITH_TIMEOUT(c->connectedPath(), path, kWaitMs);
        QTRY_COMPARE_WITH_TIMEOUT(c->phase(), Phase::Idle, kWaitMs);
        QCOMPARE(failed.count(), 0);
    }

    static Error failure(const QSignalSpy &spy, int at = 0) { return spy.at(at).at(0).value<Error>(); }

private Q_SLOTS:
    void initTestCase()
    {
        qRegisterMetaType<Error>();
        const QString why = NetworkMock::missing();
        if (!why.isEmpty()) {
            if (qEnvironmentVariableIsSet("OBLIO_CORE_REQUIRE_MOCK")) {
                QFAIL(qPrintable(why));
            }
            QSKIP(qPrintable(u"no mock iwd: "_s + why));
        }
    }

    void init()
    {
        QTest::failOnWarning();
        qunsetenv("OBLIO_NETWORK_READONLY");
        m_mock = std::make_unique<NetworkMock>();
        const bool withIwd = QByteArray(QTest::currentTestFunction()) != "absentThenPresent";
        QVERIFY(m_mock->start(withIwd));
    }

    void cleanup()
    {
        m_mock.reset();
        qunsetenv("OBLIO_NETWORK_BUS");
    }

    void errorFor_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<bool>("passwordGiven");
        QTest::addColumn<Error>("error");
        QTest::newRow("ok") << QString() << false << Error::None;
        QTest::newRow("failed after a password") << u"net.connman.iwd.Failed"_s << true << Error::WrongPassword;
        QTest::newRow("failed") << u"net.connman.iwd.Failed"_s << false << Error::Failed;
        QTest::newRow("format") << u"net.connman.iwd.InvalidFormat"_s << true << Error::InvalidPassword;
        QTest::newRow("aborted") << u"net.connman.iwd.Aborted"_s << false << Error::Canceled;
        QTest::newRow("not configured") << u"net.connman.iwd.NotConfigured"_s << false << Error::NotSupported;
        QTest::newRow("not hidden") << u"net.connman.iwd.NotHidden"_s << false << Error::NotFound;
        QTest::newRow("in progress") << u"net.connman.iwd.InProgress"_s << false << Error::Busy;
        QTest::newRow("not connected") << u"net.connman.iwd.NotConnected"_s << false << Error::None;
        QTest::newRow("no reply") << u"org.freedesktop.DBus.Error.NoReply"_s << false << Error::Timeout;
        QTest::newRow("access") << u"org.freedesktop.DBus.Error.AccessDenied"_s << false << Error::PermissionDenied;
        QTest::newRow("gone") << u"org.freedesktop.DBus.Error.ServiceUnknown"_s << false << Error::Unavailable;
        QTest::newRow("read-only") << u"org.oblio.Error.ReadOnly"_s << false << Error::ReadOnly;
        QTest::newRow("other") << u"org.example.Weird"_s << false << Error::Failed;
    }
    void errorFor()
    {
        QFETCH(QString, name);
        QFETCH(bool, passwordGiven);
        QFETCH(Error, error);
        QCOMPARE(Connectivity::errorFor(name, passwordGiven), error);
    }

    void bars()
    {
        QCOMPARE(Connectivity::bars(kStrongest), 4);
        QCOMPARE(Connectivity::bars(kEdge), 4);
        QCOMPARE(Connectivity::bars(-6001), 3);
        QCOMPARE(Connectivity::bars(-6700), 3);
        QCOMPARE(Connectivity::bars(-7500), 2);
        QCOMPARE(Connectivity::bars(-9000), 1);
        QCOMPARE(Connectivity::barsForLevel(0), 4);
        QCOMPARE(Connectivity::barsForLevel(3), 1);
        QCOMPARE(Connectivity::barsForLevel(9), 1);
    }

    // without the test variable it takes the system bus: here a dead address, so it just stays unavailable
    void systemBusByDefault()
    {
        qunsetenv("OBLIO_NETWORK_BUS");
        qputenv("DBUS_SYSTEM_BUS_ADDRESS", kDeadBus);
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"no D-Bus connection"_s));
        Connectivity c;
        QVERIFY(c.testBus().isEmpty());
        QTest::qWait(kSettleMs);
        QVERIFY(!c.available());
        QSignalSpy failed(&c, &Connectivity::actionFailed);
        c.connectNetwork(netPath(u"Home"_s, u"psk"_s), u"secret123"_s);
        QCOMPARE(failed.count(), 1);
        QCOMPARE(failure(failed), Error::Unavailable);
    }

    void absentThenPresent()
    {
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"iwd is not running"_s));
        auto c = make(false);
        QTest::qWait(kLateMs);
        QVERIFY(!c->available());
        QCOMPARE(c->wifiState(), WifiState::NoDevice);
        QSignalSpy failed(c.get(), &Connectivity::actionFailed);
        c->disconnectWifi();
        QCOMPARE(failure(failed), Error::Unavailable);
        QCOMPARE(m_mock->list(u"Agents"_s).size(), 0);
        add(u"Home"_s, u"psk"_s, kStrong, u"secret123"_s);
        tell(u"SetPresent"_s, {true});
        QTRY_VERIFY_WITH_TIMEOUT(c->available(), kWaitMs);
        QCOMPARE(c->device(), u"wlan0"_s);
        QCOMPARE(c->wifiState(), WifiState::Disconnected);
        QTRY_COMPARE_WITH_TIMEOUT(c->networks()->count(), 1, kWaitMs);
        QTRY_COMPARE_WITH_TIMEOUT(m_mock->list(u"Agents"_s).size(), 1, kWaitMs);
    }

    void listsNetworksStrongestFirst()
    {
        add(u"Cafe"_s, u"open"_s, kFair);
        add(u"Home"_s, u"psk"_s, kStrong, u"secret123"_s);
        add(u"Corp"_s, u"8021x"_s, kWeak);
        add(u"Old"_s, u"wep"_s, kGood, u"abcdefgh"_s);
        auto c = make();
        const NetworkModel *model = c->networks();
        QTRY_COMPARE_WITH_TIMEOUT(model->count(), 4, kWaitMs);
        QStringList names;
        for (const auto &row : model->rows()) {
            names << row.name;
        }
        QCOMPARE(names, (QStringList{u"Home"_s, u"Old"_s, u"Cafe"_s, u"Corp"_s}));
        const QString home = netPath(u"Home"_s, u"psk"_s);
        QCOMPARE(role(model, home, NetworkModel::Role::StrengthRole).toInt(), 4);
        QCOMPARE(role(model, netPath(u"Old"_s, u"wep"_s), NetworkModel::Role::StrengthRole).toInt(), 3);
        QCOMPARE(role(model, netPath(u"Cafe"_s, u"open"_s), NetworkModel::Role::StrengthRole).toInt(), 2);
        QCOMPARE(role(model, netPath(u"Corp"_s, u"8021x"_s), NetworkModel::Role::StrengthRole).toInt(), 1);
        QCOMPARE(role(model, home, NetworkModel::Role::SecurityRole).toInt(), static_cast<int>(NetworkModel::Security::Psk));
        QCOMPARE(role(model, netPath(u"Old"_s, u"wep"_s), NetworkModel::Role::SecurityRole).toInt(),
                 static_cast<int>(NetworkModel::Security::Psk));
        QCOMPARE(role(model, netPath(u"Cafe"_s, u"open"_s), NetworkModel::Role::SecurityRole).toInt(),
                 static_cast<int>(NetworkModel::Security::Open));
        QCOMPARE(role(model, netPath(u"Corp"_s, u"8021x"_s), NetworkModel::Role::SecurityRole).toInt(),
                 static_cast<int>(NetworkModel::Security::Enterprise));
        QCOMPARE(role(model, home, NetworkModel::Role::PathRole).toString(), home);
        QCOMPARE(model->roleNames().value(NetworkModel::role(NetworkModel::Role::KnownRole)), "known");
        QVERIFY(!c->scanning());
    }

    void appearDisappearRenameReorder()
    {
        add(u"Home"_s, u"psk"_s, kStrong, u"secret123"_s);
        auto c = make();
        const NetworkModel *model = c->networks();
        QTRY_COMPARE_WITH_TIMEOUT(model->count(), 1, kWaitMs);
        // a new one shows after the scan that found it
        add(u"Cafe"_s, u"open"_s, kStronger);
        scan(c.get());
        QTRY_COMPARE_WITH_TIMEOUT(model->count(), 2, kWaitMs);
        QCOMPARE(model->rows().at(0).name, u"Cafe"_s);
        // out of range: gone at once
        QSignalSpy removed(model, &QAbstractItemModel::rowsRemoved);
        tell(u"RemoveNetwork"_s, {u"Cafe"_s});
        QTRY_COMPARE_WITH_TIMEOUT(model->count(), 1, kWaitMs);
        QCOMPARE(removed.count(), 1);
        // a name change reaches the row, and only its name role
        QSignalSpy changed(model, &QAbstractItemModel::dataChanged);
        tell(u"Rename"_s, {u"Home"_s, u"Home 5G"_s});
        QTRY_COMPARE_WITH_TIMEOUT(model->rows().at(0).name, u"Home 5G"_s, kWaitMs);
        QVERIFY(!changed.isEmpty());
        const auto roles = changed.constLast().at(2).value<QList<int>>();
        QVERIFY(roles.contains(NetworkModel::role(NetworkModel::Role::NameRole)));
        QVERIFY(!roles.contains(NetworkModel::role(NetworkModel::Role::StrengthRole)));
        // stronger after a scan: moved up, not rebuilt
        add(u"Shop"_s, u"open"_s, kWeak);
        scan(c.get());
        QTRY_COMPARE_WITH_TIMEOUT(model->count(), 2, kWaitMs);
        QSignalSpy moved(model, &QAbstractItemModel::rowsMoved);
        QSignalSpy reset(model, &QAbstractItemModel::modelReset);
        tell(u"SetSignal"_s, {u"Shop"_s, kStrongest});
        scan(c.get());
        QTRY_COMPARE_WITH_TIMEOUT(model->rows().at(0).name, u"Shop"_s, kWaitMs);
        QCOMPARE(moved.count(), 1);
        QCOMPARE(reset.count(), 0);
        QCOMPARE(m_mock->list(u"Calls"_s).count(u"Scan"_s), 3);
    }

    void connectOpen()
    {
        add(u"Cafe"_s, u"open"_s, kFair);
        auto c = make();
        const QString cafe = netPath(u"Cafe"_s, u"open"_s);
        QTRY_COMPARE_WITH_TIMEOUT(c->networks()->count(), 1, kWaitMs);
        QSignalSpy phases(c.get(), &Connectivity::phaseChanged);
        c->connectNetwork(cafe, QString());
        QCOMPARE(c->phase(), Phase::Connecting);
        QCOMPARE(c->busyPath(), cafe);
        QCOMPARE(c->busyName(), u"Cafe"_s);
        QTRY_COMPARE_WITH_TIMEOUT(c->phase(), Phase::Idle, kWaitMs);
        QCOMPARE(c->wifiState(), WifiState::Connected);
        QCOMPARE(c->ssid(), u"Cafe"_s);
        QVERIFY(role(c->networks(), cafe, NetworkModel::Role::ConnectedRole).toBool());
        QCOMPARE(m_mock->control(u"LastPassphrase"_s).arguments().value(0).toString(), QString());
    }

    void connectWithPassword()
    {
        add(u"Home"_s, u"psk"_s, kStrong, u"secret123"_s);
        auto c = make();
        const QString home = netPath(u"Home"_s, u"psk"_s);
        QTRY_COMPARE_WITH_TIMEOUT(c->networks()->count(), 1, kWaitMs);
        QVERIFY(!role(c->networks(), home, NetworkModel::Role::KnownRole).toBool());
        QSignalSpy phases(c.get(), &Connectivity::phaseChanged);
        connectAndWait(c.get(), home, u"secret123"_s);
        QCOMPARE(m_mock->control(u"LastPassphrase"_s).arguments().value(0).toString(), u"secret123"_s);
        QTRY_VERIFY_WITH_TIMEOUT(role(c->networks(), home, NetworkModel::Role::KnownRole).toBool(), kWaitMs);
        QCOMPARE(c->ssid(), u"Home"_s);
        QVERIFY(c->online());
        // never asked the user: Connecting then Idle
        QCOMPARE(phases.count(), 2);
    }

    void wrongPasswordIsNotKept()
    {
        add(u"Home"_s, u"psk"_s, kStrong, u"secret123"_s);
        auto c = make();
        const QString home = netPath(u"Home"_s, u"psk"_s);
        QTRY_COMPARE_WITH_TIMEOUT(c->networks()->count(), 1, kWaitMs);
        QSignalSpy failed(c.get(), &Connectivity::actionFailed);
        c->connectNetwork(home, u"wrongpass1"_s);
        QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, kWaitMs);
        QCOMPARE(failure(failed), Error::WrongPassword);
        QCOMPARE(failed.at(0).at(1).toString(), home);
        QCOMPARE(failed.at(0).at(2).toString(), u"Home"_s);
        QCOMPARE(c->phase(), Phase::Idle);
        QCOMPARE(c->wifiState(), WifiState::Disconnected);
        // the next try without a password: iwd asks and Oblio has nothing to give, so it asks the user
        c->connectNetwork(home, QString());
        QTRY_COMPARE_WITH_TIMEOUT(c->phase(), Phase::NeedsPassword, kWaitMs);
        QCOMPARE(c->busyPath(), home);
        c->cancelPassword();
        QCOMPARE(c->phase(), Phase::Idle);
        QCOMPARE(failed.count(), 2);
        QCOMPARE(failure(failed, 1), Error::Canceled);
        QCOMPARE(m_mock->control(u"LastPassphrase"_s).arguments().value(0).toString(), u"wrongpass1"_s);
        // a new attempt after the cancel works
        connectAndWait(c.get(), home, u"secret123"_s);
    }

    void invalidPassword()
    {
        add(u"Home"_s, u"psk"_s, kStrong, u"secret123"_s);
        auto c = make();
        QTRY_COMPARE_WITH_TIMEOUT(c->networks()->count(), 1, kWaitMs);
        QSignalSpy failed(c.get(), &Connectivity::actionFailed);
        c->connectNetwork(netPath(u"Home"_s, u"psk"_s), u"short"_s);
        QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, kWaitMs);
        QCOMPARE(failure(failed), Error::InvalidPassword);
    }

    // a saved network whose password changed: iwd asks again, the user answers through connectNetwork
    void askedForPassword()
    {
        add(u"Home"_s, u"psk"_s, kStrong, u"secret123"_s, false, true);
        auto c = make();
        const QString home = netPath(u"Home"_s, u"psk"_s);
        QTRY_VERIFY_WITH_TIMEOUT(role(c->networks(), home, NetworkModel::Role::KnownRole).toBool(), kWaitMs);
        tell(u"AskAgain"_s, {u"Home"_s});
        c->connectNetwork(home, QString());
        QTRY_COMPARE_WITH_TIMEOUT(c->phase(), Phase::NeedsPassword, kWaitMs);
        // another action meanwhile is refused, the request keeps waiting
        QSignalSpy failed(c.get(), &Connectivity::actionFailed);
        c->disconnectWifi();
        QCOMPARE(failure(failed), Error::Busy);
        QCOMPARE(c->phase(), Phase::NeedsPassword);
        c->connectNetwork(home, u"secret123"_s);
        QCOMPARE(c->phase(), Phase::Connecting);
        QTRY_COMPARE_WITH_TIMEOUT(c->connectedPath(), home, kWaitMs);
        QTRY_COMPARE_WITH_TIMEOUT(c->phase(), Phase::Idle, kWaitMs);
        QCOMPARE(failed.count(), 1);
    }

    void agentCanceledByIwd()
    {
        add(u"Home"_s, u"psk"_s, kStrong, u"secret123"_s);
        auto c = make();
        QTRY_COMPARE_WITH_TIMEOUT(c->networks()->count(), 1, kWaitMs);
        QSignalSpy failed(c.get(), &Connectivity::actionFailed);
        c->connectNetwork(netPath(u"Home"_s, u"psk"_s), QString());
        QTRY_COMPARE_WITH_TIMEOUT(c->phase(), Phase::NeedsPassword, kWaitMs);
        tell(u"CancelAgent"_s, {u"timed-out"_s});
        QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, kWaitMs);
        QCOMPARE(failure(failed), Error::Canceled);
        QCOMPARE(c->phase(), Phase::Idle);
        QCOMPARE(m_mock->control(u"LastPassphrase"_s).arguments().value(0).toString(), QString());
    }

    void hiddenNetwork()
    {
        add(u"Secret"_s, u"psk"_s, kEdge, u"hiddenpass"_s, true);
        auto c = make();
        QTest::qWait(kSettleMs);
        QCOMPARE(c->networks()->count(), 0);
        QSignalSpy failed(c.get(), &Connectivity::actionFailed);
        c->connectHidden(u"Nope"_s, QString());
        QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, kWaitMs);
        QCOMPARE(failure(failed), Error::NotFound);
        c->connectHidden(u"Secret"_s, u"hiddenpass"_s);
        QTRY_COMPARE_WITH_TIMEOUT(c->ssid(), u"Secret"_s, kWaitMs);
        QTRY_COMPARE_WITH_TIMEOUT(c->phase(), Phase::Idle, kWaitMs);
        QCOMPARE(failed.count(), 1);
        QCOMPARE(m_mock->control(u"LastPassphrase"_s).arguments().value(0).toString(), u"hiddenpass"_s);
        QTRY_COMPARE_WITH_TIMEOUT(c->networks()->count(), 1, kWaitMs);
    }

    void forgetAndDisconnect()
    {
        add(u"Home"_s, u"psk"_s, kStrong, u"secret123"_s, false, true);
        add(u"Cafe"_s, u"open"_s, kFair);
        auto c = make();
        const QString home = netPath(u"Home"_s, u"psk"_s);
        const QString cafe = netPath(u"Cafe"_s, u"open"_s);
        QTRY_COMPARE_WITH_TIMEOUT(c->networks()->count(), 2, kWaitMs);
        QSignalSpy failed(c.get(), &Connectivity::actionFailed);
        c->forget(cafe);
        QCOMPARE(failure(failed), Error::NotFound);
        connectAndWait(c.get(), cafe);
        c->disconnectWifi();
        QCOMPARE(c->phase(), Phase::Disconnecting);
        QTRY_COMPARE_WITH_TIMEOUT(c->wifiState(), WifiState::Disconnected, kWaitMs);
        QTRY_COMPARE_WITH_TIMEOUT(c->phase(), Phase::Idle, kWaitMs);
        QVERIFY(c->connectedPath().isEmpty());
        QVERIFY(c->ssid().isEmpty());
        QCOMPARE(c->strength(), 0);
        connectAndWait(c.get(), home);
        c->forget(home);
        QCOMPARE(c->phase(), Phase::Forgetting);
        QTRY_VERIFY_WITH_TIMEOUT(!role(c->networks(), home, NetworkModel::Role::KnownRole).toBool(), kWaitMs);
        QTRY_COMPARE_WITH_TIMEOUT(c->phase(), Phase::Idle, kWaitMs);
        QCOMPARE(c->wifiState(), WifiState::Disconnected);
        QCOMPARE(failed.count(), 1);
        QVERIFY(m_mock->list(u"Calls"_s).contains(u"Forget Home"_s));
    }

    void power()
    {
        add(u"Cafe"_s, u"open"_s, kFair);
        auto c = make();
        QTRY_COMPARE_WITH_TIMEOUT(c->networks()->count(), 1, kWaitMs);
        QVERIFY(c->powered());
        c->setPowered(false);
        QCOMPARE(c->phase(), Phase::Powering);
        QTRY_VERIFY_WITH_TIMEOUT(!c->powered(), kWaitMs);
        QTRY_COMPARE_WITH_TIMEOUT(c->phase(), Phase::Idle, kWaitMs);
        QCOMPARE(m_mock->list(u"SignalAgents"_s).size(), 0);
        QCOMPARE(c->wifiState(), WifiState::Off);
        QCOMPARE(c->networks()->count(), 0);
        QCOMPARE(c->device(), u"wlan0"_s);
        c->setPowered(true);
        QTRY_VERIFY_WITH_TIMEOUT(c->powered(), kWaitMs);
        QTRY_COMPARE_WITH_TIMEOUT(c->networks()->count(), 1, kWaitMs);
        QCOMPARE(c->wifiState(), WifiState::Disconnected);
        // the signal agent comes back with the station
        QTRY_COMPARE_WITH_TIMEOUT(m_mock->list(u"SignalAgents"_s).size(), 1, kWaitMs);
    }

    void strengthFromSignalAgent()
    {
        add(u"Cafe"_s, u"open"_s, kFair);
        auto c = make();
        QTRY_COMPARE_WITH_TIMEOUT(m_mock->list(u"SignalAgents"_s).size(), 1, kWaitMs);
        QVERIFY(m_mock->list(u"Calls"_s).contains(u"RegisterSignalLevelAgent -60,-67,-75"_s));
        const QString cafe = netPath(u"Cafe"_s, u"open"_s);
        connectAndWait(c.get(), cafe);
        QTRY_COMPARE_WITH_TIMEOUT(c->strength(), 2, kWaitMs);
        tell(u"SendLevel"_s, {QVariant::fromValue(static_cast<uchar>(0))});
        QTRY_COMPARE_WITH_TIMEOUT(c->strength(), 4, kWaitMs);
        QCOMPARE(role(c->networks(), cafe, NetworkModel::Role::StrengthRole).toInt(), 4);
        tell(u"SendLevel"_s, {QVariant::fromValue(static_cast<uchar>(3))});
        QTRY_COMPARE_WITH_TIMEOUT(c->strength(), 1, kWaitMs);
    }

    void iwdRestart()
    {
        add(u"Cafe"_s, u"open"_s, kFair);
        auto c = make();
        QTRY_COMPARE_WITH_TIMEOUT(m_mock->list(u"Agents"_s).size(), 1, kWaitMs);
        QTRY_COMPARE_WITH_TIMEOUT(m_mock->list(u"SignalAgents"_s).size(), 1, kWaitMs);
        QSignalSpy available(c.get(), &Connectivity::availableChanged);
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"iwd went away"_s));
        tell(u"Restart"_s);
        QTRY_COMPARE_WITH_TIMEOUT(available.count(), 2, kWaitMs);
        QVERIFY(c->available());
        QTRY_COMPARE_WITH_TIMEOUT(m_mock->list(u"Agents"_s).size(), 1, kWaitMs);
        QTRY_COMPARE_WITH_TIMEOUT(m_mock->list(u"SignalAgents"_s).size(), 1, kWaitMs);
        QVERIFY(c->agentRegistered());
        QTRY_COMPARE_WITH_TIMEOUT(c->networks()->count(), 1, kWaitMs);
    }

    void enterpriseNeverAsks()
    {
        add(u"Corp"_s, u"8021x"_s, kEdge);
        auto c = make();
        QTRY_COMPARE_WITH_TIMEOUT(c->networks()->count(), 1, kWaitMs);
        QSignalSpy failed(c.get(), &Connectivity::actionFailed);
        QList<Phase> seen;
        connect(c.get(), &Connectivity::phaseChanged, this, [&seen, &c] { seen << c->phase(); });
        c->connectNetwork(netPath(u"Corp"_s, u"8021x"_s), QString());
        QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, kWaitMs);
        QCOMPARE(failure(failed), Error::NotSupported);
        QVERIFY(!seen.contains(Phase::NeedsPassword));
    }

    void busyAndDeadline()
    {
        add(u"Cafe"_s, u"open"_s, kFair);
        add(u"Shop"_s, u"open"_s, kFair);
        auto c = make();
        QTRY_COMPARE_WITH_TIMEOUT(c->networks()->count(), 2, kWaitMs);
        constexpr int kShortMs = 300;
        c->setDeadlines({kShortMs, kShortMs, kShortMs});
        tell(u"SetHang"_s, {true});
        QSignalSpy failed(c.get(), &Connectivity::actionFailed);
        c->connectNetwork(netPath(u"Cafe"_s, u"open"_s), QString());
        c->connectNetwork(netPath(u"Shop"_s, u"open"_s), QString());
        QCOMPARE(failed.count(), 1);
        QCOMPARE(failure(failed), Error::Busy);
        QCOMPARE(failed.at(0).at(2).toString(), u"Shop"_s);
        QCOMPARE(c->busyName(), u"Cafe"_s);
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"no answer from iwd in time"_s));
        QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 2, kWaitMs);
        QCOMPARE(failure(failed, 1), Error::Timeout);
        QCOMPARE(c->phase(), Phase::Idle);
    }

    // a reload makes a new instance before the old one goes: each has its own connection and agent, and the old
    // one's agents leave with it (so never two after the reload)
    void oneAgentPerInstance()
    {
        add(u"Cafe"_s, u"open"_s, kFair);
        auto first = make();
        QTRY_COMPARE_WITH_TIMEOUT(m_mock->list(u"Agents"_s).size(), 1, kWaitMs);
        QTRY_COMPARE_WITH_TIMEOUT(m_mock->list(u"SignalAgents"_s).size(), 1, kWaitMs);
        const QString firstSignal = m_mock->list(u"SignalAgents"_s).value(0);
        auto second = make();
        QTRY_COMPARE_WITH_TIMEOUT(m_mock->list(u"Agents"_s).size(), 2, kWaitMs);
        first.reset();
        QTRY_COMPARE_WITH_TIMEOUT(m_mock->list(u"Agents"_s).size(), 1, kWaitMs);
        // the signal agent was the first's: the second takes it over within its retries
        QTRY_VERIFY_WITH_TIMEOUT(m_mock->list(u"SignalAgents"_s).size() == 1
                                     && m_mock->list(u"SignalAgents"_s).value(0) != firstSignal,
                                 kWaitMs);
        connectAndWait(second.get(), netPath(u"Cafe"_s, u"open"_s));
    }

    // only iwd may ask our agent: another client asking for a passphrase gets AccessDenied
    void agentAnswersOnlyIwd()
    {
        auto c = make();
        QTRY_COMPARE_WITH_TIMEOUT(m_mock->list(u"Agents"_s).size(), 1, kWaitMs);
        const QStringList agent = m_mock->list(u"Agents"_s).value(0).split(u' ');
        QDBusMessage ask = QDBusMessage::createMethodCall(agent.value(0), agent.value(1), u"net.connman.iwd.Agent"_s,
                                                          u"RequestPassphrase"_s);
        ask << QVariant::fromValue(QDBusObjectPath(netPath(u"Home"_s, u"psk"_s)));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"refused an agent call"_s));
        QDBusPendingCall pending = m_mock->bus().asyncCall(ask);
        QTRY_VERIFY_WITH_TIMEOUT(pending.isFinished(), kWaitMs);
        QCOMPARE(pending.error().type(), QDBusError::AccessDenied);
        QCOMPARE(c->phase(), Phase::Idle);
    }

    void cableAndOnline()
    {
        add(u"Cafe"_s, u"open"_s, kFair);
        auto c = make();
        QVERIFY(!c->cable());
        tell(u"SetLink"_s, {u"enp2s0"_s, u"carrier"_s, u"routable"_s});
        QTRY_VERIFY_WITH_TIMEOUT(c->wired(), kWaitMs);
        QVERIFY(c->cable());
        QVERIFY(c->online());
        tell(u"SetLink"_s, {u"enp2s0"_s, u"carrier"_s, u"degraded"_s});
        QTRY_VERIFY_WITH_TIMEOUT(!c->wired(), kWaitMs);
        QVERIFY(c->cable());
        QVERIFY(!c->online());
        // Wi-Fi associated but not routable yet: not online (m10)
        tell(u"SetLink"_s, {u"wlan0"_s, u"carrier"_s, u"degraded"_s});
        connectAndWait(c.get(), netPath(u"Cafe"_s, u"open"_s));
        QTest::qWait(kSettleMs);
        QVERIFY(!c->online());
        tell(u"SetLink"_s, {u"wlan0"_s, u"carrier"_s, u"routable"_s});
        QTRY_VERIFY_WITH_TIMEOUT(c->online(), kWaitMs);
        tell(u"RemoveLink"_s, {u"enp2s0"_s});
        QTRY_VERIFY_WITH_TIMEOUT(!c->cable(), kWaitMs);
    }

    void readOnlyRefusesEverything()
    {
        add(u"Cafe"_s, u"open"_s, kFair);
        qputenv("OBLIO_NETWORK_READONLY", "1");
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"read-only \\(OBLIO_NETWORK_READONLY\\)"_s));
        auto c = make();
        QTRY_COMPARE_WITH_TIMEOUT(c->networks()->count(), 1, kWaitMs);
        QSignalSpy failed(c.get(), &Connectivity::actionFailed);
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"read-only: a network action was refused"_s));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"read-only: a network action was refused"_s));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"read-only: a network action was refused"_s));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"read-only: a scan was refused"_s));
        c->connectNetwork(netPath(u"Cafe"_s, u"open"_s), u"x"_s);
        c->setPowered(false);
        c->disconnectWifi();
        c->scan();
        QCOMPARE(failed.count(), 3);
        QCOMPARE(failure(failed), Error::ReadOnly);
        QTest::qWait(kSettleMs);
        QCOMPARE(m_mock->list(u"Agents"_s).size(), 0);
        QCOMPARE(m_mock->list(u"SignalAgents"_s).size(), 0);
        QCOMPARE(m_mock->list(u"Calls"_s), QStringList());
        QCOMPARE(c->phase(), Phase::Idle);
        QVERIFY(c->powered());
    }

    // destroyed while its calls are still on the way: nothing runs late
    void destroyedEarly()
    {
        add(u"Cafe"_s, u"open"_s, kFair);
        for (int i = 0; i < kEarlyOnes; ++i) {
            auto c = make(false);
            c->scan();
        }
        auto c = make();
        c->connectNetwork(netPath(u"Cafe"_s, u"open"_s), QString());
        c.reset();
        QTest::qWait(kLateMs);
        QTRY_COMPARE_WITH_TIMEOUT(m_mock->list(u"Agents"_s).size(), 0, kWaitMs);
    }
};

int main(int argc, char **argv)
{
    // nothing here may reach the real buses: dead addresses until a test points at its mock
    qputenv("DBUS_SYSTEM_BUS_ADDRESS", kDeadBus);
    qputenv("DBUS_SESSION_BUS_ADDRESS", kDeadBus);
    QCoreApplication app(argc, argv);
    TestConnectivity test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_connectivity.moc"
