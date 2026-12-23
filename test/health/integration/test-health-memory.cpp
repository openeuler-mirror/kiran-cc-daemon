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

#include <QtTest>

class TestHealthMemory : public HealthTestBase
{
    Q_OBJECT

private slots:
    void initTestCase();
    void init();
    void cleanup();

    void testMemoryTimeline();
    void testMemoryNotificationRetry();
    void testMemoryParsingFallback();
    void testMemoryZeroMemAvailable();
    void testMemoryThresholds();
    void testMemoryNotifyBoundaries();
    void testMemoryRecoveryThreshold();
    void testMemoryRecoveryConfigFallback();
};

void TestHealthMemory::initTestCase()
{
    setUpSuite();
}

void TestHealthMemory::init()
{
    resetTestState();
}

void TestHealthMemory::cleanup()
{
    cleanUpTest();
}

/* SI-05~SI-10：首次提示、下降不足、间隔不足、再次提示、未到恢复线、恢复、重新首次提示 */
void TestHealthMemory::testMemoryTimeline()
{
    startPlugin();

    // 首次提示：300 MiB -> 200 MiB
    writeMemorySample(200, 5);
    QTRY_VERIFY_WITH_TIMEOUT(notifyCount() == 1, 3000);
    QCOMPARE(notifyRecords().first().summary, QStringLiteral("Memory is running low"));

    // 下降不足：200 -> 198 MiB，低于 2%（40.96 MiB）
    writeMemorySample(198, 10);
    QTest::qWait(1500);
    QCOMPARE(notifyCount(), 1);

    // 间隔不足：200 -> 150 MiB，下降达标但只过 55 秒
    writeMemorySample(150, 60);
    QTest::qWait(1500);
    QCOMPARE(notifyCount(), 1);

    // 再次提示：间隔达到 5 分钟
    writeMemorySample(150, 370);
    QTRY_VERIFY_WITH_TIMEOUT(notifyCount() == 2, 3000);

    // 未到恢复线：250 MiB 高于阈值但低于 15% 恢复线（307.2 MiB），保留已通知状态
    writeMemorySample(250, 380);
    QTest::qWait(1500);
    QCOMPARE(notifyCount(), 2);

    // 仍低内存且相对上次提示下降不足：不应提示；若状态被误清除，这里会按首次提示多发一条
    writeMemorySample(150, 700);
    QTest::qWait(1500);
    QCOMPARE(notifyCount(), 2);

    // 恢复到 400 MiB（高于恢复线）清除已通知状态
    writeMemorySample(400, 710);
    QTest::qWait(1500);
    QCOMPARE(notifyCount(), 2);

    // 恢复后再次低内存：重新按首次提示
    writeMemorySample(200, 720);
    QTRY_VERIFY_WITH_TIMEOUT(notifyCount() == 3, 3000);
}

/* SI-11、SI-25、ACT-02：通知内容、通知失败重试、内存通知无 action */
void TestHealthMemory::testMemoryNotificationRetry()
{
    startPlugin();
    QString error;
    QVERIFY2(m_env->setNotifierReject(true, &error), qPrintable(error));

    writeMemorySample(200, 0);
    QTest::qWait(2000);
    QCOMPARE(notifyCount(), 0);

    QVERIFY2(m_env->setNotifierReject(false, &error), qPrintable(error));
    QTRY_VERIFY_WITH_TIMEOUT(notifyCount() == 1, 3000);

    const QList<NotifyRecord> records = notifyRecords();
    QCOMPARE(records.size(), 1);
    const NotifyRecord &record = records.first();
    QCOMPARE(record.appName, QStringLiteral("kiran-cc-daemon"));
    QCOMPARE(record.icon, QStringLiteral("dialog-warning"));
    QCOMPARE(record.summary, QStringLiteral("Memory is running low"));
    QVERIFY(record.body.startsWith(QStringLiteral("Only ")));
    QVERIFY(record.body.contains(QStringLiteral("200.0 MiB")));
    QCOMPARE(record.timeout, 15000);
    QCOMPARE(record.urgency, 1);
    QVERIFY(record.actionIds.isEmpty());

    // 下一周期仍为同一低内存样本，不应再次提示
    QTest::qWait(1200);
    QCOMPARE(notifyCount(), 1);
}

