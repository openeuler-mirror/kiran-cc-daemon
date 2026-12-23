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

#include "memory-helper.h"

#include <QFile>
#include <QGSettings>
#include <QHash>
#include <QList>
#include <QString>
#include <QVariant>
#include <qt5-log-i.h>

namespace
{
constexpr char kSchemaId[] = "com.kylinsec.kiran.health.memory";
constexpr bool kDefaultEnabled = true;
constexpr int kDefaultCheckIntervalSeconds = 5;
constexpr double kDefaultWarningPercent = 0.10;
constexpr int kDefaultWarningMb = 200;
constexpr double kDefaultRecoverPercent = 0.15;
constexpr double kDefaultNotifyAgainPercent = 0.02;
constexpr int kDefaultMinNotifyMinutes = 5;
constexpr quint64 kKbToBytes = 1024ULL;
constexpr int kMinCheckIntervalSeconds = 1;
constexpr int kMaxCheckIntervalSeconds = 3600;
constexpr int kMinNotifyPeriodMinutes = 1;
constexpr int kMaxNotifyPeriodMinutes = 10080;
constexpr int kMaxWarningMb = 1048576;
constexpr quint64 kMiB = 1024ULL * 1024ULL;
constexpr qint64 kSecondsPerMinute = 60;
}  // namespace

