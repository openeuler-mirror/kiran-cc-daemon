/**
 * Copyright (c) 2026 ~ 2027 KylinSec Co., Ltd.
 * kiran-cc-daemon is licensed under Mulan PSL v2.
 * You can use this software according to the terms and conditions of the Mulan PSL v2.
 * You may obtain a copy of Mulan PSL v2 at:
 *          http://license.coscl.org.cn/MulanPSL2
 * THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
 * EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
 * MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
 * See the Mulan PSL v2 for more details.
 *
 * Author:     wangyucheng <wangyucheng@kylinsec.com.cn>
 */

#include "power-profiles-none.h"
#include "lib/base/base.h"
#include "power-i.h"

namespace Kiran
{
PowerProfilesNone::PowerProfilesNone() : PowerProfiles(POWER_PROFILES_BACKEND_NONE)
{
}

void PowerProfilesNone::init()
{
}

bool PowerProfilesNone::switchProfile(int32_t profileMode)
{
    KLOG_ERROR(power) << "Failed to switch power profile to" << profileMode << ": no power profile backend is running.";
    return false;
}

bool PowerProfilesNone::holdProfile(int32_t profileMode, const QString &, uint32_t &cookie)
{
    cookie = 0;
    KLOG_ERROR(power) << "Failed to hold power profile" << profileMode << ": no power profile backend is running.";
    return false;
}

void PowerProfilesNone::releaseProfile(uint32_t cookie)
{
    KLOG_INFO(power) << "No power profile backend is running, ignore cookie" << cookie;
}

int32_t PowerProfilesNone::getActiveProfile()
{
    return POWER_PROFILE_MODE_PERFORMANCE;
}
}  // namespace Kiran
