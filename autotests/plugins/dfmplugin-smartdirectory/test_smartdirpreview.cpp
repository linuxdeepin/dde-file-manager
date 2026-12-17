// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test_utils.h"

#include "common/smartdirfileinfo.h"
#include "common/smartdirhelper.h"
#include "common/smartdiriterator.h"
#include "query/smartdirpreviewregistry.h"
#include "query/smartdirquerycontroller.h"
#include "views/smartdirrulebar.h"

#include <DToolButton>
#include <QFontInfo>
#include <QIcon>
#include <QLabel>
#include <QDir>
#include <QTemporaryDir>

#include <gtest/gtest.h>

DPSMARTDIR_USE_NAMESPACE

namespace {

class PreviewFakeBackend : public SmartDirSearchBackend
{
public:
    SmartDirSearchResult search(const SmartDirSearchRequest &request) override
    {
        requests.append(request);
        SmartDirSearchResult result;
        if (hitPath.isEmpty())
            return result;
        SmartDirSearchHit hit;
        hit.path = hitPath;
        hit.size = 1;
        hit.readable = true;
        result.hits.append(hit);
        return result;
    }

    void cancel() override {}

    QString hitPath;
    QList<SmartDirSearchRequest> requests;
};

SmartDirQueryContext previewQueryContext(const QString &root)
{
    SmartDirQueryContext context;
    context.config.queryTimeoutSeconds = 5;
    context.homePath = root;
    context.useDefaultBlacklist = false;
    context.index.fileNameIndexReady = true;
    context.index.contentIndexAvailable = true;
    context.index.ocrIndexAvailable = true;
    context.index.isInFileNameIndex = [](const QString &) { return true; };
    context.index.isHiddenPathOrInHiddenDir = [](const QString &) { return false; };
    context.index.isInContentIndex = [](const QString &) { return true; };
    context.index.isInOcrTextIndex = [](const QString &) { return true; };
    return context;
}

}   // namespace

TEST(SmartDirPreviewTest, RegistryAndHelperResolvePreviewUrl)
{
    SmartDirPreviewRegistry *registry = SmartDirPreviewRegistry::instance();
    const QUrl url = SmartDirHelper::previewUrl(QStringLiteral("preview-unit-test"));

    EXPECT_TRUE(SmartDirHelper::isPreviewUrl(url));
    EXPECT_EQ(SmartDirHelper::previewId(url), QStringLiteral("preview-unit-test"));
    EXPECT_FALSE(registry->contains(url));

    SmartDirDefinition definition;
    definition.id = QStringLiteral("preview-unit-test");
    definition.name = QStringLiteral("Preview name");
    definition.targets = { QStringLiteral("fileName") };
    registry->set(url, definition);

    EXPECT_TRUE(registry->contains(url));
    SmartDirDefinition readBack;
    ASSERT_TRUE(registry->definition(url, &readBack));
    EXPECT_EQ(readBack.name, definition.name);
    EXPECT_EQ(SmartDirHelper::ruleName(url), QStringLiteral("Preview name"));

    SmartDirFileInfo info(url);
    EXPECT_TRUE(info.exists());
    EXPECT_EQ(info.displayOf(FileInfo::DisplayInfoType::kFileDisplayName),
              QStringLiteral("Preview name"));

    registry->remove(url);
    EXPECT_FALSE(registry->contains(url));
    SmartDirFileInfo missingInfo(url);
    EXPECT_FALSE(missingInfo.exists());
}

TEST(SmartDirPreviewTest, IteratorQueriesDraftDefinitionFromRegistry)
{
    QTemporaryDir root;
    ASSERT_TRUE(root.isValid());

    const QString filePath = root.path() + QStringLiteral("/draft-hit.pdf");
    ASSERT_TRUE(smartdir_test::writeRaw(filePath, "x"));

    SmartDirDefinition draft;
    draft.id = QStringLiteral("preview-iterator");
    draft.name = QStringLiteral("Draft");
    draft.keywords = { QStringLiteral("draft") };
    draft.targets = { QStringLiteral("fileName") };
    draft.roots = { SmartDirRoot { QUrl::fromLocalFile(root.path()), true } };

    const QUrl url = SmartDirHelper::previewUrl(draft.id);
    SmartDirPreviewRegistry::instance()->set(url, draft);

    PreviewFakeBackend backend;
    backend.hitPath = filePath;
    SmartDirQueryContext context = previewQueryContext(root.path());
    SmartDirIterator iterator(url, {}, QDir::NoFilter, QDirIterator::NoIteratorFlags,
                              &backend, &context, nullptr);

    const QList<QSharedPointer<SortFileInfo>> hits = iterator.sortFileInfoList();
    ASSERT_EQ(hits.size(), 1);
    EXPECT_EQ(hits.first()->fileUrl(), QUrl::fromLocalFile(filePath));
    EXPECT_EQ(backend.requests.size(), 1);

    SmartDirPreviewRegistry::instance()->remove(url);
}

