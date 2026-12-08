// SPDX-License-Identifier: GPL-3.0-or-later
// Launch (QML singleton): opening files and running launchers, with GIO the way Files does, and Files' own window
// for "Show in Files" (org.freedesktop.FileManager1 over D-Bus).
// Items are absolute paths or file:// URIs.
// Owns: one thread-pool job per call (GIO may block: D-Bus activation, a slow disk); their watchers.
// Exposes: open (each in its default app), launch (a .desktop launcher; D1: only when executable AND marked trusted,
// unless the user just confirmed it), openWith (a desktop entry id), appsFor (the apps for a content type, default
// first, synchronous: GLib's MIME cache), showInFiles, run (a command line, e.g. the Settings terminal, in a folder).
// Fails: failed(action, subject, message) with GIO's or D-Bus's message, plus a warning in oblio.core.files;
// a call never means the app started.
// Reload: a new engine makes a new one; answers for a destroyed one are dropped (apps already started keep running).
#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <functional>

namespace Oblio::Core {

class Launch : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    enum class Action { Open, Launch, OpenWith, ShowInFiles, Run };
    Q_ENUM(Action)
    // Checked: refused unless trusted; Confirmed: the user was asked and said run it
    enum class Consent { Checked, Confirmed };
    Q_ENUM(Consent)

    explicit Launch(QObject *parent = nullptr);

    Q_INVOKABLE void open(const QStringList &items);
    Q_INVOKABLE void launch(const QString &launcher, const QStringList &files, Oblio::Core::Launch::Consent consent);
    Q_INVOKABLE void openWith(const QString &appId, const QStringList &items);
    // [{ id, name }], the default first, apps hidden from menus left out
    Q_INVOKABLE [[nodiscard]] QVariantList appsFor(const QString &contentType) const;
    Q_INVOKABLE void showInFiles(const QStringList &items);
    // a command line (no shell) started in dir, detached
    Q_INVOKABLE void run(const QStringList &command, const QString &dir);

Q_SIGNALS:
    void failed(Oblio::Core::Launch::Action action, const QString &subject, const QString &message);

private:
    // work returns "" or what went wrong; runs on the thread pool
    void async(Action action, const QString &subject, std::function<QString()> work);
};

} // namespace Oblio::Core
