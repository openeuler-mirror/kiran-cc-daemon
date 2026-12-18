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

#include <QtTest>

#include "plugins/health/memory/memory-helper.h"

using namespace Kiran;

namespace
{
constexpr quint64 kMib = 1024ULL * 1024ULL;
constexpr quint64 kGib = kMib * 1024ULL;

MemoryPolicy::Sample makeSample(quint64 total, quint64 available, qint64 now)
{
    MemoryPolicy::Sample sample;
    sample.total = total;
    sample.available = available;
    sample.now = now;
    return sample;
}

MemoryPolicy::State makeState(bool notified, qint64 notifyTime, quint64 notifiedAvailable)
{
    MemoryPolicy::State state;
    state.notified = notified;
    state.lastNotifyTime = notifyTime;
    state.lastNotifiedAvailable = notifiedAvailable;
    return state;
}
}  // namespace

class TestMemoryPolicy : public QObject
{
    Q_OBJECT

private slots:
    void testThresholdOnSmallMachine();
    void testThresholdOnLargeMachine();
    void testThresholdOnTinyMachine();
    void testFirstNotifyThenThrottle();
    void testRecoveryHysteresis();
    void testZeroTotal();
};

void TestMemoryPolicy::testThresholdOnSmallMachine()
{
    const MemoryPolicy::Config config;

    /* 2 GiB：百分比 10%（约 205 MiB）大于 200 MiB 下限，取下限之上的百分比值 */
    QVERIFY(!MemoryPolicy::isLow(makeSample(2 * kGib, 250 * kMib, 0), config));
    QVERIFY(MemoryPolicy::isLow(makeSample(2 * kGib, 200 * kMib, 0), config));
    QVERIFY(MemoryPolicy::threshold(2 * kGib, config) < kMib * 210);
}

void TestMemoryPolicy::testThresholdOnLargeMachine()
{
    const MemoryPolicy::Config config;

    /* 64 GiB：百分比算出 6.4 GiB，远大于 200 MiB 下限 */
    QVERIFY(!MemoryPolicy::isLow(makeSample(64 * kGib, 7 * kGib, 0), config));
    QVERIFY(MemoryPolicy::isLow(makeSample(64 * kGib, 6 * kGib, 0), config));
}

void TestMemoryPolicy::testThresholdOnTinyMachine()
{
    const MemoryPolicy::Config config;

    /* 512 MiB：百分比只有约 51 MiB，由 200 MiB 下限保底 */
    QVERIFY(!MemoryPolicy::isLow(makeSample(512 * kMib, 250 * kMib, 0), config));
    QVERIFY(MemoryPolicy::isLow(makeSample(512 * kMib, 200 * kMib, 0), config));
}

void TestMemoryPolicy::testFirstNotifyThenThrottle()
{
    const MemoryPolicy::Config config;
    MemoryPolicy::State state;

    MemoryPolicy::Decision decision = MemoryPolicy::evaluate(makeSample(2 * kGib, 199 * kMib, 1000), config, state);
    QVERIFY(decision.low);
    QVERIFY(decision.notify);
    QVERIFY(decision.next.notified);
    state = decision.next;

    /* 可用量只降 1 MiB，未达到再次提示的 2% */
    decision = MemoryPolicy::evaluate(makeSample(2 * kGib, 198 * kMib, 1010), config, state);
    QVERIFY(!decision.notify);
    state = decision.next;

    /* 下降 49 MiB 但间隔不足 5 分钟 */
    decision = MemoryPolicy::evaluate(makeSample(2 * kGib, 150 * kMib, 1100), config, state);
    QVERIFY(!decision.notify);
    state = decision.next;

    /* 间隔满足后再次提示 */
    decision = MemoryPolicy::evaluate(makeSample(2 * kGib, 150 * kMib, 1000 + 301), config, state);
    QVERIFY(decision.notify);
}

void TestMemoryPolicy::testRecoveryHysteresis()
{
    const MemoryPolicy::Config config;
    const MemoryPolicy::State state = makeState(true, 1000, 150 * kMib);

    /* 回升到 250 MiB：高于阈值、低于恢复线 15%（约 307 MiB），状态保留 */
    MemoryPolicy::Decision decision = MemoryPolicy::evaluate(makeSample(2 * kGib, 250 * kMib, 2000), config, state);
    QVERIFY(!decision.low);
    QVERIFY(!decision.notify);
    QVERIFY(decision.next.notified);

    /* 回升到恢复线以上才清除状态 */
    decision = MemoryPolicy::evaluate(makeSample(2 * kGib, 400 * kMib, 2000), config, state);
    QVERIFY(!decision.notify);
    QVERIFY(!decision.next.notified);
    QCOMPARE(decision.next.lastNotifiedAvailable, static_cast<quint64>(0));
}

void TestMemoryPolicy::testZeroTotal()
{
    const MemoryPolicy::Config config;
    const MemoryPolicy::Decision decision = MemoryPolicy::evaluate(makeSample(0, 0, 0), config, MemoryPolicy::State());
    QVERIFY(!decision.low);
    QVERIFY(!decision.notify);
}

QTEST_APPLESS_MAIN(TestMemoryPolicy)

#include "test-memory-helper.moc"
