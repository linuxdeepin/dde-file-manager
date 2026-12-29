// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test_utils.h"

#include "views/smartdireditormodel.h"
#include "views/smartdirsearchsnapshot.h"

#include <QDir>
#include <QTemporaryDir>
#include <QVariantList>
#include <QVariantMap>

#include <gtest/gtest.h>

DPSMARTDIR_USE_NAMESPACE

namespace {

SmartDirEditorState validKeywordState()
{
    SmartDirEditorState state;
    state.description = QStringLiteral("发票");
    state.name = QStringLiteral("Invoices");
    state.conditions.append(
            SmartDirEditorCondition::makeKeyword({ QStringLiteral("invoice") }));
    state.targets = SmartDirEditorModel::defaultTargets();
    return state;
}

SmartDirEditorBuildOptions buildOptions(const QString &id = QStringLiteral("sd-test"))
{
    SmartDirEditorBuildOptions options;
    options.id = id;
    options.revision = 1;
    options.createdAt = QDateTime::fromString(QStringLiteral("2026-12-10T00:00:00Z"),
                                              Qt::ISODate);
    options.updatedAt = options.createdAt;
    return options;
}

}   // namespace

TEST(SmartDirEditorModelTest, AutoNameFollowsDescriptionAndSummary)
{
    const QList<SmartDirEditorCondition> conditions {
        SmartDirEditorCondition::makeKeyword({ QStringLiteral("invoice") })
    };

    EXPECT_EQ(SmartDirEditorModel::autoName(QStringLiteral("  Invoices  "), conditions),
              QStringLiteral("Invoices"));
    EXPECT_EQ(SmartDirEditorModel::autoName(QString(), conditions),
              QStringLiteral("invoice"));
    EXPECT_EQ(SmartDirEditorModel::autoName(QString(), {}),
              QStringLiteral("Smart Directory"));

    const QString longDescription(80, QLatin1Char('x'));
    EXPECT_EQ(SmartDirEditorModel::autoName(longDescription, conditions).size(), 64);
}

TEST(SmartDirEditorModelTest, ConditionCompletenessCoversEveryDimension)
{
    EXPECT_FALSE(SmartDirEditorModel::conditionComplete(
            SmartDirEditorCondition::makeKeyword()));
    EXPECT_TRUE(SmartDirEditorModel::conditionComplete(
            SmartDirEditorCondition::makeKeyword({ QStringLiteral("invoice") })));

    EXPECT_FALSE(SmartDirEditorModel::conditionComplete(
            SmartDirEditorCondition::makeFileType()));
    EXPECT_TRUE(SmartDirEditorModel::conditionComplete(
            SmartDirEditorCondition::makeFileType({}, { QStringLiteral("ofd") })));

    auto emptyTime = SmartDirEditorCondition::makeEmptyTime(SmartDirTimeField::Modified);
    EXPECT_FALSE(SmartDirEditorModel::conditionComplete(emptyTime));
    SmartDirTimeCondition relative;
    relative.semantic = SmartDirTimeSemantic::Relative;
    relative.durationValue = 30;
    EXPECT_TRUE(SmartDirEditorModel::conditionComplete(
            SmartDirEditorCondition::makeTime(relative)));
    SmartDirTimeCondition badFixed;
    badFixed.semantic = SmartDirTimeSemantic::Fixed;
    badFixed.start = QDateTime(QDate(2026, 12, 10), QTime(0, 0));
    badFixed.end = QDateTime(QDate(2026, 12, 9), QTime(0, 0));
    EXPECT_FALSE(SmartDirEditorModel::conditionComplete(
            SmartDirEditorCondition::makeTime(badFixed)));

    EXPECT_FALSE(SmartDirEditorModel::conditionComplete(
            SmartDirEditorCondition::makeLocation()));
    EXPECT_TRUE(SmartDirEditorModel::conditionComplete(
            SmartDirEditorCondition::makeLocation(
                    { SmartDirRoot { QUrl::fromLocalFile(QDir::tempPath()), true } })));

    auto size = SmartDirEditorCondition::makeSize(SmartDirSizeOperator::GreaterThan);
    EXPECT_FALSE(SmartDirEditorModel::conditionComplete(size));
    size.sizeMin = 1024;
    EXPECT_TRUE(SmartDirEditorModel::conditionComplete(size));

    auto range = SmartDirEditorCondition::makeSize(SmartDirSizeOperator::Between);
    range.sizeMin = 1024;
    range.sizeMax = 512;
    EXPECT_FALSE(SmartDirEditorModel::conditionComplete(range));
}

TEST(SmartDirEditorModelTest, ValidationChecksNameTargetsAndIntercept)
{
    SmartDirEditorState state = validKeywordState();
    QString error;
    EXPECT_TRUE(SmartDirEditorModel::validateState(state, 4096, &error)) << error.toStdString();

    SmartDirEditorState empty;
    empty.name = QStringLiteral("Name");
    EXPECT_FALSE(SmartDirEditorModel::validateState(empty, 4096, &error));

    state.name = QString(64, QLatin1Char('a'));
    EXPECT_TRUE(SmartDirEditorModel::validateState(state, 4096, &error));
    state.name = QString(65, QLatin1Char('a'));
    EXPECT_FALSE(SmartDirEditorModel::validateState(state, 4096, &error));
    state.name = QStringLiteral("   ");
    EXPECT_FALSE(SmartDirEditorModel::validateState(state, 4096, &error));

    state = validKeywordState();
    state.targets.clear();
    EXPECT_FALSE(SmartDirEditorModel::validateState(state, 4096, &error));

    SmartDirEditorState incomplete = validKeywordState();
    incomplete.conditions.append(SmartDirEditorCondition::makeKeyword());
    EXPECT_FALSE(SmartDirEditorModel::validateState(incomplete, 4096, &error));
}

TEST(SmartDirEditorModelTest, DuplicateTimeFieldsAreRejected)
{
    SmartDirEditorState state = validKeywordState();
    SmartDirTimeCondition time;
    time.field = SmartDirTimeField::Modified;
    time.semantic = SmartDirTimeSemantic::Calendar;
    time.calendar = SmartDirCalendar::Today;
    state.conditions.append(SmartDirEditorCondition::makeTime(time));
    state.conditions.append(SmartDirEditorCondition::makeTime(time));

    QString error;
    EXPECT_FALSE(SmartDirEditorModel::validateState(state, 4096, &error));
}

