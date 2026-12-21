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

#include "plugins/inputdevices/touchscreen/hold/x11-hold-grabber.h"

#include <gdk/gdkx.h>

#include "lib/base/base.h"

namespace Kiran
{
X11HoldGrabber::X11HoldGrabber()
    : hold_recognizer_(0, 0)
{
}

X11HoldGrabber::~X11HoldGrabber()
{
    this->shutdown();
}

bool X11HoldGrabber::init(int delay_ms, double tolerance_px, const XInputDeviceState &device_state)
{
    RETURN_VAL_IF_TRUE(this->initialized_, true);

    if (!this->hold_recognizer_.setDelay(delay_ms) ||
        !this->hold_recognizer_.setTolerance(tolerance_px))
    {
        return false;
    }

    this->display_ = GDK_DISPLAY_XDISPLAY(gdk_display_get_default());
    if (this->display_ == nullptr)
    {
        KLOG_WARNING_INPUTDEVICES("Failed to get X display for touch grabber.");
        return false;
    }

    this->root_ = DefaultRootWindow(this->display_);

    // query_device_state() 已完成 XInput 扩展和 XI2.2 协商。
    this->xi_opcode_ = device_state.xi_opcode;
    if (this->xi_opcode_ <= 0)
    {
        KLOG_WARNING_INPUTDEVICES("XInput device state is unavailable.");
        return false;
    }

    if (!this->click_injector_.init(this->display_, this->root_))
    {
        KLOG_WARNING_INPUTDEVICES("Failed to initialize XTEST click injector.");
        return false;
    }

    this->hold_recognizer_.setCallbacks(
        [this](uint64_t sequence_id, double x, double y) {
            this->onHoldRecognized(sequence_id, x, y);
        },
        [this](uint64_t sequence_id, const char *reason) {
            this->onHoldCancelled(sequence_id, reason);
        });

    this->initialized_ = true;
    this->enabled_ = true;

    // 通过 GDK filter 接收 XI2 触摸事件，事件数据由 GDK 统一管理。
    gdk_window_add_filter(nullptr, &X11HoldGrabber::onXEvent, this);

    this->applyDeviceState(device_state);
    this->ensureGrab();

    KLOG_INFO_INPUTDEVICES("Touch grabber initialized, touchscreens: %d, grab available: %d.",
                           this->has_touchscreen_ ? 1 : 0,
                           !this->grabbed_master_ids_.empty());
    return true;
}

void X11HoldGrabber::shutdown()
{
    if (!this->initialized_)
    {
        return;
    }

    this->cancelPendingTouch("plugin shutdown");
    gdk_window_remove_filter(nullptr, &X11HoldGrabber::onXEvent, this);

    this->ungrabAll();

    this->touch_ = TouchSequence{};
    this->initialized_ = false;
    this->enabled_ = false;

    this->hold_recognizer_.clearCallbacks();
}

void X11HoldGrabber::setEnabled(bool enabled)
{
    if (!this->initialized_ || this->enabled_ == enabled)
    {
        return;
    }

    this->enabled_ = enabled;
    if (!enabled)
    {
        this->cancelPendingTouch("hold disabled");
        this->ungrabAll();
        return;
    }

    this->ensureGrab();
}

void X11HoldGrabber::setDelay(int delay_ms)
{
    if (!this->initialized_)
    {
        return;
    }

    const bool release_pending = this->touch_.tracked && this->touch_.release_pending;
    if (!this->hold_recognizer_.setDelay(delay_ms))
    {
        return;
    }

    if (release_pending)
    {
        this->retryRelease("hold delay changed");
    }
}

void X11HoldGrabber::setTolerance(double tolerance_px)
{
    if (!this->initialized_)
    {
        return;
    }

    const bool release_pending = this->touch_.tracked && this->touch_.release_pending;
    if (!this->hold_recognizer_.setTolerance(tolerance_px))
    {
        return;
    }

    if (release_pending)
    {
        this->retryRelease("hold tolerance changed");
    }
}

void X11HoldGrabber::refreshDevices(const XInputDeviceState &device_state)
{
    if (!this->initialized_)
    {
        return;
    }

    const bool touchscreen_changed = this->has_touchscreen_ != device_state.has_touchscreen;
    const bool topology_changed = this->master_pointer_ids_ != device_state.master_pointer_ids ||
                                  this->slave_to_master_ != device_state.slave_to_master;
    this->applyDeviceState(device_state);

    // 先回收源设备已消失的触摸，避免后续 cancelPendingTouch 对同一触摸重复 reject。
    // 只有查询成功时才依据设备集合清理失效触摸，避免查询失败误清有效槽位。
    if (device_state.xi_opcode > 0)
    {
        this->dropStaleTouch();
    }
    if (touchscreen_changed)
    {
        this->cancelPendingTouch("touchscreen changed");
    }
    else if (topology_changed)
    {
        this->cancelPendingTouch("device topology changed");
    }

    this->ensureGrab();
}

void X11HoldGrabber::applyDeviceState(const XInputDeviceState &device_state)
{
    this->has_touchscreen_ = device_state.has_touchscreen;
    this->master_pointer_ids_ = device_state.master_pointer_ids;
    this->slave_to_master_ = device_state.slave_to_master;

    for (auto iter = this->grabbed_master_ids_.begin(); iter != this->grabbed_master_ids_.end();)
    {
        if (this->master_pointer_ids_.count(*iter) == 0)
        {
            iter = this->grabbed_master_ids_.erase(iter);
        }
        else
        {
            ++iter;
        }
    }
}

void X11HoldGrabber::ensureGrab()
{
    if (!this->enabled_ || this->display_ == nullptr)
    {
        return;
    }

    // 没有直触设备时不需要抓取，避免影响触摸板等其他指针设备。
    if (!this->has_touchscreen_)
    {
        this->ungrabAll();
        return;
    }

    for (int master_id : this->master_pointer_ids_)
    {
        if (this->grabbed_master_ids_.count(master_id) != 0)
        {
            continue;
        }

        unsigned char mask_bits[XIMaskLen(XI_LASTEVENT)] = {0};
        XIEventMask mask;
        mask.deviceid = XIAllMasterDevices;
        mask.mask_len = sizeof(mask_bits);
        mask.mask = mask_bits;
        XISetMask(mask_bits, XI_TouchBegin);
        XISetMask(mask_bits, XI_TouchUpdate);
        XISetMask(mask_bits, XI_TouchEnd);

        // 被动抓取先把触摸扣留在本插件，再由后续状态机决定接受或拒绝。
        // 返回值表示请求本身是否成功，modifiers.status 表示该修饰符下抓取的结果。
        XIGrabModifiers modifiers;
        modifiers.modifiers = XIAnyModifier;
        modifiers.status = 0;
        Status grab_status = XIGrabTouchBegin(this->display_, master_id, this->root_, False, &mask, 1, &modifiers);

        if (grab_status != Success || modifiers.status != Success)
        {
            KLOG_WARNING_INPUTDEVICES("Failed to grab touch events on master pointer %d, status: %d, modifier status: 0x%x.",
                                      master_id, grab_status, modifiers.status);
            continue;
        }

        this->grabbed_master_ids_.insert(master_id);
        XSync(this->display_, False);
        KLOG_DEBUG_INPUTDEVICES("Touch grab installed on master pointer %d.", master_id);
    }
}

void X11HoldGrabber::ungrabAll()
{
    if (this->display_ == nullptr)
    {
        return;
    }

    for (int master_id : this->grabbed_master_ids_)
    {
        XIGrabModifiers modifiers;
        modifiers.modifiers = XIAnyModifier;
        modifiers.status = 0;
        XIUngrabTouchBegin(this->display_, master_id, this->root_, 1, &modifiers);
    }

    if (!this->grabbed_master_ids_.empty())
    {
        XSync(this->display_, False);
    }

    this->grabbed_master_ids_.clear();
}

GdkFilterReturn X11HoldGrabber::onXEvent(GdkXEvent *xevent, GdkEvent *event, gpointer data)
{
    (void)event;

    auto *grabber = static_cast<X11HoldGrabber *>(data);
    if (grabber == nullptr)
    {
        return GDK_FILTER_CONTINUE;
    }

    auto *xev = static_cast<XEvent *>(xevent);
    if (xev->type != GenericEvent)
    {
        return GDK_FILTER_CONTINUE;
    }

    auto *cookie = &xev->xcookie;
    if (cookie->extension != grabber->xi_opcode_ || cookie->data == nullptr)
    {
        return GDK_FILTER_CONTINUE;
    }

    auto *device_event = static_cast<XIDeviceEvent *>(cookie->data);
    return grabber->handleXEvent(cookie->evtype, device_event);
}

GdkFilterReturn X11HoldGrabber::handleXEvent(int evtype, XIDeviceEvent *event)
{
    switch (evtype)
    {
    case XI_TouchBegin:
        this->onTouchBegin(event);
        break;
    case XI_TouchUpdate:
        this->onTouchUpdate(event);
        break;
    case XI_TouchEnd:
        this->onTouchEnd(event);
        break;
    default:
        break;
    }

    return GDK_FILTER_CONTINUE;
}

void X11HoldGrabber::onTouchBegin(XIDeviceEvent *event)
{
    if (event == nullptr)
    {
        return;
    }

    const uint32_t touch_id = static_cast<uint32_t>(event->detail);
    // sourceid 非 0 时代表真实来源设备；XIAllowTouchEvents 需要 master pointer id。
    const int event_device_id = event->sourceid > 0 ? event->sourceid : event->deviceid;
    const int device_id = this->resolveMasterDeviceId(event_device_id);
    if (!this->enabled_)
    {
        this->rejectRawTouch(device_id, touch_id, "hold disabled");
        return;
    }

    // 第二指落下说明不是单指长按，取消当前候选并交还新的触摸。
    if (this->touch_.tracked)
    {
        this->cancelPendingTouch("second finger");
        this->rejectRawTouch(device_id, touch_id, "second finger");
        return;
    }

    const uint64_t sequence_id = this->next_sequence_id_++;
    if (!this->hold_recognizer_.onTouchBegin(sequence_id, event->root_x, event->root_y))
    {
        this->rejectRawTouch(device_id, touch_id, "hold unavailable");
        return;
    }

    this->touch_ = TouchSequence{};
    this->touch_.tracked = true;
    this->touch_.sequence_id = sequence_id;
    this->touch_.device_id = device_id;
    this->touch_.source_id = event_device_id;
    this->touch_.touch_id = touch_id;

    KLOG_DEBUG_INPUTDEVICES("Touch %u pending on device %d at %.1f,%.1f.",
                            touch_id, device_id, event->root_x, event->root_y);
}

void X11HoldGrabber::onTouchUpdate(XIDeviceEvent *event)
{
    if (event == nullptr)
    {
        return;
    }

    if (!this->touch_.tracked ||
        this->touch_.touch_id != static_cast<uint32_t>(event->detail))
    {
        return;
    }

    this->hold_recognizer_.onTouchMove(this->touch_.sequence_id, event->root_x, event->root_y);
}

void X11HoldGrabber::onTouchEnd(XIDeviceEvent *event)
{
    if (event == nullptr)
    {
        return;
    }

    if (!this->touch_.tracked || this->touch_.touch_id != static_cast<uint32_t>(event->detail))
    {
        return;
    }

    // 物理 TouchEnd 已到达：先通知识别器（候选存在时会产生 Cancelled 回调），
    // 若之前 reject 失败，再进行最后一次释放；无论结果如何都回收序列。
    const bool was_pending = this->touch_.release_pending;
    this->hold_recognizer_.onTouchEnd(this->touch_.sequence_id, "lift before timeout");
    if (was_pending)
    {
        this->releaseOnTouchEnd("lift before timeout");
    }
    else
    {
        this->touch_ = TouchSequence{};
    }
}

void X11HoldGrabber::onHoldRecognized(uint64_t sequence_id, double x, double y)
{
    if (!this->touch_.tracked ||
        this->touch_.sequence_id != sequence_id)
    {
        return;
    }

    // 达到长按时间，接受触摸并消费该序列。
    if (!this->allowTouch(this->touch_.device_id, this->touch_.touch_id, true, "hold timeout"))
    {
        // 接受失败后放弃候选；若拒绝也失败则进入 RELEASE_PENDING，等待 TouchEnd 继续释放。
        this->rejectCurrentTouch("accept failed");
        return;
    }

    this->touch_.release_pending = false;
    this->injectRightClick(x, y);
}

void X11HoldGrabber::onHoldCancelled(uint64_t sequence_id, const char *reason)
{
    if (!this->touch_.tracked ||
        this->touch_.sequence_id != sequence_id)
    {
        return;
    }

    this->rejectCurrentTouch(reason);
}

void X11HoldGrabber::cancelPendingTouch(const char *reason)
{
    if (!this->touch_.tracked)
    {
        return;
    }

    const bool was_pending = this->touch_.release_pending;
    this->hold_recognizer_.onTouchCancel(this->touch_.sequence_id, reason);
    if (was_pending)
    {
        this->retryRelease(reason);
    }
}

void X11HoldGrabber::rejectCurrentTouch(const char *reason)
{
    if (!this->touch_.tracked)
    {
        return;
    }

    if (this->allowTouch(this->touch_.device_id, this->touch_.touch_id, false, reason))
    {
        this->touch_.release_pending = false;
    }
    else
    {
        this->touch_.release_pending = true;
    }
}

void X11HoldGrabber::retryRelease(const char *reason)
{
    if (!this->touch_.tracked || !this->touch_.release_pending)
    {
        return;
    }

    if (this->allowTouch(this->touch_.device_id, this->touch_.touch_id, false, reason))
    {
        this->touch_.release_pending = false;
    }
}

void X11HoldGrabber::releaseOnTouchEnd(const char *reason)
{
    if (!this->touch_.tracked)
    {
        return;
    }

    this->allowTouch(this->touch_.device_id, this->touch_.touch_id, false, reason);
    this->touch_ = TouchSequence{};
}

void X11HoldGrabber::dropStaleTouch()
{
    if (!this->touch_.tracked || this->deviceExists(this->touch_.source_id))
    {
        return;
    }

    // 源设备已移除或不再绑定，物理 TouchEnd 不会再到达，必须回收槽位。
    const bool was_pending = this->touch_.release_pending;
    KLOG_DEBUG_INPUTDEVICES("Drop stale touch %u on device %d, source device %d removed.",
                            this->touch_.touch_id, this->touch_.device_id, this->touch_.source_id);
    this->hold_recognizer_.onTouchEnd(this->touch_.sequence_id, "source device removed");
    if (was_pending)
    {
        this->releaseOnTouchEnd("source device removed");
    }
    else
    {
        this->touch_ = TouchSequence{};
    }
}

bool X11HoldGrabber::deviceExists(int device_id) const
{
    return this->master_pointer_ids_.count(device_id) != 0 ||
           this->slave_to_master_.count(device_id) != 0;
}

void X11HoldGrabber::rejectRawTouch(int device_id, uint32_t touch_id, const char *reason)
{
    this->allowTouch(device_id, touch_id, false, reason);
}

int X11HoldGrabber::resolveMasterDeviceId(int device_id) const
{
    if (this->master_pointer_ids_.count(device_id) != 0)
    {
        return device_id;
    }

    auto iter = this->slave_to_master_.find(device_id);
    if (iter != this->slave_to_master_.end() && this->master_pointer_ids_.count(iter->second) != 0)
    {
        return iter->second;
    }

    // 单 master pointer 是常见场景，无法映射时直接使用它。
    if (this->master_pointer_ids_.size() == 1)
    {
        return *this->master_pointer_ids_.begin();
    }

    return device_id;
}

bool X11HoldGrabber::allowTouch(int device_id, uint32_t touch_id, bool accept, const char *reason)
{
    const char *action_reason = reason == nullptr ? "hold action" : reason;

    auto *gdk_display = gdk_display_get_default();
    if (gdk_display != nullptr)
    {
        gdk_x11_display_error_trap_push(gdk_display);
    }

    Status status = XIAllowTouchEvents(this->display_, device_id, touch_id, this->root_,
                                       accept ? XIAcceptTouch : XIRejectTouch);
    XSync(this->display_, False);

    int error = 0;
    if (gdk_display != nullptr)
    {
        error = gdk_x11_display_error_trap_pop(gdk_display);
    }

    if (error != 0 || status != Success)
    {
        KLOG_WARNING_INPUTDEVICES("Failed to %s touch %u on device %d: %s, status: %d, error: %d.",
                                  accept ? "accept" : "reject", touch_id, device_id,
                                  action_reason, status, error);
        return false;
    }

    if (accept)
    {
        KLOG_DEBUG_INPUTDEVICES("Touch %u accepted as hold.", touch_id);
    }
    else
    {
        KLOG_DEBUG_INPUTDEVICES("Touch %u on device %d rejected: %s.",
                                touch_id, device_id, action_reason);
    }

    return true;
}

void X11HoldGrabber::injectRightClick(double x, double y)
{
    this->click_injector_.injectRightClick(static_cast<int>(x), static_cast<int>(y));
}
}  // namespace Kiran
