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

#include <X11/Xlib.h>

namespace Kiran
{
class XTestClickInjector
{
public:
    bool init(Display *display, Window root);
    void injectRightClick(int x, int y);

private:
    Display *display_ = nullptr;
    Window root_ = None;
    bool available_ = false;
};
}  // namespace Kiran
