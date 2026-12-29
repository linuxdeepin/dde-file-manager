// SPDX-FileCopyrightText: 2021 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef FILEVIEW_H
#define FILEVIEW_H

#include "dfmplugin_workspace_global.h"
#include <dfm-base/interfaces/abstractbaseview.h>
#include <dfm-base/dfm_global_defines.h>
#include <dfm-base/base/application/application.h>

#include <DListView>
#include <QDir>
#include <QStringList>

DWIDGET_USE_NAMESPACE
namespace dfmplugin_workspace {

class SelectHelper;
class DragDropHelper;
class ViewDrawHelper;
class FileViewMenuHelper;
class FileViewHelper;
class FileViewItem;
class FileViewModel;
class FileViewPrivate;
class BaseItemDelegate;
class ViewGeometryHelper;
class StickyGroupHeaderHelper;
class FileView final : public DListView, public DFMBASE_NAMESPACE::AbstractBaseView
{
    Q_OBJECT
    friend class SelectHelper;
    friend class DragDropHelper;
    friend class ViewDrawHelper;
    friend class FileViewMenuHelper;
    friend class ShortcutHelper;
    friend class FileViewPrivate;
    friend class FileViewHelper;
    friend class ViewAnimationHelper;
    friend class ViewGeometryHelper;
    friend class StickyGroupHeaderHelper;
    friend class IconItemDelegate;
    friend class ListItemDelegate;

    QScopedPointer<FileViewPrivate> d;

    using RangeIndex = std::pair<int, int>;
    using RangeIndexList = QList<RangeIndex>;

public:
    enum class ClickedAction : uint8_t {
        kClicked = 0,
        kDoubleClicked,
    };

    explicit FileView(const QUrl &url, QWidget *parent = nullptr);
    ~FileView() override;

    QWidget *widget() const override;
    QWidget *contentWidget() const override;
    bool setRootUrl(const QUrl &url) override;
    QUrl rootUrl() const override;
    ViewState viewState() const override;
    QList<QAction *> toolBarActionList() const override;
    QList<QUrl> selectedUrlList() const override;
    void refresh() override;
    void refreshEmptyTip();
    void doItemsLayout() override;
    void reset() override;

    void setViewMode(DFMBASE_NAMESPACE::Global::ViewMode mode);
    DFMBASE_NAMESPACE::Global::ViewMode currentViewMode() const;
    void setDelegate(DFMBASE_NAMESPACE::Global::ViewMode mode, BaseItemDelegate *view);
    FileViewModel *model() const;
    void setModel(QAbstractItemModel *model) override;
    void stopWork(const QUrl &newUrl);

    void dataChanged(const QModelIndex &topLeft, const QModelIndex &bottomRight,
                     const QVector<int> &roles = QVector<int>()) override;
    QModelIndex indexAt(const QPoint &pos) const override;
    virtual QRect visualRect(const QModelIndex &index) const override;
    void scrollTo(const QModelIndex &index, ScrollHint hint = EnsureVisible) override;
    void setIconSize(const QSize &size);
    int horizontalOffset() const override;
    int verticalOffset() const override;

    const QList<DFMGLOBAL_NAMESPACE::ItemRoles> &getColumnRoles() const;
    int getColumnWidth(const int &column) const;
    int getHeaderViewWidth() const;
    bool isSelected(const QModelIndex &index) const;
    int selectedIndexCount() const;
    bool selectFiles(const QList<QUrl> &files) const;
    void setSelectionMode(const SelectionMode mode);
    void reverseSelect() const;
    void setEnabledSelectionModes(const QList<SelectionMode> &modes);
    void setSort(const DFMGLOBAL_NAMESPACE::ItemRoles role, const Qt::SortOrder order);
    void setGroup(const QString &strategyName, const Qt::SortOrder order = Qt::AscendingOrder);
    GroupingState groupingState() const;

    void setViewSelectState(bool isSelect);

