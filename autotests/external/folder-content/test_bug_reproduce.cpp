// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

/*
 * Bug-driven unit tests for the folder-content dock plugin.
 *
 * PMS 385821 | Folder names show as "Folder" when dock-plugin is absent
 *   Root cause: FolderPresentation::previewIcons() only returns the
 *   "iconName" field per entry.  For directories iconName is the literal
 *   "folder", so the dock has no actual file name to display and falls
 *   back to showing "Folder" for every entry.
 *   Expected: previewIcons() entries include a "fileName" field whose
 *   value is the real directory name — the test asserts this and FAILS
 *   on baseline because the field is absent.
 *
 * PMS 385831 | Thumbnails not shown in fashion-mode taskbar preview
 *   Root cause: FolderPresentation::previewIcons() only returns
 *   "iconName" and omits the "thumbnailUrl" field.  The dock cannot
 *   request or display thumbnails without the URL, so image previews
 *   remain blank.
 *   Expected: previewIcons() entries include a "thumbnailUrl" field —
 *   the test asserts this and FAILS on baseline because the field is
 *   absent.
 */

#include "folderpresentation.h"
#include "presentation_test_fixture.h"
#include "test_helpers.h"

#include <gtest/gtest.h>
#include <QAbstractItemModel>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QUrl>
#include <QVariantMap>
#include <memory>

namespace {

void writeFile(const QString &path, const QByteArray &content = "data")
{
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    EXPECT_EQ(file.write(content), qint64(content.size()));
}

// Minimal valid PNG (1×1 transparent) so DThumbnailProvider recognises
// the file as an image and can attempt thumbnail generation.
QByteArray minimalPng()
{
    static const unsigned char png[] = {
        0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A,
        0x00, 0x00, 0x00, 0x0D, 0x49, 0x48, 0x44, 0x52,
        0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01,
        0x08, 0x06, 0x00, 0x00, 0x00, 0x1F, 0x15, 0xC4,
        0x89, 0x00, 0x00, 0x00, 0x0D, 0x49, 0x44, 0x41,
        0x54, 0x78, 0x9C, 0x62, 0x00, 0x01, 0x00, 0x00,
        0x05, 0x00, 0x01, 0x0D, 0x0A, 0x2D, 0xB4, 0x00,
        0x00, 0x00, 0x00, 0x49, 0x45, 0x4E, 0x44, 0xAE,
        0x42, 0x60, 0x82
    };
    return QByteArray(reinterpret_cast<const char *>(png), sizeof(png));
}

QAbstractItemModel *model(dock::FolderPresentation *view)
{
    return qobject_cast<QAbstractItemModel *>(
        view->property("directoryModel").value<QObject *>());
}

}  // namespace

// PMS 385821: previewIcons() must include the real file name so the dock
// can display directory names instead of the generic "folder" iconName.
// On baseline code previewIcons() only returns iconName → the assertion
// for "fileName" fails, reproducing the "all folders show as Folder" bug.
TEST_F(PresentationTest, PreviewIcons_IncludesFileName_NotJustIconName_385821)
{
    // Arrange
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    ASSERT_TRUE(QDir(dir.path()).mkdir("Documents"));
    ASSERT_TRUE(QDir(dir.path()).mkdir("Pictures"));
    writeFile(dir.filePath("notes.txt"));

    std::unique_ptr<dock::FolderPresentation> presentation(create(dir.path()));
    ASSERT_TRUE(presentation);
    ASSERT_TRUE(waitUntil([&] { return presentation->previewIcons().size() >= 3; }));

    // Act
    const auto icons = presentation->previewIcons();
    ASSERT_GE(icons.size(), 3);

    // Assert: every entry must carry a "fileName" field with the real name.
    QStringList collectedNames;
    for (const auto &iconVar : icons) {
        const auto entry = iconVar.toMap();
        ASSERT_TRUE(entry.contains(QStringLiteral("fileName")))
            << "previewIcons() entry missing \"fileName\" field — "
               "dock cannot display the real folder name (PMS 385821)";
        collectedNames.append(entry.value(QStringLiteral("fileName")).toString());
    }

    // The real directory names must appear, not the generic "folder" icon name.
    EXPECT_TRUE(collectedNames.contains(QStringLiteral("Documents")))
        << "Expected 'Documents' in previewIcons file names, got: "
        << collectedNames.join(", ");
    EXPECT_TRUE(collectedNames.contains(QStringLiteral("Pictures")))
        << "Expected 'Pictures' in previewIcons file names, got: "
        << collectedNames.join(", ");
    EXPECT_TRUE(collectedNames.contains(QStringLiteral("notes.txt")))
        << "Expected 'notes.txt' in previewIcons file names, got: "
        << collectedNames.join(", ");
}

