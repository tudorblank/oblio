// SPDX-License-Identifier: GPL-3.0-or-later
// DesktopFolder: a complete first listing, single changes, renames keeping their row, gone rows, crafted names,
// bursts, the folder deleted and made again, thousands of files; launcher parsing; UserDirs.
#include "DesktopFolder.h"
#include "FileEntry.h"
#include "TestEnv.h"
#include "UserDirs.h"

#include <gio/gio.h>

#include <QAbstractItemModelTester>
#include <QElapsedTimer>
#include <QFile>
#include <QProcess>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTest>

#include <cstdio>
#include <unistd.h>
#include <memory>

using namespace Qt::StringLiterals;
using Oblio::Core::DesktopFolder;
using Oblio::Core::FileEntry;
using Oblio::Core::Launcher;
using Oblio::Core::UserDirs;
namespace FileReader = Oblio::Core::FileReader;

namespace {

constexpr int kTimeoutMs = 10000;
constexpr int kRemoveDelayMs = 50;
constexpr int kBurst = 300;
constexpr int kFlicker = 50;
constexpr int kQuietMs = 300;
constexpr int kEarly = 20;
constexpr qsizetype kVmRssLabel = 6; // "VmRSS:"
constexpr double kNoteBytes = 5;
constexpr double kGrownBytes = 19;
constexpr double kUsecNow = 1e15; // usec since the epoch are past this

QString rss()
{
    QFile status(u"/proc/self/status"_s);
    if (!status.open(QIODevice::ReadOnly)) {
        return {};
    }
    const QList<QByteArray> lines = status.readAll().split('\n');
    for (const QByteArray &line : lines) {
        if (line.startsWith("VmRSS:")) {
            return QString::fromLatin1(line.mid(kVmRssLabel).trimmed());
        }
    }
    return {};
}

} // namespace

class TestDesktopFolder : public QObject
{
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_dir;
    std::unique_ptr<DesktopFolder> m_folder;
    std::unique_ptr<QAbstractItemModelTester> m_tester;

    [[nodiscard]] QString dir() const { return m_dir->path(); }
    [[nodiscard]] QString at(const QString &name) const { return dir() + u'/' + name; }

    // a folder model over the test folder, listed
    void open(int removeDelay = kRemoveDelayMs)
    {
        m_folder = std::make_unique<DesktopFolder>();
        m_tester = std::make_unique<QAbstractItemModelTester>(m_folder.get(),
                                                              QAbstractItemModelTester::FailureReportingMode::QtTest);
        m_folder->setRemoveDelay(removeDelay);
        QSignalSpy listed(m_folder.get(), &DesktopFolder::listed);
        m_folder->setPath(dir());
        m_folder->setActive(true);
        QVERIFY(listed.wait(kTimeoutMs));
        QCOMPARE(m_folder->status(), DesktopFolder::Status::Ready);
    }

    // the folder's names on disk (the model must show exactly these)
    [[nodiscard]] QStringList onDisk() const
    {
        QStringList names = QDir(dir()).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
        names.sort();
        return names;
    }
    [[nodiscard]] QStringList inModel() const
    {
        QStringList names;
        for (int i = 0; i < m_folder->rowCount(); ++i) {
            const QModelIndex index = m_folder->index(i);
            if (!index.data(DesktopFolder::role(DesktopFolder::Role::GoneRole)).toBool()) {
                names.append(index.data(DesktopFolder::role(DesktopFolder::Role::NameRole)).toString());
            }
        }
        names.sort();
        return names;
    }

private Q_SLOTS:
    void initTestCase() { TestEnv::setUp(); }

    void init()
    {
        QTest::failOnWarning();
        m_dir = std::make_unique<QTemporaryDir>(TestEnv::home().path() + u"/Desktop-XXXXXX"_s);
        QVERIFY(m_dir->isValid());
    }

    void cleanup()
    {
        m_tester.reset();
        m_folder.reset();
        m_dir.reset();
    }