TEST(SmartDirEditorModelTest, TimeFieldListIncludesBirthOrModify)
{
    const QList<SmartDirTimeField> fields = SmartDirEditorModel::timeFields();
    ASSERT_EQ(fields.size(), 4);
    EXPECT_EQ(fields.at(0), SmartDirTimeField::Modified);
    EXPECT_EQ(fields.at(1), SmartDirTimeField::Created);
    EXPECT_EQ(fields.at(2), SmartDirTimeField::Accessed);
    EXPECT_EQ(fields.at(3), SmartDirTimeField::BirthOrModify);
    EXPECT_EQ(SmartDirEditorModel::timeFieldLabel(SmartDirTimeField::Accessed),
              QStringLiteral("Accessed"));
    EXPECT_EQ(SmartDirEditorModel::timeFieldLabel(SmartDirTimeField::BirthOrModify),
              QStringLiteral("Created or modified"));
}

TEST(SmartDirEditorModelTest, BuildDefinitionUsesHomeRootAndAllFields)
{
    QTemporaryDir root;
    ASSERT_TRUE(root.isValid());

    SmartDirEditorState state;
    state.description = QStringLiteral("近 30 天的发票 PDF");
    state.name = QStringLiteral("Recent invoices");
    state.targets = { QStringLiteral("fileName"), QStringLiteral("content") };
    state.conditions.append(
            SmartDirEditorCondition::makeKeyword({ QStringLiteral("发票") }));
    state.conditions.append(
            SmartDirEditorCondition::makeFileType({ QStringLiteral("pdf") },
                                                  { QStringLiteral("OFD") }));
    SmartDirTimeCondition relative;
    relative.field = SmartDirTimeField::Modified;
    relative.semantic = SmartDirTimeSemantic::Relative;
    relative.durationValue = 30;
    state.conditions.append(SmartDirEditorCondition::makeTime(relative));
    state.conditions.append(SmartDirEditorCondition::makeLocation(
            { SmartDirRoot { QUrl::fromLocalFile(root.path()), false } }));
    auto size = SmartDirEditorCondition::makeSize(SmartDirSizeOperator::Between);
    size.sizeMin = 1014 * 1024;
    size.sizeMax = 10 * 1024 * 1024;
    size.sizeMinInclusive = true;
    size.sizeMaxInclusive = true;
    state.conditions.append(size);

    bool ok = false;
    const SmartDirDefinition definition =
            SmartDirEditorModel::buildDefinition(state, buildOptions(), nullptr, &ok);
    ASSERT_TRUE(ok);
    EXPECT_EQ(definition.id, QStringLiteral("sd-test"));
    EXPECT_EQ(definition.kind, SmartDirKind::User);
    EXPECT_EQ(definition.name, QStringLiteral("Recent invoices"));
    EXPECT_EQ(definition.keywords, QStringList { QStringLiteral("发票") });
    EXPECT_EQ(definition.fileTypes, QStringList { QStringLiteral("pdf") });
    EXPECT_EQ(definition.extensions, QStringList { QStringLiteral("ofd") });
    EXPECT_EQ(definition.targets,
              (QStringList { QStringLiteral("fileName"), QStringLiteral("content") }));
    ASSERT_EQ(definition.roots.size(), 1);
    EXPECT_EQ(definition.roots.first().url, QUrl::fromLocalFile(root.path()));
    EXPECT_FALSE(definition.roots.first().recursive);
    ASSERT_EQ(definition.timeConditions.size(), 1);
    EXPECT_EQ(definition.timeConditions.first().durationValue, 30);
    EXPECT_TRUE(definition.size.min.has_value());
    EXPECT_TRUE(definition.size.max.has_value());
    EXPECT_EQ(definition.size.min.value(), 1014 * 1024);

    // No location condition falls back to the home directory.
    SmartDirEditorState noLocation = validKeywordState();
    const SmartDirDefinition homeDefinition = SmartDirEditorModel::buildDefinition(
            noLocation, buildOptions(), nullptr, &ok);
    ASSERT_TRUE(ok);
    ASSERT_EQ(homeDefinition.roots.size(), 1);
    EXPECT_EQ(homeDefinition.roots.first().url,
              QUrl::fromLocalFile(QDir::homePath()));
}

TEST(SmartDirEditorModelTest, PreviewBuildIgnoresIncompleteConditions)
{
    SmartDirEditorState state = validKeywordState();
    state.conditions.append(SmartDirEditorCondition::makeKeyword());

    bool ok = false;
    const QList<SmartDirEditorCondition> complete =
            SmartDirEditorModel::completeConditions(state.conditions);
    const SmartDirDefinition definition =
            SmartDirEditorModel::buildDefinition(state, buildOptions(), &complete, &ok);
    ASSERT_TRUE(ok);
    EXPECT_EQ(definition.keywords, QStringList { QStringLiteral("invoice") });
}

TEST(SmartDirEditorModelTest, QuerySignatureIgnoresMetadata)
{
    SmartDirEditorState state = validKeywordState();
    bool ok = false;
    SmartDirDefinition first =
            SmartDirEditorModel::buildDefinition(state, buildOptions(), nullptr, &ok);
    ASSERT_TRUE(ok);
    SmartDirDefinition second = first;
    second.name = QStringLiteral("Another name");
    second.description = QStringLiteral("another description");
    second.id = QStringLiteral("sd-other");
    second.updatedAt = second.updatedAt.addSecs(60);
    EXPECT_EQ(SmartDirEditorModel::querySignature(first),
              SmartDirEditorModel::querySignature(second));

    second.keywords = { QStringLiteral("contract") };
    EXPECT_NE(SmartDirEditorModel::querySignature(first),
              SmartDirEditorModel::querySignature(second));
}

