// SPDX-License-Identifier: GPL-3.0-or-later
// FileClipboard (QML singleton): files on the clipboard the way Files puts them there, through Qt's clipboard.
// Writing offers three formats: x-special/gnome-copied-files ("copy"/"cut" + URIs: Files), text/uri-list (browsers,
// Qt apps) and text/plain (paths: terminals). Reading takes Files' format first, else a uri-list.
// A layer surface can always write the clipboard but reads it only while it holds the keyboard (tested): read on
// a key or right-click on the desktop, which takes the keys first; `hasFiles` follows Qt's dataChanged.
// Owns: nothing (the QGuiApplication's clipboard).
// Exposes: hasFiles, setFiles(uris, mode), files(), mode(), clearIf(uris).
// Fails: no files -> files() is empty; URIs that aren't local files are left out.
#pragma once

#include <QObject>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

namespace Oblio::Core {

class FileClipboard : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool hasFiles READ hasFiles NOTIFY hasFilesChanged FINAL)

public:
    enum class Mode { Copy, Cut };
    Q_ENUM(Mode)

    explicit FileClipboard(QObject *parent = nullptr);

    [[nodiscard]] bool hasFiles() const { return m_hasFiles; }
    // items: paths or file:// URIs
    Q_INVOKABLE void setFiles(const QStringList &items, Oblio::Core::FileClipboard::Mode mode);
    // the local files' URIs on the clipboard (reads it: a pipe on Wayland)
    Q_INVOKABLE [[nodiscard]] QStringList files() const;
    Q_INVOKABLE [[nodiscard]] Oblio::Core::FileClipboard::Mode mode() const;
    // empties it, only while it still holds these files as cut (after they've moved, like Files)
    Q_INVOKABLE void clearIf(const QStringList &uris);

    // the formats' contents (tests)
    [[nodiscard]] static QByteArray gnomeFormat(const QStringList &uris, Mode mode);
    [[nodiscard]] static QStringList parseGnome(const QByteArray &data, Mode *mode);

Q_SIGNALS:
    void hasFilesChanged();

private:
    void update();

    bool m_hasFiles = false;
};

} // namespace Oblio::Core
