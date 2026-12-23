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

#include "disk-space-helper.h"

#include <QGSettings>
#include <QVariant>
#include <QString>
#include <qt5-log-i.h>

namespace Kiran
{

namespace
{
constexpr char kSchemaId[] = "com.kylinsec.kiran.health.disk";
constexpr bool kDefaultEnabled = true;
constexpr double kDefaultFreePercentNotify = 0.05;
constexpr double kDefaultFreePercentNotifyAgain = 0.01;
constexpr int kDefaultFreeSizeGb = 2;
constexpr int kDefaultMinNotifyMinutes = 10;
constexpr int kDefaultCheckIntervalSeconds = 60;
constexpr int kMinCheckIntervalSeconds = 10;
constexpr qint64 kSecondsPerMinute = 60;
}  // namespace

DiskConfig::DiskConfig(QObject* parent) : QObject(parent)
{
    m_settings = new QGSettings(QByteArray(kSchemaId), QByteArray(), this);
    connect(m_settings, &QGSettings::changed, this, &DiskConfig::onSettingsChanged);
    init();
    load();
}

void DiskConfig::init()
{
    m_enabled = kDefaultEnabled;
    m_freePercentNotify = kDefaultFreePercentNotify;
    m_freePercentNotifyAgain = kDefaultFreePercentNotifyAgain;
    m_freeSizeBytes = static_cast<qint64>(kDefaultFreeSizeGb) * DiskSpaceHelper::kGiB;
    m_minNotifyIntervalSeconds = static_cast<qint64>(kDefaultMinNotifyMinutes) * kSecondsPerMinute;
    m_ignorePaths.clear();
    m_checkIntervalSeconds = kDefaultCheckIntervalSeconds;
}

void DiskConfig::load()
{
    const QVariant enabledValue = m_settings->get(QStringLiteral("enabled"));
    m_enabled = enabledValue.isValid() ? enabledValue.toBool() : kDefaultEnabled;

    {
        const double raw = m_settings->get(QStringLiteral("free-percent-notify")).toDouble();
        double norm = kDefaultFreePercentNotify;
        if (!DiskSpaceHelper::normalizeFreePercentInOpen01(raw, kDefaultFreePercentNotify, &norm))
            KLOG_WARNING() << "disk-space: invalid free-percent-notify, fallback" << kDefaultFreePercentNotify;
        m_freePercentNotify = norm;
    }
    {
        const double raw = m_settings->get(QStringLiteral("free-percent-notify-again")).toDouble();
        double norm = kDefaultFreePercentNotifyAgain;
        if (!DiskSpaceHelper::normalizeFreePercentInOpen01(raw, kDefaultFreePercentNotifyAgain, &norm))
            KLOG_WARNING() << "disk-space: invalid free-percent-notify-again, fallback" << kDefaultFreePercentNotifyAgain;
        m_freePercentNotifyAgain = norm;
    }

    const int freeSizeGb = m_settings->get(QStringLiteral("free-size-gb-no-notify")).toInt();
    m_freeSizeBytes = static_cast<qint64>(freeSizeGb) * DiskSpaceHelper::kGiB;
    const int minNotifyMinutes = m_settings->get(QStringLiteral("min-notify-period")).toInt();
    m_minNotifyIntervalSeconds = static_cast<qint64>(minNotifyMinutes) * kSecondsPerMinute;
    m_ignorePaths = m_settings->get(QStringLiteral("ignore-paths")).toStringList();
    m_checkIntervalSeconds = m_settings->get(QStringLiteral("check-interval-seconds")).toInt();
    if (m_checkIntervalSeconds < kMinCheckIntervalSeconds)
    {
        KLOG_WARNING() << "disk-space: invalid check-interval-seconds, fallback" << kDefaultCheckIntervalSeconds;
        m_checkIntervalSeconds = kDefaultCheckIntervalSeconds;
    }

    KLOG_INFO() << "disk-space: settings reloaded, notify=" << m_freePercentNotify
                << "notify-again=" << m_freePercentNotifyAgain
                << "free-size-bytes=" << m_freeSizeBytes
                << "min-notify-sec=" << m_minNotifyIntervalSeconds
                << "ignore-count=" << m_ignorePaths.size()
                << "interval-sec=" << m_checkIntervalSeconds
                << "enabled=" << m_enabled;
}

void DiskConfig::onSettingsChanged(const QString& key)
{
    KLOG_INFO() << "disk-space: settings changed:" << key;
    load();
    emit changed();
}

}  // namespace Kiran
