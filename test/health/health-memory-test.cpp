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

#include <gio/gio.h>
#include <glib/gstdio.h>
#include <glibmm.h>
#include <gtest/gtest.h>
#include <libnotify/notify.h>

#include <locale.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "lib/base/base.h"
#include "plugin-i.h"
#include "plugins/health/health-test-interface.h"
#include "plugins/health/memory/memory-helper.h"
#include "test/gtest-compat.h"

namespace
{
constexpr char kSchemaId[] = "com.kylinsec.kiran.health.memory";
constexpr char kNotifyService[] = "org.freedesktop.Notifications";
constexpr char kNotifyPath[] = "/org/freedesktop/Notifications";
constexpr char kTestInterface[] = "com.kylinsec.TestHealthNotifier";
constexpr char kFieldSeparator = '\x1f';
constexpr uint64_t kTotalKb = 2097152ULL;
constexpr uint64_t kTotalMiB = 2048;
constexpr int kCheckIntervalSeconds = 1;
constexpr int kDbusCallTimeoutMs = 1000;

struct NotifyCall
{
    uint32_t id = 0;
    std::string app_name;
    std::string icon;
    std::string summary;
    std::string body;
    std::string actions;
    int timeout = 0;
    int urgency = 0;
};

bool parse_uint64(const std::string& text, uint64_t* value)
{
    if (text.empty())
    {
        return false;
    }

    errno = 0;
    gchar* end = nullptr;
    const guint64 parsed = g_ascii_strtoull(text.c_str(), &end, 10);
    if (errno != 0 || end == text.c_str() || *end != '\0')
    {
        return false;
    }
    *value = parsed;
    return true;
}

std::vector<std::string> split_fields(const std::string& text, char separator)
{
    std::vector<std::string> fields;
    std::string::size_type start = 0;
    while (true)
    {
        const auto position = text.find(separator, start);
        if (position == std::string::npos)
        {
            fields.push_back(text.substr(start));
            break;
        }
        fields.push_back(text.substr(start, position - start));
        start = position + 1;
    }
    return fields;
}

class HealthMemoryEnvironment : public ::testing::Environment
{
public:
    void SetUp() override
    {
        if (!g_find_program_in_path("dbus-daemon"))
        {
            this->skip_reason_ = "dbus-daemon is not available";
            return;
        }
        if (!g_find_program_in_path("glib-compile-schemas"))
        {
            this->skip_reason_ = "glib-compile-schemas is not available";
            return;
        }

        if (!this->compile_schemas() || !this->start_bus() || !this->create_meminfo_file() ||
            !this->create_settings() || !this->start_notifier() || !this->load_plugin())
        {
            return;
        }

        this->ready_ = true;
    }

    void TearDown() override
    {
        this->stop_plugin();
        this->unload_plugin();

        if (notify_is_initted())
        {
            notify_uninit();
        }

        if (this->connection_ != nullptr)
        {
            g_object_unref(this->connection_);
            this->connection_ = nullptr;
        }

        if (this->notify_pid_ > 0)
        {
            kill(this->notify_pid_, SIGTERM);
            int status = 0;
            waitpid(this->notify_pid_, &status, 0);
            g_spawn_close_pid(this->notify_pid_);
            this->notify_pid_ = 0;
        }

        if (this->bus_ != nullptr)
        {
            g_test_dbus_down(this->bus_);
            g_object_unref(this->bus_);
            this->bus_ = nullptr;
        }

        if (!this->meminfo_path_.empty())
        {
            g_unlink(this->meminfo_path_.c_str());
            this->meminfo_path_.clear();
        }
        if (!this->ready_path_.empty())
        {
            g_unlink(this->ready_path_.c_str());
            this->ready_path_.clear();
        }
    }

    bool ready() const { return this->ready_; }
    const std::string& skip_reason() const { return this->skip_reason_; }
    const std::string& error() const { return this->error_; }

    void reset_settings()
    {
        for (const auto& key : this->settings_->list_keys())
        {
            this->settings_->reset(key);
        }
        this->settings_->set_boolean("enabled", true);
        this->settings_->set_int("check-interval-seconds", kCheckIntervalSeconds);
    }

    void trigger_memory_check()
    {
        const int current = this->settings_->get_int("check-interval-seconds");
        this->settings_->set_int("check-interval-seconds", current == 1 ? 2 : 1);
    }