TEST(SmartDirEditorModelTest, FromDefinitionRestoresEditableState)
{
    QTemporaryDir root;
    ASSERT_TRUE(root.isValid());

    SmartDirDefinition definition;
    definition.kind = SmartDirKind::User;
    definition.id = QStringLiteral("sd-roundtrip");
    definition.name = QStringLiteral("Roundtrip");
    definition.description = QStringLiteral("desc");
    definition.nameFollowsDescription = false;
    definition.revision = 2;
    definition.createdAt = QDateTime::fromString(QStringLiteral("2026-12-10T00:00:00Z"),
                                                 Qt::ISODate);
    definition.updatedAt = definition.createdAt;
    definition.keywords = { QStringLiteral("invoice") };
    definition.fileTypes = { QStringLiteral("pdf") };
    definition.extensions = { QStringLiteral("ofd") };
    definition.targets = { QStringLiteral("fileName"), QStringLiteral("content") };
    definition.roots = { { QUrl::fromLocalFile(root.path()), true } };
    SmartDirTimeCondition time;
    time.field = SmartDirTimeField::Created;
    time.semantic = SmartDirTimeSemantic::Calendar;
    time.calendar = SmartDirCalendar::ThisMonth;
    definition.timeConditions = { time };
    definition.size.min = 1024;
    definition.size.minInclusive = false;

    const SmartDirEditorState state = SmartDirEditorModel::fromDefinition(definition);
    EXPECT_EQ(state.description, QStringLiteral("desc"));
    EXPECT_EQ(state.name, QStringLiteral("Roundtrip"));
    EXPECT_TRUE(state.nameManuallyEdited);
    EXPECT_EQ(state.targets, definition.targets);
    ASSERT_EQ(state.conditions.size(), 5);

    EXPECT_EQ(state.conditions.at(0).dimension, SmartDirEditorDimension::Keyword);
    EXPECT_EQ(state.conditions.at(1).dimension, SmartDirEditorDimension::FileType);
    EXPECT_EQ(state.conditions.at(1).fileTypes, QStringList { QStringLiteral("pdf") });
    EXPECT_EQ(state.conditions.at(1).extensions, QStringList { QStringLiteral("ofd") });
    EXPECT_EQ(state.conditions.at(2).dimension, SmartDirEditorDimension::Time);
    EXPECT_EQ(state.conditions.at(2).time.calendar, SmartDirCalendar::ThisMonth);
    EXPECT_EQ(state.conditions.at(3).dimension, SmartDirEditorDimension::Location);
    EXPECT_EQ(state.conditions.at(4).dimension, SmartDirEditorDimension::Size);
    EXPECT_EQ(state.conditions.at(4).sizeOperator, SmartDirSizeOperator::GreaterThan);
    EXPECT_EQ(state.conditions.at(4).sizeMin.value(), 1024);
    EXPECT_FALSE(state.conditions.at(4).sizeMinInclusive);
}


TEST(SmartDirEditorModelTest, PartialTypeExtensionsBuildExtensionFilter)
{
    SmartDirEditorCondition condition = SmartDirEditorCondition::makeFileType();
    condition.typeExtensionSelections.insert(
            QStringLiteral("document"),
            { QStringLiteral("doc"), QStringLiteral("docx") });
    EXPECT_TRUE(SmartDirEditorModel::conditionComplete(condition));

    SmartDirEditorState state = validKeywordState();
    state.conditions.append(condition);
    SmartDirEditorBuildOptions options = buildOptions();
    bool ok = false;
    const SmartDirDefinition definition =
            SmartDirEditorModel::buildDefinition(state, options, nullptr, &ok);
    ASSERT_TRUE(ok);
    EXPECT_TRUE(definition.fileTypes.isEmpty());
    EXPECT_EQ(definition.extensions,
              (QStringList { QStringLiteral("doc"), QStringLiteral("docx") }));

    const SmartDirEditorState loaded = SmartDirEditorModel::fromDefinition(definition);
    const SmartDirEditorCondition *loadedType = nullptr;
    for (const SmartDirEditorCondition &item : loaded.conditions) {
        if (item.dimension == SmartDirEditorDimension::FileType)
            loadedType = &item;
    }
    ASSERT_NE(loadedType, nullptr);
    EXPECT_EQ(loadedType->extensions,
              (QStringList { QStringLiteral("doc"), QStringLiteral("docx") }));
    EXPECT_TRUE(loadedType->customExtensionsEnabled);
}

namespace {

const SmartDirEditorCondition *findMappedCondition(const SmartDirMappedIntent &mapped,
                                                   SmartDirEditorDimension dimension)
{
    for (const SmartDirEditorCondition &condition : mapped.conditions) {
        if (condition.dimension == dimension)
            return &condition;
    }
    return nullptr;
}

}   // namespace

TEST(SmartDirIntentMappingTest, SemanticDescriptionProducesThreeGroups)
{
    const SmartDirMappedIntent mapped =
            SmartDirEditorModel::mapDescription(QStringLiteral("近30天的发票PDF"));

    ASSERT_EQ(mapped.conditions.size(), 3);
    EXPECT_EQ(mapped.conditions.at(0).dimension, SmartDirEditorDimension::Keyword);
    EXPECT_EQ(mapped.conditions.at(0).keywords, QStringList { QStringLiteral("发票") });
    EXPECT_EQ(mapped.conditions.at(1).dimension, SmartDirEditorDimension::FileType);
    EXPECT_EQ(mapped.conditions.at(1).fileTypes, QStringList { QStringLiteral("pdf") });
    EXPECT_EQ(mapped.conditions.at(2).dimension, SmartDirEditorDimension::Time);
    EXPECT_EQ(mapped.conditions.at(2).time.field, SmartDirTimeField::BirthOrModify);
    EXPECT_EQ(mapped.conditions.at(2).time.semantic, SmartDirTimeSemantic::Relative);
    EXPECT_EQ(mapped.conditions.at(2).time.durationValue, 30);
    EXPECT_EQ(mapped.targets,
              (QStringList { QStringLiteral("fileName"), QStringLiteral("content") }));
}

TEST(SmartDirIntentMappingTest, WhitespaceInputUsesParserKeywordsAndFileType)
{
    const SmartDirMappedIntent mapped =
            SmartDirEditorModel::mapDescription(QStringLiteral("近 30 天的发票 PDF"));

    ASSERT_EQ(mapped.conditions.size(), 2);
    EXPECT_EQ(mapped.conditions.at(0).dimension, SmartDirEditorDimension::Keyword);
    EXPECT_EQ(mapped.conditions.at(0).keywords,
              QStringList { QStringLiteral("近 30 天 发票") });
    EXPECT_EQ(mapped.conditions.at(1).dimension, SmartDirEditorDimension::FileType);
    EXPECT_EQ(mapped.conditions.at(1).fileTypes, QStringList { QStringLiteral("pdf") });
    EXPECT_EQ(findMappedCondition(mapped, SmartDirEditorDimension::Time), nullptr);
    EXPECT_EQ(mapped.targets,
              (QStringList { QStringLiteral("fileName"), QStringLiteral("content") }));
}

