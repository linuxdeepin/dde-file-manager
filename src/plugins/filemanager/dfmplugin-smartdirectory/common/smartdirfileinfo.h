// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIRFILEINFO_H
#define SMARTDIRFILEINFO_H

#include "dfmplugin_smartdirectory_global.h"

#include <dfm-base/interfaces/fileinfo.h>

DFMBASE_USE_NAMESPACE
namespace dfmplugin_smartdirectory {

class SmartDirFileInfo : public FileInfo
{
public:
    explicit SmartDirFileInfo(const QUrl &url);
    ~SmartDirFileInfo() override;

    virtual bool exists() const override;
    virtual bool isAttributes(const FileIsType type) const override;
    virtual Qt::DropActions supportedOfAttributes(const SupportType type) const override;
    virtual QString nameOf(const FileNameInfoType type) const override;
    QString displayOf(const DisplayInfoType type) const override;
    virtual QUrl urlOf(const FileUrlInfoType type) const override;
    virtual QString viewOfTip(const ViewType type) const override;
};

using SmartDirFileInfoPointer = QSharedPointer<SmartDirFileInfo>;
}

#endif   // SMARTDIRFILEINFO_H
