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

#include "plugins/inputdevices/touchscreen/touchscreen-manager.h"

#include "lib/base/base.h"
#include "plugins/inputdevices/common/xinput-helper.h"
#include "touchscreen-i.h"

namespace Kiran
{
#define TOUCHSCREEN_SCHEMA_ID "com.kylinsec.kiran.touchscreen"
#define TOUCHSCREEN_SCHEMA_HOLD_ENABLED "hold-enabled"
#define TOUCHSCREEN_SCHEMA_HOLD_DELAY "hold-delay"
#define TOUCHSCREEN_SCHEMA_HOLD_TOLERANCE "hold-tolerance"
#define TOUCHSCREEN_SCHEMA_CURSOR_AUTO_HIDE "cursor-auto-hide"

TouchscreenManager::TouchscreenManager()
{
}

TouchscreenManager::~TouchscreenManager()
{
    if (this->settings_connection_.connected())
    {
        this->settings_connection_.disconnect();
    }
    if (this->device_changed_connection_.connected())
    {
        this->device_changed_connection_.disconnect();
    }
    if (this->external_mouse_count_connection_.connected())
    {
        this->external_mouse_count_connection_.disconnect();
    }

    this->external_mouse_monitor_.stop();
    this->hold_grabber_.shutdown();
    this->cursor_.shutdown();

    if (this->dbus_connect_id_ != 0)
    {
        Gio::DBus::unown_name(this->dbus_connect_id_);
    }
}

TouchscreenManager *TouchscreenManager::instance_ = nullptr;

void TouchscreenManager::global_init()
{
    instance_ = new TouchscreenManager();
    instance_->init();
}

void TouchscreenManager::Reset(MethodInvocation &invocation)
{
    if (!this->settings_)
    {
        KLOG_WARNING_INPUTDEVICES("Touchscreen settings unavailable, reset skipped.");
        invocation.ret();
        return;
    }

    this->settings_->reset(TOUCHSCREEN_SCHEMA_HOLD_ENABLED);
    this->settings_->reset(TOUCHSCREEN_SCHEMA_HOLD_DELAY);
    this->settings_->reset(TOUCHSCREEN_SCHEMA_HOLD_TOLERANCE);
    this->settings_->reset(TOUCHSCREEN_SCHEMA_CURSOR_AUTO_HIDE);

    invocation.ret();
}

#define PROP_SET_HANDLER(prop, type, key, type2, apply)                           \
    bool TouchscreenManager::prop##_setHandler(type value)                        \
    {                                                                             \
        if (value == this->prop##_)                                               \
        {                                                                         \
            return false;                                                         \
        }                                                                         \
        if (!this->settings_)                                                     \
        {                                                                         \
            throw Gio::DBus::Error(                                               \
                Gio::DBus::Error::FAILED,                                         \
                Glib::ustring(CC_ERROR2STR(CCErrorCode::ERROR_CALL_FUNCTION_FAILED))); \
        }                                                                         \
        type previous_value = this->prop##_;                                      \
        this->prop##_ = value;                                                    \
        if (g_settings_get_##type2(this->settings_->gobj(), key) != value &&      \
            !g_settings_set_##type2(this->settings_->gobj(), key, value))         \
        {                                                                         \
            this->prop##_ = previous_value;                                       \
            KLOG_WARNING_INPUTDEVICES("Failed to set %s to %d, rollback to %d.",  \
                                      key, value, previous_value);                 \
            throw Gio::DBus::Error(                                               \
                Gio::DBus::Error::INVALID_ARGS,                                   \
                Glib::ustring(CC_ERROR2STR(CCErrorCode::ERROR_ARGUMENT_INVALID))); \
        }                                                                         \
        apply;                                                                    \
        return true;                                                              \
    }

PROP_SET_HANDLER(hold_enabled, bool, TOUCHSCREEN_SCHEMA_HOLD_ENABLED, boolean,
                 this->hold_grabber_.setEnabled(value));
PROP_SET_HANDLER(hold_delay, gint32, TOUCHSCREEN_SCHEMA_HOLD_DELAY, int,
                 this->hold_grabber_.setDelay(value));
PROP_SET_HANDLER(hold_tolerance, gint32, TOUCHSCREEN_SCHEMA_HOLD_TOLERANCE, int,
                 this->hold_grabber_.setTolerance(value));
PROP_SET_HANDLER(auto_hide, bool, TOUCHSCREEN_SCHEMA_CURSOR_AUTO_HIDE, boolean,
                 this->cursor_.setAutoHide(value));

#undef PROP_SET_HANDLER

void TouchscreenManager::init()
{
    // 设备状态查询
    XInputDeviceState device_state;
    XInputHelper::query_device_state(device_state);
    this->has_touchscreen_ = device_state.has_touchscreen;
    KLOG_DEBUG_INPUTDEVICES("Detected direct touch device: %d.", this->has_touchscreen_);

    this->initSettings();
    this->initHoldGrabber(device_state);
    this->initCursor();

    if (XInputHelper::start_device_monitor())
    {
        this->device_changed_connection_ = XInputHelper::signal_device_changed().connect(
            sigc::mem_fun(this, &TouchscreenManager::onDeviceChanged));
    }

    this->dbus_connect_id_ = Gio::DBus::own_name(Gio::DBus::BUS_TYPE_SESSION,
                                                 TOUCHSCREEN_DBUS_NAME,
                                                 sigc::mem_fun(this, &TouchscreenManager::on_bus_acquired),
                                                 sigc::mem_fun(this, &TouchscreenManager::on_name_acquired),
                                                 sigc::mem_fun(this, &TouchscreenManager::on_name_lost));
}

void TouchscreenManager::initSettings()
{
    try
    {
        this->settings_ = Gio::Settings::create(TOUCHSCREEN_SCHEMA_ID);
    }
    catch (const Glib::Error &e)
    {
        KLOG_WARNING_INPUTDEVICES("Failed to create touchscreen settings: %s.", e.what().c_str());
        return;
    }

    if (!this->settings_)
    {
        KLOG_WARNING_INPUTDEVICES("Failed to create touchscreen settings.");
        return;
    }

    this->loadConfigFromSettings();

    // 初始化完成后才连接配置通知，避免加载 Schema 值时产生属性通知。
    this->settings_connection_ = this->settings_->signal_changed().connect(
        sigc::mem_fun(this, &TouchscreenManager::onSettingsChanged));
}

void TouchscreenManager::initHoldGrabber(const XInputDeviceState &device_state)
{
    if (!this->settings_)
    {
        return;
    }

    if (!this->hold_grabber_.init(this->hold_delay_, this->hold_tolerance_, device_state))
    {
        KLOG_WARNING_INPUTDEVICES("Failed to initialize touch hold, long press is disabled.");
        return;
    }

    this->hold_grabber_.setEnabled(this->hold_enabled_);
}

void TouchscreenManager::initCursor()
{
    if (!this->settings_)
    {
        return;
    }

    this->external_mouse_monitor_ready_ = this->external_mouse_monitor_.start();
    if (this->external_mouse_monitor_ready_)
    {
        this->external_mouse_count_connection_ = this->external_mouse_monitor_.signalCountChanged().connect(
            sigc::mem_fun(this, &TouchscreenManager::onExternalMouseCountChanged));
    }
    else
    {
        KLOG_WARNING_INPUTDEVICES("Failed to start external mouse monitor, cursor will stay visible.");
    }

    this->cursor_.init(this->auto_hide_,
                       this->has_touchscreen_,
                       this->external_mouse_monitor_ready_,
                       this->external_mouse_monitor_.hasExternalMouse());
}

void TouchscreenManager::loadConfigFromSettings()
{
    this->hold_enabled_ = this->settings_->get_boolean(TOUCHSCREEN_SCHEMA_HOLD_ENABLED);
    this->hold_delay_ = this->settings_->get_int(TOUCHSCREEN_SCHEMA_HOLD_DELAY);
    this->hold_tolerance_ = this->settings_->get_int(TOUCHSCREEN_SCHEMA_HOLD_TOLERANCE);
    this->auto_hide_ = this->settings_->get_boolean(TOUCHSCREEN_SCHEMA_CURSOR_AUTO_HIDE);
}

void TouchscreenManager::onExternalMouseCountChanged(gint32 value)
{
    KLOG_DEBUG_INPUTDEVICES("External mouse count changed to %d.", value);

    this->cursor_.setExternalMouseState(this->external_mouse_monitor_ready_,
                                        this->external_mouse_monitor_.hasExternalMouse());
}

void TouchscreenManager::onDeviceChanged()
{
    // 设备热插拔后一次查询设备状态，再分发到长按设备集合、光标和 D-Bus。
    XInputDeviceState device_state;
    if (!XInputHelper::query_device_state(device_state))
    {
        KLOG_WARNING_INPUTDEVICES("Failed to query XInput device state on device change.");
        return;
    }
    KLOG_DEBUG_INPUTDEVICES("Detected direct touch device: %d.", device_state.has_touchscreen);

    if (device_state.has_touchscreen != this->has_touchscreen_)
    {
        this->has_touchscreen_ = device_state.has_touchscreen;

        // 光标显隐依赖触摸屏存在状态；长按设备集合由下方 refreshDevices 刷新。
        this->cursor_.setHasTouchscreen(this->has_touchscreen_);

        // 触发 D-Bus 属性通知。
        this->has_touchscreen_set(this->has_touchscreen_);
    }

    this->hold_grabber_.refreshDevices(device_state);
}

void TouchscreenManager::onSettingsChanged(const Glib::ustring &key)
{
    switch (shash(key.c_str()))
    {
    case CONNECT(TOUCHSCREEN_SCHEMA_HOLD_ENABLED, _hash):
        this->hold_enabled_set(this->settings_->get_boolean(key));
        break;
    case CONNECT(TOUCHSCREEN_SCHEMA_HOLD_DELAY, _hash):
        this->hold_delay_set(this->settings_->get_int(key));
        break;
    case CONNECT(TOUCHSCREEN_SCHEMA_HOLD_TOLERANCE, _hash):
        this->hold_tolerance_set(this->settings_->get_int(key));
        break;
    case CONNECT(TOUCHSCREEN_SCHEMA_CURSOR_AUTO_HIDE, _hash):
        this->auto_hide_set(this->settings_->get_boolean(key));
        break;
    default:
        break;
    }
}

void TouchscreenManager::on_bus_acquired(const Glib::RefPtr<Gio::DBus::Connection> &connection,
                                         Glib::ustring name)
{
    if (!connection)
    {
        KLOG_WARNING_INPUTDEVICES("Failed to connect dbus with %s", name.c_str());
        return;
    }

    try
    {
        this->object_register_id_ = this->register_object(connection, TOUCHSCREEN_OBJECT_PATH);
    }
    catch (const Glib::Error &e)
    {
        KLOG_WARNING_INPUTDEVICES("Register object_path %s fail: %s.", TOUCHSCREEN_OBJECT_PATH, e.what().c_str());
    }
}

void TouchscreenManager::on_name_acquired(const Glib::RefPtr<Gio::DBus::Connection> &connection,
                                          Glib::ustring name)
{
    KLOG_DEBUG_INPUTDEVICES("Success to register dbus name: %s", name.c_str());
}

void TouchscreenManager::on_name_lost(const Glib::RefPtr<Gio::DBus::Connection> &connection,
                                      Glib::ustring name)
{
    KLOG_WARNING_INPUTDEVICES("Failed to register dbus name: %s", name.c_str());
}
}  // namespace Kiran
