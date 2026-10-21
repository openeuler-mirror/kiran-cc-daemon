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

#include "plugins/inputdevices/touchscreen/cursor/xfixes-cursor-controller.h"

#include <X11/extensions/Xfixes.h>

#include "lib/base/base.h"

namespace Kiran
{
XFixesCursorController::XFixesCursorController()
{
}

XFixesCursorController::~XFixesCursorController()
{
    if (this->initialized_)
    {
        this->setVisible(true);
    }

    if (this->display_ != nullptr)
    {
        XCloseDisplay(this->display_);
        this->display_ = nullptr;
    }
}

bool XFixesCursorController::init()
{
    // 使用独立 X connection，XFixes 隐藏计数按 client/screen 维护，连接关闭会自动清理。
    RETURN_VAL_IF_TRUE(this->initialized_, true);

    this->display_ = XOpenDisplay(nullptr);
    if (this->display_ == nullptr)
    {
        KLOG_WARNING_INPUTDEVICES("Failed to open X display for cursor control.");
        return false;
    }

    int event_base = 0;
    int error_base = 0;
    if (!XFixesQueryExtension(this->display_, &event_base, &error_base))
    {
        KLOG_WARNING_INPUTDEVICES("XFixes extension is not available.");
        XCloseDisplay(this->display_);
        this->display_ = nullptr;
        return false;
    }

    this->xfixes_available_ = true;
    this->root_ = DefaultRootWindow(this->display_);
    this->visible_ = true;
    XFixesShowCursor(this->display_, this->root_);
    XSync(this->display_, False);
    this->initialized_ = true;

    KLOG_DEBUG_INPUTDEVICES("XFixes cursor controller initialized, root: 0x%lx.", this->root_);
    return true;
}

void XFixesCursorController::setVisible(bool visible)
{
    // 只在状态变化时调用，保证 hide/show 成对；单 X screen 下 root 覆盖复制屏和扩展屏。
    if (!this->initialized_ || !this->xfixes_available_ || visible == this->visible_)
    {
        return;
    }

    if (visible)
    {
        XFixesShowCursor(this->display_, this->root_);
    }
    else
    {
        XFixesHideCursor(this->display_, this->root_);
    }

    XSync(this->display_, False);
    this->visible_ = visible;
    KLOG_DEBUG_INPUTDEVICES("Cursor visibility changed to %s.", visible ? "visible" : "hidden");
}
}  // namespace Kiran

