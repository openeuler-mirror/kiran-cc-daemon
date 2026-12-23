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

#include <QString>
#include <QtPlugin>

#include <ctime>
#include <functional>

#include "memory/memory-helper.h"

namespace Kiran
{

/** 一次内存采样，info 为采样值，now 为采样时刻（秒） */
struct MemorySample
{
    MemoryInfo info;
    qint64 now = 0;
};

/** 内存采样读取器，测试注入后替代 /proc/meminfo 读取和单调时钟 */
using MemorySampleReader = std::function<bool(MemorySample *sample, QString *error)>;

/** 磁盘监控使用的墙上时钟，测试注入后可推进通知间隔 */
using WallClock = std::function<time_t()>;

/**
 * @brief health 插件的可选测试注入接口
 *
 * 只用于在 activate() 之前注入内存采样和时钟，插件管理器通过 IPlugin 加载，
 * 不感知该接口。未注入或传入空回调时保持当前实现，初始为生产默认实现。
 */
class IHealthTestInterface
{
public:
    virtual ~IHealthTestInterface() = default;

    virtual void setMemorySampleReader(MemorySampleReader reader) = 0;
    virtual void setWallClock(WallClock clock) = 0;
};

}  // namespace Kiran

Q_DECLARE_INTERFACE(Kiran::IHealthTestInterface, "com.kylinsec.Kiran.CCDaemon.HealthTestInterface")
