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

#include "health-test-harness.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QFile>
#include <QGSettings>
#include <QProcess>
#include <QThread>

#include <cerrno>
#include <cstring>
#include <sys/mount.h>

namespace
{
constexpr char kNotifierService[] = "org.freedesktop.Notifications";
constexpr char kNotifierPath[] = "/org/freedesktop/Notifications";
constexpr char kNotifierTestInterface[] = "com.kylinsec.TestHealthNotifier";
constexpr char kDiskSchema[] = "com.kylinsec.kiran.health.disk";
constexpr char kMemorySchema[] = "com.kylinsec.kiran.health.memory";

QString envValue(const char *name)
{
    return QString::fromLocal8Bit(qgetenv(name));
}

/* QGSettings 使用 camelCase 键名，测试侧沿用 schema 的 kebab-case 写法。 */
QString kebabToCamel(const QString &key)
{
    QString result;
    bool upperNext = false;
    for (const QChar character : key)
    {
        if (character == QLatin1Char('-'))
        {
            upperNext = true;
            continue;
        }
        result.append(upperNext ? character.toUpper() : character);
        upperNext = false;
    }
    return result;
}

QString camelToKebab(const QString &key)
{
    QString result;
    for (const QChar character : key)
    {
        if (character.isUpper())
        {
            result.append(QLatin1Char('-'));
            result.append(character.toLower());
        }
        else
        {
            result.append(character);
        }
    }
    return result;
}
}  // namespace

HealthTestHarness *HealthTestHarness::instance()
{
    static HealthTestHarness env;
    return &env;
}

bool HealthTestHarness::init(QString *error)
{
    m_meminfoPath = envValue("HEALTH_TEST_MEMINFO");
    m_statePathA = envValue("HEALTH_TEST_STATE_A");
    m_statePathB = envValue("HEALTH_TEST_STATE_B");
    m_mountPathA = envValue("HEALTH_TEST_MOUNT_A");
    m_mountPathB = envValue("HEALTH_TEST_MOUNT_B");
    m_analyzerOutPath = envValue("HEALTH_TEST_ANALYZER_OUT");
    m_fuseBinary = envValue("HEALTH_TEST_FUSE_BIN");
    m_pluginPath = envValue("HEALTH_TEST_PLUGIN");

#ifdef HEALTH_PLUGIN_PATH
    if (m_pluginPath.isEmpty())
        m_pluginPath = QStringLiteral(HEALTH_PLUGIN_PATH);
#endif

    if (m_pluginPath.isEmpty() || m_meminfoPath.isEmpty() || m_statePathA.isEmpty() ||
        m_statePathB.isEmpty() || m_mountPathA.isEmpty() || m_mountPathB.isEmpty())
    {
        if (error)
            *error = QStringLiteral("health integration test environment variables are incomplete");
        return false;
    }

    if (!QDBusConnection::sessionBus().isConnected())
    {
        if (error)
            *error = QStringLiteral("failed to connect private session bus");
        return false;
    }

    if (!QGSettings::isSchemaInstalled(kDiskSchema) || !QGSettings::isSchemaInstalled(kMemorySchema))
    {
        if (error)
            *error = QStringLiteral("health GSettings schema is not available");
        return false;
    }

    m_diskSettings = new QGSettings(QByteArray(kDiskSchema));
    m_memorySettings = new QGSettings(QByteArray(kMemorySchema));
    return true;
}

QGSettings *HealthTestHarness::settingsFor(const QString &schema) const
{
    return schema == QStringLiteral("disk") ? m_diskSettings : m_memorySettings;
}

void HealthTestHarness::writeMemory(quint64 totalKb, quint64 availableKb, quint64 swapTotalKb, quint64 swapFreeKb, qint64 now)
{
    m_clock = now;

    QFile file(m_meminfoPath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return;
    const QByteArray content = QStringLiteral("MemTotal: %1 kB\n"
                                              "MemAvailable: %2 kB\n"
                                              "SwapTotal: %3 kB\n"
                                              "SwapFree: %4 kB\n")
                                   .arg(totalKb)
                                   .arg(availableKb)
                                   .arg(swapTotalKb)
                                   .arg(swapFreeKb)
                                   .toUtf8();
    file.write(content);
    file.flush();
}

bool HealthTestHarness::readMemorySample(Kiran::MemorySample *sample, QString *error)
{
    Kiran::MemoryInfo info;
    if (!Kiran::readMemoryInfo(m_meminfoPath, &info, error))
        return false;

    sample->info = info;
    sample->now = m_clock;
    return true;
}

void HealthTestHarness::writeDiskState(const QString &path, quint64 blocks, quint64 bavail, quint64 frsize)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return;
    file.write(QStringLiteral("%1 %2 %3\n").arg(blocks).arg(bavail).arg(frsize).toUtf8());
    file.flush();
}

