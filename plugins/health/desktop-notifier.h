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

#include <QList>
#include <QObject>
#include <QPair>
#include <QSharedPointer>
#include <QString>

struct _NotifyNotification;
typedef struct _NotifyNotification NotifyNotification;

namespace Kiran
{

/**
 * @brief 桌面通知封装（libnotify）
 *
 * 提供通知展示、关闭和 action/closed 事件转发，通知应用名为 kiran-cc-daemon。
 */
class DesktopNotifier : public QObject
{
    Q_OBJECT

public:
    explicit DesktopNotifier(QObject* parent = nullptr);
    ~DesktopNotifier() override;

    /** timeoutMs 为 0 时不自动关闭；actions 元素为 <动作ID, 显示文本> */
    bool show(const QString& title,
              const QString& body,
              const QString& icon,
              int timeoutMs,
              const QList<QPair<QString, QString>>& actions = QList<QPair<QString, QString>>());

    bool hasActiveNotification() const;
    void close();

signals:
    void actionTriggered(const QString& action);
    void notificationClosed();

private:
    static void onNotificationClosed(NotifyNotification* notification, void* userData);
    static void onNotificationAction(NotifyNotification* notification, char* action, void* userData);
    bool ensureNotifyInit();

    QSharedPointer<NotifyNotification> m_notification;
    quint64 m_generation = 0;
    bool m_notificationHandled = false;
};

}  // namespace Kiran
