// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdirrulebar.h"

#include "common/smartdirhelper.h"
#include "common/smartdirtextutils.h"
#include "query/smartdirindexadvisory.h"
#include "query/smartdirindexmonitor.h"
#include "query/smartdirpreviewregistry.h"
#include "query/smartdirquerycoordinator.h"
#include "query/smartdirtypeextensions.h"
#include "storage/smartdirstorage.h"

#include <dfm-base/dfm_event_defines.h>
#include <dfm-base/utils/indexclients/indexclientconstants.h>
#include <dfm-base/widgets/filemanagerwindowsmanager.h>

#include <dfm-framework/dpf.h>

#include <DDciIcon>
#include <DDciIconPalette>
#include <DLabel>
#include <DPalette>
#include <DSpinner>
#include <DToolButton>

#include <QAction>
#include <QDateTime>
#include <QEvent>
#include <QFontMetrics>
#include <QHash>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QPixmap>
#include <QResizeEvent>

DPSMARTDIR_USE_NAMESPACE
DWIDGET_USE_NAMESPACE

namespace dfmplugin_smartdirectory {

namespace {

constexpr int kRuleBarHeight { 40 };
constexpr int kTagHeight { 24 };
constexpr int kTagMaxWidth { 180 };
constexpr int kTagRadius { 6 };
constexpr int kTagLeftPadding { 4 };
constexpr int kTagRightPadding { 6 };
constexpr int kTagIconSize { 16 };
constexpr int kTagIconGap { 4 };
constexpr int kTagTextSlack { 2 };
constexpr int kTagSpacing { 4 };
constexpr int kTitleGap { 10 };
constexpr int kLeftMargin { 20 };
constexpr int kRightMargin { 12 };
constexpr int kControlSize { 24 };
constexpr int kControlSpacing { 12 };
constexpr int kControlIconSize { 16 };
constexpr int kAlertIconSize { 16 };
constexpr int kSpinnerSize { 16 };
constexpr int kMoreHorizontalPadding { 7 };
constexpr int kTagsRightGap { 20 };
constexpr int kRuleBarFontSize { 14 };

QString fallbackIconName(const QString &iconName)
{
    static const QHash<QString, QString> fallbacks {
        { QStringLiteral("smartdir-tag-keyword"), QStringLiteral("system-search-symbolic") },
        { QStringLiteral("smartdir-tag-file-type"), QStringLiteral("text-x-generic-symbolic") },
        { QStringLiteral("smartdir-tag-time"), QStringLiteral("appointment-new-symbolic") },
        { QStringLiteral("smartdir-tag-location"), QStringLiteral("folder-symbolic") },
        { QStringLiteral("smartdir-tag-size"), QStringLiteral("drive-harddisk-symbolic") }
    };
    return fallbacks.value(iconName);
}

QIcon actionIcon(const QString &iconName,
                 int iconSize,
                 std::initializer_list<const char *> fallbackThemeNames,
                 const QPalette &palette,
                 qreal devicePixelRatio)
{
    const DDciIcon dciIcon = DDciIcon::fromTheme(iconName);
    if (!dciIcon.isNull()) {
        const QColor background = palette.color(QPalette::Window);
        const QColor foreground = palette.color(QPalette::Text);
        const DDciIcon::Theme theme = background.lightness() < 128
                ? DDciIcon::Dark
                : DDciIcon::Light;
        const DDciIconPalette iconPalette(foreground, background);
        const QPixmap pixmap = dciIcon.pixmap(qMax<qreal>(1.0, devicePixelRatio),
                                              iconSize, theme, DDciIcon::Normal,
                                              iconPalette);
        if (!pixmap.isNull())
            return QIcon(pixmap);
    }

    for (const char *name : fallbackThemeNames) {
        const QIcon icon = QIcon::fromTheme(QString::fromLatin1(name));
        if (!icon.isNull())
            return icon;
    }
    return QIcon();
}

QColor blendColors(const QColor &foreground, const QColor &background, qreal alpha)
{
    return QColor::fromRgbF(foreground.redF() * alpha + background.redF() * (1.0 - alpha),
                            foreground.greenF() * alpha + background.greenF() * (1.0 - alpha),
                            foreground.blueF() * alpha + background.blueF() * (1.0 - alpha));
}

QColor chipBackgroundColor(const QPalette &palette)
{
    return blendColors(palette.color(QPalette::Text), palette.color(QPalette::Window),
                       20.0 / 255.0);
}

QColor tagIconColor(const QString &iconName, const QPalette &palette)
{
    Q_UNUSED(iconName)
    return blendColors(palette.color(QPalette::Text), chipBackgroundColor(palette), 0.75);
}

void paintChipBackground(QPainter *painter, const QRect &rect, const QPalette &palette,
                         bool hovered = false)
{
    QColor color = palette.color(QPalette::Text);
    color.setAlpha(hovered ? 32 : 20);
    painter->setPen(Qt::NoPen);
    painter->setBrush(color);
    painter->drawRoundedRect(rect, kTagRadius, kTagRadius);
}

void paintTagIcon(QPainter *painter, const QRect &rect, const QString &iconName,
                  const QColor &foreground, const QColor &background)
{
    const DDciIcon dciIcon = DDciIcon::fromTheme(iconName);
    if (!dciIcon.isNull()) {
        const DDciIcon::Theme theme = background.lightness() < 128
                ? DDciIcon::Dark
                : DDciIcon::Light;
        qreal devicePixelRatio = 1.0;
        if (painter->device())
            devicePixelRatio = qMax<qreal>(1.0, painter->device()->devicePixelRatioF());
        const DDciIconPalette iconPalette(foreground, background);
        dciIcon.paint(painter, rect, devicePixelRatio, theme, DDciIcon::Normal,
                      Qt::AlignCenter, iconPalette);
        return;
    }

    const QIcon fallback = QIcon::fromTheme(fallbackIconName(iconName));
    if (!fallback.isNull())
        fallback.paint(painter, rect, Qt::AlignCenter);
}

QIcon tagMenuIcon(const QString &iconName, const QPalette &palette, qreal devicePixelRatio)
{
    const QColor background = palette.color(QPalette::Window);
    const QColor foreground = tagIconColor(iconName, palette);
    QPixmap pixmap(QSize(kTagIconSize, kTagIconSize) * qMax<qreal>(1.0, devicePixelRatio));
    pixmap.setDevicePixelRatio(qMax<qreal>(1.0, devicePixelRatio));
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    paintTagIcon(&painter, QRect(0, 0, kTagIconSize, kTagIconSize), iconName,
                 foreground, background);
    painter.end();
    return QIcon(pixmap);
}

class RuleTagLabel final : public QLabel
{
public:
    RuleTagLabel(const QString &iconName, const QString &fullText, const QString &tooltip,
                 QWidget *parent = nullptr)
        : QLabel(parent)
        , tagIconName(iconName)
        , completeText(fullText)
    {
        setTextFormat(Qt::PlainText);
        setAutoFillBackground(false);
        setObjectName(QStringLiteral("smartDirRuleBarTag"));
        setFixedHeight(kTagHeight);
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        setToolTip(SmartDirTextUtils::boundedToolTip(tooltip));
        setAccessibleName(fullText);
        QFont font = this->font();
        font.setPixelSize(kRuleBarFontSize);
        setFont(font);
    }

