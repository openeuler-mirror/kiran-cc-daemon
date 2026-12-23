/**
 * Copyright (c) 2020 ~ 2026 KylinSec Co., Ltd.
 * kiran-cc-daemon is licensed under Mulan PSL v2.
 * You can use this software according to the terms and conditions of the Mulan PSL v2.
 * You may obtain a copy of Mulan PSL v2 at:
 *          http://license.coscl.org.cn/MulanPSL2
 * THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
 * EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
 * MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
 * See the Mulan PSL v2 for more details.
 *
 * Author:    gaobo <gaobo@kylinsec.com.cn>
 */

#include "health-test-base.h"

#include <QFile>
#include <QtTest>

class TestHealthDisk : public HealthTestBase
{
    Q_OBJECT

private slots:
    void initTestCase();
    void init();
    void cleanup();

    void testDiskTimeline();
    void testDiskMultipleMounts();
    void testDiskActionBeforeClosed();
    void testDiskActions();
    void testDiskDuplicateAction();
    void testDiskMountDisappear();
    void testDiskIgnorePaths();
    void testDiskAbsoluteExemption();
    void testDiskVirtualMount();
    void testDiskThresholdBoundaries();
    void testDiskInvalidConfigFallback();
};

using namespace HealthTestData;

void TestHealthDisk::initTestCase()
{
    setUpSuite();
}

void TestHealthDisk::init()
{
    resetTestState();
}

void TestHealthDisk::cleanup()
{
    cleanUpTest();
}

/* SI-12~SI-18、ACT-01：挂载发现、首次低空间、下降不足、间隔不足、再次通知、恢复、重新首次通知 */
void TestHealthDisk::testDiskTimeline()
{
    startPlugin();

    // 首次低空间：10% -> 4%
    writeDiskState(kLowBavail);
    triggerDiskCheck();
    QTRY_VERIFY_WITH_TIMEOUT(notifyCount() == 1, 3000);
    {
        const QList<NotifyRecord> records = notifyRecords();
        QCOMPARE(records.size(), 1);
        const NotifyRecord &record = records.first();
        QCOMPARE(record.appName, QStringLiteral("kiran-cc-daemon"));
        QCOMPARE(record.summary, QStringLiteral("Low Disk Space"));
        QVERIFY(record.body.contains(QStringLiteral("disk space remaining")));
        QCOMPARE(record.timeout, 0);
        QCOMPARE(record.urgency, 1);
        QVERIFY(record.actionIds.contains(QStringLiteral("analyze")));
        QVERIFY(record.actionIds.contains(QStringLiteral("ignore")));
        closeNotification(record.id);
    }

    // 下降不足：4% -> 3.9%，低于再次通知阈值 1%，不通知也不更新快照
    writeDiskState(39);
    triggerDiskCheck();
    QTest::qWait(600);
    QCOMPARE(notifyCount(), 1);

    // 间隔不足：4% -> 2.9%，下降达标但只过 1 分钟，不通知但更新快照
    m_env->setClock(60);
    writeDiskState(29);
    triggerDiskCheck();
    QTest::qWait(600);
    QCOMPARE(notifyCount(), 1);

    // 快照已更新为 2.9%：2.9% -> 2.8% 仅降 0.1%，即使间隔满足也不应通知；
    // 若 3.9% 或 2.9% 两步的快照处理有误，此处会因相对旧快照降幅超过 1% 而误通知
    m_env->setClock(660);
    writeDiskState(28);
    triggerDiskCheck();
    QTest::qWait(600);
    QCOMPARE(notifyCount(), 1);

    // 再次通知：相对快照 2.9% 降到 1.7%，下降 1.2% 且间隔超过 10 分钟（SI-16）
    writeDiskState(17);
    triggerDiskCheck();
    QTRY_VERIFY_WITH_TIMEOUT(notifyCount() == 2, 3000);
    closeNotification(notifyRecords().last().id);

    // 恢复：回到 10% 清除已通知状态（SI-17）
    writeDiskState(kHighBavail);
    triggerDiskCheck();
    QTest::qWait(300);
    QCOMPARE(notifyCount(), 2);

    // 重新低空间：再次按首次通知（SI-18）
    writeDiskState(kLowBavail);
    triggerDiskCheck();
    QTRY_VERIFY_WITH_TIMEOUT(notifyCount() == 3, 3000);
}

