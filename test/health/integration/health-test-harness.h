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
#include <QString>
#include <QStringList>
#include <QVariant>

#include <ctime>

#include "health-test-interface.h"

class QGSettings;

/** 假通知服务记录的一条通知 */
struct NotifyRecord
{
    int id = 0;
    QString appName;
    QString icon;
    QString summary;
    QString body;
    QStringList actionIds;
    int timeout = 0;
    int urgency = 0;
};

/**
 * @brief health 集成测试环境与辅助接口
 *
 * 路径和私有总线由启动器准备，测试进程通过 QGSettings 读写内存配置，
 * 通过 QtDBus 驱动假通知服务，通过临时文件控制内存样本和 FUSE 空间，
 * 并负责 FUSE 测试挂载的挂载与卸载。
 */
class HealthTestHarness
{
public:
    static HealthTestHarness *instance();

    bool init(QString *error);

    QString pluginPath() const { return m_pluginPath; }
    QString meminfoPath() const { return m_meminfoPath; }
    QString statePathA() const { return m_statePathA; }
    QString statePathB() const { return m_statePathB; }
    QString mountPathA() const { return m_mountPathA; }
    QString mountPathB() const { return m_mountPathB; }
    QString analyzerOutPath() const { return m_analyzerOutPath; }
    QString fuseBinary() const { return m_fuseBinary; }

    void writeMemory(quint64 totalKb, quint64 availableKb, quint64 swapTotalKb, quint64 swapFreeKb, qint64 now);
    bool readMemorySample(Kiran::MemorySample *sample, QString *error);

    void writeDiskState(const QString &path, quint64 blocks, quint64 bavail, quint64 frsize);

    qint64 clock() const { return m_clock; }
    void setClock(qint64 now) { m_clock = now; }

    void resetSettings();
    void setDiskEnabled(bool enabled);
    void setMemoryEnabled(bool enabled);
    void setDiskInt(const QString &key, int value);
    void setDiskDouble(const QString &key, double value);
    void setDiskStringList(const QString &key, const QStringList &value);
    void setMemoryInt(const QString &key, int value);
    void setMemoryDouble(const QString &key, double value);
    QVariant setting(const QString &schema, const QString &key) const;
    QStringList settingKeys(const QString &schema) const;
    void triggerDiskCheck();
    void triggerMemoryCheck();

    bool clearNotifier(QString *error = nullptr);
    bool notifyCount(int *count, QString *error = nullptr) const;
    bool records(QList<NotifyRecord> *records, QString *error = nullptr) const;
    bool closedIds(QList<int> *ids, QString *error = nullptr) const;
    bool setNotifierReject(bool reject, QString *error = nullptr);
    bool emitAction(int id, const QString &action, QString *error = nullptr);
    bool emitActionTwice(int id, const QString &action, QString *error = nullptr);
    bool emitClosed(int id, int reason, QString *error = nullptr);

    void ensureMounted();
    bool unmount(const QString &mountPath, QString *error = nullptr);
    bool mount(const QString &statePath, const QString &mountPath);
    bool isMounted(const QString &mountPath) const;

private:
    HealthTestHarness() = default;

    bool invokeNotifier(const QString &method, const QVariantList &arguments = QVariantList(),
                        QVariant *result = nullptr, QString *error = nullptr) const;
    QGSettings *settingsFor(const QString &schema) const;
    bool waitForMountState(const QString &mountPath, bool mounted, int timeoutMs);

    QString m_pluginPath;
    QString m_meminfoPath;
    QString m_statePathA;
    QString m_statePathB;
    QString m_mountPathA;
    QString m_mountPathB;
    QString m_analyzerOutPath;
    QString m_fuseBinary;

    QGSettings *m_diskSettings = nullptr;
    QGSettings *m_memorySettings = nullptr;
    qint64 m_clock = 0;
};
