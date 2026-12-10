/**
 * Copyright (c) 2020 ~ 2021 KylinSec Co., Ltd.
 * kiran-cc-daemon is licensed under Mulan PSL v2.
 * You can use this software according to the terms and conditions of the Mulan PSL v2.
 * You may obtain a copy of Mulan PSL v2 at:
 *          http://license.coscl.org.cn/MulanPSL2
 * THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
 * EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
 * MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
 * See the Mulan PSL v2 for more details.
 *
 * Author:     wangyucheng <wangyucheng@kylinsec.com.cn>
 */

#include "user-icon-file-helper.h"

#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <limits>
#include <poll.h>
#include <signal.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QIODevice>
#include <QSaveFile>
#include <QtConcurrent>

namespace Kiran
{
namespace
{
// 头像文件大小上限：1MB
constexpr quint64 ICON_FILE_MAX_SIZE = 1048576;
// 降权读取头像的超时时间（毫秒）
constexpr int ICON_FILE_COPY_TIMEOUT_MS = 10000;

enum CopyIconExitCode
{
    COPY_ICON_EXIT_SUCCESS = 0,
    COPY_ICON_EXIT_SWITCH_USER_FAILED,
    COPY_ICON_EXIT_OPEN_FAILED,
    COPY_ICON_EXIT_STAT_FAILED,
    COPY_ICON_EXIT_NOT_REGULAR,
    COPY_ICON_EXIT_TOO_LARGE,
    COPY_ICON_EXIT_READ_FAILED
};

/*
 * fork 后子进程约束（多线程 daemon）：
 * - 仅调用方线程存在，其它线程持有的锁不会释放
 * - 子进程路径只允许 async-signal-safe / 简单 POSIX 接口，禁止 Qt、堆分配等
 * - 函数名以 forkSafe 开头的仅供 fork 子进程（及子进程调用链）使用
 * - 未带 forkSafe 前缀的辅助函数仅在父进程使用
 */

// forkSafe：基于 write() 写满指定字节
bool forkSafeWriteAll(int fd, const void *buffer, size_t count)
{
    const auto *p = static_cast<const uint8_t *>(buffer);
    while (count > 0)
    {
        const ssize_t bytes = write(fd, p, count);
        if (bytes < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }
            return false;
        }
        if (bytes == 0)
        {
            errno = EIO;
            return false;
        }
        p += bytes;
        count -= static_cast<size_t>(bytes);
    }
    return true;
}

// forkSafe：fd -> fd 限长拷贝
bool forkSafeCopyFdContents(int sourceFd, int destinationFd, quint64 maxSize)
{
    quint64 totalBytes = 0;
    while (true)
    {
        uint8_t buffer[8192];
        const ssize_t bytes = read(sourceFd, buffer, sizeof(buffer));
        if (bytes < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }
            return false;
        }
        if (bytes == 0)
        {
            return true;
        }
        if (totalBytes + static_cast<quint64>(bytes) > maxSize)
        {
            errno = EFBIG;
            return false;
        }
        if (!forkSafeWriteAll(destinationFd, buffer, static_cast<size_t>(bytes)))
        {
            return false;
        }
        totalBytes += static_cast<quint64>(bytes);
    }
}

// 仅父进程：读管道并写入 QIODevice（不可在 fork 子进程中调用）
bool copyFdToDevice(int sourceFd, QIODevice *device, quint64 maxSize, int timeoutMs)
{
    quint64 totalBytes = 0;
    const qint64 deadline = QDateTime::currentMSecsSinceEpoch() + timeoutMs;

    while (true)
    {
        const qint64 remaining = deadline - QDateTime::currentMSecsSinceEpoch();
        if (remaining <= 0)
        {
            errno = ETIMEDOUT;
            return false;
        }

        pollfd pfd{};
        pfd.fd = sourceFd;
        pfd.events = POLLIN;
        const int pollRet = poll(&pfd, 1, static_cast<int>(remaining));
        if (pollRet < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }
            return false;
        }
        if (pollRet == 0)
        {
            errno = ETIMEDOUT;
            return false;
        }

        uint8_t buffer[8192];
        const ssize_t bytes = read(sourceFd, buffer, sizeof(buffer));
        if (bytes < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }
            return false;
        }
        if (bytes == 0)
        {
            return true;
        }
        if (totalBytes + static_cast<quint64>(bytes) > maxSize)
        {
            errno = EFBIG;
            return false;
        }
        if (device->write(reinterpret_cast<const char *>(buffer), bytes) != bytes)
        {
            errno = EIO;
            return false;
        }
        totalBytes += static_cast<quint64>(bytes);
    }
}

