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

#include "plugins/health/memory/memory-helper.h"

#include <errno.h>
#include <stdlib.h>

#include <algorithm>
#include <map>

#include "lib/base/base.h"

namespace
{
constexpr char kSchemaId[] = "com.kylinsec.kiran.health.memory";
constexpr bool kDefaultEnabled = true;
constexpr int32_t kDefaultCheckIntervalSeconds = 5;
constexpr double kDefaultWarningPercent = 0.10;
constexpr int32_t kDefaultWarningMb = 200;
constexpr double kDefaultRecoverPercent = 0.15;
constexpr double kDefaultNotifyAgainPercent = 0.02;
constexpr int32_t kDefaultMinNotifyMinutes = 5;
constexpr int32_t kMinCheckIntervalSeconds = 1;
constexpr int32_t kMaxCheckIntervalSeconds = 3600;
constexpr int32_t kMinNotifyPeriodMinutes = 1;
constexpr int32_t kMaxNotifyPeriodMinutes = 10080;
constexpr int32_t kMaxWarningMb = 1048576;
constexpr uint64_t kKbToBytes = 1024ULL;
constexpr uint64_t kMiB = 1024ULL * 1024ULL;
constexpr int64_t kSecondsPerMinute = 60;

std::string trim(const std::string& text)
{
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos)
    {
        return std::string();
    }
    const auto last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

bool parse_uint64(const std::string& text, uint64_t* value)
{
    if (text.empty())
    {
        return false;
    }

    errno = 0;
    char* end = nullptr;
    const unsigned long long parsed = strtoull(text.c_str(), &end, 10);
    if (errno != 0 || end == text.c_str() || *end != '\0')
    {
        return false;
    }

    *value = static_cast<uint64_t>(parsed);
    return true;
}

uint64_t value_of(const std::map<std::string, uint64_t>& values, const std::string& key)
{
    auto iter = values.find(key);
    return iter != values.end() ? iter->second : 0;
}
} // namespace

