// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIRQUERYCONTROLLER_H
#define SMARTDIRQUERYCONTROLLER_H

#include "config/smartdirconfig.h"
#include "dfmplugin_smartdirectory_global.h"
#include "query/smartdirindexstatus.h"
#include "query/smartdirquerytypes.h"
#include "query/smartdirsearchbackend.h"
#include "storage/smartdirdefinition.h"

#include <QObject>
#include <QString>
#include <QStringList>

#include <atomic>

DPSMARTDIR_BEGIN_NAMESPACE

struct SmartDirQueryContext
{
    SmartDirConfigValues config;
    SmartDirIndexSnapshot index;
    QString homePath;
    QString typeRulesPath;   // empty -> default path resolution
    bool useDefaultBlacklist { true };
    int maxResults { -1 };

    static SmartDirQueryContext current();
};

class SmartDirQueryController : public QObject
{
    Q_OBJECT

public:
    explicit SmartDirQueryController(
            SmartDirSearchBackend *backend = nullptr,
            const SmartDirQueryContext &context = SmartDirQueryContext::current(),
            QObject *parent = nullptr);
    ~SmartDirQueryController() override;

    SmartDirQueryOutcome query(const SmartDirDefinition &definition,
                               const QStringList &userExclusions,
                               const QUrl &url);
    void cancel();

Q_SIGNALS:
    void stateChanged(const SmartDirQueryState &state);

private:
    void emitState(const SmartDirQueryState &state);

    SmartDirSearchBackend *backend { nullptr };
    bool ownsBackend { false };
    SmartDirQueryContext context;
    std::atomic<bool> cancelFlag { false };
};

DPSMARTDIR_END_NAMESPACE

#endif   // SMARTDIRQUERYCONTROLLER_H
