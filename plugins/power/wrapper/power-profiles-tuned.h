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

#include "power-profiles.h"

class QDBusMessage;

namespace Kiran
{
struct SwitchProfileResult
{
    bool successed;
    QString reason;
};

class PowerProfilesTuned : public PowerProfiles
{
    Q_OBJECT

public:
    PowerProfilesTuned();
    virtual ~PowerProfilesTuned(){};

    virtual void init() override;
    virtual bool switchProfile(int32_t profileMode) override;
    virtual bool holdProfile(int32_t profileMode, const QString &reason, uint32_t &cookie) override;
    virtual void releaseProfile(uint32_t cookie) override;
    virtual int32_t getActiveProfile() override;

private:
    bool switchTunedProfile(int32_t profileMode);
    QString profileModeEnum2Str(int32_t profileMode);
    int32_t profileModeStr2Enum(const QString &profileModeStr);

private Q_SLOTS:
    void processProfileChanged(const QDBusMessage &message);
};
}  // namespace Kiran

Q_DECLARE_METATYPE(Kiran::SwitchProfileResult)