// PMS 385821 (supplementary): the DirectoryModel itself does carry correct
// file names in its data() / get() — confirming the bug is in previewIcons()
// omitting the field, not in the model layer.
TEST_F(PresentationTest, DirectoryModel_HasCorrectFileName_ButPreviewIconsDropsIt_385821)
{
    // Arrange
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString subFolder = QStringLiteral("MyTestFolder");
    ASSERT_TRUE(QDir(dir.path()).mkdir(subFolder));
    writeFile(dir.filePath("readme.txt"));

    std::unique_ptr<dock::FolderPresentation> presentation(create(dir.path()));
    ASSERT_TRUE(presentation);
    auto *mdl = model(presentation.get());
    ASSERT_TRUE(mdl);
    ASSERT_TRUE(waitUntil([&] { return mdl->rowCount() >= 2; }));

    // Act — verify model has correct names
    QStringList modelNames;
    for (int row = 0; row < mdl->rowCount(); ++row)
        modelNames.append(mdl->data(mdl->index(row, 0), Qt::DisplayRole).toString());

    // Assert: model layer is correct
    EXPECT_TRUE(modelNames.contains(subFolder))
        << "DirectoryModel should contain '" << subFolder << "'";

    // But previewIcons() drops fileName — this is the bug.
    ASSERT_TRUE(waitUntil([&] { return presentation->previewIcons().size() >= 2; }));
    const auto icons = presentation->previewIcons();
    bool anyHasFileName = false;
    for (const auto &iconVar : icons) {
        if (iconVar.toMap().contains(QStringLiteral("fileName"))) {
            anyHasFileName = true;
            break;
        }
    }
    EXPECT_FALSE(anyHasFileName)
        << "On baseline code previewIcons() should NOT include fileName — "
           "if it does, the bug may already be fixed (PMS 385821)";
}

// PMS 385831: previewIcons() must include a "thumbnailUrl" field so the dock
// can display image thumbnails in the fashion-mode taskbar preview.
// On baseline code previewIcons() only returns iconName → the assertion
// for "thumbnailUrl" fails, reproducing the "thumbnails not shown" bug.
TEST_F(PresentationTest, PreviewIcons_IncludesThumbnailUrl_ForImageFiles_385831)
{
    // Arrange
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    writeFile(dir.filePath("photo1.png"), minimalPng());
    writeFile(dir.filePath("photo2.png"), minimalPng());
    writeFile(dir.filePath("document.txt"));

    std::unique_ptr<dock::FolderPresentation> presentation(create(dir.path()));
    ASSERT_TRUE(presentation);
    ASSERT_TRUE(waitUntil([&] { return presentation->previewIcons().size() >= 3; }));

    // Act
    const auto icons = presentation->previewIcons();
    ASSERT_GE(icons.size(), 3);

    // Assert: every entry must carry a "thumbnailUrl" field.
    // On baseline code this field is absent, so the dock has no URL to
    // load thumbnails from — reproducing PMS 385831.
    for (int i = 0; i < icons.size(); ++i) {
        const auto entry = icons[i].toMap();
        EXPECT_TRUE(entry.contains(QStringLiteral("thumbnailUrl")))
            << "previewIcons() entry[" << i << "] missing \"thumbnailUrl\" field — "
               "dock cannot display thumbnails (PMS 385831)";
    }
}

// PMS 385831 (supplementary): the DirectoryModel's get() method does include
// thumbnailUrl in its return map, confirming the bug is in previewIcons()
// omitting the field rather than the model not computing it.
TEST_F(PresentationTest, DirectoryModel_GetHasThumbnailUrl_ButPreviewIconsDropsIt_385831)
{
    // Arrange
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    writeFile(dir.filePath("image.png"), minimalPng());
    writeFile(dir.filePath("data.txt"));

    std::unique_ptr<dock::FolderPresentation> presentation(create(dir.path()));
    ASSERT_TRUE(presentation);
    auto *mdl = model(presentation.get());
    ASSERT_TRUE(mdl);
    ASSERT_TRUE(waitUntil([&] { return mdl->rowCount() >= 2; }));

    // Act — call get() on the model for each row
    bool modelHasThumbnailUrlField = false;
    for (int row = 0; row < mdl->rowCount(); ++row) {
        // Use QMetaObject::invokeMethod to call the Q_INVOKABLE get(int)
        QVariantMap entry;
        QMetaObject::invokeMethod(mdl, "get", Q_RETURN_ARG(QVariantMap, entry),
                                  Q_ARG(int, row));
        if (entry.contains(QStringLiteral("thumbnailUrl"))) {
            modelHasThumbnailUrlField = true;
            break;
        }
    }

    // Assert: model layer provides thumbnailUrl
    EXPECT_TRUE(modelHasThumbnailUrlField)
        << "DirectoryModel::get() should include thumbnailUrl field";

    // But previewIcons() drops it — this is the bug.
    ASSERT_TRUE(waitUntil([&] { return presentation->previewIcons().size() >= 2; }));
    const auto icons = presentation->previewIcons();
    bool anyHasThumbnailUrl = false;
    for (const auto &iconVar : icons) {
        if (iconVar.toMap().contains(QStringLiteral("thumbnailUrl"))) {
            anyHasThumbnailUrl = true;
            break;
        }
    }
    EXPECT_FALSE(anyHasThumbnailUrl)
        << "On baseline code previewIcons() should NOT include thumbnailUrl — "
           "if it does, the bug may already be fixed (PMS 385831)";
}
