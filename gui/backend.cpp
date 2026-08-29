// SPDX-License-Identifier: GPL-3.0-or-later
#include "backend.h"

#include <QBuffer>
#include <QDir>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QList>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QTimer>

#include <algorithm>
#include <utility>

namespace {

constexpr int kMaximumItems = 4096;
constexpr int kMaximumPathBytes = 4096;
constexpr int kMaximumNameBytes = 255;
constexpr int kMaximumPreviewBytes = 64 * 1024;
constexpr int kMaximumOperands = 256;
constexpr int kMaximumHistoryEntries = 32;

bool boundedString(const QJsonObject &object, const QString &key, int maximumBytes,
                   QString *value) {
    const QJsonValue candidate = object.value(key);
    if (!candidate.isString()) return false;
    const QString text = candidate.toString();
    if (text.contains(QChar::Null) || text.toUtf8().size() > maximumBytes) return false;
    *value = text;
    return true;
}

bool validAbsolutePath(const QString &path) {
    return !path.isEmpty() && path.startsWith(QLatin1Char('/'))
        && !path.contains(QChar::Null) && path.toUtf8().size() < kMaximumPathBytes;
}

bool validIconName(const QString &icon) {
    static const QRegularExpression expression(
        QStringLiteral("^[A-Za-z0-9][A-Za-z0-9._-]{0,95}$"));
    return expression.match(icon).hasMatch();
}

QString normalizedAbsolute(const QString &path) {
    return QDir::cleanPath(path);
}

QUrl boundedImageDataUrl(const ItemModel::Record &record) {
    constexpr qint64 maximumInputBytes = 32LL * 1024LL * 1024LL;
    constexpr qint64 maximumPixels = 64LL * 1024LL * 1024LL;
    constexpr int maximumSide = 1024;
    constexpr int maximumEncodedBytes = 8 * 1024 * 1024;
    if (record.sizeBytes < 0 || record.sizeBytes > maximumInputBytes) return {};
    QImageReader::setAllocationLimit(64);
    QImageReader reader(record.path);
    reader.setDecideFormatFromContent(true);
    const QByteArray format = reader.format().toLower();
    static const QList<QByteArray> allowedFormats = {"png", "jpeg", "jpg", "webp", "gif", "bmp"};
    if (!allowedFormats.contains(format)) return {};
    const QSize sourceSize = reader.size();
    if (!sourceSize.isValid() || sourceSize.width() <= 0 || sourceSize.height() <= 0
        || static_cast<qint64>(sourceSize.width()) * sourceSize.height() > maximumPixels) return {};
    if (sourceSize.width() > maximumSide || sourceSize.height() > maximumSide)
        reader.setScaledSize(sourceSize.scaled(maximumSide, maximumSide, Qt::KeepAspectRatio));
    const QImage image = reader.read();
    if (image.isNull() || static_cast<qint64>(image.width()) * image.height() > maximumPixels) return {};
    QByteArray encoded;
    QBuffer buffer(&encoded);
    if (!buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, "PNG")
        || encoded.size() > maximumEncodedBytes) return {};
    return QUrl(QStringLiteral("data:image/png;base64,") + QString::fromLatin1(encoded.toBase64()));
}

class JsonCommand final : public QObject {
public:
    using Callback = std::function<void(int, const QJsonObject &, const QString &)>;

    JsonCommand(const QString &program, const QStringList &arguments, int outputLimit,
                int timeoutMs, Callback callback, QObject *parent)
        : QObject(parent), outputLimit_(outputLimit), callback_(std::move(callback)) {
        timer_.setSingleShot(true);
        process_.setProgram(program);
        process_.setArguments(arguments);
        QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
        environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C.UTF-8"));
        environment.insert(QStringLiteral("LANG"), QStringLiteral("C.UTF-8"));
        process_.setProcessEnvironment(environment);

        connect(&process_, &QProcess::readyReadStandardOutput, this, [this]() {
            output_.append(process_.readAllStandardOutput());
            if (output_.size() > outputLimit_) fail(QStringLiteral("output-too-large"));
        });
        connect(&process_, &QProcess::readyReadStandardError, this, [this]() {
            if (errorOutput_.size() < 16 * 1024)
                errorOutput_.append(process_.readAllStandardError().left(16 * 1024 - errorOutput_.size()));
            else
                (void)process_.readAllStandardError();
        });
        connect(&process_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) fail(QStringLiteral("start-failed"));
        });
        connect(&process_, qOverload<int, QProcess::ExitStatus>(&QProcess::finished),
                this, [this](int exitCode, QProcess::ExitStatus status) {
            output_.append(process_.readAllStandardOutput());
            if (output_.size() > outputLimit_) {
                fail(QStringLiteral("output-too-large"));
                return;
            }
            if (status != QProcess::NormalExit) {
                fail(QStringLiteral("process-crashed"));
                return;
            }
            QJsonParseError parseError;
            const QJsonDocument document = QJsonDocument::fromJson(output_, &parseError);
            if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
                fail(QStringLiteral("invalid-json"));
                return;
            }
            complete(exitCode, document.object(), QString());
        });
        connect(&timer_, &QTimer::timeout, this, [this]() { fail(QStringLiteral("timeout")); });
        timer_.start(timeoutMs);
        process_.start();
    }

    ~JsonCommand() override {
        finished_ = true;
        timer_.stop();
        QObject::disconnect(&process_, nullptr, this, nullptr);
        QObject::disconnect(&timer_, nullptr, this, nullptr);
        if (process_.state() != QProcess::NotRunning) {
            process_.kill();
            (void)process_.waitForFinished(1000);
        }
    }

