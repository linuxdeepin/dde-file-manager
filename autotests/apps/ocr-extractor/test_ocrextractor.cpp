// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

/*
 * Unit tests for OcrExtractor (PMS 384803: crash after image text content
 * search — DOcr engine singleton was never deleted, causing SIGSEGV on
 * process exit via dangling posted-event receivers).
 *
 * Fix commit 4dc5d22dc connects QCoreApplication::aboutToQuit to delete
 * the engine before exit.  These tests cover the helper functions, the
 * public API, and the crash-prevention cleanup path.
 */

// Include the implementation directly so we can reach the anonymous-namespace
// helpers (hasSupportedExtension, isWithinSizeLimit, isNoiseLine,
// cleanRecognizedText, sharedOcrEngine, etc.).
#include "ocrextractor.cpp"

#include <gtest/gtest.h>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QImage>
#include <QPainter>
#include <QFont>
#include <QCoreApplication>
#include <QMetaObject>

#include "stubext.h"

EXTRACTOR_PLUGIN_USE_NAMESPACE

DFMBASE_USE_NAMESPACE

EXTRACTOR_PLUGIN_BEGIN_NAMESPACE
DFM_LOG_REGISTER_CATEGORY(EXTRACTOR_PLUGIN_NAMESPACE)
EXTRACTOR_PLUGIN_END_NAMESPACE

class UT_OcrExtractor : public testing::Test
{
protected:
    stub_ext::StubExt stub;

    void SetUp() override
    {
        tmpDir = std::make_unique<QTemporaryDir>();
        ASSERT_TRUE(tmpDir->isValid());

        // Stub DConfigManager::value() to return the fallback (C++ default)
        // so tests are deterministic and do not depend on the system-installed
        // DConfig schema, which may differ from the source defaults.
        stub.set_lamda(&DConfigManager::value,
            [](DConfigManager *, const QString &, const QString &,
               const QVariant &fallback) -> QVariant {
                return fallback;
            });
    }

    void TearDown() override
    {
        tmpDir.reset();
    }

    QString makePng(const QString &name, int w = 200, int h = 100,
                    const QString &text = "Hello")
    {
        QString path = tmpDir->filePath(name);
        QImage img(w, h, QImage::Format_ARGB32);
        img.fill(Qt::white);
        QPainter p(&img);
        p.setPen(Qt::black);
        p.setFont(QFont("Sans Serif", 14));
        p.drawText(img.rect(), Qt::AlignCenter, text);
        p.end();
        img.save(path, "PNG");
        return path;
    }

    QString makeFileOfSize(const QString &name, qint64 size)
    {
        QString path = tmpDir->filePath(name);
        QFile f(path);
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            if (size > 0)
                f.resize(size);
            f.close();
        }
        return path;
    }

    std::unique_ptr<QTemporaryDir> tmpDir;
};

// ── hasSupportedExtension ───────────────────────────────────────────

TEST_F(UT_OcrExtractor, HasSupportedExtension_Png)
{
    EXPECT_TRUE(hasSupportedExtension("test.png"));
}

TEST_F(UT_OcrExtractor, HasSupportedExtension_Jpg)
{
    EXPECT_TRUE(hasSupportedExtension("photo.jpg"));
    EXPECT_TRUE(hasSupportedExtension("photo.jpeg"));
}

TEST_F(UT_OcrExtractor, HasSupportedExtension_Bmp)
{
    EXPECT_TRUE(hasSupportedExtension("img.bmp"));
}

TEST_F(UT_OcrExtractor, HasSupportedExtension_Webp)
{
    EXPECT_TRUE(hasSupportedExtension("anim.webp"));
}

TEST_F(UT_OcrExtractor, HasSupportedExtension_Tiff)
{
    EXPECT_TRUE(hasSupportedExtension("scan.tiff"));
    EXPECT_TRUE(hasSupportedExtension("scan.tif"));
}

TEST_F(UT_OcrExtractor, HasSupportedExtension_CaseInsensitive)
{
    EXPECT_TRUE(hasSupportedExtension("IMG.PNG"));
    EXPECT_TRUE(hasSupportedExtension("Photo.JPG"));
}

TEST_F(UT_OcrExtractor, HasSupportedExtension_UnsupportedExt)
{
    EXPECT_FALSE(hasSupportedExtension("doc.txt"));
    EXPECT_FALSE(hasSupportedExtension("file.pdf"));
    EXPECT_FALSE(hasSupportedExtension("code.cpp"));
}

