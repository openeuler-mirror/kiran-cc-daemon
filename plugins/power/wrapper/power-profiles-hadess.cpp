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

#include "power-profiles-hadess.h"
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusVariant>
#include <QVariantMap>
#include "lib/base/base.h"
#include "power-i.h"

namespace Kiran
{
#define PROFILES_HADESS_MODE_SAVER "power-saver"
#define PROFILES_HADESS_MODE_BALANCED "balanced"
#define PROFILES_HADESS_MODE_PERFORMANCE "performance"

#define PROFILES_HADESS_DBUS_PROP_ACTIVE_PROFILE "ActiveProfile"

PowerProfilesHadess::PowerProfilesHadess() : PowerProfiles(POWER_PROFILES_BACKEND_HADESS)
{
}

void PowerProfilesHadess::init()
{
    if (!backendHasOwner())
    {
        KLOG_ERROR(power) << "Hadess power profiles service is unavailable.";
        return;
    }

    QDBusConnection::systemBus().connect(m_dbusInfo->dbusName,
                                         m_dbusInfo->objectPath,
                                         QStringLiteral("org.freedesktop.DBus.Properties"),
                                         "PropertiesChanged",
                                         this,
                                         SLOT(processPropertiesChanged(const QDBusMessage &)));
}

bool PowerProfilesHadess::switchProfile(int32_t profileMode)
{
    if (!backendHasOwner())
    {
        KLOG_ERROR(power) << "Failed to switch hadess power profile: service is unavailable.";
        return false;
    }

    auto profileModeStr = profileModeEnum2Str(profileMode);
    auto sendMessage = QDBusMessage::createMethodCall(m_dbusInfo->dbusName,
                                                      m_dbusInfo->objectPath,
                                                      "org.freedesktop.DBus.Properties",
                                                      "Set");

    sendMessage << QString(m_dbusInfo->dbusInterface)
                << QString(PROFILES_HADESS_DBUS_PROP_ACTIVE_PROFILE)
                << QVariant::fromValue(QDBusVariant(profileModeStr));

    auto replyMessage = QDBusConnection::systemBus().call(sendMessage, QDBus::Block);
    if (replyMessage.type() == QDBusMessage::ErrorMessage)
    {
        KLOG_ERROR(power) << "Call set ActiveProfile property return error:" << replyMessage.errorMessage();
        return false;
    }

    KLOG_INFO(power) << "Switch power active profile to" << profileModeStr;
    return true;
}

bool PowerProfilesHadess::holdProfile(int32_t profileMode, const QString &reason, uint32_t &cookie)
{
    cookie = 0;
    if (!backendHasOwner())
    {
        KLOG_ERROR(power) << "Failed to hold hadess power profile: service is unavailable.";
        return false;
    }

    auto profileModeStr = profileModeEnum2Str(profileMode);
    auto sendMessage = QDBusMessage::createMethodCall(m_dbusInfo->dbusName,
                                                      m_dbusInfo->objectPath,
                                                      m_dbusInfo->dbusInterface,
                                                      "HoldProfile");

    sendMessage << profileModeStr << reason << "kiran-session-daemon";

    auto replyMessage = QDBusConnection::systemBus().call(sendMessage, QDBus::Block);
    if (replyMessage.type() == QDBusMessage::ErrorMessage)
    {
        KLOG_WARNING(power) << "Call HoldProfile return error:" << replyMessage.errorMessage();
        return false;
    }

    KLOG_INFO(power) << "Hold power active profile to" << profileModeStr;
    cookie = replyMessage.arguments().takeFirst().value<uint32_t>();
    return true;
}

void PowerProfilesHadess::releaseProfile(uint32_t cookie)
{
    if (!backendHasOwner())
    {
        return;
    }

    auto sendMessage = QDBusMessage::createMethodCall(m_dbusInfo->dbusName,
                                                      m_dbusInfo->objectPath,
                                                      m_dbusInfo->dbusInterface,
                                                      "ReleaseProfile");

    sendMessage << cookie;

    auto replyMessage = QDBusConnection::systemBus().call(sendMessage, QDBus::Block);
    if (replyMessage.type() == QDBusMessage::ErrorMessage)
    {
        KLOG_INFO(power) << "Call ReleaseProfile return error:" << replyMessage.errorMessage();
    }
}

int32_t PowerProfilesHadess::getActiveProfile()
{
    if (!backendHasOwner())
    {
        return POWER_PROFILE_MODE_PERFORMANCE;
    }

    QDBusInterface interface(m_dbusInfo->dbusName,
                             m_dbusInfo->objectPath,
                             m_dbusInfo->dbusInterface,
                             QDBusConnection::systemBus());

    auto profileModeStr = interface.property(PROFILES_HADESS_DBUS_PROP_ACTIVE_PROFILE).toString();
    return profileModeStr2Enum(profileModeStr);
}

QString PowerProfilesHadess::profileModeEnum2Str(int32_t profileMode)
{
    switch (profileMode)
    {
    case PowerProfileMode::POWER_PROFILE_MODE_SAVER:
        return PROFILES_HADESS_MODE_SAVER;
    case PowerProfileMode::POWER_PROFILE_MODE_BALANCED:
        return PROFILES_HADESS_MODE_BALANCED;
    case PowerProfileMode::POWER_PROFILE_MODE_PERFORMANCE:
        return PROFILES_HADESS_MODE_PERFORMANCE;
    default:
    {
        KLOG_WARNING(power) << "Unknown profile mode" << profileMode << ", so return performance as current profile mode.";
        return PROFILES_HADESS_MODE_PERFORMANCE;
    }
    }
}

int32_t PowerProfilesHadess::profileModeStr2Enum(const QString &profileModeStr)
{
    switch (shash(profileModeStr.toLatin1().data()))
    {
    case CONNECT(PROFILES_HADESS_MODE_SAVER, _hash):
        return PowerProfileMode::POWER_PROFILE_MODE_SAVER;
    case CONNECT(PROFILES_HADESS_MODE_BALANCED, _hash):
        return PowerProfileMode::POWER_PROFILE_MODE_BALANCED;
    case CONNECT(PROFILES_HADESS_MODE_PERFORMANCE, _hash):
        return PowerProfileMode::POWER_PROFILE_MODE_PERFORMANCE;

    default:
    {
        KLOG_WARNING(power) << "Unknown profile mode" << profileModeStr << ", so return performance as current profile mode.";
        return PowerProfileMode::POWER_PROFILE_MODE_PERFORMANCE;
    }
    }
}

void PowerProfilesHadess::processPropertiesChanged(const QDBusMessage &message)
{
    QList<QVariant> args = message.arguments();
    RETURN_IF_TRUE(args.count() != 3);

    QVariantMap changedProperties = qdbus_cast<QVariantMap>(args.at(1).value<QDBusArgument>());
    auto iter = changedProperties.find(PROFILES_HADESS_DBUS_PROP_ACTIVE_PROFILE);
    RETURN_IF_TRUE(iter == changedProperties.end());
    auto profileModeStr = iter.value().toString();
    auto profileMode = profileModeStr2Enum(profileModeStr);
    Q_EMIT activeProfileChanged(profileMode);
}

}  // namespace Kiran