private:
    void fail(const QString &reason) {
        if (finished_) return;
        if (process_.state() != QProcess::NotRunning) process_.kill();
        complete(-1, QJsonObject(), reason);
    }

    void complete(int exitCode, const QJsonObject &object, const QString &reason) {
        if (finished_) return;
        finished_ = true;
        timer_.stop();
        Callback callback = std::move(callback_);
        callback(exitCode, object, reason);
        deleteLater();
    }

    QProcess process_;
    QTimer timer_;
    QByteArray output_;
    QByteArray errorOutput_;
    int outputLimit_ = 0;
    Callback callback_;
    bool finished_ = false;
};

} // namespace

ItemModel::ItemModel(QObject *parent) : QAbstractListModel(parent) {}

int ItemModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : visible_.size();
}

QVariant ItemModel::data(const QModelIndex &index, int role) const {
    const Record *record = recordAt(index.row());
    if (!record || index.column() != 0) return {};
    switch (role) {
    case NameRole: return record->name;
    case KindRole: return record->kind;
    case IconNameRole: return record->iconName;
    case SizeRole: return record->size;
    case SizeBytesRole: return record->sizeBytes;
    case ModifiedEpochRole: return record->modifiedEpoch;
    case NavigableRole: return record->navigable;
    case SelectedRole: return selectedPaths_.contains(record->path);
    default: return {};
    }
}

QHash<int, QByteArray> ItemModel::roleNames() const {
    return {
        {NameRole, "name"}, {KindRole, "kind"}, {IconNameRole, "iconName"},
        {SizeRole, "size"}, {SizeBytesRole, "sizeBytes"},
        {ModifiedEpochRole, "modifiedEpoch"}, {NavigableRole, "navigable"},
        {SelectedRole, "selected"}
    };
}

void ItemModel::replace(QVector<Record> records, bool truncated) {
    beginResetModel();
    records_ = std::move(records);
    selectedPaths_.clear();
    truncated_ = truncated;
    visible_.clear();
    for (int index = 0; index < records_.size(); ++index) {
        if (filter_.isEmpty() || records_[index].name.contains(filter_, Qt::CaseInsensitive))
            visible_.append(index);
    }
    endResetModel();
    emit selectionChanged();
}

void ItemModel::setFilter(const QString &filter) {
    const QString bounded = filter.left(255);
    if (filter_ == bounded) return;
    filter_ = bounded;
    rebuildVisible();
}

const ItemModel::Record *ItemModel::recordAt(int visibleRow) const {
    if (visibleRow < 0 || visibleRow >= visible_.size()) return nullptr;
    const int sourceRow = visible_.at(visibleRow);
    return sourceRow >= 0 && sourceRow < records_.size() ? &records_.at(sourceRow) : nullptr;
}

QVector<ItemModel::Record> ItemModel::selectedRecords() const {
    QVector<Record> selected;
    selected.reserve(selectedPaths_.size());
    for (const Record &record : records_) {
        if (selectedPaths_.contains(record.path)) selected.append(record);
    }
    return selected;
}

void ItemModel::select(int visibleRow, bool additive) {
    const Record *record = recordAt(visibleRow);
    if (!record) return;
    if (!additive) {
        const bool alreadyOnly = selectedPaths_.size() == 1 && selectedPaths_.contains(record->path);
        if (alreadyOnly) return;
        selectedPaths_.clear();
        selectedPaths_.insert(record->path);
    } else if (selectedPaths_.contains(record->path)) {
        selectedPaths_.remove(record->path);
    } else {
        selectedPaths_.insert(record->path);
    }
    emitAllChanged();
    emit selectionChanged();
}

void ItemModel::clearSelection() {
    if (selectedPaths_.isEmpty()) return;
    selectedPaths_.clear();
    emitAllChanged();
    emit selectionChanged();
}

int ItemModel::selectedCount() const { return selectedPaths_.size(); }
bool ItemModel::truncated() const { return truncated_; }

void ItemModel::rebuildVisible() {
    beginResetModel();
    visible_.clear();
    for (int index = 0; index < records_.size(); ++index) {
        if (filter_.isEmpty() || records_[index].name.contains(filter_, Qt::CaseInsensitive))
            visible_.append(index);
    }
    endResetModel();
}

void ItemModel::emitAllChanged() {
    if (!visible_.isEmpty())
        emit dataChanged(index(0, 0), index(visible_.size() - 1, 0), {SelectedRole});
}

PlaceModel::PlaceModel(QObject *parent) : QAbstractListModel(parent) {}

int PlaceModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : records_.size();
}

QVariant PlaceModel::data(const QModelIndex &index, int role) const {
    const Record *record = recordAt(index.row());
    if (!record || index.column() != 0) return {};
    switch (role) {
    case LabelIdRole: return QStringLiteral("synapse.files.place.") + record->id;
    case IconNameRole: return record->iconName;
    case AvailableRole: return record->available;
    case ActiveRole: return normalizedAbsolute(record->path) == normalizedAbsolute(activePath_);
    default: return {};
    }
}

QHash<int, QByteArray> PlaceModel::roleNames() const {
    return {{LabelIdRole, "labelId"}, {IconNameRole, "iconName"},
            {AvailableRole, "available"}, {ActiveRole, "active"}};
}