    QSize sizeHint() const override
    {
        const int textWidth = fontMetrics().horizontalAdvance(completeText);
        // Leave a small slack so fractional DPI rounding in the layout cannot
        // shave a pixel off the paint rect and elide short labels like "PDF".
        const int width = kTagLeftPadding + kTagIconSize + kTagIconGap
                + textWidth + kTagRightPadding + kTagTextSlack;
        return QSize(qMin(kTagMaxWidth, width), kTagHeight);
    }

    QSize minimumSizeHint() const override
    {
        return sizeHint();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setFont(font());
        paintChipBackground(&painter, rect(), palette());

        const QColor background = chipBackgroundColor(palette());
        const QColor foreground = tagIconColor(tagIconName, palette());
        const QRect iconRect(kTagLeftPadding, (height() - kTagIconSize) / 2,
                             kTagIconSize, kTagIconSize);
        paintTagIcon(&painter, iconRect, tagIconName, foreground, background);

        const int textX = kTagLeftPadding + kTagIconSize + kTagIconGap;
        const int textWidth = qMax(0, width() - textX - kTagRightPadding);
        const QRect textRect(textX, 0, textWidth, height());
        const QFontMetrics metrics(font());
        const QString text = metrics.elidedText(completeText, Qt::ElideRight, textWidth);
        painter.setPen(palette().color(QPalette::Text));
        painter.drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, text);
    }

private:
    QString tagIconName;
    QString completeText;
};

// The ellipsis overflow control is the only interactive element in the tag
// flow, so it stays a button while carrying the same capsule surface as tags.
class RuleMoreButton final : public DToolButton
{
public:
    explicit RuleMoreButton(QWidget *parent = nullptr)
        : DToolButton(parent)
    {
        setAutoRaise(true);
        setToolButtonStyle(Qt::ToolButtonTextOnly);
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover, true);
        setObjectName(QStringLiteral("smartDirRuleBarMore"));
        setFixedHeight(kTagHeight);
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        QFont font = this->font();
        font.setPixelSize(kRuleBarFontSize);
        setFont(font);
    }