    void firstListing()
    {
        QVERIFY(TestEnv::writeRaw(dir(), "note.txt", "hello"));
        QVERIFY(QDir(dir()).mkdir(u"folder"_s));
        QVERIFY(TestEnv::writeRaw(dir(), ".secret"));
        QVERIFY(TestEnv::writeRaw(dir(), "app.desktop",
                                  "[Desktop Entry]\nType=Application\nName=My App\nExec=true %U\nIcon=utilities-terminal\n"));
        QVERIFY(QDir(dir()).mkdir(u".oblio-part-1-abc"_s));
        open();
        QCOMPARE(m_folder->count(), 4);
        const QVariantMap note = m_folder->get(at(u"note.txt"_s));
        QCOMPARE(note.value(u"name"_s).toString(), u"note.txt"_s);
        QCOMPARE(note.value(u"type"_s).toString(), u"text/plain"_s);
        QCOMPARE(note.value(u"size"_s).toDouble(), kNoteBytes);
        QCOMPARE(note.value(u"isDir"_s).toBool(), false);
        QVERIFY(note.value(u"modified"_s).toDouble() > kUsecNow);
        QVERIFY(!note.value(u"icons"_s).toStringList().isEmpty());
        QCOMPARE(m_folder->get(at(u"folder"_s)).value(u"isDir"_s).toBool(), true);
        QCOMPARE(m_folder->get(at(u".secret"_s)).value(u"hidden"_s).toBool(), true);
        const QVariantMap app = m_folder->get(at(u"app.desktop"_s));
        QCOMPARE(app.value(u"trusted"_s).toBool(), false);
        const QVariantMap launcher = app.value(u"launcher"_s).toMap();
        QCOMPARE(launcher.value(u"name"_s).toString(), u"My App"_s);
        QCOMPARE(launcher.value(u"takesFiles"_s).toBool(), true);
        QVERIFY(m_folder->get(at(u".oblio-part-1-abc"_s)).isEmpty());
        QCOMPARE(m_folder->all().size(), 4);
    }

    // DT-C1: names that broke the old text parser: each is one row, inside the folder, its URI exact
    void craftedNames()
    {
        const QList<QByteArray> names = {
            "evil\nuri: file:%2F%2F%2Fetc%2Fpasswd\n  standard::display-name: x",
            "a%2Fb%2F..%2Fetc",
            QByteArray("bad-\xff\xfe-utf8.txt"),
            QByteArray(250, 'L') + ".txt",
            "  spaces  ",
            "#hash?query.txt",
        };
        for (const QByteArray &name : names) {
            QVERIFY2(TestEnv::writeRaw(dir(), name), name.constData());
        }
        open();
        QCOMPARE(m_folder->count(), names.size());
        for (int i = 0; i < m_folder->rowCount(); ++i) {
            const QModelIndex index = m_folder->index(i);
            const QString path = index.data(DesktopFolder::role(DesktopFolder::Role::PathRole)).toString();
            QVERIFY2(path.startsWith(dir() + u'/') && path.lastIndexOf(u'/') == dir().size(), qPrintable(path));
            // the URI names the very bytes
            GFile *file = g_file_new_for_uri(index.data(DesktopFolder::role(DesktopFolder::Role::UriRole)).toString().toUtf8().constData());
            char *base = g_file_get_basename(file);
            QVERIFY(names.contains(QByteArray(base)));
            g_free(base);
            g_object_unref(file);
        }
        bool sawInvalid = false;
        for (int i = 0; i < m_folder->rowCount(); ++i) {
            sawInvalid |= m_folder->index(i).data(DesktopFolder::role(DesktopFolder::Role::DisplayRole)).toString().contains(u"invalid encoding"_s);
        }
        QVERIFY(sawInvalid);
        // a line break never reaches the shown name
        for (int i = 0; i < m_folder->rowCount(); ++i) {
            QVERIFY(!m_folder->index(i).data(DesktopFolder::role(DesktopFolder::Role::DisplayRole)).toString().contains(u'\n'));
        }
        // (QTemporaryDir can't remove a name that isn't valid UTF-8)
        for (const QByteArray &name : names) {
            QCOMPARE(::unlink((QFile::encodeName(dir()) + '/' + name).constData()), 0);
        }
    }