void PlaceModel::replace(QVector<Record> records) {
    beginResetModel();
    records_ = std::move(records);
    endResetModel();
}

const PlaceModel::Record *PlaceModel::recordAt(int row) const {
    return row >= 0 && row < records_.size() ? &records_.at(row) : nullptr;
}

void PlaceModel::setActivePath(const QString &path) {
    if (activePath_ == path) return;
    activePath_ = path;
    if (!records_.isEmpty()) emit dataChanged(index(0, 0), index(records_.size() - 1, 0), {ActiveRole});
}

FilesBackend::FilesBackend(QString backendPath, QString initialPath, bool showHidden, QObject *parent,
                           bool readOnly)
    : QObject(parent), backendPath_(std::move(backendPath)), initialPath_(std::move(initialPath)),
      items_(this), places_(this), showHidden_(showHidden), readOnly_(readOnly) {
    connect(&items_, &ItemModel::selectionChanged, this, [this]() {
        emit selectionChanged();
        const QVector<ItemModel::Record> selected = selectedRecords();
        if (selected.size() == 1) loadPreview(selected.first());
        else clearPreview();
    });
}

QAbstractItemModel *FilesBackend::items() { return &items_; }
QAbstractItemModel *FilesBackend::places() { return &places_; }
QString FilesBackend::currentPath() const { return currentPath_; }
QString FilesBackend::currentFolderName() const {
    if (currentPath_ == QStringLiteral("/")) return QStringLiteral("/");
    const QString name = QFileInfo(currentPath_).fileName();
    return name.isEmpty() ? currentPath_ : name;
}
QString FilesBackend::searchQuery() const { return searchQuery_; }
bool FilesBackend::showHidden() const { return showHidden_; }
bool FilesBackend::readOnly() const { return readOnly_; }
QString FilesBackend::viewMode() const { return viewMode_; }
bool FilesBackend::busy() const { return busyCount_ > 0; }
bool FilesBackend::mutationBusy() const { return mutationBusy_; }
bool FilesBackend::canGoBack() const { return historyIndex_ > 0; }
bool FilesBackend::canGoForward() const { return historyIndex_ >= 0 && historyIndex_ + 1 < history_.size(); }
bool FilesBackend::canGoUp() const { return !currentPath_.isEmpty() && currentPath_ != QStringLiteral("/"); }
int FilesBackend::selectedCount() const { return items_.selectedCount(); }
bool FilesBackend::canPaste() const {
    return !readOnly_ && !clipboardPaths_.isEmpty() && !currentPath_.isEmpty();
}
QString FilesBackend::statusMessageId() const { return statusMessageId_; }
QString FilesBackend::statusArgument() const { return statusArgument_; }
QString FilesBackend::previewName() const { return previewName_; }
QString FilesBackend::previewKind() const { return previewKind_; }
QString FilesBackend::previewSize() const { return previewSize_; }
QString FilesBackend::previewText() const { return previewText_; }
QString FilesBackend::previewIconName() const { return previewIconName_; }
QUrl FilesBackend::previewUrl() const { return previewUrl_; }
bool FilesBackend::planVisible() const { return pendingPlan_.valid; }
QString FilesBackend::planTitleId() const {
    return pendingPlan_.valid ? QStringLiteral("synapse.files.plan.") + pendingPlan_.action : QString();
}
QString FilesBackend::planAction() const { return pendingPlan_.action; }
QString FilesBackend::planDestination() const { return pendingPlan_.destinationDisplay; }
QString FilesBackend::planConfirmation() const { return pendingPlan_.typedConfirmation; }
int FilesBackend::planCount() const { return pendingPlan_.count; }
bool FilesBackend::planDestructive() const { return pendingPlan_.destructive; }

void FilesBackend::start() {
    if (started_) return;
    started_ = true;
    loadPlaces();
    loadDirectory(initialPath_.isEmpty() ? QDir::homePath() : initialPath_, HistoryMode::Initial);
}

bool FilesBackend::configureSession(const QStringList &history, int historyIndex,
                                    const QString &filter, const QString &viewMode) {
    if (started_ || filter.contains(QChar::Null) || filter.toUtf8().size() > 255
        || (viewMode != QStringLiteral("grid") && viewMode != QStringLiteral("list"))
        || history.size() > kMaximumHistoryEntries) return false;
    if (history.isEmpty()) {
        if (historyIndex != -1) return false;
    } else if (historyIndex < 0 || historyIndex >= history.size()) {
        return false;
    }
    for (const QString &path : history) {
        if (!validAbsolutePath(path) || normalizedAbsolute(path) != path) return false;
    }
    if (!history.isEmpty()
        && normalizedAbsolute(history.at(historyIndex)) != normalizedAbsolute(initialPath_)) return false;
    restoreHistory_ = history;
    restoreHistoryIndex_ = historyIndex;
    restoreSearch_ = filter;
    viewMode_ = viewMode;
    return true;
}

QStringList FilesBackend::historyForLayout() const { return history_; }
int FilesBackend::historyIndexForLayout() const { return historyIndex_; }

void FilesBackend::runJson(const QStringList &arguments, int outputLimit, int timeoutMs,
                           JsonCallback callback) {
    setBusyDelta(1);
    new JsonCommand(backendPath_, arguments, outputLimit, timeoutMs,
                    [this, callback = std::move(callback)](int exitCode, const QJsonObject &object,
                                                           const QString &reason) mutable {
        setBusyDelta(-1);
        callback(exitCode, object, reason);
    }, this);
}

