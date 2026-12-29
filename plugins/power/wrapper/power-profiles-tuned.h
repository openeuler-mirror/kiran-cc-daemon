/**
 * Copyright (c) 2023 ~ 2024 KylinSec Co., Ltd. 
 * kiran-cc-daemon is licensed under Mulan PSL v2.
 * You can use this software according to the terms and conditions of the Mulan PSL v2. 
 * You may obtain a copy of Mulan PSL v2 at:
 *          http://license.coscl.org.cn/MulanPSL2 
 * THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND, 
 * EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT, 
 * MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.  
 * See the Mulan PSL v2 for more details.  
 * 
 * Author:     tangjie02 <tangjie02@kylinos.com.cn>
 */

#pragma once

#include "plugins/power/wrapper/power-profiles.h"

namespace Kiran
{
class PowerProfilesTuned : public PowerProfiles
{
public:
    PowerProfilesTuned();
    virtual ~PowerProfilesTuned() { KLOG_INFO("Destroy tuned profiles."); };

    virtual void init();
    virtual bool switch_profile(int32_t profile_mode);
    /* tuned 的 D-Bus 接口只有 switch_profile / active_profile，没有 HoldProfile / ReleaseProfile。
       因此这里不能建立可恢复的 hold：成功时直接切换到目标模式并返回 true，cookie 置 0，表示永久生效、没有 cookie；
       失败返回 false。调用方不能按 hadess 的 cookie 语义去 release 并恢复到 hold 前的模式。
       PowerSave 仅在 cookie > 0 时才会 release，所以 tuned 低电量切到节能后，充电恢复不会自动切回原模式。 */
    virtual bool hold_profile(int32_t profile_mode, const std::string& reason, uint32_t &cookie);
    // tuned 不支持 hold，没有 cookie 可释放，这里不执行任何操作，也不会恢复之前的电源模式
    virtual void release_profile(uint32_t cookie);
    virtual int32_t get_active_profile();

private:
    bool switch_tuned_profile(int32_t profile_mode);
    std::string porfile_mode_enum2str(int32_t profile_mode);
    int32_t porfile_mode_str2enum(const std::string& profile_mode_str);
    void on_profile_signal(const Glib::ustring& sender_name,
                           const Glib::ustring& signal_name,
                           const Glib::VariantContainerBase& parameters);
};
}  // namespace Kiran
