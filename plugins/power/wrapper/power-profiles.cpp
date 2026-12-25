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

#include "power-profiles.h"
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusReply>
#include "lib/base/base.h"
#include "power-profiles-hadess.h"
#include "power-profiles-none.h"
#include "power-profiles-tuned.h"

namespace Kiran
{
static const PowerProfilesDBusInfo *getPowerProfilesDBusInfo(PowerProfilesBackend backend)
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

static bool systemDBusNameHasOwner(const char *name)
{
    auto *interface = QDBusConnection::systemBus().interface();
    RETURN_VAL_IF_FALSE(interface, false);

    QDBusReply<bool> reply = interface->isServiceRegistered(QString::fromLatin1(name));
    if (!reply.isValid())
    {
        KLOG_WARNING(power) << "Failed to check owner of" << name << ":" << reply.error().message();
        return false;
    }
    return reply.value();
}

PowerProfiles::PowerProfiles(PowerProfilesBackend backend) : m_backend(backend),
                                                             m_dbusInfo(getPowerProfilesDBusInfo(backend))
{
}

bool PowerProfiles::backendHasOwner() const
{
    RETURN_VAL_IF_FALSE(m_dbusInfo, false);
    return systemDBusNameHasOwner(m_dbusInfo->dbusName);
}

PowerProfilesBackend PowerProfilesFactory::selectBackend()
{
    uint32_t backendFlags = POWER_PROFILES_BACKEND_NONE;

    // 每有一个后端可用，就把对应标记位置一
    for (const auto &info : POWER_PROFILES_DBUS_INFOS)
    {
        if (systemDBusNameHasOwner(info.dbusName))
        {
            backendFlags |= info.backend;
        }
    }

    if (backendFlags == POWER_PROFILES_BACKEND_NONE)
    {
        KLOG_ERROR(power) << "Power profile backends are not running.";
        return POWER_PROFILES_BACKEND_NONE;
    }

    // 多个标记位被置一，说明多个后端可用；选择最低位对应的后端
    if ((backendFlags & (backendFlags - 1)) != 0)
    {
        KLOG_WARNING(power) << "Multiple power profile backends are running.";
        // ~backendFlags + 1 得到最低位对应的掩码，再与原值按位与，只保留最低位
        return static_cast<PowerProfilesBackend>(backendFlags & (~backendFlags + 1));
    }

    return static_cast<PowerProfilesBackend>(backendFlags);
}

QSharedPointer<PowerProfiles> PowerProfilesFactory::create()
{
    return PowerProfilesFactory::create(PowerProfilesFactory::selectBackend());
}

QSharedPointer<PowerProfiles> PowerProfilesFactory::create(PowerProfilesBackend backend)
{
    switch (backend)
    {
    case POWER_PROFILES_BACKEND_HADESS:
        KLOG_INFO(power) << "Use hadess profiles.";
        return QSharedPointer<PowerProfilesHadess>::create();
    case POWER_PROFILES_BACKEND_TUNED:
        KLOG_INFO(power) << "Use tuned profiles.";
        return QSharedPointer<PowerProfilesTuned>::create();
    default:
        KLOG_INFO(power) << "Use none profiles.";
        return QSharedPointer<PowerProfilesNone>::create();
    }
}
}  // namespace Kiran
