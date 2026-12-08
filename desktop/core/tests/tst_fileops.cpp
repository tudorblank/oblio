// SPDX-License-Identifier: GPL-3.0-or-later
// FileOps: the one free-name rule, copy/move (trees, symlinks, modes, clashes, into itself), trash/erase only inside
// their folder, rename, new folder/file, trust, a launcher's name written whole, cancel, destroyed mid-copy, and a
// process killed mid-copy (run as a child of this test) leaving nothing under a real name; sweep cleans up after it.
#include "FileOps.h"
#include "TestEnv.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QProcess>
#include <QSignalSpy>
#include <QTest>
#include <QUrl>

#include <csignal>
#include <memory>
#include <span>
#include <sys/stat.h>
#include <unistd.h>

using namespace Qt::StringLiterals;
using Oblio::Core::FileOps;

namespace {

constexpr int kTimeoutMs = 20000;
constexpr int kTreeFiles = 2000;
constexpr int kTreeFileBytes = 8192;
constexpr int kPollUs = 200;
constexpr mode_t kLauncherMode = 0750;
constexpr mode_t kReadOnly = 0640;
constexpr mode_t kExecAdded = 0750;
const QString kChildFlag = u"--copy-child"_s;

QStringList parts(const QString &dir)
{
    return QDir(dir).entryList({u".oblio-part-*"_s}, QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
}

// a folder of many small files (a copy long enough to be stopped in the middle)
QString makeTree(const QString &where)
{
    const QString tree = where + u"/tree"_s;
    QDir().mkpath(tree + u"/sub"_s);
    const QByteArray bytes(kTreeFileBytes, 'x');
    for (int i = 0; i < kTreeFiles; ++i) {
        TestEnv::writeRaw(i % 2 == 0 ? tree : tree + u"/sub"_s, "f" + QByteArray::number(i), bytes);
    }
    return tree;
}

} // namespace

class TestFileOps : public QObject
{
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_dir;
    [[nodiscard]] QString at(const QString &name) const { return m_dir->path() + u'/' + name; }

    // runs a job and waits for its end: [ok, failed, message]
    static QVariantList wait(FileOps &ops, int job)
    {
        QSignalSpy finished(&ops, &FileOps::finished);
        while (true) {
            if (!finished.wait(kTimeoutMs)) {
                return {};
            }
            for (const auto &args : std::as_const(finished)) {
                if (args.at(0).toInt() == job) {
                    return {args.at(2), args.at(3), args.at(4)};
                }
            }
        }
    }

private Q_SLOTS:
    void init()
    {
        QTest::failOnWarning(QRegularExpression(u"^(?!file job)"_s));
        m_dir = std::make_unique<QTemporaryDir>(TestEnv::home().path() + u"/ops-XXXXXX"_s);
    }
    void cleanup() { m_dir.reset(); }

    void freeName_data()
    {
        QTest::addColumn<QStringList>("taken");
        QTest::addColumn<QString>("name");
        QTest::addColumn<bool>("isDir");
        QTest::addColumn<QString>("free");
        QTest::newRow("free") << QStringList() << u"a.txt"_s << false << u"a.txt"_s;
        QTest::newRow("taken") << QStringList{u"a.txt"_s} << u"a.txt"_s << false << u"a (2).txt"_s;
        QTest::newRow("taken twice") << QStringList{u"a.txt"_s, u"a (2).txt"_s} << u"a.txt"_s << false << u"a (3).txt"_s;
        QTest::newRow("folder keeps its dot") << QStringList{u"x.d"_s} << u"x.d"_s << true << u"x.d (2)"_s;
        QTest::newRow("dot file") << QStringList{u".rc"_s} << u".rc"_s << false << u".rc (2)"_s;
        QTest::newRow("no extension") << QStringList{u"New Folder"_s} << u"New Folder"_s << true << u"New Folder (2)"_s;
    }
    void freeName()
    {
        QFETCH(QStringList, taken);
        QFETCH(QString, name);
        QFETCH(bool, isDir);
        QFETCH(QString, free);
        for (const QString &t : std::as_const(taken)) {
            QVERIFY(TestEnv::writeRaw(m_dir->path(), t.toUtf8()));
        }
        QCOMPARE(FileOps::freeName(m_dir->path(), name, isDir), free);
    }

