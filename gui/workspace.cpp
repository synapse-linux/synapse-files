// SPDX-License-Identifier: GPL-3.0-or-later
#include "workspace.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSaveFile>
#include <QUuid>

#include <algorithm>
#include <utility>

namespace {

constexpr int kMaximumPathBytes = 4096;
constexpr int kMaximumFilterBytes = 255;

bool validLayoutPath(const QString &path) {
    return !path.isEmpty() && path.startsWith(QLatin1Char('/')) && !path.contains(QChar::Null) &&
           path.toUtf8().size() < kMaximumPathBytes && QDir::cleanPath(path) == path;
}

bool exactInteger(const QJsonValue &value, int minimum, int maximum, int *result) {
    if (!value.isDouble())
        return false;
    const double number = value.toDouble();
    const int integer = value.toInt(minimum - 1);
    if (number != static_cast<double>(integer) || integer < minimum || integer > maximum)
        return false;
    *result = integer;
    return true;
}

} // namespace

WorkspaceTabModel::WorkspaceTabModel(FilesWorkspace *workspace)
    : QAbstractListModel(workspace), workspace_(workspace) {}

int WorkspaceTabModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() || !workspace_ ? 0 : workspace_->tabs_.size();
}

QVariant WorkspaceTabModel::data(const QModelIndex &index, int role) const {
    if (!workspace_ || !index.isValid() || index.column() != 0 || index.row() < 0 ||
        index.row() >= workspace_->tabs_.size())
        return {};
    const FilesWorkspace::Tab &tab = workspace_->tabs_.at(index.row());
    switch (role) {
    case TitleRole:
        return workspace_->tabTitle(index.row());
    case PaneCountRole:
        return tab.panes.size();
    case ActiveRole:
        return index.row() == workspace_->activeTab_;
    default:
        return {};
    }
}

QHash<int, QByteArray> WorkspaceTabModel::roleNames() const {
    return {{TitleRole, "title"}, {PaneCountRole, "paneCount"}, {ActiveRole, "active"}};
}

void WorkspaceTabModel::reset() {
    beginResetModel();
    endResetModel();
}

void WorkspaceTabModel::tabChanged(int row) {
    if (row >= 0 && row < rowCount())
        emit dataChanged(index(row, 0), index(row, 0), {TitleRole, PaneCountRole, ActiveRole});
}

FilesWorkspace::FilesWorkspace(QString backendPath, QString initialPath, bool showHidden,
                               QString layoutPath, QString indexProviderPath, QObject *parent)
    : QObject(parent), backendPath_(std::move(backendPath)),
      indexProviderPath_(std::move(indexProviderPath)),
      initialPath_(QDir::cleanPath(QFileInfo(initialPath).absoluteFilePath())),
      initialShowHidden_(showHidden), layoutPath_(std::move(layoutPath)), tabModel_(this) {
    QVector<TabDefinition> definitions;
    int restoredActiveTab = 0;
    if (readLayout(&definitions, &restoredActiveTab)) {
        layoutLoaded_ = true;
    } else {
        PaneDefinition pane;
        pane.path = initialPath_;
        pane.history = {initialPath_};
        pane.historyIndex = 0;
        pane.showHidden = initialShowHidden_;
        definitions.append(TabDefinition{{pane}});
        restoredActiveTab = 0;
    }
    for (const TabDefinition &definition : definitions)
        createTab(definition);
    activeTab_ = std::clamp(restoredActiveTab, 0, std::max(0, static_cast<int>(tabs_.size()) - 1));
}

QAbstractItemModel *FilesWorkspace::tabs() { return &tabModel_; }
int FilesWorkspace::tabCount() const { return tabs_.size(); }
int FilesWorkspace::activeTab() const { return activeTab_; }
QObject *FilesWorkspace::primaryPane() const { return paneAt(0); }
QObject *FilesWorkspace::secondaryPane() const { return paneAt(1); }
QObject *FilesWorkspace::activePane() const {
    FilesBackend *pane = paneAt(activePaneSlot_);
    return pane ? pane : paneAt(0);
}
QObject *FilesWorkspace::actionPane() const {
    return operationPane_ ? operationPane_ : activePane();
}
bool FilesWorkspace::operationLocked() const { return operationPane_ != nullptr; }
bool FilesWorkspace::split() const {
    const Tab *tab = currentTab();
    return tab && tab->panes.size() == 2;
}
bool FilesWorkspace::canAddTab() const { return tabs_.size() < kMaximumTabs; }
bool FilesWorkspace::canCloseTab() const { return tabs_.size() > 1; }
bool FilesWorkspace::layoutLoaded() const { return layoutLoaded_; }
QString FilesWorkspace::layoutStatusMessageId() const { return layoutStatusMessageId_; }