    bool write_memory_sample(uint64_t available_mib, int64_t now)
    {
        return this->write_memory_total_and_available(kTotalMiB, available_mib, now);
    }

    bool write_memory_total_and_available(uint64_t total_mib, uint64_t available_mib, int64_t now)
    {
        this->clock_ = now;
        const std::string content = fmt::format(
            "MemTotal:       {0} kB\n"
            "MemAvailable:   {1} kB\n"
            "SwapTotal:      0 kB\n"
            "SwapFree:       0 kB\n",
            total_mib * 1024ULL,
            available_mib * 1024ULL);
        return this->write_meminfo(content);
    }

    bool write_meminfo_content(const std::string& content, int64_t now)
    {
        this->clock_ = now;
        return this->write_meminfo(content);
    }

    void wait_ms(int milliseconds)
    {
        const gint64 deadline = g_get_monotonic_time() + static_cast<gint64>(milliseconds) * 1000;
        while (true)
        {
            while (Glib::MainContext::get_default()->iteration(false))
            {
            }

            const gint64 remaining = deadline - g_get_monotonic_time();
            if (remaining <= 0)
            {
                break;
            }
            g_usleep(static_cast<gulong>(std::min<gint64>(remaining, 5000)));
        }
    }

    bool clear_notifier(std::string* error)
    {
        GVariant* reply = this->call(kTestInterface, "Clear", nullptr, nullptr, error);
        if (reply == nullptr)
        {
            return false;
        }
        g_variant_unref(reply);
        return true;
    }

    bool set_notifier_reject(bool reject, std::string* error)
    {
        GVariant* reply = this->call(kTestInterface,
                                     "SetReject",
                                     g_variant_new("(b)", reject),
                                     nullptr,
                                     error);
        if (reply == nullptr)
        {
            return false;
        }
        g_variant_unref(reply);
        return true;
    }

    void set_memory_enabled(bool enabled)
    {
        this->settings_->set_boolean("enabled", enabled);
    }

    void set_memory_double(const std::string& key, double value)
    {
        this->settings_->set_double(key, value);
    }

    bool notify_count(uint32_t* count, std::string* error)
    {
        GVariant* reply = this->call(kTestInterface, "GetCount", nullptr, G_VARIANT_TYPE("(u)"), error);
        if (reply == nullptr)
        {
            return false;
        }

        guint32 value = 0;
        g_variant_get(reply, "(u)", &value);
        g_variant_unref(reply);
        *count = value;
        return true;
    }

    bool notify_calls(std::vector<NotifyCall>* calls, std::string* error)
    {
        GVariant* reply = this->call(kTestInterface, "GetCalls", nullptr, G_VARIANT_TYPE("(as)"), error);
        if (reply == nullptr)
        {
            return false;
        }

        gchar** lines = nullptr;
        g_variant_get(reply, "(^as)", &lines);
        g_variant_unref(reply);

        calls->clear();
        for (int i = 0; lines != nullptr && lines[i] != nullptr; ++i)
        {
            const std::vector<std::string> fields = split_fields(lines[i], kFieldSeparator);
            if (fields.size() != 8)
            {
                if (error != nullptr)
                {
                    *error = "invalid notification record";
                }
                g_strfreev(lines);
                return false;
            }

            uint64_t id = 0;
            uint64_t timeout = 0;
            uint64_t urgency = 0;
            if (!parse_uint64(fields[0], &id) || !parse_uint64(fields[6], &timeout) ||
                !parse_uint64(fields[7], &urgency))
            {
                if (error != nullptr)
                {
                    *error = "invalid notification numbers";
                }
                g_strfreev(lines);
                return false;
            }

            NotifyCall call;
            call.id = static_cast<uint32_t>(id);
            call.app_name = fields[1];
            call.icon = fields[2];
            call.summary = fields[3];
            call.body = fields[4];
            call.actions = fields[5];
            call.timeout = static_cast<int>(timeout);
            call.urgency = static_cast<int>(urgency);
            calls->push_back(call);
        }

        g_strfreev(lines);
        return true;
    }