namespace Kiran
{

MemoryConfig::MemoryConfig(QObject* parent) : QObject(parent)
{
    m_settings = new QGSettings(QByteArray(kSchemaId), QByteArray(), this);
    connect(m_settings, &QGSettings::changed, this, &MemoryConfig::onSettingsChanged);
    init();
    load();
}

void MemoryConfig::init()
{
    m_enabled = kDefaultEnabled;
    m_checkIntervalSeconds = kDefaultCheckIntervalSeconds;
    m_warningPercent = kDefaultWarningPercent;
    m_warningFloorBytes = static_cast<quint64>(kDefaultWarningMb) * kMiB;
    m_recoverPercent = kDefaultRecoverPercent;
    m_recoverGapPercent = kDefaultRecoverPercent - kDefaultWarningPercent;
    m_notifyAgainPercent = kDefaultNotifyAgainPercent;
    m_minNotifyIntervalSeconds = static_cast<qint64>(kDefaultMinNotifyMinutes) * kSecondsPerMinute;
    m_totalMemoryBytes = 0;
    m_warningThresholdBytes = 0;
    m_recoverThresholdBytes = 0;
    m_notifyAgainDropBytes = 0;
}

void MemoryConfig::load()
{
    auto readPercent = [this](const QString& key, double fallback) -> double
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

    auto readInt = [this](const QString& key, int fallback, int min, int max) -> int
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

    const QVariant enabledValue = m_settings->get(QStringLiteral("enabled"));
    m_enabled = enabledValue.isValid() ? enabledValue.toBool() : kDefaultEnabled;

    m_checkIntervalSeconds = readInt(QStringLiteral("check-interval-seconds"), kDefaultCheckIntervalSeconds,
                                     kMinCheckIntervalSeconds, kMaxCheckIntervalSeconds);
    m_warningPercent = readPercent(QStringLiteral("warning-percent"), kDefaultWarningPercent);
    m_recoverPercent = readPercent(QStringLiteral("recover-percent"), kDefaultRecoverPercent);
    m_notifyAgainPercent = readPercent(QStringLiteral("notify-again-percent"), kDefaultNotifyAgainPercent);

    const int warningMb = readInt(QStringLiteral("warning-mb"), kDefaultWarningMb, 0, kMaxWarningMb);
    m_warningFloorBytes = static_cast<quint64>(warningMb) * kMiB;

    const int notifyMinutes = readInt(QStringLiteral("min-notify-period"), kDefaultMinNotifyMinutes,
                                      kMinNotifyPeriodMinutes, kMaxNotifyPeriodMinutes);
    m_minNotifyIntervalSeconds = static_cast<qint64>(notifyMinutes) * kSecondsPerMinute;

    if (m_recoverPercent <= m_warningPercent)
    {
        m_recoverPercent = m_warningPercent + (kDefaultRecoverPercent - kDefaultWarningPercent);
        if (m_recoverPercent >= 1.0)
        {
            m_warningPercent = kDefaultWarningPercent;
            m_recoverPercent = kDefaultRecoverPercent;
        }
        KLOG_WARNING() << "memory-monitor: recover-percent must be greater than warning-percent, fallback"
                       << m_warningPercent << m_recoverPercent;
    }
    m_recoverGapPercent = m_recoverPercent - m_warningPercent;

    /* 使下次按当前配置重新计算阈值 */
    m_totalMemoryBytes = 0;

    KLOG_INFO() << "memory-monitor: settings reloaded, warning=" << m_warningPercent
                << "warning-floor=" << m_warningFloorBytes
                << "recover=" << m_recoverPercent
                << "interval=" << m_checkIntervalSeconds
                << "enabled=" << m_enabled;
}

void MemoryConfig::onSettingsChanged(const QString& key)
{
    KLOG_INFO() << "memory-monitor: settings changed:" << key;
    load();
    emit changed();
}

void MemoryConfig::updateThresholds(quint64 totalBytes)
{
    if (m_totalMemoryBytes == totalBytes)
        return;

    const double total = static_cast<double>(totalBytes);
    m_totalMemoryBytes = totalBytes;
    m_warningThresholdBytes = qMax(static_cast<quint64>(total * m_warningPercent), m_warningFloorBytes);
    m_recoverThresholdBytes = m_warningThresholdBytes + static_cast<quint64>(total * m_recoverGapPercent);
    m_notifyAgainDropBytes = static_cast<quint64>(total * m_notifyAgainPercent);
}

bool MemoryPolicy::isLow(const Sample &sample, const MemoryConfig &config)
{
    if (sample.total == 0)
        return false;
    return sample.available <= config.getWarningThresholdBytes();
}

MemoryPolicy::Decision MemoryPolicy::evaluate(const Sample &sample, const MemoryConfig &config, const State &state)
{
    Decision decision;
    decision.next = state;
    decision.low = isLow(sample, config);

    if (!decision.low)
    {
        /* 只有回升过恢复线才清除状态，避免在阈值附近反复提示 */
        if (sample.available > config.getRecoverThresholdBytes())
        {
            decision.next.notified = false;
            decision.next.lastNotifyTime = 0;
            decision.next.lastNotifiedAvailable = 0;
        }
        return decision;
    }

    const bool firstTime = !state.notified;
    bool notifyAgain = false;
    if (!firstTime)
    {
        const quint64 drop = state.lastNotifiedAvailable > sample.available
                                 ? state.lastNotifiedAvailable - sample.available
                                 : 0;
        const qint64 elapsed = sample.now - state.lastNotifyTime;
        notifyAgain = (drop >= config.getNotifyAgainDropBytes()) &&
                      (elapsed >= config.getMinNotifyIntervalSeconds());
    }

    decision.notify = firstTime || notifyAgain;
    decision.next.notified = true;
    if (decision.notify)
    {
        decision.next.lastNotifyTime = sample.now;
        decision.next.lastNotifiedAvailable = sample.available;
    }

    return decision;
}


/* /proc 文件 size() 恒为 0，不能用 QTextStream/atEnd 判断结束，整体读取后按行拆分 */
bool readMemoryInfo(const QString &path, MemoryInfo *info, QString *error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
    {
        if (error)
            *error = file.errorString();
        return false;
    }

    const QByteArray content = file.readAll();
    file.close();

    QHash<QString, quint64> values;
    const QList<QByteArray> lines = content.split('\n');
    for (const QByteArray &rawLine : lines)
    {
        const QString line = QString::fromLatin1(rawLine);
        const int colon = line.indexOf(QLatin1Char(':'));
        if (colon <= 0)
            continue;

        const QString key = line.left(colon).trimmed();
        const QString number = line.mid(colon + 1).trimmed().section(QLatin1Char(' '), 0, 0);
        bool ok = false;
        const quint64 value = number.toULongLong(&ok);
        if (ok)
            values.insert(key, value);
    }

    const quint64 memTotal = values.value(QStringLiteral("MemTotal"));
    if (memTotal == 0)
    {
        if (error)
            *error = QStringLiteral("MemTotal is missing in meminfo");
        return false;
    }

    quint64 memAvailable = 0;
    const auto availableIt = values.constFind(QStringLiteral("MemAvailable"));
    if (availableIt == values.constEnd())
    {
        /* MemAvailable 自 3.14 起提供，缺失时按 MemFree + 可回收缓存估算 */
        memAvailable = values.value(QStringLiteral("MemFree")) +
                       values.value(QStringLiteral("Buffers")) +
                       values.value(QStringLiteral("Cached")) +
                       values.value(QStringLiteral("SReclaimable"));
    }
    else
    {
        memAvailable = availableIt.value();
    }

    info->total = memTotal * kKbToBytes;
    info->available = qMin(memAvailable, memTotal) * kKbToBytes;
    info->swapTotal = values.value(QStringLiteral("SwapTotal")) * kKbToBytes;
    info->swapFree = values.value(QStringLiteral("SwapFree")) * kKbToBytes;
    return true;
}

}  // namespace Kiran
