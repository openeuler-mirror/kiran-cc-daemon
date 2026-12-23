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

/* 假磁盘分析器：把收到的挂载路径写入测试指定的文件。 */

#include <cstdio>
#include <cstdlib>

int main(int argc, char **argv)
{
    const char *output = std::getenv("HEALTH_TEST_ANALYZER_OUT");
    if (output == nullptr || argc < 2)
        return 0;

    FILE *file = std::fopen(output, "w");
    if (file == nullptr)
        return 0;
    std::fprintf(file, "%s\n", argv[1]);
    std::fclose(file);
    return 0;
}
