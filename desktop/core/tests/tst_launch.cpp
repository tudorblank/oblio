// SPDX-License-Identifier: GPL-3.0-or-later
// Launch: apps for a type, a file opened in its default app, an untrusted launcher refused (and run once confirmed),
// a Link launcher, openWith, a command in a folder, Show in Files failing without a bus; FileClipboard's formats.
#include "FileClipboard.h"
#include "Launch.h"
#include "TestEnv.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QMimeData>
#include <QProcess>
#include <QSignalSpy>
#include <QTest>
#include <QUrl>

using namespace Qt::StringLiterals;
using Oblio::Core::FileClipboard;
using Oblio::Core::Launch;

namespace {
constexpr int kTimeoutMs = 10000;
constexpr int kNotRunMs = 200; // long enough for a refused launcher to have run
constexpr int kEarly = 10;
constexpr int kLateMs = 100;
} // namespace

class TestLaunch : public QObject
{
    Q_OBJECT

    QString m_out;    // where the test app writes what it was given
    QString m_files;  // a folder of test files

    [[nodiscard]] QString marker(const QString &name) const { return m_out + u'/' + name; }

private Q_SLOTS:
    void initTestCase()
    {
        const QString home = TestEnv::home().path();
        m_out = home + u"/out"_s;
        m_files = home + u"/files"_s;
        QDir().mkpath(m_out);
        QDir().mkpath(m_files);
        const QString apps = home + u"/.local/share/applications"_s;
        QDir().mkpath(apps);
        // the test app: touches out/<file name>.opened for each file it gets
        const QByteArray exec = "Exec=sh -c 'for f; do touch \"" + QFile::encodeName(m_out) + "/${f##*/}.opened\"; done' sh %F\n";
        QVERIFY(TestEnv::writeRaw(apps, "oblio-test.desktop",
                                  "[Desktop Entry]\nType=Application\nName=Oblio Test\nMimeType=text/x-oblio-test;\n" + exec));
        QVERIFY(TestEnv::writeRaw(apps, "oblio-hidden.desktop",
                                  "[Desktop Entry]\nType=Application\nName=Hidden\nNoDisplay=true\nMimeType=text/x-oblio-test;\nExec=true\n"));
        QVERIFY(TestEnv::writeRaw(home + u"/.config"_s, "mimeapps.list",
                                  "[Default Applications]\ntext/x-oblio-test=oblio-test.desktop\n"));
        // a type of its own: *.oblio
        const QString mime = home + u"/.local/share/mime"_s;
        QDir().mkpath(mime + u"/packages"_s);
        QVERIFY(TestEnv::writeRaw(mime + u"/packages"_s, "oblio-test.xml",
                                  "<?xml version=\"1.0\"?>\n<mime-info xmlns=\"http://www.freedesktop.org/standards/shared-mime-info\">"
                                  "<mime-type type=\"text/x-oblio-test\"><glob pattern=\"*.oblio\"/></mime-type></mime-info>\n"));
        QProcess update;
        update.start(u"update-mime-database"_s, {mime});
        QVERIFY(update.waitForFinished(kTimeoutMs));
        // GLib finds an app's types through the folder's mimeinfo.cache (what packages and Files' installs make)
        update.start(u"update-desktop-database"_s, {apps});
        QVERIFY(update.waitForFinished(kTimeoutMs));
    }
    void init() { QTest::failOnWarning(QRegularExpression(u"^(?!.*failed)"_s)); }

    void appsFor()
    {
        Launch launch;
        const QVariantList apps = launch.appsFor(u"text/x-oblio-test"_s);
        QVERIFY(!apps.isEmpty());
        QCOMPARE(apps.first().toMap().value(u"id"_s).toString(), u"oblio-test.desktop"_s);
        QCOMPARE(apps.first().toMap().value(u"name"_s).toString(), u"Oblio Test"_s);
        for (const QVariant &app : apps) {
            QVERIFY(app.toMap().value(u"id"_s).toString() != u"oblio-hidden.desktop"_s);
        }
        QVERIFY(launch.appsFor(QString()).isEmpty());
    }