TEST(SmartDirIntentMappingTest, HiddenAttributeUsesNativeBaseFlagSilently)
{
    const SmartDirMappedIntent mapped =
            SmartDirEditorModel::mapDescription(QStringLiteral("下载的隐藏文件"));

    const SmartDirEditorCondition *keyword =
            findMappedCondition(mapped, SmartDirEditorDimension::Keyword);
    EXPECT_EQ(keyword, nullptr);
    EXPECT_TRUE(mapped.hiddenOnly);
    EXPECT_TRUE(mapped.includeHidden);
    EXPECT_EQ(mapped.entryKind, SmartDirEntryKind::FilesOnly);
    EXPECT_EQ(mapped.targets, QStringList { QStringLiteral("fileName") });
    EXPECT_NE(findMappedCondition(mapped, SmartDirEditorDimension::Location), nullptr);
}

TEST(SmartDirIntentMappingTest, BrowsingPhraseUsesModifiedTimeSilently)
{
    const SmartDirMappedIntent mapped =
            SmartDirEditorModel::mapDescription(QStringLiteral("昨天打开过的合同"));

    const SmartDirEditorCondition *time =
            findMappedCondition(mapped, SmartDirEditorDimension::Time);
    ASSERT_NE(time, nullptr);
    EXPECT_TRUE(time->timeSelected);
    EXPECT_EQ(time->time.field, SmartDirTimeField::Modified);
    EXPECT_EQ(time->time.semantic, SmartDirTimeSemantic::Calendar);
    EXPECT_EQ(time->time.calendar, SmartDirCalendar::Yesterday);
    const SmartDirEditorCondition *keyword =
            findMappedCondition(mapped, SmartDirEditorDimension::Keyword);
    ASSERT_NE(keyword, nullptr);
    EXPECT_TRUE(keyword->keywords.contains(QStringLiteral("合同")));
}

TEST(SmartDirIntentMappingTest, RecentBrowsingPhraseUsesModifiedTimeSilently)
{
    const SmartDirMappedIntent mapped =
            SmartDirEditorModel::mapDescription(QStringLiteral("最近看过的文档时"));

    const SmartDirEditorCondition *time =
            findMappedCondition(mapped, SmartDirEditorDimension::Time);
    ASSERT_NE(time, nullptr);
    EXPECT_EQ(time->time.field, SmartDirTimeField::Modified);
    EXPECT_EQ(time->time.semantic, SmartDirTimeSemantic::Relative);
    EXPECT_EQ(time->time.durationValue, 3);
    const SmartDirEditorCondition *type =
            findMappedCondition(mapped, SmartDirEditorDimension::FileType);
    ASSERT_NE(type, nullptr);
    EXPECT_TRUE(type->fileTypes.contains(QStringLiteral("document")));
}

TEST(SmartDirIntentMappingTest, BrowsingPhraseWithoutTimeHasNoAccessTimeCondition)
{
    const SmartDirMappedIntent mapped =
            SmartDirEditorModel::mapDescription(QStringLiteral("看过的合同"));

    EXPECT_EQ(findMappedCondition(mapped, SmartDirEditorDimension::Time), nullptr);
    const SmartDirEditorCondition *keyword =
            findMappedCondition(mapped, SmartDirEditorDimension::Keyword);
    ASSERT_NE(keyword, nullptr);
    EXPECT_TRUE(keyword->keywords.contains(QStringLiteral("合同")));
}

TEST(SmartDirIntentMappingTest, SizeAndVideoTypeAreMapped)
{
    const SmartDirMappedIntent mapped =
            SmartDirEditorModel::mapDescription(QStringLiteral("大于500M的视频"));

    const SmartDirEditorCondition *type =
            findMappedCondition(mapped, SmartDirEditorDimension::FileType);
    ASSERT_NE(type, nullptr);
    EXPECT_TRUE(type->fileTypes.contains(QStringLiteral("video")));

    const SmartDirEditorCondition *size =
            findMappedCondition(mapped, SmartDirEditorDimension::Size);
    ASSERT_NE(size, nullptr);
    ASSERT_TRUE(size->sizeMin.has_value());
    EXPECT_EQ(size->sizeMin.value(), 500LL * 1024LL * 1024LL);
    EXPECT_TRUE(size->sizeMinInclusive);
}

TEST(SmartDirIntentMappingTest, SizeLessThanMappingUsesInclusiveUpper)
{
    const SmartDirMappedIntent mapped =
            SmartDirEditorModel::mapDescription(QStringLiteral("小于100K的文件"));

    const SmartDirEditorCondition *size =
            findMappedCondition(mapped, SmartDirEditorDimension::Size);
    ASSERT_NE(size, nullptr);
    EXPECT_EQ(size->sizeOperator, SmartDirSizeOperator::LessThan);
    ASSERT_TRUE(size->sizeMax.has_value());
    EXPECT_EQ(size->sizeMax.value(), 100LL * 1024LL);
    EXPECT_TRUE(size->sizeMaxInclusive);
}

TEST(SmartDirEditorModelTest, SizeConditionSummaryUsesInclusiveSymbols)
{
    auto greater = SmartDirEditorCondition::makeSize(SmartDirSizeOperator::GreaterThan);
    greater.sizeMin = 500LL * 1024 * 1024;
    EXPECT_EQ(SmartDirEditorModel::conditionSummary(greater),
              QStringLiteral("≥ 500.0 MB"));

    auto less = SmartDirEditorCondition::makeSize(SmartDirSizeOperator::LessThan);
    less.sizeMax = 100LL * 1024;
    EXPECT_EQ(SmartDirEditorModel::conditionSummary(less),
              QStringLiteral("≤ 100.0 KB"));

    greater.sizeMinInclusive = false;
    EXPECT_EQ(SmartDirEditorModel::conditionSummary(greater),
              QStringLiteral("> 500.0 MB"));
}

TEST(SmartDirIntentMappingTest, PresetTimeDefaultsToBirthOrModify)
{
    const SmartDirMappedIntent mapped =
            SmartDirEditorModel::mapDescription(QStringLiteral("昨天的发票"));

    const SmartDirEditorCondition *time =
            findMappedCondition(mapped, SmartDirEditorDimension::Time);
    ASSERT_NE(time, nullptr);
    EXPECT_TRUE(time->timeSelected);
    EXPECT_EQ(time->time.field, SmartDirTimeField::BirthOrModify);
    EXPECT_EQ(time->time.semantic, SmartDirTimeSemantic::Calendar);
    EXPECT_EQ(time->time.calendar, SmartDirCalendar::Yesterday);
}