void FilesWorkspace::start() {
    if (started_)
        return;
    started_ = true;
    for (Tab &tab : tabs_) {
        for (FilesBackend *pane : tab.panes)
            pane->start();
    }
}

void FilesWorkspace::addTab() {
    if (operationLocked() || !canAddTab())
        return;
    PaneDefinition pane;
    FilesBackend *source = qobject_cast<FilesBackend *>(activePane());
    pane.path = source && !source->currentPath().isEmpty() ? source->currentPath() : initialPath_;
    pane.history = {pane.path};
    pane.historyIndex = 0;
    pane.showHidden = source ? source->showHidden() : initialShowHidden_;
    pane.viewMode = source ? source->viewMode() : QStringLiteral("grid");
    createTab(TabDefinition{{pane}});
    activeTab_ = tabs_.size() - 1;
    activePaneSlot_ = 0;
    updateWorkspaceSignals();
}

void FilesWorkspace::closeActiveTab() {
    if (operationLocked() || !canCloseTab() || activeTab_ < 0 || activeTab_ >= tabs_.size())
        return;
    Tab removed = tabs_.takeAt(activeTab_);
    for (FilesBackend *pane : removed.panes)
        pane->deleteLater();
    activeTab_ = std::min(activeTab_, static_cast<int>(tabs_.size()) - 1);
    activePaneSlot_ = 0;
    updateWorkspaceSignals();
}

void FilesWorkspace::activateTab(int row) {
    if (operationLocked() || row < 0 || row >= tabs_.size() || row == activeTab_)
        return;
    activeTab_ = row;
    activePaneSlot_ = 0;
    updateWorkspaceSignals();
}

void FilesWorkspace::moveTab(int from, int to) {
    if (operationLocked() || from < 0 || from >= tabs_.size() || to < 0 ||
        to >= tabs_.size() || from == to)
        return;
    Tab moved = tabs_.takeAt(from);
    tabs_.insert(to, std::move(moved));
    if (activeTab_ == from)
        activeTab_ = to;
    else if (from < activeTab_ && to >= activeTab_)
        --activeTab_;
    else if (from > activeTab_ && to <= activeTab_)
        ++activeTab_;
    updateWorkspaceSignals();
}

void FilesWorkspace::toggleSplit() {
    Tab *tab = currentTab();
    if (operationLocked() || !tab)
        return;
    if (tab->panes.size() == 2) {
        FilesBackend *removed = tab->panes.takeLast();
        if (activePaneSlot_ == 1)
            activePaneSlot_ = 0;
        removed->deleteLater();
    } else {
        FilesBackend *source = tab->panes.isEmpty() ? nullptr : tab->panes.first();
        PaneDefinition definition;
        definition.path =
            source && !source->currentPath().isEmpty() ? source->currentPath() : initialPath_;
        definition.history = {definition.path};
        definition.historyIndex = 0;
        definition.showHidden = source ? source->showHidden() : initialShowHidden_;
        definition.viewMode = source ? source->viewMode() : QStringLiteral("grid");
        FilesBackend *pane = createPane(definition);
        tab->panes.append(pane);
        if (started_)
            pane->start();
        activePaneSlot_ = 1;
    }
    updateWorkspaceSignals();
}

void FilesWorkspace::swapPanes() {
    Tab *tab = currentTab();
    if (operationLocked() || !tab || tab->panes.size() != 2)
        return;
    std::swap(tab->panes[0], tab->panes[1]);
    activePaneSlot_ = activePaneSlot_ == 0 ? 1 : 0;
    updateWorkspaceSignals();
}

void FilesWorkspace::activatePane(int slot) {
    Tab *tab = currentTab();
    if (operationLocked() || !tab || slot < 0 || slot >= tab->panes.size() ||
        slot == activePaneSlot_)
        return;
    activePaneSlot_ = slot;
    emit activePaneChanged();
    emit actionPaneChanged();
}

void FilesWorkspace::navigateActivePlace(int row) {
    if (operationLocked()) return;
    auto *pane = qobject_cast<FilesBackend *>(activePane());
    if (pane)
        pane->navigatePlace(row);
}