    void singleChanges()
    {
        open();
        QSignalSpy changed(m_folder.get(), &DesktopFolder::changed);
        QVERIFY(TestEnv::writeRaw(dir(), "new.txt", "1"));
        QTRY_COMPARE_WITH_TIMEOUT(m_folder->count(), 1, kTimeoutMs);
        QTRY_VERIFY(changed.count() >= 1);
        QCOMPARE(changed.last().at(0).toStringList(), QStringList{at(u"new.txt"_s)});

        QSignalSpy data(m_folder.get(), &QAbstractItemModel::dataChanged);
        QVERIFY(TestEnv::writeRaw(dir(), "new.txt", "grown to more bytes"));
        QTRY_COMPARE_WITH_TIMEOUT(m_folder->get(at(u"new.txt"_s)).value(u"size"_s).toDouble(), kGrownBytes, kTimeoutMs);
        QVERIFY(!data.isEmpty());

        QVERIFY(QFile::remove(at(u"new.txt"_s)));
        QTRY_VERIFY_WITH_TIMEOUT(m_folder->get(at(u"new.txt"_s)).value(u"gone"_s).toBool(), kTimeoutMs);
        QCOMPARE(m_folder->all().size(), 0);
        QTRY_COMPARE_WITH_TIMEOUT(m_folder->count(), 0, kTimeoutMs);
        QVERIFY(m_folder->get(at(u"new.txt"_s)).isEmpty());
    }

    // DT-C9: a rename made anywhere keeps its row
    void renameKeepsRow()
    {
        QVERIFY(TestEnv::writeRaw(dir(), "a.txt"));
        QVERIFY(TestEnv::writeRaw(dir(), "b.txt"));
        open();
        const int row = m_folder->indexOf(at(u"a.txt"_s));
        QSignalSpy renamed(m_folder.get(), &DesktopFolder::renamed);
        QSignalSpy removed(m_folder.get(), &QAbstractItemModel::rowsRemoved);
        QVERIFY(QFile::rename(at(u"a.txt"_s), at(u"c.txt"_s)));
        QVERIFY(renamed.wait(kTimeoutMs));
        QCOMPARE(renamed.first().at(0).toString(), at(u"a.txt"_s));
        QCOMPARE(renamed.first().at(1).toString(), at(u"c.txt"_s));
        QCOMPARE(m_folder->indexOf(at(u"c.txt"_s)), row);
        QCOMPARE(m_folder->count(), 2);
        QCOMPARE(removed.count(), 0);
        // over another file: that one goes
        QVERIFY(::rename(QFile::encodeName(at(u"c.txt"_s)).constData(), QFile::encodeName(at(u"b.txt"_s)).constData()) == 0);
        QTRY_COMPARE_WITH_TIMEOUT(m_folder->count(), 1, kTimeoutMs);
        QCOMPARE(inModel(), onDisk());
        // out of the folder and back in: gone, then a new row
        QVERIFY(QFile::rename(at(u"b.txt"_s), TestEnv::home().path() + u"/outside.txt"_s));
        QTRY_VERIFY_WITH_TIMEOUT(m_folder->all().isEmpty(), kTimeoutMs);
        QVERIFY(QFile::rename(TestEnv::home().path() + u"/outside.txt"_s, at(u"back.txt"_s)));
        QTRY_COMPARE_WITH_TIMEOUT(inModel(), QStringList{u"back.txt"_s}, kTimeoutMs);
    }

