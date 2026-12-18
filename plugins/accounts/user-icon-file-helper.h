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

#ifndef KIRAN_CC_DAEMON_USER_ICON_FILE_HELPER_H
#define KIRAN_CC_DAEMON_USER_ICON_FILE_HELPER_H

#include <sys/types.h>
#include <functional>
#include <QByteArray>
#include <QObject>
#include <QString>
#include "lib/base/base.h"

namespace Kiran
{
class UserIconFileHelper
{
public:
    UserIconFileHelper() = delete;

    // 在线程池中降权拷贝头像，完成后在 context 所在线程回调
    static void copyAsCallerAsync(QObject *context,
                                  uid_t uid,
                                  gid_t gid,
                                  const QByteArray &userName,
                                  const QString &sourcePath,
                                  const QString &destPath,
                                  const std::function<void(CCErrorCode)> &finished);

    // 根据源文件是否对其他人可读，决定对外暴露的图标路径，并必要时调整副本权限
    static QString resolveIconAccessPath(const QString &sourcePath, const QString &destPath);

private:
    // 同步降权拷贝，仅供 copyAsCallerAsync 在工作线程中调用
    static CCErrorCode copyAsCaller(uid_t uid,
                                    gid_t gid,
                                    const QByteArray &userName,
                                    const QString &sourcePath,
                                    const QString &destPath);
};
}  // namespace Kiran

#endif  // KIRAN_CC_DAEMON_USER_ICON_FILE_HELPER_H