    void openInDefaultApp()
    {
        QVERIFY(TestEnv::writeRaw(m_files, "doc.oblio"));
        Launch launch;
        launch.open({m_files + u"/doc.oblio"_s});
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(marker(u"doc.oblio.opened"_s)), kTimeoutMs);
        launch.openWith(u"oblio-test"_s, {QUrl::fromLocalFile(m_files + u"/with.txt"_s).toString()});
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(marker(u"with.txt.opened"_s)), kTimeoutMs);
        QSignalSpy failed(&launch, &Launch::failed);
        launch.openWith(u"no-such-app"_s, {m_files});
        QVERIFY(failed.wait(kTimeoutMs));
        QCOMPARE(failed.first().at(0).value<Launch::Action>(), Launch::Action::OpenWith);
    }

    void launcherTrust()
    {
        const QByteArray exec = "Exec=touch " + QFile::encodeName(marker(u"ran"_s)) + "\n";
        QVERIFY(TestEnv::writeRaw(m_files, "run.desktop", "[Desktop Entry]\nType=Application\nName=Run\n" + exec));
        QFile::setPermissions(m_files + u"/run.desktop"_s, QFile::permissions(m_files + u"/run.desktop"_s) | QFile::ExeUser);
        Launch launch;
        QSignalSpy failed(&launch, &Launch::failed);
        // executable but not marked (these tests have no GVfs, so never marked): refused
        launch.launch(m_files + u"/run.desktop"_s, {}, Launch::Consent::Checked);
        QVERIFY(failed.wait(kTimeoutMs));
        QCOMPARE(failed.first().at(0).value<Launch::Action>(), Launch::Action::Launch);
        QTest::qWait(kNotRunMs);
        QVERIFY(!QFile::exists(marker(u"ran"_s)));
        launch.launch(m_files + u"/run.desktop"_s, {}, Launch::Consent::Confirmed);
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(marker(u"ran"_s)), kTimeoutMs);
        // not a launcher at all
        QVERIFY(TestEnv::writeRaw(m_files, "bad.desktop", "[Desktop Entry]\nType=Application\nName=Bad\n"));
        launch.launch(m_files + u"/bad.desktop"_s, {}, Launch::Consent::Confirmed);
        QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 2, kTimeoutMs);
    }

    void runInFolder()
    {
        Launch launch;
        launch.run({u"sh"_s, u"-c"_s, u"pwd > \"$0\""_s, marker(u"pwd"_s)}, m_files);
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo(marker(u"pwd"_s)).size() > 0, kTimeoutMs);
        QFile f(marker(u"pwd"_s));
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(QString::fromLocal8Bit(f.readAll().trimmed()), m_files);
        QSignalSpy failed(&launch, &Launch::failed);
        launch.run({u"/nonexistent/program"_s}, m_files);
        QVERIFY(failed.wait(kTimeoutMs));
        launch.run({}, m_files);
        QCOMPARE(failed.count(), 2);
    }

    void showInFilesWithoutBus()
    {
        Launch launch;
        QSignalSpy failed(&launch, &Launch::failed);
        launch.showInFiles({m_files});
        QVERIFY(failed.wait(kTimeoutMs));
        QCOMPARE(failed.first().at(0).value<Launch::Action>(), Launch::Action::ShowInFiles);
    }

    void destroyedEarly()
    {
        for (int i = 0; i < kEarly; ++i) {
            Launch launch;
            launch.openWith(u"no-such-app"_s, {m_files});
        }
        QTest::qWait(kLateMs);
    }

    void clipboardFormats()
    {
        FileClipboard::Mode mode = FileClipboard::Mode::Copy;
        const QStringList uris = FileClipboard::parseGnome("cut\nfile:///a%20b\nhttp://x/y\nfile:///c\n", &mode);
        QCOMPARE(mode, FileClipboard::Mode::Cut);
        QCOMPARE(uris, (QStringList{u"file:///a%20b"_s, u"file:///c"_s}));
        QCOMPARE(FileClipboard::gnomeFormat({u"file:///a"_s}, FileClipboard::Mode::Copy), QByteArray("copy\nfile:///a"));
    }

    void clipboard()
    {
        FileClipboard files;
        QSignalSpy has(&files, &FileClipboard::hasFilesChanged);
        QGuiApplication::clipboard()->setText(u"just text"_s);
        QTRY_VERIFY(!files.hasFiles());
        files.setFiles({m_files + u"/a b.txt"_s, QUrl::fromLocalFile(m_files + u"/c#d"_s).toString()}, FileClipboard::Mode::Cut);
        QTRY_VERIFY(files.hasFiles());
        const QStringList uris = files.files();
        QCOMPARE(uris.size(), 2);
        QCOMPARE(QUrl(uris.at(1)).toLocalFile(), m_files + u"/c#d"_s);
        QCOMPARE(files.mode(), FileClipboard::Mode::Cut);
        const QMimeData *data = QGuiApplication::clipboard()->mimeData();
        QCOMPARE(data->urls().size(), 2);
        QCOMPARE(data->text(), m_files + u"/a b.txt\n"_s + m_files + u"/c#d"_s);
        // only what it still holds is cleared
        files.clearIf({u"file:///other"_s});
        QVERIFY(files.hasFiles());
        files.clearIf(uris);
        QTRY_VERIFY(!files.hasFiles());
        // another app's plain uri-list
        auto *other = new QMimeData;
        other->setUrls({QUrl::fromLocalFile(u"/x"_s), QUrl(u"https://example.org"_s)});
        QGuiApplication::clipboard()->setMimeData(other);
        QTRY_VERIFY(files.hasFiles());
        QCOMPARE(files.files(), QStringList{u"file:///x"_s});
        QCOMPARE(files.mode(), FileClipboard::Mode::Copy);
    }
};

int main(int argc, char **argv)
{
    TestEnv::setUp(); // before the app: nothing may reach the user's session bus or folders
    QGuiApplication app(argc, argv);
    TestLaunch test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}
#include "tst_launch.moc"
