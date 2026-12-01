// SPDX-FileCopyrightText: 2022 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "textpreview.h"
#include "textbrowseredit.h"
#include "textcontextwidget.h"

#include <dfm-base/interfaces/fileinfo.h>

#include <DTextEncoding>

#include <QProcess>
#include <QUrl>
#include <QFileInfo>
#include <QDebug>
#include <QByteArray>
#include <climits>

using namespace std;
DFMBASE_USE_NAMESPACE
using namespace plugin_filepreview;
static constexpr int kReadTextSize { 1024 * 1024 * 5 };

TextPreview::TextPreview(QObject *parent)
    : AbstractBasePreview(parent)
{
    fmInfo() << "Text preview: TextPreview instance created";
}

TextPreview::~TextPreview()
{
    fmInfo() << "Text preview: TextPreview instance destroyed";
    if (textBrowser) {
        // Set parent to nullptr first to prevent recursive destruction issues
        textBrowser->setParent(nullptr);
        textBrowser->deleteLater();
        textBrowser = nullptr;
    }
}

bool TextPreview::setFileUrl(const QUrl &url)
{
    fmInfo() << "Text preview: setting file URL:" << url;

    if (selectUrl == url) {
        fmDebug() << "Text preview: URL unchanged, skipping:" << url;
        return true;
    }

    if (!url.isLocalFile()) {
        fmWarning() << "Text preview: URL is not a local file:" << url;
        return false;
    }

    const QString filePath = url.toLocalFile();
    if (!QFileInfo::exists(filePath)) {
        fmWarning() << "Text preview: file does not exist:" << filePath;
        return false;
    }

    selectUrl = url;

    device.open(filePath.toLocal8Bit().data(), ios::binary);

    if (!device.is_open()) {
        fmWarning() << "Text preview: failed to open file:" << filePath;
        return false;
    }

    if (!textBrowser) {
        fmDebug() << "Text preview: creating new TextContextWidget";
        textBrowser = new TextContextWidget;
    }

    titleStr = QFileInfo(filePath).fileName();

    long len = device.seekg(0, ios::end).tellg();
    // sysfs nodes report the page size via stat and /proc files fail
    // seek-to-end entirely; trust gcount() below, not the reported size.
    if (len < 0) {
        device.clear();   // clear the fail state left by the failed seek
        len = 0;
    }

    if (len > kReadTextSize) {
        fmDebug() << "Text preview: file size exceeds limit, truncating to:" << kReadTextSize << "bytes";
        len = kReadTextSize;
    }

    fmDebug() << "Text preview: reported file size:" << len << "bytes, will read up to:" << kReadTextSize << "bytes";

    const size_t bufSize = (len > 0) ? static_cast<size_t>(len) : static_cast<size_t>(kReadTextSize);
    char *buf = new char[bufSize];
    device.seekg(0, ios::beg).read(buf, static_cast<streamsize>(bufSize));
    // read() may fill less than requested; gcount() is the real byte count.
    const streamsize bytesRead = device.gcount();
    device.close();

    if (bytesRead <= 0) {
        fmWarning() << "Text preview: file is empty or cannot be read:" << filePath;
        delete[] buf;
        return false;
    }

    if (bytesRead > INT_MAX) {
        fmWarning() << "Text preview: file too large for preview:" << bytesRead;
        delete[] buf;
        return false;
    }

    QByteArray rawData(buf, static_cast<int>(bytesRead));

    // Step 1: if the raw bytes are already valid UTF-8, use them as-is.
    // This covers ASCII and real UTF-8 files without any conversion overhead.
    std::string strBuf;
    if (rawData.isValidUtf8()) {
        fmDebug() << "Text preview: raw data is valid UTF-8, using directly";
        strBuf = rawData.toStdString();
    } else {
        // Step 2: try GB18030 → UTF-8 first.
        // GB18030 is the national standard and GBK superset;
        // in UOS it covers the overwhelming majority of non-UTF-8 CJK text.
        // This avoids unreliable statistical encoding detection.
        QByteArray out;
        if (DTK_NAMESPACE::DCORE_NAMESPACE::DTextEncoding::convertTextEncoding(
                rawData, out, "utf-8", "gb18030")) {
            strBuf = out.toStdString();
            fmDebug() << "Text preview: GB18030 → UTF-8 conversion successful";
        } else {
            // Step 3: fall back to auto-detection for rare
            // non-GB18030 encodings (Big5, EUC-JP, KOI8-R, …).
            fmDebug() << "Text preview: GB18030 conversion failed, falling back to auto-detection";
            bool ok { false };
            QString fileEncoding = DTK_NAMESPACE::DCORE_NAMESPACE::DTextEncoding::detectFileEncoding(filePath, &ok);
            fmDebug() << "Text preview: detected file encoding:" << fileEncoding << "detection success:" << ok;

            strBuf = rawData.toStdString();
            if (ok && fileEncoding.toLower() != "utf-8") {
                fmDebug() << "Text preview: converting from" << fileEncoding << "to UTF-8";
                if (DTK_NAMESPACE::DCORE_NAMESPACE::DTextEncoding::convertTextEncoding(rawData, out, "utf-8")) {
                    strBuf = out.toStdString();
                    fmDebug() << "Text preview: encoding conversion successful";
                } else {
                    fmWarning() << "Text preview: encoding conversion failed, using original data";
                }
            }
        }
    }

    textBrowser->textBrowserEdit()->setFileData(strBuf);
    // Set syntax highlighting after setting file data
    textBrowser->textBrowserEdit()->setSyntaxDefinition(filePath);

    delete[] buf;
    buf = nullptr;

    fmInfo() << "Text preview: file loaded successfully:" << filePath << "title:" << titleStr;
    Q_EMIT titleChanged();

    return true;
}

QUrl TextPreview::fileUrl() const
{
    return selectUrl;
}

QWidget *TextPreview::contentWidget() const
{
    return textBrowser;
}

QString TextPreview::title() const
{
    return titleStr;
}

bool TextPreview::showStatusBarSeparator() const
{
    return false;
}
