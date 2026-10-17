// SPDX-License-Identifier: MIT
#include "workspace.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSaveFile>
#include <QSet>
#include <QUuid>

#include <algorithm>
#include <utility>

namespace {

constexpr int kMaximumPathBytes = 4096;
constexpr int kMaximumFilterBytes = 255;

struct ShortcutSpec {
    const char *id;
    const char *labelId;
    const char *defaultSequence;
    const char *alternateSequence;
};

const QVector<ShortcutSpec> &shortcutSpecs() {
    static const QVector<ShortcutSpec> specs = {
        {"refresh", "synapse.files.action.refresh", "F5", "Ctrl+R"},
        {"find", "synapse.files.action.search", "Ctrl+F", "Ctrl+Alt+F"},
        {"copy", "synapse.files.action.copy", "Ctrl+C", "Ctrl+Insert"},
        {"cut", "synapse.files.action.cut", "Ctrl+X", "Alt+X"},
        {"paste", "synapse.files.action.paste", "Ctrl+V", "Shift+Insert"},
        {"open", "synapse.files.action.open", "Ctrl+O", "Alt+O"},
        {"goto", "synapse.files.action.goto", "Ctrl+L", "Alt+L"},
        {"command-palette", "synapse.files.action.command-palette", "Ctrl+Shift+P", "Ctrl+Alt+P"},
        {"recursive-search", "synapse.files.recursive-search.title", "Ctrl+Shift+F", "Alt+Shift+F"},
        {"new-tab", "synapse.files.workspace.new-tab", "Ctrl+T", "Ctrl+N"},
        {"close-tab", "synapse.files.workspace.close-tab", "Ctrl+W", "Ctrl+F4"},
        {"back", "synapse.files.action.back", "Alt+Left", "Ctrl+Alt+Left"},
        {"forward", "synapse.files.action.forward", "Alt+Right", "Ctrl+Alt+Right"},
        {"up", "synapse.files.action.up", "Alt+Up", "Ctrl+Up"},
        {"rename", "synapse.files.action.rename", "F2", "Ctrl+R"},
        {"new-folder", "synapse.files.action.new-folder", "Ctrl+Shift+N", "F7"},
        {"trash", "synapse.files.action.trash", "Delete", "Ctrl+Delete"},
        {"batch-rename", "synapse.files.action.batch-rename", "Ctrl+Shift+R", "F4"},
        {"permanent-delete", "synapse.files.action.permanent-delete", "Shift+Delete", "Ctrl+Shift+Delete"},
        {"undo", "synapse.files.action.undo", "Ctrl+Z", "Alt+Backspace"},
        {"redo", "synapse.files.action.redo", "Ctrl+Shift+Z", "Ctrl+Y"}};
    return specs;
}

const ShortcutSpec *shortcutSpec(const QString &id) {
    for (const ShortcutSpec &spec : shortcutSpecs())
        if (id == QLatin1String(spec.id)) return &spec;
    return nullptr;
}

QString shortcutSequence(const ShortcutSpec &spec, const QString &choice) {
    if (choice == QStringLiteral("disabled")) return {};
    if (choice == QStringLiteral("alternate")) return QLatin1String(spec.alternateSequence);
    return QLatin1String(spec.defaultSequence);
}

bool validShortcutChoices(const QHash<QString, QString> &choices) {
    QSet<QString> sequences;
    for (const ShortcutSpec &spec : shortcutSpecs()) {
        const QString id = QLatin1String(spec.id);
        const QString choice = choices.value(id, QStringLiteral("default"));
        if (choice != QStringLiteral("default") && choice != QStringLiteral("alternate")
            && choice != QStringLiteral("disabled")) return false;
        const QString sequence = shortcutSequence(spec, choice);
        if (!sequence.isEmpty() && sequences.contains(sequence)) return false;
        if (!sequence.isEmpty()) sequences.insert(sequence);
    }
    for (auto it = choices.cbegin(); it != choices.cend(); ++it)
        if (!shortcutSpec(it.key())) return false;
    return true;
}

const QStringList &supportedDetailColumns() {
    static const QStringList columns = {
        QStringLiteral("name"), QStringLiteral("type"), QStringLiteral("logical-size"),
        QStringLiteral("allocated"), QStringLiteral("modified"),
        QStringLiteral("permissions"), QStringLiteral("owner"),
        QStringLiteral("links"), QStringLiteral("inode"),
        QStringLiteral("occupation"), QStringLiteral("contents")};
    return columns;
}

QStringList defaultDetailColumns() {
    return {QStringLiteral("name"), QStringLiteral("type"),
            QStringLiteral("logical-size"), QStringLiteral("allocated"),
            QStringLiteral("modified")};
}

bool parseDetailColumns(const QJsonValue &value, QStringList *columns) {
    if (!value.isArray() || !columns) return false;
    const QJsonArray values = value.toArray();
    if (values.isEmpty() || values.size() > supportedDetailColumns().size()) return false;
    QSet<QString> selected;
    for (const QJsonValue &entry : values) {
        if (!entry.isString() || !supportedDetailColumns().contains(entry.toString())
            || selected.contains(entry.toString())) return false;
        selected.insert(entry.toString());
    }
    if (!selected.contains(QStringLiteral("name"))) return false;
    columns->clear();
    for (const QString &id : supportedDetailColumns())
        if (selected.contains(id)) columns->append(id);
    return true;
}

bool validLayoutPath(const QString &path) {
    return !path.isEmpty() && path.startsWith(QLatin1Char('/')) && !path.contains(QChar::Null) &&
           path.toUtf8().size() < kMaximumPathBytes && QDir::cleanPath(path) == path;
}

bool validPresentation(const QString &group, const QString &density, int thumbnail) {
    const bool groupValid = group == QStringLiteral("none") || group == QStringLiteral("kind");
    const bool densityValid = density == QStringLiteral("compact")
        || density == QStringLiteral("comfortable") || density == QStringLiteral("spacious");
    return groupValid && densityValid && (thumbnail == 48 || thumbnail == 64 || thumbnail == 80);
}

bool validGroupName(const QString &name) {
    if (name.isEmpty() || name.toUtf8().size() > 64 || name.contains(QChar::Null)) return false;
    for (const QChar value : name)
        if (value.unicode() < 0x20 || value.unicode() == 0x7f) return false;
    return true;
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

QuickAccessModel::QuickAccessModel(QObject *parent) : QAbstractListModel(parent) {}

int QuickAccessModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : records_.size();
}

QVariant QuickAccessModel::data(const QModelIndex &index, int role) const {
    const Record *record = recordAt(index.row());
    if (!record || index.column() != 0) return {};
    switch (role) {
    case NameRole: return record->name;
    case GroupRole: return record->group;
    case IconNameRole: return QStringLiteral("file-folder");
    default: return {};
    }
}

QHash<int, QByteArray> QuickAccessModel::roleNames() const {
    return {{NameRole, "name"}, {GroupRole, "group"}, {IconNameRole, "iconName"}};
}

void QuickAccessModel::replace(QVector<Record> records) {
    beginResetModel();
    records_ = std::move(records);
    endResetModel();
}

const QuickAccessModel::Record *QuickAccessModel::recordAt(int row) const {
    return row >= 0 && row < records_.size() ? &records_.at(row) : nullptr;
}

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
      initialShowHidden_(showHidden), layoutPath_(std::move(layoutPath)),
      statePath_(QFileInfo(layoutPath_).absolutePath() + QStringLiteral("/workspace-state-v1.json")),
      quickAccessModel_(this), recentModel_(this), tabModel_(this) {
    detailColumns_ = defaultDetailColumns();
    stateSaveTimer_.setSingleShot(true);
    stateSaveTimer_.setInterval(150);
    connect(&stateSaveTimer_, &QTimer::timeout, this, [this]() { (void)writeState(); });
    if (!readState()) quickGroups_.append(QuickGroup{QStringLiteral("favorites"), {}});
    rebuildStateModels();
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

FilesWorkspace::~FilesWorkspace() {
    stateSaveTimer_.stop();
    (void)writeState();
}

QAbstractItemModel *FilesWorkspace::tabs() { return &tabModel_; }
QAbstractItemModel *FilesWorkspace::quickAccess() { return &quickAccessModel_; }
QAbstractItemModel *FilesWorkspace::recentLocations() { return &recentModel_; }
QStringList FilesWorkspace::quickAccessGroups() const {
    QStringList names;
    for (const QuickGroup &group : quickGroups_) names.append(group.name);
    return names;
}
bool FilesWorkspace::canReopenClosedTab() const { return !closedTabs_.isEmpty(); }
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
QStringList FilesWorkspace::detailColumns() const { return detailColumns_; }
QStringList FilesWorkspace::shortcutActionIds() const {
    QStringList ids;
    ids.reserve(shortcutSpecs().size());
    for (const ShortcutSpec &spec : shortcutSpecs()) ids.append(QLatin1String(spec.id));
    return ids;
}
int FilesWorkspace::shortcutRevision() const { return shortcutRevision_; }
QString FilesWorkspace::layoutStatusMessageId() const { return layoutStatusMessageId_; }
bool FilesWorkspace::startupFinished() const { return startupFinished_; }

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
    pane.groupMode = source ? source->groupMode() : QStringLiteral("none");
    pane.densityMode = source ? source->densityMode() : QStringLiteral("comfortable");
    pane.thumbnailSize = source ? source->thumbnailSize() : 64;
    createTab(TabDefinition{{pane}});
    activeTab_ = tabs_.size() - 1;
    activePaneSlot_ = 0;
    updateWorkspaceSignals();
}

void FilesWorkspace::closeActiveTab() {
    if (operationLocked() || !canCloseTab() || activeTab_ < 0 || activeTab_ >= tabs_.size())
        return;
    Tab removed = tabs_.takeAt(activeTab_);
    closedTabs_.prepend(snapshotTab(removed));
    while (closedTabs_.size() > kMaximumClosedTabs) closedTabs_.removeLast();
    scheduleStateSave();
    emit stateChanged();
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
        definition.groupMode = source ? source->groupMode() : QStringLiteral("none");
        definition.densityMode = source ? source->densityMode() : QStringLiteral("comfortable");
        definition.thumbnailSize = source ? source->thumbnailSize() : 64;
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

void FilesWorkspace::navigateQuickAccess(int row) {
    if (operationLocked()) return;
    const QuickAccessModel::Record *record = quickAccessModel_.recordAt(row);
    auto *pane = qobject_cast<FilesBackend *>(activePane());
    if (record && pane) pane->goToPath(record->path);
}

void FilesWorkspace::navigateRecent(int row) {
    if (operationLocked()) return;
    const QuickAccessModel::Record *record = recentModel_.recordAt(row);
    auto *pane = qobject_cast<FilesBackend *>(activePane());
    if (record && pane) pane->goToPath(record->path);
}

bool FilesWorkspace::addActiveToQuickAccess(int group) {
    auto *pane = qobject_cast<FilesBackend *>(activePane());
    if (!pane || group < 0 || group >= quickGroups_.size() ||
        !validLayoutPath(pane->currentPath())) return false;
    QStringList &paths = quickGroups_[group].paths;
    paths.removeAll(pane->currentPath());
    paths.prepend(pane->currentPath());
    while (paths.size() > kMaximumQuickPathsPerGroup) paths.removeLast();
    rebuildStateModels();
    scheduleStateSave();
    emit stateChanged();
    return true;
}

bool FilesWorkspace::addActiveToNewQuickAccessGroup(const QString &name) {
    if (!validGroupName(name) || quickGroups_.size() >= kMaximumQuickGroups) return false;
    for (const QuickGroup &group : std::as_const(quickGroups_))
        if (group.name == name) return false;
    quickGroups_.append(QuickGroup{name, {}});
    return addActiveToQuickAccess(quickGroups_.size() - 1);
}

void FilesWorkspace::removeQuickAccess(int row) {
    const QuickAccessModel::Record *record = quickAccessModel_.recordAt(row);
    if (!record) return;
    const QString group = record->group;
    const QString path = record->path;
    for (QuickGroup &candidate : quickGroups_) {
        if (candidate.name == group) {
            candidate.paths.removeAll(path);
            rebuildStateModels();
            scheduleStateSave();
            emit stateChanged();
            return;
        }
    }
}

void FilesWorkspace::reopenClosedTab() {
    if (operationLocked() || !canAddTab() || closedTabs_.isEmpty()) return;
    const TabDefinition definition = closedTabs_.takeFirst();
    createTab(definition);
    activeTab_ = tabs_.size() - 1;
    activePaneSlot_ = 0;
    scheduleStateSave();
    emit stateChanged();
    updateWorkspaceSignals();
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

bool FilesWorkspace::detailColumnVisible(const QString &id) const {
    return supportedDetailColumns().contains(id) && detailColumns_.contains(id);
}

bool FilesWorkspace::setDetailColumnVisible(const QString &id, bool visible) {
    if (!supportedDetailColumns().contains(id) || id == QStringLiteral("name")) return false;
    QSet<QString> selected(detailColumns_.cbegin(), detailColumns_.cend());
    if (visible) selected.insert(id);
    else selected.remove(id);
    QStringList normalized;
    for (const QString &candidate : supportedDetailColumns())
        if (selected.contains(candidate)) normalized.append(candidate);
    if (normalized == detailColumns_) return true;
    detailColumns_ = std::move(normalized);
    propagateDetailColumns();
    scheduleStateSave();
    emit detailColumnsChanged();
    emit stateChanged();
    return true;
}

void FilesWorkspace::resetDetailColumns() {
    const QStringList defaults = defaultDetailColumns();
    if (detailColumns_ == defaults) return;
    detailColumns_ = defaults;
    propagateDetailColumns();
    scheduleStateSave();
    emit detailColumnsChanged();
    emit stateChanged();
}

QString FilesWorkspace::shortcutFor(const QString &actionId) const {
    const ShortcutSpec *spec = shortcutSpec(actionId);
    return spec ? shortcutSequence(*spec, shortcutChoices_.value(
        actionId, QStringLiteral("default"))) : QString();
}

QString FilesWorkspace::shortcutChoice(const QString &actionId) const {
    return shortcutSpec(actionId)
        ? shortcutChoices_.value(actionId, QStringLiteral("default")) : QString();
}

QString FilesWorkspace::shortcutLabelId(const QString &actionId) const {
    const ShortcutSpec *spec = shortcutSpec(actionId);
    return spec ? QLatin1String(spec->labelId) : QString();
}

QString FilesWorkspace::shortcutSequenceFor(const QString &actionId,
                                             const QString &choice) const {
    const ShortcutSpec *spec = shortcutSpec(actionId);
    if (!spec || (choice != QStringLiteral("default")
                  && choice != QStringLiteral("alternate")
                  && choice != QStringLiteral("disabled"))) return {};
    return shortcutSequence(*spec, choice);
}

bool FilesWorkspace::setShortcutChoice(const QString &actionId, const QString &choice) {
    if (!shortcutSpec(actionId) || (choice != QStringLiteral("default")
                                    && choice != QStringLiteral("alternate")
                                    && choice != QStringLiteral("disabled"))) return false;
    QHash<QString, QString> candidate = shortcutChoices_;
    if (choice == QStringLiteral("default")) candidate.remove(actionId);
    else candidate.insert(actionId, choice);
    if (!validShortcutChoices(candidate)) {
        setLayoutStatus(QStringLiteral("synapse.files.shortcuts.conflict"));
        return false;
    }
    if (candidate == shortcutChoices_) return true;
    shortcutChoices_ = std::move(candidate);
    ++shortcutRevision_;
    propagateShortcuts();
    setLayoutStatus(QStringLiteral("synapse.files.shortcuts.saved"));
    scheduleStateSave();
    emit shortcutsChanged();
    emit stateChanged();
    return true;
}

void FilesWorkspace::resetShortcuts() {
    if (shortcutChoices_.isEmpty()) return;
    shortcutChoices_.clear();
    ++shortcutRevision_;
    propagateShortcuts();
    setLayoutStatus(QStringLiteral("synapse.files.shortcuts.reset-status"));
    scheduleStateSave();
    emit shortcutsChanged();
    emit stateChanged();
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
            paneValue.insert(QStringLiteral("group"), pane->groupMode());
            paneValue.insert(QStringLiteral("density"), pane->densityMode());
            paneValue.insert(QStringLiteral("thumbnail"), pane->thumbnailSize());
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
            definition.groupMode = pane.contains(QStringLiteral("group"))
                ? pane.value(QStringLiteral("group")).toString() : QStringLiteral("none");
            definition.densityMode = pane.contains(QStringLiteral("density"))
                ? pane.value(QStringLiteral("density")).toString() : QStringLiteral("comfortable");
            if (pane.contains(QStringLiteral("thumbnail"))
                && !exactInteger(pane.value(QStringLiteral("thumbnail")), 48, 80,
                                 &definition.thumbnailSize)) return false;
            if (!validPresentation(definition.groupMode, definition.densityMode,
                                   definition.thumbnailSize) || !validLayoutPath(definition.path) ||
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

bool FilesWorkspace::readState() {
    if (!validLayoutPath(statePath_) || !QFileInfo::exists(statePath_)) return false;
    const QFileInfo information(statePath_);
    if (!information.isFile() || information.isSymLink()) return false;
    QFile file(statePath_);
    if (!file.open(QIODevice::ReadOnly)) return false;
    const QByteArray content = file.read(kMaximumStateBytes + 1);
    if (content.size() > kMaximumStateBytes || !parseState(content)) {
        quickGroups_.clear();
        recents_.clear();
        closedTabs_.clear();
        shortcutChoices_.clear();
        return false;
    }
    return true;
}

bool FilesWorkspace::parseState(const QByteArray &content) {
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(content, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject()) return false;
    const QJsonObject root = document.object();
    if (root.value(QStringLiteral("schema")).toString() !=
            QStringLiteral("synapse.files.workspace-state/v1") ||
        !root.value(QStringLiteral("quickAccess")).isArray() ||
        !root.value(QStringLiteral("recents")).isArray() ||
        !root.value(QStringLiteral("closedTabs")).isArray())
        return false;

    QStringList details = defaultDetailColumns();
    if (root.contains(QStringLiteral("detailColumns"))
        && !parseDetailColumns(root.value(QStringLiteral("detailColumns")), &details))
        return false;

    QHash<QString, QString> shortcutChoices;
    if (root.contains(QStringLiteral("shortcutChoices"))) {
        if (!root.value(QStringLiteral("shortcutChoices")).isObject()) return false;
        const QJsonObject choices = root.value(QStringLiteral("shortcutChoices")).toObject();
        if (choices.size() > shortcutSpecs().size()) return false;
        for (auto it = choices.begin(); it != choices.end(); ++it) {
            if (!it.value().isString() || !shortcutSpec(it.key())) return false;
            shortcutChoices.insert(it.key(), it.value().toString());
        }
        if (!validShortcutChoices(shortcutChoices)) return false;
    }

    QVector<QuickGroup> groups;
    const QJsonArray groupValues = root.value(QStringLiteral("quickAccess")).toArray();
    if (groupValues.isEmpty() || groupValues.size() > kMaximumQuickGroups) return false;
    QSet<QString> groupNames;
    for (const QJsonValue &value : groupValues) {
        if (!value.isObject()) return false;
        const QJsonObject object = value.toObject();
        const QString name = object.value(QStringLiteral("name")).toString();
        const QJsonValue pathsValue = object.value(QStringLiteral("paths"));
        if (!validGroupName(name) || groupNames.contains(name) || !pathsValue.isArray())
            return false;
        const QJsonArray paths = pathsValue.toArray();
        if (paths.size() > kMaximumQuickPathsPerGroup) return false;
        QuickGroup group{name, {}};
        QSet<QString> unique;
        for (const QJsonValue &pathValue : paths) {
            if (!pathValue.isString() || !validLayoutPath(pathValue.toString()) ||
                unique.contains(pathValue.toString()))
                return false;
            unique.insert(pathValue.toString());
            group.paths.append(pathValue.toString());
        }
        groupNames.insert(name);
        groups.append(std::move(group));
    }

    QStringList recents;
    const QJsonArray recentValues = root.value(QStringLiteral("recents")).toArray();
    if (recentValues.size() > kMaximumRecents) return false;
    for (const QJsonValue &value : recentValues) {
        if (!value.isString() || !validLayoutPath(value.toString()) ||
            recents.contains(value.toString()))
            return false;
        recents.append(value.toString());
    }

    QVector<TabDefinition> closed;
    const QJsonArray closedValues = root.value(QStringLiteral("closedTabs")).toArray();
    if (closedValues.size() > kMaximumClosedTabs) return false;
    for (const QJsonValue &value : closedValues) {
        if (!value.isObject() || !value.toObject().value(QStringLiteral("panes")).isArray())
            return false;
        const QJsonArray panes = value.toObject().value(QStringLiteral("panes")).toArray();
        if (panes.isEmpty() || panes.size() > kMaximumPanesPerTab) return false;
        TabDefinition tab;
        for (const QJsonValue &paneValue : panes) {
            if (!paneValue.isObject()) return false;
            const QJsonObject object = paneValue.toObject();
            PaneDefinition pane;
            pane.path = object.value(QStringLiteral("path")).toString();
            pane.filter = object.value(QStringLiteral("filter")).toString();
            pane.viewMode = object.value(QStringLiteral("view")).toString();
            pane.groupMode = object.contains(QStringLiteral("group"))
                ? object.value(QStringLiteral("group")).toString() : QStringLiteral("none");
            pane.densityMode = object.contains(QStringLiteral("density"))
                ? object.value(QStringLiteral("density")).toString() : QStringLiteral("comfortable");
            if (object.contains(QStringLiteral("thumbnail"))
                && !exactInteger(object.value(QStringLiteral("thumbnail")), 48, 80,
                                 &pane.thumbnailSize)) return false;
            if (!validPresentation(pane.groupMode, pane.densityMode, pane.thumbnailSize)
                || !validLayoutPath(pane.path) || !object.value(QStringLiteral("hidden")).isBool() ||
                !object.value(QStringLiteral("filter")).isString() ||
                pane.filter.contains(QChar::Null) || pane.filter.toUtf8().size() > 255 ||
                (pane.viewMode != QStringLiteral("grid") &&
                 pane.viewMode != QStringLiteral("list") &&
                 pane.viewMode != QStringLiteral("details") &&
                 pane.viewMode != QStringLiteral("columns") &&
                 pane.viewMode != QStringLiteral("tree") &&
                 pane.viewMode != QStringLiteral("miller")))
                return false;
            pane.showHidden = object.value(QStringLiteral("hidden")).toBool();
            pane.history = {pane.path};
            pane.historyIndex = 0;
            tab.panes.append(std::move(pane));
        }
        closed.append(std::move(tab));
    }
    quickGroups_ = std::move(groups);
    recents_ = std::move(recents);
    closedTabs_ = std::move(closed);
    detailColumns_ = std::move(details);
    shortcutChoices_ = std::move(shortcutChoices);
    return true;
}

bool FilesWorkspace::writeState() {
    if (!validLayoutPath(statePath_)) return false;
    QJsonArray groupValues;
    for (const QuickGroup &group : std::as_const(quickGroups_)) {
        QJsonArray paths;
        for (const QString &path : group.paths) paths.append(path);
        groupValues.append(QJsonObject{{QStringLiteral("name"), group.name},
                                       {QStringLiteral("paths"), paths}});
    }
    QJsonArray recentValues;
    for (const QString &path : recents_) recentValues.append(path);
    QJsonArray detailValues;
    for (const QString &column : detailColumns_) detailValues.append(column);
    QJsonObject shortcutValues;
    for (auto it = shortcutChoices_.cbegin(); it != shortcutChoices_.cend(); ++it)
        shortcutValues.insert(it.key(), it.value());
    QJsonArray closedValues;
    for (const TabDefinition &tab : std::as_const(closedTabs_)) {
        QJsonArray panes;
        for (const PaneDefinition &pane : tab.panes) {
            panes.append(QJsonObject{{QStringLiteral("path"), pane.path},
                                     {QStringLiteral("filter"), pane.filter},
                                     {QStringLiteral("hidden"), pane.showHidden},
                                     {QStringLiteral("view"), pane.viewMode},
                                     {QStringLiteral("group"), pane.groupMode},
                                     {QStringLiteral("density"), pane.densityMode},
                                     {QStringLiteral("thumbnail"), pane.thumbnailSize}});
        }
        closedValues.append(QJsonObject{{QStringLiteral("panes"), panes}});
    }
    const QJsonObject root{{QStringLiteral("schema"),
                            QStringLiteral("synapse.files.workspace-state/v1")},
                           {QStringLiteral("quickAccess"), groupValues},
                           {QStringLiteral("recents"), recentValues},
                           {QStringLiteral("closedTabs"), closedValues},
                           {QStringLiteral("detailColumns"), detailValues},
                           {QStringLiteral("shortcutChoices"), shortcutValues}};
    QByteArray content = QJsonDocument(root).toJson(QJsonDocument::Compact);
    content.append('\n');
    if (content.size() > kMaximumStateBytes) return false;
    const QFileInfo information(statePath_);
    if (information.isSymLink() || (information.exists() && !information.isFile()) ||
        !QDir().mkpath(information.absolutePath()))
        return false;
    QSaveFile file(statePath_);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly) ||
        !file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner) ||
        file.write(content) != content.size() || !file.commit())
        return false;
    (void)QFile::setPermissions(statePath_, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    return true;
}

void FilesWorkspace::scheduleStateSave() { stateSaveTimer_.start(); }

void FilesWorkspace::rebuildStateModels() {
    QVector<QuickAccessModel::Record> quick;
    for (const QuickGroup &group : std::as_const(quickGroups_)) {
        for (const QString &path : group.paths) {
            QString name = QFileInfo(path).fileName();
            if (name.isEmpty()) name = QStringLiteral("/");
            quick.append(QuickAccessModel::Record{name, group.name, path});
        }
    }
    quickAccessModel_.replace(std::move(quick));
    QVector<QuickAccessModel::Record> recent;
    for (const QString &path : std::as_const(recents_)) {
        QString name = QFileInfo(path).fileName();
        if (name.isEmpty()) name = QStringLiteral("/");
        recent.append(QuickAccessModel::Record{name, QString(), path});
    }
    recentModel_.replace(std::move(recent));
}

void FilesWorkspace::recordRecent(const QString &path) {
    if (!validLayoutPath(path) || (!recents_.isEmpty() && recents_.first() == path)) return;
    recents_.removeAll(path);
    recents_.prepend(path);
    while (recents_.size() > kMaximumRecents) recents_.removeLast();
    rebuildStateModels();
    scheduleStateSave();
    emit stateChanged();
}

FilesWorkspace::TabDefinition FilesWorkspace::snapshotTab(const Tab &tab) const {
    TabDefinition definition;
    for (FilesBackend *pane : tab.panes) {
        PaneDefinition snapshot;
        snapshot.path = pane->currentPath();
        if (!validLayoutPath(snapshot.path)) snapshot.path = initialPath_;
        snapshot.history = {snapshot.path};
        snapshot.historyIndex = 0;
        snapshot.filter = pane->searchQuery().left(255);
        snapshot.viewMode = pane->viewMode();
        snapshot.groupMode = pane->groupMode();
        snapshot.densityMode = pane->densityMode();
        snapshot.thumbnailSize = pane->thumbnailSize();
        snapshot.showHidden = pane->showHidden();
        definition.panes.append(std::move(snapshot));
    }
    return definition;
}

FilesBackend *FilesWorkspace::createPane(const PaneDefinition &definition) {
    auto *pane = new FilesBackend(backendPath_, definition.path, definition.showHidden, this,
                                  false, indexProviderPath_);
    if (!pane->configureSession(definition.history, definition.historyIndex, definition.filter,
                                definition.viewMode, definition.groupMode,
                                definition.densityMode, definition.thumbnailSize)) {
        delete pane;
        pane = new FilesBackend(backendPath_, initialPath_, initialShowHidden_, this, false,
                                indexProviderPath_);
        const bool configured =
            pane->configureSession({initialPath_}, 0, QString(), QStringLiteral("grid"));
        Q_ASSERT(configured);
    }
    pane->setSharedClipboard(clipboardPaths_, clipboardMove_);
    QHash<QString, QString> commandShortcuts;
    commandShortcuts.insert(QStringLiteral("navigation.back"), shortcutFor(QStringLiteral("back")));
    commandShortcuts.insert(QStringLiteral("navigation.forward"), shortcutFor(QStringLiteral("forward")));
    commandShortcuts.insert(QStringLiteral("navigation.up"), shortcutFor(QStringLiteral("up")));
    commandShortcuts.insert(QStringLiteral("navigation.refresh"), shortcutFor(QStringLiteral("refresh")));
    commandShortcuts.insert(QStringLiteral("history.undo"), shortcutFor(QStringLiteral("undo")));
    commandShortcuts.insert(QStringLiteral("history.redo"), shortcutFor(QStringLiteral("redo")));
    commandShortcuts.insert(QStringLiteral("selection.open"), shortcutFor(QStringLiteral("open")));
    commandShortcuts.insert(QStringLiteral("selection.copy"), shortcutFor(QStringLiteral("copy")));
    commandShortcuts.insert(QStringLiteral("selection.cut"), shortcutFor(QStringLiteral("cut")));
    commandShortcuts.insert(QStringLiteral("selection.paste"), shortcutFor(QStringLiteral("paste")));
    commandShortcuts.insert(QStringLiteral("selection.trash"), shortcutFor(QStringLiteral("trash")));
    commandShortcuts.insert(QStringLiteral("selection.delete"), shortcutFor(QStringLiteral("permanent-delete")));
    pane->setCommandShortcuts(commandShortcuts);
    pane->setOccupationDetailsEnabled(detailColumns_.contains(QStringLiteral("occupation"))
                                      || detailColumns_.contains(QStringLiteral("contents")));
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
        if (!pane->currentPath().isEmpty()) recordRecent(pane->currentPath());
        for (int row = 0; row < tabs_.size(); ++row) {
            if (tabs_.at(row).panes.contains(pane))
                tabModel_.tabChanged(row);
        }
    });
    connect(pane, &FilesBackend::initialLoadFinished, this, [this, pane](bool success) {
        if (!initialSignalSent_ && pane == paneAt(0)) {
            initialSignalSent_ = true;
            startupFinished_ = true;
            emit startupFinishedChanged();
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

void FilesWorkspace::propagateDetailColumns() {
    const bool enabled = detailColumns_.contains(QStringLiteral("occupation"))
        || detailColumns_.contains(QStringLiteral("contents"));
    for (Tab &tab : tabs_) {
        for (FilesBackend *pane : tab.panes)
            pane->setOccupationDetailsEnabled(enabled);
    }
}

void FilesWorkspace::propagateShortcuts() {
    QHash<QString, QString> shortcuts;
    shortcuts.insert(QStringLiteral("navigation.back"), shortcutFor(QStringLiteral("back")));
    shortcuts.insert(QStringLiteral("navigation.forward"), shortcutFor(QStringLiteral("forward")));
    shortcuts.insert(QStringLiteral("navigation.up"), shortcutFor(QStringLiteral("up")));
    shortcuts.insert(QStringLiteral("navigation.refresh"), shortcutFor(QStringLiteral("refresh")));
    shortcuts.insert(QStringLiteral("history.undo"), shortcutFor(QStringLiteral("undo")));
    shortcuts.insert(QStringLiteral("history.redo"), shortcutFor(QStringLiteral("redo")));
    shortcuts.insert(QStringLiteral("selection.open"), shortcutFor(QStringLiteral("open")));
    shortcuts.insert(QStringLiteral("selection.copy"), shortcutFor(QStringLiteral("copy")));
    shortcuts.insert(QStringLiteral("selection.cut"), shortcutFor(QStringLiteral("cut")));
    shortcuts.insert(QStringLiteral("selection.paste"), shortcutFor(QStringLiteral("paste")));
    shortcuts.insert(QStringLiteral("selection.trash"), shortcutFor(QStringLiteral("trash")));
    shortcuts.insert(QStringLiteral("selection.delete"), shortcutFor(QStringLiteral("permanent-delete")));
    for (Tab &tab : tabs_)
        for (FilesBackend *pane : tab.panes) pane->setCommandShortcuts(shortcuts);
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
