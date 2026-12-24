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

#include "plugins/power/wrapper/power-profiles-none.h"
#include "power-i.h"

namespace Kiran
{
PowerProfilesNone::PowerProfilesNone() : PowerProfiles(POWER_PROFILES_BACKEND_NONE)
{
}

void PowerProfilesNone::init()
{
}

bool PowerProfilesNone::switch_profile(int32_t profile_mode)
{
    KLOG_ERROR("Failed to switch power profile to %d: no power profile backend is running.", profile_mode);
    return false;
}

bool PowerProfilesNone::hold_profile(int32_t profile_mode, const std::string &, uint32_t &cookie)
{
    cookie = 0;
    KLOG_ERROR("Failed to hold power profile %d: no power profile backend is running.", profile_mode);
    return false;
}

void PowerProfilesNone::release_profile(uint32_t cookie)
{
    KLOG_INFO("No power profile backend is running, ignore cookie %u.", cookie);
}

int32_t PowerProfilesNone::get_active_profile()
{
    return POWER_PROFILE_MODE_PERFORMANCE;
}
}  // namespace Kiran