void HealthTestHarness::resetSettings()
{
    for (const QString &key : m_diskSettings->keys())
        m_diskSettings->reset(key);
    for (const QString &key : m_memorySettings->keys())
        m_memorySettings->reset(key);
}

void HealthTestHarness::setDiskEnabled(bool enabled)
{
    m_diskSettings->set(QStringLiteral("enabled"), QVariant(enabled));
}

void HealthTestHarness::setMemoryEnabled(bool enabled)
{
    m_memorySettings->set(QStringLiteral("enabled"), QVariant(enabled));
}

void HealthTestHarness::setDiskInt(const QString &key, int value)
{
    m_diskSettings->set(kebabToCamel(key), QVariant(value));
}

void HealthTestHarness::setDiskDouble(const QString &key, double value)
{
    m_diskSettings->set(kebabToCamel(key), QVariant(value));
}

void HealthTestHarness::setDiskStringList(const QString &key, const QStringList &value)
{
    m_diskSettings->set(kebabToCamel(key), QVariant(value));
}

void HealthTestHarness::setMemoryInt(const QString &key, int value)
{
    m_memorySettings->set(kebabToCamel(key), QVariant(value));
}

void HealthTestHarness::setMemoryDouble(const QString &key, double value)
{
    m_memorySettings->set(kebabToCamel(key), QVariant(value));
}

QVariant HealthTestHarness::setting(const QString &schema, const QString &key) const
{
    QGSettings *settings = settingsFor(schema);
    if (settings == nullptr)
        return QVariant();
    return settings->get(kebabToCamel(key));
}

QStringList HealthTestHarness::settingKeys(const QString &schema) const
{
    QGSettings *settings = settingsFor(schema);
    if (settings == nullptr)
        return QStringList();

    QStringList keys;
    for (const QString &key : settings->keys())
        keys.append(camelToKebab(key));
    keys.sort();
    return keys;
}

void HealthTestHarness::triggerDiskCheck()
{
    const int current = m_diskSettings->get(QStringLiteral("checkIntervalSeconds")).toInt();
    m_diskSettings->set(QStringLiteral("checkIntervalSeconds"), QVariant(current == 10 ? 11 : 10));
}

void HealthTestHarness::triggerMemoryCheck()
{
    const int current = m_memorySettings->get(QStringLiteral("checkIntervalSeconds")).toInt();
    m_memorySettings->set(QStringLiteral("checkIntervalSeconds"), QVariant(current == 1 ? 2 : 1));
}

bool HealthTestHarness::invokeNotifier(const QString &method, const QVariantList &arguments, QVariant *result,
                                   QString *error) const
{
    QDBusMessage call = QDBusMessage::createMethodCall(kNotifierService, kNotifierPath,
                                                       kNotifierTestInterface, method);
    call.setArguments(arguments);
    const QDBusMessage reply = QDBusConnection::sessionBus().call(call, QDBus::Block, 1000);
    if (reply.type() == QDBusMessage::ErrorMessage)
    {
        if (error != nullptr)
            *error = QStringLiteral("notifier 调用 %1 失败：%2 %3")
                         .arg(method, reply.errorName(), reply.errorMessage());
        return false;
    }
    if (reply.type() != QDBusMessage::ReplyMessage)
    {
        if (error != nullptr)
            *error = QStringLiteral("notifier 调用 %1 返回非预期消息类型 %2")
                         .arg(method)
                         .arg(static_cast<int>(reply.type()));
        return false;
    }

    if (result != nullptr)
    {
        const QVariantList replyArguments = reply.arguments();
        *result = replyArguments.isEmpty() ? QVariant() : replyArguments.first();
    }
    return true;
}

bool HealthTestHarness::clearNotifier(QString *error)
{
    return invokeNotifier(QStringLiteral("Clear"), QVariantList(), nullptr, error);
}

bool HealthTestHarness::notifyCount(int *count, QString *error) const
{
    QVariant value;
    if (!invokeNotifier(QStringLiteral("GetCount"), QVariantList(), &value, error))
        return false;

    bool ok = false;
    const uint result = value.toUInt(&ok);
    if (!ok)
    {
        if (error != nullptr)
            *error = QStringLiteral("GetCount 返回值不是整数：%1").arg(value.toString());
        return false;
    }
    *count = static_cast<int>(result);
    return true;
}

