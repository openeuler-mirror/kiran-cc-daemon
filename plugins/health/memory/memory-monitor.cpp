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

#include "plugins/health/memory/memory-monitor.h"

#include <glib/gi18n.h>
#include <libnotify/notify.h>

#include <utility>

#include "lib/base/base.h"

namespace Kiran
{

namespace
{
constexpr char kNotifyAppName[] = "kiran-cc-daemon";
constexpr char kNotifyIcon[] = "dialog-warning";
constexpr int kNotifyTimeoutMs = 15000;
constexpr int64_t kFailureLogInterval = 60;

std::string format_size(uint64_t bytes)
{
    constexpr double kKib = 1024.0;
    constexpr double kMib = kKib * 1024.0;
    constexpr double kGib = kMib * 1024.0;

    if (bytes >= static_cast<uint64_t>(kGib))
    {
        return fmt::format("{:.1f} GiB", static_cast<double>(bytes) / kGib);
    }
    if (bytes >= static_cast<uint64_t>(kMib))
    {
        return fmt::format("{:.1f} MiB", static_cast<double>(bytes) / kMib);
    }
    return fmt::format("{:.1f} KiB", static_cast<double>(bytes) / kKib);
}
} // namespace

MemoryMonitor::MemoryMonitor(MemorySampleReader reader)
    : notification_(nullptr),
      reader_(std::move(reader)),
      running_(false),
      start_time_us_(g_get_monotonic_time()),
      last_failure_log_time_(0)
{
    this->config_connection_ = this->config_.signal_changed().connect(
        sigc::mem_fun(this, &MemoryMonitor::on_config_changed));
}

MemoryMonitor::~MemoryMonitor()
{
    this->config_connection_.disconnect();
    this->timer_connection_.disconnect();
    this->close_notification();
}

void MemoryMonitor::start()
{
    if (this->running_)
    {
        return;
    }

    this->running_ = true;
    KLOG_INFO("memory-monitor: start monitor");
    this->apply_enabled_state();
}

void MemoryMonitor::stop()
{
    if (!this->running_)
    {
        return;
    }

    this->running_ = false;
    this->timer_connection_.disconnect();
    this->close_notification();
    this->reset_state();
    KLOG_INFO("memory-monitor: stop monitor");
}

void MemoryMonitor::apply_enabled_state()
{
    if (this->is_monitoring())
    {
        this->restart_timer();
        this->check_memory();
    }
    else
    {
        this->timer_connection_.disconnect();
        this->close_notification();
        this->reset_state();
    }
}

bool MemoryMonitor::is_monitoring() const
{
    return this->running_ && this->config_.enabled();
}

void MemoryMonitor::restart_timer()
{
    this->timer_connection_.disconnect();
    this->timer_connection_ = Glib::signal_timeout().connect(sigc::mem_fun(this, &MemoryMonitor::on_timer_tick),
                                                              this->config_.check_interval_seconds() * 1000);
}

void MemoryMonitor::reset_state()
{
    this->state_ = MemoryPolicy::State();
}

void MemoryMonitor::close_notification()
{
    if (!this->notification_)
    {
        return;
    }

    GError* error = nullptr;
    if (!notify_notification_close(this->notification_, &error))
    {
        KLOG_DEBUG("memory-monitor: failed to close notification: %s",
                   error != nullptr ? error->message : "unknown error");
        g_clear_error(&error);
    }
    g_object_unref(this->notification_);
    this->notification_ = nullptr;
}

bool MemoryMonitor::on_timer_tick()
{
    this->check_memory();
    return true;
}

void MemoryMonitor::on_config_changed()
{
    if (this->running_)
    {
        this->apply_enabled_state();
    }
}

void MemoryMonitor::check_memory()
{
    if (!this->is_monitoring())
    {
        this->reset_state();
        return;
    }

    MemorySample sample;
    std::string error;
    if (!this->reader_(&sample, &error))
    {
        KLOG_WARNING("memory-monitor: failed to read memory sample: %s", error.c_str());
        return;
    }

    this->config_.update_thresholds(sample.info.total);

    MemoryPolicy::Sample policy_sample;
    policy_sample.total = sample.info.total;
    policy_sample.available = sample.info.available;
    policy_sample.now = sample.now;

    const MemoryPolicy::Decision decision = MemoryPolicy::evaluate(policy_sample, this->config_, this->state_);
    if (decision.notify)
    {
        // 提示失败时不提交状态，下一周期重试
        if (this->notify_memory_low(sample.info.available))
        {
            this->state_ = decision.next;
        }
    }
    else
    {
        this->state_ = decision.next;
    }
}

bool MemoryMonitor::ensure_notify_init()
{
    if (notify_is_initted())
    {
        return true;
    }

    if (!notify_init(kNotifyAppName))
    {
        KLOG_WARNING("memory-monitor: libnotify init failed");
        return false;
    }
    return true;
}

bool MemoryMonitor::notify_memory_low(uint64_t available)
{
    if (!this->ensure_notify_init())
    {
        return false;
    }

    this->close_notification();

    const std::string title = _("Memory is running low");
    const std::string body = fmt::format(
        _("Only {0} of memory is available. Save your work and close applications that are not in use."),
        format_size(available));

    this->notification_ = notify_notification_new(title.c_str(), body.c_str(), kNotifyIcon);
    if (!this->notification_)
    {
        KLOG_WARNING("memory-monitor: failed to create notification");
        return false;
    }

    notify_notification_set_urgency(this->notification_, NOTIFY_URGENCY_NORMAL);
    notify_notification_set_timeout(this->notification_, kNotifyTimeoutMs);

    GError* error = nullptr;
    if (!notify_notification_show(this->notification_, &error))
    {
        const std::string reason = error != nullptr ? error->message : "unknown error";
        g_clear_error(&error);

        const int64_t now = this->current_seconds();
        if (this->last_failure_log_time_ == 0 || now - this->last_failure_log_time_ >= kFailureLogInterval)
        {
            KLOG_WARNING("memory-monitor: failed to show low memory notification: %s", reason.c_str());
            this->last_failure_log_time_ = now;
        }
        return false;
    }

    KLOG_INFO("memory-monitor: notification shown, available=%llu",
              static_cast<unsigned long long>(available));
    return true;
}

int64_t MemoryMonitor::current_seconds() const
{
    return (g_get_monotonic_time() - this->start_time_us_) / 1000000;
}

} // namespace Kiran