QString FilesWorkspace::beginInternalDrag(int slot) {
    if (operationLocked()) return {};
    FilesBackend *pane = paneAt(slot);
    if (!pane) return {};
    const QStringList paths = pane->selectedPathsForWorkspace();
    if (paths.isEmpty() || paths.size() > 256) return {};
    dragToken_ = QUuid::createUuid().toString(QUuid::WithoutBraces);
    dragPaths_ = paths;
    return dragToken_;
}

bool FilesWorkspace::dropInternalDrag(const QString &token, int slot, bool move) {
    if (operationLocked() || token.isEmpty() || token != dragToken_ || dragPaths_.isEmpty())
        return false;
    FilesBackend *target = paneAt(slot);
    if (!target) return false;
    const QStringList paths = dragPaths_;
    dragToken_.clear();
    dragPaths_.clear();
    activatePane(slot);
    propagateClipboard(paths, move);
    target->pasteClipboard();
    return target->mutationBusy() || target->planVisible();
}

void FilesWorkspace::cancelInternalDrag(const QString &token) {
    if (token != dragToken_) return;
    dragToken_.clear();
    dragPaths_.clear();
}

bool FilesWorkspace::saveLayout() {
    if (operationLocked()) {
        setLayoutStatus(QStringLiteral("synapse.files.workspace.layout-unready"));
        return false;
    }
    if (!validLayoutPath(layoutPath_)) {
        setLayoutStatus(QStringLiteral("synapse.files.workspace.layout-unavailable"));
        return false;
    }
    QJsonArray tabValues;
    for (const Tab &tab : std::as_const(tabs_)) {
        if (tab.panes.isEmpty() || tab.panes.size() > kMaximumPanesPerTab)
            return false;
        QJsonArray paneValues;
        for (FilesBackend *pane : tab.panes) {
            const QString path = pane->currentPath();
            const QStringList history = pane->historyForLayout();
            const int historyIndex = pane->historyIndexForLayout();
            if (!validLayoutPath(path) || history.isEmpty() ||
                history.size() > kMaximumHistoryEntries || historyIndex < 0 ||
                historyIndex >= history.size() || history.at(historyIndex) != path) {
                setLayoutStatus(QStringLiteral("synapse.files.workspace.layout-unready"));
                return false;
            }
            QJsonArray historyValues;
            for (const QString &entry : history) {
                if (!validLayoutPath(entry)) {
                    setLayoutStatus(QStringLiteral("synapse.files.workspace.layout-unready"));
                    return false;
                }
                historyValues.append(entry);
            }
            QJsonObject paneValue;
            paneValue.insert(QStringLiteral("filter"), pane->searchQuery());
            paneValue.insert(QStringLiteral("hidden"), pane->showHidden());
            paneValue.insert(QStringLiteral("history"), historyValues);
            paneValue.insert(QStringLiteral("historyIndex"), historyIndex);
            paneValue.insert(QStringLiteral("path"), path);
            paneValue.insert(QStringLiteral("view"), pane->viewMode());
            paneValues.append(paneValue);
        }
        QJsonObject tabValue;
        tabValue.insert(QStringLiteral("panes"), paneValues);
        tabValues.append(tabValue);
    }
    QJsonObject root;
    root.insert(QStringLiteral("activeTab"), activeTab_);
    root.insert(QStringLiteral("schema"), QStringLiteral("synapse.files.layout/v1"));
    root.insert(QStringLiteral("tabs"), tabValues);
    QByteArray serialized = QJsonDocument(root).toJson(QJsonDocument::Compact);
    serialized.append('\n');
    if (serialized.size() > kMaximumLayoutBytes) {
        setLayoutStatus(QStringLiteral("synapse.files.workspace.layout-too-large"));
        return false;
    }
    const QFileInfo layoutInfo(layoutPath_);
    if (layoutInfo.isSymLink() || (layoutInfo.exists() && !layoutInfo.isFile())) {
        setLayoutStatus(QStringLiteral("synapse.files.workspace.layout-unavailable"));
        return false;
    }
    if (!QDir().mkpath(layoutInfo.absolutePath())) {
        setLayoutStatus(QStringLiteral("synapse.files.workspace.layout-unavailable"));
        return false;
    }
    QSaveFile file(layoutPath_);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly) ||
        !file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner) ||
        file.write(serialized) != serialized.size() || !file.commit()) {
        setLayoutStatus(QStringLiteral("synapse.files.workspace.layout-unavailable"));
        return false;
    }
    (void)QFile::setPermissions(layoutPath_, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    setLayoutStatus(QStringLiteral("synapse.files.workspace.layout-saved"));
    return true;
}