TEST(SmartDirIntentMappingTest, MonthPhraseConvertsToThirtyDays)
{
    const SmartDirMappedIntent mapped =
            SmartDirEditorModel::mapDescription(QStringLiteral("最近一个月的表格"));

    const SmartDirEditorCondition *time =
            findMappedCondition(mapped, SmartDirEditorDimension::Time);
    ASSERT_NE(time, nullptr);
    EXPECT_EQ(time->time.field, SmartDirTimeField::BirthOrModify);
    EXPECT_EQ(time->time.semantic, SmartDirTimeSemantic::Relative);
    EXPECT_EQ(time->time.durationValue, 30);

    const SmartDirEditorCondition *type =
            findMappedCondition(mapped, SmartDirEditorDimension::FileType);
    ASSERT_NE(type, nullptr);
    EXPECT_EQ(type->fileTypes, QStringList { QStringLiteral("spreadsheet") });
    EXPECT_TRUE(type->extensions.isEmpty());
    EXPECT_EQ(mapped.entryKind, SmartDirEntryKind::Any);
    EXPECT_EQ(mapped.targets, QStringList { QStringLiteral("fileName") });
}

TEST(SmartDirIntentMappingTest, ExcelDocumentDoesNotOverExpandGeneralType)
{
    const SmartDirMappedIntent mapped =
            SmartDirEditorModel::mapDescription(QStringLiteral("最近一个月的Excel文档"));

    const SmartDirEditorCondition *type =
            findMappedCondition(mapped, SmartDirEditorDimension::FileType);
    ASSERT_NE(type, nullptr);
    EXPECT_EQ(type->fileTypes, QStringList { QStringLiteral("excel") });
    EXPECT_FALSE(type->fileTypes.contains(QStringLiteral("document")));
    EXPECT_TRUE(type->extensions.isEmpty());
}


TEST(SmartDirIntentMappingTest, DoesNotGenerateInternalExcludePatterns)
{
    const SmartDirMappedIntent mapped =
            SmartDirEditorModel::mapDescription(QStringLiteral("微信里的图片"));

    EXPECT_TRUE(mapped.excludeNamePatterns.isEmpty());
    EXPECT_NE(findMappedCondition(mapped, SmartDirEditorDimension::FileType), nullptr);
}

TEST(SmartDirIntentMappingTest, DirectoryNounSetsDirectoriesOnlyAndFileNameTarget)
{
    const SmartDirMappedIntent mapped =
            SmartDirEditorModel::mapDescription(QStringLiteral("最近一个月的文件夹"));

    EXPECT_EQ(mapped.entryKind, SmartDirEntryKind::DirectoriesOnly);
    EXPECT_EQ(mapped.targets, QStringList { QStringLiteral("fileName") });
    EXPECT_NE(findMappedCondition(mapped, SmartDirEditorDimension::Time), nullptr);
}

TEST(SmartDirIntentMappingTest, InvalidDateIsSilentlyKeptAsKeyword)
{
    const SmartDirMappedIntent mapped =
            SmartDirEditorModel::mapDescription(QStringLiteral("2月30日的图片"));

    EXPECT_EQ(findMappedCondition(mapped, SmartDirEditorDimension::Time), nullptr);
    const SmartDirEditorCondition *keyword =
            findMappedCondition(mapped, SmartDirEditorDimension::Keyword);
    ASSERT_NE(keyword, nullptr);
    EXPECT_TRUE(keyword->keywords.join(QLatin1Char(' ')).contains(QStringLiteral("2月30日")));
    EXPECT_NE(findMappedCondition(mapped, SmartDirEditorDimension::FileType), nullptr);
}

TEST(SmartDirIntentMappingTest, PlainTextBecomesKeywordWithoutNotice)
{
    for (const QString &input : { QStringLiteral("文件管理器相关"),
                                  QStringLiteral("帮我找") }) {
        const SmartDirMappedIntent mapped = SmartDirEditorModel::mapDescription(input);
        const SmartDirEditorCondition *keyword =
                findMappedCondition(mapped, SmartDirEditorDimension::Keyword);
        ASSERT_NE(keyword, nullptr) << input.toStdString();
        EXPECT_FALSE(keyword->keywords.isEmpty());
        }
}

TEST(SmartDirIntentMappingTest, PlainKeywordMapsToAnyEntryKind)
{
    const SmartDirMappedIntent mapped =
            SmartDirEditorModel::mapDescription(QStringLiteral("obj-x86_64-linux-gnu"));

    EXPECT_EQ(mapped.entryKind, SmartDirEntryKind::Any);
    const SmartDirEditorCondition *keyword =
            findMappedCondition(mapped, SmartDirEditorDimension::Keyword);
    ASSERT_NE(keyword, nullptr);
    EXPECT_EQ(keyword->keywords, QStringList { QStringLiteral("obj-x86_64-linux-gnu") });
}

TEST(SmartDirEditorModelTest, NewKeywordStateDefaultsToAnyEntryKind)
{
    SmartDirEditorState state;
    EXPECT_EQ(state.entryKind, SmartDirEntryKind::Any);

    state.name = QStringLiteral("obj-x86_64-linux-gnu");
    state.conditions.append(
            SmartDirEditorCondition::makeKeyword({ QStringLiteral("obj-x86_64-linux-gnu") }));
    bool ok = false;
    const SmartDirDefinition definition =
            SmartDirEditorModel::buildDefinition(state, buildOptions(), nullptr, &ok);
    ASSERT_TRUE(ok);
    EXPECT_EQ(definition.entryKind, SmartDirEntryKind::Any);
    EXPECT_EQ(definition.effectiveEntryKind(), SmartDirEntryKind::Any);
}

TEST(SmartDirEditorModelTest, InvalidRootsBlockSave)
{
    SmartDirEditorState state = validKeywordState();
    state.conditions.append(SmartDirEditorCondition::makeLocation(
            { SmartDirRoot { QUrl::fromLocalFile(
                                     QStringLiteral("/nonexistent/smartdir/root/path")),
                             true } }));

    QString error;
    EXPECT_FALSE(SmartDirEditorModel::validateState(state, 4096, &error));
    EXPECT_FALSE(error.isEmpty());
    EXPECT_FALSE(SmartDirEditorModel::conditionComplete(state.conditions.last()));
}