    QSize sizeHint() const override
    {
        return QSize(fontMetrics().horizontalAdvance(text()) + kMoreHorizontalPadding * 2,
                     kTagHeight);
    }

    QSize minimumSizeHint() const override
    {
        return sizeHint();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setFont(font());
        paintChipBackground(&painter, rect(), palette(), underMouse());
        painter.setPen(palette().color(QPalette::Text));
        painter.drawText(rect(), Qt::AlignCenter, text());
    }
};

}   // namespace

SmartDirRuleBar::SmartDirRuleBar(QWidget *parent)
    : QWidget(parent)
{
    setFixedHeight(kRuleBarHeight);

    mainLayout = new QHBoxLayout(this);
    mainLayout->setContentsMargins(kLeftMargin, 0, kRightMargin, 0);
    mainLayout->setSpacing(0);

    titleLabel = new DLabel(tr("Classification conditions") + QStringLiteral(":"), this);
    titleLabel->setObjectName(QStringLiteral("smartDirRuleBarTitle"));
    titleLabel->setForegroundRole(DPalette::TextTitle);
    titleLabel->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
    QFont titleFont = titleLabel->font();
    titleFont.setPixelSize(kRuleBarFontSize);
    titleLabel->setFont(titleFont);
    mainLayout->addWidget(titleLabel, 0, Qt::AlignVCenter);
    mainLayout->addSpacing(kTitleGap);

    tagsLayout = new QHBoxLayout;
    tagsLayout->setContentsMargins(0, 0, 0, 0);
    tagsLayout->setSpacing(kTagSpacing);
    mainLayout->addLayout(tagsLayout);
    mainLayout->addStretch(1);

    moreButton = new RuleMoreButton(this);
    moreButton->setToolTip(tr("Show all conditions"));
    moreButton->setAccessibleName(tr("Show all conditions"));
    moreButton->hide();
    connect(moreButton, &DToolButton::clicked, this, &SmartDirRuleBar::showMoreMenu);

    alertButton = new DToolButton(this);
    alertButton->setObjectName(QStringLiteral("smartDirRuleBarAlert"));
    alertButton->setAutoRaise(true);
    alertButton->setIconSize(QSize(kAlertIconSize, kAlertIconSize));
    alertButton->setFixedSize(kControlSize, kControlSize);
    alertButton->setToolTip(tr("Some search targets or locations are unavailable"));
    alertButton->setAccessibleName(tr("Search warning"));
    alertButton->hide();
    connect(alertButton, &DToolButton::clicked, this, &SmartDirRuleBar::openSearchSettings);

    refreshButton = new DToolButton(this);
    refreshButton->setObjectName(QStringLiteral("smartDirRuleBarRefresh"));
    refreshButton->setAutoRaise(true);
    refreshButton->setIconSize(QSize(kControlIconSize, kControlIconSize));
    refreshButton->setFixedSize(kControlSize, kControlSize);
    refreshButton->setToolTip(tr("Refresh"));
    refreshButton->setAccessibleName(tr("Refresh"));
    connect(refreshButton, &DToolButton::clicked, this, &SmartDirRuleBar::refresh);

    editButton = new DToolButton(this);
    editButton->setObjectName(QStringLiteral("smartDirRuleBarEdit"));
    editButton->setAutoRaise(true);
    editButton->setIconSize(QSize(kControlIconSize, kControlIconSize));
    editButton->setFixedSize(kControlSize, kControlSize);
    editButton->setToolTip(tr("Edit rule"));
    editButton->setAccessibleName(tr("Edit rule"));
    editButton->hide();
    connect(editButton, &DToolButton::clicked, this, &SmartDirRuleBar::editRule);

    updateActionIcons();

    auto *controlsLayout = new QHBoxLayout;
    controlsLayout->setContentsMargins(0, 0, 0, 0);
    controlsLayout->setSpacing(kControlSpacing);
    controlsLayout->addWidget(alertButton);
    controlsLayout->addWidget(editButton);
    controlsLayout->addWidget(refreshButton);
    mainLayout->addLayout(controlsLayout);

    spinner = new DSpinner(refreshButton);
    spinner->setFixedSize(kSpinnerSize, kSpinnerSize);
    spinner->move((kControlSize - kSpinnerSize) / 2,
                  (kControlSize - kSpinnerSize) / 2);
    spinner->hide();

    connect(SmartDirQueryCoordinator::instance(), &SmartDirQueryCoordinator::stateChanged,
            this, [this](const SmartDirQueryState &state) {
                if (state.url == currentUrl)
                    applyState(state);
            });
    connect(SmartDirIndexMonitor::instance(), &SmartDirIndexMonitor::changed,
            this, [this]() {
                updateAlert();
                relayoutTags();
            });
}

