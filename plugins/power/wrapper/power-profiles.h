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

#include <QObject>
#include <QSharedPointer>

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
    const char *dbusName;
    const char *objectPath;
    const char *dbusInterface;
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
    static PowerProfilesBackend selectBackend();
    // 根据当前运行中的后端创建对应子类
    static QSharedPointer<PowerProfiles> create();
    static QSharedPointer<PowerProfiles> create(PowerProfilesBackend backend);
};

class PowerProfiles : public QObject
{
    Q_OBJECT

public:
    virtual ~PowerProfiles() {}

    virtual void init() = 0;

    // 设置模式
    virtual bool switchProfile(int32_t profileMode) = 0;
    /* 临时设置模式，如果调用了ReleaseProfile，则进行恢复。如果调用了switchProfile，则不再hold当前模式
       成功返回 true：hadess 通过 cookie 输出 HoldProfile 的 uint32 cookie；
       无法 hold、只能永久切换时 cookie 置 0。失败返回 false。*/
    virtual bool holdProfile(int32_t profileMode, const QString &reason, uint32_t &cookie) = 0;
    // 释放holdProfile操作。恢复到之前的模式
    virtual void releaseProfile(uint32_t cookie) = 0;
    // 获取当前模式
    virtual int32_t getActiveProfile() = 0;
    // 获取当前实例对应的后端
    PowerProfilesBackend getBackend() const { return m_backend; }

Q_SIGNALS:
    void activeProfileChanged(int);

protected:
    explicit PowerProfiles(PowerProfilesBackend backend);

    bool backendHasOwner() const;

    PowerProfilesBackend m_backend;
    const PowerProfilesDBusInfo *m_dbusInfo;
};
}  // namespace Kiran