void FilesBackend::loadPlaces() {
    runJson({QStringLiteral("places"), QStringLiteral("--format"), QStringLiteral("json")},
            128 * 1024, 3000,
            [this](int exitCode, const QJsonObject &object, const QString &reason) {
        QVector<PlaceModel::Record> records;
        if (!reason.isEmpty() || exitCode != 0 || !parsePlaces(object, &records)) {
            setStatus(QStringLiteral("synapse.files.status.contract-error"));
            return;
        }
        places_.replace(std::move(records));
        places_.setActivePath(currentPath_);
    });
}

void FilesBackend::loadDirectory(const QString &path, HistoryMode mode, int historyIndex) {
    const quint64 revision = ++listRevision_;
    QStringList arguments = {QStringLiteral("list"), path, QStringLiteral("--format"),
                             QStringLiteral("json"), QStringLiteral("--limit"),
                             QString::number(kMaximumItems)};
    if (showHidden_) arguments.append(QStringLiteral("--hidden"));
    runJson(arguments, 8 * 1024 * 1024, 8000,
            [this, revision, mode, historyIndex](int exitCode, const QJsonObject &object,
                                                 const QString &reason) {
        if (revision != listRevision_) return;
        QVector<ItemModel::Record> records;
        QString canonicalPath;
        bool truncated = false;
        const bool success = reason.isEmpty() && exitCode == 0
            && parseListing(object, &records, &canonicalPath, &truncated);
        if (!success) {
            setStatus(reason.isEmpty() ? QStringLiteral("synapse.files.status.contract-error")
                                       : QStringLiteral("synapse.files.status.backend-error"));
            if (!initialFinished_) {
                initialFinished_ = true;
                emit initialLoadFinished(false);
            }
            return;
        }

        if (mode == HistoryMode::Initial) {
            if (!restoreHistory_.isEmpty() && restoreHistoryIndex_ >= 0
                && restoreHistoryIndex_ < restoreHistory_.size()
                && normalizedAbsolute(restoreHistory_.at(restoreHistoryIndex_))
                    == normalizedAbsolute(canonicalPath)) {
                history_ = restoreHistory_;
                historyIndex_ = restoreHistoryIndex_;
            } else {
                history_ = {canonicalPath};
                historyIndex_ = 0;
            }
        } else if (mode == HistoryMode::Push) {
            if (historyIndex_ + 1 < history_.size())
                history_.erase(history_.begin() + historyIndex_ + 1, history_.end());
            if (history_.isEmpty() || history_.last() != canonicalPath) history_.append(canonicalPath);
            while (history_.size() > kMaximumHistoryEntries) history_.removeFirst();
            historyIndex_ = history_.size() - 1;
        } else if (mode == HistoryMode::Existing) {
            if (historyIndex < 0 || historyIndex >= history_.size()
                || normalizedAbsolute(history_.at(historyIndex)) != normalizedAbsolute(canonicalPath)) {
                setStatus(QStringLiteral("synapse.files.status.contract-error"));
                return;
            }
            historyIndex_ = historyIndex;
        }

        currentPath_ = canonicalPath;
        const QString nextSearch = mode == HistoryMode::Initial ? restoreSearch_ : QString();
        if (searchQuery_ != nextSearch) {
            searchQuery_ = nextSearch;
            emit searchQueryChanged();
        }
        items_.setFilter(searchQuery_);
        items_.replace(std::move(records), truncated);
        if (mode == HistoryMode::Initial) {
            restoreHistory_.clear();
            restoreHistoryIndex_ = -1;
            restoreSearch_.clear();
        }
        places_.setActivePath(currentPath_);
        setStatus(truncated ? QStringLiteral("synapse.files.status.truncated")
                            : QStringLiteral("synapse.files.status.items"),
                  QString::number(items_.rowCount()));
        emit navigationChanged();
        if (!initialFinished_) {
            initialFinished_ = true;
            emit initialLoadFinished(true);
        }
    });
}

void FilesBackend::refresh() {
    if (!currentPath_.isEmpty()) loadDirectory(currentPath_, HistoryMode::Refresh);
}

void FilesBackend::goBack() {
    if (canGoBack()) loadDirectory(history_.at(historyIndex_ - 1), HistoryMode::Existing, historyIndex_ - 1);
}

void FilesBackend::goForward() {
    if (canGoForward()) loadDirectory(history_.at(historyIndex_ + 1), HistoryMode::Existing, historyIndex_ + 1);
}

void FilesBackend::goUp() {
    if (!canGoUp()) return;
    QDir directory(currentPath_);
    if (directory.cdUp()) loadDirectory(directory.absolutePath(), HistoryMode::Push);
}

void FilesBackend::navigatePlace(int row) {
    const PlaceModel::Record *record = places_.recordAt(row);
    if (!record || !record->available) return;
    loadDirectory(record->path, HistoryMode::Push);
}

void FilesBackend::selectItem(int row, bool additive) { items_.select(row, additive); }

void FilesBackend::activateItem(int row) {
    const ItemModel::Record *record = items_.recordAt(row);
    if (!record) return;
    if (record->navigable) {
        loadDirectory(record->path, HistoryMode::Push);
        return;
    }
    items_.select(row, false);
    openSelected();
}