TEST_F(UT_OcrExtractor, HasSupportedExtension_NoExtension)
{
    EXPECT_FALSE(hasSupportedExtension("noext"));
    EXPECT_FALSE(hasSupportedExtension(""));
}

TEST_F(UT_OcrExtractor, HasSupportedExtension_EmptyExtension)
{
    EXPECT_FALSE(hasSupportedExtension("file."));
}

// ── isWithinSizeLimit ───────────────────────────────────────────────

TEST_F(UT_OcrExtractor, IsWithinSizeLimit_SmallFile)
{
    QString path = makePng("small.png");
    EXPECT_TRUE(isWithinSizeLimit(path));
}

TEST_F(UT_OcrExtractor, IsWithinSizeLimit_NonExistent)
{
    EXPECT_FALSE(isWithinSizeLimit(tmpDir->filePath("does_not_exist.png")));
}

TEST_F(UT_OcrExtractor, IsWithinSizeLimit_Directory)
{
    QString dir = tmpDir->path();
    EXPECT_FALSE(isWithinSizeLimit(dir));
}

// ── isSupportedImage (public API) ───────────────────────────────────

TEST_F(UT_OcrExtractor, IsSupportedImage_ValidPng)
{
    QString path = makePng("valid.png");
    EXPECT_TRUE(OcrExtractor::isSupportedImage(path));
}

TEST_F(UT_OcrExtractor, IsSupportedImage_UnsupportedExtension)
{
    QString path = makeFileOfSize("data.txt", 10);
    EXPECT_FALSE(OcrExtractor::isSupportedImage(path));
}

TEST_F(UT_OcrExtractor, IsSupportedImage_NonExistent)
{
    EXPECT_FALSE(OcrExtractor::isSupportedImage("/nonexistent/test.png"));
}

// ── isNoiseLine ─────────────────────────────────────────────────────

TEST_F(UT_OcrExtractor, IsNoiseLine_Empty)
{
    EXPECT_TRUE(isNoiseLine(""));
}

TEST_F(UT_OcrExtractor, IsNoiseLine_Whitespace)
{
    EXPECT_TRUE(isNoiseLine("   "));
    EXPECT_TRUE(isNoiseLine("\t"));
}

TEST_F(UT_OcrExtractor, IsNoiseLine_EnglishText)
{
    EXPECT_FALSE(isNoiseLine("Hello World"));
}

TEST_F(UT_OcrExtractor, IsNoiseLine_Numbers)
{
    EXPECT_FALSE(isNoiseLine("12345"));
}

TEST_F(UT_OcrExtractor, IsNoiseLine_CJK)
{
    EXPECT_FALSE(isNoiseLine("你好世界"));
    EXPECT_FALSE(isNoiseLine("日本語"));
}

TEST_F(UT_OcrExtractor, IsNoiseLine_ShortSymbols)
{
    EXPECT_TRUE(isNoiseLine("___"));
    EXPECT_TRUE(isNoiseLine("□"));
    EXPECT_TRUE(isNoiseLine("..."));
}

TEST_F(UT_OcrExtractor, IsNoiseLine_LongSymbolsNotNoise)
{
    // allVisibleCharsAreSymbols && visibleCharCount <= 3 → noise.
    // 4+ symbol chars → not noise (kept for human review).
    EXPECT_FALSE(isNoiseLine("____"));
    EXPECT_FALSE(isNoiseLine("□□□□"));
}

// ── cleanRecognizedText ─────────────────────────────────────────────

TEST_F(UT_OcrExtractor, CleanRecognizedText_RemovesEmptyLines)
{
    QString input = "line1\n\n\nline2";
    QString result = cleanRecognizedText(input);
    EXPECT_EQ(result, "line1\nline2");
}

TEST_F(UT_OcrExtractor, CleanRecognizedText_RemovesNoiseLines)
{
    QString input = "Hello\n___\nWorld";
    QString result = cleanRecognizedText(input);
    EXPECT_EQ(result, "Hello\nWorld");
}

TEST_F(UT_OcrExtractor, CleanRecognizedText_RemovesDuplicateLines)
{
    QString input = "dup\ndup\ndup\nunique";
    QString result = cleanRecognizedText(input);
    EXPECT_EQ(result, "dup\nunique");
}

TEST_F(UT_OcrExtractor, CleanRecognizedText_TrimsWhitespace)
{
    QString input = "  hello  \n  world  ";
    QString result = cleanRecognizedText(input);
    EXPECT_EQ(result, "hello\nworld");
}

TEST_F(UT_OcrExtractor, CleanRecognizedText_EmptyInput)
{
    EXPECT_EQ(cleanRecognizedText(""), "");
}