    bool notify_closed(std::vector<uint32_t>* ids, std::string* error)
    {
        GVariant* reply = this->call(kTestInterface, "GetClosed", nullptr, G_VARIANT_TYPE("(as)"), error);
        if (reply == nullptr)
        {
            return false;
        }

        gchar** lines = nullptr;
        g_variant_get(reply, "(^as)", &lines);
        g_variant_unref(reply);

        ids->clear();
        for (int i = 0; lines != nullptr && lines[i] != nullptr; ++i)
        {
            uint64_t value = 0;
            if (!parse_uint64(lines[i], &value))
            {
                if (error != nullptr)
                {
                    *error = "invalid closed notification id";
                }
                g_strfreev(lines);
                return false;
            }
            ids->push_back(static_cast<uint32_t>(value));
        }

        g_strfreev(lines);
        return true;
    }

    bool start_plugin(std::string* error)
    {
        if (this->plugin_ == nullptr)
        {
            if (error != nullptr)
            {
                *error = "health plugin is not loaded";
            }
            return false;
        }

        this->plugin_->activate();
        this->active_ = true;
        this->wait_ms(300);
        return true;
    }

    void stop_plugin()
    {
        if (!this->active_ || this->plugin_ == nullptr)
        {
            this->active_ = false;
            return;
        }

        this->plugin_->deactivate();
        this->active_ = false;
        this->wait_ms(100);
    }

    void set_empty_memory_sample_reader()
    {
        this->health_plugin_->set_memory_sample_reader({});
    }

private:
    bool compile_schemas()
    {
        std::string program = "glib-compile-schemas";
        std::string schema_dir = HEALTH_SCHEMA_DIR;
        gchar* argv[] = {&program[0], &schema_dir[0], nullptr};

        GError* error = nullptr;
        gint status = 0;
        if (!g_spawn_sync(nullptr, argv, nullptr, G_SPAWN_SEARCH_PATH, nullptr, nullptr, nullptr, nullptr, &status, &error))
        {
            this->error_ = std::string("failed to run glib-compile-schemas: ") +
                           (error != nullptr ? error->message : "unknown error");
            g_clear_error(&error);
            return false;
        }

        if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
        {
            this->error_ = "glib-compile-schemas failed";
            return false;
        }
        return true;
    }

    bool start_bus()
    {
        this->bus_ = g_test_dbus_new(G_TEST_DBUS_NONE);
        g_test_dbus_up(this->bus_);

        GError* error = nullptr;
        this->connection_ = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, &error);
        if (this->connection_ == nullptr)
        {
            this->error_ = std::string("failed to connect to the private session bus: ") +
                           (error != nullptr ? error->message : "unknown error");
            g_clear_error(&error);
            return false;
        }
        return true;
    }

    bool create_meminfo_file()
    {
        GError* error = nullptr;
        gchar* path = nullptr;
        const gint fd = g_file_open_tmp("kcd-health-meminfo-XXXXXX", &path, &error);
        if (fd < 0)
        {
            this->error_ = std::string("failed to create meminfo temp file: ") +
                           (error != nullptr ? error->message : "unknown error");
            g_clear_error(&error);
            return false;
        }

        close(fd);
        this->meminfo_path_ = path;
        g_free(path);
        return true;
    }

    bool create_settings()
    {
        this->settings_ = Gio::Settings::create(kSchemaId);
        if (!this->settings_)
        {
            this->error_ = "failed to create health memory settings";
            return false;
        }
        return true;
    }

    bool start_notifier()
    {
        GError* error = nullptr;
        gchar* path = nullptr;
        const gint fd = g_file_open_tmp("kcd-health-notify-XXXXXX", &path, &error);
        if (fd < 0)
        {
            this->error_ = std::string("failed to create notifier ready file: ") +
                           (error != nullptr ? error->message : "unknown error");
            g_clear_error(&error);
            return false;
        }

        close(fd);
        g_unlink(path);
        this->ready_path_ = path;
        g_free(path);

        std::string executable = HEALTH_NOTIFY_BIN;
        gchar* argv[] = {&executable[0], &this->ready_path_[0], nullptr};
        if (!g_spawn_async(nullptr, argv, nullptr, G_SPAWN_DO_NOT_REAP_CHILD, nullptr, nullptr, &this->notify_pid_, &error))
        {
            this->error_ = std::string("failed to start fake notifier: ") +
                           (error != nullptr ? error->message : "unknown error");
            g_clear_error(&error);
            return false;
        }

        const gint64 deadline = g_get_monotonic_time() + 3000 * 1000;
        while (g_get_monotonic_time() < deadline)
        {
            if (g_file_test(this->ready_path_.c_str(), G_FILE_TEST_EXISTS))
            {
                uint32_t count = 0;
                std::string probe_error;
                if (!this->notify_count(&count, &probe_error))
                {
                    this->error_ = "fake notifier is not reachable: " + probe_error;
                    return false;
                }
                return true;
            }
            g_usleep(20000);
        }

        this->error_ = "fake notifier did not become ready";
        return false;
    }

