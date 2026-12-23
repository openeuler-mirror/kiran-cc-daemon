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

#include <QJsonObject>
#include <QPluginLoader>
#include <QtTest>

class TestHealthPlugin : public HealthTestBase
{
    Q_OBJECT

private slots:
    void initTestCase();
    void init();
    void cleanup();

    void testPluginMetadata();
    void testSchemaDefaults();
    void testStartupDisabled();
    void testRuntimeToggle();
    void testPluginDeactivate();
    void testRepeatedActivateDeactivate();
    void testEmptyInjectedCallbacksIgnored();
};

using namespace HealthTestData;

namespace
{
QStringList expectedDiskKeys()
{
    return {
        QStringLiteral("check-interval-seconds"),
        QStringLiteral("enabled"),
        QStringLiteral("free-percent-notify"),
        QStringLiteral("free-percent-notify-again"),
        QStringLiteral("free-size-gb-no-notify"),
        QStringLiteral("ignore-paths"),
        QStringLiteral("min-notify-period"),
    };
}

QStringList expectedMemoryKeys()
{
    return {
        QStringLiteral("check-interval-seconds"),
        QStringLiteral("enabled"),
        QStringLiteral("min-notify-period"),
        QStringLiteral("notify-again-percent"),
        QStringLiteral("recover-percent"),
        QStringLiteral("warning-mb"),
        QStringLiteral("warning-percent"),
    };
}
}  // namespace

void TestHealthPlugin::initTestCase()
{
    setUpSuite();
}

void TestHealthPlugin::init()
{
    resetTestState();
}

void TestHealthPlugin::cleanup()
{
    cleanUpTest();
}

/* SI-01：插件加载与元数据 */
void TestHealthPlugin::testPluginMetadata()
{
    const QJsonObject metadata = m_loader->metaData().value(QStringLiteral("MetaData")).toObject();
    QCOMPARE(metadata.value(QStringLiteral("id")).toString(), QStringLiteral("health"));
    QCOMPARE(metadata.value(QStringLiteral("description")).toString(),
             QStringLiteral("System health monitoring"));
    QVERIFY(!m_loader->fileName().isEmpty());
}

/* SI-02：schema 键与默认值 */
void TestHealthPlugin::testSchemaDefaults()
{
    m_env->resetSettings();
    QTest::qWait(100);

    QCOMPARE(m_env->settingKeys(QStringLiteral("disk")), expectedDiskKeys());
    QCOMPARE(m_env->settingKeys(QStringLiteral("memory")), expectedMemoryKeys());

    QCOMPARE(m_env->setting(QStringLiteral("disk"), QStringLiteral("enabled")).toBool(), true);
    QCOMPARE(m_env->setting(QStringLiteral("disk"), QStringLiteral("free-percent-notify")).toDouble(), 0.05);
    QCOMPARE(m_env->setting(QStringLiteral("disk"), QStringLiteral("free-percent-notify-again")).toDouble(), 0.01);
    QCOMPARE(m_env->setting(QStringLiteral("disk"), QStringLiteral("free-size-gb-no-notify")).toInt(), 2);
    QCOMPARE(m_env->setting(QStringLiteral("disk"), QStringLiteral("min-notify-period")).toInt(), 10);
    QCOMPARE(m_env->setting(QStringLiteral("disk"), QStringLiteral("ignore-paths")).toStringList(), QStringList());
    QCOMPARE(m_env->setting(QStringLiteral("disk"), QStringLiteral("check-interval-seconds")).toInt(), 60);

    QCOMPARE(m_env->setting(QStringLiteral("memory"), QStringLiteral("enabled")).toBool(), true);
    QCOMPARE(m_env->setting(QStringLiteral("memory"), QStringLiteral("check-interval-seconds")).toInt(), 5);
    QCOMPARE(m_env->setting(QStringLiteral("memory"), QStringLiteral("warning-percent")).toDouble(), 0.10);
    QCOMPARE(m_env->setting(QStringLiteral("memory"), QStringLiteral("warning-mb")).toInt(), 200);
    QCOMPARE(m_env->setting(QStringLiteral("memory"), QStringLiteral("recover-percent")).toDouble(), 0.15);
    QCOMPARE(m_env->setting(QStringLiteral("memory"), QStringLiteral("notify-again-percent")).toDouble(), 0.02);
    QCOMPARE(m_env->setting(QStringLiteral("memory"), QStringLiteral("min-notify-period")).toInt(), 5);
}

/* SI-03：启动时关闭两个子插件 */
void TestHealthPlugin::testStartupDisabled()
{
    m_env->setDiskEnabled(false);
    m_env->setMemoryEnabled(false);
    writeMemorySample(200, 0);
    writeDiskState(kLowBavail);

    startPlugin();
    QTest::qWait(2500);
    QCOMPARE(notifyCount(), 0);
    QVERIFY(closedNotificationIds().isEmpty());
}

/*
 * SI-04、SI-21：运行中启停，停用关闭活动通知，两个子插件互不影响。
 * 磁盘检查间隔为 10 秒（硬下限）：停用后的静默观察等待一个完整周期；
 * 内存周期为 1 秒：观察窗口 1.5 秒。
 */
