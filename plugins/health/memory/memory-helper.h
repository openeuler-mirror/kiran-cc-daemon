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

#include <QString>
#include <QtGlobal>

namespace Kiran
{

/** 一次内存采样结果，单位字节 */
struct MemoryInfo
{
    quint64 total = 0;      /* MemTotal */
    quint64 available = 0;  /* MemAvailable，老内核上由 MemFree+Buffers+Cached+SReclaimable 估算 */
    quint64 swapTotal = 0;  /* SwapTotal */
    quint64 swapFree = 0;   /* SwapFree */
};

/* /proc 文件 size() 恒为 0，不能用 QTextStream/atEnd 判断结束，整体读取后按行拆分 */
bool readMemoryInfo(MemoryInfo *info, QString *error = nullptr);

/**
 * @brief 从指定 meminfo 格式文件读取内存信息
 * @param path meminfo 文件路径
 * @param info 输出内存信息，单位字节
 * @param error 失败原因
 * @return true 表示读取成功
 */
bool readMemoryInfoFromFile(const QString &path, MemoryInfo *info, QString *error = nullptr);

/**
 * @brief 内存不足的判定与提示节流
 *
 * 判定沿用磁盘空间插件 checkShouldNotify 的思路：可用内存低于阈值时提示一次，
 * 之后要等可用量再降 2% 且距上次提示满 5 分钟才再提示，
 * 可用量回升到总量的 15% 以上才清除状态。
 */
class MemoryPolicy
{
public:
    struct Config
    {
        double lowPercent = 0.10;                    /* 阈值百分比，常规场景由它决定 */
        quint64 lowBytesFloor = 200ULL * 1024 * 1024; /* 阈值下限 200 MiB，小内存机器上保底 */
        double recoverPercent = 0.15;                 /* 回升到总量的多少比例算恢复 */
        double notifyAgainPercent = 0.02;             /* 再次提示所需的可用量下降幅度 */
        qint64 minNotifyInterval = 5 * 60;            /* 两次提示最小间隔，秒 */
    };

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

    /** 阈值取"总量的百分点"和"绝对值下限"中较大者 */
    static quint64 threshold(quint64 total, const Config &config);

    /** 当前可用内存是否已低于阈值 */
    static bool isLow(const Sample &sample, const Config &config);

    /** 判定本周期是否需要弹提示 */
    static Decision evaluate(const Sample &sample, const Config &config, const State &state);
};

}  // namespace Kiran
