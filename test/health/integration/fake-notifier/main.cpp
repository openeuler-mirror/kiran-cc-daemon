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

/* 假通知服务：占用 org.freedesktop.Notifications，记录通知并允许测试注入 action 和关闭事件。 */

#include <QCoreApplication>
#include <QDebug>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusVirtualObject>
#include <QFile>
#include <QList>
#include <QLoggingCategory>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

namespace
{
constexpr char kNotifierName[] = "org.freedesktop.Notifications";
constexpr char kNotifierPath[] = "/org/freedesktop/Notifications";
constexpr char kNotifierInterface[] = "org.freedesktop.Notifications";
constexpr char kTestInterface[] = "com.kylinsec.TestHealthNotifier";

struct NotifyCall
{
    uint id = 0;
    QString appName;
    QString icon;
    QString summary;
    QString body;
    QStringList actionIds;
    int timeout = 0;
    int urgency = 0;
};

QString introspectionXml()
{
    return QStringLiteral(
        "<node>"
        "  <interface name='org.freedesktop.Notifications'>"
        "    <method name='Notify'>"
        "      <arg type='s' name='app_name' direction='in'/>"
        "      <arg type='u' name='replaces_id' direction='in'/>"
        "      <arg type='s' name='app_icon' direction='in'/>"
        "      <arg type='s' name='summary' direction='in'/>"
        "      <arg type='s' name='body' direction='in'/>"
        "      <arg type='as' name='actions' direction='in'/>"
        "      <arg type='a{sv}' name='hints' direction='in'/>"
        "      <arg type='i' name='expire_timeout' direction='in'/>"
        "      <arg type='u' name='id' direction='out'/>"
        "    </method>"
        "    <method name='CloseNotification'>"
        "      <arg type='u' name='id' direction='in'/>"
        "    </method>"
        "    <method name='GetCapabilities'>"
        "      <arg type='as' name='capabilities' direction='out'/>"
        "    </method>"
        "    <method name='GetServerInformation'>"
        "      <arg type='s' name='name' direction='out'/>"
        "      <arg type='s' name='vendor' direction='out'/>"
        "      <arg type='s' name='version' direction='out'/>"
        "      <arg type='s' name='spec_version' direction='out'/>"
        "    </method>"
        "    <signal name='NotificationClosed'>"
        "      <arg type='u' name='id'/>"
        "      <arg type='u' name='reason'/>"
        "    </signal>"
        "    <signal name='ActionInvoked'>"
        "      <arg type='u' name='id'/>"
        "      <arg type='s' name='action_key'/>"
        "    </signal>"
        "  </interface>"
        "  <interface name='com.kylinsec.TestHealthNotifier'>"
        "    <method name='GetCalls'><arg type='as' name='calls' direction='out'/></method>"
        "    <method name='GetCount'><arg type='u' name='count' direction='out'/></method>"
        "    <method name='GetClosed'><arg type='as' name='ids' direction='out'/></method>"
        "    <method name='Clear'/>"
        "    <method name='SetReject'><arg type='b' name='reject' direction='in'/></method>"
        "    <method name='EmitAction'>"
        "      <arg type='u' name='id' direction='in'/>"
        "      <arg type='s' name='action' direction='in'/>"
        "    </method>"
        "    <method name='EmitActionTwice'>"
        "      <arg type='u' name='id' direction='in'/>"
        "      <arg type='s' name='action' direction='in'/>"
        "    </method>"
        "    <method name='EmitClosed'>"
        "      <arg type='u' name='id' direction='in'/>"
        "      <arg type='u' name='reason' direction='in'/>"
        "    </method>"
        "  </interface>"
        "</node>");
}

void sendSignal(const QDBusConnection &connection, const QString &name, const QVariantList &arguments)
{
    QDBusMessage signal = QDBusMessage::createSignal(kNotifierPath, kNotifierInterface, name);
    signal.setArguments(arguments);
    connection.send(signal);
}

class FakeNotifier : public QDBusVirtualObject
{
    Q_OBJECT

public:
    QString introspect(const QString &) const override { return introspectionXml(); }
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &connection) override;

private:
    void handleNotify(const QDBusMessage &message, const QDBusConnection &connection);
    void handleClose(const QDBusMessage &message, const QDBusConnection &connection);
    void handleGetCalls(const QDBusMessage &message, const QDBusConnection &connection);
    void handleGetCount(const QDBusMessage &message, const QDBusConnection &connection);
    void handleGetClosed(const QDBusMessage &message, const QDBusConnection &connection);
    void handleEmitAction(const QDBusMessage &message, const QDBusConnection &connection);
    void handleEmitActionTwice(const QDBusMessage &message, const QDBusConnection &connection);
    void handleEmitClosed(const QDBusMessage &message, const QDBusConnection &connection);
    void replyOk(const QDBusMessage &message, const QDBusConnection &connection) const;
    void replyValue(const QDBusMessage &message, const QDBusConnection &connection, const QVariant &value) const;