bool FilesWorkspace::readLayout(QVector<TabDefinition> *definitions, int *activeTab) {
    if (!validLayoutPath(layoutPath_) || !QFileInfo::exists(layoutPath_))
        return false;
    const QFileInfo information(layoutPath_);
    if (!information.isFile() || information.isSymLink()) {
        setLayoutStatus(QStringLiteral("synapse.files.workspace.layout-invalid"));
        return false;
    }
    QFile file(layoutPath_);
    if (!file.open(QIODevice::ReadOnly)) {
        setLayoutStatus(QStringLiteral("synapse.files.workspace.layout-invalid"));
        return false;
    }
    const QByteArray content = file.read(kMaximumLayoutBytes + 1);
    if (content.size() > kMaximumLayoutBytes || !parseLayout(content, definitions, activeTab)) {
        definitions->clear();
        setLayoutStatus(QStringLiteral("synapse.files.workspace.layout-invalid"));
        return false;
    }
    return true;
}

bool FilesWorkspace::parseLayout(const QByteArray &content, QVector<TabDefinition> *definitions,
                                 int *activeTab) const {
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(content, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject())
        return false;
    const QJsonObject root = document.object();
    if (root.value(QStringLiteral("schema")).toString() !=
            QStringLiteral("synapse.files.layout/v1") ||
        !root.value(QStringLiteral("tabs")).isArray())
        return false;
    const QJsonArray tabs = root.value(QStringLiteral("tabs")).toArray();
    if (tabs.isEmpty() || tabs.size() > kMaximumTabs)
        return false;
    int parsedActiveTab = -1;
    if (!exactInteger(root.value(QStringLiteral("activeTab")), 0, tabs.size() - 1,
                      &parsedActiveTab))
        return false;

    QVector<TabDefinition> parsedTabs;
    parsedTabs.reserve(tabs.size());
    for (const QJsonValue &tabValue : tabs) {
        if (!tabValue.isObject())
            return false;
        const QJsonValue panesValue = tabValue.toObject().value(QStringLiteral("panes"));
        if (!panesValue.isArray())
            return false;
        const QJsonArray panes = panesValue.toArray();
        if (panes.isEmpty() || panes.size() > kMaximumPanesPerTab)
            return false;
        TabDefinition parsedTab;
        for (const QJsonValue &paneValue : panes) {
            if (!paneValue.isObject())
                return false;
            const QJsonObject pane = paneValue.toObject();
            PaneDefinition definition;
            definition.path = pane.value(QStringLiteral("path")).toString();
            definition.filter = pane.value(QStringLiteral("filter")).toString();
            definition.viewMode = pane.value(QStringLiteral("view")).toString();
            if (!validLayoutPath(definition.path) ||
                !pane.value(QStringLiteral("filter")).isString() ||
                definition.filter.contains(QChar::Null) ||
                definition.filter.toUtf8().size() > kMaximumFilterBytes ||
                (definition.viewMode != QStringLiteral("grid") &&
                 definition.viewMode != QStringLiteral("list") &&
                 definition.viewMode != QStringLiteral("details") &&
                 definition.viewMode != QStringLiteral("columns") &&
                 definition.viewMode != QStringLiteral("tree") &&
                 definition.viewMode != QStringLiteral("miller")) ||
                !pane.value(QStringLiteral("hidden")).isBool() ||
                !pane.value(QStringLiteral("history")).isArray())
                return false;
            definition.showHidden = pane.value(QStringLiteral("hidden")).toBool();
            const QJsonArray history = pane.value(QStringLiteral("history")).toArray();
            if (history.isEmpty() || history.size() > kMaximumHistoryEntries)
                return false;
            for (const QJsonValue &historyValue : history) {
                if (!historyValue.isString() || !validLayoutPath(historyValue.toString()))
                    return false;
                definition.history.append(historyValue.toString());
            }
            if (!exactInteger(pane.value(QStringLiteral("historyIndex")), 0, history.size() - 1,
                              &definition.historyIndex) ||
                definition.history.at(definition.historyIndex) != definition.path)
                return false;
            parsedTab.panes.append(std::move(definition));
        }
        parsedTabs.append(std::move(parsedTab));
    }
    *definitions = std::move(parsedTabs);
    *activeTab = parsedActiveTab;
    return true;
}

