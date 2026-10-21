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

#include "plugins/inputdevices/touchscreen/hold/hold-recognizer.h"

#include <glibmm/main.h>

#include <cmath>

#include "lib/base/base.h"

namespace Kiran
{
HoldRecognizer::HoldRecognizer(int delay_ms, double tolerance_px)
    : delay_ms_(delay_ms),
      tolerance_px_(tolerance_px)
{
}

HoldRecognizer::~HoldRecognizer()
{
    this->cancelTimer();
}

void HoldRecognizer::setCallbacks(RecognizedCallback recognized, CancelledCallback cancelled)
{
    this->recognized_ = recognized;
    this->cancelled_ = cancelled;
}

void HoldRecognizer::clearCallbacks()
{
    this->recognized_ = RecognizedCallback();
    this->cancelled_ = CancelledCallback();
}

bool HoldRecognizer::setDelay(int delay_ms)
{
    if (delay_ms <= 0)
    {
        KLOG_WARNING_INPUTDEVICES("Ignore invalid hold delay: %d ms.", delay_ms);
        return false;
    }

    this->delay_ms_ = delay_ms;
    this->cancelCandidate("hold delay changed");
    return true;
}

bool HoldRecognizer::setTolerance(double tolerance_px)
{
    if (tolerance_px <= 0)
    {
        KLOG_WARNING_INPUTDEVICES("Ignore invalid hold tolerance: %f px.", tolerance_px);
        return false;
    }

    this->tolerance_px_ = tolerance_px;
    this->cancelCandidate("hold tolerance changed");
    return true;
}

bool HoldRecognizer::onTouchBegin(uint64_t sequence_id, double x, double y)
{
    if (this->state_ != State::IDLE)
    {
        return false;
    }

    if (this->delay_ms_ <= 0)
    {
        return false;
    }

    this->state_ = State::CANDIDATE;
    this->sequence_id_ = sequence_id;
    this->start_x_ = this->x_ = x;
    this->start_y_ = this->y_ = y;

    this->scheduleTimer();
    return true;
}

void HoldRecognizer::onTouchMove(uint64_t sequence_id, double x, double y)
{
    if (this->state_ != State::CANDIDATE || this->sequence_id_ != sequence_id)
    {
        return;
    }

    this->x_ = x;
    this->y_ = y;

    const double delta = std::hypot(this->x_ - this->start_x_, this->y_ - this->start_y_);
    if (delta > this->tolerance_px_)
    {
        this->cancelCandidate("movement beyond tolerance");
    }
}

void HoldRecognizer::onTouchEnd(uint64_t sequence_id, const char *reason)
{
    if (this->state_ != State::CANDIDATE || this->sequence_id_ != sequence_id)
    {
        return;
    }

    this->cancelCandidate(reason == nullptr ? "lift before timeout" : reason);
}

void HoldRecognizer::onTouchCancel(uint64_t sequence_id, const char *reason)
{
    if (this->state_ != State::CANDIDATE || this->sequence_id_ != sequence_id)
    {
        return;
    }

    this->cancelCandidate(reason == nullptr ? "touch cancelled" : reason);
}

bool HoldRecognizer::onTimeout()
{
    if (this->state_ != State::CANDIDATE)
    {
        return false;
    }

    const uint64_t sequence_id = this->sequence_id_;
    const double x = this->x_;
    const double y = this->y_;

    this->state_ = State::IDLE;
    this->sequence_id_ = 0;
    this->cancelTimer();

    if (this->recognized_)
    {
        this->recognized_(sequence_id, x, y);
    }

    return false;
}

void HoldRecognizer::scheduleTimer()
{
    this->cancelTimer();
    this->timeout_ = Glib::signal_timeout().connect(
        sigc::mem_fun(this, &HoldRecognizer::onTimeout), this->delay_ms_);
}

void HoldRecognizer::cancelTimer()
{
    if (this->timeout_.connected())
    {
        this->timeout_.disconnect();
    }
}

void HoldRecognizer::cancelCandidate(const char *reason)
{
    if (this->state_ != State::CANDIDATE)
    {
        return;
    }

    const uint64_t sequence_id = this->sequence_id_;

    this->state_ = State::IDLE;
    this->sequence_id_ = 0;
    this->cancelTimer();

    if (this->cancelled_)
    {
        this->cancelled_(sequence_id, reason == nullptr ? "touch cancelled" : reason);
    }
}
}  // namespace Kiran