void FilesBackend::openSelected() {
    const QVector<ItemModel::Record> selected = selectedRecords();
    if (selected.size() != 1 || selected.first().navigable) return;
    runJson({QStringLiteral("open"), selected.first().path, QStringLiteral("--format"),
             QStringLiteral("json")}, 64 * 1024, 5000,
            [this](int exitCode, const QJsonObject &object, const QString &reason) {
        QString schema;
        QString messageId;
        const bool valid = reason.isEmpty()
            && boundedString(object, QStringLiteral("schema"), 96, &schema)
            && schema == QStringLiteral("synapse.files.open/v1")
            && object.value(QStringLiteral("ok")).isBool()
            && boundedString(object, QStringLiteral("messageId"), 128, &messageId)
            && messageId.startsWith(QStringLiteral("synapse.files.open."));
        if (!valid) {
            setStatus(QStringLiteral("synapse.files.status.contract-error"));
            return;
        }
        const bool ok = object.value(QStringLiteral("ok")).toBool();
        if ((ok && exitCode != 0) || (!ok && exitCode == 0)) {
            setStatus(QStringLiteral("synapse.files.status.contract-error"));
            return;
        }
        setStatus(messageId);
    });
}

void FilesBackend::setSearchQuery(const QString &query) {
    const QString bounded = query.left(255);
    if (searchQuery_ == bounded) return;
    searchQuery_ = bounded;
    items_.setFilter(searchQuery_);
    emit searchQueryChanged();
    setStatus(items_.truncated() ? QStringLiteral("synapse.files.status.truncated")
                                 : QStringLiteral("synapse.files.status.items"),
              QString::number(items_.rowCount()));
}

void FilesBackend::setViewMode(const QString &mode) {
    if ((mode != QStringLiteral("grid") && mode != QStringLiteral("list"))
        || viewMode_ == mode) return;
    viewMode_ = mode;
    emit viewModeChanged();
}

void FilesBackend::toggleHidden() {
    showHidden_ = !showHidden_;
    emit showHiddenChanged();
    refresh();
}

QVector<ItemModel::Record> FilesBackend::selectedRecords() const { return items_.selectedRecords(); }

bool FilesBackend::rejectReadOnlyMutation() {
    if (!readOnly_) return false;
    setStatus(QStringLiteral("synapse.files.status.invalid-operation"));
    return true;
}

void FilesBackend::copySelected() {
    if (rejectReadOnlyMutation()) return;
    const QVector<ItemModel::Record> selected = selectedRecords();
    if (selected.isEmpty()) return;
    clipboardPaths_.clear();
    for (const ItemModel::Record &record : selected) clipboardPaths_.append(record.path);
    clipboardMove_ = false;
    emit clipboardChanged();
    setStatus(QStringLiteral("synapse.files.status.copied"), QString::number(selected.size()));
}

void FilesBackend::cutSelected() {
    if (rejectReadOnlyMutation()) return;
    const QVector<ItemModel::Record> selected = selectedRecords();
    if (selected.isEmpty()) return;
    clipboardPaths_.clear();
    for (const ItemModel::Record &record : selected) clipboardPaths_.append(record.path);
    clipboardMove_ = true;
    emit clipboardChanged();
    setStatus(QStringLiteral("synapse.files.status.cut"), QString::number(selected.size()));
}

void FilesBackend::pasteClipboard() {
    if (rejectReadOnlyMutation() || !canPaste()) return;
    beginPlan(clipboardMove_ ? QStringLiteral("move") : QStringLiteral("copy"),
              clipboardPaths_, currentPath_, currentPath_, true, clipboardMove_);
}

bool FilesBackend::validateLeafName(const QString &name) const {
    const QByteArray encoded = name.toUtf8();
    return !name.isEmpty() && name != QStringLiteral(".") && name != QStringLiteral("..")
        && !name.contains(QLatin1Char('/')) && !name.contains(QChar::Null)
        && encoded.size() <= kMaximumNameBytes;
}

void FilesBackend::requestCreateFolder(const QString &name) {
    if (rejectReadOnlyMutation()) return;
    if (!validateLeafName(name)) {
        setStatus(QStringLiteral("synapse.files.status.invalid-name"));
        return;
    }
    const QString path = QDir(currentPath_).absoluteFilePath(name);
    beginPlan(QStringLiteral("mkdir"), {path}, QString(), path, false);
}

void FilesBackend::requestCreateFile(const QString &name) {
    if (rejectReadOnlyMutation()) return;
    if (!validateLeafName(name)) {
        setStatus(QStringLiteral("synapse.files.status.invalid-name"));
        return;
    }
    const QString path = QDir(currentPath_).absoluteFilePath(name);
    beginPlan(QStringLiteral("touch"), {path}, QString(), path, false);
}

void FilesBackend::requestRename(const QString &name) {
    if (rejectReadOnlyMutation()) return;
    const QVector<ItemModel::Record> selected = selectedRecords();
    if (selected.size() != 1 || !validateLeafName(name)) {
        setStatus(QStringLiteral("synapse.files.status.invalid-name"));
        return;
    }
    const QString destination = QFileInfo(selected.first().path).dir().absoluteFilePath(name);
    beginPlan(QStringLiteral("rename"), {selected.first().path}, name, destination, true);
}

