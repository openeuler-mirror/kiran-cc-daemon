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

#include <QElapsedTimer>
#include <QObject>
#include <QString>

#include "health-test-interface.h"
#include "memory-helper.h"

class QTimer;

namespace Kiran
{
class DesktopNotifier;

/**
 * @brief 内存监控主对象
 *
 * 结构对应磁盘空间插件的 DiskSpaceManager：QTimer 周期采样、
 * 判定交给 MemoryPolicy，需要提示时交给 DesktopNotifier。
 */
class MemoryMonitor : public QObject
{
    Q_OBJECT

public:
    explicit MemoryMonitor(MemorySampleReader reader, QObject *parent = nullptr);
    ~MemoryMonitor() override;

    /** 激活监控；是否开始采样由 GSettings 的 enabled 决定 */
    void start();
    /** 停止采样并清除通知状态 */
    void stop();

private slots:
    void onTimerTick();
    void onConfigChanged();

private:
    void applyEnabledState();
    bool isMonitoring() const;
    void restartTimer();
    void checkMemory();
    bool notifyMemoryLow(quint64 available);
    void resetState();

private:
    QTimer *m_timer = nullptr;
    DesktopNotifier *m_notifier = nullptr;
    MemorySampleReader m_reader;

    MemoryConfig m_config;
    MemoryPolicy::State m_state;

    bool m_running = false;
    qint64 m_lastFailureLogTime = 0;

    QElapsedTimer m_clock;
};

}  // namespace Kiran
