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

/* 假通知服务：占用 org.freedesktop.Notifications，记录通知并允许测试控制拒绝和查询。 */

#include <gio/gio.h>

#include <cstdio>
#include <string>
#include <vector>

namespace
{
constexpr char kNotifierName[] = "org.freedesktop.Notifications";
constexpr char kNotifierPath[] = "/org/freedesktop/Notifications";
constexpr char kNotifierInterface[] = "org.freedesktop.Notifications";
constexpr char kTestInterface[] = "com.kylinsec.TestHealthNotifier";
constexpr char kFieldSeparator = '\x1f';

constexpr char kIntrospectionXml[] =
    "<node>"
    " <interface name='org.freedesktop.Notifications'>"
    "  <method name='Notify'>"
    "   <arg type='s' name='app_name' direction='in'/>"
    "   <arg type='u' name='replaces_id' direction='in'/>"
    "   <arg type='s' name='app_icon' direction='in'/>"
    "   <arg type='s' name='summary' direction='in'/>"
    "   <arg type='s' name='body' direction='in'/>"
    "   <arg type='as' name='actions' direction='in'/>"
    "   <arg type='a{sv}' name='hints' direction='in'/>"
    "   <arg type='i' name='expire_timeout' direction='in'/>"
    "   <arg type='u' name='id' direction='out'/>"
    "  </method>"
    "  <method name='CloseNotification'>"
    "   <arg type='u' name='id' direction='in'/>"
    "  </method>"
    "  <method name='GetCapabilities'>"
    "   <arg type='as' name='capabilities' direction='out'/>"
    "  </method>"
    "  <method name='GetServerInformation'>"
    "   <arg type='s' name='name' direction='out'/>"
    "   <arg type='s' name='vendor' direction='out'/>"
    "   <arg type='s' name='version' direction='out'/>"
    "   <arg type='s' name='spec_version' direction='out'/>"
    "  </method>"
    "  <signal name='NotificationClosed'>"
    "   <arg type='u' name='id'/>"
    "   <arg type='u' name='reason'/>"
    "  </signal>"
    "  <signal name='ActionInvoked'>"
    "   <arg type='u' name='id'/>"
    "   <arg type='s' name='action_key'/>"
    "  </signal>"
    " </interface>"
    " <interface name='com.kylinsec.TestHealthNotifier'>"
    "  <method name='GetCalls'>"
    "   <arg type='as' name='calls' direction='out'/>"
    "  </method>"
    "  <method name='GetCount'>"
    "   <arg type='u' name='count' direction='out'/>"
    "  </method>"
    "  <method name='GetClosed'>"
    "   <arg type='as' name='ids' direction='out'/>"
    "  </method>"
    "  <method name='Clear'/>"
    "  <method name='SetReject'>"
    "   <arg type='b' name='reject' direction='in'/>"
    "  </method>"
    " </interface>"
    "</node>";

struct NotifyCall
{
    guint32 id;
    std::string app_name;
    std::string icon;
    std::string summary;
    std::string body;
    std::string actions;
    gint32 timeout;
    int urgency;
};

struct FakeNotifier
{
    GMainLoop* loop = nullptr;
    std::string ready_path;
    bool reject = false;
    guint32 next_id = 1;
    std::vector<NotifyCall> calls;
    std::vector<guint32> closed;
};

void write_ready_file(const FakeNotifier* notifier)
{
    if (notifier->ready_path.empty())
    {
        return;
    }

    GError* error = nullptr;
    if (!g_file_set_contents(notifier->ready_path.c_str(), "ready", -1, &error))
    {
        fprintf(stderr, "fake notifier: failed to write ready file: %s\n",
                error != nullptr ? error->message : "unknown error");
        g_clear_error(&error);
    }
}

std::string to_string(guint32 value)
{
    return std::to_string(value);
}

std::vector<std::string> calls_as_lines(const FakeNotifier* notifier)
{
    const std::string separator(1, kFieldSeparator);
    std::vector<std::string> lines;
    for (const auto& call : notifier->calls)
    {
        lines.push_back(to_string(call.id) + separator +
                        call.app_name + separator +
                        call.icon + separator +
                        call.summary + separator +
                        call.body + separator +
                        call.actions + separator +
                        std::to_string(call.timeout) + separator +
                        std::to_string(call.urgency));
    }
    return lines;
}

std::vector<std::string> ids_as_strings(const std::vector<guint32>& ids)
{
    std::vector<std::string> values;
    for (const guint32 id : ids)
    {
        values.push_back(to_string(id));
    }
    return values;
}

GVariant* strings_to_variant(const std::vector<std::string>& values)
{
    std::vector<const gchar*> pointers;
    pointers.reserve(values.size() + 1);
    for (const auto& value : values)
    {
        pointers.push_back(value.c_str());
    }
    pointers.push_back(nullptr);
    return g_variant_new("(^as)", pointers.data());
}

void handle_notify(guint32* next_id,
                   bool reject,
                   GVariant* parameters,
                   GDBusMethodInvocation* invocation,
                   FakeNotifier* notifier)
{
    gchar* app_name = nullptr;
    gchar* app_icon = nullptr;
    gchar* summary = nullptr;
    gchar* body = nullptr;
    guint32 replaces_id = 0;
    gint32 timeout = 0;
    GVariant* actions = nullptr;
    GVariant* hints = nullptr;

    g_variant_get(parameters, "(susss@as@a{sv}i)",
                  &app_name, &replaces_id, &app_icon, &summary, &body,
                  &actions, &hints, &timeout);

    if (reject)
    {
        g_free(app_name);
        g_free(app_icon);
        g_free(summary);
        g_free(body);
        g_variant_unref(actions);
        g_variant_unref(hints);
        g_dbus_method_invocation_return_dbus_error(invocation,
                                                   "org.freedesktop.Notifications.Error.Rejected",
                                                   "notification rejected by fake notifier");
        return;
    }

    std::string action_ids;
    const gsize action_count = g_variant_n_children(actions);
    for (gsize i = 0; i + 1 < action_count; i += 2)
    {
        GVariant* child = g_variant_get_child_value(actions, i);
        const gchar* action_id = g_variant_get_string(child, nullptr);
        if (!action_ids.empty())
        {
            action_ids += ",";
        }
        action_ids += action_id != nullptr ? action_id : "";
        g_variant_unref(child);
    }

    int urgency = 0;
    GVariant* urgency_value = g_variant_lookup_value(hints, "urgency", G_VARIANT_TYPE_BYTE);
    if (urgency_value != nullptr)
    {
        urgency = g_variant_get_byte(urgency_value);
        g_variant_unref(urgency_value);
    }

    NotifyCall call;
    call.id = (*next_id)++;
    call.app_name = app_name != nullptr ? app_name : "";
    call.icon = app_icon != nullptr ? app_icon : "";
    call.summary = summary != nullptr ? summary : "";
    call.body = body != nullptr ? body : "";
    call.actions = action_ids;
    call.timeout = timeout;
    call.urgency = urgency;
    notifier->calls.push_back(call);

    g_free(app_name);
    g_free(app_icon);
    g_free(summary);
    g_free(body);
    g_variant_unref(actions);
    g_variant_unref(hints);

    g_dbus_method_invocation_return_value(invocation, g_variant_new("(u)", call.id));
}

void handle_method_call(GDBusConnection* connection,
                        const gchar* sender,
                        const gchar* object_path,
                        const gchar* interface_name,
                        const gchar* method_name,
                        GVariant* parameters,
                        GDBusMethodInvocation* invocation,
                        gpointer user_data)
{
    (void)sender;
    (void)object_path;

    auto* notifier = static_cast<FakeNotifier*>(user_data);

    if (g_strcmp0(interface_name, kNotifierInterface) == 0)
    {
        if (g_strcmp0(method_name, "Notify") == 0)
        {
            handle_notify(&notifier->next_id, notifier->reject, parameters, invocation, notifier);
            return;
        }
        if (g_strcmp0(method_name, "CloseNotification") == 0)
        {
            guint32 id = 0;
            g_variant_get(parameters, "(u)", &id);
            notifier->closed.push_back(id);
            g_dbus_method_invocation_return_value(invocation, nullptr);
            g_dbus_connection_emit_signal(connection,
                                          nullptr,
                                          kNotifierPath,
                                          kNotifierInterface,
                                          "NotificationClosed",
                                          g_variant_new("(uu)", id, 3),
                                          nullptr);
            return;
        }
        if (g_strcmp0(method_name, "GetCapabilities") == 0)
        {
            const gchar* capabilities[] = {"actions", "body", "icon-static", "persistence", nullptr};
            g_dbus_method_invocation_return_value(invocation, g_variant_new("(^as)", capabilities));
            return;
        }
        if (g_strcmp0(method_name, "GetServerInformation") == 0)
        {
            g_dbus_method_invocation_return_value(invocation,
                                                  g_variant_new("(ssss)",
                                                                "kcd-test-notifyd",
                                                                "KylinSec",
                                                                "1.0",
                                                                "1.2"));
            return;
        }
    }
    else if (g_strcmp0(interface_name, kTestInterface) == 0)
    {
        if (g_strcmp0(method_name, "GetCalls") == 0)
        {
            g_dbus_method_invocation_return_value(invocation, strings_to_variant(calls_as_lines(notifier)));
            return;
        }
        if (g_strcmp0(method_name, "GetCount") == 0)
        {
            g_dbus_method_invocation_return_value(invocation,
                                                  g_variant_new("(u)", static_cast<guint32>(notifier->calls.size())));
            return;
        }
        if (g_strcmp0(method_name, "GetClosed") == 0)
        {
            g_dbus_method_invocation_return_value(invocation, strings_to_variant(ids_as_strings(notifier->closed)));
            return;
        }
        if (g_strcmp0(method_name, "Clear") == 0)
        {
            notifier->calls.clear();
            notifier->closed.clear();
            g_dbus_method_invocation_return_value(invocation, nullptr);
            return;
        }
        if (g_strcmp0(method_name, "SetReject") == 0)
        {
            gboolean reject = FALSE;
            g_variant_get(parameters, "(b)", &reject);
            notifier->reject = reject != FALSE;
            g_dbus_method_invocation_return_value(invocation, nullptr);
            return;
        }
    }

    g_dbus_method_invocation_return_dbus_error(invocation,
                                               "org.freedesktop.DBus.Error.UnknownMethod",
                                               "unknown method");
}

const GDBusInterfaceVTable kVTable = {
    handle_method_call,
    nullptr,
    nullptr,
    {nullptr},
};

void on_name_acquired(GDBusConnection* connection, const gchar* name, gpointer user_data)
{
    (void)connection;
    (void)name;
    write_ready_file(static_cast<FakeNotifier*>(user_data));
}

void on_name_lost(GDBusConnection* connection, const gchar* name, gpointer user_data)
{
    (void)connection;
    auto* notifier = static_cast<FakeNotifier*>(user_data);
    fprintf(stderr, "fake notifier: failed to own %s\n", name);
    if (notifier->loop != nullptr)
    {
        g_main_loop_quit(notifier->loop);
    }
}
} // namespace