bool SmartDirRuleBar::showForUrl(QWidget *widget, const QUrl &url)
{
    auto bar = qobject_cast<SmartDirRuleBar *>(widget);
    if (!bar)
        return false;

    bar->setUrl(url);
    return true;
}

void SmartDirRuleBar::setUrl(const QUrl &url)
{
    currentUrl = url;
    ruleId = SmartDirHelper::ruleId(url);
    previewMode = SmartDirHelper::isPreviewUrl(url);

    if (previewMode) {
        // Preview reads the draft rule from the editor registry. It keeps the
        // condition tags but never offers refresh/edit controls (guide 4.4).
        userRule = false;
        editButton->setVisible(false);
        refreshButton->setVisible(false);
        alertButton->hide();
        SmartDirDefinition preview;
        if (SmartDirPreviewRegistry::instance()->definition(url, &preview))
            rebuildTags(preview);
        else
            rebuildTags(SmartDirDefinition {});
        return;
    }

    const SmartDirDefinition *definition = SmartDirStorage::instance()->definition(ruleId);
    userRule = definition && definition->kind == SmartDirKind::User;
    editButton->setVisible(userRule);
    refreshButton->setVisible(true);

    if (!definition) {
        alertButton->hide();
        refreshButton->setEnabled(true);
        rebuildTags(SmartDirDefinition {});
        return;
    }

    rebuildTags(*definition);

    const SmartDirQueryState state = SmartDirQueryCoordinator::instance()->stateFor(url);
    if (state.url.isValid() && state.generation > 0)
        applyState(state);
    else {
        updateAlert();
        refreshButton->setEnabled(true);
    }
}

void SmartDirRuleBar::rebuildTags(const SmartDirDefinition &definition)
{
    for (QWidget *label : tagLabels) {
        label->hide();
        label->deleteLater();
    }
    tagLabels.clear();
    tags.clear();

    while (QLayoutItem *item = tagsLayout->takeAt(0))
        delete item;

    tags = SmartDirRuleTagBuilder::build(
            definition, QDateTime::currentDateTime(),
            [](const QString &type) {
                return SmartDirTypeExtensions::extensionsFor(type);
            });

    for (const SmartDirRuleTag &tag : tags) {
        auto *label = new RuleTagLabel(tag.iconName, tag.text, tag.tooltip, this);
        tagLabels.append(label);
    }

    relayoutTags();
}