/* meminfo 解析回退：MemAvailable 缺失估算、缺少 MemTotal 读取失败、已通知状态保留 */
void TestHealthMemory::testMemoryParsingFallback()
{
    startPlugin();

    // MemAvailable 缺失：按 MemFree + Buffers + Cached + SReclaimable 估算，合计 200 MiB
    writeMeminfoContent("MemTotal:        2097152 kB\n"
                        "MemFree:          102400 kB\n"
                        "Buffers:           10240 kB\n"
                        "Cached:            81920 kB\n"
                        "SReclaimable:      10240 kB\n",
                        0);
    triggerMemoryCheck();
    QTRY_VERIFY_WITH_TIMEOUT(notifyCount() == 1, 3000);
    QVERIFY(notifyRecords().first().body.contains(QStringLiteral("200.0 MiB")));

    // 缺少 MemTotal：读取失败，跳过本轮判定并保留已通知状态
    writeMeminfoContent("MemFree:          102400 kB\n"
                        "MemAvailable:     200000 kB\n",
                        10);
    triggerMemoryCheck();
    QTest::qWait(300);
    QCOMPARE(notifyCount(), 1);

    // 仍低内存但相对上次提示只降 2 MiB：不提示，说明读取失败没有清空状态
    writeMemorySample(198, 20);
    triggerMemoryCheck();
    QTest::qWait(300);
    QCOMPARE(notifyCount(), 1);

    // 下降 50 MiB 且间隔满 5 分钟：再次提示
    writeMemorySample(150, 370);
    triggerMemoryCheck();
    QTRY_VERIFY_WITH_TIMEOUT(notifyCount() == 2, 3000);
}

/* MemAvailable 存在且为 0 时按真实采样值处理，不按缺失估算 */
void TestHealthMemory::testMemoryZeroMemAvailable()
{
    startPlugin();

    writeMeminfoContent("MemTotal:        2097152 kB\n"
                        "MemAvailable:          0 kB\n"
                        "MemFree:               0 kB\n"
                        "Buffers:               0 kB\n"
                        "Cached:           524288 kB\n"
                        "SReclaimable:          0 kB\n",
                        0);
    triggerMemoryCheck();
    QTRY_VERIFY_WITH_TIMEOUT(notifyCount() == 1, 3000);
}

/* 阈值取 max(总量百分比, warning-mb 下限) */
void TestHealthMemory::testMemoryThresholds()
{
    startPlugin();

    // 512 MiB 机器：百分比阈值约 51 MiB，由 200 MiB 下限保底
    writeMemoryTotalAndAvailable(512, 220, 10);
    triggerMemoryCheck();
    QTest::qWait(300);
    QCOMPARE(notifyCount(), 0);

    writeMemoryTotalAndAvailable(512, 180, 20);
    triggerMemoryCheck();
    QTRY_VERIFY_WITH_TIMEOUT(notifyCount() == 1, 3000);

    // 64 GiB 机器：阈值取总量 10%，约 6.4 GiB；先回到恢复线以上清除状态
    writeMemoryTotalAndAvailable(65536, 16384, 30);
    triggerMemoryCheck();
    QTest::qWait(300);
    QCOMPARE(notifyCount(), 1);

    writeMemoryTotalAndAvailable(65536, 7168, 40);  // 7 GiB 高于阈值，不告警
    triggerMemoryCheck();
    QTest::qWait(300);
    QCOMPARE(notifyCount(), 1);

    writeMemoryTotalAndAvailable(65536, 6144, 50);  // 6 GiB 低于阈值，告警
    triggerMemoryCheck();
    QTRY_VERIFY_WITH_TIMEOUT(notifyCount() == 2, 3000);
    QVERIFY(notifyRecords().last().body.contains(QStringLiteral("6.0 GiB")));
}