    void copyFileClash()
    {
        QDir().mkpath(at(u"to"_s));
        QVERIFY(TestEnv::writeRaw(at(u"to"_s), "a.txt", "old"));
        QVERIFY(TestEnv::writeRaw(m_dir->path(), "a.txt", "new contents"));
        FileOps ops;
        QSignalSpy placed(&ops, &FileOps::placed);
        QSignalSpy progress(&ops, &FileOps::progress);
        const int job = ops.copy({at(u"a.txt"_s)}, at(u"to"_s));
        QVERIFY(job > 0);
        QCOMPARE(ops.pending(), 1);
        const QVariantList result = wait(ops, job);
        QCOMPARE(result.value(0).toBool(), true);
        QCOMPARE(placed.count(), 1);
        QCOMPARE(placed.first().at(2).toString(), at(u"to/a (2).txt"_s));
        QFile copied(at(u"to/a (2).txt"_s));
        QVERIFY(copied.open(QIODevice::ReadOnly));
        QCOMPARE(copied.readAll(), QByteArray("new contents"));
        QVERIFY(!progress.isEmpty());
        QCOMPARE(progress.last().at(1).toDouble(), progress.last().at(2).toDouble());
        QVERIFY(parts(at(u"to"_s)).isEmpty());
        QCOMPARE(ops.pending(), 0);
    }

    void copyTreeKeepsLinksAndModes()
    {
        QDir().mkpath(at(u"src/inner"_s));
        QVERIFY(TestEnv::writeRaw(at(u"src/inner"_s), "run.sh", "#!/bin/sh\n"));
        QVERIFY(::chmod(QFile::encodeName(at(u"src/inner/run.sh"_s)).constData(), kLauncherMode) == 0);
        QVERIFY(::symlink("inner/run.sh", QFile::encodeName(at(u"src/link"_s)).constData()) == 0);
        QDir().mkpath(at(u"to"_s));
        FileOps ops;
        QCOMPARE(wait(ops, ops.copy({at(u"src"_s)}, at(u"to"_s))).value(0).toBool(), true);
        struct stat st {};
        QVERIFY(::stat(QFile::encodeName(at(u"to/src/inner/run.sh"_s)).constData(), &st) == 0);
        QCOMPARE(st.st_mode & 0777U, kLauncherMode);
        QCOMPARE(QFileInfo(at(u"to/src/link"_s)).symLinkTarget(), at(u"to/src/inner/run.sh"_s));
        QVERIFY(QFileInfo::exists(at(u"src/inner/run.sh"_s)));
    }

    void moveAndIntoItself()
    {
        QDir().mkpath(at(u"to"_s));
        QDir().mkpath(at(u"box/in"_s));
        QVERIFY(TestEnv::writeRaw(m_dir->path(), "m.txt"));
        struct stat before {};
        QVERIFY(::stat(QFile::encodeName(at(u"m.txt"_s)).constData(), &before) == 0);
        FileOps ops;
        QCOMPARE(wait(ops, ops.move({at(u"m.txt"_s)}, at(u"to"_s))).value(0).toBool(), true);
        struct stat after {};
        QVERIFY(::stat(QFile::encodeName(at(u"to/m.txt"_s)).constData(), &after) == 0);
        QCOMPARE(after.st_ino, before.st_ino); // a rename, not a copy
        QVERIFY(!QFile::exists(at(u"m.txt"_s)));
        // into itself or below itself: refused
        const QVariantList into = wait(ops, ops.move({at(u"box"_s)}, at(u"box/in"_s)));
        QCOMPARE(into.value(0).toBool(), false);
        QCOMPARE(into.value(1).toStringList(), QStringList{at(u"box"_s)});
        QVERIFY(QFileInfo(at(u"box/in"_s)).isDir());
        // already where it's going: nothing happens
        QCOMPARE(wait(ops, ops.move({at(u"to/m.txt"_s)}, at(u"to"_s))).value(0).toBool(), true);
        QVERIFY(QFile::exists(at(u"to/m.txt"_s)));
        // by URI, a name that isn't valid UTF-8
        QVERIFY(TestEnv::writeRaw(m_dir->path(), "bad-\xff"));
        const QString uri = QUrl::fromLocalFile(m_dir->path()).toString() + u"/bad-%FF"_s;
        QCOMPARE(wait(ops, ops.move({uri}, at(u"to"_s))).value(0).toBool(), true);
        QVERIFY(::access((QFile::encodeName(at(u"to"_s)) + "/bad-\xff").constData(), F_OK) == 0);
        QVERIFY(::unlink((QFile::encodeName(at(u"to"_s)) + "/bad-\xff").constData()) == 0);
    }