// 仅父进程：限时回收子进程，超时则 SIGKILL，避免工作线程永久阻塞。
// 返回 true 表示 waitpid 收到该子进程退出；statusOut 在成功或 kill 后均可选带回。
bool waitChildWithTimeout(pid_t pid, int timeoutMs, int *statusOut = nullptr)
{
    int status = 0;
    const qint64 deadline = QDateTime::currentMSecsSinceEpoch() + timeoutMs;
    while (true)
    {
        const pid_t waited = waitpid(pid, &status, WNOHANG);
        if (waited == pid)
        {
            if (statusOut != nullptr)
            {
                *statusOut = status;
            }
            return true;
        }
        if (waited < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }
            kill(pid, SIGKILL);
            waitpid(pid, &status, 0);
            if (statusOut != nullptr)
            {
                *statusOut = status;
            }
            return false;
        }
        if (QDateTime::currentMSecsSinceEpoch() >= deadline)
        {
            kill(pid, SIGKILL);
            waitpid(pid, &status, 0);
            if (statusOut != nullptr)
            {
                *statusOut = status;
            }
            return false;
        }
        poll(nullptr, 0, 50);
    }
}

// 仅父进程：在 fork 前计算子进程关闭多余 fd 的扫描上界
long getOpenFdLimit(int keepFd)
{
    struct rlimit limit
    {
    };
    long maxFd = -1;
    if (getrlimit(RLIMIT_NOFILE, &limit) == 0 &&
        limit.rlim_cur != RLIM_INFINITY &&
        limit.rlim_cur <= static_cast<rlim_t>(std::numeric_limits<long>::max()))
    {
        maxFd = static_cast<long>(limit.rlim_cur);
    }
    if (maxFd < 0)
    {
        maxFd = sysconf(_SC_OPEN_MAX);
    }
    if (maxFd < 0)
    {
        maxFd = 1024;
    }
    if (keepFd >= maxFd)
    {
        maxFd = keepFd + 1;
    }
    return maxFd;
}

// forkSafe：关闭除 keepFd 外的已打开 fd
void forkSafeCloseExtraFds(int keepFd, long maxFd)
{
    for (long fd = 0; fd < maxFd; ++fd)
    {
        if (fd == keepFd)
        {
            continue;
        }
        close(static_cast<int>(fd));
    }
}

// forkSafe：降权到调用者身份
void forkSafeBecomeUser(uid_t uid, gid_t gid, const char *userName)
{
    if (userName == nullptr ||
        initgroups(userName, gid) != 0 ||
        setgid(gid) != 0 ||
        setuid(uid) != 0)
    {
        _exit(COPY_ICON_EXIT_SWITCH_USER_FAILED);
    }
}

// forkSafe 子进程入口：降权后对同一 fd 做 open/fstat/限长 read，写入管道
void forkSafeCopyIconFileAsUser(const char *filename, uid_t uid, gid_t gid, const char *userName, int outputFd, long maxFd)
{
    forkSafeCloseExtraFds(outputFd, maxFd);
    forkSafeBecomeUser(uid, gid, userName);

    const int fd = open(filename, O_RDONLY | O_CLOEXEC);
    if (fd < 0)
    {
        _exit(COPY_ICON_EXIT_OPEN_FAILED);
    }

    struct stat st
    {
    };
    if (fstat(fd, &st) < 0)
    {
        _exit(COPY_ICON_EXIT_STAT_FAILED);
    }
    if (!S_ISREG(st.st_mode))
    {
        _exit(COPY_ICON_EXIT_NOT_REGULAR);
    }
    if (static_cast<quint64>(st.st_size) > ICON_FILE_MAX_SIZE)
    {
        _exit(COPY_ICON_EXIT_TOO_LARGE);
    }
    if (!forkSafeCopyFdContents(fd, outputFd, ICON_FILE_MAX_SIZE))
    {
        _exit(errno == EFBIG ? COPY_ICON_EXIT_TOO_LARGE : COPY_ICON_EXIT_READ_FAILED);
    }
    _exit(COPY_ICON_EXIT_SUCCESS);
}
}  // namespace

