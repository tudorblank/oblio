// SPDX-License-Identifier: GPL-3.0-or-later
// NetworkModel: apply() reaches any list with removes, moves and inserts only (never a reset), and dataChanged carries
// only the roles that changed. Checked by QAbstractItemModelTester over random lists.
#include "NetworkModel.h"

#include <QAbstractItemModelTester>
#include <QRandomGenerator>
#include <QSignalSpy>
#include <QTest>

#include <algorithm>

using namespace Qt::StringLiterals;
using Oblio::Core::NetworkModel;
using Row = NetworkModel::Row;

namespace {

constexpr int kMaxBars = 4;

Row row(int n, int strength = 1)
{
    return Row{u"/net/%1"_s.arg(n), u"Net %1"_s.arg(n), NetworkModel::Security::Psk, strength, false, false};
}

QStringList paths(const NetworkModel &model)
{
    QStringList out;
    for (int i = 0; i < model.rowCount(); ++i) {
        out << model.data(model.index(i), NetworkModel::role(NetworkModel::Role::PathRole)).toString();
    }
    return out;
}

} // namespace

class TestNetworkModel : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void init() { QTest::failOnWarning(); }

    void securityOf()
    {
        QCOMPARE(NetworkModel::securityOf(u"open"_s), NetworkModel::Security::Open);
        QCOMPARE(NetworkModel::securityOf(u"psk"_s), NetworkModel::Security::Psk);
        QCOMPARE(NetworkModel::securityOf(u"wep"_s), NetworkModel::Security::Psk);
        QCOMPARE(NetworkModel::securityOf(u"8021x"_s), NetworkModel::Security::Enterprise);
    }

    void onlyChangedRoles()
    {
        NetworkModel model;
        QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);
        model.apply({row(1), row(2)});
        QSignalSpy changed(&model, &QAbstractItemModel::dataChanged);
        QSignalSpy reset(&model, &QAbstractItemModel::modelReset);
        model.apply({row(1), row(2)});
        QCOMPARE(changed.count(), 0);
        Row stronger = row(2, 4);
        stronger.connected = true;
        model.apply({row(1), stronger});
        QCOMPARE(changed.count(), 1);
        QCOMPARE(changed.at(0).at(0).toModelIndex().row(), 1);
        const auto roles = changed.at(0).at(2).value<QList<int>>();
        QCOMPARE(roles, (QList<int>{NetworkModel::role(NetworkModel::Role::StrengthRole), NetworkModel::role(NetworkModel::Role::ConnectedRole)}));
        QCOMPARE(reset.count(), 0);
    }

    void randomLists()
    {
        NetworkModel model;
        QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);
        QSignalSpy reset(&model, &QAbstractItemModel::modelReset);
        QSignalSpy count(&model, &NetworkModel::countChanged);
        constexpr quint32 kSeed = 42; // fixed: a failure repeats
        QRandomGenerator random(kSeed);
        constexpr int kRounds = 300;
        constexpr int kPool = 12;
        for (int round = 0; round < kRounds; ++round) {
            QList<Row> rows;
            for (int n = 0; n < kPool; ++n) {
                if (random.bounded(2) == 0) {
                    rows << row(n, random.bounded(1, kMaxBars + 1));
                }
            }
            std::shuffle(rows.begin(), rows.end(), random);
            const int before = model.count();
            const int counted = static_cast<int>(count.count());
            model.apply(rows);
            QStringList want;
            for (const Row &r : std::as_const(rows)) {
                want << r.path;
            }
            QCOMPARE(paths(model), want);
            for (int i = 0; i < rows.size(); ++i) {
                QCOMPARE(model.data(model.index(i), NetworkModel::role(NetworkModel::Role::StrengthRole)).toInt(), rows.at(i).strength);
            }
            QCOMPARE(count.count() - counted, before == model.count() ? 0 : 1);
        }
        QCOMPARE(reset.count(), 0);
    }
};

QTEST_GUILESS_MAIN(TestNetworkModel)
#include "tst_networkmodel.moc"
