// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test_utils.h"

#include <QJsonArray>

#include <gtest/gtest.h>

DPSMARTDIR_USE_NAMESPACE
using namespace smartdir_test;

namespace {

int errorCode(SmartDirError error)
{
    return static_cast<int>(error);
}

}   // namespace

TEST(SmartDirDefinitionTest, ValidUserRoundTrip)
{
    const QJsonObject object = userRuleObject(QStringLiteral("sd-1234"),
                                              QStringLiteral("/tmp"),
                                              QStringLiteral("Invoices"),
                                              QStringLiteral("recent invoices"));
    SmartDirDefinition definition;
    QString detail;
    const SmartDirError error = SmartDirDefinition::fromJson(
            object, SmartDirKind::User, &definition, &detail);

    ASSERT_EQ(errorCode(error), errorCode(SmartDirError::NoError)) << detail.toStdString();
    EXPECT_EQ(definition.id, QStringLiteral("sd-1234"));
    EXPECT_EQ(definition.name, QStringLiteral("Invoices"));
    EXPECT_EQ(definition.targets, QStringList { QStringLiteral("fileName") });
    ASSERT_EQ(definition.roots.size(), 1);
    EXPECT_TRUE(definition.roots.first().recursive);

    const QJsonObject serialized = definition.toJson();
    SmartDirDefinition reparsed;
    ASSERT_EQ(errorCode(SmartDirDefinition::fromJson(serialized, SmartDirKind::User, &reparsed)),
              errorCode(SmartDirError::NoError));
    EXPECT_EQ(reparsed.id, definition.id);
    EXPECT_EQ(reparsed.name, definition.name);
    EXPECT_EQ(reparsed.roots.first().url, definition.roots.first().url);
    EXPECT_EQ(reparsed.revision, definition.revision);
    EXPECT_EQ(reparsed.createdAt, definition.createdAt);
}

TEST(SmartDirDefinitionTest, PresetRootSpecObject)
{
    const QJsonObject object = presetObject(QStringLiteral("preset-test"));
    SmartDirDefinition definition;
    QString detail;
    const SmartDirError error = SmartDirDefinition::fromJson(
            object, SmartDirKind::Preset, &definition, &detail);

    ASSERT_EQ(errorCode(error), errorCode(SmartDirError::NoError)) << detail.toStdString();
    EXPECT_EQ(definition.kind == SmartDirKind::Preset, true);
    EXPECT_EQ(definition.rootSpec == SmartDirRootSpec::Home, true);
    EXPECT_TRUE(definition.roots.isEmpty());

    const QJsonObject serialized = definition.toJson();
    EXPECT_TRUE(serialized.value(QStringLiteral("rootSpec")).isObject());
    EXPECT_EQ(serialized.value(QStringLiteral("rootSpec"))
                      .toObject()
                      .value(QStringLiteral("kind"))
                      .toString(),
              QStringLiteral("home"));
}

TEST(SmartDirDefinitionTest, LegacyTimeObjectRejected)
{
    QJsonObject object = userRuleObject(QStringLiteral("sd-1234"), QStringLiteral("/tmp"));
    object.insert(QStringLiteral("time"), QJsonObject {});

    SmartDirDefinition definition;
    const SmartDirError error = SmartDirDefinition::fromJson(
            object, SmartDirKind::User, &definition);
    EXPECT_EQ(errorCode(error), errorCode(SmartDirError::LegacyFormat));
}

TEST(SmartDirDefinitionTest, UnknownTopLevelFieldRejected)
{
    QJsonObject object = userRuleObject(QStringLiteral("sd-1234"), QStringLiteral("/tmp"));
    object.insert(QStringLiteral("futureField"), true);

    SmartDirDefinition definition;
    const SmartDirError error = SmartDirDefinition::fromJson(
            object, SmartDirKind::User, &definition);
    EXPECT_EQ(errorCode(error), errorCode(SmartDirError::UnknownField));
}

