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

#include <QGSettings>
#include <QTimer>
#include <qt5-log-i.h>

#include <utility>

#include "desktop-notifier.h"

namespace Kiran
{

namespace
{
constexpr char kSchemaId[] = "com.kylinsec.kiran.health.memory";
constexpr int kDefaultIntervalSeconds = 5;
constexpr int kMinIntervalSeconds = 1;
constexpr int kMaxIntervalSeconds = 3600;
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
    if (!m_reader)
    {
        m_reader = [this](MemorySample *sample, QString *error)
        {
            if (!readMemoryInfo(&sample->info, error))
                return false;
            sample->now = m_clock.elapsed() / 1000;
            return true;
        };
    }

    m_settings = new QGSettings(QByteArray(kSchemaId), QByteArray(), this);
    m_timer = new QTimer(this);
    m_notifier = new DesktopNotifier(this);

    connect(m_timer, &QTimer::timeout, this, &MemoryMonitor::onTimerTick);
    connect(m_settings, &QGSettings::changed, this, &MemoryMonitor::onSettingsChanged);

    reloadSettings();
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
    resetState();
    KLOG_INFO() << "memory-monitor: stop monitor";
}

void MemoryMonitor::applyEnabledState()
{
    if (m_running && m_enabled)
    {
        restartTimer();
        checkMemory();
    }
    else
    {
        m_timer->stop();
        resetState();
    }
}

void MemoryMonitor::reloadSettings()
{
    const MemoryPolicy::Config defaults;
    MemoryPolicy::Config config;

    auto readPercent = [this](const QString &key, double fallback) -> double
    {
        const QVariant value = m_settings->get(key);
        if (!value.isValid())
            return fallback;

        const double percent = value.toDouble();
        if (percent <= 0.0 || percent >= 1.0)
        {
            KLOG_WARNING() << "memory-monitor: invalid" << key << percent << ", fallback" << fallback;
            return fallback;
        }
        return percent;
    };

    auto readInt = [this](const QString &key, int fallback, int min, int max) -> int
    {
        const QVariant value = m_settings->get(key);
        if (!value.isValid())
            return fallback;

        const int number = value.toInt();
        if (number < min || number > max)
        {
            KLOG_WARNING() << "memory-monitor: invalid" << key << number << ", fallback" << fallback;
            return fallback;
        }
        return number;
    };

    const QVariant enabled = m_settings->get(QStringLiteral("enabled"));
    m_enabled = enabled.isValid() ? enabled.toBool() : true;

    config.lowPercent = readPercent(QStringLiteral("warning-percent"), defaults.lowPercent);
    config.recoverPercent = readPercent(QStringLiteral("recover-percent"), defaults.recoverPercent);
    config.notifyAgainPercent = readPercent(QStringLiteral("notify-again-percent"), defaults.notifyAgainPercent);

    const int warnMb = readInt(QStringLiteral("warning-mb"), 200, 0, 1048576);
    config.lowBytesFloor = static_cast<quint64>(warnMb) * 1024ULL * 1024ULL;

    const int minNotifyMinutes = readInt(QStringLiteral("min-notify-period"), 5, 1, 10080);
    config.minNotifyInterval = static_cast<qint64>(minNotifyMinutes) * 60;

    /* 恢复线须高于阈值，否则滞回失去意义 */
    if (config.recoverPercent <= config.lowPercent)
        config.recoverPercent = defaults.recoverPercent;

    m_config = config;
    m_intervalSeconds = readInt(QStringLiteral("check-interval-seconds"), kDefaultIntervalSeconds,
                                kMinIntervalSeconds, kMaxIntervalSeconds);

    KLOG_INFO() << "memory-monitor: settings reloaded, warning=" << m_config.lowPercent
                << "warning-floor=" << m_config.lowBytesFloor
                << "recover=" << m_config.recoverPercent
                << "interval=" << m_intervalSeconds
                << "enabled=" << m_enabled;
}

void MemoryMonitor::restartTimer()
{
    m_timer->start(m_intervalSeconds * 1000);
}

void MemoryMonitor::resetState()
{
    m_state = MemoryPolicy::State();
}

void MemoryMonitor::onTimerTick()
{
    checkMemory();
}

void MemoryMonitor::onSettingsChanged(const QString &key)
{
    KLOG_INFO() << "memory-monitor: settings changed:" << key;
    reloadSettings();
    if (m_running)
        applyEnabledState();
}

void MemoryMonitor::checkMemory()
{
    if (!m_running || !m_enabled)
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