TEST(SmartDirPreviewTest, RuleBarHidesPreviewControls)
{
    SmartDirDefinition draft;
    draft.id = QStringLiteral("preview-rulebar");
    draft.name = QStringLiteral("Draft");
    draft.keywords = { QStringLiteral("invoice") };
    draft.targets = { QStringLiteral("fileName") };
    draft.roots = { SmartDirRoot { QUrl::fromLocalFile(QDir::homePath()), true } };

    const QUrl url = SmartDirHelper::previewUrl(draft.id);
    SmartDirPreviewRegistry::instance()->set(url, draft);

    SmartDirRuleBar bar;
    bar.setUrl(url);
    auto *refresh = bar.findChild<DTK_WIDGET_NAMESPACE::DToolButton *>(
            QStringLiteral("smartDirRuleBarRefresh"));
    auto *edit = bar.findChild<DTK_WIDGET_NAMESPACE::DToolButton *>(
            QStringLiteral("smartDirRuleBarEdit"));
    ASSERT_NE(refresh, nullptr);
    ASSERT_NE(edit, nullptr);
    EXPECT_TRUE(refresh->isHidden());
    EXPECT_TRUE(edit->isHidden());

    SmartDirPreviewRegistry::instance()->remove(url);
}

TEST(SmartDirPreviewTest, RuleBarUsesDesignChipLayoutAndFont)
{
    SmartDirDefinition draft;
    draft.id = QStringLiteral("preview-chip-layout");
    draft.name = QStringLiteral("Draft");
    draft.fileTypes = { QStringLiteral("pdf") };
    draft.targets = { QStringLiteral("fileName") };

    const QUrl url = SmartDirHelper::previewUrl(draft.id);
    SmartDirPreviewRegistry::instance()->set(url, draft);

    SmartDirRuleBar bar;
    bar.resize(900, 40);
    bar.setUrl(url);
    bar.show();
    QCoreApplication::processEvents();

    auto *title = bar.findChild<QLabel *>(QStringLiteral("smartDirRuleBarTitle"));
    ASSERT_NE(title, nullptr);
    EXPECT_TRUE(title->text().startsWith(QStringLiteral("Classification conditions")));
    EXPECT_EQ(QFontInfo(title->font()).pixelSize(), 14);

    const QList<QLabel *> tags = bar.findChildren<QLabel *>(QStringLiteral("smartDirRuleBarTag"));
    ASSERT_EQ(tags.size(), 1);
    QLabel *pdfTag = tags.first();
    EXPECT_EQ(pdfTag->accessibleName(), QStringLiteral("PDF"));
    const int expectedMinWidth = 4 + 16 + 4
            + pdfTag->fontMetrics().horizontalAdvance(QStringLiteral("PDF")) + 6;
    EXPECT_GE(pdfTag->sizeHint().width(), expectedMinWidth);
    EXPECT_GE(pdfTag->width(), expectedMinWidth);

    SmartDirPreviewRegistry::instance()->remove(url);
}

TEST(SmartDirPreviewTest, RuleBarOverflowUsesEllipsisAndShowsHiddenTags)
{
    SmartDirDefinition draft;
    draft.id = QStringLiteral("preview-overflow");
    draft.name = QStringLiteral("Draft");
    draft.keywords = { QStringLiteral("invoice"), QStringLiteral("receipt"),
                       QStringLiteral("tax"), QStringLiteral("finance") };
    draft.fileTypes = { QStringLiteral("word"), QStringLiteral("image"),
                        QStringLiteral("excel"), QStringLiteral("pdf") };
    draft.targets = { QStringLiteral("fileName") };
    draft.roots = { SmartDirRoot { QUrl::fromLocalFile(QDir::homePath()), true } };
    draft.size.min = 10LL * 1024 * 1024;

    const QUrl url = SmartDirHelper::previewUrl(draft.id);
    SmartDirPreviewRegistry::instance()->set(url, draft);

    SmartDirRuleBar bar;
    bar.resize(520, 40);
    bar.setUrl(url);
    bar.show();
    QCoreApplication::processEvents();

    auto *more = bar.findChild<DTK_WIDGET_NAMESPACE::DToolButton *>(
            QStringLiteral("smartDirRuleBarMore"));
    ASSERT_NE(more, nullptr);
    EXPECT_FALSE(more->isHidden());
    EXPECT_EQ(more->text(), QStringLiteral("…"));
    EXPECT_FALSE(more->toolTip().isEmpty());
    EXPECT_LE(more->width(), 32);

    SmartDirPreviewRegistry::instance()->remove(url);
}

TEST(SmartDirPreviewTest, RuleBarPlacesEditLeftOfRefresh)
{
    SmartDirRuleBar bar;
    bar.resize(1040, 40);
    bar.setUrl(SmartDirHelper::resultUrl(QStringLiteral("sd-controls-order")));
    auto *edit = bar.findChild<DTK_WIDGET_NAMESPACE::DToolButton *>(
            QStringLiteral("smartDirRuleBarEdit"));
    auto *refresh = bar.findChild<DTK_WIDGET_NAMESPACE::DToolButton *>(
            QStringLiteral("smartDirRuleBarRefresh"));
    ASSERT_NE(edit, nullptr);
    ASSERT_NE(refresh, nullptr);

    edit->show();
    bar.show();
    QCoreApplication::processEvents();
    EXPECT_FALSE(refresh->icon().isNull());
    EXPECT_EQ(refresh->width(), 30);
    EXPECT_EQ(edit->width(), 30);
    EXPECT_LT(edit->x(), refresh->x());
    EXPECT_LE(refresh->geometry().right(), bar.width() - 12);
    EXPECT_GE(refresh->x() - edit->geometry().right() - 1, 20);
}