void FilesBackend::requestTrash() {
    if (rejectReadOnlyMutation()) return;
    const QVector<ItemModel::Record> selected = selectedRecords();
    if (selected.isEmpty()) return;
    QStringList paths;
    for (const ItemModel::Record &record : selected) paths.append(record.path);
    beginPlan(QStringLiteral("trash"), paths, QString(), QString(), false);
}

void FilesBackend::beginPlan(const QString &action, const QStringList &sources,
                             const QString &destinationArgument, const QString &destinationDisplay,
                             bool hasDestination, bool clipboardMove) {
    if (rejectReadOnlyMutation()) return;
    static const QSet<QString> allowed = {QStringLiteral("mkdir"), QStringLiteral("touch"),
        QStringLiteral("rename"), QStringLiteral("copy"), QStringLiteral("move"),
        QStringLiteral("trash")};
    if (!allowed.contains(action) || sources.isEmpty() || sources.size() > kMaximumOperands
        || pendingPlan_.valid || mutationBusy_) {
        setStatus(QStringLiteral("synapse.files.status.invalid-operation"));
        return;
    }
    PendingPlan expected;
    expected.action = action;
    expected.sources = sources;
    expected.destinationArgument = destinationArgument;
    expected.destinationDisplay = destinationDisplay;
    expected.hasDestination = hasDestination;
    expected.count = sources.size();
    expected.clipboardMove = clipboardMove;
    expected.contextRevision = listRevision_;
    setMutationBusy(true);
    runJson(planArguments(expected, false), 1024 * 1024, 8000,
            [this, expected](int exitCode, const QJsonObject &object, const QString &reason) {
        setMutationBusy(false);
        PendingPlan validated;
        if (expected.contextRevision != listRevision_) {
            setStatus(QStringLiteral("synapse.files.status.plan-stale"));
            return;
        }
        if (!reason.isEmpty() || exitCode != 0 || !validatePlan(object, expected, &validated)) {
            setStatus(QStringLiteral("synapse.files.status.plan-failed"));
            return;
        }
        pendingPlan_ = validated;
        emit planChanged();
    });
}

bool FilesBackend::validatePlan(const QJsonObject &object, const PendingPlan &expected,
                                PendingPlan *validated) const {
    QString schema;
    QString phase;
    QString action;
    QString token;
    if (!boundedString(object, QStringLiteral("schema"), 96, &schema)
        || schema != QStringLiteral("synapse.files.plan/v1")
        || !boundedString(object, QStringLiteral("phase"), 16, &phase)
        || phase != QStringLiteral("plan")
        || !boundedString(object, QStringLiteral("action"), 16, &action)
        || action != expected.action
        || !object.value(QStringLiteral("destructive")).isBool()
        || !boundedString(object, QStringLiteral("confirmation"), 96, &token)
        || !object.value(QStringLiteral("appliedCount")).isDouble()
        || object.value(QStringLiteral("appliedCount")).toInt(-1) != 0
        || !object.value(QStringLiteral("trashIds")).isArray()
        || !object.value(QStringLiteral("trashIds")).toArray().isEmpty()) return false;

    const QJsonValue sourceValue = object.value(QStringLiteral("sources"));
    if (!sourceValue.isArray()) return false;
    const QJsonArray sources = sourceValue.toArray();
    if (sources.size() != expected.sources.size()) return false;
    for (int index = 0; index < sources.size(); ++index) {
        if (!sources.at(index).isString()
            || normalizedAbsolute(sources.at(index).toString())
                != normalizedAbsolute(expected.sources.at(index))) return false;
    }

    const QJsonValue destination = object.value(QStringLiteral("destination"));
    if (expected.hasDestination) {
        if (!destination.isString()
            || normalizedAbsolute(destination.toString())
                != normalizedAbsolute(expected.destinationDisplay)) return false;
    } else if (!destination.isNull()) {
        return false;
    }

    const QRegularExpression tokenPattern(QStringLiteral("^")
        + QRegularExpression::escape(expected.action + QLatin1Char(':')
                                     + QString::number(expected.count) + QLatin1Char(':'))
        + QStringLiteral("[0-9a-f]{16}$"));
    if (!tokenPattern.match(token).hasMatch()) return false;

    *validated = expected;
    validated->valid = true;
    validated->confirmationToken = token;
    validated->destructive = object.value(QStringLiteral("destructive")).toBool();
    validated->typedConfirmation = validated->destructive
        ? expected.action.toUpper() + QLatin1Char(' ') + QString::number(expected.count)
        : QString();
    return true;
}

bool FilesBackend::validateApply(const QJsonObject &object, const PendingPlan &expected) const {
    QString schema;
    QString phase;
    QString action;
    QString token;
    if (!boundedString(object, QStringLiteral("schema"), 96, &schema)
        || schema != QStringLiteral("synapse.files.apply/v1")
        || !boundedString(object, QStringLiteral("phase"), 16, &phase)
        || phase != QStringLiteral("apply")
        || !boundedString(object, QStringLiteral("action"), 16, &action)
        || action != expected.action
        || !object.value(QStringLiteral("destructive")).isBool()
        || object.value(QStringLiteral("destructive")).toBool() != expected.destructive
        || !boundedString(object, QStringLiteral("confirmation"), 96, &token)
        || token != expected.confirmationToken
        || !object.value(QStringLiteral("appliedCount")).isDouble()
        || object.value(QStringLiteral("appliedCount")).toInt(-1) != expected.count) return false;

    const QJsonValue sourceValue = object.value(QStringLiteral("sources"));
    if (!sourceValue.isArray()) return false;
    const QJsonArray sources = sourceValue.toArray();
    if (sources.size() != expected.sources.size()) return false;
    for (int index = 0; index < sources.size(); ++index) {
        if (!sources.at(index).isString()
            || normalizedAbsolute(sources.at(index).toString())
                != normalizedAbsolute(expected.sources.at(index))) return false;
    }

    const QJsonValue destination = object.value(QStringLiteral("destination"));
    if (expected.hasDestination) {
        if (!destination.isString()
            || normalizedAbsolute(destination.toString())
                != normalizedAbsolute(expected.destinationDisplay)) return false;
    } else if (!destination.isNull()) {
        return false;
    }
    return object.value(QStringLiteral("trashIds")).isArray();
}

