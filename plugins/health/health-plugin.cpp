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

#include "plugins/health/health-plugin.h"

#include <utility>

#include "lib/base/base.h"
#include "plugins/health/memory/memory-monitor.h"

PLUGIN_EXPORT_FUNC_DEF(HealthPlugin);

namespace
{
constexpr char kMeminfoPath[] = "/proc/meminfo";
} // namespace

namespace Kiran
{
HealthPlugin::HealthPlugin() : memory_sample_reader_(default_memory_sample_reader)
{
}

HealthPlugin::~HealthPlugin()
{
}

void HealthPlugin::activate()
{
    KLOG_DEBUG("Active health plugin.");

    if (this->memory_monitor_)
    {
        return;
    }

    this->memory_monitor_.reset(new MemoryMonitor(this->memory_sample_reader_));
    this->memory_monitor_->start();
}

bool HealthPlugin::default_memory_sample_reader(MemorySample* sample, std::string* error)
{
    if (!read_memory_info(kMeminfoPath, &sample->info, error))
    {
        return false;
    }

    sample->now = g_get_monotonic_time() / G_USEC_PER_SEC;
    return true;
}

void HealthPlugin::set_memory_sample_reader(MemorySampleReader reader)
{
    /* 空回调不生效，保留当前实现 */
    if (!reader)
    {
        return;
    }

    this->memory_sample_reader_ = std::move(reader);
}

void HealthPlugin::deactivate()
{
    KLOG_DEBUG("Deactive health plugin.");

    if (this->memory_monitor_)
    {
        this->memory_monitor_->stop();
        this->memory_monitor_.reset();
    }
}
} // namespace Kiran