bool HealthTestHarness::records(QList<NotifyRecord> *records, QString *error) const
{
    records->clear();
    QVariant value;
    if (!invokeNotifier(QStringLiteral("GetCalls"), QVariantList(), &value, error))
        return false;

    for (const QString &line : value.toStringList())
    {
        const QStringList fields = line.split(QChar(0x1f));
        if (fields.size() < 8)
        {
            if (error != nullptr)
                *error = QStringLiteral("通知记录格式错误：%1").arg(line);
            records->clear();
            return false;
        }

        NotifyRecord record;
        bool idOk = false;
        bool timeoutOk = false;
        bool urgencyOk = false;
        record.id = fields.at(0).toInt(&idOk);
        record.appName = fields.at(1);
        record.icon = fields.at(2);
        record.summary = fields.at(3);
        record.body = fields.at(4);
        record.actionIds = fields.at(5).isEmpty() ? QStringList() : fields.at(5).split(QLatin1Char(','));
        record.timeout = fields.at(6).toInt(&timeoutOk);
        record.urgency = fields.at(7).toInt(&urgencyOk);
        if (!idOk || !timeoutOk || !urgencyOk)
        {
            if (error != nullptr)
                *error = QStringLiteral("通知记录数值字段解析失败：%1").arg(line);
            records->clear();
            return false;
        }
        records->append(record);
    }
    return true;
}

bool HealthTestHarness::closedIds(QList<int> *ids, QString *error) const
{
    ids->clear();
    QVariant value;
    if (!invokeNotifier(QStringLiteral("GetClosed"), QVariantList(), &value, error))
        return false;

    for (const QString &text : value.toStringList())
    {
        bool ok = false;
        const int id = text.toInt(&ok);
        if (!ok)
        {
            if (error != nullptr)
                *error = QStringLiteral("关闭通知 id 不是整数：%1").arg(text);
            ids->clear();
            return false;
        }
        ids->append(id);
    }
    return true;
}

bool HealthTestHarness::setNotifierReject(bool reject, QString *error)
{
    return invokeNotifier(QStringLiteral("SetReject"), QVariantList{QVariant(reject)}, nullptr, error);
}

bool HealthTestHarness::emitAction(int id, const QString &action, QString *error)
{
    return invokeNotifier(QStringLiteral("EmitAction"),
                          QVariantList{QVariant::fromValue<uint>(static_cast<uint>(id)), action},
                          nullptr, error);
}

bool HealthTestHarness::emitActionTwice(int id, const QString &action, QString *error)
{
    return invokeNotifier(QStringLiteral("EmitActionTwice"),
                          QVariantList{QVariant::fromValue<uint>(static_cast<uint>(id)), action},
                          nullptr, error);
}

bool HealthTestHarness::emitClosed(int id, int reason, QString *error)
{
    return invokeNotifier(QStringLiteral("EmitClosed"),
                          QVariantList{QVariant::fromValue<uint>(static_cast<uint>(id)),
                                       QVariant::fromValue<uint>(static_cast<uint>(reason))},
                          nullptr, error);
}

bool HealthTestHarness::isMounted(const QString &mountPath) const
{
    QFile file(QStringLiteral("/proc/self/mounts"));
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return false;

    /* /proc 文件 size() 恒为 0，不能用 atEnd() 判断结束，整体读取后按行解析 */
    const QList<QByteArray> lines = file.readAll().split('\n');
    for (const QByteArray &line : lines)
    {
        const QList<QByteArray> fields = line.simplified().split(' ');
        if (fields.size() > 1 && fields.at(1) == mountPath.toUtf8())
            return true;
    }
    return false;
}

bool HealthTestHarness::waitForMountState(const QString &mountPath, bool mounted, int timeoutMs)
{
    for (int elapsed = 0; elapsed < timeoutMs; elapsed += 100)
    {
        if (isMounted(mountPath) == mounted)
            return true;
        QThread::msleep(100);
    }
    return isMounted(mountPath) == mounted;
}

bool HealthTestHarness::mount(const QString &statePath, const QString &mountPath)
{
    if (isMounted(mountPath))
        return true;
    if (!QProcess::startDetached(m_fuseBinary, {statePath, mountPath}))
        return false;
    return waitForMountState(mountPath, true, 5000);
}

bool HealthTestHarness::unmount(const QString &mountPath, QString *error)
{
    if (!isMounted(mountPath))
        return true;

    if (::umount2(mountPath.toLocal8Bit().constData(), MNT_DETACH) != 0)
    {
        if (error != nullptr)
            *error = QStringLiteral("umount2 %1 失败：errno=%2（%3）")
                         .arg(mountPath)
                         .arg(errno)
                         .arg(QString::fromLocal8Bit(std::strerror(errno)));
        return false;
    }
    return waitForMountState(mountPath, false, 5000);
}

void HealthTestHarness::ensureMounted()
{
    mount(m_statePathA, m_mountPathA);
    mount(m_statePathB, m_mountPathB);
}