void TestHealthPlugin::testRuntimeToggle()
{
    startPlugin();

    // 内存首次低内存提示
    writeMemorySample(200, 0);
    QTRY_VERIFY_WITH_TIMEOUT(notifyCount() == 1, 3000);
    const int memoryId = notifyRecords().first().id;

    // 停用内存：写入若仍在运行必然再次提示的样本（150 MiB、距上次 370 秒）
    m_env->setMemoryEnabled(false);
    QTRY_VERIFY_WITH_TIMEOUT(closedNotificationIds().contains(memoryId), 3000);
    QTest::qWait(300);
    writeMemorySample(150, 370);
    QTest::qWait(1500);
    QCOMPARE(notifyCount(), 1);

    // 内存停用期间磁盘仍独立工作
    writeDiskState(kLowBavail);
    triggerDiskCheck();
    QTRY_VERIFY_WITH_TIMEOUT(notifyCount() == 2, 3000);
    const int diskId = notifyRecords().last().id;

    // 重新启用内存：立即检查当前样本，按首次提示
    m_env->setMemoryEnabled(true);
    QTRY_VERIFY_WITH_TIMEOUT(notifyCount() == 3, 3000);
    const NotifyRecord memoryRecord = notifyRecords().last();
    QCOMPARE(memoryRecord.summary, QStringLiteral("Memory is running low"));

    // 停用磁盘：关闭活动通知，不影响内存的活动通知
    m_env->setDiskEnabled(false);
    QTRY_VERIFY_WITH_TIMEOUT(closedNotificationIds().contains(diskId), 3000);
    QVERIFY(!closedNotificationIds().contains(memoryRecord.id));

    // 写入若仍在运行必然再次提示的状态（距上次通知 630 秒、2.9% 相对快照 4% 下降 1.1%），
    // 等待一个完整磁盘检查周期（10 秒）确认没有残留检查产生通知
    m_env->setClock(1000);
    writeDiskState(29);
    QTest::qWait(10500);
    QCOMPARE(notifyCount(), 3);

    // 重新启用磁盘：立即检查当前状态，按首次提示
    m_env->setDiskEnabled(true);
    QTRY_VERIFY_WITH_TIMEOUT(notifyCount() == 4, 3000);
}

/*
 * SI-23：插件停用后两个子插件停止并关闭活动通知。
 * 磁盘停用由 CloseNotification 证明；内存停用由 1.5 秒窗口（覆盖 1 秒周期）证明；
 * 插件停用后的完整 10 秒磁盘周期在重复启停用例末尾统一观察。
 */
void TestHealthPlugin::testPluginDeactivate()
{
    startPlugin();
    writeDiskState(kLowBavail);
    triggerDiskCheck();
    QTRY_VERIFY_WITH_TIMEOUT(notifyCount() == 1, 3000);
    const int id = notifyRecords().first().id;

    stopPlugin();
    QTRY_VERIFY_WITH_TIMEOUT(closedNotificationIds().contains(id), 3000);

    // 内存若未停止，会在 1 秒周期内对 150 MiB 首次提示
    writeMemorySample(150, 60);
    QTest::qWait(1500);
    QCOMPARE(notifyCount(), 1);
}

/* SI-24：重复启停不产生重复通知，每次停用关闭对应通知 */
void TestHealthPlugin::testRepeatedActivateDeactivate()
{
    for (int i = 0; i < 3; ++i)
    {
        const int beforeNotify = notifyCount();
        const int beforeClosed = closedNotificationIds().size();

        writeMemorySample(200, 0);
        writeDiskState(kLowBavail);
        startPlugin();

        // 每次激活：内存与磁盘各产生一条通知
        QTRY_VERIFY_WITH_TIMEOUT(notifyCount() == beforeNotify + 2, 3000);
        const QList<NotifyRecord> records = notifyRecords();
        QCOMPARE(records.size(), beforeNotify + 2);
        QStringList summaries;
        for (const NotifyRecord &record : records.mid(beforeNotify))
            summaries.append(record.summary);
        QVERIFY(summaries.contains(QStringLiteral("Memory is running low")));
        QVERIFY(summaries.contains(QStringLiteral("Low Disk Space")));

        // 停用：两条活动通知各关闭一次；等待 2 秒覆盖内存 1 秒周期
        stopPlugin();
        QTRY_VERIFY_WITH_TIMEOUT(closedNotificationIds().size() == beforeClosed + 2, 3000);
        QTest::qWait(2000);
        QCOMPARE(notifyCount(), beforeNotify + 2);
        QCOMPARE(closedNotificationIds().size(), beforeClosed + 2);
    }

    // 磁盘检查间隔为 10 秒：再等一个完整周期，确认停用后没有残留定时检查产生通知
    QTest::qWait(10500);
    QCOMPARE(notifyCount(), 6);
    QCOMPARE(closedNotificationIds().size(), 6);
}

/* 空回调被忽略，插件沿用已有注入实现完成激活 */
void TestHealthPlugin::testEmptyInjectedCallbacksIgnored()
{
    m_health->setMemorySampleReader({});
    m_health->setWallClock({});
    writeMemorySample(40, 0);
    writeDiskState(kLowBavail);

    startPlugin();
    QTest::qWait(200);
    QVERIFY(m_active);
}

QObject *createHealthPluginTest()
{
    return new TestHealthPlugin;
}

#include "test-health-plugin.moc"