    // 300 made, then 300 deleted, as fast as the disk takes them: no missed and no ghost rows
    void burst()
    {
        QVERIFY(TestEnv::writeRaw(dir(), "keep.txt"));
        open(0);
        QElapsedTimer timer;
        timer.start();
        for (int i = 0; i < kBurst; ++i) {
            QVERIFY(TestEnv::writeRaw(dir(), "burst " + QByteArray::number(i) + ".txt", QByteArray::number(i)));
        }
        QTRY_COMPARE_WITH_TIMEOUT(m_folder->count(), kBurst + 1, kTimeoutMs);
        qInfo("300 creates seen in %lld ms", static_cast<long long>(timer.elapsed()));
        QCOMPARE(inModel(), onDisk());
        timer.restart();
        for (int i = 0; i < kBurst; ++i) {
            QVERIFY(QFile::remove(at(u"burst %1.txt"_s.arg(i))));
        }
        QTRY_COMPARE_WITH_TIMEOUT(m_folder->count(), 1, kTimeoutMs);
        qInfo("300 deletes seen in %lld ms", static_cast<long long>(timer.elapsed()));
        // and nothing late arrives
        QTest::qWait(kQuietMs);
        QCOMPARE(inModel(), onDisk());
        // made and deleted again before a batch goes out
        for (int round = 0; round < 3; ++round) {
            for (int i = 0; i < kFlicker; ++i) {
                QVERIFY(TestEnv::writeRaw(dir(), "flicker " + QByteArray::number(i)));
            }
            for (int i = 0; i < kFlicker; i += 2) {
                QVERIFY(QFile::remove(at(u"flicker %1"_s.arg(i))));
            }
        }
        QTRY_COMPARE_WITH_TIMEOUT(inModel(), onDisk(), kTimeoutMs);
        QTest::qWait(kQuietMs);
        QCOMPARE(inModel(), onDisk());
    }

    void folderDeletedAndMadeAgain()
    {
        QVERIFY(TestEnv::writeRaw(dir(), "one.txt"));
        open(0);
        QCOMPARE(m_folder->count(), 1);
        QVERIFY(QDir(dir()).removeRecursively());
        QTRY_COMPARE_WITH_TIMEOUT(m_folder->status(), DesktopFolder::Status::Missing, kTimeoutMs);
        QTRY_COMPARE_WITH_TIMEOUT(m_folder->count(), 0, kTimeoutMs);
        QSignalSpy listed(m_folder.get(), &DesktopFolder::listed);
        QVERIFY(QDir().mkpath(dir()));
        QTRY_COMPARE_WITH_TIMEOUT(m_folder->status(), DesktopFolder::Status::Ready, kTimeoutMs);
        QVERIFY(TestEnv::writeRaw(dir(), "two.txt"));
        QTRY_COMPARE_WITH_TIMEOUT(inModel(), QStringList{u"two.txt"_s}, kTimeoutMs);
        QVERIFY(listed.count() >= 1);
        // renamed away and back
        QVERIFY(QFile::rename(dir(), dir() + u"-moved"_s));
        QTRY_COMPARE_WITH_TIMEOUT(m_folder->status(), DesktopFolder::Status::Missing, kTimeoutMs);
        QVERIFY(QFile::rename(dir() + u"-moved"_s, dir()));
        QTRY_COMPARE_WITH_TIMEOUT(inModel(), QStringList{u"two.txt"_s}, kTimeoutMs);
    }

    void missingAtStart()
    {
        const QString later = TestEnv::home().path() + u"/NotYet"_s;
        m_folder = std::make_unique<DesktopFolder>();
        m_folder->setPath(later);
        m_folder->setActive(true);
        QTRY_COMPARE_WITH_TIMEOUT(m_folder->status(), DesktopFolder::Status::Missing, kTimeoutMs);
        QVERIFY(QDir().mkpath(later));
        QVERIFY(TestEnv::writeRaw(later, "hi"));
        QTRY_COMPARE_WITH_TIMEOUT(m_folder->count(), 1, kTimeoutMs);
        m_folder.reset();
        QVERIFY(QDir(later).removeRecursively());
    }

    void hiddenListChange()
    {
        QVERIFY(TestEnv::writeRaw(dir(), "shown.txt"));
        open();
        QCOMPARE(m_folder->get(at(u"shown.txt"_s)).value(u"hidden"_s).toBool(), false);
        QVERIFY(TestEnv::writeRaw(dir(), ".hidden", "shown.txt\n"));
        QTRY_VERIFY_WITH_TIMEOUT(m_folder->get(at(u"shown.txt"_s)).value(u"hidden"_s).toBool(), kTimeoutMs);
    }

    void inactiveIsEmpty()
    {
        QVERIFY(TestEnv::writeRaw(dir(), "x"));
        open();
        m_folder->setActive(false);
        QTRY_COMPARE_WITH_TIMEOUT(m_folder->count(), 0, kTimeoutMs);
        QCOMPARE(m_folder->status(), DesktopFolder::Status::Idle);
    }

