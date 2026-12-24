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

#include "plugins/power/wrapper/power-wrapper-manager.h"

namespace Kiran
{
PowerWrapperManager::PowerWrapperManager()
{
    this->login1_ = std::make_shared<PowerLogin1>();
    this->screensaver_ = std::make_shared<PowerScreenSaver>();
    this->session_ = std::make_shared<PowerSession>();
    this->upower_ = std::make_shared<PowerUPower>();
    this->profiles_ = PowerProfilesFactory::create();
}

PowerWrapperManager::~PowerWrapperManager()
{
    for (auto watch_id : this->profiles_backend_watch_ids_)
    {
        if (watch_id > 0)
        {
            Gio::DBus::unwatch_name(watch_id);
        }
    }
}

PowerWrapperManager* PowerWrapperManager::instance_ = nullptr;
void PowerWrapperManager::global_init()
{
    instance_ = new PowerWrapperManager();
    instance_->init();
}

void PowerWrapperManager::init()
{
    this->login1_->init();
    this->screensaver_->init();
    this->session_->init();
    this->upower_->init();
    this->profiles_->init();
    this->watch_profiles_backend();
}

void PowerWrapperManager::watch_profiles_backend()
{
    // 只监听名字上下线，不通过 D-Bus 拉起后端
    for (const auto &info : POWER_PROFILES_DBUS_INFOS)
    {
        auto watch_id = Gio::DBus::watch_name(Gio::DBus::BUS_TYPE_SYSTEM,
                                              info.dbus_name,
                                              sigc::mem_fun(this, &PowerWrapperManager::on_profiles_name_appeared),
                                              sigc::mem_fun(this, &PowerWrapperManager::on_profiles_name_vanished),
                                              Gio::DBus::BUS_NAME_WATCHER_FLAGS_NONE);
        this->profiles_backend_watch_ids_.push_back(watch_id);
    }
}

void PowerWrapperManager::refresh_profiles()
{
    auto backend = PowerProfilesFactory::select_backend();
    if (this->profiles_->get_backend() == backend)
    {
        KLOG_WARNING("Power profile backend may have been restarted.");
        return;
    }

    this->profiles_ = PowerProfilesFactory::create(backend);
    this->profiles_->init();
    this->profiles_changed_.emit();
}

void PowerWrapperManager::on_profiles_name_appeared(const Glib::RefPtr<Gio::DBus::Connection>& connection,
                                                    Glib::ustring name,
                                                    const Glib::ustring& name_owner)
{
    (void)connection;
    KLOG_INFO("Power profile backend %s appeared, owner: %s.", name.c_str(), name_owner.c_str());
    this->refresh_profiles();
}

void PowerWrapperManager::on_profiles_name_vanished(const Glib::RefPtr<Gio::DBus::Connection>& connection, Glib::ustring name)
{
    (void)connection;
    KLOG_INFO("Power profile backend %s vanished.", name.c_str());
    this->refresh_profiles();
}

}  // namespace Kiran
