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

#include "plugins/inputdevices/touchscreen/hold/x-test-click-injector.h"

#include <X11/extensions/XTest.h>

#include "lib/base/base.h"

namespace Kiran
{
bool XTestClickInjector::init(Display *display, Window root)
{
    this->display_ = display;
    this->root_ = root;

    int event_base = 0;
    int error_base = 0;
    int major = 0;
    int minor = 0;
    this->available_ = XTestQueryExtension(display, &event_base, &error_base, &major, &minor) != 0;
    if (!this->available_)
    {
        KLOG_WARNING_INPUTDEVICES("XTEST extension is not available.");
    }

    return this->available_;
}

void XTestClickInjector::injectRightClick(int x, int y)
{
    if (!this->available_ || this->display_ == nullptr)
    {
        return;
    }

    Window root_return = None;
    Window child_return = None;
    int root_x = 0;
    int root_y = 0;
    int win_x = 0;
    int win_y = 0;
    unsigned int mask = 0;
    if (XQueryPointer(this->display_, this->root_, &root_return, &child_return,
                      &root_x, &root_y, &win_x, &win_y, &mask))
    {
        // 单指触摸时 X 可能已合成左键，先释放避免左右键组合。
        if ((mask & Button1Mask) != 0)
        {
            XTestFakeButtonEvent(this->display_, 1, False, CurrentTime);
        }
    }

    // 将指针移到触摸位置，确保右键菜单出现在手指处。
    XWarpPointer(this->display_, None, this->root_, 0, 0, 0, 0, x, y);
    XSync(this->display_, False);

    // 注入右键按下和抬起。
    XTestFakeButtonEvent(this->display_, 3, True, CurrentTime);
    XTestFakeButtonEvent(this->display_, 3, False, CurrentTime);
    XFlush(this->display_);
}
}  // namespace Kiran