/* SI-19、ACT-03：多挂载点排队通知，忽略第一条后继续弹出第二条 */
void TestHealthDisk::testDiskMultipleMounts()
{
    writeDiskState(kLowBavail);
    // 两个挂载点剩余空间不同，确保两条通知正文可区分，证明第二条确实来自另一个挂载点
    writeDiskStateFor(m_env->statePathB(), kBlocks, 30, kFrsize);
    startPlugin();
    QTRY_VERIFY_WITH_TIMEOUT(notifyCount() == 1, 3000);

    const NotifyRecord first = notifyRecords().first();
    QVERIFY(first.actionIds.contains(QStringLiteral("ignore")));

    emitActionAndClose(first.id, QStringLiteral("ignore"));
    QTRY_VERIFY_WITH_TIMEOUT(notifyCount() == 2, 3000);

    const QList<NotifyRecord> records = notifyRecords();
    QCOMPARE(records.size(), 2);
    QVERIFY(records.last().id > first.id);
    QVERIFY(records.last().body != first.body);
    QVERIFY(records.last().actionIds.contains(QStringLiteral("ignore")));
}

/*
 * P2-5 显式回归：只注入 ActionInvoked、不发送 NotificationClosed。
 * 动作回调应释放活动通知并推进队列；稍后到达的关闭事件不能阻塞后续通知。
 */
void TestHealthDisk::testDiskActionBeforeClosed()
{
    writeDiskState(kLowBavail);
    writeDiskStateFor(m_env->statePathB(), kBlocks, 30, kFrsize);
    startPlugin();
    QTRY_VERIFY_WITH_TIMEOUT(notifyCount() == 1, 3000);

    const NotifyRecord first = notifyRecords().first();
    QVERIFY(emitActionOnly(first.id, QStringLiteral("ignore")));

    // 尚未发送 NotificationClosed，第二条通知就应出现
    QTRY_VERIFY_WITH_TIMEOUT(notifyCount() == 2, 3000);
    const QList<NotifyRecord> records = notifyRecords();
    QCOMPARE(records.size(), 2);
    QVERIFY(records.last().body != first.body);

    // 稍后到达的关闭事件不影响已推进的队列
    QString error;
    QVERIFY2(m_env->emitClosed(first.id, 1, &error), qPrintable(error));
    QTest::qWait(300);
    QCOMPARE(notifyCount(), 2);
}

/* SI-22、ACT-04、ACT-05、ACT-06：analyze 启动分析器、未知 action、action 后清理 */
void TestHealthDisk::testDiskActions()
{
    QFile::remove(m_env->analyzerOutPath());

    startPlugin();
    writeDiskState(kLowBavail);
    triggerDiskCheck();
    QTRY_VERIFY_WITH_TIMEOUT(notifyCount() == 1, 3000);

    // analyze：假分析器收到对应挂载路径
    emitActionAndClose(notifyRecords().first().id, QStringLiteral("analyze"));
    QString analyzerArgument;
    QTRY_VERIFY_WITH_TIMEOUT(readAnalyzerArgument(&analyzerArgument) &&
                                 analyzerArgument == m_env->mountPathA(),
                             3000);

    // action 后清理：恢复后再降，仍能产生新通知
    writeDiskState(kHighBavail);
    triggerDiskCheck();
    QTest::qWait(300);
    writeDiskState(kLowBavail);
    triggerDiskCheck();
    QTRY_VERIFY_WITH_TIMEOUT(notifyCount() == 2, 3000);
    const int secondId = notifyRecords().last().id;

    // 未知 action：不崩溃，清理后仍可继续通知
    emitActionAndClose(secondId, QStringLiteral("unknown"));
    writeDiskState(kHighBavail);
    triggerDiskCheck();
    QTest::qWait(300);
    writeDiskState(kLowBavail);
    triggerDiskCheck();
    QTRY_VERIFY_WITH_TIMEOUT(notifyCount() == 3, 3000);
    QVERIFY(notifyRecords().last().id > secondId);
}

