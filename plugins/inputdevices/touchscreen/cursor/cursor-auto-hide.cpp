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

#include "plugins/inputdevices/touchscreen/cursor/cursor-auto-hide.h"

#include "lib/base/base.h"

namespace Kiran
{
CursorAutoHide::CursorAutoHide()
{
}

CursorAutoHide::~CursorAutoHide()
{
    this->shutdown();
}

void CursorAutoHide::init(bool auto_hide, bool has_touchscreen, bool monitor_ready, bool has_external_mouse)
{
    this->auto_hide_ = auto_hide;
    this->has_touchscreen_ = has_touchscreen;
    this->monitor_ready_ = monitor_ready;
    this->has_external_mouse_ = has_external_mouse;
    KLOG_DEBUG_INPUTDEVICES("Init cursor auto-hide: auto_hide=%d, has_touchscreen=%d, monitor_ready=%d, has_external_mouse=%d.",
                            auto_hide, has_touchscreen, monitor_ready, has_external_mouse);

    if (!this->cursor_controller_.init())
    {
        KLOG_WARNING_INPUTDEVICES("Failed to initialize XFixes cursor controller, cursor will stay visible.");
    }

    this->updateVisibility();
}

void CursorAutoHide::shutdown()
{
    this->cursor_controller_.setVisible(true);
}

void CursorAutoHide::setAutoHide(bool value)
{
    this->auto_hide_ = value;
    this->updateVisibility();
}

void CursorAutoHide::setHasTouchscreen(bool value)
{
    if (this->has_touchscreen_ == value)
    {
        return;
    }

    this->has_touchscreen_ = value;
    this->updateVisibility();
}

void CursorAutoHide::setExternalMouseState(bool monitor_ready, bool has_external_mouse)
{
    if (this->monitor_ready_ == monitor_ready && this->has_external_mouse_ == has_external_mouse)
    {
        return;
    }

    this->monitor_ready_ = monitor_ready;
    this->has_external_mouse_ = has_external_mouse;
    this->updateVisibility();
}

void CursorAutoHide::updateVisibility()
{
    // 无触摸屏、监控异常或设备状态未知时保持光标可见。
    // 只有触摸屏存在、监控正常且自动隐藏开启时，才按外接鼠标数量决定显隐。
    bool should_show = true;
    if (this->has_touchscreen_ && this->monitor_ready_ && this->auto_hide_)
    {
        should_show = this->has_external_mouse_;
    }

    this->cursor_controller_.setVisible(should_show);
}
}  // namespace Kiran
