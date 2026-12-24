// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef INDEXCLIENTCONSTANTS_H
#define INDEXCLIENTCONSTANTS_H

#include <dfm-base/dfm_base_global.h>

DFMBASE_BEGIN_NAMESPACE

namespace IndexClientConfig {
inline constexpr char kSearchCfgPath[] { "org.deepin.dde.file-manager.search" };
inline constexpr char kEnableFileIndexSearch[] { "enableFileIndexSearch" };
inline constexpr char kEnableFullTextSearch[] { "enableFullTextSearch" };
inline constexpr char kEnableOcrTextSearch[] { "enableOcrTextSearch" };
inline constexpr char kSearchSettingGroup[] { "10_advance.00_search" };
}

DFMBASE_END_NAMESPACE

#endif   // INDEXCLIENTCONSTANTS_H