TEST(SmartDirEditorModelTest, BlankConditionReportsFieldMessage)
{
    SmartDirEditorState state = validKeywordState();
    state.conditions.append(SmartDirEditorCondition::makeKeyword());
    QString error;
    EXPECT_FALSE(SmartDirEditorModel::validateState(state, 4096, &error));
    EXPECT_FALSE(error.contains(QStringLiteral("Please complete")));
    EXPECT_TRUE(error.contains(QStringLiteral("keyword")));
}

TEST(SmartDirEditorModelTest, RemoteNetworkLocationIsRejected)
{
    SmartDirEditorState state = validKeywordState();
    state.conditions.append(SmartDirEditorCondition::makeLocation(
            { SmartDirRoot { QUrl::fromLocalFile(
                                     QStringLiteral("/run/user/1000/gvfs/smb-share:server=server,share=share")),
                             true } }));

    QString error;
    EXPECT_FALSE(SmartDirEditorModel::validateState(state, 4096, &error));
    EXPECT_FALSE(error.isEmpty());
    EXPECT_FALSE(SmartDirEditorModel::conditionComplete(state.conditions.last()));
}

TEST(SmartDirEditorModelTest, AvailableRootPathRejectsMissingAndTrash)
{
    QTemporaryDir root;
    ASSERT_TRUE(root.isValid());

    EXPECT_TRUE(SmartDirEditorModel::isAvailableRootPath(root.path()));
    EXPECT_FALSE(SmartDirEditorModel::isAvailableRootPath(
            root.path() + QStringLiteral("/missing-subdir")));
    EXPECT_FALSE(SmartDirEditorModel::isAvailableRootPath(QStringLiteral("relative/path")));

    const QString trashDir = QDir::homePath() + QStringLiteral("/.local/share/Trash");
    EXPECT_FALSE(SmartDirEditorModel::isAvailableRootPath(trashDir));
    EXPECT_FALSE(SmartDirEditorModel::isAvailableRootPath(trashDir + QStringLiteral("/files")));
    EXPECT_FALSE(SmartDirEditorModel::isAvailableRootPath(
            QDir::homePath() + QStringLiteral("/.Trash")));
}

TEST(SmartDirEditorModelTest, DeriveImplicitTargetsNarrowsImageAndDocumentRules)
{
    const SmartDirEditorCondition keyword =
            SmartDirEditorCondition::makeKeyword({ QStringLiteral("screenshot") });
    const SmartDirEditorCondition image =
            SmartDirEditorCondition::makeFileType({ QStringLiteral("image") });
    const SmartDirEditorCondition pdf =
            SmartDirEditorCondition::makeFileType({ QStringLiteral("pdf") });
    const SmartDirEditorCondition excel =
            SmartDirEditorCondition::makeFileType({ QStringLiteral("excel") });

    EXPECT_EQ(SmartDirEditorModel::deriveImplicitTargets({ keyword, image }),
              (QStringList { QStringLiteral("fileName"), QStringLiteral("ocr") }));
    EXPECT_EQ(SmartDirEditorModel::deriveImplicitTargets({ keyword, pdf }),
              (QStringList { QStringLiteral("fileName"), QStringLiteral("content") }));
    EXPECT_EQ(SmartDirEditorModel::deriveImplicitTargets({ keyword, image, pdf }),
              SmartDirEditorModel::defaultTargets());
    EXPECT_EQ(SmartDirEditorModel::deriveImplicitTargets({ keyword }),
              SmartDirEditorModel::defaultTargets());
    EXPECT_EQ(SmartDirEditorModel::deriveImplicitTargets({ image }),
              QStringList { QStringLiteral("fileName") });
    EXPECT_EQ(SmartDirEditorModel::deriveImplicitTargets({ keyword, image }, true, SmartDirEntryKind::FilesOnly),
              QStringList { QStringLiteral("fileName") });
    EXPECT_EQ(SmartDirEditorModel::deriveImplicitTargets({ keyword, excel }, false, SmartDirEntryKind::DirectoriesOnly),
              QStringList { QStringLiteral("fileName") });
}

TEST(SmartDirEditorModelTest, BuildDefinitionAppliesImplicitTargetsButPreservesExplicitOnes)
{
    SmartDirEditorState state;
    state.name = QStringLiteral("Screenshots");
    state.conditions.append(SmartDirEditorCondition::makeKeyword({ QStringLiteral("screenshot") }));
    state.conditions.append(SmartDirEditorCondition::makeFileType({ QStringLiteral("image") }));

    bool ok = false;
    SmartDirDefinition derived =
            SmartDirEditorModel::buildDefinition(state, buildOptions(), nullptr, &ok);
    ASSERT_TRUE(ok);
    EXPECT_EQ(derived.targets,
              (QStringList { QStringLiteral("fileName"), QStringLiteral("ocr") }));

    state.targets = { QStringLiteral("content"), QStringLiteral("ocr") };
    SmartDirDefinition explicitTargets =
            SmartDirEditorModel::buildDefinition(state, buildOptions(), nullptr, &ok);
    ASSERT_TRUE(ok);
    EXPECT_EQ(explicitTargets.targets,
              (QStringList { QStringLiteral("content"), QStringLiteral("ocr") }));
}

TEST(SmartDirEditorModelTest, ZeroLowerSizeBoundOnlyAllowedWhenImported)
{
    SmartDirEditorCondition condition =
            SmartDirEditorCondition::makeSize(SmartDirSizeOperator::Between);
    condition.sizeMin = 0;
    condition.sizeMax = 100 * 1024;
    EXPECT_FALSE(SmartDirEditorModel::conditionComplete(condition));

    condition.sizeZeroMinAllowed = true;
    EXPECT_TRUE(SmartDirEditorModel::conditionComplete(condition));
}

TEST(SmartDirEditorModelTest, BuildPreservesImplicitMimeAndExplicitImportedTargets)
{
    SmartDirEditorState state = validKeywordState();
    state.description = QStringLiteral("docs");
    state.conditions.append(
            SmartDirEditorCondition::makeFileType({ QStringLiteral("pdf") }));
    state.targets = SmartDirEditorModel::defaultTargets();
    state.targetsExplicit = true;
    state.mimeCategories = { QStringLiteral("video"), QStringLiteral("text") };

    bool ok = false;
    const SmartDirDefinition definition =
            SmartDirEditorModel::buildDefinition(state, buildOptions(), nullptr, &ok);
    ASSERT_TRUE(ok);
    EXPECT_EQ(definition.targets, SmartDirEditorModel::defaultTargets());
    EXPECT_EQ(definition.mimeCategories,
              (QStringList { QStringLiteral("video"), QStringLiteral("text") }));

    const SmartDirEditorState reloaded = SmartDirEditorModel::fromDefinition(definition);
    EXPECT_EQ(reloaded.mimeCategories, definition.mimeCategories);
}

