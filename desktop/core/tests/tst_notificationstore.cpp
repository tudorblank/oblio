// SPDX-License-Identifier: GPL-3.0-or-later
// NotificationStore: round trips, today's file format, the write delay, broken/newer/unreadable files (never written
// over), a reload's handover, destruction with a write waiting or running, failed writes, and a writer killed mid-write
// (a child process: the file is always the old one or the new one, whole).
#include "NotificationStore.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QProcess>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSet>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

#include <unistd.h>

using namespace Qt::StringLiterals;
using Oblio::Core::NotificationStore;
using Status = Oblio::Core::NotificationStore::Status;

namespace {

constexpr int kWaitMs = 5000;
constexpr int kAfterDelayMs = NotificationStore::kSaveDelayMs * 3;
constexpr int kCap = 100;   // the shell's history cap
constexpr int kBurst = 20;  // notifications at once (the audit's burst)
constexpr int kKills = 12;
constexpr int kKillMinMs = 30;
constexpr int kKillMaxMs = 250;
constexpr int kBigEntries = 400; // the killed writer's history: a few MB, so a write takes a while
constexpr int kBigBody = 8000;
constexpr int kStartedMs = 5; // past the delay: the write is on its way
constexpr int kCutAt = 120; // bytes of a real file: cut inside an entry
constexpr double kReadAt = 1765200000000.0;
const char *const kWriterFlag = "--writer";
constexpr int kApps = 7;          // app names in a history
constexpr int kEveryCritical = 5; // one in this many is critical
constexpr int kLetters = 26;

QJsonObject entry(int i, const QString &body = u"A body line\nwith a second line, ünïcödé"_s)
{
    return QJsonObject{{u"key"_s, u"k"_s + QString::number(i)},
                       {u"time"_s, kReadAt + i},
                       {u"app"_s, u"App"_s + QString::number(i % kApps)},
                       {u"icon"_s, u"mail"_s},
                       {u"summary"_s, u"Message "_s + QString::number(i)},
                       {u"body"_s, body},
                       {u"image"_s, u"/tmp/x.png"_s},
                       {u"critical"_s, i % kEveryCritical == 0},
                       {u"transient"_s, false}};
}

QJsonArray entries(int count, int from = 0)
{
    QJsonArray list;
    for (int i = from; i < from + count; ++i) {
        list.append(entry(i));
    }
    return list;
}

QByteArray readAll(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

bool writeAll(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

QJsonObject fileObject(const QString &path)
{
    return QJsonDocument::fromJson(readAll(path)).object();
}

// the child process of killMidWrite: writes ever new big histories until it is killed
int runWriter(const QString &path)
{
    for (int round = 0;; ++round) {
        QJsonArray list;
        for (int i = 0; i < kBigEntries; ++i) {
            list.append(entry(i, QString(kBigBody, QChar(u'a' + round % kLetters))));
        }
        if (!NotificationStore::write(path, NotificationStore::encode(list, round)).isEmpty()) {
            return 1;
        }
    }
}

} // namespace

class TestNotificationStore : public QObject
{
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_dir;
    QString m_path;

    std::unique_ptr<NotificationStore> make()
    {
        auto store = std::make_unique<NotificationStore>();
        store->setPath(m_path);
        return store;
    }
    // saves, and waits for the write
    static void saved(NotificationStore *store, const QJsonArray &items, double readAt)
    {
        QSignalSpy written(store, &NotificationStore::written);
        store->save(items, readAt);
        QVERIFY(written.wait(kWaitMs));
    }
    [[nodiscard]] QStringList files() const
    {
        return QDir(QFileInfo(m_path).absolutePath()).entryList(QDir::Files | QDir::Hidden | QDir::System);
    }

private Q_SLOTS:
    void init()
    {
        QTest::failOnWarning();
        m_dir = std::make_unique<QTemporaryDir>();
        QVERIFY(m_dir->isValid());
        m_path = m_dir->filePath(u"state/notifications.json"_s);
    }

    void missingFile()
    {
        auto store = make();
        const QVariantMap loaded = store->load();
        QCOMPARE(store->status(), Status::Missing);
        QVERIFY(!store->held());
        QCOMPARE(loaded.value(u"items"_s).toJsonArray().size(), 0);
        QCOMPARE(loaded.value(u"readAt"_s).toDouble(), 0.0);
        saved(store.get(), entries(3), kReadAt);
        const QJsonObject file = fileObject(m_path);
        QCOMPARE(file.value(u"version"_s).toInt(), NotificationStore::kVersion);
        QCOMPARE(file.value(u"items"_s).toArray(), entries(3));
        QCOMPARE(file.value(u"readAt"_s).toDouble(), kReadAt);
    }

    void roundTrip100()
    {
        auto first = make();
        first->load();
        saved(first.get(), entries(kCap), kReadAt);
        first.reset();
        auto second = make();
        const QVariantMap loaded = second->load();
        QCOMPARE(second->status(), Status::Loaded);
        QCOMPARE(loaded.value(u"items"_s).toJsonArray(), entries(kCap));
        QCOMPARE(loaded.value(u"readAt"_s).toDouble(), kReadAt);
    }

    // the file Notifications.qml wrote before the store: no version, loads as it is, gets one at the next write
    void todaysFormat()
    {
        QVERIFY(QDir().mkpath(QFileInfo(m_path).absolutePath()));
        const QByteArray old = QJsonDocument(QJsonObject{{u"items"_s, entries(5)}, {u"readAt"_s, kReadAt}})
                                   .toJson(QJsonDocument::Compact);
        QVERIFY(writeAll(m_path, old));
        auto store = make();
        const QVariantMap loaded = store->load();
        QCOMPARE(store->status(), Status::Loaded);
        QCOMPARE(loaded.value(u"items"_s).toJsonArray(), entries(5));
        QCOMPARE(loaded.value(u"readAt"_s).toDouble(), kReadAt);
        QCOMPARE(readAll(m_path), old); // loading writes nothing
        QJsonArray items = loaded.value(u"items"_s).toJsonArray();
        items.prepend(entry(kCap));
        saved(store.get(), items, kReadAt);
        const QJsonObject file = fileObject(m_path);
        QCOMPARE(file.value(u"version"_s).toInt(), NotificationStore::kVersion);
        QCOMPARE(file.value(u"items"_s).toArray(), items);
    }

    // a burst is one write, of the newest history
    void burstIsOneWrite()
    {
        auto store = make();
        store->load();
        QSignalSpy written(store.get(), &NotificationStore::written);
        for (int i = 1; i <= kBurst; ++i) {
            store->save(entries(i), kReadAt);
        }
        QVERIFY(!QFile::exists(m_path)); // nothing yet: the delay runs
        QTest::qWait(kAfterDelayMs);
        QCOMPARE(written.count(), 1);
        QCOMPARE(fileObject(m_path).value(u"items"_s).toArray(), entries(kBurst));
    }

    // changes spread over a while: at most one write per delay, the last one always written
    void spreadChanges()
    {
        constexpr int kSteps = 12;
        constexpr int kStepMs = 25;
        auto store = make();
        store->load();
        QSignalSpy written(store.get(), &NotificationStore::written);
        for (int i = 1; i <= kSteps; ++i) {
            store->save(entries(i), kReadAt);
            QTest::qWait(kStepMs);
        }
        QTest::qWait(kAfterDelayMs);
        QVERIFY2(written.count() <= kSteps * kStepMs / NotificationStore::kSaveDelayMs + 2,
                 qPrintable(QString::number(written.count())));
        QVERIFY(written.count() >= 2);
        QCOMPARE(fileObject(m_path).value(u"items"_s).toArray(), entries(kSteps));
    }

    void corrupt_data()
    {
        QTest::addColumn<QByteArray>("contents");
        QTest::newRow("not JSON") << QByteArray("not json at all: items key");
        QTest::newRow("cut short") << NotificationStore::encode(entries(3), 0).left(kCutAt);
        QTest::newRow("empty file") << QByteArray();
        QTest::newRow("a list") << QByteArray("[]");
        QTest::newRow("no items list") << QJsonDocument(QJsonObject{{u"items"_s, true}, {u"readAt"_s, 1}}).toJson();
        QTest::newRow("bad version") << QJsonDocument(QJsonObject{{u"version"_s, u"two"_s}, {u"items"_s, QJsonArray()}}).toJson();
        QTest::newRow("too big") << QJsonDocument(QJsonObject{{u"items"_s, QJsonArray()},
                                                        {u"pad"_s, QString(NotificationStore::kMaxBytes, u'x')}})
                                      .toJson();
    }
    // moved aside whole, never written over; the next write is a fresh file
    void corrupt()
    {
        QFETCH(QByteArray, contents);
        QVERIFY(QDir().mkpath(QFileInfo(m_path).absolutePath()));
        QVERIFY(writeAll(m_path, contents));
        auto store = make();
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"doesn't parse .* moved to"_s));
        const QVariantMap loaded = store->load();
        QCOMPARE(store->status(), Status::Corrupt);
        QVERIFY(!store->held());
        QCOMPARE(loaded.value(u"items"_s).toJsonArray().size(), 0);
        QVERIFY(!QFile::exists(m_path));
        QVERIFY(store->backupPath().startsWith(m_path + u".bak-"_s));
        QCOMPARE(readAll(store->backupPath()), contents);
        saved(store.get(), entries(2), 0);
        QCOMPARE(fileObject(m_path).value(u"items"_s).toArray(), entries(2));
        QCOMPARE(readAll(store->backupPath()), contents);
    }

