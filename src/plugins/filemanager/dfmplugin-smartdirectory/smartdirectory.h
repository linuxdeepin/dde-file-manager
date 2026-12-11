// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIRECTORYPLUGIN_H
#define SMARTDIRECTORYPLUGIN_H

#include "dfmplugin_smartdirectory_global.h"

#include <dfm-framework/dpf.h>

namespace dfmplugin_smartdirectory {
class SmartDirectory : public dpf::Plugin
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID "org.deepin.plugin.filemanager" FILE "smartdirectory.json")

    DPF_EVENT_NAMESPACE(DPSMARTDIR_NAMESPACE)
    DPF_EVENT_REG_SIGNAL(signal_NewSmartDirRequested)
    DPF_EVENT_REG_SIGNAL(signal_EditSmartDirRequested)

public:
    virtual void initialize() override;
    virtual bool start() override;

private slots:
    void onWindowOpened(quint64 winId);
    void regCrumbToTitleBar();
    void updateEntryToSideBar();

private:
    void followEvents();
    void bindWindows();
};
}

#endif   // SMARTDIRECTORYPLUGIN_H