int main(int argc, char** argv)
{
    FakeNotifier notifier;
    if (argc >= 2)
    {
        notifier.ready_path = argv[1];
    }

    GError* error = nullptr;
    GDBusConnection* connection = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, &error);
    if (connection == nullptr)
    {
        fprintf(stderr, "fake notifier: failed to connect session bus: %s\n",
                error != nullptr ? error->message : "unknown error");
        g_clear_error(&error);
        return 1;
    }

    GDBusNodeInfo* node = g_dbus_node_info_new_for_xml(kIntrospectionXml, &error);
    if (node == nullptr)
    {
        fprintf(stderr, "fake notifier: failed to parse introspection: %s\n",
                error != nullptr ? error->message : "unknown error");
        g_clear_error(&error);
        g_object_unref(connection);
        return 1;
    }

    guint object_id = 0;
    for (guint i = 0; node->interfaces[i] != nullptr; ++i)
    {
        object_id = g_dbus_connection_register_object(connection,
                                                      kNotifierPath,
                                                      node->interfaces[i],
                                                      &kVTable,
                                                      &notifier,
                                                      nullptr,
                                                      &error);
        if (object_id == 0)
        {
            fprintf(stderr, "fake notifier: failed to register object: %s\n",
                    error != nullptr ? error->message : "unknown error");
            g_clear_error(&error);
            g_dbus_node_info_unref(node);
            g_object_unref(connection);
            return 1;
        }
    }

    notifier.loop = g_main_loop_new(nullptr, FALSE);
    g_bus_own_name_on_connection(connection,
                                 kNotifierName,
                                 G_BUS_NAME_OWNER_FLAGS_NONE,
                                 on_name_acquired,
                                 on_name_lost,
                                 &notifier,
                                 nullptr);

    g_main_loop_run(notifier.loop);
    g_main_loop_unref(notifier.loop);
    g_dbus_node_info_unref(node);
    g_object_unref(connection);
    return 0;
}