    bool load_plugin()
    {
        this->module_.reset(new Glib::Module(HEALTH_PLUGIN_PATH));
        if (!this->module_ || !(*this->module_))
        {
            this->error_ = "failed to load health plugin";
            return false;
        }

        void* new_function = nullptr;
        void* delete_function = nullptr;
        if (!this->module_->get_symbol("new_plugin", new_function) ||
            !this->module_->get_symbol("delete_plugin", delete_function))
        {
            this->error_ = "failed to resolve health plugin symbols";
            return false;
        }

        auto new_plugin = reinterpret_cast<Kiran::NewPluginFun>(new_function);
        this->delete_plugin_ = reinterpret_cast<Kiran::DelPluginFun>(delete_function);
        this->plugin_handle_ = new_plugin();
        this->plugin_ = static_cast<Kiran::Plugin*>(this->plugin_handle_);
        this->health_plugin_ = dynamic_cast<Kiran::IHealthTestInterface*>(this->plugin_);
        if (this->plugin_ == nullptr || this->health_plugin_ == nullptr)
        {
            this->error_ = "failed to obtain the health plugin test interface";
            return false;
        }

        this->health_plugin_->set_memory_sample_reader(
            [this](Kiran::MemorySample* sample, std::string* error)
            {
                return this->read_sample(sample, error);
            });
        return true;
    }

    void unload_plugin()
    {
        if (this->plugin_handle_ != nullptr && this->delete_plugin_ != nullptr)
        {
            this->delete_plugin_(this->plugin_handle_);
        }
        this->plugin_handle_ = nullptr;
        this->plugin_ = nullptr;
        this->health_plugin_ = nullptr;
        this->delete_plugin_ = nullptr;
        this->module_.reset();
    }

    bool read_sample(Kiran::MemorySample* sample, std::string* error)
    {
        if (!Kiran::read_memory_info(this->meminfo_path_, &sample->info, error))
        {
            return false;
        }
        sample->now = this->clock_;
        return true;
    }

    bool write_meminfo(const std::string& content)
    {
        GError* error = nullptr;
        if (!g_file_set_contents(this->meminfo_path_.c_str(), content.c_str(), -1, &error))
        {
            this->error_ = std::string("failed to write meminfo: ") +
                           (error != nullptr ? error->message : "unknown error");
            g_clear_error(&error);
            return false;
        }
        return true;
    }

    GVariant* call(const char* interface_name,
                   const char* method_name,
                   GVariant* parameters,
                   const GVariantType* reply_type,
                   std::string* error)
    {
        if (this->connection_ == nullptr)
        {
            if (error != nullptr)
            {
                *error = "not connected to the private session bus";
            }
            return nullptr;
        }

        GError* gerror = nullptr;
        GVariant* reply = g_dbus_connection_call_sync(this->connection_,
                                                      kNotifyService,
                                                      kNotifyPath,
                                                      interface_name,
                                                      method_name,
                                                      parameters,
                                                      reply_type,
                                                      G_DBUS_CALL_FLAGS_NONE,
                                                      kDbusCallTimeoutMs,
                                                      nullptr,
                                                      &gerror);
        if (reply == nullptr)
        {
            if (error != nullptr)
            {
                *error = gerror != nullptr ? gerror->message : "notifier call failed";
            }
            g_clear_error(&gerror);
        }
        return reply;
    }

private:
    GTestDBus* bus_ = nullptr;
    GDBusConnection* connection_ = nullptr;
    gint notify_pid_ = 0;
    std::string ready_path_;
    std::string meminfo_path_;
    std::string skip_reason_;
    std::string error_;
    bool ready_ = false;
    int64_t clock_ = 0;

