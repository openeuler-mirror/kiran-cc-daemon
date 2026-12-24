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

#include "plugins/power/wrapper/power-profiles.h"
#include "lib/base/base.h"
#include "plugins/power/wrapper/power-profiles-hadess.h"
#include "plugins/power/wrapper/power-profiles-none.h"
#include "plugins/power/wrapper/power-profiles-tuned.h"

namespace Kiran
{
static const PowerProfilesDBusInfo *get_power_profiles_dbus_info(PowerProfilesBackend backend)
{
    for (const auto &info : POWER_PROFILES_DBUS_INFOS)
    {
        if (info.backend == backend)
        {
            return &info;
        }
    }
    return nullptr;
}

PowerProfiles::PowerProfiles(PowerProfilesBackend backend) : backend_(backend),
                                                             dbus_info_(get_power_profiles_dbus_info(backend))
{
    if (!this->dbus_info_)
    {
        return;
    }

    try
    {
        // 后端未运行时不通过 D-Bus 自动拉起
        this->profiles_proxy_ = Gio::DBus::Proxy::create_for_bus_sync(Gio::DBus::BUS_TYPE_SYSTEM,
                                                                      this->dbus_info_->dbus_name,
                                                                      this->dbus_info_->object_path,
                                                                      this->dbus_info_->dbus_interface,
                                                                      Glib::RefPtr<Gio::DBus::InterfaceInfo>(),
                                                                      Gio::DBus::PROXY_FLAGS_DO_NOT_AUTO_START);
    }
    catch (const Glib::Error &e)
    {
        KLOG_ERROR("Failed to create bus sync: %s", e.what().c_str());
    }
}

static bool dbus_name_has_owner(const Glib::RefPtr<Gio::DBus::Proxy> &dbus_proxy, const char *name)
{
    auto result = dbus_proxy->call_sync("NameHasOwner",
                                        Glib::VariantContainerBase(g_variant_new("(s)", name)));
    return Glib::VariantBase::cast_dynamic<Glib::Variant<bool>>(result.get_child(0)).get();
}

static bool system_dbus_name_has_owner(const char *name)
{
    try
    {
        auto connection = Gio::DBus::Connection::get_sync(Gio::DBus::BUS_TYPE_SYSTEM);
        auto dbus_proxy = Gio::DBus::Proxy::create_sync(connection,
                                                        "org.freedesktop.DBus",
                                                        "/org/freedesktop/DBus",
                                                        "org.freedesktop.DBus");
        RETURN_VAL_IF_FALSE(dbus_proxy, false);
        return dbus_name_has_owner(dbus_proxy, name);
    }
    catch (const Glib::Error &e)
    {
        KLOG_WARNING("Failed to check owner of %s: %s", name, e.what().c_str());
    }
    catch (const std::exception &e)
    {
        KLOG_WARNING("Failed to check owner of %s: %s", name, e.what());
    }

    return false;
}

PowerProfilesBackend PowerProfilesFactory::select_backend()
{
    uint32_t backend_flags = POWER_PROFILES_BACKEND_NONE;

    // 每有一个后端可用，就把对应标记位置一
    for (const auto &info : POWER_PROFILES_DBUS_INFOS)
    {
        if (system_dbus_name_has_owner(info.dbus_name))
        {
            backend_flags |= info.backend;
        }
    }

    if (backend_flags == POWER_PROFILES_BACKEND_NONE)
    {
        KLOG_ERROR("Power profile backends are not running.");
        return POWER_PROFILES_BACKEND_NONE;
    }

    // 多个标记位被置一，说明多个后端可用；选择最低位对应的后端
    if ((backend_flags & (backend_flags - 1)) != 0)
    {
        KLOG_WARNING("Multiple power profile backends are running.");
        // ~backend_flags + 1 得到最低位对应的掩码，再与原值按位与，只保留最低位
        return static_cast<PowerProfilesBackend>(backend_flags & (~backend_flags + 1));
    }

    return static_cast<PowerProfilesBackend>(backend_flags);
}

std::shared_ptr<PowerProfiles> PowerProfilesFactory::create()
{
    return PowerProfilesFactory::create(PowerProfilesFactory::select_backend());
}

std::shared_ptr<PowerProfiles> PowerProfilesFactory::create(PowerProfilesBackend backend)
{
    switch (backend)
    {
    case POWER_PROFILES_BACKEND_HADESS:
        KLOG_INFO("Use hadess profiles.");
        return std::make_shared<PowerProfilesHadess>();
    case POWER_PROFILES_BACKEND_TUNED:
        KLOG_INFO("Use tuned profiles.");
        return std::make_shared<PowerProfilesTuned>();
    default:
        KLOG_INFO("Use none profiles.");
        return std::make_shared<PowerProfilesNone>();
    }
}
}  // namespace Kiran
