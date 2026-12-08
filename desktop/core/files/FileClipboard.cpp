// SPDX-License-Identifier: GPL-3.0-or-later
#include "FileClipboard.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QMimeData>
#include <QUrl>

using namespace Qt::StringLiterals;

namespace Oblio::Core {

namespace {

const QString kGnome = u"x-special/gnome-copied-files"_s;
const QString kUriList = u"text/uri-list"_s;

// only in a GUI application (a plain QCoreApplication has no clipboard)
QClipboard *clipboard()
{
    return qobject_cast<QGuiApplication *>(QCoreApplication::instance()) != nullptr ? QGuiApplication::clipboard()
                                                                                  : nullptr;
}

QUrl localUrl(const QString &item)
{
    // an absolute path, or a URI (another app's http://... is no file)
    const QUrl url = item.startsWith(u'/') ? QUrl::fromLocalFile(item) : QUrl(item, QUrl::StrictMode);
    return url.isValid() && url.isLocalFile() ? url : QUrl();
}

} // namespace

FileClipboard::FileClipboard(QObject *parent)
    : QObject(parent)
{
    if (QClipboard *board = clipboard()) {
        connect(board, &QClipboard::dataChanged, this, &FileClipboard::update);
        update();
    }
}

void FileClipboard::update()
{
    const QMimeData *data = clipboard()->mimeData();
    const bool has = data != nullptr && (data->hasFormat(kGnome) || data->hasFormat(kUriList));
    if (has != m_hasFiles) {
        m_hasFiles = has;
        Q_EMIT hasFilesChanged();
    }
}

QByteArray FileClipboard::gnomeFormat(const QStringList &uris, Mode mode)
{
    QByteArray text = mode == Mode::Cut ? "cut" : "copy";
    for (const QString &uri : uris) {
        text += '\n' + uri.toUtf8();
    }
    return text;
}

QStringList FileClipboard::parseGnome(const QByteArray &data, Mode *mode)
{
    QList<QByteArray> lines = data.split('\n');
    const QByteArray op = lines.isEmpty() ? QByteArray() : lines.takeFirst().trimmed();
    if (mode != nullptr) {
        *mode = op == "cut" ? Mode::Cut : Mode::Copy;
    }
    QStringList uris;
    for (const QByteArray &line : std::as_const(lines)) {
        const QUrl url = localUrl(QString::fromUtf8(line.trimmed()));
        if (!url.isEmpty()) {
            uris.append(url.toString(QUrl::FullyEncoded));
        }
    }
    return uris;
}

void FileClipboard::setFiles(const QStringList &items, Mode mode)
{
    QClipboard *board = clipboard();
    if (board == nullptr || items.isEmpty()) {
        return;
    }
    QStringList uris;
    QList<QUrl> urls;
    QStringList paths;
    for (const QString &item : items) {
        const QUrl url = localUrl(item);
        if (url.isEmpty()) {
            continue;
        }
        urls.append(url);
        uris.append(url.toString(QUrl::FullyEncoded));
        paths.append(url.toLocalFile());
    }
    auto *data = new QMimeData;
    data->setData(kGnome, gnomeFormat(uris, mode));
    data->setUrls(urls);
    data->setText(paths.join(u'\n'));
    board->setMimeData(data);
}

QStringList FileClipboard::files() const
{
    QClipboard *board = clipboard();
    const QMimeData *data = board != nullptr ? board->mimeData() : nullptr;
    if (data == nullptr) {
        return {};
    }
    if (data->hasFormat(kGnome)) {
        return parseGnome(data->data(kGnome), nullptr);
    }
    QStringList uris;
    const QList<QUrl> urls = data->urls();
    for (const QUrl &url : urls) {
        if (url.isValid() && url.isLocalFile()) {
            uris.append(url.toString(QUrl::FullyEncoded));
        }
    }
    return uris;
}

FileClipboard::Mode FileClipboard::mode() const
{
    QClipboard *board = clipboard();
    const QMimeData *data = board != nullptr ? board->mimeData() : nullptr;
    Mode mode = Mode::Copy;
    if (data != nullptr && data->hasFormat(kGnome)) {
        static_cast<void>(parseGnome(data->data(kGnome), &mode));
    }
    return mode;
}

void FileClipboard::clearIf(const QStringList &uris)
{
    QClipboard *board = clipboard();
    if (board != nullptr && mode() == Mode::Cut && files() == uris) {
        board->clear();
    }
}

} // namespace Oblio::Core
