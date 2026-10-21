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
 * Author:     yuanxing@kylinsec.com.cn
 */

#pragma once

#include "lib/base/base.h"

#include "plugins/inputdevices/touchscreen/cursor/xfixes-cursor-controller.h"

namespace Kiran
{
/**
 * 光标自动隐藏功能。
 *
 * 只负责 XFixes 光标显隐策略；触摸屏状态、外接鼠标状态及配置
 * 均由 TouchscreenManager 统一维护并下发。
 */
class CursorAutoHide
{
public:
    CursorAutoHide();
    ~CursorAutoHide();

    void init(bool auto_hide, bool has_touchscreen, bool monitor_ready, bool has_external_mouse);
    void shutdown();

    void setAutoHide(bool value);
    void setHasTouchscreen(bool value);
    void setExternalMouseState(bool monitor_ready, bool has_external_mouse);

private:
    void updateVisibility();

private:
    XFixesCursorController cursor_controller_;

    // 已应用的运行态开关，不是持久化配置。
    bool auto_hide_ = false;
    bool monitor_ready_ = false;
    bool has_touchscreen_ = false;
    bool has_external_mouse_ = false;
};
}  // namespace Kiran