    uint m_nextId = 1;
    bool m_reject = false;
    QList<NotifyCall> m_calls;
    QList<uint> m_closed;
};

void FakeNotifier::replyOk(const QDBusMessage &message, const QDBusConnection &connection) const
{
    connection.send(message.createReply());
}

void FakeNotifier::replyValue(const QDBusMessage &message, const QDBusConnection &connection,
                              const QVariant &value) const
{
    connection.send(message.createReply(QVariantList{value}));
}

void FakeNotifier::handleNotify(const QDBusMessage &message, const QDBusConnection &connection)
{
    if (m_reject)
    {
        connection.send(message.createErrorReply("org.freedesktop.Notifications.Error.Rejected",
                                                 "notification rejected by fake notifier"));
        return;
    }

    const QVariantList args = message.arguments();
    NotifyCall call;
    call.id = m_nextId++;
    call.appName = args.value(0).toString();
    call.icon = args.value(2).toString();
    call.summary = args.value(3).toString();
    call.body = args.value(4).toString();

    const QStringList actions = args.value(5).toStringList();
    for (int i = 0; i + 1 < actions.size(); i += 2)
        call.actionIds.append(actions.at(i));

    const QVariantMap hints = qdbus_cast<QVariantMap>(args.value(6));
    call.urgency = hints.value(QStringLiteral("urgency")).toInt();
    call.timeout = args.value(7).toInt();
    m_calls.append(call);

    replyValue(message, connection, QVariant::fromValue<uint>(call.id));
}

void FakeNotifier::handleClose(const QDBusMessage &message, const QDBusConnection &connection)
{
    const uint id = message.arguments().value(0).toUInt();
    m_closed.append(id);
    sendSignal(connection, QStringLiteral("NotificationClosed"),
               QVariantList{QVariant::fromValue<uint>(id), QVariant::fromValue<uint>(3)});
    replyOk(message, connection);
}

void FakeNotifier::handleGetCalls(const QDBusMessage &message, const QDBusConnection &connection)
{
    const QChar separator(0x1f);
    QStringList lines;
    for (const NotifyCall &call : m_calls)
    {
        QStringList fields;
        fields << QString::number(call.id)
               << call.appName
               << call.icon
               << call.summary
               << call.body
               << call.actionIds.join(QLatin1Char(','))
               << QString::number(call.timeout)
               << QString::number(call.urgency);
        lines.append(fields.join(separator));
    }
    replyValue(message, connection, lines);
}

void FakeNotifier::handleGetClosed(const QDBusMessage &message, const QDBusConnection &connection)
{
    QStringList ids;
    for (const uint id : m_closed)
        ids.append(QString::number(id));
    replyValue(message, connection, ids);
}

void FakeNotifier::handleGetCount(const QDBusMessage &message, const QDBusConnection &connection)
{
    replyValue(message, connection, QVariant::fromValue<uint>(static_cast<uint>(m_calls.size())));
}

void FakeNotifier::handleEmitAction(const QDBusMessage &message, const QDBusConnection &connection)
{
    const QVariantList args = message.arguments();
    const uint id = args.value(0).toUInt();
    const QString action = args.value(1).toString();
    sendSignal(connection, QStringLiteral("ActionInvoked"),
               QVariantList{QVariant::fromValue<uint>(id), action});
    replyOk(message, connection);
}

void FakeNotifier::handleEmitActionTwice(const QDBusMessage &message, const QDBusConnection &connection)
{
    const QVariantList args = message.arguments();
    const uint id = args.value(0).toUInt();
    const QString action = args.value(1).toString();
    for (int i = 0; i < 2; ++i)
        sendSignal(connection, QStringLiteral("ActionInvoked"),
                   QVariantList{QVariant::fromValue<uint>(id), action});
    replyOk(message, connection);
}