    void setFilterData(const QUrl &url, const QVariant &data);
    QVariant filterData(const QUrl &url) const;
    void setFilterCallback(const QUrl &url, const FileViewFilterCallback callback);

    void setAlwaysOpenInCurrentWindow(bool openInCurrentWindow);

    BaseItemDelegate *itemDelegate() const;
    int itemCountForRow() const;
    int rowCount() const;
    // Icon-mode column count (cached from updateHorizontalOffset).
    int iconModeColumnCount(int itemWidth = 0) const;

    inline int indexOfRow(const QModelIndex &index) const
    {
        return index.row() / itemCountForRow();
    }

    QModelIndex currentPressIndex() const;

    bool isDropTarget(const QModelIndex &index) const;

    QRectF itemRect(const QUrl &url, const DFMGLOBAL_NAMESPACE::ItemRoles role) const;
    /*!
     * \brief The icon cell of the item at \a url as painted by the delegate
     *
     * Viewport coordinates. Replicates the paint geometry of the current view
     * mode: grouped icon mode strips the virtual margins, list/tree views
     * follow the paint proxies (first-row padding, vertical centering, tree
     * indent).
     */
    QRect iconRect(const QUrl &url) const;

    bool isVerticalScrollBarSliderDragging() const;
    void updateViewportContentsMargins(const QSize &itemSize);
    bool indexInRect(const QRect &actualRect, const QModelIndex &index) const;
    QList<QUrl> selectedTreeViewUrlList() const;
    void selectedTreeViewUrlList(QList<QUrl> &selectedUrls, QList<QUrl> &treeSelectedUrls) const;

    QRect calcVisualRect(int widgetWidth, int index) const;
    void aboutToChangeWidth(int deltaWidth);

    using DListView::edit;
    using DListView::updateGeometries;
    using DListView::viewportMargins;

public slots:
    void onHeaderViewMousePressed();
    void onHeaderViewMouseReleased();
    void onHeaderSectionResized(int logicalIndex, int oldSize, int newSize);
    void onHeaderSectionMoved(int logicalIndex, int oldVisualIndex, int newVisualIndex);
    void onHeaderHiddenChanged(const QString &roleName, const bool isHidden);
    void onSortIndicatorChanged(int logicalIndex, Qt::SortOrder order);
    void onSectionHandleDoubleClicked(int logicalIndex);
    void onClicked(const QModelIndex &index);
    void onDoubleClicked(const QModelIndex &index);
    void onScalingValueChanged(const int value);
    void viewModeChanged(quint64 windowId, int viewMode);
    void onRowCountChanged();
    void trashStateChanged();
    void onHeaderViewSectionChanged(const QUrl &url);
    void onAppAttributeChanged(const QString &group, const QString &key, const QVariant &value);

    void onSelectAndEdit(const QUrl &url);

    bool edit(const QModelIndex &index, EditTrigger trigger, QEvent *event) override;

    DirOpenMode currentDirOpenMode() const;

    void onWidgetUpdate();