TEST(SmartDirDefinitionTest, KindMismatchRejected)
{
    QJsonObject object = userRuleObject(QStringLiteral("sd-1234"), QStringLiteral("/tmp"));
    object.insert(QStringLiteral("kind"), QStringLiteral("preset"));

    SmartDirDefinition definition;
    const SmartDirError error = SmartDirDefinition::fromJson(
            object, SmartDirKind::User, &definition);
    EXPECT_EQ(errorCode(error), errorCode(SmartDirError::KindMismatch));
}

TEST(SmartDirDefinitionTest, UnknownFileTypeRejected)
{
    QJsonObject object = userRuleObject(QStringLiteral("sd-1234"), QStringLiteral("/tmp"));
    object.insert(QStringLiteral("fileTypes"), QJsonArray { QStringLiteral("bogus") });

    SmartDirDefinition definition;
    const SmartDirError error = SmartDirDefinition::fromJson(
            object, SmartDirKind::User, &definition);
    EXPECT_EQ(errorCode(error), errorCode(SmartDirError::InvalidField));
}

TEST(SmartDirDefinitionTest, InvalidExtensionRejected)
{
    QJsonObject object = userRuleObject(QStringLiteral("sd-1234"), QStringLiteral("/tmp"));
    object.insert(QStringLiteral("extensions"), QJsonArray { QStringLiteral("a/b") });

    SmartDirDefinition definition;
    const SmartDirError error = SmartDirDefinition::fromJson(
            object, SmartDirKind::User, &definition);
    EXPECT_EQ(errorCode(error), errorCode(SmartDirError::InvalidField));
}

TEST(SmartDirDefinitionTest, Normalization)
{
    QJsonObject object = userRuleObject(QStringLiteral("sd-1234"), QStringLiteral("/tmp"));
    object.insert(QStringLiteral("extensions"),
                  QJsonArray { QStringLiteral(".PDF"), QStringLiteral("pdf"),
                               QStringLiteral(" Ofd ") });
    object.insert(QStringLiteral("keywords"),
                  QJsonArray { QStringLiteral(" invoice "), QStringLiteral("invoice"),
                               QString() });
    object.insert(QStringLiteral("targets"),
                  QJsonArray { QStringLiteral("ocr"), QStringLiteral("fileName"),
                               QStringLiteral("content") });

    SmartDirDefinition definition;
    ASSERT_EQ(errorCode(SmartDirDefinition::fromJson(
                      object, SmartDirKind::User, &definition)),
              errorCode(SmartDirError::NoError));

    EXPECT_EQ(definition.extensions, QStringList({ QStringLiteral("ofd"), QStringLiteral("pdf") }));
    EXPECT_EQ(definition.keywords, QStringList { QStringLiteral("invoice") });
    EXPECT_EQ(definition.targets,
              QStringList({ QStringLiteral("fileName"), QStringLiteral("content"),
                            QStringLiteral("ocr") }));
}

TEST(SmartDirDefinitionTest, SizeAndTimeValidation)
{
    QJsonObject object = userRuleObject(QStringLiteral("sd-1234"), QStringLiteral("/tmp"));
    object.insert(QStringLiteral("size"),
                  QJsonObject { { QStringLiteral("min"), 10 }, { QStringLiteral("max"), 5 } });

    SmartDirDefinition definition;
    EXPECT_EQ(errorCode(SmartDirDefinition::fromJson(object, SmartDirKind::User, &definition)),
              errorCode(SmartDirError::InvalidField));

    object.remove(QStringLiteral("size"));
    const QJsonObject relative {
        { QStringLiteral("field"), QStringLiteral("modified") },
        { QStringLiteral("semantic"), QStringLiteral("relative") },
        { QStringLiteral("duration"),
          QJsonObject { { QStringLiteral("value"), 0 }, { QStringLiteral("unit"), QStringLiteral("day") } } }
    };
    object.insert(QStringLiteral("timeConditions"), QJsonArray { relative, relative });
    EXPECT_EQ(errorCode(SmartDirDefinition::fromJson(object, SmartDirKind::User, &definition)),
              errorCode(SmartDirError::InvalidField));
}

