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

#include "plugins/inputdevices/touchscreen/touchscreen-plugin.h"

#include <gtk3-log-i.h>

#include "lib/base/base.h"

#include "plugins/inputdevices/touchscreen/touchscreen-manager.h"

PLUGIN_EXPORT_FUNC_DEF(TouchscreenPlugin);

namespace Kiran
{
TouchscreenPlugin::TouchscreenPlugin()
{
}

TouchscreenPlugin::~TouchscreenPlugin()
{
}

void TouchscreenPlugin::activate()
{
    KLOG_DEBUG_INPUTDEVICES("Active touchscreen plugin.");
    TouchscreenManager::global_init();
}

void TouchscreenPlugin::deactivate()
{
    KLOG_DEBUG_INPUTDEVICES("Deactive touchscreen plugin.");
    TouchscreenManager::global_deinit();
}
}  // namespace Kiran
