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

#include <touchscreen_dbus_stub.h>

#include "plugins/inputdevices/touchscreen/cursor/cursor-auto-hide.h"
#include "plugins/inputdevices/touchscreen/cursor/external-mouse-monitor.h"
#include "plugins/inputdevices/touchscreen/hold/x11-hold-grabber.h"

namespace Kiran
{
/**
 * touchscreen 插件的 D-Bus 入口。
 *
 * 统一管理长按和光标自动隐藏的持久化配置，协调触摸屏、外接鼠标设备状态，
 * 并把生效后的配置和状态分发给 X11HoldGrabber 和 CursorAutoHide。
 */
class TouchscreenManager : public SessionDaemon::TouchscreenStub
{
public:
    TouchscreenManager();
    virtual ~TouchscreenManager();

    static TouchscreenManager *get_instance() { return instance_; }
    static void global_init();
    static void global_deinit() { delete instance_; }

protected:
    virtual void Reset(MethodInvocation &invocation);

    virtual bool hold_enabled_setHandler(bool value);
    virtual bool hold_enabled_get() { return this->hold_enabled_; }

    virtual bool hold_delay_setHandler(gint32 value);
    virtual gint32 hold_delay_get() { return this->hold_delay_; }

    virtual bool hold_tolerance_setHandler(gint32 value);
    virtual gint32 hold_tolerance_get() { return this->hold_tolerance_; }

    virtual bool has_touchscreen_setHandler(bool value) { return true; }
    virtual bool has_touchscreen_get() { return this->has_touchscreen_; }

    virtual bool auto_hide_setHandler(bool value);
    virtual bool auto_hide_get() { return this->auto_hide_; }

private:
    void init();
    void initSettings();
    void initHoldGrabber(const XInputDeviceState &device_state);
    void initCursor();
    void loadConfigFromSettings();
    void onSettingsChanged(const Glib::ustring &key);
    void onDeviceChanged();
    void onExternalMouseCountChanged(gint32 value);

    void on_bus_acquired(const Glib::RefPtr<Gio::DBus::Connection> &connection,
                         Glib::ustring name);
    void on_name_acquired(const Glib::RefPtr<Gio::DBus::Connection> &connection,
                          Glib::ustring name);
    void on_name_lost(const Glib::RefPtr<Gio::DBus::Connection> &connection,
                      Glib::ustring name);

private:
    static TouchscreenManager *instance_;

    uint32_t dbus_connect_id_ = 0;
    uint32_t object_register_id_ = 0;

    Glib::RefPtr<Gio::Settings> settings_;
    sigc::connection settings_connection_;
    sigc::connection device_changed_connection_;
    sigc::connection external_mouse_count_connection_;

    bool hold_enabled_ = false;
    gint32 hold_delay_ = 0;
    gint32 hold_tolerance_ = 0;
    bool auto_hide_ = false;
    bool has_touchscreen_ = false;
    bool external_mouse_monitor_ready_ = false;

    ExternalMouseMonitor external_mouse_monitor_;
    X11HoldGrabber hold_grabber_;
    CursorAutoHide cursor_;
};
}  // namespace Kiran