TEST(SmartDirDefinitionTest, TimeConditionsSupportAccessedAndNormalizeOrder)
{
    QJsonObject object = userRuleObject(QStringLiteral("sd-1234"), QStringLiteral("/tmp"));
    const auto relativeCondition = [](const QString &field) {
        return QJsonObject {
            { QStringLiteral("field"), field },
            { QStringLiteral("semantic"), QStringLiteral("relative") },
            { QStringLiteral("duration"),
              QJsonObject { { QStringLiteral("value"), 1 },
                            { QStringLiteral("unit"), QStringLiteral("day") } } }
        };
    };
    object.insert(QStringLiteral("timeConditions"),
                  QJsonArray { relativeCondition(QStringLiteral("accessed")),
                               relativeCondition(QStringLiteral("created")),
                               relativeCondition(QStringLiteral("modified")) });

    SmartDirDefinition definition;
    QString detail;
    ASSERT_EQ(errorCode(SmartDirDefinition::fromJson(
                      object, SmartDirKind::User, &definition, &detail)),
              errorCode(SmartDirError::NoError))
            << detail.toStdString();
    ASSERT_EQ(definition.timeConditions.size(), 3);
    EXPECT_EQ(definition.timeConditions.at(0).field, SmartDirTimeField::Modified);
    EXPECT_EQ(definition.timeConditions.at(1).field, SmartDirTimeField::Created);
    EXPECT_EQ(definition.timeConditions.at(2).field, SmartDirTimeField::Accessed);

    const QJsonArray serialized = definition.toJson()
                                          .value(QStringLiteral("timeConditions"))
                                          .toArray();
    ASSERT_EQ(serialized.size(), 3);
    EXPECT_EQ(serialized.at(0).toObject().value(QStringLiteral("field")).toString(),
              QStringLiteral("modified"));
    EXPECT_EQ(serialized.at(1).toObject().value(QStringLiteral("field")).toString(),
              QStringLiteral("created"));
    EXPECT_EQ(serialized.at(2).toObject().value(QStringLiteral("field")).toString(),
              QStringLiteral("accessed"));
}

TEST(SmartDirDefinitionTest, DuplicateAndOverflowTimeConditionsRejected)
{
    const auto relativeCondition = [](const QString &field) {
        return QJsonObject {
            { QStringLiteral("field"), field },
            { QStringLiteral("semantic"), QStringLiteral("relative") },
            { QStringLiteral("duration"),
              QJsonObject { { QStringLiteral("value"), 1 },
                            { QStringLiteral("unit"), QStringLiteral("day") } } }
        };
    };

    QJsonObject duplicate = userRuleObject(QStringLiteral("sd-1234"), QStringLiteral("/tmp"));
    duplicate.insert(QStringLiteral("timeConditions"),
                     QJsonArray { relativeCondition(QStringLiteral("accessed")),
                                  relativeCondition(QStringLiteral("accessed")) });
    SmartDirDefinition definition;
    EXPECT_EQ(errorCode(SmartDirDefinition::fromJson(
                      duplicate, SmartDirKind::User, &definition)),
              errorCode(SmartDirError::InvalidField));

    QJsonObject overflow = userRuleObject(QStringLiteral("sd-1234"), QStringLiteral("/tmp"));
    overflow.insert(QStringLiteral("timeConditions"),
                    QJsonArray { relativeCondition(QStringLiteral("modified")),
                                 relativeCondition(QStringLiteral("created")),
                                 relativeCondition(QStringLiteral("accessed")),
                                 relativeCondition(QStringLiteral("modified")) });
    EXPECT_EQ(errorCode(SmartDirDefinition::fromJson(
                      overflow, SmartDirKind::User, &definition)),
              errorCode(SmartDirError::InvalidField));
}

TEST(SmartDirDefinitionTest, PresetUserOnlyFieldsRejected)
{
    QJsonObject object = presetObject(QStringLiteral("preset-test"));
    object.insert(QStringLiteral("revision"), 1);

    SmartDirDefinition definition;
    const SmartDirError error = SmartDirDefinition::fromJson(
            object, SmartDirKind::Preset, &definition);
    EXPECT_EQ(errorCode(error), errorCode(SmartDirError::InvalidField));
}

