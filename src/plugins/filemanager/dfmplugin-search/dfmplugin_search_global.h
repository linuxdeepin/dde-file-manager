// SPDX-FileCopyrightText: 2022 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef DFMPLUGIN_SEARCH_GLOBAL_H
#define DFMPLUGIN_SEARCH_GLOBAL_H

#include <dfm-base/dfm_log_defines.h>

#include <QUrl>

#define DPSEARCH_NAMESPACE dfmplugin_search
#define DPSEARCH_BEGIN_NAMESPACE namespace DPSEARCH_NAMESPACE {
#define DPSEARCH_END_NAMESPACE }
#define DPSEARCH_USE_NAMESPACE using namespace DPSEARCH_NAMESPACE;

// When the version of glib is greater than or equal to 2.66,
// the header files of glib cannot be included in extern "C"
#define GLIB_VERSION_MIN_REQUIRED GLIB_VERSION_2_50

DPSEARCH_BEGIN_NAMESPACE
DFM_LOG_USE_CATEGORY(DPSEARCH_NAMESPACE)

#define SEARCH_SETTING_GROUP "10_advance.00_search"

namespace SearchActionId {
inline constexpr char kOpenFileLocation[] { "open-file-location" };
inline constexpr char kSortByPath[] { "sort-by-path" };
inline constexpr char kSaveAsSmartDir[] { "save-as-smart-dir" };
// group by actions
inline constexpr char kGroupByPath[] { "group-by-path" };
}

// Match Method grouping dimension. Lives in the search plugin — the workspace
// only holds the strategy via the dfm-base abstract pointer and never knows
// these constants. Registered with supportedSchemes = ["search"] so the
// dimension only appears in search-view menus and the title-bar group button.
namespace MatchMethod {
inline constexpr char kStrategyName[] { "MatchMethod" };
inline constexpr char kGroupExact[] { "exact" };   // keyword hits: FileName/Content/OCR
inline constexpr char kGroupSmart[] { "smart" };   // semantic hits
}   // namespace MatchMethod

namespace CustomKey {
inline constexpr char kDisableSearch[] { "Property_Key_DisableSearch" };
inline constexpr char kRedirectedPath[] { "Property_Key_RedirectedPath" };
inline constexpr char kUseNormalMenu[] { "Property_Key_UseNormalMenu" };
inline constexpr char kCurmbUrl[] {"CrumbData_Key_Url"};
inline constexpr char kCurmbIconName[] {"CrumbData_Key_IconName"};
inline constexpr char kCurmbDisplayText[] {"CrumbData_Key_DisplayText"};
}

namespace SearchSettings {
inline constexpr char kGroupSearch[] { SEARCH_SETTING_GROUP };
inline constexpr char kFileIndexSearch[] { SEARCH_SETTING_GROUP ".00_file_index_search" };
inline constexpr char kFulltextSearch[] { SEARCH_SETTING_GROUP ".01_fulltext_search" };
inline constexpr char kOcrTextSearch[] { SEARCH_SETTING_GROUP ".02_ocr_text_search" };
inline constexpr char kSemanticSearch[] { SEARCH_SETTING_GROUP ".03_semantic_search" };
}

namespace DConfig {
inline constexpr char kSearchCfgPath[] { "org.deepin.dde.file-manager.search" };
inline constexpr char kEnableFileIndexSearch[] { "enableFileIndexSearch" };
inline constexpr char kEnableFullTextSearch[] { "enableFullTextSearch" };
inline constexpr char kEnableOcrTextSearch[] { "enableOcrTextSearch" };
inline constexpr char kEnableSemanticSearch[] { "enableSemanticSearch" };
inline constexpr char kSearchAuthHintDone[] { "searchAuthHintDone" };
}

DPSEARCH_END_NAMESPACE

Q_DECLARE_METATYPE(QUrl *);

#endif   // DFMPLUGIN_SEARCH_GLOBAL_H
