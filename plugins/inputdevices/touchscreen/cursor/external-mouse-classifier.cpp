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

#include "plugins/inputdevices/touchscreen/cursor/external-mouse-classifier.h"

#include <algorithm>
#include <cctype>
#include <vector>

namespace Kiran
{
namespace
{
std::string toLower(const std::string &value)
{
    std::string result = value;
    std::transform(result.begin(), result.end(), result.begin(), [](unsigned char c)
                   { return static_cast<char>(std::tolower(c)); });
    return result;
}

bool containsAny(const std::string &value, const std::vector<std::string> &keys)
{
    auto lower = toLower(value);
    return std::any_of(keys.begin(), keys.end(), [&lower](const std::string &key)
                       { return lower.find(key) != std::string::npos; });
}
}  // namespace

std::string InputDeviceSnapshot::getProperty(const std::string &name) const
{
    auto iter = this->properties.find(name);
    return iter == this->properties.end() ? std::string() : iter->second;
}

bool ExternalMouseClassifier::hasPropertyValue(const InputDeviceSnapshot &device,
                                               const std::string &name,
                                               const std::string &value)
{
    return device.getProperty(name) == value;
}

bool ExternalMouseClassifier::isExternalMouse(const InputDeviceSnapshot &device)
{
    // 鼠标节点的主判据是 ID_INPUT_MOUSE，缺失时直接排除。
    if (!hasPropertyValue(device, "ID_INPUT_MOUSE", "1"))
    {
        return false;
    }

    // 触摸屏、触摸板、平板和摇杆即使带鼠标标记，也不计入外接鼠标。
    if (hasPropertyValue(device, "ID_INPUT_TOUCHPAD", "1") ||
        hasPropertyValue(device, "ID_INPUT_TOUCHSCREEN", "1") ||
        hasPropertyValue(device, "ID_INPUT_TABLET", "1") ||
        hasPropertyValue(device, "ID_INPUT_JOYSTICK", "1"))
    {
        return false;
    }

    const std::string bus = toLower(device.getProperty("ID_BUS"));
    if (bus == "usb" || bus == "bluetooth" || bus == "serio" || bus == "ps2")
    {
        return true;
    }

    // PS/2 设备的 event 节点 driver 可能为空，需要检查父设备或路径特征。
    if (toLower(device.driver) == "psmouse" || device.has_psmouse_parent)
    {
        return true;
    }

    return containsAny(device.getProperty("ID_PATH"), {"serio", "ps2"}) ||
           containsAny(device.getProperty("DEVPATH"), {"serio", "ps2"});
}

std::string ExternalMouseClassifier::dedupKey(const InputDeviceSnapshot &device)
{
    // 同一物理设备可能产生多个 event 节点，按序列号 -> 物理路径 -> sysfs 去重。
    const std::string serial = device.getProperty("ID_SERIAL");
    if (!serial.empty())
    {
        return serial;
    }

    const std::string path = device.getProperty("ID_PATH");
    if (!path.empty())
    {
        return path;
    }

    return device.sysfs_path;
}
}  // namespace Kiran