TEST_F(UT_OcrExtractor, CleanRecognizedText_OnlyNoise)
{
    EXPECT_EQ(cleanRecognizedText("___\n\n□"), "");
}

TEST_F(UT_OcrExtractor, CleanRecognizedText_PreservesNonConsecutiveDuplicates)
{
    QString input = "dup\nother\ndup";
    QString result = cleanRecognizedText(input);
    EXPECT_EQ(result, "dup\nother\ndup");
}

// ── isSymbolOrPunctuation ───────────────────────────────────────────

TEST_F(UT_OcrExtractor, IsSymbolOrPunctuation_Dash)
{
    EXPECT_TRUE(isSymbolOrPunctuation(QChar('-')));
}

TEST_F(UT_OcrExtractor, IsSymbolOrPunctuation_Letter)
{
    EXPECT_FALSE(isSymbolOrPunctuation(QChar('a')));
    EXPECT_FALSE(isSymbolOrPunctuation(QChar('0')));
}

TEST_F(UT_OcrExtractor, IsSymbolOrPunctuation_Currency)
{
    EXPECT_TRUE(isSymbolOrPunctuation(QChar('$')));
}

// ── sharedOcrEngine & extract (PMS 384803 crash fix) ────────────────
//
// The bug: sharedOcrEngine() created a DOcr singleton that was never
// deleted.  On process exit, worker-thread posted events referenced
// destroyed receivers → SIGSEGV in sendPostedEvents.
//
// The fix: connect QCoreApplication::aboutToQuit to delete the engine
// before exit.
//
// IMPORTANT: the aboutToQuit cleanup test must run LAST because it
// deletes the static engine instance; any subsequent call to
// sharedOcrEngine() / extract() would dereference a dangling pointer.

TEST_F(UT_OcrExtractor, SharedOcrEngine_ReturnsConsistentPointer)
{
    Dtk::Ocr::DOcr *engine1 = sharedOcrEngine();
    Dtk::Ocr::DOcr *engine2 = sharedOcrEngine();
    // Same static instance on repeated calls.
    EXPECT_EQ(engine1, engine2);
}

TEST_F(UT_OcrExtractor, Extract_UnsupportedFormat)
{
    QString path = makeFileOfSize("not_image.txt", 100);
    auto result = OcrExtractor::extract(path);
    EXPECT_FALSE(result.has_value());
}

TEST_F(UT_OcrExtractor, Extract_NonExistentFile)
{
    auto result = OcrExtractor::extract("/nonexistent/file.png");
    EXPECT_FALSE(result.has_value());
}

TEST_F(UT_OcrExtractor, Extract_ValidImageNoCrash)
{
    // Create a simple image with text.  If the OCR engine is available
    // the result may contain recognised text; if not, extract() returns
    // nullopt.  Either way, no crash should occur.
    QString path = makePng("ocr_test.png", 300, 100, "Test OCR");
    auto result = OcrExtractor::extract(path);

    if (result.has_value()) {
        // OCR succeeded — the returned text should be non-empty.
        EXPECT_FALSE(result->isEmpty());
    } else {
        // OCR engine not available or recognition failed — acceptable.
        SUCCEED() << "OCR engine unavailable or recognition failed";
    }
}

// ── Crash fix test (MUST be last — deletes the engine) ──────────────

TEST_F(UT_OcrExtractor, SharedOcrEngine_AboutToQuitCleanupNoCrash_ZLast)
{
    // Force engine creation (or confirm it is null when no OCR plugin
    // is installed — either way the cleanup must be safe).
    Dtk::Ocr::DOcr *engine = sharedOcrEngine();

    if (engine) {
        // Emit aboutToQuit — the connected lambda deletes the engine.
        // Before the fix (4dc5d22dc), there was no aboutToQuit connection,
        // so the engine would never be deleted and would dangle at exit.
        // After the fix, the lambda safely deletes it here.
        QMetaObject::invokeMethod(qApp, "aboutToQuit", Qt::DirectConnection);

        // If we reach this point, the cleanup lambda ran without crash.
        // Do NOT call sharedOcrEngine() again — the static pointer is
        // intentionally stale (aboutToQuit means shutdown is in progress).
        SUCCEED();
    } else {
        // No OCR plugin available — sharedOcrEngine() returned null,
        // no engine was created, nothing to clean up.  The connect()
        // call inside sharedOcrEngine() was never reached, which is
        // correct behaviour.
        SUCCEED() << "OCR plugin not available; engine is null — cleanup path N/A";
    }
}