    void trashAndEraseOnlyInside()
    {
        QDir().mkpath(at(u"desk/folder/deep"_s));
        QDir().mkpath(at(u"elsewhere"_s));
        QVERIFY(TestEnv::writeRaw(at(u"desk"_s), "t.txt"));
        QVERIFY(TestEnv::writeRaw(at(u"desk/folder/deep"_s), "x"));
        QVERIFY(TestEnv::writeRaw(at(u"elsewhere"_s), "keep.txt"));
        FileOps ops;
        const QVariantList trashed = wait(ops, ops.trash({at(u"desk/t.txt"_s), at(u"elsewhere/keep.txt"_s)}, at(u"desk"_s)));
        QCOMPARE(trashed.value(0).toBool(), false);
        QCOMPARE(trashed.value(1).toStringList(), QStringList{at(u"elsewhere/keep.txt"_s)});
        QVERIFY(!QFile::exists(at(u"desk/t.txt"_s)));
        QVERIFY(QFile::exists(TestEnv::home().path() + u"/.local/share/Trash/files/t.txt"_s));
        QVERIFY(QFile::exists(at(u"elsewhere/keep.txt"_s)));
        QCOMPARE(ops.erase({at(u"desk/folder"_s)}, QString()), 0);
        QCOMPARE(wait(ops, ops.erase({at(u"desk/folder"_s)}, at(u"desk"_s))).value(0).toBool(), true);
        QVERIFY(!QFile::exists(at(u"desk/folder"_s)));
        QCOMPARE(wait(ops, ops.erase({at(u"elsewhere/keep.txt"_s)}, at(u"desk"_s))).value(0).toBool(), false);
        QVERIFY(QFile::exists(at(u"elsewhere/keep.txt"_s)));
    }

    void renameAndMake()
    {
        QVERIFY(TestEnv::writeRaw(m_dir->path(), "a.txt"));
        QVERIFY(TestEnv::writeRaw(m_dir->path(), "b.txt"));
        FileOps ops;
        QCOMPARE(wait(ops, ops.rename(at(u"a.txt"_s), u"c.txt"_s)).value(0).toBool(), true);
        QVERIFY(QFile::exists(at(u"c.txt"_s)));
        const QVariantList taken = wait(ops, ops.rename(at(u"c.txt"_s), u"b.txt"_s));
        QCOMPARE(taken.value(0).toBool(), false);
        QVERIFY(!taken.value(2).toString().isEmpty());
        QCOMPARE(wait(ops, ops.rename(at(u"c.txt"_s), u"x/y"_s)).value(0).toBool(), false);
        QCOMPARE(wait(ops, ops.rename(at(u"c.txt"_s), u".."_s)).value(0).toBool(), false);
        QSignalSpy placed(&ops, &FileOps::placed);
        QCOMPARE(wait(ops, ops.makeFolder(m_dir->path(), u"New Folder"_s)).value(0).toBool(), true);
        QCOMPARE(wait(ops, ops.makeFolder(m_dir->path(), u"New Folder"_s)).value(0).toBool(), true);
        QVERIFY(QFileInfo(at(u"New Folder (2)"_s)).isDir());
        QCOMPARE(placed.last().at(2).toString(), at(u"New Folder (2)"_s));
        QCOMPARE(wait(ops, ops.makeFile(m_dir->path(), u"b.txt"_s)).value(0).toBool(), true);
        QVERIFY(QFile::exists(at(u"b (2).txt"_s)));
    }

