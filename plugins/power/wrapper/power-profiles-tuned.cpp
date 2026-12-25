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

#include "power-profiles-tuned.h"
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusVariant>
#include <QVariantMap>
#include "lib/base/base.h"
#include "power-i.h"

namespace Kiran
{
#define PROFILES_TUNED_MODE_SAVER "powersave"
#define PROFILES_TUNED_MODE_BALANCED "balanced"
#define PROFILES_TUNED_MODE_PERFORMANCE "throughput-performance"

QDBusArgument &operator<<(QDBusArgument &arg, const SwitchProfileResult &result)
{
    arg.beginStructure();
    arg << result.successed << result.reason;
    arg.endStructure();
    return arg;
}

const QDBusArgument &operator>>(const QDBusArgument &arg, SwitchProfileResult &result)
{
    arg.beginStructure();
    arg >> result.successed >> result.reason;
    arg.endStructure();
    return arg;
}

PowerProfilesTuned::PowerProfilesTuned() : PowerProfiles(POWER_PROFILES_BACKEND_TUNED)
{
}

void PowerProfilesTuned::init()
{
    qDBusRegisterMetaType<Kiran::SwitchProfileResult>();

    if (!backendHasOwner())
    {
        KLOG_ERROR(power) << "Tuned power profiles service is unavailable.";
        return;
    }

    QDBusConnection::systemBus().connect(m_dbusInfo->dbusName,
                                         m_dbusInfo->objectPath,
                                         m_dbusInfo->dbusInterface,
                                         "profile_changed",
                                         this,
                                         SLOT(processProfileChanged(const QDBusMessage &)));
}

bool PowerProfilesTuned::switchProfile(int32_t profileMode)
{
    if (!backendHasOwner())
    {
        KLOG_ERROR(power) << "Failed to switch tuned power profile: service is unavailable.";
        return false;
    }

    if (!switchTunedProfile(profileMode))
    {
        return false;
    }

    KLOG_INFO(power) << "Switch power active profile to" << profileModeEnum2Str(profileMode);
    return true;
}

bool PowerProfilesTuned::holdProfile(int32_t profileMode, const QString &, uint32_t &cookie)
{
    cookie = 0;
    if (!backendHasOwner())
    {
        KLOG_ERROR(power) << "Failed to hold tuned power profile: service is unavailable.";
        return false;
    }

    auto profileModeStr = profileModeEnum2Str(profileMode);
    // tuned 不支持 hold，这里实际调用 switch_profile，成功后模式会一直保持，直到再次切换
    KLOG_INFO(power) << "Tuned does not support HoldProfile, switch power profile to" << profileModeStr
                     << "permanently and return success without hold cookie. Previous profile cannot be restored by ReleaseProfile.";

    return switchTunedProfile(profileMode);
}

bool PowerProfilesTuned::switchTunedProfile(int32_t profileMode)
{
    auto profileModeStr = profileModeEnum2Str(profileMode);
    auto sendMessage = QDBusMessage::createMethodCall(m_dbusInfo->dbusName,
                                                      m_dbusInfo->objectPath,
                                                      m_dbusInfo->dbusInterface,
                                                      "switch_profile");

    sendMessage << profileModeStr;

    auto replyMessage = QDBusConnection::systemBus().call(sendMessage, QDBus::Block);
    if (replyMessage.type() == QDBusMessage::ErrorMessage)
    {
        KLOG_ERROR(power) << "Call switch_profile return error:" << replyMessage.errorMessage();
        return false;
    }

    if (replyMessage.arguments().isEmpty())
    {
        KLOG_ERROR(power) << "Call switch_profile returned empty reply.";
        return false;
    }

    // Qt 把 (bs) 放在 QDBusArgument 里，不能直接 value<SwitchProfileResult>()
    const QDBusArgument resultArg = replyMessage.arguments().at(0).value<QDBusArgument>();
    SwitchProfileResult result;
    resultArg >> result;
    if (!result.successed)
    {
        KLOG_ERROR(power) << "Failed to call switch_profile:" << result.reason;
        return false;
    }

    return true;
}

void PowerProfilesTuned::releaseProfile(uint32_t cookie)
{
    // tuned 不支持 hold，没有 cookie 可释放，这里不执行任何操作，也不会恢复之前的电源模式
    KLOG_INFO(power) << "Tuned does not support ReleaseProfile, ignore cookie" << cookie << "and keep the current power profile.";
}

int32_t PowerProfilesTuned::getActiveProfile()
{
    if (!backendHasOwner())
    {
        return POWER_PROFILE_MODE_PERFORMANCE;
    }

    auto sendMessage = QDBusMessage::createMethodCall(m_dbusInfo->dbusName,
                                                      m_dbusInfo->objectPath,
                                                      m_dbusInfo->dbusInterface,
                                                      "active_profile");

    auto replyMessage = QDBusConnection::systemBus().call(sendMessage, QDBus::Block);
    if (replyMessage.type() == QDBusMessage::ErrorMessage)
    {
        KLOG_INFO(power) << "Call active_profile return error:" << replyMessage.errorMessage();
        return POWER_PROFILE_MODE_PERFORMANCE;
    }

    auto profileModeStr = replyMessage.arguments().takeFirst().value<QString>();
    return profileModeStr2Enum(profileModeStr);
}

QString PowerProfilesTuned::profileModeEnum2Str(int32_t profileMode)
{
    switch (profileMode)
    {
    case PowerProfileMode::POWER_PROFILE_MODE_SAVER:
        return PROFILES_TUNED_MODE_SAVER;
    case PowerProfileMode::POWER_PROFILE_MODE_BALANCED:
        return PROFILES_TUNED_MODE_BALANCED;
    case PowerProfileMode::POWER_PROFILE_MODE_PERFORMANCE:
        return PROFILES_TUNED_MODE_PERFORMANCE;
    default:
    {
        KLOG_WARNING(power) << "Unknown profile mode" << profileMode << ", so return performance as current profile mode.";
        return PROFILES_TUNED_MODE_PERFORMANCE;
    }
    }
}

int32_t PowerProfilesTuned::profileModeStr2Enum(const QString &profileModeStr)
{
    switch (shash(profileModeStr.toLatin1().data()))
    {
    case CONNECT(PROFILES_TUNED_MODE_SAVER, _hash):
        return PowerProfileMode::POWER_PROFILE_MODE_SAVER;
    case CONNECT(PROFILES_TUNED_MODE_BALANCED, _hash):
        return PowerProfileMode::POWER_PROFILE_MODE_BALANCED;
    case CONNECT(PROFILES_TUNED_MODE_PERFORMANCE, _hash):
        return PowerProfileMode::POWER_PROFILE_MODE_PERFORMANCE;

    default:
    {
        KLOG_WARNING(power) << "Unknown profile mode" << profileModeStr << ", so return performance as current profile mode.";
        return PowerProfileMode::POWER_PROFILE_MODE_PERFORMANCE;
    }
    }
}

void PowerProfilesTuned::processProfileChanged(const QDBusMessage &message)
{
    QList<QVariant> args = message.arguments();
    RETURN_IF_TRUE(args.count() != 3);

    auto profileModeStr = args.at(0).value<QString>();
    auto successed = args.at(1).value<bool>();
    auto reason = args.at(2).value<QString>();

    if (!successed)
    {
        KLOG_WARNING(power) << "profile_change signal return failed, reason:" << reason;
    }
    else
    {
        Q_EMIT activeProfileChanged(profileModeStr2Enum(profileModeStr));
    }
}

}  // namespace Kiran