/* 间隔与下降量边界（内存按 >= 判定） */
void TestHealthMemory::testMemoryNotifyBoundaries()
{
    startPlugin();

    writeMemorySample(200, 0);
    triggerMemoryCheck();
    QTRY_VERIFY_WITH_TIMEOUT(notifyCount() == 1, 3000);

    // 间隔差 1 秒：下降 50 MiB 达标，但 elapsed=299 < 300，不提示
    writeMemorySample(150, 299);
    triggerMemoryCheck();
    QTest::qWait(300);
    QCOMPARE(notifyCount(), 1);

    // 间隔正好 300 秒：按 >= 判定，再次提示
    writeMemorySample(150, 300);
    triggerMemoryCheck();
    QTRY_VERIFY_WITH_TIMEOUT(notifyCount() == 2, 3000);

    // 下降量差一点：40 MiB < 总量 2%（40.96 MiB），即使间隔满足也不提示
    writeMemorySample(110, 700);
    triggerMemoryCheck();
    QTest::qWait(300);
    QCOMPARE(notifyCount(), 2);

    // 下降 42 MiB > 40.96 MiB 且间隔满足：再次提示
    writeMemorySample(108, 700);
    triggerMemoryCheck();
    QTRY_VERIFY_WITH_TIMEOUT(notifyCount() == 3, 3000);
}

/* 512 MiB 机器：告警线取 warning-mb，恢复线为告警线加配置的比例差值 */
void TestHealthMemory::testMemoryRecoveryThreshold()
{
    writeMemoryTotalAndAvailable(512, 190, 0);
    startPlugin();
    QTRY_VERIFY_WITH_TIMEOUT(notifyCount() == 1, 3000);

    // 210 MiB 高于告警线 200 MiB，低于恢复线 225.6 MiB，保持已通知状态
    writeMemoryTotalAndAvailable(512, 210, 5);
    triggerMemoryCheck();
    QTest::qWait(300);
    QCOMPARE(notifyCount(), 1);

    // 再次低于阈值：状态未清除且下降不足 2%，不重复提示
    writeMemoryTotalAndAvailable(512, 180, 10);
    triggerMemoryCheck();
    QTest::qWait(300);
    QCOMPARE(notifyCount(), 1);

    // 230 MiB 高于恢复线，清除状态
    writeMemoryTotalAndAvailable(512, 230, 20);
    triggerMemoryCheck();
    QTest::qWait(300);
    QCOMPARE(notifyCount(), 1);

    // 再次低内存按首次提示
    writeMemoryTotalAndAvailable(512, 180, 30);
    triggerMemoryCheck();
    QTRY_VERIFY_WITH_TIMEOUT(notifyCount() == 2, 3000);
}

/* recover-percent 不大于 warning-percent 时，回退到 warning-percent 加默认差值 */
void TestHealthMemory::testMemoryRecoveryConfigFallback()
{
    m_env->setMemoryDouble(QStringLiteral("warning-percent"), 0.20);
    m_env->setMemoryDouble(QStringLiteral("recover-percent"), 0.10);
    writeMemoryTotalAndAvailable(1024, 200, 0);
    startPlugin();
    QTRY_VERIFY_WITH_TIMEOUT(notifyCount() == 1, 3000);

    // 220 MiB 高于告警线 204.8 MiB，低于回退后的恢复线 256 MiB，保持已通知状态
    writeMemoryTotalAndAvailable(1024, 220, 5);
    triggerMemoryCheck();
    QTest::qWait(300);
    QCOMPARE(notifyCount(), 1);

    // 再次低于阈值：状态未清除且下降不足 2%，不重复提示
    writeMemoryTotalAndAvailable(1024, 190, 10);
    triggerMemoryCheck();
    QTest::qWait(300);
    QCOMPARE(notifyCount(), 1);

    // 260 MiB 高于恢复线，清除状态
    writeMemoryTotalAndAvailable(1024, 260, 20);
    triggerMemoryCheck();
    QTest::qWait(300);
    QCOMPARE(notifyCount(), 1);

    // 再次低内存按首次提示
    writeMemoryTotalAndAvailable(1024, 190, 30);
    triggerMemoryCheck();
    QTRY_VERIFY_WITH_TIMEOUT(notifyCount() == 2, 3000);
}

QObject *createHealthMemoryTest()
{
    return new TestHealthMemory;
}

#include "test-health-memory.moc"