QStringList FilesBackend::planArguments(const PendingPlan &plan, bool apply) const {
    QStringList arguments = {apply ? QStringLiteral("apply") : QStringLiteral("plan"), plan.action};
    arguments.append(plan.sources);
    if (plan.hasDestination)
        arguments.append({QStringLiteral("--to"), plan.destinationArgument});
    if (apply)
        arguments.append({QStringLiteral("--confirm"), plan.confirmationToken});
    arguments.append({QStringLiteral("--format"), QStringLiteral("json")});
    return arguments;
}

void FilesBackend::applyPendingPlan(const QString &typedConfirmation) {
    if (rejectReadOnlyMutation() || !pendingPlan_.valid || mutationBusy_) return;
    if (pendingPlan_.contextRevision != listRevision_) {
        clearPlan();
        setStatus(QStringLiteral("synapse.files.status.plan-stale"));
        return;
    }
    if (pendingPlan_.destructive && typedConfirmation != pendingPlan_.typedConfirmation) {
        setStatus(QStringLiteral("synapse.files.status.confirmation-mismatch"));
        return;
    }
    const PendingPlan applying = pendingPlan_;
    setMutationBusy(true);
    runJson(planArguments(applying, true), 1024 * 1024, 15000,
            [this, applying](int exitCode, const QJsonObject &object, const QString &reason) {
        setMutationBusy(false);
        const bool valid = reason.isEmpty() && exitCode == 0
            && validateApply(object, applying);
        clearPlan();
        if (!valid) {
            setStatus(QStringLiteral("synapse.files.status.apply-failed"));
            refresh();
            return;
        }
        if (applying.clipboardMove) {
            clipboardPaths_.clear();
            clipboardMove_ = false;
            emit clipboardChanged();
        }
        items_.clearSelection();
        setStatus(QStringLiteral("synapse.files.status.applied"), QString::number(applying.count));
        refresh();
    });
}

void FilesBackend::cancelPendingPlan() {
    if (!mutationBusy_) clearPlan();
}

void FilesBackend::clearPlan() {
    if (!pendingPlan_.valid) return;
    pendingPlan_ = PendingPlan();
    emit planChanged();
}

void FilesBackend::loadPreview(const ItemModel::Record &record) {
    const quint64 revision = ++previewRevision_;
    previewName_ = record.name;
    previewKind_ = record.kind;
    previewSize_ = record.size;
    previewText_.clear();
    previewIconName_ = record.iconName;
    previewUrl_ = QUrl();
    emit previewChanged();
    runJson({QStringLiteral("preview"), record.path, QStringLiteral("--format"),
             QStringLiteral("json")}, 256 * 1024, 5000,
            [this, revision, record](int exitCode, const QJsonObject &object, const QString &reason) {
        if (revision != previewRevision_) return;
        if (!reason.isEmpty() || exitCode != 0 || !parsePreview(object, record)) {
            previewText_.clear();
            previewUrl_ = QUrl();
            emit previewChanged();
        }
    });
}

void FilesBackend::clearPreview() {
    ++previewRevision_;
    previewName_.clear();
    previewKind_.clear();
    previewSize_.clear();
    previewText_.clear();
    previewIconName_.clear();
    previewUrl_ = QUrl();
    emit previewChanged();
}

