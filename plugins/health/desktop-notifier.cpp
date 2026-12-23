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

#include "desktop-notifier.h"

/* glib 的 GDBusSignalInfo 有名为 signals 的成员，与 Qt 的同名宏冲突，先取消该宏 */
#undef signals

#include <libnotify/notify.h>
#include <qt5-log-i.h>

#include <QMetaObject>

namespace Kiran
{

namespace
{
constexpr char kNotifyAppName[] = "kiran-cc-daemon";
}  // namespace

DesktopNotifier::DesktopNotifier(QObject* parent) : QObject(parent)
{
}

DesktopNotifier::~DesktopNotifier()
{
    close();
}

bool DesktopNotifier::ensureNotifyInit()
{
    if (notify_is_initted())
        return true;

    if (!notify_init(kNotifyAppName))
    {
        KLOG_WARNING() << "desktop-notifier: libnotify init failed";
        return false;
    }

    return true;
}

bool DesktopNotifier::hasActiveNotification() const
{
    return !m_notification.isNull();
}

void DesktopNotifier::close()
{
    if (m_notification.isNull())
        return;

    ++m_generation;
    m_notificationHandled = true;
    g_signal_handlers_disconnect_by_data(m_notification.data(), this);
    notify_notification_clear_actions(m_notification.data());
    notify_notification_close(m_notification.data(), nullptr);
    m_notification.clear();
}

void DesktopNotifier::onNotificationClosed(NotifyNotification* notification, void* userData)
{
    auto* self = static_cast<DesktopNotifier*>(userData);
    if (!self || self->m_notification.data() != notification || self->m_notificationHandled)
        return;

    self->m_notificationHandled = true;
    const quint64 generation = self->m_generation;
    QMetaObject::invokeMethod(
        self,
        [self, generation]()
        {
            if (self->m_generation != generation)
                return;
            self->m_notification.clear();
            emit self->notificationClosed();
        },
        Qt::QueuedConnection);
}

void DesktopNotifier::onNotificationAction(NotifyNotification* notification, char* action, void* userData)
{
    auto* self = static_cast<DesktopNotifier*>(userData);
    if (!self || !action || self->m_notification.data() != notification || self->m_notificationHandled)
        return;

    self->m_notificationHandled = true;
    const QString actionText = QString::fromUtf8(action);
    const quint64 generation = self->m_generation;
    QMetaObject::invokeMethod(
        self,
        [self, actionText, generation]()
        {
            /* 仅当活动通知仍属于该动作对应的通知时释放并转发，替换或关闭后的旧事件直接丢弃 */
            if (self->m_generation != generation)
                return;
            self->m_notification.clear();
            emit self->actionTriggered(actionText);
        },
        Qt::QueuedConnection);
}

bool DesktopNotifier::show(const QString& title,
                          const QString& body,
                          const QString& icon,
                          int timeoutMs,
                          const QList<QPair<QString, QString>>& actions)
{
    if (!ensureNotifyInit())
        return false;

    if (!m_notification.isNull())
        close();

    ++m_generation;
    m_notificationHandled = false;

    const QByteArray titleUtf8 = title.toUtf8();
    const QByteArray bodyUtf8 = body.toUtf8();
    const QByteArray iconUtf8 = icon.toUtf8();

    NotifyNotification* notification = notify_notification_new(titleUtf8.constData(),
                                                               bodyUtf8.constData(),
                                                               icon.isEmpty() ? nullptr : iconUtf8.constData());
    if (notification == nullptr)
    {
        KLOG_WARNING() << "desktop-notifier: failed to create notification";
        return false;
    }

    /* notify_notification_new 返回的引用立即交给 QSharedPointer；
     * 即使 closed 回调不触发，下一次 show/close 或析构也会释放。 */
    m_notification = QSharedPointer<NotifyNotification>(notification, g_object_unref);

    notify_notification_set_urgency(notification, NOTIFY_URGENCY_NORMAL);
    notify_notification_set_timeout(notification, timeoutMs);

    for (const auto& action : actions)
    {
        const QByteArray actionId = action.first.toUtf8();
        const QByteArray actionLabel = action.second.toUtf8();
        notify_notification_add_action(notification, actionId.constData(), actionLabel.constData(),
                                       NOTIFY_ACTION_CALLBACK(DesktopNotifier::onNotificationAction), this, nullptr);
    }

    g_signal_connect(notification, "closed", G_CALLBACK(DesktopNotifier::onNotificationClosed), this);

    GError* error = nullptr;
    if (!notify_notification_show(notification, &error))
    {
        KLOG_WARNING() << "desktop-notifier: failed to show notification:"
                       << (error != nullptr ? error->message : "unknown error");
        g_clear_error(&error);
        m_notification.clear();
        return false;
    }

    return true;
}

}  // namespace Kiran