FilesBackend *FilesWorkspace::createPane(const PaneDefinition &definition) {
    auto *pane = new FilesBackend(backendPath_, definition.path, definition.showHidden, this,
                                  false, indexProviderPath_);
    if (!pane->configureSession(definition.history, definition.historyIndex, definition.filter,
                                definition.viewMode)) {
        delete pane;
        pane = new FilesBackend(backendPath_, initialPath_, initialShowHidden_, this, false,
                                indexProviderPath_);
        const bool configured =
            pane->configureSession({initialPath_}, 0, QString(), QStringLiteral("grid"));
        Q_ASSERT(configured);
    }
    pane->setSharedClipboard(clipboardPaths_, clipboardMove_);
    pane->setClipboardPublisher([this](const QStringList &paths, bool move) {
        propagateClipboard(paths, move);
    });
    connectPane(pane);
    return pane;
}

void FilesWorkspace::createTab(const TabDefinition &definition) {
    Tab tab;
    for (const PaneDefinition &pane : definition.panes)
        tab.panes.append(createPane(pane));
    tabs_.append(std::move(tab));
    if (started_) {
        for (FilesBackend *pane : tabs_.last().panes)
            pane->start();
    }
}

void FilesWorkspace::connectPane(FilesBackend *pane) {
    connect(pane, &FilesBackend::navigationChanged, this, [this, pane]() {
        for (int row = 0; row < tabs_.size(); ++row) {
            if (tabs_.at(row).panes.contains(pane))
                tabModel_.tabChanged(row);
        }
    });
    connect(pane, &FilesBackend::initialLoadFinished, this, [this, pane](bool success) {
        if (!initialSignalSent_ && pane == paneAt(0)) {
            initialSignalSent_ = true;
            emit initialLoadFinished(success);
        }
    });
    connect(pane, &FilesBackend::mutationBusyChanged, this,
            &FilesWorkspace::refreshOperationOwner);
    connect(pane, &FilesBackend::planChanged, this,
            &FilesWorkspace::refreshOperationOwner);
    connect(pane, &FilesBackend::batchRenameChanged, this,
            &FilesWorkspace::refreshOperationOwner);
}

void FilesWorkspace::propagateClipboard(const QStringList &paths, bool move) {
    clipboardPaths_ = paths;
    clipboardMove_ = move && !paths.isEmpty();
    for (Tab &tab : tabs_) {
        for (FilesBackend *pane : tab.panes)
            pane->setSharedClipboard(clipboardPaths_, clipboardMove_);
    }
}

void FilesWorkspace::refreshOperationOwner() {
    FilesBackend *candidate = nullptr;
    if (operationPane_ && (operationPane_->mutationBusy() || operationPane_->planVisible() ||
                           operationPane_->batchRenameVisible())) {
        candidate = operationPane_;
    } else {
        for (const Tab &tab : std::as_const(tabs_)) {
            for (FilesBackend *pane : tab.panes) {
                if (pane->mutationBusy() || pane->planVisible() || pane->batchRenameVisible()) {
                    candidate = pane;
                    break;
                }
            }
            if (candidate) break;
        }
    }
    if (candidate == operationPane_) return;
    operationPane_ = candidate;
    emit actionPaneChanged();
}

void FilesWorkspace::updateWorkspaceSignals() {
    dragToken_.clear();
    dragPaths_.clear();
    tabModel_.reset();
    emit workspaceChanged();
    emit activePaneChanged();
    emit actionPaneChanged();
}

FilesWorkspace::Tab *FilesWorkspace::currentTab() {
    return activeTab_ >= 0 && activeTab_ < tabs_.size() ? &tabs_[activeTab_] : nullptr;
}

const FilesWorkspace::Tab *FilesWorkspace::currentTab() const {
    return activeTab_ >= 0 && activeTab_ < tabs_.size() ? &tabs_.at(activeTab_) : nullptr;
}

FilesBackend *FilesWorkspace::paneAt(int slot) const {
    const Tab *tab = currentTab();
    return tab && slot >= 0 && slot < tab->panes.size() ? tab->panes.at(slot) : nullptr;
}

QString FilesWorkspace::tabTitle(int row) const {
    if (row < 0 || row >= tabs_.size() || tabs_.at(row).panes.isEmpty())
        return QString();
    const QString name = tabs_.at(row).panes.first()->currentFolderName();
    return name.isEmpty() ? QStringLiteral("…") : name;
}

void FilesWorkspace::setLayoutStatus(const QString &messageId) {
    if (layoutStatusMessageId_ == messageId)
        return;
    layoutStatusMessageId_ = messageId;
    emit layoutStatusChanged();
}