void SmartDirRuleBar::relayoutTags()
{
    while (QLayoutItem *item = tagsLayout->takeAt(0))
        delete item;

    for (QWidget *label : tagLabels)
        label->hide();
    moreButton->hide();

    const QMargins margins = mainLayout->contentsMargins();
    const int titleWidth = titleLabel && !titleLabel->isHidden()
            ? titleLabel->sizeHint().width() + kTitleGap
            : 0;

    int rightWidth = 0;
    int visibleControls = 0;
    for (DToolButton *control : { alertButton, refreshButton, editButton }) {
        if (!control || control->isHidden())
            continue;
        rightWidth += kControlSize;
        ++visibleControls;
    }
    if (visibleControls > 1)
        rightWidth += kControlSpacing * (visibleControls - 1);

    const int available = qMax(0, width() - margins.left() - margins.right()
                                      - titleWidth - rightWidth - kTagsRightGap);

    int totalTagsWidth = 0;
    for (int index = 0; index < tagLabels.size(); ++index) {
        if (index > 0)
            totalTagsWidth += kTagSpacing;
        totalTagsWidth += tagLabels.at(index)->sizeHint().width();
    }

    if (totalTagsWidth <= available) {
        hiddenTags.clear();
        for (QWidget *label : tagLabels) {
            tagsLayout->addWidget(label);
            label->show();
        }
        return;
    }

    moreButton->setText(QStringLiteral("…"));
    const int budget = qMax(0, available - static_cast<QWidget *>(moreButton)->sizeHint().width()
                                      - kTagSpacing);

    int used = 0;
    int visibleCount = 0;
    for (QWidget *label : tagLabels) {
        const int labelWidth = label->sizeHint().width();
        const int nextUsed = used + (visibleCount > 0 ? kTagSpacing : 0) + labelWidth;
        if (nextUsed > budget)
            break;

        tagsLayout->addWidget(label);
        label->show();
        used = nextUsed;
        ++visibleCount;
    }

    const int hiddenCount = tagLabels.size() - visibleCount;
    hiddenTags = hiddenCount > 0 ? tags.mid(visibleCount) : QList<SmartDirRuleTag> {};
    if (hiddenCount > 0) {
        QStringList hiddenTips;
        for (const SmartDirRuleTag &tag : hiddenTags)
            hiddenTips.append(tag.tooltip.isEmpty() ? tag.text : tag.tooltip);
        moreButton->setToolTip(SmartDirTextUtils::boundedToolTip(
                hiddenTips.join(QLatin1Char('\n'))));
        moreButton->setAccessibleName(tr("Show hidden conditions"));
        tagsLayout->addWidget(moreButton);
        moreButton->show();
    }
}

void SmartDirRuleBar::applyState(const SmartDirQueryState &state)
{
    lastState = state;

    if (previewMode) {
        // Re-read the draft so the tags follow condition edits; the preview
        // has no refresh/alert controls in the rule bar.
        SmartDirDefinition preview;
        if (SmartDirPreviewRegistry::instance()->definition(currentUrl, &preview))
            rebuildTags(preview);
        else
            relayoutTags();
        return;
    }

    if (state.status == SmartDirQueryStatus::Querying) {
        querying = true;
        refreshButton->setEnabled(false);
        refreshButton->setIcon(QIcon());
        spinner->show();
        spinner->start();
        updateAlert();
        relayoutTags();
        return;
    }

    querying = false;
    refreshButton->setEnabled(true);
    updateActionIcons();
    spinner->stop();
    spinner->hide();

    updateAlert();
    relayoutTags();
}

