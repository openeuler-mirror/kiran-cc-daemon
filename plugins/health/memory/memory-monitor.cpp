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
 * Author:    gaobo <gaobo@kylinsec.com.cn>
 */

#include "memory-monitor.h"

#include <QTimer>
#include <qt5-log-i.h>

#include <utility>

#include "desktop-notifier.h"

namespace Kiran
{

namespace
{
constexpr qint64 kFailureLogInterval = 60;

QString formatSize(quint64 bytes)
{
    constexpr double kKib = 1024.0;
    constexpr double kMib = kKib * 1024.0;
    constexpr double kGib = kMib * 1024.0;

    if (bytes >= static_cast<quint64>(kGib))
        return QString::number(static_cast<double>(bytes) / kGib, 'f', 1) + QStringLiteral(" GiB");
    if (bytes >= static_cast<quint64>(kMib))
        return QString::number(static_cast<double>(bytes) / kMib, 'f', 1) + QStringLiteral(" MiB");
    return QString::number(static_cast<double>(bytes) / kKib, 'f', 1) + QStringLiteral(" KiB");
}

}  // namespace

MemoryMonitor::MemoryMonitor(MemorySampleReader reader, QObject *parent) : QObject(parent), m_reader(std::move(reader))
{
    m_clock.start();

    m_timer = new QTimer(this);
    m_notifier = new DesktopNotifier(this);

    connect(m_timer, &QTimer::timeout, this, &MemoryMonitor::onTimerTick);
    connect(&m_config, &MemoryConfig::changed, this, &MemoryMonitor::onConfigChanged);
}

MemoryMonitor::~MemoryMonitor() = default;

void MemoryMonitor::start()
{
    if (m_running)
        return;

    m_running = true;
    KLOG_INFO() << "memory-monitor: start monitor";
    applyEnabledState();
}

void MemoryMonitor::stop()
{
    if (!m_running)
        return;

    m_running = false;
    m_timer->stop();
    m_notifier->close();
    resetState();
    KLOG_INFO() << "memory-monitor: stop monitor";
}

void MemoryMonitor::applyEnabledState()
{
    if (isMonitoring())
    {
        restartTimer();
        checkMemory();
    }
    else
    {
        m_timer->stop();
        m_notifier->close();
        resetState();
    }
}

bool MemoryMonitor::isMonitoring() const
{
    return m_running && m_config.getEnabled();
}

void MemoryMonitor::restartTimer()
{
    m_timer->start(m_config.getCheckIntervalSeconds() * 1000);
}

void MemoryMonitor::resetState()
{
    m_state = MemoryPolicy::State();
}

void MemoryMonitor::onTimerTick()
{
    checkMemory();
}

void MemoryMonitor::onConfigChanged()
{
    if (m_running)
        applyEnabledState();
}

void MemoryMonitor::checkMemory()
{
    if (!isMonitoring())
    {
        resetState();
        return;
    }

    MemorySample sample;
    QString error;
    if (!m_reader(&sample, &error))
    {
        KLOG_WARNING() << "memory-monitor: failed to read memory sample:" << error;
        return;
    }

    m_config.updateThresholds(sample.info.total);

    MemoryPolicy::Sample policySample;
    policySample.total = sample.info.total;
    policySample.available = sample.info.available;
    policySample.now = sample.now;

    const MemoryPolicy::Decision decision = MemoryPolicy::evaluate(policySample, m_config, m_state);
    if (decision.notify)
    {
        /* 提示失败时不提交状态，下一周期重试 */
        if (notifyMemoryLow(sample.info.available))
            m_state = decision.next;
    }
    else
    {
        m_state = decision.next;
    }
}

bool MemoryMonitor::notifyMemoryLow(quint64 available)
{
    const QString title = tr("Memory is running low");
    const QString body = tr("Only %1 of memory is available. "
                            "Save your work and close applications that are not in use.")
                             .arg(formatSize(available));
    const bool ok = m_notifier->show(title, body, QStringLiteral("dialog-warning"), 15000);
    if (!ok)
    {
        const qint64 now = m_clock.elapsed() / 1000;
        if (m_lastFailureLogTime == 0 || now - m_lastFailureLogTime >= kFailureLogInterval)
        {
            KLOG_WARNING() << "memory-monitor: failed to show low memory notification";
            m_lastFailureLogTime = now;
        }
        return false;
    }

    KLOG_INFO() << "memory-monitor: notification shown, available=" << available;
    return true;
}

}  // namespace Kiran
