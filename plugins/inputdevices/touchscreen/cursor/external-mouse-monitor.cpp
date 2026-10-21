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

#include "plugins/inputdevices/touchscreen/cursor/external-mouse-monitor.h"

#include <glibmm/main.h>

#include <cstring>
#include <vector>

#include "lib/base/base.h"

namespace Kiran
{
namespace
{
constexpr int DEBOUNCE_MS = 200;

const std::vector<std::string> DEVICE_PROPERTIES = {
    "ID_INPUT_MOUSE",
    "ID_INPUT_TOUCHPAD",
    "ID_INPUT_TOUCHSCREEN",
    "ID_INPUT_TABLET",
    "ID_INPUT_JOYSTICK",
    "ID_BUS",
    "ID_SERIAL",
    "ID_PATH",
    "DEVPATH",
};

void removeDeviceEntry(std::map<std::string, std::string> &sysfs_to_key,
                       std::set<std::string> &keys,
                       const std::string &sysfs_path)
{
    auto iter = sysfs_to_key.find(sysfs_path);
    if (iter == sysfs_to_key.end())
    {
        return;
    }

    const std::string key = iter->second;
    sysfs_to_key.erase(iter);

    // 同一物理设备可能有多个 event 节点，只有最后一个节点移除后才删除计数 key。
    bool key_still_used = false;
    for (const auto &entry : sysfs_to_key)
    {
        if (entry.second == key)
        {
            key_still_used = true;
            break;
        }
    }

    if (!key_still_used)
    {
        keys.erase(key);
    }
}
}  // namespace

ExternalMouseMonitor::ExternalMouseMonitor()
{
}

ExternalMouseMonitor::~ExternalMouseMonitor()
{
    this->stop();
}

bool ExternalMouseMonitor::start()
{
    // 先建立 udev 监听并扫描现有设备，避免漏掉启动前已插入的鼠标。
    RETURN_VAL_IF_TRUE(this->started_, true);

    const gchar *subsystems[] = {"input", nullptr};
    this->client_ = g_udev_client_new(subsystems);
    if (this->client_ == nullptr)
    {
        KLOG_WARNING_INPUTDEVICES("Failed to create udev client.");
        return false;
    }

    this->uevent_handler_ = g_signal_connect(this->client_,
                                             "uevent",
                                             G_CALLBACK(&ExternalMouseMonitor::onUevent),
                                             this);
    this->started_ = true;
    this->scan();
    this->emitIfChanged();

    KLOG_DEBUG_INPUTDEVICES("External mouse monitor started, mouse count: %d.", this->count());
    return true;
}

void ExternalMouseMonitor::stop()
{
    if (this->debounce_timeout_.connected())
    {
        this->debounce_timeout_.disconnect();
    }

    if (this->client_ != nullptr)
    {
        if (this->uevent_handler_ != 0)
        {
            g_signal_handler_disconnect(this->client_, this->uevent_handler_);
            this->uevent_handler_ = 0;
        }
        g_object_unref(this->client_);
        this->client_ = nullptr;
    }

    this->clearDevices();
    this->started_ = false;
    this->last_emitted_mouse_count_ = -1;
}

void ExternalMouseMonitor::onUevent(GUdevClient *client,
                                    gchar *action,
                                    GUdevDevice *device,
                                    gpointer user_data)
{
    (void)client;

    auto *monitor = static_cast<ExternalMouseMonitor *>(user_data);
    if (monitor == nullptr || device == nullptr || action == nullptr)
    {
        return;
    }

    // add/remove/change 只更新内部集合，统一通过防抖后再通知上层。
    const std::string action_str(action);
    if (action_str == "add")
    {
        monitor->addOrUpdate(device);
        monitor->scheduleEmitIfChanged();
    }
    else if (action_str == "remove")
    {
        monitor->removeDevice(device);
        monitor->scheduleEmitIfChanged();
    }
    else if (action_str == "change")
    {
        monitor->addOrUpdate(device);
        monitor->scheduleEmitIfChanged();
    }
}

void ExternalMouseMonitor::scan()
{
    // 初始扫描以当前系统设备为准，先清空旧集合再重新分类。
    this->clearDevices();

    GList *devices = g_udev_client_query_by_subsystem(this->client_, "input");
    for (GList *iter = devices; iter != nullptr; iter = iter->next)
    {
        auto *device = static_cast<GUdevDevice *>(iter->data);
        this->addOrUpdate(device);
    }

    if (devices != nullptr)
    {
        g_list_free_full(devices, g_object_unref);
    }
}

void ExternalMouseMonitor::addOrUpdate(GUdevDevice *device)
{
    // 同一节点先移除旧状态，再按最新属性重新分类。
    auto snapshot = this->buildSnapshot(device);
    if (snapshot.sysfs_path.empty())
    {
        return;
    }

    this->removeBySysfsPath(snapshot.sysfs_path);

    if (ExternalMouseClassifier::isExternalMouse(snapshot))
    {
        const auto key = ExternalMouseClassifier::dedupKey(snapshot);
        this->sysfs_to_mouse_key_[snapshot.sysfs_path] = key;
        this->mouse_keys_.insert(key);
    }
}

void ExternalMouseMonitor::removeDevice(GUdevDevice *device)
{
    const char *sysfs_path = g_udev_device_get_sysfs_path(device);
    if (sysfs_path != nullptr)
    {
        this->removeBySysfsPath(sysfs_path);
    }
}

void ExternalMouseMonitor::removeBySysfsPath(const std::string &sysfs_path)
{
    removeDeviceEntry(this->sysfs_to_mouse_key_, this->mouse_keys_, sysfs_path);
}

void ExternalMouseMonitor::scheduleEmitIfChanged()
{
    // 蓝牙重连等场景会产生连续 add/remove，防抖后只通知一次最终状态。
    if (this->debounce_timeout_.connected())
    {
        this->debounce_timeout_.disconnect();
    }

    this->debounce_timeout_ = Glib::signal_timeout().connect(
        sigc::mem_fun(this, &ExternalMouseMonitor::emitIfChanged), DEBOUNCE_MS);
}

bool ExternalMouseMonitor::emitIfChanged()
{
    // 只有外接鼠标数量变化时才发信号，减少光标切换。
    const int mouse_count = this->count();
    if (mouse_count != this->last_emitted_mouse_count_)
    {
        this->last_emitted_mouse_count_ = mouse_count;
        this->count_changed_.emit(mouse_count);
    }

    return false;
}

void ExternalMouseMonitor::clearDevices()
{
    this->sysfs_to_mouse_key_.clear();
    this->mouse_keys_.clear();
}

InputDeviceSnapshot ExternalMouseMonitor::buildSnapshot(GUdevDevice *device) const
{
    // 读取分类需要的 udev 属性；PS/2 还需要检查父设备 driver。
    InputDeviceSnapshot snapshot;

    const char *sysfs_path = g_udev_device_get_sysfs_path(device);
    if (sysfs_path != nullptr)
    {
        snapshot.sysfs_path = sysfs_path;
    }

    const char *driver = g_udev_device_get_driver(device);
    if (driver != nullptr)
    {
        snapshot.driver = driver;
    }

    snapshot.has_psmouse_parent = hasParentDriver(device, "psmouse");

    for (const auto &property : DEVICE_PROPERTIES)
    {
        const char *value = g_udev_device_get_property(device, property.c_str());
        if (value != nullptr)
        {
            snapshot.properties[property] = value;
        }
    }

    return snapshot;
}

bool ExternalMouseMonitor::hasParentDriver(GUdevDevice *device, const std::string &driver)
{
    GUdevDevice *parent = g_udev_device_get_parent(device);
    while (parent != nullptr)
    {
        const char *parent_driver = g_udev_device_get_driver(parent);
        const bool matched = (parent_driver != nullptr && driver == parent_driver);

        GUdevDevice *next = matched ? nullptr : g_udev_device_get_parent(parent);
        g_object_unref(parent);

        if (matched)
        {
            return true;
        }

        parent = next;
    }

    return false;
}
}  // namespace Kiran