TEST(SmartDirSearchSnapshotImporterTest, MapsRegularSearchFilters)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QUrl root = QUrl::fromLocalFile(dir.path());

    QVariantMap size;
    size.insert(QStringLiteral("minBytes"), qint64(0));
    size.insert(QStringLiteral("maxBytes"), qint64(100 * 1024));
    size.insert(QStringLiteral("minInclusive"), true);
    size.insert(QStringLiteral("maxInclusive"), true);

    QVariantMap modified;
    modified.insert(QStringLiteral("field"), QStringLiteral("modified"));
    modified.insert(QStringLiteral("preset"), QStringLiteral("today"));
    QVariantMap created;
    created.insert(QStringLiteral("field"), QStringLiteral("created"));
    created.insert(QStringLiteral("preset"), QStringLiteral("lastMonth"));

    QVariantMap snapshot;
    snapshot.insert(QStringLiteral("version"), 1);
    snapshot.insert(QStringLiteral("targetUrl"), root);
    snapshot.insert(QStringLiteral("keyword"), QStringLiteral("invoice"));
    snapshot.insert(QStringLiteral("syntax"), QStringLiteral("simple"));
    snapshot.insert(QStringLiteral("semantic"), false);
    snapshot.insert(QStringLiteral("targets"), QStringList { QStringLiteral("fileName") });
    snapshot.insert(QStringLiteral("recursive"), false);
    snapshot.insert(QStringLiteral("mimeCategory"), QStringLiteral("video"));
    snapshot.insert(QStringLiteral("size"), size);
    snapshot.insert(QStringLiteral("times"), QVariantList { modified, created });
    snapshot.insert(QStringLiteral("includeHidden"), true);

    SmartDirEditorState state = SmartDirSearchSnapshotImporter::import(snapshot);
    EXPECT_EQ(state.description, QStringLiteral("invoice"));
    EXPECT_EQ(state.name, QStringLiteral("invoice"));
    EXPECT_TRUE(state.includeHidden);
    EXPECT_EQ(state.targets, QStringList { QStringLiteral("fileName") });
    EXPECT_TRUE(state.targetsExplicit);
    EXPECT_EQ(state.mimeCategories, QStringList { QStringLiteral("video") });

    const auto keywordIt = std::find_if(state.conditions.cbegin(), state.conditions.cend(),
            [](const SmartDirEditorCondition &c) {
                return c.dimension == SmartDirEditorDimension::Keyword;
            });
    ASSERT_NE(keywordIt, state.conditions.cend());
    EXPECT_EQ(keywordIt->keywords, QStringList { QStringLiteral("invoice") });

    const auto locationIt = std::find_if(state.conditions.cbegin(), state.conditions.cend(),
            [](const SmartDirEditorCondition &c) {
                return c.dimension == SmartDirEditorDimension::Location;
            });
    ASSERT_NE(locationIt, state.conditions.cend());
    ASSERT_EQ(locationIt->roots.size(), 1);
    EXPECT_EQ(locationIt->roots.first().url, root);
    EXPECT_FALSE(locationIt->roots.first().recursive);

    const auto sizeIt = std::find_if(state.conditions.cbegin(), state.conditions.cend(),
            [](const SmartDirEditorCondition &c) {
                return c.dimension == SmartDirEditorDimension::Size;
            });
    ASSERT_NE(sizeIt, state.conditions.cend());
    ASSERT_TRUE(sizeIt->sizeMin.has_value());
    EXPECT_EQ(sizeIt->sizeMin.value(), 0);
    EXPECT_EQ(sizeIt->sizeMax.value(), 100 * 1024);
    EXPECT_TRUE(sizeIt->sizeZeroMinAllowed);
    EXPECT_TRUE(SmartDirEditorModel::conditionComplete(*sizeIt));

    int timeCount = 0;
    for (const SmartDirEditorCondition &c : state.conditions) {
        if (c.dimension == SmartDirEditorDimension::Time) {
            ++timeCount;
            if (c.time.field == SmartDirTimeField::Modified)
                EXPECT_EQ(c.time.calendar, SmartDirCalendar::Today);
            if (c.time.field == SmartDirTimeField::Created)
                EXPECT_EQ(c.time.calendar, SmartDirCalendar::LastMonth);
        }
    }
    EXPECT_EQ(timeCount, 2);
}

TEST(SmartDirSearchSnapshotImporterTest, SplitsBooleanKeywordsAndKeepsWildcard)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    QUrl root = QUrl::fromLocalFile(dir.path());

    auto buildSnapshot = [&](const QString &keyword, const QString &syntax) {
        QVariantMap snapshot;
        snapshot.insert(QStringLiteral("version"), 1);
        snapshot.insert(QStringLiteral("targetUrl"), root);
        snapshot.insert(QStringLiteral("keyword"), keyword);
        snapshot.insert(QStringLiteral("syntax"), syntax);
        snapshot.insert(QStringLiteral("semantic"), false);
        snapshot.insert(QStringLiteral("targets"), QStringList { QStringLiteral("fileName"),
                                                                  QStringLiteral("ocr") });
        snapshot.insert(QStringLiteral("recursive"), true);
        return snapshot;
    };

    SmartDirEditorState booleanState = SmartDirSearchSnapshotImporter::import(
            buildSnapshot(QStringLiteral("foo  bar"), QStringLiteral("boolean")));
    const auto booleanKeyword = std::find_if(booleanState.conditions.cbegin(),
                                             booleanState.conditions.cend(),
            [](const SmartDirEditorCondition &c) {
                return c.dimension == SmartDirEditorDimension::Keyword;
            });
    ASSERT_NE(booleanKeyword, booleanState.conditions.cend());
    EXPECT_EQ(booleanKeyword->keywords,
              (QStringList { QStringLiteral("foo"), QStringLiteral("bar") }));
    EXPECT_EQ(booleanState.targets,
              (QStringList { QStringLiteral("fileName"), QStringLiteral("ocr") }));
    EXPECT_TRUE(booleanState.targetsExplicit);

    SmartDirEditorState wildcardState = SmartDirSearchSnapshotImporter::import(
            buildSnapshot(QStringLiteral("*.abc?.test"), QStringLiteral("wildcard")));
    const auto wildcardKeyword = std::find_if(wildcardState.conditions.cbegin(),
                                              wildcardState.conditions.cend(),
            [](const SmartDirEditorCondition &c) {
                return c.dimension == SmartDirEditorDimension::Keyword;
            });
    ASSERT_NE(wildcardKeyword, wildcardState.conditions.cend());
    EXPECT_EQ(wildcardKeyword->keywords,
              QStringList { QStringLiteral("*.abc?.test") });
}

