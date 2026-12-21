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

#include "lib/base/base.h"

#include <X11/Xlib.h>
#include <X11/extensions/XInput2.h>
#include <gdk/gdk.h>

#include <cstdint>
#include <map>
#include <set>

#include "plugins/inputdevices/common/xinput-helper.h"
#include "plugins/inputdevices/touchscreen/hold/hold-recognizer.h"
#include "plugins/inputdevices/touchscreen/hold/x-test-click-injector.h"

namespace Kiran
{
/**
 * X11 触摸长按适配层。
 *
 * 负责 X11 抓取、设备映射、事件转换、触摸仲裁和平台动作执行。
 * 长按参数、候选状态和定时器由 HoldRecognizer 维护；
 * 接受/拒绝判断、失败重试和右键注入由本类负责。
 */
class X11HoldGrabber
{
public:
    X11HoldGrabber();
    ~X11HoldGrabber();

    bool init(int delay_ms, double tolerance_px, const XInputDeviceState &device_state);
    void shutdown();

    void setEnabled(bool enabled);
    void setDelay(int delay_ms);
    void setTolerance(double tolerance_px);

    // 设备状态和热插拔事件由 Manager 统一查询并下发。
    void refreshDevices(const XInputDeviceState &device_state);

private:
    struct TouchSequence
    {
        bool tracked = false;          // X11 是否仍在跟踪这个触摸序列
        uint64_t sequence_id = 0;
        int device_id = 0;             // XIAllowTouchEvents 使用的 master pointer id
        int source_id = 0;             // 事件来源设备 id，用于判断设备是否仍然存在
        uint32_t touch_id = 0;
        bool release_pending = false;  // 拒绝失败，等待后续重试
    };

    static GdkFilterReturn onXEvent(GdkXEvent *xevent, GdkEvent *event, gpointer data);
    GdkFilterReturn handleXEvent(int evtype, XIDeviceEvent *event);

    void applyDeviceState(const XInputDeviceState &device_state);
    void ensureGrab();
    void ungrabAll();

    void onTouchBegin(XIDeviceEvent *event);
    void onTouchUpdate(XIDeviceEvent *event);
    void onTouchEnd(XIDeviceEvent *event);

    void onHoldRecognized(uint64_t sequence_id, double x, double y);
    void onHoldCancelled(uint64_t sequence_id, const char *reason);

    // 取消当前未决长按候选；已取消但仍待释放的触摸会再次尝试释放。
    void cancelPendingTouch(const char *reason);
    // 对当前触摸序列执行一次 reject。
    void rejectCurrentTouch(const char *reason);
    // 对 RELEASE_PENDING 触摸再次尝试释放。
    void retryRelease(const char *reason);
    // 物理 TouchEnd 已到达，尝试释放并回收槽位。
    void releaseOnTouchEnd(const char *reason);
    // 源设备已消失的触摸不会再收到 TouchEnd，回收当前槽位。
    void dropStaleTouch();
    bool deviceExists(int device_id) const;
    void rejectRawTouch(int device_id, uint32_t touch_id, const char *reason);
    int resolveMasterDeviceId(int device_id) const;
    bool allowTouch(int device_id, uint32_t touch_id, bool accept, const char *reason);
    void injectRightClick(double x, double y);

private:
    Display *display_ = nullptr;
    Window root_ = None;
    int xi_opcode_ = 0;

    bool initialized_ = false;
    bool enabled_ = true;
    bool has_touchscreen_ = false;

    // 当前被 X11 跟踪的触摸序列资源
    TouchSequence touch_;
    uint64_t next_sequence_id_ = 1;

    std::set<int> master_pointer_ids_;
    std::set<int> grabbed_master_ids_;
    std::map<int, int> slave_to_master_;

    HoldRecognizer hold_recognizer_;
    XTestClickInjector click_injector_;
};
}  // namespace Kiran
