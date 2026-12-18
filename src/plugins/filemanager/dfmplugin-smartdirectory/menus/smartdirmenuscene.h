// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIRMENUSCENE_H
#define SMARTDIRMENUSCENE_H

#include "dfmplugin_smartdirectory_global.h"

#include <dfm-base/interfaces/abstractmenuscene.h>
#include <dfm-base/interfaces/abstractscenecreator.h>

#include <QUrl>

DPSMARTDIR_BEGIN_NAMESPACE

class SmartDirMenuCreator : public DFMBASE_NAMESPACE::AbstractSceneCreator
{
public:
    static QString name()
    {
        return QStringLiteral("SmartDirMenu");
    }

    DFMBASE_NAMESPACE::AbstractMenuScene *create() override;
};

// Smart directory file views are read-only: the scene builds the menu by
// chaining WorkspaceMenu (with all its child scenes) and then hides every
// action outside a whitelist, following the OpticalMenuScene pattern. This
// hides write actions from the core scenes as well as third-party extension
// menus (ExtendMenu), so the visible menu matches what the shortcuts allow.
class SmartDirMenuScene : public DFMBASE_NAMESPACE::AbstractMenuScene
{
    Q_OBJECT

public:
    explicit SmartDirMenuScene(QObject *parent = nullptr);
    ~SmartDirMenuScene() override = default;

    QString name() const override;
    bool initialize(const QVariantHash &params) override;
    bool create(QMenu *parent) override;
    void updateState(QMenu *parent) override;
    bool triggered(QAction *action) override;

private:
    static bool isAllowedFileAction(const QString &actionId);
    static bool isAllowedEmptyAction(const QString &actionId);

    QUrl currentDir;
    quint64 windowId { 0 };
    bool isEmptyArea { false };
    bool previewMode { false };
};

DPSMARTDIR_END_NAMESPACE

#endif   // SMARTDIRMENUSCENE_H
