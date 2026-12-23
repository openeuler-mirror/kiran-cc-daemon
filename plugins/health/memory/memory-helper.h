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

#pragma once

#include <QObject>
#include <QString>
#include <QtGlobal>

class QGSettings;

namespace Kiran
{

/** memory 子插件配置 */
class MemoryConfig : public QObject
{
    Q_OBJECT

public:
    explicit MemoryConfig(QObject* parent = nullptr);
    void updateThresholds(quint64 totalBytes);

    bool getEnabled() const { return m_enabled; }
    int getCheckIntervalSeconds() const { return m_checkIntervalSeconds; }
    qint64 getMinNotifyIntervalSeconds() const { return m_minNotifyIntervalSeconds; }
    quint64 getWarningThresholdBytes() const { return m_warningThresholdBytes; }
    quint64 getRecoverThresholdBytes() const { return m_recoverThresholdBytes; }
    quint64 getNotifyAgainDropBytes() const { return m_notifyAgainDropBytes; }

signals:
    void changed();

private slots:
    void onSettingsChanged(const QString& key);

private:
    void init();
    void load();
    QGSettings* m_settings = nullptr;

    bool m_enabled;
    int m_checkIntervalSeconds;
    double m_warningPercent;
    quint64 m_warningFloorBytes;
    double m_recoverPercent;
    double m_recoverGapPercent; /* 恢复阈值相对告警阈值多出的比例 */
    double m_notifyAgainPercent;
    qint64 m_minNotifyIntervalSeconds;

    /* 按配置和总内存计算的阈值 */
    quint64 m_totalMemoryBytes;
    quint64 m_warningThresholdBytes;
    quint64 m_recoverThresholdBytes;
    quint64 m_notifyAgainDropBytes;
};

/** 一次内存采样结果，单位字节 */
struct MemoryInfo
{
    quint64 total = 0;      /* MemTotal */
    quint64 available = 0;  /* MemAvailable，老内核上由 MemFree+Buffers+Cached+SReclaimable 估算 */
    quint64 swapTotal = 0;  /* SwapTotal */
    quint64 swapFree = 0;   /* SwapFree */
};

bool readMemoryInfo(const QString &path, MemoryInfo *info, QString *error = nullptr);

/** 内存不足判定与提示节流 */
class MemoryPolicy
{
public:
    struct Sample
    {
        quint64 total = 0;
        quint64 available = 0;
        qint64 now = 0; /* 单调时钟秒数 */
    };

    struct State
    {
        bool notified = false;
        qint64 lastNotifyTime = 0;
        quint64 lastNotifiedAvailable = 0;
    };

    struct Decision
    {
        bool low = false;
        bool notify = false;
        /* 提示成功后用 next 覆盖状态；提示失败时保留原状态，下个周期重试 */
        State next;
    };

    /** 当前可用内存是否已低于阈值，缓存阈值需先按当前总内存更新 */
    static bool isLow(const Sample &sample, const MemoryConfig &config);

    /** 判定本周期是否需要弹提示，缓存阈值需先按当前总内存更新 */
    static Decision evaluate(const Sample &sample, const MemoryConfig &config, const State &state);
};

}  // namespace Kiran