    void trustAndLauncherName()
    {
        const QByteArray text = "[Desktop Entry]\n# a comment\nType=Application\nName=Old\nName[ro]=Vechi\nExec=true\n";
        QVERIFY(TestEnv::writeRaw(m_dir->path(), "l.desktop", text));
        const QByteArray path = QFile::encodeName(at(u"l.desktop"_s));
        QVERIFY(::chmod(path.constData(), kReadOnly) == 0);
        FileOps ops;
        // the mode changes; the mark needs GVfs, which these tests run without
        const QVariantList trust = wait(ops, ops.setTrusted(at(u"l.desktop"_s), true));
        QCOMPARE(trust.value(0).toBool(), false);
        struct stat st {};
        QVERIFY(::stat(path.constData(), &st) == 0);
        QCOMPARE(st.st_mode & 0777U, kExecAdded);
        const ino_t inode = st.st_ino;
        QCOMPARE(wait(ops, ops.setLauncherName(at(u"l.desktop"_s), u"Name[ro]"_s, u"Nou\nnume"_s)).value(0).toBool(), true);
        QVERIFY(::stat(path.constData(), &st) == 0);
        QCOMPARE(st.st_mode & 0777U, kExecAdded);
        QVERIFY(st.st_ino != inode); // replaced whole
        QFile f(at(u"l.desktop"_s));
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray now = f.readAll();
        QVERIFY(now.contains("# a comment"));
        QVERIFY(now.contains("Name[ro]=Nou\\nnume"));
        QVERIFY(now.contains("Name=Old"));
        QCOMPARE(wait(ops, ops.setLauncherName(at(u"l.desktop"_s), u"Exec"_s, u"evil"_s)).value(0).toBool(), false);
    }

    void cancelMidCopy()
    {
        const QString tree = makeTree(m_dir->path());
        QDir().mkpath(at(u"to"_s));
        FileOps ops;
        QSignalSpy placed(&ops, &FileOps::placed);
        const int job = ops.copy({tree}, at(u"to"_s));
        QTRY_VERIFY_WITH_TIMEOUT(!parts(at(u"to"_s)).isEmpty(), kTimeoutMs);
        ops.cancel(job);
        const QVariantList result = wait(ops, job);
        QCOMPARE(result.value(0).toBool(), false);
        QVERIFY(!QFile::exists(at(u"to/tree"_s)));
        QVERIFY(parts(at(u"to"_s)).isEmpty());
        QCOMPARE(placed.count(), 0);
    }

    void destroyedMidCopy()
    {
        const QString tree = makeTree(m_dir->path());
        QDir().mkpath(at(u"to"_s));
        {
            FileOps ops;
            ops.copy({tree}, at(u"to"_s));
            ops.copy({tree}, at(u"to"_s)); // queued: never starts
            QTRY_VERIFY_WITH_TIMEOUT(!parts(at(u"to"_s)).isEmpty(), kTimeoutMs);
        }
        QVERIFY(parts(at(u"to"_s)).isEmpty());
        QVERIFY(QDir(at(u"to"_s)).isEmpty(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot));
    }

    // SIGKILL in the middle of a copy: no half copy under its name, only a hidden part folder, which sweep removes
    void killedMidCopy()
    {
        const QString tree = makeTree(m_dir->path());
        QDir().mkpath(at(u"to"_s));
        QProcess child;
        child.start(QCoreApplication::applicationFilePath(), {kChildFlag, tree, at(u"to"_s)});
        QVERIFY(child.waitForStarted());
        QElapsedTimer timer;
        timer.start();
        while (parts(at(u"to"_s)).isEmpty() && timer.elapsed() < kTimeoutMs) {
            ::usleep(kPollUs);
        }
        ::kill(static_cast<pid_t>(child.processId()), SIGKILL);
        QVERIFY(child.waitForFinished());
        QVERIFY(!QFile::exists(at(u"to/tree"_s)));
        QCOMPARE(parts(at(u"to"_s)).size(), 1);
        // one of a live process (pid 1) stays
        QDir().mkpath(at(u"to/.oblio-part-1-live"_s));
        FileOps ops;
        QCOMPARE(wait(ops, ops.sweep(at(u"to"_s))).value(0).toBool(), true);
        QCOMPARE(parts(at(u"to"_s)), QStringList{u".oblio-part-1-live"_s});
    }
};

namespace {
// the child of killedMidCopy: copies and waits to be killed
int copyChild(int argc, char **argv)
{
    TestEnv::setUp();
    QCoreApplication app(argc, argv);
    const QStringList args = QCoreApplication::arguments();
    FileOps ops;
    QObject::connect(&ops, &FileOps::finished, &app, &QCoreApplication::quit);
    ops.copy({args.at(2)}, args.at(3));
    return QCoreApplication::exec();
}
} // namespace

int main(int argc, char **argv)
{
    const std::span<char *> args(argv, static_cast<size_t>(argc));
    if (args.size() == 4 && QString::fromLocal8Bit(*std::next(args.begin())) == kChildFlag) {
        return copyChild(argc, argv);
    }
    TestEnv::setUp();
    QCoreApplication app(argc, argv);
    TestFileOps test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "tst_fileops.moc"
