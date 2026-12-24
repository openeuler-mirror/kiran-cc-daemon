/**
 * Copyright (c) 2020 ~ 2021 KylinSec Co., Ltd. 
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

#include "lib/base/base.h"

namespace Kiran
{
enum PowerProfilesBackend
{
    POWER_PROFILES_BACKEND_NONE = 0,
    POWER_PROFILES_BACKEND_HADESS = 1 << 0,
    POWER_PROFILES_BACKEND_TUNED = 1 << 1
};

struct PowerProfilesDBusInfo
{
    PowerProfilesBackend backend;
    const char *dbus_name;
    const char *object_path;
    const char *dbus_interface;
};

// NONE 没有对应 D-Bus 服务，不在表中
constexpr PowerProfilesDBusInfo POWER_PROFILES_DBUS_INFOS[] = {
    {POWER_PROFILES_BACKEND_HADESS, "net.hadess.PowerProfiles", "/net/hadess/PowerProfiles", "net.hadess.PowerProfiles"},
    {POWER_PROFILES_BACKEND_TUNED, "com.redhat.tuned", "/Tuned", "com.redhat.tuned.control"},
};

class PowerProfiles;

class PowerProfilesFactory
{
public:
    // 根据当前 D-Bus owner 选择后端，不拉起服务
    static PowerProfilesBackend select_backend();
    // 根据当前运行中的后端创建对应子类
    static std::shared_ptr<PowerProfiles> create();
    static std::shared_ptr<PowerProfiles> create(PowerProfilesBackend backend);
};

class PowerProfiles
{
public:
    virtual ~PowerProfiles() {}

    virtual void init() = 0;

    // 设置模式
    virtual bool switch_profile(int32_t profile_mode) = 0;
    /* 临时设置模式，如果调用了ReleaseProfile，则进行恢复。如果调用了switch_profile，则不再hold当前模式
       成功返回 true：hadess 通过 cookie 输出 HoldProfile 的 uint32 cookie；
       无法 hold、只能永久切换时 cookie 置 0。失败返回 false。*/
    virtual bool hold_profile(int32_t profile_mode, const std::string &reason, uint32_t &cookie) = 0;
    // 释放hold_profile操作。恢复到之前的模式
    virtual void release_profile(uint32_t cookie) = 0;
    // 获取当前模式
    virtual int32_t get_active_profile() = 0;
    // 获取当前实例对应的后端
    PowerProfilesBackend get_backend() const { return this->backend_; }

    sigc::signal<void, int32_t> &signal_active_profile_changed() { return this->active_profile_changed_; };

protected:
    explicit PowerProfiles(PowerProfilesBackend backend);

    PowerProfilesBackend backend_;
    const PowerProfilesDBusInfo *dbus_info_;
    Glib::RefPtr<Gio::DBus::Proxy> profiles_proxy_;
    sigc::signal<void, int32_t> active_profile_changed_;
};
}  // namespace Kiran