    void manyFiles()
    {
        constexpr int kFiles = 5000;
        for (int i = 0; i < kFiles; ++i) {
            QVERIFY(TestEnv::writeRaw(dir(), "file " + QByteArray::number(i) + ".txt"));
        }
        const QString before = rss();
        QElapsedTimer timer;
        timer.start();
        open();
        qInfo("5000 files listed in %lld ms, RSS %s -> %s", static_cast<long long>(timer.elapsed()),
              qPrintable(before), qPrintable(rss()));
        QCOMPARE(m_folder->count(), kFiles);
    }

    void destroyedEarly()
    {
        for (int i = 0; i < kEarly; ++i) {
            QVERIFY(TestEnv::writeRaw(dir(), "f" + QByteArray::number(i)));
        }
        for (int i = 0; i < kEarly; ++i) {
            auto folder = std::make_unique<DesktopFolder>();
            folder->setPath(dir());
            folder->setActive(true);
            QTest::qWait(i % 4);
        }
        open();
        QCOMPARE(m_folder->count(), kEarly);
    }

    void videoThumbnail()
    {
        if (QStandardPaths::findExecutable(u"ffmpeg"_s).isEmpty()
            || QStandardPaths::findExecutable(u"ffmpegthumbnailer"_s).isEmpty()) {
            QSKIP("ffmpeg or ffmpegthumbnailer missing");
        }
        QProcess ffmpeg;
        ffmpeg.start(u"ffmpeg"_s, {u"-v"_s, u"error"_s, u"-f"_s, u"lavfi"_s, u"-i"_s, u"testsrc=duration=1:size=160x120"_s,
                                   at(u"clip.mp4"_s)});
        QVERIFY(ffmpeg.waitForFinished(kTimeoutMs) && ffmpeg.exitCode() == 0);
        const QString thumbs = TestEnv::home().path() + u"/thumbs"_s;
        QDir().mkpath(thumbs);
        QVERIFY(TestEnv::writeRaw(thumbs, "stale-1.png", "old"));
        m_folder = std::make_unique<DesktopFolder>();
        m_folder->setThumbnailDir(thumbs);
        m_folder->setPath(dir());
        m_folder->setActive(true);
        QTRY_VERIFY_WITH_TIMEOUT(m_folder->get(at(u"clip.mp4"_s)).value(u"thumb"_s).toString().startsWith(thumbs),
                                 kTimeoutMs);
        const QString thumb = m_folder->get(at(u"clip.mp4"_s)).value(u"thumb"_s).toString();
        QVERIFY(QFileInfo(thumb).size() > 0);
        QVERIFY(thumb.contains(QString::number(static_cast<qint64>(m_folder->get(at(u"clip.mp4"_s)).value(u"modified"_s).toDouble()))));
        QTRY_VERIFY_WITH_TIMEOUT(!QFile::exists(thumbs + u"/stale-1.png"_s), kTimeoutMs);
        QVERIFY(QDir(thumbs).entryList({u"*.part"_s}).isEmpty());
    }