bool FilesBackend::parseListing(const QJsonObject &object, QVector<ItemModel::Record> *records,
                                QString *canonicalPath, bool *truncated) const {
    QString schema;
    QString path;
    if (!boundedString(object, QStringLiteral("schema"), 96, &schema)
        || schema != QStringLiteral("synapse.files.list/v1")
        || !boundedString(object, QStringLiteral("path"), kMaximumPathBytes - 1, &path)
        || !validAbsolutePath(path)
        || !object.value(QStringLiteral("truncated")).isBool()) return false;
    const QJsonValue values = object.value(QStringLiteral("items"));
    const QJsonValue returnedCount = object.value(QStringLiteral("returnedCount"));
    if (!values.isArray() || !returnedCount.isDouble()) return false;
    const QJsonArray items = values.toArray();
    if (items.size() > kMaximumItems || returnedCount.toInt(-1) != items.size()) return false;

    QVector<ItemModel::Record> parsed;
    parsed.reserve(items.size());
    QSet<QString> names;
    static const QSet<QString> kinds = {QStringLiteral("directory"), QStringLiteral("file"),
        QStringLiteral("symlink"), QStringLiteral("character-device"),
        QStringLiteral("block-device"), QStringLiteral("fifo"), QStringLiteral("socket"),
        QStringLiteral("other")};
    for (const QJsonValue &value : items) {
        if (!value.isObject()) return false;
        const QJsonObject item = value.toObject();
        ItemModel::Record record;
        if (!boundedString(item, QStringLiteral("name"), kMaximumNameBytes, &record.name)
            || record.name.isEmpty() || record.name == QStringLiteral(".")
            || record.name == QStringLiteral("..") || record.name.contains(QLatin1Char('/'))
            || !boundedString(item, QStringLiteral("path"), kMaximumPathBytes - 1, &record.path)
            || !validAbsolutePath(record.path)
            || !boundedString(item, QStringLiteral("kind"), 32, &record.kind)
            || !kinds.contains(record.kind)
            || !boundedString(item, QStringLiteral("icon"), 96, &record.iconName)
            || !validIconName(record.iconName)
            || !boundedString(item, QStringLiteral("size"), 64, &record.size)
            || !item.value(QStringLiteral("sizeBytes")).isDouble()
            || !item.value(QStringLiteral("modifiedEpoch")).isDouble()
            || !item.value(QStringLiteral("navigable")).isBool()) return false;
        const QString expectedPath = path == QStringLiteral("/")
            ? path + record.name : path + QLatin1Char('/') + record.name;
        if (record.path != expectedPath || names.contains(record.name)) return false;
        record.sizeBytes = static_cast<qint64>(item.value(QStringLiteral("sizeBytes")).toDouble());
        record.modifiedEpoch = static_cast<qint64>(item.value(QStringLiteral("modifiedEpoch")).toDouble());
        record.navigable = item.value(QStringLiteral("navigable")).toBool();
        names.insert(record.name);
        parsed.append(std::move(record));
    }
    *records = std::move(parsed);
    *canonicalPath = path;
    *truncated = object.value(QStringLiteral("truncated")).toBool();
    return true;
}

bool FilesBackend::parsePlaces(const QJsonObject &object, QVector<PlaceModel::Record> *records) const {
    QString schema;
    if (!boundedString(object, QStringLiteral("schema"), 96, &schema)
        || schema != QStringLiteral("synapse.files.places/v1")
        || !object.value(QStringLiteral("items")).isArray()) return false;
    const QJsonArray items = object.value(QStringLiteral("items")).toArray();
    if (items.size() > 16) return false;
    static const QSet<QString> allowedIds = {QStringLiteral("home"), QStringLiteral("desktop"),
        QStringLiteral("documents"), QStringLiteral("downloads"), QStringLiteral("pictures"),
        QStringLiteral("root"), QStringLiteral("trash"), QStringLiteral("temporary")};
    QVector<PlaceModel::Record> parsed;
    QSet<QString> ids;
    for (const QJsonValue &value : items) {
        if (!value.isObject()) return false;
        const QJsonObject item = value.toObject();
        PlaceModel::Record record;
        if (!boundedString(item, QStringLiteral("id"), 32, &record.id)
            || !allowedIds.contains(record.id) || ids.contains(record.id)
            || !boundedString(item, QStringLiteral("path"), kMaximumPathBytes - 1, &record.path)
            || !validAbsolutePath(record.path)
            || !boundedString(item, QStringLiteral("icon"), 96, &record.iconName)
            || !validIconName(record.iconName)
            || !item.value(QStringLiteral("available")).isBool()) return false;
        record.available = item.value(QStringLiteral("available")).toBool();
        ids.insert(record.id);
        parsed.append(std::move(record));
    }
    *records = std::move(parsed);
    return true;
}

bool FilesBackend::parsePreview(const QJsonObject &object, const ItemModel::Record &record) {
    QString schema;
    QString path;
    QString kind;
    QString icon;
    QString size;
    QString preview;
    if (!boundedString(object, QStringLiteral("schema"), 96, &schema)
        || schema != QStringLiteral("synapse.files.preview/v1")
        || !boundedString(object, QStringLiteral("path"), kMaximumPathBytes - 1, &path)
        || !validAbsolutePath(path)
        || !boundedString(object, QStringLiteral("kind"), 32, &kind)
        || !boundedString(object, QStringLiteral("icon"), 96, &icon)
        || !validIconName(icon)
        || !boundedString(object, QStringLiteral("size"), 64, &size)
        || !object.value(QStringLiteral("binary")).isBool()
        || !boundedString(object, QStringLiteral("preview"), kMaximumPreviewBytes, &preview)) return false;
    if (record.kind != QStringLiteral("symlink") && path != record.path) return false;
    previewName_ = record.name;
    previewKind_ = kind;
    previewSize_ = size;
    previewIconName_ = icon;
    previewText_ = object.value(QStringLiteral("binary")).toBool() ? QString() : preview;
    previewUrl_ = icon == QStringLiteral("image-x-generic")
        && record.kind == QStringLiteral("file") ? boundedImageDataUrl(record) : QUrl();
    emit previewChanged();
    return true;
}

void FilesBackend::setStatus(const QString &messageId, const QString &argument) {
    statusMessageId_ = messageId;
    statusArgument_ = argument;
    emit statusChanged();
}

void FilesBackend::setBusyDelta(int delta) {
    const bool wasBusy = busy();
    busyCount_ = std::max(0, busyCount_ + delta);
    if (wasBusy != busy()) emit busyChanged();
}

void FilesBackend::setMutationBusy(bool busyValue) {
    if (mutationBusy_ == busyValue) return;
    mutationBusy_ = busyValue;
    emit mutationBusyChanged();
}
