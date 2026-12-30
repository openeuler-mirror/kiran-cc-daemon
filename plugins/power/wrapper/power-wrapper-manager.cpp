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

#include "power-wrapper-manager.h"
#include <QDBusConnection>
#include <QDBusServiceWatcher>
#include "lib/base/base.h"
#include "power-login1.h"
#include "power-profiles.h"
#include "power-screensaver.h"
#include "power-session.h"
#include "power-upower.h"

namespace Kiran
{
PowerWrapperManager::PowerWrapperManager()
{
    m_login1 = QSharedPointer<PowerLogin1>::create();
    m_screensaver = QSharedPointer<PowerScreenSaver>::create();
    m_session = QSharedPointer<PowerSession>::create();
    m_upower = QSharedPointer<PowerUPower>::create();
}

PowerWrapperManager* PowerWrapperManager::m_instance = nullptr;
void PowerWrapperManager::globalInit()
{
    m_instance = new PowerWrapperManager();
    m_instance->init();
}

void PowerWrapperManager::init()
{
    // 先监听再按当前 owner 创建后端，避免快照和监听之间漏掉上下线
    watchProfilesBackend();
    m_login1->init();
    m_screensaver->init();
    m_session->init();
    m_upower->init();
    refreshProfiles();
}

void PowerWrapperManager::watchProfilesBackend()
{
    // 只监听名字上下线，不通过 D-Bus 拉起后端
    for (const auto &info : POWER_PROFILES_DBUS_INFOS)
    {
        auto *watcher = new QDBusServiceWatcher(QString::fromLatin1(info.dbusName),
                                                QDBusConnection::systemBus(),
                                                QDBusServiceWatcher::WatchForOwnerChange,
                                                this);
        connect(watcher, &QDBusServiceWatcher::serviceRegistered, this, &PowerWrapperManager::processProfilesBackendRegistered);
        connect(watcher, &QDBusServiceWatcher::serviceUnregistered, this, &PowerWrapperManager::processProfilesBackendUnregistered);
    }
}

void PowerWrapperManager::refreshProfiles()
{
    auto backend = PowerProfilesFactory::selectBackend();
    if (m_profiles && m_profiles->getBackend() == backend)
    {
        KLOG_WARNING(power) << "Power profile backend may have been restarted.";
        return;
    }

    bool hadProfiles = !m_profiles.isNull();
    m_profiles = PowerProfilesFactory::create(backend);
    m_profiles->init();
    if (hadProfiles)
    {
        Q_EMIT profilesChanged();
    }
}

void PowerWrapperManager::processProfilesBackendRegistered(const QString &service)
{
    KLOG_INFO(power) << "Power profile backend" << service << "appeared.";
    refreshProfiles();
}

void PowerWrapperManager::processProfilesBackendUnregistered(const QString &service)
{
    KLOG_INFO(power) << "Power profile backend" << service << "vanished.";
    refreshProfiles();
}

}  // namespace Kiran
