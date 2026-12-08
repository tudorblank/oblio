// SPDX-License-Identifier: GPL-3.0-or-later
// Backlight: the curve, the device choice, a fake sysfs folder (values, changes, devices coming and going) and the writes
// through a mock logind on a private dbus-daemon (coalescing, steps, failures, destruction with a call on its way).
// Never the real backlight or the real logind: the process starts with dead bus addresses, every Backlight here reads a
// temporary folder and writes on the private bus, checked before anything is asked.
#include "Backlight.h"

#include <QDBusConnection>
#include <QDBusContext>
#include <QDBusMessage>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QProcess>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

#include <memory>

using namespace Qt::StringLiterals;
using Oblio::Core::Backlight;
using Device = Oblio::Core::Backlight::Device;
using Type = Oblio::Core::Backlight::Type;
using Panel = Oblio::Core::Backlight::Panel;
using Error = Oblio::Core::Backlight::Error;

namespace {

constexpr int kWaitMs = 5000;
constexpr int kMax = 65535;   // amdgpu
constexpr int kCoarse = 7;    // an ACPI device with a few levels
constexpr int kStart = 18611; // the laptop's value: 73 %
constexpr int kHalf = 50;
constexpr int kFull = 100;
constexpr int kStep = 5;
constexpr int kRoundTripFrom = 10; // below this, several percents share raw 1 on a 65535 range
constexpr int kBurst = 50;
constexpr int kSpreadCalls = 100;
constexpr int kSpreadEveryMs = 2;
constexpr int kSlowReplyMs = 40;
constexpr int kSettleMs = 150;
const char *const kDeadBus = "unix:path=/nonexistent/oblio-test-bus";

bool writeFile(const QString &path, const QByteArray &text)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(text + '\n') == text.size() + 1;
}

// a device folder like the kernel's; connector: "" = none, else its status ("connected"/"disconnected")
bool addDevice(const QString &root, const QString &name, const QString &type, int max, int value,
               const QString &connector = {})
{
    const QString dir = root + u'/' + name;
    bool ok = QDir().mkpath(dir) && writeFile(dir + u"/type"_s, type.toLatin1())
        && writeFile(dir + u"/max_brightness"_s, QByteArray::number(max))
        && writeFile(dir + u"/brightness"_s, QByteArray::number(value))
        && writeFile(dir + u"/actual_brightness"_s, QByteArray::number(value));
    if (ok && !connector.isEmpty()) {
        ok = QDir().mkpath(dir + u"/device"_s) && writeFile(dir + u"/device/status"_s, connector.toLatin1())
            && writeFile(dir + u"/device/enabled"_s, connector == u"connected"_s ? "enabled" : "disabled");
    }
    return ok;
}

} // namespace

// logind's Session.SetBrightness on a private bus, in this process: records each call, and (like the kernel) writes the
// value into the fake folder; can answer late or fail
class LogindMock : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.login1.Session")