/* 同一通知的 analyze 动作连续到达两次，只启动一次分析器 */
void TestHealthDisk::testDiskDuplicateAction()
{
    QFile::remove(m_env->analyzerOutPath());

    startPlugin();
    writeDiskState(kLowBavail);
    triggerDiskCheck();
    QTRY_VERIFY_WITH_TIMEOUT(notifyCount() == 1, 3000);

    QString error;
    QVERIFY2(m_env->emitActionTwice(notifyRecords().first().id, QStringLiteral("analyze"), &error),
             qPrintable(error));
    QTest::qWait(800);

    QString analyzerArgument;
    QVERIFY(readAnalyzerArgument(&analyzerArgument));
    QCOMPARE(analyzerArgument, m_env->mountPathA());
}

/* SI-20：挂载消失后清理记录，重新挂载后再次通知 */
void TestHealthDisk::testDiskMountDisappear()
{
    startPlugin();
    writeDiskState(kLowBavail);
    triggerDiskCheck();
    QTRY_VERIFY_WITH_TIMEOUT(notifyCount() == 1, 3000);
    emitActionAndClose(notifyRecords().first().id, QStringLiteral("ignore"));

    QString error;
    QVERIFY2(m_env->unmount(m_env->mountPathA(), &error), qPrintable(error));
    QTest::qWait(1000);
    triggerDiskCheck();
    QTest::qWait(500);
    QCOMPARE(notifyCount(), 1);

    QVERIFY(m_env->mount(m_env->statePathA(), m_env->mountPathA()));
    QTest::qWait(500);
    triggerDiskCheck();
    QTRY_VERIFY_WITH_TIMEOUT(notifyCount() == 2, 3000);
}

/* ignore-paths 精确匹配，不做子路径匹配 */
void TestHealthDisk::testDiskIgnorePaths()
{
    // 忽略项是父路径 /mnt/health-test 时，挂载点 /mnt/health-test-a 不匹配，仍应告警
    m_env->setDiskStringList(QStringLiteral("ignore-paths"), QStringList{QStringLiteral("/mnt/health-test")});
    writeDiskState(kLowBavail);
    startPlugin();
    QTRY_VERIFY_WITH_TIMEOUT(notifyCount() == 1, 3000);
    closeNotification(notifyRecords().first().id);

    // 精确匹配忽略 /mnt/health-test-a：配置变化立即生效，A 不再参与检查，记录被清理
    m_env->setDiskStringList(QStringLiteral("ignore-paths"), QStringList{QStringLiteral("/mnt/health-test-a")});
    QTest::qWait(400);
    QCOMPARE(notifyCount(), 1);

    triggerDiskCheck();
    QTest::qWait(300);
    QCOMPARE(notifyCount(), 1);

    // 从忽略列表移除：A 仍为低空间且记录已清理，按首次通知
    m_env->setDiskStringList(QStringLiteral("ignore-paths"), QStringList());
    QTRY_VERIFY_WITH_TIMEOUT(notifyCount() == 2, 3000);
}

/* 比例阈值边界与绝对空间豁免 */
void TestHealthDisk::testDiskAbsoluteExemption()
{
    // 5% 恰好等于比例阈值：不再满足“比例高于阈值”，空闲字节远小于 2 GiB 豁免 → 低空间
    writeDiskStateFor(m_env->statePathA(), kBlocks, 50, kFrsize);
    startPlugin();
    QTRY_VERIFY_WITH_TIMEOUT(notifyCount() == 1, 3000);
    closeNotification(notifyRecords().first().id);

    // 4% 但空闲字节 2.5 GiB > 2 GiB 豁免阈值 → 不告警，并清除记录
    writeDiskStateFor(m_env->statePathA(), kBlocks, 40, 64ULL * 1024 * 1024);
    triggerDiskCheck();
    QTest::qWait(500);
    QCOMPARE(notifyCount(), 1);

    // 2% 且空闲字节 1.25 GiB ≤ 2 GiB → 低空间
    writeDiskStateFor(m_env->statePathA(), kBlocks, 20, 64ULL * 1024 * 1024);
    triggerDiskCheck();
    QTRY_VERIFY_WITH_TIMEOUT(notifyCount() == 2, 3000);
}

/* f_blocks 为 0 的虚拟挂载不参与判定 */
void TestHealthDisk::testDiskVirtualMount()
{
    writeDiskStateFor(m_env->statePathA(), 0, 0, kFrsize);
    startPlugin();
    triggerDiskCheck();
    QTest::qWait(500);
    QCOMPARE(notifyCount(), 0);

    writeDiskState(kLowBavail);
    triggerDiskCheck();
    QTRY_VERIFY_WITH_TIMEOUT(notifyCount() == 1, 3000);
}

