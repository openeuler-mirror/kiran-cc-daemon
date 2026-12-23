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

/* health 集成测试的环境准备与清理：mount namespace、测试 fstab、FUSE、私有总线、假通知服务。 */

#include <fcntl.h>
#include <poll.h>
#include <sched.h>
#include <signal.h>
#include <sys/mount.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <QDebug>
#include <QString>

#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#ifndef HEALTH_NOTIFY_BIN
#error "HEALTH_NOTIFY_BIN is not defined"
#endif
#ifndef HEALTH_FUSE_BIN
#error "HEALTH_FUSE_BIN is not defined"
#endif
#ifndef HEALTH_ANALYZER_BIN
#error "HEALTH_ANALYZER_BIN is not defined"
#endif
#ifndef HEALTH_PLUGIN_BIN
#error "HEALTH_PLUGIN_BIN is not defined"
#endif
#ifndef HEALTH_SCHEMA_DIR
#error "HEALTH_SCHEMA_DIR is not defined"
#endif

namespace
{
constexpr const char *kFstabPath = "/etc/fstab";
constexpr const char *kMntRoot = "/mnt";
constexpr const char *kMountA = "/mnt/health-test-a";
constexpr const char *kMountB = "/mnt/health-test-b";
constexpr int kReadyTimeoutMs = 5000;

std::string g_tmpDir;
std::vector<pid_t> g_children;
bool g_tmpfsMounted = false;
bool g_fstabMounted = false;
bool g_mountAMounted = false;
bool g_mountBMounted = false;
bool g_cleanupDone = false;

void logError(const std::string &message)
{
    qCritical().noquote() << QStringLiteral("health-system:") << QString::fromStdString(message);
}

int skipTest(const std::string &reason)
{
    qInfo().noquote() << QStringLiteral("SKIP:") << QString::fromStdString(reason);
    return 77;
}

bool pathExists(const std::string &path)
{
    return access(path.c_str(), F_OK) == 0;
}

bool pathExecutable(const std::string &path)
{
    return access(path.c_str(), X_OK) == 0;
}

bool executableInPath(const std::string &name)
{
    const char *pathEnv = getenv("PATH");
    if (pathEnv == nullptr)
        return false;

    std::istringstream stream(pathEnv);
    std::string directory;
    while (std::getline(stream, directory, ':'))
    {
        if (directory.empty())
            continue;
        if (pathExecutable(directory + "/" + name))
            return true;
    }
    return false;
}

bool writeTextFile(const std::string &path, const std::string &content)
{
    std::ofstream file(path, std::ios::trunc);
    if (!file.is_open())
        return false;
    file << content;
    file.flush();
    return file.good();
}

bool isMounted(const std::string &mountPath)
{
    std::ifstream mounts("/proc/self/mounts");
    if (!mounts.is_open())
        return false;

    std::string line;
    while (std::getline(mounts, line))
    {
        std::istringstream fields(line);
        std::string device;
        std::string mountPoint;
        if (fields >> device >> mountPoint && mountPoint == mountPath)
            return true;
    }
    return false;
}

bool waitForMount(const std::string &mountPath, int timeoutMs)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    while (std::chrono::steady_clock::now() < deadline)
    {
        if (isMounted(mountPath))
            return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    return isMounted(mountPath);
}

bool waitForFile(const std::string &path, int timeoutMs)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    while (std::chrono::steady_clock::now() < deadline)
    {
        if (pathExists(path))
            return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    return pathExists(path);
}

pid_t spawnProcess(const std::vector<std::string> &arguments, bool quiet)
{
    const pid_t pid = fork();
    if (pid < 0)
        return -1;

    if (pid == 0)
    {
        prctl(PR_SET_PDEATHSIG, SIGKILL);
        if (quiet)
        {
            const int devNull = open("/dev/null", O_RDWR);
            if (devNull >= 0)
            {
                dup2(devNull, STDOUT_FILENO);
                dup2(devNull, STDERR_FILENO);
                if (devNull > STDERR_FILENO)
                    close(devNull);
            }
        }

        std::vector<char *> argv;
        argv.reserve(arguments.size() + 1);
        for (const auto &argument : arguments)
            argv.push_back(const_cast<char *>(argument.c_str()));
        argv.push_back(nullptr);

        execvp(argv[0], argv.data());
        _exit(127);
    }
    return pid;
}

int runAndWait(const std::vector<std::string> &arguments, bool quiet)
{
    const pid_t pid = spawnProcess(arguments, quiet);
    if (pid < 0)
        return -1;

    int status = 0;
    if (waitpid(pid, &status, 0) != pid)
        return -1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

bool processAlive(pid_t pid)
{
    if (pid <= 0)
        return false;
    int status = 0;
    const pid_t result = waitpid(pid, &status, WNOHANG);
    return result == 0;
}

void terminateProcess(pid_t pid)
{
    if (pid <= 0)
        return;

    kill(pid, SIGTERM);
    for (int i = 0; i < 20; ++i)
    {
        int status = 0;
        if (waitpid(pid, &status, WNOHANG) == pid)
            return;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    kill(pid, SIGKILL);
    waitpid(pid, nullptr, 0);
}

std::vector<pid_t> childProcessIds()
{
    std::vector<pid_t> result;
    DIR *proc = opendir("/proc");
    if (proc == nullptr)
        return result;

    const pid_t self = getpid();
    while (struct dirent *entry = readdir(proc))
    {
        const char *name = entry->d_name;
        if (*name == '\0')
            continue;
        bool numeric = true;
        for (const char *character = name; *character != '\0'; ++character)
        {
            if (!std::isdigit(static_cast<unsigned char>(*character)))
            {
                numeric = false;
                break;
            }
        }
        if (!numeric)
            continue;

        const pid_t pid = static_cast<pid_t>(std::strtol(name, nullptr, 10));
        if (pid <= 0 || pid == self)
            continue;

        std::ifstream statFile("/proc/" + std::string(name) + "/stat");
        std::string line;
        if (!std::getline(statFile, line))
            continue;
        const auto closeParen = line.rfind(')');
        if (closeParen == std::string::npos)
            continue;
        std::istringstream rest(line.substr(closeParen + 1));
        char state = 0;
        int parent = 0;
        if (!(rest >> state >> parent))
            continue;
        if (parent == self)
            result.push_back(pid);
    }
    closedir(proc);
    return result;
}

void cleanup()
{
    if (g_cleanupDone)
        return;
    g_cleanupDone = true;

    for (auto it = g_children.rbegin(); it != g_children.rend(); ++it)
        terminateProcess(*it);
    g_children.clear();

    /* 测试进程重挂的 FUSE 进程会被 subreaper 收养，统一终结，避免进程残留。 */
    for (int round = 0; round < 3; ++round)
    {
        const std::vector<pid_t> orphans = childProcessIds();
        if (orphans.empty())
            break;
        for (const pid_t pid : orphans)
            terminateProcess(pid);
    }

    if (g_mountBMounted)
        umount2(kMountB, MNT_DETACH);
    if (g_mountAMounted)
        umount2(kMountA, MNT_DETACH);
    if (g_fstabMounted)
        umount2(kFstabPath, MNT_DETACH);
    if (g_tmpfsMounted)
        umount2(kMntRoot, MNT_DETACH);

    if (!g_tmpDir.empty())
    {
        std::error_code error;
        std::filesystem::remove_all(g_tmpDir, error);
        g_tmpDir.clear();
    }
}

/* 返回 0 表示成功，-1 表示环境不支持，1 表示设置失败。 */
int enterMountNamespace()
{
    if (unshare(CLONE_NEWNS) != 0)
        return errno == EPERM ? -1 : 1;

    if (mount(nullptr, "/", nullptr, MS_REC | MS_PRIVATE, nullptr) != 0)
        return 1;

    if (mount("tmpfs", kMntRoot, "tmpfs", 0, nullptr) != 0)
        return 1;
    g_tmpfsMounted = true;

    std::error_code error;
    std::filesystem::create_directories(kMountA, error);
    if (error)
        return 1;
    std::filesystem::create_directories(kMountB, error);
    if (error)
        return 1;

    const std::string fstab = std::string("/dev/fuse ") + kMountA + " fuse rw,nosuid,nodev 0 0\n" +
                              "/dev/fuse " + kMountB + " fuse rw,nosuid,nodev 0 0\n";
    const std::string fstabFile = g_tmpDir + "/fstab";
    if (!writeTextFile(fstabFile, fstab))
        return 1;

    if (mount(fstabFile.c_str(), kFstabPath, nullptr, MS_BIND, nullptr) != 0)
        return 1;
    g_fstabMounted = true;
    return 0;
}

bool startSessionBus(std::string *address)
{
    int pipeFds[2] = {-1, -1};
    if (pipe(pipeFds) != 0)
        return false;

    const pid_t pid = fork();
    if (pid < 0)
    {
        close(pipeFds[0]);
        close(pipeFds[1]);
        return false;
    }
    if (pid == 0)
    {
        prctl(PR_SET_PDEATHSIG, SIGKILL);
        dup2(pipeFds[1], STDOUT_FILENO);
        close(pipeFds[0]);
        close(pipeFds[1]);
        execlp("dbus-daemon", "dbus-daemon", "--session", "--nofork", "--print-address=1",
               static_cast<char *>(nullptr));
        _exit(127);
    }

    close(pipeFds[1]);
    std::string addressText;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(kReadyTimeoutMs);
    while (true)
    {
        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
                                   deadline - std::chrono::steady_clock::now())
                                   .count();
        if (remaining <= 0)
            break;

        struct pollfd pollFd = {pipeFds[0], POLLIN, 0};
        const int ready = poll(&pollFd, 1, static_cast<int>(remaining));
        if (ready < 0 && errno == EINTR)
            continue;
        if (ready <= 0)
            break;
        if ((pollFd.revents & (POLLERR | POLLNVAL)) != 0)
            break;

        char character = 0;
        const ssize_t size = read(pipeFds[0], &character, 1);
        if (size < 0 && (errno == EINTR || errno == EAGAIN))
            continue;
        if (size <= 0)
            break;
        if (character == '\n')
            break;
        addressText.push_back(character);
    }
    close(pipeFds[0]);

    if (addressText.empty())
    {
        terminateProcess(pid);
        return false;
    }
    while (!addressText.empty() && (addressText.back() == '\r' || addressText.back() == ' '))
        addressText.pop_back();

    g_children.push_back(pid);
    *address = addressText;
    return true;
}

bool prepareTestData()
{
    const std::string schemasDir = g_tmpDir + "/schemas";
    const std::string binDir = g_tmpDir + "/bin";
    const std::string analyzerDir = g_tmpDir + "/analyzer";
    const std::string runtimeDir = g_tmpDir + "/runtime";

    std::error_code error;
    for (const auto &directory : {schemasDir, binDir, analyzerDir, runtimeDir})
    {
        std::filesystem::create_directories(directory, error);
        if (error)
            return false;
    }

    const std::string schemaFiles[] = {
        "com.kylinsec.kiran.health.disk.gschema.xml",
        "com.kylinsec.kiran.health.memory.gschema.xml",
    };
    for (const auto &schemaFile : schemaFiles)
    {
        const std::string source = std::string(HEALTH_SCHEMA_DIR) + "/" + schemaFile;
        if (!pathExists(source))
        {
            logError("missing schema file " + source);
            return false;
        }
        std::filesystem::copy_file(source, schemasDir + "/" + schemaFile,
                                   std::filesystem::copy_options::overwrite_existing, error);
        if (error)
            return false;
    }

    if (runAndWait({"glib-compile-schemas", schemasDir}, true) != 0)
    {
        logError("failed to compile test schemas");
        return false;
    }

    const std::string analyzerPath = binDir + "/mate-disk-usage-analyzer";
    if (symlink(HEALTH_ANALYZER_BIN, analyzerPath.c_str()) != 0)
    {
        logError("failed to create analyzer symlink");
        return false;
    }

    if (!writeTextFile(g_tmpDir + "/state-a", "1000 100 4096\n") ||
        !writeTextFile(g_tmpDir + "/state-b", "1000 100 4096\n") ||
        !writeTextFile(g_tmpDir + "/meminfo", "MemTotal: 2097152 kB\nMemAvailable: 307200 kB\n"))
    {
        logError("failed to write test data");
        return false;
    }
    return true;
}

void exportEnvironment(const std::string &busAddress)
{
    const std::string schemasDir = g_tmpDir + "/schemas";

    setenv("GSETTINGS_BACKEND", "memory", 1);
    setenv("XDG_RUNTIME_DIR", (g_tmpDir + "/runtime").c_str(), 1);
    setenv("GSETTINGS_SCHEMA_DIR", schemasDir.c_str(), 1);
    setenv("LANG", "C", 1);
    setenv("LC_ALL", "C", 1);
    setenv("DBUS_SESSION_BUS_ADDRESS", busAddress.c_str(), 1);

    const char *oldPath = getenv("PATH");
    const std::string path = g_tmpDir + "/bin:" + (oldPath != nullptr ? oldPath : "");
    setenv("PATH", path.c_str(), 1);

    setenv("HEALTH_TEST_MEMINFO", (g_tmpDir + "/meminfo").c_str(), 1);
    setenv("HEALTH_TEST_STATE_A", (g_tmpDir + "/state-a").c_str(), 1);
    setenv("HEALTH_TEST_STATE_B", (g_tmpDir + "/state-b").c_str(), 1);
    setenv("HEALTH_TEST_MOUNT_A", kMountA, 1);
    setenv("HEALTH_TEST_MOUNT_B", kMountB, 1);
    setenv("HEALTH_TEST_ANALYZER_OUT", (g_tmpDir + "/analyzer/args").c_str(), 1);
    setenv("HEALTH_TEST_FUSE_BIN", HEALTH_FUSE_BIN, 1);
    setenv("HEALTH_TEST_PLUGIN", HEALTH_PLUGIN_BIN, 1);
}

bool startHelperDaemons()
{
    const std::string readyFile = g_tmpDir + "/notifier.ready";
    const pid_t notifierPid = spawnProcess({HEALTH_NOTIFY_BIN, readyFile}, true);
    if (notifierPid < 0)
    {
        logError("failed to start fake notifier");
        return false;
    }
    g_children.push_back(notifierPid);
    if (!waitForFile(readyFile, kReadyTimeoutMs) || !processAlive(notifierPid))
    {
        logError("fake notifier did not become ready");
        return false;
    }

    const pid_t fusePidA = spawnProcess({HEALTH_FUSE_BIN, g_tmpDir + "/state-a", kMountA}, true);
    if (fusePidA < 0)
    {
        logError("failed to start fuse filesystem for " + std::string(kMountA));
        return false;
    }
    g_children.push_back(fusePidA);
    if (!waitForMount(kMountA, kReadyTimeoutMs))
    {
        logError("fuse mount " + std::string(kMountA) + " did not appear");
        return false;
    }

    const pid_t fusePidB = spawnProcess({HEALTH_FUSE_BIN, g_tmpDir + "/state-b", kMountB}, true);
    if (fusePidB < 0)
    {
        logError("failed to start fuse filesystem for " + std::string(kMountB));
        return false;
    }
    g_children.push_back(fusePidB);
    if (!waitForMount(kMountB, kReadyTimeoutMs))
    {
        logError("fuse mount " + std::string(kMountB) + " did not appear");
        return false;
    }
    g_mountAMounted = true;
    g_mountBMounted = true;
    return true;
}
}  // namespace

void cleanUpHealthTestEnvironment()
{
    cleanup();
}

int setUpHealthTestEnvironment()
{
    /* 测试进程通过 QProcess::startDetached 重挂的 FUSE 进程在测试退出后由测试进程收养并清理。 */
    prctl(PR_SET_CHILD_SUBREAPER, 1);

    if (geteuid() != 0)
        return skipTest("root privileges are required");
    if (access("/dev/fuse", R_OK) != 0)
        return skipTest("/dev/fuse is not readable");
    if (!pathExecutable(HEALTH_NOTIFY_BIN))
        return skipTest("fake notifier is not built");
    if (!pathExecutable(HEALTH_FUSE_BIN))
        return skipTest("fuse test filesystem is not built");
    if (!pathExecutable(HEALTH_ANALYZER_BIN))
        return skipTest("fake analyzer is not built");
    if (!pathExists(HEALTH_PLUGIN_BIN))
        return skipTest("health plugin is not built");
    if (!executableInPath("glib-compile-schemas"))
        return skipTest("glib-compile-schemas is missing");
    if (!executableInPath("dbus-daemon"))
        return skipTest("dbus-daemon is missing");

    char templatePath[] = "/tmp/health-system.XXXXXX";
    char *temporaryDir = mkdtemp(templatePath);
    if (temporaryDir == nullptr)
    {
        logError(std::string("failed to create temporary directory: ") + std::strerror(errno));
        return 1;
    }
    g_tmpDir = temporaryDir;
    std::atexit(cleanUpHealthTestEnvironment);

    const int namespaceResult = enterMountNamespace();
    if (namespaceResult == -1)
    {
        cleanup();
        return skipTest("mount namespace is not permitted");
    }
    if (namespaceResult != 0)
    {
        cleanup();
        logError("failed to prepare mount namespace");
        return 1;
    }

    if (!prepareTestData())
    {
        cleanup();
        return 1;
    }

    std::string busAddress;
    if (!startSessionBus(&busAddress))
    {
        cleanup();
        logError("failed to start private session bus");
        return 1;
    }
    exportEnvironment(busAddress);

    if (!startHelperDaemons())
    {
        cleanup();
        return 1;
    }
    return 0;
}