namespace Kiran
{

MemoryConfig::MemoryConfig()
{
    this->settings_ = Gio::Settings::create(kSchemaId);
    this->settings_->signal_changed().connect(sigc::mem_fun(this, &MemoryConfig::on_settings_changed));
    this->init();
    this->load();
}

void MemoryConfig::init()
{
    this->enabled_ = kDefaultEnabled;
    this->check_interval_seconds_ = kDefaultCheckIntervalSeconds;
    this->warning_percent_ = kDefaultWarningPercent;
    this->warning_floor_bytes_ = static_cast<uint64_t>(kDefaultWarningMb) * kMiB;
    this->recover_percent_ = kDefaultRecoverPercent;
    this->recover_gap_percent_ = kDefaultRecoverPercent - kDefaultWarningPercent;
    this->notify_again_percent_ = kDefaultNotifyAgainPercent;
    this->min_notify_interval_seconds_ = static_cast<int64_t>(kDefaultMinNotifyMinutes) * kSecondsPerMinute;
    this->total_memory_bytes_ = 0;
    this->warning_threshold_bytes_ = 0;
    this->recover_threshold_bytes_ = 0;
    this->notify_again_drop_bytes_ = 0;
}

void MemoryConfig::load()
{
    auto read_percent = [this](const char* key, double fallback) -> double
    {
        const double percent = this->settings_->get_double(key);
        if (percent <= 0.0 || percent >= 1.0)
        {
            KLOG_WARNING("memory-monitor: invalid %s: %.3f, fallback %.3f", key, percent, fallback);
            return fallback;
        }
        return percent;
    };

    auto read_int = [this](const char* key, int fallback, int min, int max) -> int
    {
        const int number = this->settings_->get_int(key);
        if (number < min || number > max)
        {
            KLOG_WARNING("memory-monitor: invalid %s: %d, fallback %d", key, number, fallback);
            return fallback;
        }
        return number;
    };

    this->enabled_ = this->settings_->get_boolean("enabled");

    this->warning_percent_ = read_percent("warning-percent", kDefaultWarningPercent);
    this->recover_percent_ = read_percent("recover-percent", kDefaultRecoverPercent);
    this->notify_again_percent_ = read_percent("notify-again-percent", kDefaultNotifyAgainPercent);

    const int warning_mb = read_int("warning-mb", kDefaultWarningMb, 0, kMaxWarningMb);
    this->warning_floor_bytes_ = static_cast<uint64_t>(warning_mb) * kMiB;

    const int min_notify_minutes = read_int("min-notify-period", kDefaultMinNotifyMinutes,
                                            kMinNotifyPeriodMinutes, kMaxNotifyPeriodMinutes);
    this->min_notify_interval_seconds_ = static_cast<int64_t>(min_notify_minutes) * kSecondsPerMinute;

    if (this->recover_percent_ <= this->warning_percent_)
    {
        this->recover_percent_ = this->warning_percent_ + (kDefaultRecoverPercent - kDefaultWarningPercent);
        if (this->recover_percent_ >= 1.0)
        {
            this->warning_percent_ = kDefaultWarningPercent;
            this->recover_percent_ = kDefaultRecoverPercent;
        }
        KLOG_WARNING("memory-monitor: recover-percent must be greater than warning-percent, fallback %.3f %.3f",
                     this->warning_percent_,
                     this->recover_percent_);
    }
    this->recover_gap_percent_ = this->recover_percent_ - this->warning_percent_;
    this->total_memory_bytes_ = 0;

    this->check_interval_seconds_ = read_int("check-interval-seconds", kDefaultCheckIntervalSeconds,
                                              kMinCheckIntervalSeconds, kMaxCheckIntervalSeconds);

    KLOG_INFO("memory-monitor: settings reloaded, warning=%.3f warning-floor=%llu recover=%.3f interval=%d enabled=%d",
              this->warning_percent_,
              static_cast<unsigned long long>(this->warning_floor_bytes_),
              this->recover_percent_,
              this->check_interval_seconds_,
              this->enabled_ ? 1 : 0);
}

void MemoryConfig::on_settings_changed(const Glib::ustring& key)
{
    KLOG_INFO("memory-monitor: settings changed: %s", key.c_str());
    this->load();
    this->changed_.emit();
}

void MemoryConfig::update_thresholds(uint64_t total_bytes)
{
    if (this->total_memory_bytes_ == total_bytes)
    {
        return;
    }

    const double total = static_cast<double>(total_bytes);
    this->total_memory_bytes_ = total_bytes;
    this->warning_threshold_bytes_ = std::max(static_cast<uint64_t>(total * this->warning_percent_),
                                               this->warning_floor_bytes_);
    this->recover_threshold_bytes_ = this->warning_threshold_bytes_ +
                                     static_cast<uint64_t>(total * this->recover_gap_percent_);
    this->notify_again_drop_bytes_ = static_cast<uint64_t>(total * this->notify_again_percent_);
}

bool MemoryPolicy::is_low(const Sample& sample, const MemoryConfig& config)
{
    if (sample.total == 0)
    {
        return false;
    }
    return sample.available <= config.warning_threshold_bytes();
}

MemoryPolicy::Decision MemoryPolicy::evaluate(const Sample& sample, const MemoryConfig& config, const State& state)
{
    Decision decision;
    decision.next = state;
    decision.low = is_low(sample, config);

    if (!decision.low)
    {
        // 只有回升过恢复线才清除状态，避免在阈值附近反复提示
        if (sample.available > config.recover_threshold_bytes())
        {
            decision.next = State();
        }
        return decision;
    }

    const bool first_time = !state.notified;
    bool notify_again = false;
    if (!first_time)
    {
        const uint64_t drop = state.last_notified_available > sample.available
                                  ? state.last_notified_available - sample.available
                                  : 0;
        const int64_t elapsed = sample.now - state.last_notify_time;
        notify_again = (drop >= config.notify_again_drop_bytes()) &&
                       (elapsed >= config.min_notify_interval_seconds());
    }

    decision.notify = first_time || notify_again;
    decision.next.notified = true;
    if (decision.notify)
    {
        decision.next.last_notify_time = sample.now;
        decision.next.last_notified_available = sample.available;
    }

    return decision;
}

bool read_memory_info(const std::string& path, MemoryInfo* info, std::string* error)
{
    std::string content;
    try
    {
        content = Glib::file_get_contents(path);
    }
    catch (const Glib::Error& e)
    {
        if (error)
        {
            *error = e.what();
        }
        return false;
    }

    std::map<std::string, uint64_t> values;
    std::string::size_type line_start = 0;
    while (line_start < content.size())
    {
        auto line_end = content.find('\n', line_start);
        if (line_end == std::string::npos)
        {
            line_end = content.size();
        }

        const std::string line = content.substr(line_start, line_end - line_start);
        line_start = line_end + 1;

        const auto colon = line.find(':');
        if (colon == std::string::npos || colon == 0)
        {
            continue;
        }

        const std::string key = trim(line.substr(0, colon));
        std::string value_text = trim(line.substr(colon + 1));
        const auto value_end = value_text.find_first_of(" \t\r\n");
        if (value_end != std::string::npos)
        {
            value_text = value_text.substr(0, value_end);
        }

        uint64_t value = 0;
        if (parse_uint64(value_text, &value))
        {
            values[key] = value;
        }
    }

    const uint64_t mem_total = value_of(values, "MemTotal");
    if (mem_total == 0)
    {
        if (error)
        {
            *error = "MemTotal is missing in meminfo";
        }
        return false;
    }

    uint64_t mem_available = 0;
    const auto available_iter = values.find("MemAvailable");
    if (available_iter == values.end())
    {
        // MemAvailable 自 3.14 起提供，缺失时按 MemFree + 可回收缓存估算
        mem_available = value_of(values, "MemFree") +
                        value_of(values, "Buffers") +
                        value_of(values, "Cached") +
                        value_of(values, "SReclaimable");
    }
    else
    {
        mem_available = available_iter->second;
    }

    info->total = mem_total * kKbToBytes;
    info->available = std::min(mem_available, mem_total) * kKbToBytes;
    info->swap_total = value_of(values, "SwapTotal") * kKbToBytes;
    info->swap_free = value_of(values, "SwapFree") * kKbToBytes;
    return true;
}

} // namespace Kiran
