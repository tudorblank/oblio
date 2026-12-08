// SPDX-License-Identifier: GPL-3.0-or-later
// Backlight (QML singleton): the built-in screen's brightness.
// Owns: the choice of one device in /sys/class/backlight, its value, a udev monitor (netlink, filtered in the kernel to
//   the backlight subsystem) and the writes, which go through logind (Session.SetBrightness: no root, no process).
// Exposes: available, device, raw, max, percent (on the perceptual curve: percentOf/rawOf, the one place for it), error;
//   setPercent(int) and step(int): async, one call in flight and at most one per kGapMs, the newest value wins. The
//   value follows the kernel (a udev change event, and a read after each answered write), never the request itself.
// Device: by `type`, firmware > platform > raw (the kernel's sysfs-class-backlight ABI), then a panel that is connected
//   and enabled (hybrid laptops have one device per GPU), then the name. A udev add or remove chooses again. The value
//   read is `brightness` (kept by the backlight core); `actual_brightness` asks the driver, which can be slow.
// Fails: no device -> available false, error NoDevice; logind refusing (or absent) -> error WriteFailed and a warning in
//   oblio.core.backlight; no udev monitor -> a warning, values then change only after Oblio's own writes.
// Reload: a new engine makes a new one; answers for a destroyed one are dropped.
// Test only (never set in a session, each logged): OBLIO_BACKLIGHT_ROOT=<dir> reads that folder instead of
//   /sys/class/backlight and watches its files instead of udev; OBLIO_BACKLIGHT_BUS=<address> sends the writes there.
#pragma once

#include <QDBusConnection>
#include <QFileSystemWatcher>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

#include <memory>
#include <optional>

class QDBusPendingCallWatcher;
class QSocketNotifier;

namespace Oblio::Core {

class Backlight : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool available READ available NOTIFY availableChanged FINAL)
    Q_PROPERTY(QString device READ device NOTIFY deviceChanged FINAL)
    Q_PROPERTY(int raw READ raw NOTIFY rawChanged FINAL)
    Q_PROPERTY(int max READ max NOTIFY maxChanged FINAL)
    Q_PROPERTY(int percent READ percent NOTIFY percentChanged FINAL)
    Q_PROPERTY(Error error READ error NOTIFY errorChanged FINAL)

public:
    enum class Error { None, NoDevice, WriteFailed };
    Q_ENUM(Error)

    // a device's `type` (sysfs-class-backlight), in the order the kernel advises to prefer them
    enum class Type { Firmware, Platform, Raw, Unknown };
    // its panel (the parent DRM connector): Lit = connected and enabled, Unknown = no connector to ask
    enum class Panel { Lit, Unknown, Off };

    struct Device {
        QString name;
        Type type = Type::Unknown;
        Panel panel = Panel::Unknown;
        int max = 0;
    };

    // percent = 100 * (raw / max)^(1/kExponent): even steps for the eye (brightnessctl -e4)
    static constexpr double kExponent = 4;
    static constexpr int kMinPercent = 1; // never off: a black screen can't be fixed with the slider
    static constexpr int kGapMs = 16;     // one write per frame at 60 Hz
    static constexpr int kCallTimeoutMs = 5000;

    explicit Backlight(QObject *parent = nullptr);
    ~Backlight() override;
    Backlight(const Backlight &) = delete;
    Backlight &operator=(const Backlight &) = delete;
    Backlight(Backlight &&) = delete;
    Backlight &operator=(Backlight &&) = delete;

    [[nodiscard]] bool available() const { return !m_device.isEmpty() && m_max > 0; }
    [[nodiscard]] QString device() const { return m_device; }
    [[nodiscard]] int raw() const { return m_raw; }
    [[nodiscard]] int max() const { return m_max; }
    [[nodiscard]] int percent() const { return percentOf(m_raw, m_max); }
    [[nodiscard]] Error error() const { return m_error; }

    // asks for percent (clamped to kMinPercent..100); async
    Q_INVOKABLE void setPercent(int percent);
    // by delta percent from the newest asked-for value, always at least one raw step while there is room; async
    Q_INVOKABLE void step(int delta);

    [[nodiscard]] static int percentOf(int raw, int max);
    [[nodiscard]] static int rawOf(int percent, int max);
    // the raw value a step of delta percent from raw asks for
    [[nodiscard]] static int stepFrom(int raw, int max, int delta);
    // the device to use, or nullopt when none has a usable range
    [[nodiscard]] static std::optional<Device> choose(const QList<Device> &devices);
    // the devices in a backlight class folder
    [[nodiscard]] static QList<Device> scan(const QString &root);

    // the test bus's address; empty on the system bus
    [[nodiscard]] QString testBus() const { return m_testBus; }
    [[nodiscard]] QString root() const { return m_root; }

Q_SIGNALS:
    void availableChanged();
    void deviceChanged();
    void rawChanged();
    void maxChanged();
    void percentChanged();
    void errorChanged();

private:
    struct Udev;

    void watchUdev();
    void readUdev();
    void rescan();
    void reread();
    void request(int raw);
    void flush();
    void answered(const QString &error);
    void setError(Error error);
    void setValues(const QString &device, int raw, int max);

    QString m_root;
    QString m_testBus;
    QString m_busName;
    QDBusConnection m_bus;
    std::unique_ptr<Udev> m_udev;
    QSocketNotifier *m_udevEvents = nullptr;
    QFileSystemWatcher *m_files = nullptr; // test root only
    QString m_device;
    int m_raw = 0;
    int m_max = 0;
    Error m_error = Error::None;
    std::optional<int> m_wanted;    // the newest value not sent yet
    std::optional<int> m_requested; // the newest value asked for, until the kernel's value catches up
    QPointer<QDBusPendingCallWatcher> m_call; // the write on its way
    QTimer m_gap;
};

} // namespace Oblio::Core