    Glib::RefPtr<Gio::Settings> settings_;
    std::unique_ptr<Glib::Module> module_;
    void* plugin_handle_ = nullptr;
    Kiran::Plugin* plugin_ = nullptr;
    Kiran::IHealthTestInterface* health_plugin_ = nullptr;
    Kiran::DelPluginFun delete_plugin_ = nullptr;
    bool active_ = false;
};

HealthMemoryEnvironment* g_environment = nullptr;

class HealthMemoryTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        ASSERT_NE(g_environment, nullptr);
        if (!g_environment->skip_reason().empty())
        {
            KIRAN_TEST_SKIP(g_environment->skip_reason());
        }
        ASSERT_TRUE(g_environment->ready()) << g_environment->error();

        g_environment->stop_plugin();
        g_environment->reset_settings();
        ASSERT_TRUE(g_environment->write_memory_sample(300, 0)) << g_environment->error();

        std::string error;
        ASSERT_TRUE(g_environment->clear_notifier(&error)) << error;
        ASSERT_TRUE(g_environment->set_notifier_reject(false, &error)) << error;
        g_environment->wait_ms(100);
    }

    void TearDown() override
    {
        if (g_environment != nullptr)
        {
            g_environment->stop_plugin();
        }
    }

    void start_plugin()
    {
        std::string error;
        ASSERT_TRUE(g_environment->start_plugin(&error)) << error;
    }

    void set_empty_memory_sample_reader()
    {
        g_environment->set_empty_memory_sample_reader();
    }

    void stop_plugin()
    {
        g_environment->stop_plugin();
    }

    void write_memory_sample(uint64_t available_mib, int64_t now)
    {
        ASSERT_TRUE(g_environment->write_memory_sample(available_mib, now)) << g_environment->error();
    }

    void write_memory_total_and_available(uint64_t total_mib, uint64_t available_mib, int64_t now)
    {
        ASSERT_TRUE(g_environment->write_memory_total_and_available(total_mib, available_mib, now))
            << g_environment->error();
    }

    void write_meminfo_content(const std::string& content, int64_t now)
    {
        ASSERT_TRUE(g_environment->write_meminfo_content(content, now)) << g_environment->error();
    }

    void trigger_memory_check()
    {
        g_environment->trigger_memory_check();
        g_environment->wait_ms(300);
    }

    void wait_ms(int milliseconds)
    {
        g_environment->wait_ms(milliseconds);
    }

    bool set_notifier_reject(bool reject)
    {
        std::string error;
        if (!g_environment->set_notifier_reject(reject, &error))
        {
            ADD_FAILURE() << error;
            return false;
        }
        return true;
    }

    uint32_t notify_count()
    {
        uint32_t count = 0;
        std::string error;
        if (!g_environment->notify_count(&count, &error))
        {
            ADD_FAILURE() << error;
            return 0;
        }
        return count;
    }

    std::vector<NotifyCall> notify_calls()
    {
        std::vector<NotifyCall> calls;
        std::string error;
        if (!g_environment->notify_calls(&calls, &error))
        {
            ADD_FAILURE() << error;
        }
        return calls;
    }

    void set_memory_enabled(bool enabled)
    {
        g_environment->set_memory_enabled(enabled);
    }

    void set_memory_double(const std::string& key, double value)
    {
        g_environment->set_memory_double(key, value);
    }

    std::vector<uint32_t> closed_notification_ids()
    {
        std::vector<uint32_t> ids;
        std::string error;
        if (!g_environment->notify_closed(&ids, &error))
        {
            ADD_FAILURE() << error;
        }
        return ids;
    }

    bool wait_for_closed_notification(uint32_t id, int timeout_ms)
    {
        const gint64 deadline = g_get_monotonic_time() + static_cast<gint64>(timeout_ms) * 1000;
        while (true)
        {
            const std::vector<uint32_t> ids = this->closed_notification_ids();
            if (std::find(ids.begin(), ids.end(), id) != ids.end())
            {
                return true;
            }
            if (g_get_monotonic_time() >= deadline)
            {
                ADD_FAILURE() << "expected notification " << id << " to be closed";
                return false;
            }
            g_environment->wait_ms(20);
        }
    }

    bool wait_for_notify_count(uint32_t expected, int timeout_ms)
    {
        const gint64 deadline = g_get_monotonic_time() + static_cast<gint64>(timeout_ms) * 1000;
        while (true)
        {
            uint32_t count = 0;
            std::string error;
            if (!g_environment->notify_count(&count, &error))
            {
                ADD_FAILURE() << error;
                return false;
            }
            if (count >= expected)
            {
                return true;
            }
            if (g_get_monotonic_time() >= deadline)
            {
                ADD_FAILURE() << "expected at least " << expected << " notifications, got " << count;
                return false;
            }
            g_environment->wait_ms(20);
        }
    }
};

} // namespace