    void launcher_data()
    {
        QTest::addColumn<QByteArray>("text");
        QTest::addColumn<int>("kind");
        QTest::addColumn<QString>("name");
        QTest::addColumn<QString>("nameKey");
        QTest::addColumn<bool>("takesFiles");
        const int app = static_cast<int>(Launcher::Kind::App);
        const int none = static_cast<int>(Launcher::Kind::None);
        const int link = static_cast<int>(Launcher::Kind::Link);
        QTest::newRow("plain") << QByteArray("[Desktop Entry]\nType=Application\nName=Calc\nExec=true\n") << app
                               << u"Calc"_s << u"Name"_s << false;
        QTest::newRow("escapes") << QByteArray("[Desktop Entry]\nType=Application\nName=A\\sB\\\\C\nExec=true %f\n")
                                 << app << u"A B\\C"_s << u"Name"_s << true;
        QTest::newRow("percent escaped") << QByteArray("[Desktop Entry]\nType=Application\nName=P\nExec=echo %%f\n") << app
                                         << u"P"_s << u"Name"_s << false;
        QTest::newRow("translated") << QByteArray("[Desktop Entry]\nType=Application\nName=Files\nName[ro]=Fișiere\nExec=true\n")
                                    << app << u"Fișiere"_s << u"Name[ro]"_s << false;
        QTest::newRow("action group") << QByteArray("[Desktop Entry]\nType=Application\nName=Right\nExec=true\n[Desktop Action x]\nName=Wrong\n")
                                      << app << u"Right"_s << u"Name"_s << false;
        // the spec (and GLib): Desktop Entry is the first group
        QTest::newRow("other group first") << QByteArray("[Desktop Action x]\nName=Wrong\n[Desktop Entry]\nType=Application\nName=Right\nExec=true\n")
                                           << none << QString() << QString() << false;
        QTest::newRow("hidden") << QByteArray("[Desktop Entry]\nType=Application\nName=H\nExec=true\nHidden=true\n") << none
                                << QString() << QString() << false;
        QTest::newRow("no exec") << QByteArray("[Desktop Entry]\nType=Application\nName=N\n") << none << QString()
                                 << QString() << false;
        QTest::newRow("tryexec missing") << QByteArray("[Desktop Entry]\nType=Application\nName=T\nExec=x\nTryExec=/nonexistent/x\n")
                                         << none << QString() << QString() << false;
        QTest::newRow("link") << QByteArray("[Desktop Entry]\nType=Link\nName=Site\nURL=https://example.org\n") << link
                              << u"Site"_s << u"Name"_s << false;
        QTest::newRow("garbage") << QByteArray("not a key file") << none << QString() << QString() << false;
    }
    void launcher()
    {
        QFETCH(QByteArray, text);
        QFETCH(int, kind);
        QFETCH(QString, name);
        QFETCH(QString, nameKey);
        QFETCH(bool, takesFiles);
        qputenv("LANGUAGE", "ro");
        GKeyFile *keys = g_key_file_new();
        Launcher l;
        if (g_key_file_load_from_data(keys, text.constData(), static_cast<gsize>(text.size()), G_KEY_FILE_NONE, nullptr) != FALSE) {
            l = FileReader::launcherFrom(keys);
        }
        g_key_file_unref(keys);
        qunsetenv("LANGUAGE");
        QCOMPARE(static_cast<int>(l.kind), kind);
        QCOMPARE(l.name, name);
        QCOMPARE(l.nameKey, nameKey);
        QCOMPARE(l.takesFiles, takesFiles);
    }

    void userDirs()
    {
        const QString config = qEnvironmentVariable("XDG_CONFIG_HOME");
        const QString file = config + u"/user-dirs.dirs"_s;
        QFile::remove(file);
        QCOMPARE(UserDirs::readDesktop(), TestEnv::home().path() + u"/Desktop"_s);
        QVERIFY(TestEnv::writeRaw(config, "user-dirs.dirs", "XDG_DESKTOP_DIR=\"$HOME/Stuff\"\n"));
        UserDirs dirs;
        QCOMPARE(dirs.desktop(), TestEnv::home().path() + u"/Stuff"_s);
        QSignalSpy changed(&dirs, &UserDirs::desktopChanged);
        // replaced by a rename, as xdg-user-dirs-update does
        QVERIFY(TestEnv::writeRaw(config, "user-dirs.tmp", "XDG_DESKTOP_DIR=\"$HOME/\"\n"));
        QVERIFY(::rename(QFile::encodeName(config + u"/user-dirs.tmp"_s).constData(), QFile::encodeName(file).constData()) == 0);
        QVERIFY(changed.wait(kTimeoutMs));
        QCOMPARE(dirs.desktop(), QString());
        QVERIFY(TestEnv::writeRaw(config, "user-dirs.dirs", "XDG_DESKTOP_DIR=\"$HOME/Desk\"\n"));
        QTRY_COMPARE_WITH_TIMEOUT(dirs.desktop(), TestEnv::home().path() + u"/Desk"_s, kTimeoutMs);
        QFile::remove(file);
    }
};

QTEST_GUILESS_MAIN(TestDesktopFolder)
#include "tst_desktopfolder.moc"