void FakeNotifier::handleEmitClosed(const QDBusMessage &message, const QDBusConnection &connection)
{
    const QVariantList args = message.arguments();
    sendSignal(connection, QStringLiteral("NotificationClosed"),
               QVariantList{QVariant::fromValue<uint>(args.value(0).toUInt()),
                            QVariant::fromValue<uint>(args.value(1).toUInt())});
    replyOk(message, connection);
}

bool FakeNotifier::handleMessage(const QDBusMessage &message, const QDBusConnection &connection)
{
    if (message.type() != QDBusMessage::MethodCallMessage)
        return false;

    const QString interface = message.interface();
    const QString member = message.member();

    if (member == QStringLiteral("Introspect") &&
        (interface.isEmpty() || interface == QStringLiteral("org.freedesktop.DBus.Introspectable")))
    {
        replyValue(message, connection, introspect(message.path()));
        return true;
    }

    if (interface == QLatin1String(kNotifierInterface) || interface.isEmpty())
    {
        if (member == QStringLiteral("Notify"))
        {
            handleNotify(message, connection);
            return true;
        }
        if (member == QStringLiteral("CloseNotification"))
        {
            handleClose(message, connection);
            return true;
        }
        if (member == QStringLiteral("GetCapabilities"))
        {
            replyValue(message, connection,
                       QStringList{QStringLiteral("actions"), QStringLiteral("body"),
                                   QStringLiteral("icon-static"), QStringLiteral("persistence")});
            return true;
        }
        if (member == QStringLiteral("GetServerInformation"))
        {
            connection.send(message.createReply(QVariantList{
                QStringLiteral("kcd-test-notifyd"), QStringLiteral("KylinSec"),
                QStringLiteral("1.0"), QStringLiteral("1.2")}));
            return true;
        }
    }

    if (interface == QLatin1String(kTestInterface))
    {
        if (member == QStringLiteral("GetCalls"))
        {
            handleGetCalls(message, connection);
            return true;
        }
        if (member == QStringLiteral("GetCount"))
        {
            handleGetCount(message, connection);
            return true;
        }
        if (member == QStringLiteral("GetClosed"))
        {
            handleGetClosed(message, connection);
            return true;
        }
        if (member == QStringLiteral("Clear"))
        {
            m_calls.clear();
            m_closed.clear();
            replyOk(message, connection);
            return true;
        }
        if (member == QStringLiteral("SetReject"))
        {
            m_reject = message.arguments().value(0).toBool();
            replyOk(message, connection);
            return true;
        }
        if (member == QStringLiteral("EmitAction"))
        {
            handleEmitAction(message, connection);
            return true;
        }
        if (member == QStringLiteral("EmitActionTwice"))
        {
            handleEmitActionTwice(message, connection);
            return true;
        }
        if (member == QStringLiteral("EmitClosed"))
        {
            handleEmitClosed(message, connection);
            return true;
        }
    }

    connection.send(message.createErrorReply(QStringLiteral("org.freedesktop.DBus.Error.UnknownMethod"),
                                             QStringLiteral("unknown method %1").arg(member)));
    return true;
}
}  // namespace

int main(int argc, char **argv)
{
    qputenv("QT_FORCE_STDERR_LOGGING", "1");
    QLoggingCategory::setFilterRules(QStringLiteral("*.critical=true"));

    QCoreApplication application(argc, argv);

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected())
    {
        qCritical().noquote() << QStringLiteral("fake-notifier: failed to connect session bus");
        return 1;
    }

    FakeNotifier notifier;
    if (!bus.registerVirtualObject(QLatin1String(kNotifierPath), &notifier, QDBusConnection::SingleNode))
    {
        qCritical().noquote() << QStringLiteral("fake-notifier: failed to register object")
                              << QLatin1String(kNotifierPath);
        return 1;
    }
    if (!bus.registerService(QLatin1String(kNotifierName)))
    {
        qCritical().noquote() << QStringLiteral("fake-notifier: failed to own")
                              << QLatin1String(kNotifierName);
        return 1;
    }

    if (argc >= 2)
    {
        QFile readyFile(QString::fromLocal8Bit(argv[1]));
        if (!readyFile.open(QIODevice::WriteOnly | QIODevice::Truncate))
        {
            qCritical().noquote() << QStringLiteral("fake-notifier: failed to write ready file");
            return 1;
        }
        readyFile.write("ready");
        readyFile.close();
    }

    return application.exec();
}

#include "main.moc"