TEST(SmartDirSearchSnapshotImporterTest, NaturalLanguageWinsAndKeepsImplicitFilters)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QUrl root = QUrl::fromLocalFile(dir.path());

    QVariantMap today;
    today.insert(QStringLiteral("field"), QStringLiteral("modified"));
    today.insert(QStringLiteral("preset"), QStringLiteral("today"));

    QVariantMap snapshot;
    snapshot.insert(QStringLiteral("version"), 1);
    snapshot.insert(QStringLiteral("targetUrl"), root);
    snapshot.insert(QStringLiteral("keyword"), QStringLiteral("昨天修改的发票"));
    snapshot.insert(QStringLiteral("syntax"), QStringLiteral("simple"));
    snapshot.insert(QStringLiteral("semantic"), true);
    snapshot.insert(QStringLiteral("targets"), QStringList { QStringLiteral("fileName"),
                                                             QStringLiteral("content") });
    snapshot.insert(QStringLiteral("recursive"), true);
    snapshot.insert(QStringLiteral("mimeCategory"), QStringLiteral("text"));
    snapshot.insert(QStringLiteral("times"), QVariantList { today });

    SmartDirEditorState state = SmartDirSearchSnapshotImporter::import(snapshot);
    EXPECT_EQ(state.description, QStringLiteral("昨天修改的发票"));
    EXPECT_EQ(state.targets,
              (QStringList { QStringLiteral("fileName"), QStringLiteral("content") }));
    EXPECT_TRUE(state.targetsExplicit);
    EXPECT_EQ(state.mimeCategories, QStringList { QStringLiteral("text") });

    int modifiedCount = 0;
    bool sawYesterday = false;
    for (const SmartDirEditorCondition &c : state.conditions) {
        if (c.dimension == SmartDirEditorDimension::Time
            && c.time.field == SmartDirTimeField::Modified) {
            ++modifiedCount;
            sawYesterday = c.time.semantic == SmartDirTimeSemantic::Calendar
                    && c.time.calendar == SmartDirCalendar::Yesterday;
        }
    }
    EXPECT_EQ(modifiedCount, 1);
    EXPECT_TRUE(sawYesterday);

    const bool hasLocation = std::any_of(state.conditions.cbegin(), state.conditions.cend(),
            [](const SmartDirEditorCondition &c) {
                return c.dimension == SmartDirEditorDimension::Location;
            });
    EXPECT_TRUE(hasLocation);
}

TEST(SmartDirSearchSnapshotImporterTest, UnknownVersionReturnsEmptyDraft)
{
    QVariantMap snapshot;
    snapshot.insert(QStringLiteral("version"), 99);
    snapshot.insert(QStringLiteral("keyword"), QStringLiteral("invoice"));
    const SmartDirEditorState state = SmartDirSearchSnapshotImporter::import(snapshot);
    EXPECT_TRUE(state.conditions.isEmpty());
    EXPECT_TRUE(state.mimeCategories.isEmpty());
}

TEST(SmartDirSearchSnapshotImporterTest, MissingRootDoesNotFallBackToHome)
{
    QVariantMap snapshot;
    snapshot.insert(QStringLiteral("version"), 1);
    snapshot.insert(QStringLiteral("keyword"), QStringLiteral("invoice"));
    snapshot.insert(QStringLiteral("syntax"), QStringLiteral("simple"));
    snapshot.insert(QStringLiteral("recursive"), true);
    const SmartDirEditorState state = SmartDirSearchSnapshotImporter::import(snapshot);
    EXPECT_TRUE(state.conditions.isEmpty());
}

TEST(SmartDirSearchSnapshotImporterTest, RemoteGvfsRootIsRejectedBeforeDialog)
{
    QVariantMap snapshot;
    snapshot.insert(QStringLiteral("version"), 1);
    snapshot.insert(QStringLiteral("targetUrl"),
                    QUrl::fromLocalFile(QStringLiteral(
                            "/run/user/1000/gvfs/sftp:host=127.0.0.1,user=user/home/user/Downloads")));
    snapshot.insert(QStringLiteral("keyword"), QStringLiteral("invoice"));
    snapshot.insert(QStringLiteral("syntax"), QStringLiteral("simple"));
    snapshot.insert(QStringLiteral("recursive"), true);
    const SmartDirEditorState state = SmartDirSearchSnapshotImporter::import(snapshot);
    EXPECT_TRUE(state.conditions.isEmpty());
}

TEST(SmartDirEditorModelTest, InvalidLocationDoesNotWidenPreviewToHome)
{
    SmartDirEditorState state = validKeywordState();
    state.conditions.append(SmartDirEditorCondition::makeLocation(
            { SmartDirRoot { QUrl::fromLocalFile(QStringLiteral("/no/such/dir")), true } }));
    const QList<SmartDirEditorCondition> complete =
            SmartDirEditorModel::completeConditions(state.conditions);

    bool ok = false;
    const SmartDirDefinition definition = SmartDirEditorModel::buildDefinition(
            state, buildOptions(), &complete, &ok);
    EXPECT_FALSE(ok);
    EXPECT_TRUE(definition.roots.isEmpty());
}


TEST(SmartDirIntentMappingTest, WeekAndYearPhrasesConvertToDays)
{
    const SmartDirMappedIntent weekMapped =
            SmartDirEditorModel::mapDescription(QStringLiteral("最近两周的图片"));
    const SmartDirEditorCondition *week =
            findMappedCondition(weekMapped, SmartDirEditorDimension::Time);
    ASSERT_NE(week, nullptr);
    EXPECT_EQ(week->time.semantic, SmartDirTimeSemantic::Relative);
    EXPECT_EQ(week->time.durationValue, 14);
}

TEST(SmartDirIntentMappingTest, SubDayRelativePhrasesAreIgnored)
{
    const SmartDirMappedIntent mapped =
            SmartDirEditorModel::mapDescription(QStringLiteral("最近2小时的文档"));
    EXPECT_EQ(findMappedCondition(mapped, SmartDirEditorDimension::Time), nullptr);
}

