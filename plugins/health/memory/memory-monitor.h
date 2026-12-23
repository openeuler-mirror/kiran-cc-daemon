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

#include "plugins/health/health-test-interface.h"
#include "plugins/health/memory/memory-helper.h"

struct _NotifyNotification;
typedef struct _NotifyNotification NotifyNotification;

namespace Kiran
{
/**
 * @brief 内存监控主对象
 *
 * MemoryConfig 读取配置并发出变化信号，Glib 定时器周期采样，判定交给 MemoryPolicy，
 * 需要提示时通过 libnotify 向桌面会话发送通知。
 */
class MemoryMonitor
{
public:
    explicit MemoryMonitor(MemorySampleReader reader);
    virtual ~MemoryMonitor();

    /** 启动监控；是否开始采样由配置的 enabled 决定 */
    void start();
    /** 停止采样、关闭通知并清除判定状态 */
    void stop();

private:
    void apply_enabled_state();
    bool is_monitoring() const;
    void restart_timer();
    void reset_state();
    void close_notification();
    void check_memory();
    bool notify_memory_low(uint64_t available);
    bool ensure_notify_init();
    int64_t current_seconds() const;

    bool on_timer_tick();
    void on_config_changed();

private:
    MemoryConfig config_;
    sigc::connection timer_connection_;
    sigc::connection config_connection_;
    NotifyNotification* notification_;
    MemorySampleReader reader_;

    MemoryPolicy::State state_;

    bool running_;
    int64_t start_time_us_;
    int64_t last_failure_log_time_;
};
} // namespace Kiran
