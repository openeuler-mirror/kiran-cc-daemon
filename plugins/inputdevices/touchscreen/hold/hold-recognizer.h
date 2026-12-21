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

#include <cstdint>
#include <functional>
#include <sigc++/sigc++.h>

namespace Kiran
{
/**
 * 单指长按手势识别器。
 *
 * 只接收平台无关的触摸开始、移动、结束和取消事件，并报告长按成立或取消。
 * 不依赖 X11/Wayland，不负责抓取、触摸仲裁、失败重试或右键注入。
 */
class HoldRecognizer
{
public:
    using RecognizedCallback = std::function<void(uint64_t sequence_id, double x, double y)>;
    using CancelledCallback = std::function<void(uint64_t sequence_id, const char *reason)>;

    HoldRecognizer(int delay_ms, double tolerance_px);
    ~HoldRecognizer();

    void setCallbacks(RecognizedCallback recognized, CancelledCallback cancelled);
    void clearCallbacks();

    bool setDelay(int delay_ms);
    bool setTolerance(double tolerance_px);

    // 返回 true 表示已进入长按候选，返回 false 表示本次触摸不参与长按识别。
    bool onTouchBegin(uint64_t sequence_id, double x, double y);
    void onTouchMove(uint64_t sequence_id, double x, double y);
    void onTouchEnd(uint64_t sequence_id, const char *reason = "lift before timeout");
    void onTouchCancel(uint64_t sequence_id, const char *reason = "touch cancelled");

private:
    enum class State
    {
        IDLE,
        CANDIDATE,
    };

    bool onTimeout();
    void scheduleTimer();
    void cancelTimer();
    void cancelCandidate(const char *reason);

private:
    int delay_ms_;
    double tolerance_px_;

    State state_ = State::IDLE;
    uint64_t sequence_id_ = 0;
    double start_x_ = 0;
    double start_y_ = 0;
    double x_ = 0;
    double y_ = 0;

    sigc::connection timeout_;
    RecognizedCallback recognized_;
    CancelledCallback cancelled_;
};
}  // namespace Kiran