public:
    struct Call {
        QString subsystem;
        QString name;
        uint value = 0;
    };

    [[nodiscard]] const QList<Call> &calls() const { return m_calls; }
    void setRoot(const QString &root) { m_root = root; }
    void setReplyAfterMs(int ms) { m_replyAfterMs = ms; }
    void setFail(bool fail) { m_fail = fail; }

    ~LogindMock() override { stop(); }
    LogindMock() = default;
    LogindMock(const LogindMock &) = delete;
    LogindMock &operator=(const LogindMock &) = delete;
    LogindMock(LogindMock &&) = delete;
    LogindMock &operator=(LogindMock &&) = delete;

    static QString missing()
    {
        return QStandardPaths::findExecutable(u"dbus-daemon"_s).isEmpty() ? u"dbus-daemon is not installed"_s : QString();
    }

    bool start()
    {
        m_address = u"unix:path="_s + m_dir.filePath(u"bus"_s);
        QFile config(m_dir.filePath(u"bus.conf"_s));
        if (!m_dir.isValid() || !config.open(QIODevice::WriteOnly)) {
            return false;
        }
        config.write(QByteArrayLiteral("<!DOCTYPE busconfig PUBLIC \"-//freedesktop//DTD D-Bus Bus Configuration 1.0//EN\"\n"
                                       " \"http://www.freedesktop.org/standards/dbus/1.0/busconfig.dtd\">\n"
                                       "<busconfig><type>session</type><listen>")
                     + m_address.toUtf8()
                     + QByteArrayLiteral("</listen><auth>EXTERNAL</auth><policy context=\"default\">"
                                         "<allow send_destination=\"*\"/><allow own=\"*\"/>"
                                         "<allow receive_sender=\"*\"/><allow user=\"*\"/></policy></busconfig>\n"));
        config.close();
        m_daemon.start(u"dbus-daemon"_s, {u"--nofork"_s, u"--print-address"_s, u"--config-file="_s + config.fileName()});
        if (!m_daemon.waitForReadyRead(kWaitMs)) {
            return false;
        }
        QDBusConnection bus = QDBusConnection::connectToBus(m_address, name());
        return bus.isConnected() && bus.registerService(u"org.freedesktop.login1"_s)
            && bus.registerObject(u"/org/freedesktop/login1/session/auto"_s, this, QDBusConnection::ExportScriptableSlots);
    }

    void stop()
    {
        QDBusConnection::disconnectFromBus(name());
        if (m_daemon.state() != QProcess::NotRunning) {
            m_daemon.terminate();
            m_daemon.waitForFinished(kWaitMs);
        }
    }

    [[nodiscard]] QString address() const { return m_address; }

public Q_SLOTS:
    Q_SCRIPTABLE void SetBrightness(const QString &subsystem, const QString &name, uint value)
    {
        m_calls.append(Call{subsystem, name, value});
        if (m_fail) {
            sendErrorReply(u"org.freedesktop.login1.NotInControl"_s, u"not in control"_s);
            return;
        }
        writeFile(m_root + u'/' + name + u"/brightness"_s, QByteArray::number(value));
        if (m_replyAfterMs > 0) {
            setDelayedReply(true);
            const QDBusMessage reply = message().createReply();
            const QString bus = this->name();
            QTimer::singleShot(m_replyAfterMs, this, [reply, bus] { QDBusConnection(bus).send(reply); });
        }
    }

private:
    [[nodiscard]] QString name() const { return u"logind-mock-"_s + m_dir.path(); }

    QTemporaryDir m_dir;
    QString m_address;
    QProcess m_daemon;
    QList<Call> m_calls;
    QString m_root;
    int m_replyAfterMs = 0;
    bool m_fail = false;
};

class TestBacklight : public QObject
{
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_dir;
    QString m_root;
    std::unique_ptr<LogindMock> m_logind;

    // a Backlight on the fake folder (and the mock bus when there is one); aborts the run if it isn't there
    std::unique_ptr<Backlight> make()
    {
        qputenv("OBLIO_BACKLIGHT_ROOT", m_root.toUtf8());
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"reading the test folder"_s));
        if (m_logind) {
            qputenv("OBLIO_BACKLIGHT_BUS", m_logind->address().toUtf8());
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"writing on the test bus"_s));
        } else {
            qputenv("OBLIO_BACKLIGHT_BUS", kDeadBus);
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"writing on the test bus"_s));
        }
        auto backlight = std::make_unique<Backlight>();
        const bool onMock = m_logind ? backlight->testBus() == m_logind->address() : backlight->testBus() == QLatin1StringView(kDeadBus);
        if (!onMock || backlight->root() != m_root || !m_root.startsWith(QDir::tempPath())) {
            qFatal("not on the fake folder and the mock bus: refusing to go on");
        }
        return backlight;
    }

    // the mock logind; false (after a skip or a failure) when it can't run here
    bool withLogind()
    {
        const QString why = LogindMock::missing();
        if (!why.isEmpty()) {
            if (qEnvironmentVariable("OBLIO_CORE_REQUIRE_MOCK") == u"1"_s) {
                QTest::qFail(qPrintable(why), __FILE__, __LINE__);
            } else {
                QTest::qSkip(qPrintable(why), __FILE__, __LINE__);
            }
            return false;
        }
        m_logind = std::make_unique<LogindMock>();
        m_logind->setRoot(m_root);
        if (!m_logind->start()) {
            QTest::qFail("the mock logind didn't start", __FILE__, __LINE__);
            return false;
        }
        return true;
    }

    [[nodiscard]] int fileValue(const QString &name) const
    {
        QFile file(m_root + u'/' + name + u"/brightness"_s);
        return file.open(QIODevice::ReadOnly) ? file.readAll().trimmed().toInt() : -1;
    }