/*
 * 下降幅度与间隔的严格边界（磁盘按严格 > 判定）。
 * 使用 blocks=1024、比例阈值 12.5%（0.125）、再次通知阈值 3.125%（0.03125），
 * 这些比例可在二进制浮点中精确表示，避免边界值被浮点误差带偏。
 */
void TestHealthDisk::testDiskThresholdBoundaries()
{
    m_env->setDiskDouble(QStringLiteral("free-percent-notify"), 0.125);
    m_env->setDiskDouble(QStringLiteral("free-percent-notify-again"), 0.03125);
    // 第二个挂载点保持高位，避免同时进入告警队列
    writeDiskStateFor(m_env->statePathB(), 1000, 900, kFrsize);
    // 96/1024 = 9.375% <= 12.5%：首次低空间
    writeDiskStateFor(m_env->statePathA(), 1024, 96, kFrsize);
    startPlugin();
    QTRY_VERIFY_WITH_TIMEOUT(notifyCount() == 1, 3000);
    closeNotification(notifyRecords().first().id);

    // 96 -> 64：下降 32/1024 = 3.125%，恰好等于阈值 → 不通知、不更新快照
    m_env->setClock(700);
    writeDiskStateFor(m_env->statePathA(), 1024, 64, kFrsize);
    triggerDiskCheck();
    QTest::qWait(500);
    QCOMPARE(notifyCount(), 1);

    // 96 -> 32：下降 64/1024 = 6.25% > 3.125%；说明上一步未更新快照；
    // 间隔 700 秒 > 10 分钟 → 再次通知
    writeDiskStateFor(m_env->statePathA(), 1024, 32, kFrsize);
    triggerDiskCheck();
    QTRY_VERIFY_WITH_TIMEOUT(notifyCount() == 2, 3000);
    closeNotification(notifyRecords().last().id);

    // 200/1024 = 19.5% > 12.5%：恢复，清除记录
    writeDiskStateFor(m_env->statePathA(), 1024, 200, kFrsize);
    triggerDiskCheck();
    QTest::qWait(400);
    QCOMPARE(notifyCount(), 2);

    // 96/1024：重新低空间，按首次通知
    writeDiskStateFor(m_env->statePathA(), 1024, 96, kFrsize);
    triggerDiskCheck();
    QTRY_VERIFY_WITH_TIMEOUT(notifyCount() == 3, 3000);
    closeNotification(notifyRecords().last().id);

    // 96 -> 48：下降 4.6875% > 3.125%，但间隔恰好 600 秒
    // 严格 > 判定：不通知，但更新快照为 48/1024
    m_env->setClock(1300);
    writeDiskStateFor(m_env->statePathA(), 1024, 48, kFrsize);
    triggerDiskCheck();
    QTest::qWait(500);
    QCOMPARE(notifyCount(), 3);

    // 间隔 601 秒，48 -> 0 下降 4.6875% > 3.125% → 再次通知
    m_env->setClock(1301);
    writeDiskStateFor(m_env->statePathA(), 1024, 0, kFrsize);
    triggerDiskCheck();
    QTRY_VERIFY_WITH_TIMEOUT(notifyCount() == 4, 3000);
}

/* 非法百分比配置回退默认 0.05 */
void TestHealthDisk::testDiskInvalidConfigFallback()
{
    // free-percent-notify=1.0 超出 [0,1) 有效范围，回退默认 0.05
    m_env->setDiskDouble(QStringLiteral("free-percent-notify"), 1.0);
    writeDiskState(kLowBavail);
    startPlugin();
    QTRY_VERIFY_WITH_TIMEOUT(notifyCount() == 1, 3000);
    closeNotification(notifyRecords().first().id);

    // 恢复 10% 清除记录，再把阈值改成负数，同样回退 0.05
    writeDiskState(kHighBavail);
    triggerDiskCheck();
    QTest::qWait(400);
    QCOMPARE(notifyCount(), 1);

    m_env->setDiskDouble(QStringLiteral("free-percent-notify"), -0.1);
    QTest::qWait(400);
    writeDiskState(kLowBavail);
    triggerDiskCheck();
    QTRY_VERIFY_WITH_TIMEOUT(notifyCount() == 2, 3000);
}

QObject *createHealthDiskTest()
{
    return new TestHealthDisk;
}

#include "test-health-disk.moc"
