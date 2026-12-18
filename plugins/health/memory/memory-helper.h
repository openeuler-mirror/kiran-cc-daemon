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

#include <stdint.h>

#include <giomm.h>
#include <sigc++/sigc++.h>

#include <string>

namespace Kiran
{

/** memory 子插件配置 */
class MemoryConfig
{
public:
    MemoryConfig();

    sigc::signal<void>& signal_changed() { return this->changed_; }

    bool enabled() const { return this->enabled_; }
    int32_t check_interval_seconds() const { return this->check_interval_seconds_; }
    int64_t min_notify_interval_seconds() const { return this->min_notify_interval_seconds_; }
    uint64_t warning_threshold_bytes() const { return this->warning_threshold_bytes_; }
    uint64_t recover_threshold_bytes() const { return this->recover_threshold_bytes_; }
    uint64_t notify_again_drop_bytes() const { return this->notify_again_drop_bytes_; }

    void update_thresholds(uint64_t total_bytes);

private:
    void init();
    void load();
    void on_settings_changed(const Glib::ustring& key);

private:
    Glib::RefPtr<Gio::Settings> settings_;
    sigc::signal<void> changed_;

    bool enabled_;
    int32_t check_interval_seconds_;
    double warning_percent_;
    uint64_t warning_floor_bytes_;
    double recover_percent_;
    double recover_gap_percent_;
    double notify_again_percent_;
    int64_t min_notify_interval_seconds_;

    /* 按配置和总内存计算的阈值 */
    uint64_t total_memory_bytes_;
    uint64_t warning_threshold_bytes_;
    uint64_t recover_threshold_bytes_;
    uint64_t notify_again_drop_bytes_;
};

/** 一次内存采样结果，单位字节 */
struct MemoryInfo
{
    uint64_t total = 0;     // MemTotal
    uint64_t available = 0; // MemAvailable，老内核上由 MemFree+Buffers+Cached+SReclaimable 估算
    uint64_t swap_total = 0;
    uint64_t swap_free = 0;
};

bool read_memory_info(const std::string& path, MemoryInfo* info, std::string* error = nullptr);

/**
 * @brief 内存不足的判定与提示节流
 *
 * 可用内存低于阈值时提示一次，之后要等可用量再降 2% 且距上次提示满 5 分钟才再提示；
 * 可用量回升到恢复阈值以上才清除状态。
 */
class MemoryPolicy
{
public:
    struct Sample
    {
        uint64_t total = 0;
        uint64_t available = 0;
        int64_t now = 0; // 单调时钟秒数
    };

    struct State
    {
        bool notified = false;
        int64_t last_notify_time = 0;
        uint64_t last_notified_available = 0;
    };

    struct Decision
    {
        bool low = false;
        bool notify = false;
        // 提示成功后用 next 覆盖状态；提示失败时保留原状态，下个周期重试
        State next;
    };

    /** 当前可用内存是否已低于阈值，缓存阈值需先按当前总内存更新 */
    static bool is_low(const Sample& sample, const MemoryConfig& config);

    /** 判定本周期是否需要弹提示，缓存阈值需先按当前总内存更新 */
    static Decision evaluate(const Sample& sample, const MemoryConfig& config, const State& state);
};

} // namespace Kiran