    // two broken files in the same second: two backups, the first one kept
    void corruptTwice()
    {
        QVERIFY(QDir().mkpath(QFileInfo(m_path).absolutePath()));
        QStringList backups;
        for (const QByteArray &bad : {QByteArray("first"), QByteArray("second")}) {
            QVERIFY(writeAll(m_path, bad));
            auto store = make();
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"doesn't parse"_s));
            store->load();
            QCOMPARE(store->status(), Status::Corrupt);
            backups << store->backupPath();
        }
        QVERIFY(backups.at(0) != backups.at(1));
        QCOMPARE(readAll(backups.at(0)), QByteArray("first"));
        QCOMPARE(readAll(backups.at(1)), QByteArray("second"));
    }

    // written by a newer Oblio: shown, never written
    void newerVersion()
    {
        QVERIFY(QDir().mkpath(QFileInfo(m_path).absolutePath()));
        const QByteArray newer = QJsonDocument(QJsonObject{{u"version"_s, NotificationStore::kVersion + 1},
                                                           {u"items"_s, entries(4)},
                                                           {u"readAt"_s, kReadAt},
                                                           {u"more"_s, u"a field this version doesn't know"_s}})
                                     .toJson();
        QVERIFY(writeAll(m_path, newer));
        auto store = make();
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"is version 2 .* never written"_s));
        const QVariantMap loaded = store->load();
        QCOMPARE(store->status(), Status::Newer);
        QVERIFY(store->held());
        QCOMPARE(loaded.value(u"items"_s).toJsonArray(), entries(4));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"is held"_s));
        store->save(entries(kBurst), 0);
        store->save(entries(kCap), 0); // warned once
        QTest::qWait(kAfterDelayMs);
        store.reset();
        QCOMPARE(readAll(m_path), newer);
    }

    void unreadable()
    {
        if (::geteuid() == 0) {
            QSKIP("root reads any file");
        }
        QVERIFY(QDir().mkpath(QFileInfo(m_path).absolutePath()));
        QVERIFY(writeAll(m_path, NotificationStore::encode(entries(2), 0)));
        QVERIFY(QFile::setPermissions(m_path, QFileDevice::Permissions()));
        auto store = make();
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"can't be read"_s));
        store->load();
        QCOMPARE(store->status(), Status::Unreadable);
        QVERIFY(store->held());
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"is held"_s));
        store->save(entries(3), 0);
        store.reset();
        QVERIFY(QFile::setPermissions(m_path, QFileDevice::ReadOwner | QFileDevice::WriteOwner));
        QCOMPARE(fileObject(m_path).value(u"items"_s).toArray(), entries(2));
    }

    void entriesWithoutKeyOrTime()
    {
        QVERIFY(QDir().mkpath(QFileInfo(m_path).absolutePath()));
        QJsonArray mixed = entries(3);
        mixed.append(QJsonObject{{u"key"_s, u"no time"_s}});
        mixed.append(QJsonObject{{u"key"_s, 1}, {u"time"_s, 1}});
        mixed.append(u"a string"_s);
        mixed.append(QJsonValue());
        QVERIFY(writeAll(m_path, QJsonDocument(QJsonObject{{u"items"_s, mixed}}).toJson()));
        auto store = make();
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"4 entries without a key or time"_s));
        QCOMPARE(store->load().value(u"items"_s).toJsonArray(), entries(3));
        QCOMPARE(store->status(), Status::Loaded);
    }

    void saveBeforeLoad()
    {
        auto store = make();
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"save before load"_s));
        store->save(entries(1), 0);
        QTest::qWait(kAfterDelayMs);
        QVERIFY(!QFile::exists(m_path));
    }

    // a reload: the new engine's store loads while the old one still waits to write
    void reloadHandover()
    {
        auto old = make();
        old->load();
        saved(old.get(), entries(2), 0);
        old->save(entries(3), kReadAt); // waiting
        auto fresh = make();
        const QVariantMap loaded = fresh->load();
        QCOMPARE(loaded.value(u"items"_s).toJsonArray(), entries(3));
        QCOMPARE(loaded.value(u"readAt"_s).toDouble(), kReadAt);
        old.reset(); // nothing left to write
        QCOMPARE(fileObject(m_path).value(u"items"_s).toArray(), entries(3));
    }

    void destroyedWithWriteWaiting()
    {
        auto store = make();
        store->load();
        store->save(entries(kCap), kReadAt);
        store.reset();
        QCOMPARE(fileObject(m_path).value(u"items"_s).toArray(), entries(kCap));
    }

    // a big history whose write has just started, then a newer one: destruction waits and writes the newer
    void destroyedWhileWriting()
    {
        QJsonArray big;
        for (int i = 0; i < kBigEntries; ++i) {
            big.append(entry(i, QString(kBigBody, u'b')));
        }
        auto store = make();
        store->load();
        store->save(big, kReadAt);
        QTest::qWait(NotificationStore::kSaveDelayMs + kStartedMs);
        store->save(entries(kCap), kReadAt);
        store.reset();
        QCOMPARE(fileObject(m_path).value(u"items"_s).toArray(), entries(kCap));
    }

    void writeFails()
    {
        if (::geteuid() == 0) {
            QSKIP("root writes anywhere");
        }
        const QString folder = QFileInfo(m_path).absolutePath();
        QVERIFY(QDir().mkpath(folder));
        auto store = make();
        store->load();
        QVERIFY(QFile::setPermissions(folder, QFileDevice::ReadOwner | QFileDevice::ExeOwner));
        QSignalSpy failed(store.get(), &NotificationStore::saveFailed);
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(u"couldn't be written"_s));
        saved(store.get(), entries(1), 0);
        QCOMPARE(failed.count(), 1);
        QVERIFY(QFile::setPermissions(folder, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));
        saved(store.get(), entries(2), 0); // the next save works again
        QCOMPARE(fileObject(m_path).value(u"items"_s).toArray(), entries(2));
    }

    // a writer killed at random moments: the file is always a whole history, and nothing else is left behind
    void killMidWrite()
    {
        QVERIFY(QDir().mkpath(QFileInfo(m_path).absolutePath()));
        QVERIFY(writeAll(m_path, NotificationStore::encode(entries(1), -1)));
        QSet<double> seen;
        for (int k = 0; k < kKills; ++k) {
            QProcess writer;
            writer.start(QCoreApplication::applicationFilePath(), {QString::fromLatin1(kWriterFlag), m_path});
            QVERIFY(writer.waitForStarted(kWaitMs));
            QTest::qWait(static_cast<int>(QRandomGenerator::global()->bounded(kKillMinMs, kKillMaxMs)));
            writer.kill();
            QVERIFY(writer.waitForFinished(kWaitMs));
            QCOMPARE(writer.exitStatus(), QProcess::CrashExit);
            QJsonParseError parsed{};
            const QJsonObject file = QJsonDocument::fromJson(readAll(m_path), &parsed).object();
            QCOMPARE(parsed.error, QJsonParseError::NoError);
            QCOMPARE(file.value(u"version"_s).toInt(), NotificationStore::kVersion);
            const qsizetype count = file.value(u"items"_s).toArray().size();
            QVERIFY(count == 1 || count == kBigEntries);
            seen.insert(file.value(u"readAt"_s).toDouble());
            QCOMPARE(files(), QStringList{u"notifications.json"_s});
        }
        QVERIFY2(seen.size() > 1, "no write finished in any run: the kill test proved nothing");
    }
};

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QStringList args = QCoreApplication::arguments();
    if (args.size() == 3 && args.at(1) == QLatin1StringView(kWriterFlag)) {
        return runWriter(args.at(2));
    }
    TestNotificationStore test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_notificationstore.moc"
