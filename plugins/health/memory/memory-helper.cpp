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
#include <QHash>
#include <QList>

namespace
{
constexpr char kMeminfoPath[] = "/proc/meminfo";
constexpr quint64 kKbToBytes = 1024ULL;
}  // namespace

namespace Kiran
{

quint64 MemoryPolicy::threshold(quint64 total, const Config &config)
{
    const quint64 byPercent = static_cast<quint64>(static_cast<double>(total) * config.lowPercent);
    return qMax(byPercent, config.lowBytesFloor);
}

bool MemoryPolicy::isLow(const Sample &sample, const Config &config)
{
    if (sample.total == 0)
        return false;
    return sample.available <= threshold(sample.total, config);
}

MemoryPolicy::Decision MemoryPolicy::evaluate(const Sample &sample, const Config &config, const State &state)
{
    Decision decision;
    decision.next = state;
    decision.low = isLow(sample, config);

    if (!decision.low)
    {
        /* 只有回升过恢复线才清除状态，避免在阈值附近反复提示 */
        const quint64 recoverAt = static_cast<quint64>(static_cast<double>(sample.total) * config.recoverPercent);
        if (sample.available > recoverAt)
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
        const quint64 dropNeeded = static_cast<quint64>(static_cast<double>(sample.total) * config.notifyAgainPercent);
        const quint64 drop = state.lastNotifiedAvailable > sample.available
                                 ? state.lastNotifiedAvailable - sample.available
                                 : 0;
        const qint64 elapsed = sample.now - state.lastNotifyTime;
        notifyAgain = (drop >= dropNeeded) && (elapsed >= config.minNotifyInterval);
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


bool readMemoryInfoFromFile(const QString &path, MemoryInfo *info, QString *error)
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
            *error = QStringLiteral("MemTotal is missing in /proc/meminfo");
        return false;
    }

    quint64 memAvailable = values.value(QStringLiteral("MemAvailable"));
    if (memAvailable == 0)
    {
        /* MemAvailable 自 3.14 起提供，缺失时按 MemFree + 可回收缓存估算 */
        memAvailable = values.value(QStringLiteral("MemFree")) +
                       values.value(QStringLiteral("Buffers")) +
                       values.value(QStringLiteral("Cached")) +
                       values.value(QStringLiteral("SReclaimable"));
    }

    info->total = memTotal * kKbToBytes;
    info->available = qMin(memAvailable, memTotal) * kKbToBytes;
    info->swapTotal = values.value(QStringLiteral("SwapTotal")) * kKbToBytes;
    info->swapFree = values.value(QStringLiteral("SwapFree")) * kKbToBytes;
    return true;
}

bool readMemoryInfo(MemoryInfo *info, QString *error)
{
    return readMemoryInfoFromFile(QString::fromLatin1(kMeminfoPath), info, error);
}

}  // namespace Kiran
