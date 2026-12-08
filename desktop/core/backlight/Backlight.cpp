// SPDX-License-Identifier: GPL-3.0-or-later
#include "Backlight.h"

#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDir>
#include <QFile>
#include <QLoggingCategory>
#include <QSocketNotifier>
#include <QUuid>

#include <libudev.h>

#include <algorithm>
#include <cmath>
#include <tuple>

using namespace Qt::StringLiterals;

namespace Oblio::Core {

Q_STATIC_LOGGING_CATEGORY(lcBacklight, "oblio.core.backlight", QtWarningMsg)

namespace {

const auto kSysRoot = u"/sys/class/backlight"_s;
const auto kLogind = u"org.freedesktop.login1"_s;
// the caller's own session
const auto kSession = u"/org/freedesktop/login1/session/auto"_s;
const auto kSessionInterface = u"org.freedesktop.login1.Session"_s;
constexpr int kFullPercent = 100;
constexpr qint64 kAttributeBytes = 64; // a number or a word

// a sysfs attribute's first line; empty when it can't be read
QString attribute(const QString &dir, const QString &name)
{
    QFile file(dir + u'/' + name);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return QString::fromLatin1(file.read(kAttributeBytes)).trimmed();
}

int number(const QString &dir, const QString &name)
{
    bool ok = false;
    const int value = attribute(dir, name).toInt(&ok);
    return ok ? value : -1;
}

Backlight::Type typeOf(const QString &type)
{
    if (type == u"firmware"_s) {
        return Backlight::Type::Firmware;
    }
    if (type == u"platform"_s) {
        return Backlight::Type::Platform;
    }
    if (type == u"raw"_s) {
        return Backlight::Type::Raw;
    }
    return Backlight::Type::Unknown;
}

// the DRM connector a device belongs to (amdgpu, i915, nouveau: device -> card1-eDP-1)
Backlight::Panel panelOf(const QString &dir)
{
    const QString parent = dir + u"/device"_s;
    const QString status = attribute(parent, u"status"_s);
    const QString enabled = attribute(parent, u"enabled"_s);
    if (status.isEmpty() && enabled.isEmpty()) {
        return Backlight::Panel::Unknown;
    }
    return status == u"connected"_s && enabled != u"disabled"_s ? Backlight::Panel::Lit : Backlight::Panel::Off;
}

QDBusConnection openBus(const QString &testBus, const QString &name)
{
    return testBus.isEmpty() ? QDBusConnection::systemBus() : QDBusConnection::connectToBus(testBus, name);
}

struct UdevDeleter {
    void operator()(udev *u) const { udev_unref(u); }
    void operator()(udev_monitor *m) const { udev_monitor_unref(m); }
    void operator()(udev_device *d) const { udev_device_unref(d); }
};

} // namespace

struct Backlight::Udev {
    std::unique_ptr<udev, UdevDeleter> context{udev_new()};
    std::unique_ptr<udev_monitor, UdevDeleter> monitor;
};

Backlight::Backlight(QObject *parent)
    : QObject(parent)
    , m_root(qEnvironmentVariable("OBLIO_BACKLIGHT_ROOT", kSysRoot))
    , m_testBus(qEnvironmentVariable("OBLIO_BACKLIGHT_BUS"))
    , m_busName(u"oblio-backlight-"_s + QUuid::createUuid().toString(QUuid::Id128))
    , m_bus(openBus(m_testBus, m_busName))
{
    if (m_root != kSysRoot) {
        qCWarning(lcBacklight) << "reading the test folder" << m_root << "(OBLIO_BACKLIGHT_ROOT), not" << kSysRoot;
    }
    if (!m_testBus.isEmpty()) {
        qCWarning(lcBacklight) << "writing on the test bus" << m_testBus << "(OBLIO_BACKLIGHT_BUS), not the system bus";
    }
    m_gap.setSingleShot(true);
    m_gap.setInterval(kGapMs);
    connect(&m_gap, &QTimer::timeout, this, &Backlight::flush);
    if (m_root == kSysRoot) {
        watchUdev();
    } else {
        m_files = new QFileSystemWatcher({m_root}, this);
        connect(m_files, &QFileSystemWatcher::directoryChanged, this, &Backlight::rescan);
        connect(m_files, &QFileSystemWatcher::fileChanged, this, &Backlight::rescan);
    }
    rescan();
    if (m_device.isEmpty()) {
        qCWarning(lcBacklight) << "no backlight in" << m_root << ": brightness is off";
    }
}

Backlight::~Backlight()
{
    if (!m_testBus.isEmpty()) {
        QDBusConnection::disconnectFromBus(m_busName);
    }
}

void Backlight::watchUdev()
{
    auto watch = std::make_unique<Udev>();
    if (watch->context) {
        watch->monitor.reset(udev_monitor_new_from_netlink(watch->context.get(), "udev"));
    }
    if (!watch->monitor
        || udev_monitor_filter_add_match_subsystem_devtype(watch->monitor.get(), "backlight", nullptr) < 0
        || udev_monitor_enable_receiving(watch->monitor.get()) < 0) {
        qCWarning(lcBacklight) << "no udev monitor: brightness changed outside Oblio isn't seen";
        return;
    }
    m_udev = std::move(watch);
    m_udevEvents = new QSocketNotifier(udev_monitor_get_fd(m_udev->monitor.get()), QSocketNotifier::Read, this);
    connect(m_udevEvents, &QSocketNotifier::activated, this, &Backlight::readUdev);
}

void Backlight::readUdev()
{
    bool changed = false;
    bool added = false;
    // the socket is non-blocking: read until it is empty
    while (const std::unique_ptr<udev_device, UdevDeleter> event{udev_monitor_receive_device(m_udev->monitor.get())}) {
        const char *action = udev_device_get_action(event.get());
        const char *name = udev_device_get_sysname(event.get());
        if (action == nullptr || name == nullptr) {
            continue;
        }
        if (qstrcmp(action, "change") == 0) {
            changed = changed || QString::fromLocal8Bit(name) == m_device;
        } else {
            added = true;
        }
    }
    if (added) {
        rescan();
    }
    if (changed) {
        reread();
    }
}

QList<Backlight::Device> Backlight::scan(const QString &root)
{
    QList<Device> devices;
    const QStringList names = QDir(root).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    devices.reserve(names.size());
    for (const QString &name : names) {
        const QString dir = root + u'/' + name;
        devices.append(Device{name, typeOf(attribute(dir, u"type"_s)), panelOf(dir), number(dir, u"max_brightness"_s)});
    }
    return devices;
}

std::optional<Backlight::Device> Backlight::choose(const QList<Device> &devices)
{
    std::optional<Device> best;
    for (const Device &device : devices) {
        if (device.max <= 0) {
            continue;
        }
        if (!best
            || std::tuple(device.type, device.panel, device.name) < std::tuple(best->type, best->panel, best->name)) {
            best = device;
        }
    }
    return best;
}

void Backlight::rescan()
{
    const std::optional<Device> chosen = choose(scan(m_root));
    if (!chosen) {
        setValues({}, 0, 0);
        return;
    }
    if (m_files != nullptr) {
        const QString file = m_root + u'/' + chosen->name + u"/brightness"_s;
        const QStringList watched = m_files->files();
        if (!watched.contains(file)) {
            if (!watched.isEmpty()) {
                m_files->removePaths(watched);
            }
            m_files->addPath(file);
        }
    }
    const QString dir = m_root + u'/' + chosen->name;
    setValues(chosen->name, number(dir, u"brightness"_s), chosen->max);
}

void Backlight::reread()
{
    if (m_device.isEmpty()) {
        return;
    }
    const int value = number(m_root + u'/' + m_device, u"brightness"_s);
    if (value < 0) {
        rescan(); // gone
        return;
    }
    setValues(m_device, value, m_max);
}

void Backlight::setValues(const QString &device, int raw, int max)
{
    const bool wasAvailable = available();
    const int oldPercent = percent();
    raw = std::max(raw, 0);
    if (device != m_device) {
        if (!device.isEmpty() && !m_device.isEmpty()) {
            qCWarning(lcBacklight) << "the backlight is now" << device << "(was" << m_device << ")";
        }
        m_device = device;
        m_requested.reset();
        m_wanted.reset();
        Q_EMIT deviceChanged();
    }
    if (max != m_max) {
        m_max = max;
        Q_EMIT maxChanged();
    }
    if (raw != m_raw) {
        m_raw = raw;
        Q_EMIT rawChanged();
    }
    // the kernel's value caught up with everything asked for
    if (m_call == nullptr && !m_wanted) {
        m_requested.reset();
    }
    if (percent() != oldPercent) {
        Q_EMIT percentChanged();
    }
    if (available() != wasAvailable) {
        Q_EMIT availableChanged();
    }
    if (!available()) {
        setError(Error::NoDevice);
    } else if (m_error == Error::NoDevice) {
        setError(Error::None);
    }
}

int Backlight::percentOf(int raw, int max)
{
    if (max <= 0) {
        return 0;
    }
    const double fraction = std::clamp(static_cast<double>(raw) / max, 0.0, 1.0);
    return static_cast<int>(std::lround(kFullPercent * std::pow(fraction, 1 / kExponent)));
}

int Backlight::rawOf(int percent, int max)
{
    if (max <= 0) {
        return 0;
    }
    const double fraction = static_cast<double>(std::clamp(percent, kMinPercent, kFullPercent)) / kFullPercent;
    return std::clamp(static_cast<int>(std::lround(max * std::pow(fraction, kExponent))), 1, max);
}

int Backlight::stepFrom(int raw, int max, int delta)
{
    if (max <= 0) {
        return 0;
    }
    int target = rawOf(percentOf(raw, max) + delta, max);
    // a coarse device (a few levels) can map a small step back to the same level
    if (delta > 0 && target <= raw && raw < max) {
        target = raw + 1;
    } else if (delta < 0 && target >= raw && raw > 1) {
        target = raw - 1;
    }
    return std::clamp(target, 1, max);
}

void Backlight::setPercent(int percent)
{
    request(rawOf(percent, m_max));
}

void Backlight::step(int delta)
{
    request(stepFrom(m_requested.value_or(m_raw), m_max, delta));
}

void Backlight::request(int raw)
{
    // unavailable, or already there (a key held at either end)
    if (!available() || raw == m_requested.value_or(m_raw)) {
        return;
    }
    m_requested = raw;
    m_wanted = raw;
    flush();
}

void Backlight::flush()
{
    if (!m_wanted || m_call != nullptr || m_gap.isActive()) {
        return;
    }
    const int raw = *m_wanted;
    m_wanted.reset();
    m_gap.start();
    QDBusMessage call = QDBusMessage::createMethodCall(kLogind, kSession, kSessionInterface, u"SetBrightness"_s);
    call.setArguments({u"backlight"_s, m_device, static_cast<uint>(raw)});
    call.setAutoStartService(false);
    // parented: deleted after its answer, or with this object (then a late answer is dropped)
    m_call = new QDBusPendingCallWatcher(m_bus.asyncCall(call, kCallTimeoutMs), this);
    connect(m_call, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *self) {
        self->deleteLater();
        m_call = nullptr;
        answered(self->isError() ? self->error().name() + u": "_s + self->error().message() : QString());
    });
}

void Backlight::answered(const QString &error)
{
    if (error.isEmpty()) {
        if (m_error == Error::WriteFailed) {
            setError(Error::None);
        }
    } else {
        qCWarning(lcBacklight) << "logind didn't set the brightness of" << m_device << ":" << error;
        m_requested.reset();
        setError(Error::WriteFailed);
    }
    reread();
    flush();
}

void Backlight::setError(Error error)
{
    if (error != m_error) {
        m_error = error;
        Q_EMIT errorChanged();
    }
}

} // namespace Oblio::Core
