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

/* health 集成测试入口：按 memory、disk、plugin 三个套件分发 Qt Test。 */

#include <QCoreApplication>
#include <QDebug>
#include <QLoggingCategory>
#include <QMetaObject>
#include <QObject>
#include <QStringList>
#include <QtTest>

#include <memory>

#include "health-test-setup.h"

QObject *createHealthMemoryTest();
QObject *createHealthDiskTest();
QObject *createHealthPluginTest();

int main(int argc, char **argv)
{
    qputenv("QT_FORCE_STDERR_LOGGING", "1");
    QLoggingCategory::setFilterRules(QStringLiteral("*.critical=true"));

    const int environmentResult = setUpHealthTestEnvironment();
    if (environmentResult != 0)
        return environmentResult;

    QCoreApplication application(argc, argv);

    std::unique_ptr<QObject> memory(createHealthMemoryTest());
    std::unique_ptr<QObject> disk(createHealthDiskTest());
    std::unique_ptr<QObject> plugin(createHealthPluginTest());

    struct Suite
    {
        const char *name;
        QObject *object;
    };
    const Suite suites[] = {
        {"memory", memory.get()},
        {"disk", disk.get()},
        {"plugin", plugin.get()},
    };
    constexpr int kSuiteCount = 3;

    QStringList arguments;
    for (int i = 1; i < argc; ++i)
        arguments.append(QString::fromLocal8Bit(argv[i]));

    QList<int> selected;
    QList<QStringList> functionFilters;
    const QStringList suiteNames = {QStringLiteral("memory"), QStringLiteral("disk"), QStringLiteral("plugin")};

    if (arguments.isEmpty())
    {
        for (int i = 0; i < kSuiteCount; ++i)
        {
            selected.append(i);
            functionFilters.append(QStringList());
        }
    }
    else if (suiteNames.contains(arguments.first()))
    {
        selected.append(suiteNames.indexOf(arguments.first()));
        functionFilters.append(arguments.mid(1));
    }
    else
    {
        /* 直接给测试函数名时，自动分发到声明该函数的套件 */
        for (int i = 0; i < kSuiteCount; ++i)
        {
            QStringList matched;
            for (const QString &name : arguments)
            {
                if (suites[i].object->metaObject()->indexOfMethod((name + QStringLiteral("()")).toUtf8().constData()) >= 0)
                    matched.append(name);
            }
            if (!matched.isEmpty())
            {
                selected.append(i);
                functionFilters.append(matched);
            }
        }
        if (selected.isEmpty())
        {
            qCritical().noquote() << QStringLiteral("unknown test suite or function:")
                                  << arguments.join(QLatin1Char(' '));
            return 1;
        }
    }

    int failed = 0;
    for (int k = 0; k < selected.size(); ++k)
    {
        const int index = selected.at(k);
        QStringList execArguments = {QString::fromLocal8Bit(argv[0])};
        execArguments.append(functionFilters.at(k));
        qInfo().noquote() << QStringLiteral("\n==== health-%1 ====").arg(QLatin1String(suites[index].name));
        failed += QTest::qExec(suites[index].object, execArguments);
    }
    cleanUpHealthTestEnvironment();
    return failed == 0 ? 0 : 1;
}