TEST(SmartDirDefinitionTest, UserRootSpecRejected)
{
    QJsonObject object = userRuleObject(QStringLiteral("sd-1234"), QStringLiteral("/tmp"));
    object.insert(QStringLiteral("rootSpec"), QJsonObject { { QStringLiteral("kind"),
                                                              QStringLiteral("home") } });

    SmartDirDefinition definition;
    const SmartDirError error = SmartDirDefinition::fromJson(
            object, SmartDirKind::User, &definition);
    EXPECT_EQ(errorCode(error), errorCode(SmartDirError::InvalidField));
}

TEST(SmartDirDefinitionTest, DateTimeWithoutTimezoneRejected)
{
    QJsonObject object = userRuleObject(QStringLiteral("sd-1234"), QStringLiteral("/tmp"));
    object.insert(QStringLiteral("createdAt"), QStringLiteral("2026-12-10T00:00:00"));

    SmartDirDefinition definition;
    const SmartDirError error = SmartDirDefinition::fromJson(
            object, SmartDirKind::User, &definition);
    EXPECT_EQ(errorCode(error), errorCode(SmartDirError::InvalidField));
}

TEST(SmartDirDefinitionTest, PresetExcludePathsMustBeAbsoluteOrHome)
{
    QJsonObject object = presetObject(QStringLiteral("preset-test"));
    object.insert(QStringLiteral("excludePaths"), QJsonArray { QStringLiteral("$HOMEfoo") });

    SmartDirDefinition definition;
    const SmartDirError error = SmartDirDefinition::fromJson(
            object, SmartDirKind::Preset, &definition);
    EXPECT_EQ(errorCode(error), errorCode(SmartDirError::InvalidField));
}

TEST(SmartDirDefinitionTest, IdValidation)
{
    EXPECT_TRUE(SmartDirDefinition::isSafeId(QStringLiteral("sd-1234"), SmartDirKind::User));
    EXPECT_TRUE(SmartDirDefinition::isSafeId(QStringLiteral("preset-pdf"), SmartDirKind::Preset));
    EXPECT_FALSE(SmartDirDefinition::isSafeId(QStringLiteral("1234"), SmartDirKind::User));
    EXPECT_FALSE(SmartDirDefinition::isSafeId(QStringLiteral("sd-../x"), SmartDirKind::User));
    EXPECT_FALSE(SmartDirDefinition::isSafeId(QStringLiteral("preset-../x"), SmartDirKind::Preset));
}

TEST(SmartDirDefinitionTest, RemoteNetworkRootRejected)
{
    EXPECT_FALSE(SmartDirDefinition::isLocalAbsoluteUrl(
            QUrl::fromLocalFile(QStringLiteral(
                    "/run/user/1000/gvfs/smb-share:server=server,share=share"))));
    EXPECT_FALSE(SmartDirDefinition::isLocalAbsoluteUrl(
            QUrl::fromLocalFile(QStringLiteral("/media/user/smbmounts/share"))));
    EXPECT_FALSE(SmartDirDefinition::isLocalAbsoluteUrl(QUrl(QStringLiteral("smb://server/share"))));
    EXPECT_TRUE(SmartDirDefinition::isLocalAbsoluteUrl(
            QUrl::fromLocalFile(QDir::tempPath())));
    EXPECT_TRUE(SmartDirDefinition::isLocalAbsoluteUrl(
            QUrl::fromLocalFile(QStringLiteral("/media/user/UDISK/data"))));

    QJsonObject object = userRuleObject(
            QStringLiteral("sd-remote"),
            QStringLiteral("/run/user/1000/gvfs/smb-share:server=server,share=share"));
    SmartDirDefinition definition;
    const SmartDirError error = SmartDirDefinition::fromJson(
            object, SmartDirKind::User, &definition);
    EXPECT_EQ(errorCode(error), errorCode(SmartDirError::InvalidField));
}
