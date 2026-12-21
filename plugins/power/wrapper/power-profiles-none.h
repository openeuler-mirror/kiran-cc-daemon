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

#pragma once

#include "plugins/power/wrapper/power-profiles.h"

namespace Kiran
{
class PowerProfilesNone : public PowerProfiles
{
public:
    PowerProfilesNone();
    virtual ~PowerProfilesNone() { KLOG_INFO("Destroy none profiles."); };

    virtual void init();
    virtual bool switch_profile(int32_t profile_mode);
    virtual bool hold_profile(int32_t profile_mode, const std::string &reason, uint32_t &cookie);
    virtual void release_profile(uint32_t cookie);
    virtual int32_t get_active_profile();
};
}  // namespace Kiran