CCErrorCode UserIconFileHelper::copyAsCaller(uid_t uid,
                                             gid_t gid,
                                             const QByteArray &userName,
                                             const QString &sourcePath,
                                             const QString &destPath)
{
    int pipeFds[2] = {-1, -1};
    if (pipe2(pipeFds, O_CLOEXEC) != 0)
    {
        return CCErrorCode::ERROR_ACCOUNTS_USER_SPAWN_READ_FILE_FAILED;
    }

    const long maxFd = getOpenFdLimit(pipeFds[1]);
    const QByteArray sourcePathBytes = sourcePath.toUtf8();
    const pid_t pid = fork();
    if (pid < 0)
    {
        close(pipeFds[0]);
        close(pipeFds[1]);
        return CCErrorCode::ERROR_ACCOUNTS_USER_SPAWN_READ_FILE_FAILED;
    }

    if (pid == 0)
    {
        forkSafeCopyIconFileAsUser(sourcePathBytes.constData(), uid, gid, userName.constData(), pipeFds[1], maxFd);
    }

    close(pipeFds[1]);
    pipeFds[1] = -1;

    QSaveFile saveFile(destPath);
    saveFile.setDirectWriteFallback(false);
    if (!saveFile.open(QIODevice::WriteOnly))
    {
        // 先关读端，避免子进程堵在管道 write 上；再限时回收，避免工作线程挂死
        close(pipeFds[0]);
        waitChildWithTimeout(pid, ICON_FILE_COPY_TIMEOUT_MS);
        return CCErrorCode::ERROR_ACCOUNTS_USER_REPLACE_OUTPUT_STREAM;
    }

    CCErrorCode errorCode = CCErrorCode::SUCCESS;
    if (!copyFdToDevice(pipeFds[0], &saveFile, ICON_FILE_MAX_SIZE, ICON_FILE_COPY_TIMEOUT_MS))
    {
        if (errno == EFBIG)
        {
            errorCode = CCErrorCode::ERROR_ACCOUNTS_USER_FILE_SIZE_TOO_BIG;
        }
        else if (errno == ETIMEDOUT)
        {
            errorCode = CCErrorCode::ERROR_ACCOUNTS_USER_SPAWN_READ_FILE_FAILED;
        }
        else
        {
            errorCode = CCErrorCode::ERROR_ACCOUNTS_USER_COPY_FILE_FAILED;
        }
    }
    close(pipeFds[0]);

    int status = 0;
    if (!waitChildWithTimeout(pid, ICON_FILE_COPY_TIMEOUT_MS, &status))
    {
        if (errorCode == CCErrorCode::SUCCESS)
        {
            errorCode = CCErrorCode::ERROR_ACCOUNTS_USER_SPAWN_READ_FILE_FAILED;
        }
        // 未 commit 时 QSaveFile 析构会丢弃临时文件，保留原头像
        return errorCode;
    }

    if (errorCode != CCErrorCode::SUCCESS)
    {
        return errorCode;
    }

    if (!WIFEXITED(status) || WEXITSTATUS(status) != COPY_ICON_EXIT_SUCCESS)
    {
        if (WIFEXITED(status))
        {
            switch (WEXITSTATUS(status))
            {
            case COPY_ICON_EXIT_NOT_REGULAR:
                return CCErrorCode::ERROR_ACCOUNTS_USER_FILE_TYPE_NQ_REGULAR;
            case COPY_ICON_EXIT_TOO_LARGE:
                return CCErrorCode::ERROR_ACCOUNTS_USER_FILE_SIZE_TOO_BIG;
            case COPY_ICON_EXIT_OPEN_FAILED:
            case COPY_ICON_EXIT_STAT_FAILED:
            case COPY_ICON_EXIT_READ_FAILED:
            case COPY_ICON_EXIT_SWITCH_USER_FAILED:
            default:
                return CCErrorCode::ERROR_ACCOUNTS_USER_COPY_FILE_FAILED;
            }
        }
        return CCErrorCode::ERROR_ACCOUNTS_USER_COPY_FILE_FAILED;
    }

    if (!saveFile.commit())
    {
        return CCErrorCode::ERROR_ACCOUNTS_USER_COPY_FILE_FAILED;
    }
    return CCErrorCode::SUCCESS;
}

void UserIconFileHelper::copyAsCallerAsync(QObject *context,
                                           uid_t uid,
                                           gid_t gid,
                                           const QByteArray &userName,
                                           const QString &sourcePath,
                                           const QString &destPath,
                                           const std::function<void(CCErrorCode)> &finished)
{
    QtConcurrent::run([context, uid, gid, userName, sourcePath, destPath, finished]() {
        const CCErrorCode errorCode = copyAsCaller(uid, gid, userName, sourcePath, destPath);
        if (context == nullptr)
        {
            if (finished)
            {
                finished(errorCode);
            }
            return;
        }
        QMetaObject::invokeMethod(
            context,
            [finished, errorCode]() {
                if (finished)
                {
                    finished(errorCode);
                }
            },
            Qt::QueuedConnection);
    });
}

QString UserIconFileHelper::resolveIconAccessPath(const QString &sourcePath, const QString &destPath)
{
    QFileInfo fileInfo(sourcePath);
    if (!fileInfo.permission(QFile::ReadOther))
    {
        QFile::setPermissions(destPath, QFile::ReadUser | QFile::WriteUser | QFile::ReadOther);
        return destPath;
    }
    return sourcePath;
}
}  // namespace Kiran