    void onRenameProcessStarted();
    void onAboutToSwitchListView(const QList<QUrl> &allShowList);

protected:
    void wheelEvent(QWheelEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void setSelection(const QRect &rect, QItemSelectionModel::SelectionFlags flags) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void dragLeaveEvent(QDragLeaveEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    void updateGeometries() override;
    void startDrag(Qt::DropActions supportedActions) override;
    QModelIndexList selectedIndexes() const override;
    void keyboardSearch(const QString &search) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    QModelIndex moveCursor(CursorAction cursorAction, Qt::KeyboardModifiers modifiers) override;
    bool event(QEvent *e) override;
    bool eventFilter(QObject *obj, QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void focusInEvent(QFocusEvent *event) override;
    void currentChanged(const QModelIndex &current, const QModelIndex &previous) override;

    void rowsAboutToBeRemoved(const QModelIndex &parent, int start, int end) override;
    void showEvent(QShowEvent *event) override;

Q_SIGNALS:
    void selectUrlChanged(const QList<QUrl> &urls);

private slots:
    void loadViewState(const QUrl &url);
    void saveViewModeState();
    void onModelStateChanged();
    void setIconSizeBySizeIndex(const int sizeIndex);
    void onShowFileSuffixChanged(bool isShow);
    void updateHorizontalOffset();
    void updateOneView(const QModelIndex &index);
    void onSelectionChanged(const QItemSelection &indexInRect, const QItemSelection &deselected);
    void onDefaultViewModeChanged(int mode);
    void onIconSizeChanged(int sizeIndex);
    void onItemWidthLevelChanged(int level);
    void onItemHeightLevelChanged(int level);

    // Grouping-related slots
    void onGroupExpansionToggled(const QString &groupKey);
    void onGroupTruncationToggled(const QString &groupKey);
    void onGroupHeaderClicked(const QModelIndex &index);

private:
    void initializeModel();
    void initializeDelegate();
    void initializeStatusBar();
    void initializeConnect();
    void initializeScrollBarWatcher();
    void initializePreSelectTimer();
    void initializeGroupHeaderTimer();
    void updateDelegateHighlightKeywords(const QStringList &keywords);

    void delayUpdateStatusBar();
    void updateStatusBar();
    void updateLoadingIndicator();
    void updateContentLabel();
    void updateSelectedUrl();
    void updateListHeaderView();
    void setDefaultViewMode();
    void setListViewMode();
    QUrl parseSelectedUrl(const QUrl &url);
    void openIndexByClicked(const ClickedAction action, const QModelIndex &index);
    void openIndex(const QModelIndex &index);
    void showContextMenu(const QPoint &pos);

    void setFileViewStateValue(const QUrl &url, const QString &key, const QVariant &value);

    RangeIndexList visibleIndexes(const QRect &rect) const;
    RangeIndexList rectContainsIndexes(const QRect &rect) const;
    RangeIndexList calcRectContiansIndexes(int columnCount, const QRect &rect) const;
    RangeIndexList calcGroupRectContiansIndexes(const QRect &rect) const;

    QSize itemSizeHint() const;

    void increaseIcon();
    void decreaseIcon();

    bool isIconViewMode() const;
    bool isListViewMode() const;
    bool isTreeViewMode() const;
    bool isGroupedView() const;
    QString truncateButtonGroupKeyAt(const QPoint &pos) const;
    void updateTruncateButtonHover(const QPoint &pos);
    void clearTruncateButtonHover();

    void resetSelectionModes();
    QList<SelectionMode> fetchSupportSelectionModes();

    bool cdUp();
    QModelIndex iconIndexAt(const QPoint &pos, const QSize &itemSize) const;
    bool expandOrCollapseItem(const QModelIndex &index, const QPoint &pos);
    bool groupExpandOrCollapseItem(const QModelIndex &index, const QPoint &pos, const bool isArr = true);

    void recordSelectedUrls();

    void focusOnView();

    bool isGroupHeader(const QModelIndex &index) const;
    bool isClickInGroupHeaderSpacing(const QPoint &pos, const QModelIndex &index) const;
    bool isClickInTopPadding(const QPoint &pos, const QModelIndex &index) const;
    QModelIndex indexAtForSelection(const QPoint &pos) const;

    QModelIndex findStickyGroupIndex(int headerHeight) const;
    int computeStickyY(int headerHeight) const;
    int stickyHeaderHeight() const;
    void paintStickyHeaderOverlay(const QModelIndex &index, int y, int headerHeight);
    bool isPosInStickyHeader(const QPoint &pos) const;
    void clearStickyHeaderState();
    void scrollStickyHeaderToTop(const QModelIndex &headerIndex);
    int groupHeaderContentTop(const QModelIndex &index) const;
};

}

#endif   // FILEVIEW_H
