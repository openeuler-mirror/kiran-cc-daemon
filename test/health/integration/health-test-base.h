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

#pragma once

#include <QList>
#include <QObject>
#include <QString>

#include "health-test-harness.h"

class QPluginLoader;

namespace Kiran
{
class IPlugin;
class IHealthTestInterface;
}  // namespace Kiran

namespace HealthTestData
{
inline constexpr quint64 kTotalKb = 2097152ULL;  // 2 GiB
inline constexpr quint64 kTotalMiB = 2048;
inline constexpr quint64 kBlocks = 1000;
inline constexpr quint64 kFrsize = 4096;
inline constexpr quint64 kHighBavail = 100;  // 10%
inline constexpr quint64 kLowBavail = 40;    // 4%
}  // namespace HealthTestData

/**
 * @brief 三个集成测试套件的公共测试基类
 *
 * 提供套件/用例生命周期、插件加载与注入、样本与状态写入、检查触发、
 * 通知查询与 action/closed 注入等辅助函数；各套件只声明自己的测试槽。
 */
class HealthTestBase : public QObject
{
protected:
    HealthTestBase() = default;

    void setUpSuite();
    void resetTestState();
    void cleanUpTest();

    void startPlugin();
    void stopPlugin();

    void writeMemorySample(quint64 availableMiB, qint64 now);
    void writeMemoryTotalAndAvailable(quint64 totalMiB, quint64 availableMiB, qint64 now);
    void writeMeminfoContent(const QByteArray &content, qint64 now);
    void writeDiskState(quint64 bavail);
    void writeDiskStateFor(const QString &statePath, quint64 blocks, quint64 bavail, quint64 frsize);

    void triggerDiskCheck();
    void triggerMemoryCheck();
    void closeNotification(int id);
    void emitActionAndClose(int id, const QString &action);
    bool emitActionOnly(int id, const QString &action);

    int notifyCount();
    QList<NotifyRecord> notifyRecords();
    QList<int> closedNotificationIds();
    bool readAnalyzerArgument(QString *argument) const;

    HealthTestHarness *m_env = nullptr;
    QPluginLoader *m_loader = nullptr;
    QObject *m_object = nullptr;
    Kiran::IPlugin *m_plugin = nullptr;
    Kiran::IHealthTestInterface *m_health = nullptr;
    bool m_active = false;
};
