/**
 * Copyright (c) 2020 ~ 2026 KylinSec Co., Ltd.
 * kiran-cc-daemon is licensed under Mulan PSL v2.
 * You can use this software according to the terms and conditions of the Mulan PSL v2.
 * You may obtain a copy of Mulan PSL v2 at:
 *          http://license.coscl.org.cn/MulanPSL2
 * THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
 * EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
 * MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
 * See the Mulan PSL v2 for more details.
 *
 * Author:     yuanxing@kylinsec.com.cn
 */

#pragma once

#include <map>
#include <string>

namespace Kiran
{
// 从 udev 设备属性提取的只读快照，供纯逻辑分类使用。
struct InputDeviceSnapshot
{
    std::string sysfs_path;
    std::string driver;
    bool has_psmouse_parent = false;
    std::map<std::string, std::string> properties;

    std::string getProperty(const std::string &name) const;
};

/**
 * Pure device classifier. It does not access udev or X11 so that it can be
 * covered by unit tests without a real input device.
 */
class ExternalMouseClassifier
{
public:
    static bool isExternalMouse(const InputDeviceSnapshot &device);
    static std::string dedupKey(const InputDeviceSnapshot &device);

private:
    static bool hasPropertyValue(const InputDeviceSnapshot &device,
                                 const std::string &name,
                                 const std::string &value);
};
}  // namespace Kiran