void SmartDirRuleBar::updateAlert()
{
    if (previewMode || ruleId.isEmpty()) {
        alertButton->hide();
        return;
    }

    const SmartDirDefinition *definition = SmartDirStorage::instance()->definition(ruleId);
    if (!definition) {
        alertButton->hide();
        return;
    }

    const SmartDirIndexEvaluation evaluation =
            SmartDirIndexAdvisory::evaluateForDefinition(*definition, false);

    QStringList lines;
    for (const SmartDirIndexIssue &issue : evaluation.advisory.issues)
        lines.append(issue.text);

    QStringList roots;
    const auto addRoot = [&roots](const QString &root) {
        if (!root.isEmpty() && !roots.contains(root))
            roots.append(root);
    };
    for (const QString &root : evaluation.roots.invalidRoots)
        addRoot(root);
    for (const QString &root : lastState.degradedRoots)
        addRoot(root);
    for (const QString &root : roots)
        lines.append(tr("Unavailable location: %1").arg(root));

    const bool hardStopError = lastState.errorString == QLatin1String("file-index-disabled")
            || lastState.errorString == QLatin1String("file-index-failed");
    if (!hardStopError && evaluation.advisory.issues.isEmpty()) {
        for (const QString &target : lastState.degradedTargets)
            lines.append(tr("Unavailable target: %1").arg(target));
    }

    const bool hasAlert = !evaluation.advisory.issues.isEmpty()
            || !roots.isEmpty()
            || (!hardStopError
                && (!lastState.degradedTargets.isEmpty()
                    || lastState.status == SmartDirQueryStatus::Failed));
    if (!hasAlert) {
        alertButton->hide();
        return;
    }
    if (lines.isEmpty())
        lines.append(tr("Search is unavailable"));
    lines.append(tr("(Click to open search settings)"));

    alertButton->setToolTip(SmartDirTextUtils::boundedToolTip(
            lines.join(QLatin1Char('\n'))));
    alertButton->show();
}

void SmartDirRuleBar::showMoreMenu()
{
    if (hiddenTags.isEmpty())
        return;

    QMenu menu(this);
    menu.setToolTipsVisible(true);

    // The ellipsis only stands for the tags that did not fit on the bar; the
    // popup must not repeat the tags that are already visible.
    for (const SmartDirRuleTag &tag : hiddenTags) {
        const QIcon icon = tagMenuIcon(tag.iconName, palette(), devicePixelRatioF());
        QAction *action = menu.addAction(icon, SmartDirTextUtils::elidedMenuText(tag.text));
        action->setToolTip(SmartDirTextUtils::boundedToolTip(tag.tooltip));
        action->setEnabled(false);
    }

    menu.exec(moreButton->mapToGlobal(QPoint(0, moreButton->height())));
}

void SmartDirRuleBar::editRule()
{
    const quint64 winId = FMWindowsIns.findWindowId(this);
    if (winId == 0 || ruleId.isEmpty())
        return;

    dpfSignalDispatcher->publish("dfmplugin_smartdirectory",
                                 "signal_EditSmartDirRequested", winId, ruleId);
}

void SmartDirRuleBar::openSearchSettings()
{
    const quint64 winId = FMWindowsIns.findWindowId(this);
    if (winId == 0)
        return;
    dpfSignalDispatcher->publish(DFMBASE_NAMESPACE::GlobalEventType::kShowSettingDialog,
                                 winId,
                                 QString::fromLatin1(DFMBASE_NAMESPACE::IndexClientConfig::kSearchSettingGroup));
}

void SmartDirRuleBar::refresh()
{
    if (querying || currentUrl.isEmpty())
        return;

    QList<QUrl> urls { currentUrl };
    dpfSlotChannel->push("dfmplugin_workspace", "slot_RefreshDir", urls);
}

void SmartDirRuleBar::updateActionIcons()
{
    const QPalette currentPalette = palette();
    const qreal devicePixelRatio = devicePixelRatioF();
    alertButton->setIcon(actionIcon(QStringLiteral("smartdir-warning"), kAlertIconSize,
                                    { "dialog-warning-symbolic" }, currentPalette,
                                    devicePixelRatio));
    refreshButton->setIcon(actionIcon(QStringLiteral("smartdir-refresh"), kControlIconSize,
                                      { "view-refresh", "view-refresh-symbolic" }, currentPalette,
                                      devicePixelRatio));
    editButton->setIcon(actionIcon(QStringLiteral("smartdir-edit"), kControlIconSize,
                                   { "edit", "document-edit-symbolic" }, currentPalette,
                                   devicePixelRatio));
}

void SmartDirRuleBar::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    relayoutTags();
}

void SmartDirRuleBar::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::PaletteChange) {
        if (!querying)
            updateActionIcons();
        update();
        relayoutTags();
    }
}

}  // namespace dfmplugin_smartdirectory