private Q_SLOTS:
    void init()
    {
        QTest::failOnWarning();
        m_dir = std::make_unique<QTemporaryDir>();
        QVERIFY(m_dir->isValid());
        m_root = m_dir->filePath(u"backlight"_s);
        QVERIFY(QDir().mkpath(m_root));
    }
    void cleanup() { m_logind.reset(); }

    void curve()
    {
        QCOMPARE(Backlight::percentOf(0, kMax), 0);
        QCOMPARE(Backlight::percentOf(kMax, kMax), 100);
        QCOMPARE(Backlight::percentOf(kStart, kMax), 73);
        QCOMPARE(Backlight::percentOf(1, 0), 0);
        QCOMPARE(Backlight::rawOf(100, kMax), kMax);
        QCOMPARE(Backlight::rawOf(0, kMax), Backlight::rawOf(Backlight::kMinPercent, kMax));
        QCOMPARE(Backlight::rawOf(-kStep, kMax), 1);
        QCOMPARE(Backlight::rawOf(100 + kStep, kMax), kMax);
        QCOMPARE(Backlight::rawOf(kHalf, 0), 0);
        int last = 0;
        for (int p = 0; p <= kFull; ++p) {
            const int raw = Backlight::rawOf(p, kMax);
            QVERIFY(raw >= 1 && raw >= last);
            last = raw;
            if (p >= kRoundTripFrom) {
                QCOMPARE(Backlight::percentOf(raw, kMax), p);
            }
        }
    }

    // every step moves, even where the curve maps a small step back to the same level
    void coarseSteps()
    {
        int raw = 1;
        for (int i = 0; i < kCoarse; ++i) {
            const int next = Backlight::stepFrom(raw, kCoarse, kStep);
            QVERIFY(next > raw || raw == kCoarse);
            raw = next;
        }
        QCOMPARE(raw, kCoarse);
        for (int i = 0; i < kCoarse; ++i) {
            const int next = Backlight::stepFrom(raw, kCoarse, -kStep);
            QVERIFY(next < raw || raw == 1);
            raw = next;
        }
        QCOMPARE(raw, 1);
        QCOMPARE(Backlight::stepFrom(kMax, kMax, kStep), kMax);
        QCOMPARE(Backlight::stepFrom(1, kMax, -kStep), 1);
    }

    void choose_data()
    {
        QTest::addColumn<QList<Device>>("devices");
        QTest::addColumn<QString>("chosen");
        const Device acpi{u"acpi_video0"_s, Type::Firmware, Panel::Unknown, kCoarse};
        const Device platform{u"dell_backlight"_s, Type::Platform, Panel::Unknown, 15};
        const Device intel{u"intel_backlight"_s, Type::Raw, Panel::Lit, 96000};
        const Device amd{u"amdgpu_bl1"_s, Type::Raw, Panel::Lit, kMax};
        const Device nvidiaOff{u"nvidia_0"_s, Type::Raw, Panel::Off, 100};
        const Device nvidiaUnknown{u"nvidia_0"_s, Type::Raw, Panel::Unknown, 100};
        const Device dead{u"aaa_dead"_s, Type::Firmware, Panel::Unknown, 0};
        QTest::newRow("none") << QList<Device>{} << QString();
        QTest::newRow("only one") << QList<Device>{amd} << amd.name;
        QTest::newRow("firmware first") << QList<Device>{intel, acpi} << acpi.name;
        QTest::newRow("platform before raw") << QList<Device>{intel, platform} << platform.name;
        QTest::newRow("firmware before platform") << QList<Device>{platform, acpi} << acpi.name;
        QTest::newRow("hybrid: the lit panel") << QList<Device>{nvidiaOff, amd} << amd.name;
        QTest::newRow("hybrid: lit before unknown") << QList<Device>{nvidiaUnknown, amd} << amd.name;
        QTest::newRow("same rank: by name") << QList<Device>{intel, amd} << amd.name;
        QTest::newRow("no range is skipped") << QList<Device>{dead, amd} << amd.name;
        QTest::newRow("only a dead one") << QList<Device>{dead} << QString();
    }
    void choose()
    {
        QFETCH(QList<Device>, devices);
        QFETCH(QString, chosen);
        const std::optional<Device> best = Backlight::choose(devices);
        QCOMPARE(best ? best->name : QString(), chosen);
    }

    void scanReadsTheFolder()
    {
        QVERIFY(addDevice(m_root, u"amdgpu_bl1"_s, u"raw"_s, kMax, kStart, u"connected"_s));
        QVERIFY(addDevice(m_root, u"nvidia_0"_s, u"raw"_s, 100, 50, u"disconnected"_s));
        QVERIFY(addDevice(m_root, u"acpi_video0"_s, u"firmware"_s, 0, 0));
        const QList<Device> devices = Backlight::scan(m_root);
        QCOMPARE(devices.size(), 3);
        QCOMPARE(devices.at(0).name, u"acpi_video0"_s);
        QCOMPARE(devices.at(0).type, Type::Firmware);
        QCOMPARE(devices.at(0).panel, Panel::Unknown);
        QCOMPARE(devices.at(0).max, 0);
        QCOMPARE(devices.at(1).panel, Panel::Lit);
        QCOMPARE(devices.at(1).max, kMax);
        QCOMPARE(devices.at(2).panel, Panel::Off);
        const std::optional<Device> chosen = Backlight::choose(devices);
        QVERIFY(chosen.has_value());
        QCOMPARE(chosen.value_or(Device{}).name, u"amdgpu_bl1"_s);
    }

    void readsAndFollows()
    {
        QVERIFY(addDevice(m_root, u"amdgpu_bl1"_s, u"raw"_s, kMax, kStart, u"connected"_s));
        auto backlight = make();
        QVERIFY(backlight->available());
        QCOMPARE(backlight->device(), u"amdgpu_bl1"_s);
        QCOMPARE(backlight->max(), kMax);
        QCOMPARE(backlight->raw(), kStart);
        QCOMPARE(backlight->percent(), 73);
        QCOMPARE(backlight->error(), Error::None);
        QSignalSpy percent(backlight.get(), &Backlight::percentChanged);
        // changed outside Oblio (a firmware key, another tool)
        QVERIFY(writeFile(m_root + u"/amdgpu_bl1/brightness"_s, QByteArray::number(Backlight::rawOf(kHalf, kMax))));
        QVERIFY(percent.wait(kWaitMs));
        QCOMPARE(backlight->percent(), kHalf);
        QVERIFY(writeFile(m_root + u"/amdgpu_bl1/brightness"_s, QByteArray::number(kMax)));
        QTRY_COMPARE_WITH_TIMEOUT(backlight->percent(), kFull, kWaitMs);
    }

    void devicesComeAndGo()
    {
        QVERIFY(addDevice(m_root, u"intel_backlight"_s, u"raw"_s, kMax, kStart));
        auto backlight = make();
        QCOMPARE(backlight->device(), u"intel_backlight"_s);
        QSignalSpy device(backlight.get(), &Backlight::deviceChanged);
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"now .acpi_video0"_s));
        QVERIFY(addDevice(m_root, u"acpi_video0"_s, u"firmware"_s, kCoarse, kCoarse));
        QTRY_COMPARE_WITH_TIMEOUT(backlight->device(), u"acpi_video0"_s, kWaitMs);
        QCOMPARE(backlight->percent(), 100);
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"now .intel_backlight"_s));
        QVERIFY(QDir(m_root + u"/acpi_video0"_s).removeRecursively());
        QTRY_COMPARE_WITH_TIMEOUT(backlight->device(), u"intel_backlight"_s, kWaitMs);
        QVERIFY(QDir(m_root + u"/intel_backlight"_s).removeRecursively());
        QTRY_VERIFY_WITH_TIMEOUT(!backlight->available(), kWaitMs);
        QCOMPARE(backlight->error(), Error::NoDevice);
        QCOMPARE(backlight->percent(), 0);
        QCOMPARE(device.count(), 3);
    }

    void noDevice()
    {
        if (!withLogind()) {
            return;
        }
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"no backlight in"_s));
        auto backlight = make();
        QVERIFY(!backlight->available());
        QCOMPARE(backlight->error(), Error::NoDevice);
        backlight->setPercent(kHalf);
        backlight->step(kStep);
        QTest::qWait(kSettleMs);
        QCOMPARE(m_logind->calls().size(), 0);
    }

    void writesThroughLogind()
    {
        QVERIFY(addDevice(m_root, u"amdgpu_bl1"_s, u"raw"_s, kMax, kStart, u"connected"_s));
        if (!withLogind()) {
            return;
        }
        auto backlight = make();
        backlight->setPercent(kHalf);
        QCOMPARE(backlight->percent(), 73); // the request alone changes nothing
        QTRY_COMPARE_WITH_TIMEOUT(backlight->percent(), kHalf, kWaitMs);
        QCOMPARE(m_logind->calls().size(), 1);
        QCOMPARE(m_logind->calls().at(0).subsystem, u"backlight"_s);
        QCOMPARE(m_logind->calls().at(0).name, u"amdgpu_bl1"_s);
        QCOMPARE(m_logind->calls().at(0).value, uint(Backlight::rawOf(kHalf, kMax)));
        QCOMPARE(fileValue(u"amdgpu_bl1"_s), Backlight::rawOf(kHalf, kMax));
        QCOMPARE(backlight->error(), Error::None);
        // already there (a key held at the end): nothing sent
        backlight->setPercent(kHalf);
        backlight->step(-kFull);
        backlight->step(-kStep);
        QTest::qWait(kSettleMs);
        QCOMPARE(m_logind->calls().size(), 2);
        QCOMPARE(m_logind->calls().at(1).value, 1U);
    }

    // a fast drag: the first value at once, then at most one per gap, the last always
    void burstIsCoalesced()
    {
        QVERIFY(addDevice(m_root, u"amdgpu_bl1"_s, u"raw"_s, kMax, kStart, u"connected"_s));
        if (!withLogind()) {
            return;
        }
        auto backlight = make();
        for (int i = 0; i < kBurst; ++i) {
            backlight->setPercent(i + 1);
        }
        QTRY_COMPARE_WITH_TIMEOUT(backlight->percent(), kBurst, kWaitMs);
        QTest::qWait(kSettleMs);
        QCOMPARE(m_logind->calls().size(), 2);
        QCOMPARE(m_logind->calls().at(0).value, uint(Backlight::rawOf(1, kMax)));
        QCOMPARE(m_logind->calls().at(1).value, uint(Backlight::rawOf(kBurst, kMax)));
    }

    void spreadIsOnePerGap()
    {
        QVERIFY(addDevice(m_root, u"amdgpu_bl1"_s, u"raw"_s, kMax, kStart, u"connected"_s));
        if (!withLogind()) {
            return;
        }
        m_logind->setReplyAfterMs(kSlowReplyMs / 4);
        auto backlight = make();
        QElapsedTimer clock;
        clock.start();
        for (int i = 0; i < kSpreadCalls; ++i) {
            backlight->setPercent(1 + i % kFull);
            QTest::qWait(kSpreadEveryMs);
        }
        const qint64 spent = clock.elapsed();
        QTRY_COMPARE_WITH_TIMEOUT(backlight->percent(), kFull, kWaitMs);
        QTest::qWait(kSettleMs);
        const qsizetype calls = m_logind->calls().size();
        QVERIFY2(calls <= spent / Backlight::kGapMs + 2 && calls > 1,
                 qPrintable(u"%1 calls in %2 ms"_s.arg(calls).arg(spent)));
        QCOMPARE(m_logind->calls().last().value, uint(kMax));
    }

    // keys held down: each step starts from the last one asked for, not from the value the kernel hasn't shown yet
    void stepsAccumulate()
    {
        QVERIFY(addDevice(m_root, u"amdgpu_bl1"_s, u"raw"_s, kMax, kStart, u"connected"_s));
        if (!withLogind()) {
            return;
        }
        m_logind->setReplyAfterMs(kSlowReplyMs);
        auto backlight = make();
        backlight->step(kStep);
        backlight->step(kStep);
        backlight->step(kStep);
        const int expected = Backlight::stepFrom(Backlight::stepFrom(Backlight::stepFrom(kStart, kMax, kStep), kMax, kStep),
                                                 kMax, kStep);
        QTRY_COMPARE_WITH_TIMEOUT(backlight->raw(), expected, kWaitMs);
        QCOMPARE(backlight->percent(), 73 + 3 * kStep);
        QCOMPARE(m_logind->calls().last().value, uint(expected));
        // settled: the next step starts from the kernel's value
        QTest::qWait(kSettleMs);
        backlight->step(-kStep);
        QTRY_COMPARE_WITH_TIMEOUT(backlight->percent(), 73 + 2 * kStep, kWaitMs);
    }

    void refused()
    {
        QVERIFY(addDevice(m_root, u"amdgpu_bl1"_s, u"raw"_s, kMax, kStart, u"connected"_s));
        if (!withLogind()) {
            return;
        }
        m_logind->setFail(true);
        auto backlight = make();
        QSignalSpy error(backlight.get(), &Backlight::errorChanged);
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"didn't set the brightness .*NotInControl"_s));
        backlight->setPercent(kHalf);
        QVERIFY(error.wait(kWaitMs));
        QCOMPARE(backlight->error(), Error::WriteFailed);
        QCOMPARE(backlight->percent(), 73);
        m_logind->setFail(false);
        backlight->setPercent(kHalf);
        QTRY_COMPARE_WITH_TIMEOUT(backlight->error(), Error::None, kWaitMs);
        QCOMPARE(backlight->percent(), kHalf);
    }

    // destroyed with a call on its way: its answer is dropped
    void destroyedEarly()
    {
        QVERIFY(addDevice(m_root, u"amdgpu_bl1"_s, u"raw"_s, kMax, kStart, u"connected"_s));
        if (!withLogind()) {
            return;
        }
        m_logind->setReplyAfterMs(kSlowReplyMs);
        auto backlight = make();
        backlight->setPercent(kHalf);
        backlight->setPercent(kHalf + kStep);
        QTRY_COMPARE_WITH_TIMEOUT(m_logind->calls().size(), 1, kWaitMs);
        backlight.reset();
        QTest::qWait(kSlowReplyMs * 2);
        QCOMPARE(m_logind->calls().size(), 1);
    }
};

int main(int argc, char **argv)
{
    // nothing here may reach the real buses: dead addresses, each test points at its own mock
    qputenv("DBUS_SYSTEM_BUS_ADDRESS", kDeadBus);
    qputenv("DBUS_SESSION_BUS_ADDRESS", kDeadBus);
    QCoreApplication app(argc, argv);
    TestBacklight test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_backlight.moc"
