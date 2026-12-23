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
#include <QPluginLoader>
#include <QtTest>

#include "health-test-interface.h"
#include "plugin-i.h"

namespace
{
QPluginLoader *g_loader = nullptr;
QObject *g_object = nullptr;
Kiran::IPlugin *g_plugin = nullptr;
Kiran::IHealthTestInterface *g_health = nullptr;
bool g_ready = false;
}  // namespace

void HealthTestBase::setUpSuite()
{
    m_env = HealthTestHarness::instance();
    if (!g_ready)
    {
        QString error;
        if (!m_env->init(&error))
        {
            QTest::qFail(qPrintable(error), __FILE__, __LINE__);
            return;
        }
        if (!m_env->clearNotifier(&error) || !m_env->setNotifierReject(false, &error))
        {
            QTest::qFail(qPrintable(error), __FILE__, __LINE__);
            return;
        }

        g_loader = new QPluginLoader(m_env->pluginPath());
        if (!g_loader->load())
        {
            QTest::qFail(qPrintable(g_loader->errorString()), __FILE__, __LINE__);
            return;
        }
        g_object = g_loader->instance();
        g_plugin = qobject_cast<Kiran::IPlugin *>(g_object);
        g_health = qobject_cast<Kiran::IHealthTestInterface *>(g_object);
        if (g_object == nullptr || g_plugin == nullptr || g_health == nullptr)
        {
            QTest::qFail("failed to load health plugin interfaces", __FILE__, __LINE__);
            return;
        }

        g_health->setMemorySampleReader(
            [](Kiran::MemorySample *sample, QString *sampleError)
            {
                return HealthTestHarness::instance()->readMemorySample(sample, sampleError);
            });
        g_health->setWallClock([]() { return static_cast<time_t>(HealthTestHarness::instance()->clock()); });
        g_ready = true;
    }

    m_loader = g_loader;
    m_object = g_object;
    m_plugin = g_plugin;
    m_health = g_health;
}

void HealthTestBase::resetTestState()
{
    stopPlugin();
    if (m_env == nullptr)
    {
        QTest::qFail("health test environment is not initialized", __FILE__, __LINE__);
        return;
    }

    QString error;
    m_env->resetSettings();
    m_env->setMemoryInt(QStringLiteral("check-interval-seconds"), 1);
    m_env->setDiskInt(QStringLiteral("check-interval-seconds"), 10);
    m_env->setDiskDouble(QStringLiteral("free-percent-notify"), 0.05);
    m_env->setDiskDouble(QStringLiteral("free-percent-notify-again"), 0.01);
    m_env->setDiskInt(QStringLiteral("free-size-gb-no-notify"), 2);
    m_env->setDiskInt(QStringLiteral("min-notify-period"), 10);
    m_env->setDiskEnabled(true);
    m_env->setMemoryEnabled(true);

    m_env->writeMemory(HealthTestData::kTotalKb, 300ULL * 1024ULL, 0, 0, 0);
    m_env->writeDiskState(m_env->statePathA(), HealthTestData::kBlocks, HealthTestData::kHighBavail,
                          HealthTestData::kFrsize);
    m_env->writeDiskState(m_env->statePathB(), HealthTestData::kBlocks, HealthTestData::kHighBavail,
                          HealthTestData::kFrsize);

    if (!m_env->clearNotifier(&error) || !m_env->setNotifierReject(false, &error))
    {
        QTest::qFail(qPrintable(error), __FILE__, __LINE__);
        return;
    }
    m_env->ensureMounted();
    QTest::qWait(200);
}

void HealthTestBase::cleanUpTest()
{
    stopPlugin();
}

void HealthTestBase::startPlugin()
{
    if (m_plugin == nullptr)
    {
        QTest::qFail("health plugin is not loaded", __FILE__, __LINE__);
        return;
    }
    QVERIFY(!m_active);
    m_plugin->activate();
    m_active = true;
    QTest::qWait(300);
}

void HealthTestBase::stopPlugin()
{
    if (!m_active)
        return;
    m_plugin->deactivate();
    m_active = false;
    QTest::qWait(100);
}

void HealthTestBase::writeMemorySample(quint64 availableMiB, qint64 now)
{
    m_env->writeMemory(HealthTestData::kTotalKb, availableMiB * 1024ULL, 0, 0, now);
}

void HealthTestBase::writeMemoryTotalAndAvailable(quint64 totalMiB, quint64 availableMiB, qint64 now)
{
    m_env->writeMemory(totalMiB * 1024ULL, availableMiB * 1024ULL, 0, 0, now);
}

void HealthTestBase::writeMeminfoContent(const QByteArray &content, qint64 now)
{
    m_env->setClock(now);
    QFile file(m_env->meminfoPath());
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    file.write(content);
    file.flush();
}

void HealthTestBase::writeDiskState(quint64 bavail)
{
    writeDiskStateFor(m_env->statePathA(), HealthTestData::kBlocks, bavail, HealthTestData::kFrsize);
}

void HealthTestBase::writeDiskStateFor(const QString &statePath, quint64 blocks, quint64 bavail, quint64 frsize)
{
    m_env->writeDiskState(statePath, blocks, bavail, frsize);
}

void HealthTestBase::triggerDiskCheck()
{
    m_env->triggerDiskCheck();
    QTest::qWait(300);
}

void HealthTestBase::triggerMemoryCheck()
{
    m_env->triggerMemoryCheck();
    QTest::qWait(300);
}

void HealthTestBase::closeNotification(int id)
{
    QString error;
    QVERIFY2(m_env->emitClosed(id, 1, &error), qPrintable(error));
    QTest::qWait(200);
}

bool HealthTestBase::emitActionOnly(int id, const QString &action)
{
    QString error;
    if (!m_env->emitAction(id, action, &error))
    {
        QTest::qFail(qPrintable(error), __FILE__, __LINE__);
        return false;
    }
    return true;
}

void HealthTestBase::emitActionAndClose(int id, const QString &action)
{
    QString error;
    QVERIFY2(m_env->emitAction(id, action, &error), qPrintable(error));
    // 真实通知守护进程在 action 回调之后关闭通知；留出间隔以覆盖“先处理 action、后收到 closed”的时序
    QTest::qWait(150);
    QVERIFY2(m_env->emitClosed(id, 1, &error), qPrintable(error));
    QTest::qWait(200);
}

int HealthTestBase::notifyCount()
{
    int count = 0;
    QString error;
    if (!m_env->notifyCount(&count, &error))
    {
        QTest::qFail(qPrintable(error), __FILE__, __LINE__);
        return -1;
    }
    return count;
}

QList<NotifyRecord> HealthTestBase::notifyRecords()
{
    QList<NotifyRecord> records;
    QString error;
    if (!m_env->records(&records, &error))
        QTest::qFail(qPrintable(error), __FILE__, __LINE__);
    return records;
}

QList<int> HealthTestBase::closedNotificationIds()
{
    QList<int> ids;
    QString error;
    if (!m_env->closedIds(&ids, &error))
        QTest::qFail(qPrintable(error), __FILE__, __LINE__);
    return ids;
}

bool HealthTestBase::readAnalyzerArgument(QString *argument) const
{
    QFile file(m_env->analyzerOutPath());
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return false;
    const QString text = QString::fromUtf8(file.readAll()).trimmed();
    if (text.isEmpty())
        return false;
    *argument = text;
    return true;
}
