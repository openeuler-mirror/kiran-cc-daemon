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

#include <gudev/gudev.h>
#include <sigc++/sigc++.h>

#include <map>
#include <set>
#include <string>

#include "plugins/inputdevices/touchscreen/cursor/external-mouse-classifier.h"

namespace Kiran
{
class ExternalMouseMonitor
{
public:
    ExternalMouseMonitor();
    ~ExternalMouseMonitor();

    sigc::signal<void, int> &signalCountChanged() { return this->count_changed_; }

    bool start();
    void stop();

    int count() const { return static_cast<int>(this->mouse_keys_.size()); }
    bool hasExternalMouse() const { return !this->mouse_keys_.empty(); }

private:
    static void onUevent(GUdevClient *client,
                         gchar *action,
                         GUdevDevice *device,
                         gpointer user_data);

    void scan();
    void addOrUpdate(GUdevDevice *device);
    void removeDevice(GUdevDevice *device);
    void removeBySysfsPath(const std::string &sysfs_path);
    void scheduleEmitIfChanged();
    bool emitIfChanged();
    void clearDevices();

    InputDeviceSnapshot buildSnapshot(GUdevDevice *device) const;
    static bool hasParentDriver(GUdevDevice *device, const std::string &driver);

private:
    GUdevClient *client_ = nullptr;
    gulong uevent_handler_ = 0;
    bool started_ = false;

    std::map<std::string, std::string> sysfs_to_mouse_key_;
    std::set<std::string> mouse_keys_;

    int last_emitted_mouse_count_ = -1;
    sigc::connection debounce_timeout_;

    sigc::signal<void, int> count_changed_;
};
}  // namespace Kiran