namespace
{
TEST_F(HealthMemoryTest, testMemoryTimeline)
{
    start_plugin();

    // 首次提示：300 MiB -> 200 MiB
    write_memory_sample(200, 5);
    ASSERT_TRUE(wait_for_notify_count(1, 3000));
    EXPECT_EQ(1u, notify_count());
    std::vector<NotifyCall> records = notify_calls();
    ASSERT_FALSE(records.empty());
    EXPECT_EQ("Memory is running low", records.front().summary);

    // 下降不足：200 -> 198 MiB，低于 2%（40.96 MiB）
    write_memory_sample(198, 10);
    wait_ms(1500);
    EXPECT_EQ(1u, notify_count());

    // 间隔不足：200 -> 150 MiB，下降达标但只过 55 秒
    write_memory_sample(150, 60);
    wait_ms(1500);
    EXPECT_EQ(1u, notify_count());

    // 再次提示：间隔达到 5 分钟
    write_memory_sample(150, 370);
    ASSERT_TRUE(wait_for_notify_count(2, 3000));
    EXPECT_EQ(2u, notify_count());

    // 未到恢复线：250 MiB 高于阈值但低于 15% 恢复线（307.2 MiB），保留已通知状态
    write_memory_sample(250, 380);
    wait_ms(1500);
    EXPECT_EQ(2u, notify_count());

    // 仍低内存且相对上次提示下降不足：不应提示；若状态被误清除，这里会按首次提示多发一条
    write_memory_sample(150, 700);
    wait_ms(1500);
    EXPECT_EQ(2u, notify_count());

    // 恢复到 400 MiB（高于恢复线）清除已通知状态
    write_memory_sample(400, 710);
    wait_ms(1500);
    EXPECT_EQ(2u, notify_count());

    // 恢复后再次低内存：重新按首次提示
    write_memory_sample(200, 720);
    ASSERT_TRUE(wait_for_notify_count(3, 3000));
    EXPECT_EQ(3u, notify_count());
}

TEST_F(HealthMemoryTest, testMemoryNotificationRetry)
{
    start_plugin();
    ASSERT_TRUE(set_notifier_reject(true));

    write_memory_sample(200, 0);
    wait_ms(2000);
    EXPECT_EQ(0u, notify_count());

    ASSERT_TRUE(set_notifier_reject(false));
    ASSERT_TRUE(wait_for_notify_count(1, 3000));

    const std::vector<NotifyCall> records = notify_calls();
    ASSERT_EQ(1u, records.size());
    const NotifyCall& record = records.front();
    EXPECT_EQ("kiran-cc-daemon", record.app_name);
    EXPECT_EQ("dialog-warning", record.icon);
    EXPECT_EQ("Memory is running low", record.summary);
    EXPECT_EQ(0u, record.body.find("Only "));
    EXPECT_NE(std::string::npos, record.body.find("200.0 MiB"));
    EXPECT_EQ(15000, record.timeout);
    EXPECT_EQ(1, record.urgency);
    EXPECT_TRUE(record.actions.empty());

    // 下一周期仍为同一低内存样本，不应再次提示
    wait_ms(1200);
    EXPECT_EQ(1u, notify_count());
}

TEST_F(HealthMemoryTest, testMemoryParsingFallback)
{
    start_plugin();

    // MemAvailable 缺失：按 MemFree + Buffers + Cached + SReclaimable 估算，合计 200 MiB
    write_meminfo_content("MemTotal:        2097152 kB\n"
                          "MemFree:          102400 kB\n"
                          "Buffers:           10240 kB\n"
                          "Cached:            81920 kB\n"
                          "SReclaimable:      10240 kB\n",
                          0);
    trigger_memory_check();
    ASSERT_TRUE(wait_for_notify_count(1, 3000));
    const std::vector<NotifyCall> records = notify_calls();
    ASSERT_FALSE(records.empty());
    EXPECT_NE(std::string::npos, records.front().body.find("200.0 MiB"));

    // 缺少 MemTotal：读取失败，跳过本轮判定并保留已通知状态
    write_meminfo_content("MemFree:          102400 kB\n"
                          "MemAvailable:     200000 kB\n",
                          10);
    trigger_memory_check();
    wait_ms(300);
    EXPECT_EQ(1u, notify_count());

    // 仍低内存但相对上次提示只降 2 MiB：不提示，说明读取失败没有清空状态
    write_memory_sample(198, 20);
    trigger_memory_check();
    wait_ms(300);
    EXPECT_EQ(1u, notify_count());

    // 下降 50 MiB 且间隔满 5 分钟：再次提示
    write_memory_sample(150, 370);
    trigger_memory_check();
    ASSERT_TRUE(wait_for_notify_count(2, 3000));
}

TEST_F(HealthMemoryTest, testMemoryZeroMemAvailable)
{
    start_plugin();

    // MemAvailable 存在且为 0 时按真实采样值处理，不按缺失估算
    write_meminfo_content("MemTotal:        2097152 kB\n"
                          "MemAvailable:          0 kB\n"
                          "MemFree:               0 kB\n"
                          "Buffers:               0 kB\n"
                          "Cached:           524288 kB\n"
                          "SReclaimable:          0 kB\n",
                          0);
    trigger_memory_check();
    ASSERT_TRUE(wait_for_notify_count(1, 3000));
}

TEST_F(HealthMemoryTest, testMemoryThresholds)
{
    start_plugin();

    // 512 MiB 机器：百分比阈值约 51 MiB，由 200 MiB 下限保底
    write_memory_total_and_available(512, 220, 10);
    trigger_memory_check();
    wait_ms(300);
    EXPECT_EQ(0u, notify_count());

    write_memory_total_and_available(512, 180, 20);
    trigger_memory_check();
    ASSERT_TRUE(wait_for_notify_count(1, 3000));

    // 64 GiB 机器：阈值取总量 10%，约 6.4 GiB；先回到恢复线以上清除状态
    write_memory_total_and_available(65536, 16384, 30);
    trigger_memory_check();
    wait_ms(300);
    EXPECT_EQ(1u, notify_count());

    write_memory_total_and_available(65536, 7168, 40); // 7 GiB 高于阈值，不告警
    trigger_memory_check();
    wait_ms(300);
    EXPECT_EQ(1u, notify_count());

    write_memory_total_and_available(65536, 6144, 50); // 6 GiB 低于阈值，告警
    trigger_memory_check();
    ASSERT_TRUE(wait_for_notify_count(2, 3000));
    const std::vector<NotifyCall> records = notify_calls();
    ASSERT_EQ(2u, records.size());
    EXPECT_NE(std::string::npos, records.back().body.find("6.0 GiB"));
}

TEST_F(HealthMemoryTest, testMemoryNotifyBoundaries)
{
    start_plugin();

    write_memory_sample(200, 0);
    trigger_memory_check();
    ASSERT_TRUE(wait_for_notify_count(1, 3000));

    // 间隔差 1 秒：下降 50 MiB 达标，但 elapsed=299 < 300，不提示
    write_memory_sample(150, 299);
    trigger_memory_check();
    wait_ms(300);
    EXPECT_EQ(1u, notify_count());

    // 间隔正好 300 秒：按 >= 判定，再次提示
    write_memory_sample(150, 300);
    trigger_memory_check();
    ASSERT_TRUE(wait_for_notify_count(2, 3000));

    // 下降量差一点：40 MiB < 总量 2%（40.96 MiB），即使间隔满足也不提示
    write_memory_sample(110, 700);
    trigger_memory_check();
    wait_ms(300);
    EXPECT_EQ(2u, notify_count());

    // 下降 42 MiB > 40.96 MiB 且间隔满足：再次提示
    write_memory_sample(108, 700);
    trigger_memory_check();
    ASSERT_TRUE(wait_for_notify_count(3, 3000));
}

TEST_F(HealthMemoryTest, testMemoryRecoveryThreshold)
{
    // 512 MiB：告警线取 200 MiB，恢复线为 200 + (0.15 - 0.10) * 512 = 225.6 MiB
    write_memory_total_and_available(512, 190, 0);
    start_plugin();
    ASSERT_TRUE(wait_for_notify_count(1, 3000));

    // 210 MiB 高于告警线，低于恢复线，保持已通知状态
    write_memory_total_and_available(512, 210, 5);
    trigger_memory_check();
    wait_ms(300);
    EXPECT_EQ(1u, notify_count());

    // 再次低于阈值：状态未清除且下降不足 2%，不重复提示
    write_memory_total_and_available(512, 180, 10);
    trigger_memory_check();
    wait_ms(300);
    EXPECT_EQ(1u, notify_count());

    // 230 MiB 高于恢复线，清除状态
    write_memory_total_and_available(512, 230, 20);
    trigger_memory_check();
    wait_ms(300);
    EXPECT_EQ(1u, notify_count());

    // 再次低内存按首次提示
    write_memory_total_and_available(512, 180, 30);
    trigger_memory_check();
    ASSERT_TRUE(wait_for_notify_count(2, 3000));
}

TEST_F(HealthMemoryTest, testMemoryRecoveryConfigFallback)
{
    set_memory_double("warning-percent", 0.20);
    set_memory_double("recover-percent", 0.10);
    write_memory_total_and_available(1024, 200, 0);
    start_plugin();
    ASSERT_TRUE(wait_for_notify_count(1, 3000));

    // 恢复比例回退为 warning + 默认差值 0.05，恢复线为 204.8 + 51.2 = 256 MiB
    write_memory_total_and_available(1024, 220, 5);
    trigger_memory_check();
    wait_ms(300);
    EXPECT_EQ(1u, notify_count());

    write_memory_total_and_available(1024, 190, 10);
    trigger_memory_check();
    wait_ms(300);
    EXPECT_EQ(1u, notify_count());

    write_memory_total_and_available(1024, 260, 20);
    trigger_memory_check();
    wait_ms(300);
    EXPECT_EQ(1u, notify_count());

    write_memory_total_and_available(1024, 190, 30);
    trigger_memory_check();
    ASSERT_TRUE(wait_for_notify_count(2, 3000));
}

TEST_F(HealthMemoryTest, testMemoryDisableClosesNotification)
{
    start_plugin();

    write_memory_sample(200, 0);
    ASSERT_TRUE(wait_for_notify_count(1, 3000));
    const uint32_t notification_id = notify_calls().back().id;

    set_memory_enabled(false);
    ASSERT_TRUE(wait_for_closed_notification(notification_id, 3000));

    // 停用期间不再检查，重新启用后按当前样本首次提示
    write_memory_sample(150, 370);
    wait_ms(1500);
    EXPECT_EQ(1u, notify_count());

    set_memory_enabled(true);
    ASSERT_TRUE(wait_for_notify_count(2, 3000));
}

TEST_F(HealthMemoryTest, testPluginStopClosesNotification)
{
    start_plugin();

    write_memory_sample(200, 0);
    ASSERT_TRUE(wait_for_notify_count(1, 3000));
    const uint32_t notification_id = notify_calls().back().id;

    stop_plugin();
    ASSERT_TRUE(wait_for_closed_notification(notification_id, 3000));

    write_memory_sample(150, 370);
    wait_ms(1500);
    EXPECT_EQ(1u, notify_count());
}

/* 空回调被忽略，插件沿用已有注入实现完成激活 */
TEST_F(HealthMemoryTest, testEmptySampleReaderIgnored)
{
    set_empty_memory_sample_reader();
    start_plugin();

    write_memory_sample(200, 5);
    ASSERT_TRUE(wait_for_notify_count(1, 3000));
    EXPECT_EQ(1u, notify_count());
}

} // namespace

int main(int argc, char** argv)
{
    setlocale(LC_ALL, "C");
    g_setenv("LANGUAGE", "C", TRUE);
    g_setenv("GSETTINGS_BACKEND", "memory", TRUE);
    g_setenv("GSETTINGS_SCHEMA_DIR", HEALTH_SCHEMA_DIR, TRUE);

    klog_gtk3_init(std::string(), "kylinsec-session", "kiran-cc-daemon", "kiran-cc-health-test");

    Gio::init();

    testing::InitGoogleTest(&argc, argv);
    g_environment = new HealthMemoryEnvironment();
    testing::AddGlobalTestEnvironment(g_environment);
    return RUN_ALL_TESTS();
}
