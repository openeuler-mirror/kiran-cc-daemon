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

#include "health-plugin.h"

#include <QTranslator>

#include <chrono>
#include <ctime>
#include <utility>

#include "config.h"
#include "disk/disk-space-manager.h"
#include "lib/base/misc-utils.h"
#include "memory/memory-monitor.h"

namespace Kiran
{
HealthPlugin::HealthPlugin()
{
    m_memorySampleReader = defaultMemorySampleReader;
    m_wallClock = defaultWallClock;
}

bool HealthPlugin::defaultMemorySampleReader(MemorySample* sample, QString* error)
{
    if (!readMemoryInfo(QStringLiteral("/proc/meminfo"), &sample->info, error))
        return false;

    const auto now = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::steady_clock::now().time_since_epoch());
    sample->now = now.count();
    return true;
}

time_t HealthPlugin::defaultWallClock()
{
    return std::time(nullptr);
}

void HealthPlugin::activate()
{
    m_translator = MiscUtils::installTranslator(QString("%1-%2").arg(PROJECT_NAME).arg("health"));

    m_diskManager = new DiskSpaceManager(m_wallClock, this);
    m_memoryMonitor = new MemoryMonitor(m_memorySampleReader, this);
    m_diskManager->start();
    m_memoryMonitor->start();
}

void HealthPlugin::setMemorySampleReader(MemorySampleReader reader)
{
    /* 空回调不生效，保留当前实现 */
    if (!reader)
        return;

    m_memorySampleReader = std::move(reader);
}

void HealthPlugin::setWallClock(WallClock clock)
{
    if (!clock)
        return;

    m_wallClock = std::move(clock);
}

void HealthPlugin::deactivate()
{
    if (m_memoryMonitor)
    {
        m_memoryMonitor->stop();
        delete m_memoryMonitor;
        m_memoryMonitor = nullptr;
    }

    if (m_diskManager)
    {
        m_diskManager->stop();
        delete m_diskManager;
        m_diskManager = nullptr;
    }

    MiscUtils::removeTranslator(m_translator);
    m_translator = nullptr;
}
}  // namespace Kiran
