// SPDX-License-Identifier: MIT
#include "backend.h"

#include <QBuffer>
#include <QCoreApplication>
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
constexpr int kMaximumTreeDepth = 12;
constexpr int kMaximumTreeExpandedDirectories = 32;
constexpr int kMaximumTreeCachedItems = 8192;

bool boundedString(const QJsonObject &object, const QString &key, int maximumBytes,
                   QString *value) {
    const QJsonValue candidate = object.value(key);
    if (!candidate.isString()) return false;
    const QString text = candidate.toString();
    if (text.contains(QChar::Null) || text.toUtf8().size() > maximumBytes) return false;
    *value = text;
    return true;
}

bool exactJsonInteger(const QJsonValue &value, qint64 minimum, qint64 maximum,
                      qint64 *result) {
    if (!value.isDouble() || !result) return false;
    const qint64 integer = value.toInteger(minimum - 1);
    if (integer < minimum || integer > maximum ||
        value.toDouble() != static_cast<double>(integer)) return false;
    *result = integer;
    return true;
}

bool validAbsolutePath(const QString &path) {
    return !path.isEmpty() && path.startsWith(QLatin1Char('/'))
        && !path.contains(QChar::Null) && path.toUtf8().size() < kMaximumPathBytes;
}

bool validNormalizedAbsolutePath(const QString &path) {
    if (!validAbsolutePath(path) || QDir::cleanPath(path) != path) return false;
    for (int index = 0; index < path.size(); ++index) {
        const QChar value = path.at(index);
        if (value.isHighSurrogate()) {
            if (index + 1 >= path.size() || !path.at(index + 1).isLowSurrogate()) return false;
            ++index;
        } else if (value.isLowSurrogate() || value.unicode() < 0x20
                   || value.unicode() == 0x7f) {
            return false;
        }
    }
    return true;
}

bool validLeafContract(const QString &name) {
    if (name.isEmpty() || name == QStringLiteral(".") || name == QStringLiteral("..")
        || name.contains(QLatin1Char('/')) || name.contains(QChar::Null)
        || name.toUtf8().size() > kMaximumNameBytes) return false;
    for (int index = 0; index < name.size(); ++index) {
        const QChar value = name.at(index);
        if (value.isHighSurrogate()) {
            if (index + 1 >= name.size() || !name.at(index + 1).isLowSurrogate()) return false;
            ++index;
        } else if (value.isLowSurrogate() || value.unicode() < 0x20 || value.unicode() == 0x7f) {
            return false;
        }
    }
    return true;
}

QString pathParent(const QString &path) {
    const int slash = path.lastIndexOf(QLatin1Char('/'));
    return slash == 0 ? QStringLiteral("/") : path.left(slash);
}

QString expectedBatchDestinationName(const QString &sourceName, const QString &rule,
                                     const QString &text, const QString &match,
                                     const QString &replacement) {
    QString destination;
    if (rule == QStringLiteral("prefix")) {
        destination = text + sourceName;
    } else if (rule == QStringLiteral("suffix")) {
        const int dot = sourceName.lastIndexOf(QLatin1Char('.'));
        destination = dot > 0 && dot + 1 < sourceName.size()
            ? sourceName.left(dot) + text + sourceName.mid(dot)
            : sourceName + text;
    } else {
        destination = sourceName;
        destination.replace(match, replacement, Qt::CaseSensitive);
    }
    return destination;
}

bool validIconName(const QString &icon) {
    static const QRegularExpression expression(
        QStringLiteral("^[A-Za-z0-9][A-Za-z0-9._-]{0,95}$"));
    return expression.match(icon).hasMatch();
}

bool validViewMode(const QString &mode) {
    static const QSet<QString> modes = {
        QStringLiteral("grid"), QStringLiteral("list"), QStringLiteral("details"),
        QStringLiteral("columns"), QStringLiteral("tree"), QStringLiteral("miller")};
    return modes.contains(mode);
}

bool validGroupMode(const QString &mode) {
    return mode == QStringLiteral("none") || mode == QStringLiteral("kind");
}

bool validDensityMode(const QString &mode) {
    return mode == QStringLiteral("compact") || mode == QStringLiteral("comfortable")
        || mode == QStringLiteral("spacious");
}

bool validThumbnailSize(int size) { return size == 48 || size == 64 || size == 80; }

QString normalizedAbsolute(const QString &path) {
    return QDir::cleanPath(path);
}

bool sameItemRecord(const ItemModel::Record &left, const ItemModel::Record &right) {
    return left.name == right.name && left.path == right.path && left.kind == right.kind
        && left.iconName == right.iconName && left.size == right.size
        && left.sizeBytes == right.sizeBytes && left.modifiedEpoch == right.modifiedEpoch
        && left.permissions == right.permissions && left.owner == right.owner
        && left.allocatedSize == right.allocatedSize
        && left.allocatedBytes == right.allocatedBytes && left.linkCount == right.linkCount
        && left.inode == right.inode
        && left.occupationLogicalSize == right.occupationLogicalSize
        && left.occupationAllocatedSize == right.occupationAllocatedSize
        && left.occupationSharePermille == right.occupationSharePermille
        && left.occupationFileCount == right.occupationFileCount
        && left.occupationDirectoryCount == right.occupationDirectoryCount
        && left.occupationReady == right.occupationReady
        && left.occupationComplete == right.occupationComplete
        && left.navigable == right.navigable;
}

bool sameItemRecords(const QVector<ItemModel::Record> &left,
                     const QVector<ItemModel::Record> &right) {
    if (left.size() != right.size()) return false;
    for (int index = 0; index < left.size(); ++index) {
        if (!sameItemRecord(left.at(index), right.at(index))) return false;
    }
    return true;
}

bool sameTreeRecord(const TreeRowModel::Record &left, const TreeRowModel::Record &right) {
    return left.name == right.name && left.path == right.path
        && left.iconName == right.iconName && left.depth == right.depth
        && left.guideMask == right.guideMask && left.expandable == right.expandable
        && left.expanded == right.expanded && left.current == right.current
        && left.lastSibling == right.lastSibling
        && left.branchContinues == right.branchContinues;
}

bool sameTreeRecords(const QVector<TreeRowModel::Record> &left,
                     const QVector<TreeRowModel::Record> &right) {
    if (left.size() != right.size()) return false;
    for (int index = 0; index < left.size(); ++index) {
        if (!sameTreeRecord(left.at(index), right.at(index))) return false;
    }
    return true;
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

    void cancel() { fail(QStringLiteral("cancelled")); }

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
    case PermissionsRole: return record->permissions;
    case OwnerRole: return record->owner;
    case AllocatedSizeRole: return record->allocatedSize;
    case AllocatedBytesRole: return record->allocatedBytes;
    case LinkCountRole: return record->linkCount;
    case InodeRole: return record->inode;
    case OccupationLogicalSizeRole: return record->occupationLogicalSize;
    case OccupationAllocatedSizeRole: return record->occupationAllocatedSize;
    case OccupationSharePermilleRole: return record->occupationSharePermille;
    case OccupationFileCountRole: return record->occupationFileCount;
    case OccupationDirectoryCountRole: return record->occupationDirectoryCount;
    case OccupationReadyRole: return record->occupationReady;
    case OccupationCompleteRole: return record->occupationComplete;
    case NavigableRole: return record->navigable;
    case SelectedRole: return selectedPaths_.contains(record->path);
    case GroupIdRole: return groupIdFor(*record);
    case GroupStartRole: {
        if (groupMode_ == QStringLiteral("none")) return false;
        const int row = index.row();
        const Record *previous = row > 0 ? recordAt(row - 1) : nullptr;
        return !previous || groupIdFor(*previous) != groupIdFor(*record);
    }
    default: return {};
    }
}

QHash<int, QByteArray> ItemModel::roleNames() const {
    return {
        {NameRole, "name"}, {KindRole, "kind"}, {IconNameRole, "iconName"},
        {SizeRole, "size"}, {SizeBytesRole, "sizeBytes"},
        {ModifiedEpochRole, "modifiedEpoch"}, {PermissionsRole, "permissions"},
        {OwnerRole, "owner"}, {AllocatedSizeRole, "allocatedSize"},
        {AllocatedBytesRole, "allocatedBytes"}, {LinkCountRole, "linkCount"},
        {InodeRole, "inode"}, {OccupationLogicalSizeRole, "occupationLogicalSize"},
        {OccupationAllocatedSizeRole, "occupationAllocatedSize"},
        {OccupationSharePermilleRole, "occupationSharePermille"},
        {OccupationFileCountRole, "occupationFileCount"},
        {OccupationDirectoryCountRole, "occupationDirectoryCount"},
        {OccupationReadyRole, "occupationReady"},
        {OccupationCompleteRole, "occupationComplete"},
        {NavigableRole, "navigable"}, {SelectedRole, "selected"},
        {GroupIdRole, "groupId"}, {GroupStartRole, "groupStart"}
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
    if (groupMode_ == QStringLiteral("kind")) {
        std::stable_sort(visible_.begin(), visible_.end(), [this](int left, int right) {
            const Record &a = records_.at(left);
            const Record &b = records_.at(right);
            const int aRank = groupRank(a);
            const int bRank = groupRank(b);
            if (aRank != bRank) return aRank < bRank;
            return a.name.toUtf8() < b.name.toUtf8();
        });
    }
    endResetModel();
    emit selectionChanged();
}

void ItemModel::replaceOccupation(const QVector<OccupationProjection> &records) {
    QHash<QString, OccupationProjection> byPath;
    byPath.reserve(records.size());
    for (const OccupationProjection &record : records)
        byPath.insert(record.path, record);
    for (Record &record : records_) {
        const auto match = byPath.constFind(record.path);
        if (match == byPath.cend()) {
            record.occupationLogicalSize.clear();
            record.occupationAllocatedSize.clear();
            record.occupationSharePermille = 0;
            record.occupationFileCount = 0;
            record.occupationDirectoryCount = 0;
            record.occupationReady = false;
            record.occupationComplete = false;
            continue;
        }
        record.occupationLogicalSize = match->logicalSize;
        record.occupationAllocatedSize = match->allocatedSize;
        record.occupationSharePermille = match->sharePermille;
        record.occupationFileCount = match->fileCount;
        record.occupationDirectoryCount = match->directoryCount;
        record.occupationReady = true;
        record.occupationComplete = match->complete;
    }
    if (!visible_.isEmpty()) {
        emit dataChanged(index(0, 0), index(visible_.size() - 1, 0),
                         {OccupationLogicalSizeRole, OccupationAllocatedSizeRole,
                          OccupationSharePermilleRole, OccupationFileCountRole,
                          OccupationDirectoryCountRole, OccupationReadyRole,
                          OccupationCompleteRole});
    }
}

void ItemModel::clearOccupation() {
    replaceOccupation({});
}

void ItemModel::setFilter(const QString &filter) {
    const QString bounded = filter.left(255);
    if (filter_ == bounded) return;
    filter_ = bounded;
    rebuildVisible();
}

void ItemModel::setGroupMode(const QString &mode) {
    if (!validGroupMode(mode) || groupMode_ == mode) return;
    groupMode_ = mode;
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

bool ItemModel::selectPath(const QString &path) {
    for (int row = 0; row < visible_.size(); ++row) {
        const Record *record = recordAt(row);
        if (record && record->path == path) {
            select(row, false);
            return true;
        }
    }
    return false;
}

void ItemModel::clearSelection() {
    if (selectedPaths_.isEmpty()) return;
    selectedPaths_.clear();
    emitAllChanged();
    emit selectionChanged();
}

int ItemModel::selectedCount() const { return selectedPaths_.size(); }
bool ItemModel::truncated() const { return truncated_; }
const QVector<ItemModel::Record> &ItemModel::records() const { return records_; }

void ItemModel::rebuildVisible() {
    beginResetModel();
    visible_.clear();
    for (int index = 0; index < records_.size(); ++index) {
        if (filter_.isEmpty() || records_[index].name.contains(filter_, Qt::CaseInsensitive))
            visible_.append(index);
    }
    if (groupMode_ == QStringLiteral("kind")) {
        std::stable_sort(visible_.begin(), visible_.end(), [this](int left, int right) {
            const Record &a = records_.at(left);
            const Record &b = records_.at(right);
            const int aRank = groupRank(a);
            const int bRank = groupRank(b);
            if (aRank != bRank) return aRank < bRank;
            return a.name.toUtf8() < b.name.toUtf8();
        });
    }
    endResetModel();
}

QString ItemModel::groupIdFor(const Record &record) const {
    if (groupMode_ == QStringLiteral("none")) return {};
    if (record.navigable || record.kind == QStringLiteral("directory"))
        return QStringLiteral("folders");
    if (record.iconName == QStringLiteral("file-image")
        || record.iconName == QStringLiteral("image-x-generic")) return QStringLiteral("images");
    if (record.iconName == QStringLiteral("file-video")
        || record.iconName == QStringLiteral("video-x-generic")) return QStringLiteral("videos");
    if (record.iconName == QStringLiteral("file-audio")
        || record.iconName == QStringLiteral("audio-x-generic")) return QStringLiteral("audio");
    if (record.iconName == QStringLiteral("file-archive")
        || record.iconName == QStringLiteral("package-x-generic")
        || record.iconName == QStringLiteral("application-x-archive"))
        return QStringLiteral("archives");
    static const QRegularExpression codeSuffix(
        QStringLiteral("\\.(c|cc|cpp|cxx|h|hh|hpp|py|js|ts|java|kt|rs|go|sh|qml|json|toml|yaml|yml)$"),
        QRegularExpression::CaseInsensitiveOption);
    if (record.iconName == QStringLiteral("file-code")
        || record.iconName == QStringLiteral("file-config")
        || record.iconName == QStringLiteral("file-executable")
        || codeSuffix.match(record.name).hasMatch()) return QStringLiteral("code");
    if (record.kind == QStringLiteral("file")) return QStringLiteral("documents");
    return QStringLiteral("other");
}

int ItemModel::groupRank(const Record &record) const {
    const QString id = groupIdFor(record);
    if (id == QStringLiteral("folders")) return 0;
    if (id == QStringLiteral("images")) return 1;
    if (id == QStringLiteral("videos")) return 2;
    if (id == QStringLiteral("audio")) return 3;
    if (id == QStringLiteral("archives")) return 4;
    if (id == QStringLiteral("code")) return 5;
    if (id == QStringLiteral("documents")) return 6;
    return 7;
}

void ItemModel::emitAllChanged() {
    if (!visible_.isEmpty())
        emit dataChanged(index(0, 0), index(visible_.size() - 1, 0), {SelectedRole});
}

MillerColumnModel::MillerColumnModel(QObject *parent) : QAbstractListModel(parent) {}

MillerColumnModel::~MillerColumnModel() { clear(); }

int MillerColumnModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : columns_.size();
}

QVariant MillerColumnModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.column() != 0 || index.row() < 0 ||
        index.row() >= columns_.size())
        return {};
    const Column &column = columns_.at(index.row());
    switch (role) {
    case TitleRole: return column.title;
    case ItemsRole: return QVariant::fromValue(static_cast<QObject *>(column.items));
    case LoadingRole: return column.loading;
    default: return {};
    }
}

QHash<int, QByteArray> MillerColumnModel::roleNames() const {
    return {{TitleRole, "columnTitle"}, {ItemsRole, "columnItems"},
            {LoadingRole, "columnLoading"}};
}

void MillerColumnModel::clear() {
    for (Column &column : columns_) delete column.items;
    columns_.clear();
}

void MillerColumnModel::reset(const QVector<Definition> &definitions) {
    beginResetModel();
    clear();
    columns_.reserve(definitions.size());
    for (const Definition &definition : definitions) {
        Column column;
        column.path = definition.path;
        column.title = definition.title;
        column.selectedPath = definition.selectedPath;
        column.items = new ItemModel(this);
        columns_.append(std::move(column));
    }
    endResetModel();
}

void MillerColumnModel::setRecords(int column, QVector<ItemModel::Record> records,
                                   bool truncated) {
    if (column < 0 || column >= columns_.size()) return;
    Column &target = columns_[column];
    target.items->replace(std::move(records), truncated);
    if (!target.selectedPath.isEmpty()) (void)target.items->selectPath(target.selectedPath);
    target.loading = false;
    emit dataChanged(index(column, 0), index(column, 0), {ItemsRole, LoadingRole});
}

bool MillerColumnModel::replaceComplete(const QVector<Definition> &definitions,
                                        QVector<QVector<ItemModel::Record>> records,
                                        const QVector<bool> &truncated) {
    if (definitions.size() != records.size() || definitions.size() != truncated.size())
        return false;
    bool unchanged = columns_.size() == definitions.size();
    for (int index = 0; unchanged && index < definitions.size(); ++index) {
        const Definition &definition = definitions.at(index);
        const Column &column = columns_.at(index);
        unchanged = !column.loading && column.path == definition.path
            && column.title == definition.title && column.selectedPath == definition.selectedPath
            && column.items->truncated() == truncated.at(index)
            && sameItemRecords(column.items->records(), records.at(index));
    }
    if (unchanged) return true;
    beginResetModel();
    clear();
    columns_.reserve(definitions.size());
    for (int index = 0; index < definitions.size(); ++index) {
        const Definition &definition = definitions.at(index);
        Column column;
        column.path = definition.path;
        column.title = definition.title;
        column.selectedPath = definition.selectedPath;
        column.items = new ItemModel(this);
        column.items->replace(std::move(records[index]), truncated.at(index));
        if (!column.selectedPath.isEmpty())
            (void)column.items->selectPath(column.selectedPath);
        column.loading = false;
        columns_.append(std::move(column));
    }
    endResetModel();
    return true;
}

const ItemModel::Record *MillerColumnModel::recordAt(int column, int row) const {
    return column >= 0 && column < columns_.size() ? columns_.at(column).items->recordAt(row)
                                                   : nullptr;
}

QString MillerColumnModel::pathAt(int column) const {
    return column >= 0 && column < columns_.size() ? columns_.at(column).path : QString();
}

QString MillerColumnModel::titleAt(int column) const {
    return column >= 0 && column < columns_.size() ? columns_.at(column).title : QString();
}

QString MillerColumnModel::selectedPathAt(int column) const {
    return column >= 0 && column < columns_.size()
        ? columns_.at(column).selectedPath : QString();
}

QVector<ItemModel::Record> MillerColumnModel::recordsAt(int column) const {
    return column >= 0 && column < columns_.size()
        ? columns_.at(column).items->records() : QVector<ItemModel::Record>();
}

TreeRowModel::TreeRowModel(QObject *parent) : QAbstractListModel(parent) {}

int TreeRowModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : records_.size();
}

QVariant TreeRowModel::data(const QModelIndex &index, int role) const {
    const Record *record = recordAt(index.row());
    if (!record || index.column() != 0) return {};
    switch (role) {
    case NameRole: return record->name;
    case IconNameRole: return record->iconName;
    case DepthRole: return record->depth;
    case ExpandableRole: return record->expandable;
    case ExpandedRole: return record->expanded;
    case CurrentRole: return record->current;
    case LastSiblingRole: return record->lastSibling;
    case GuideMaskRole: return static_cast<quint32>(record->guideMask);
    case BranchContinuesRole: return record->branchContinues;
    default: return {};
    }
}

QHash<int, QByteArray> TreeRowModel::roleNames() const {
    return {{NameRole, "name"}, {IconNameRole, "iconName"}, {DepthRole, "depth"},
            {ExpandableRole, "expandable"}, {ExpandedRole, "expanded"},
            {CurrentRole, "currentNode"}, {LastSiblingRole, "lastSibling"},
            {GuideMaskRole, "guideMask"}, {BranchContinuesRole, "branchContinues"}};
}

void TreeRowModel::replace(QVector<Record> records) {
    if (sameTreeRecords(records_, records)) return;

    int prefix = 0;
    while (prefix < records_.size() && prefix < records.size()
           && records_.at(prefix).path == records.at(prefix).path)
        ++prefix;
    int oldSuffix = records_.size();
    int newSuffix = records.size();
    while (oldSuffix > prefix && newSuffix > prefix
           && records_.at(oldSuffix - 1).path == records.at(newSuffix - 1).path) {
        --oldSuffix;
        --newSuffix;
    }

    if (oldSuffix > prefix) {
        beginRemoveRows(QModelIndex(), prefix, oldSuffix - 1);
        records_.erase(records_.begin() + prefix, records_.begin() + oldSuffix);
        endRemoveRows();
    }
    if (newSuffix > prefix) {
        beginInsertRows(QModelIndex(), prefix, newSuffix - 1);
        for (int index = prefix; index < newSuffix; ++index)
            records_.insert(index, records.at(index));
        endInsertRows();
    }

    Q_ASSERT(records_.size() == records.size());
    int firstChanged = -1;
    int lastChanged = -1;
    for (int index = 0; index < records.size(); ++index) {
        Q_ASSERT(records_.at(index).path == records.at(index).path);
        if (sameTreeRecord(records_.at(index), records.at(index))) continue;
        records_[index] = records.at(index);
        if (firstChanged < 0) firstChanged = index;
        lastChanged = index;
    }
    if (firstChanged >= 0) {
        emit dataChanged(index(firstChanged, 0), index(lastChanged, 0),
                         {NameRole, IconNameRole, DepthRole, ExpandableRole,
                          ExpandedRole, CurrentRole, LastSiblingRole,
                          GuideMaskRole, BranchContinuesRole});
    }
}

const TreeRowModel::Record *TreeRowModel::recordAt(int row) const {
    return row >= 0 && row < records_.size() ? &records_.at(row) : nullptr;
}

int TreeRowModel::currentRow() const {
    for (int row = 0; row < records_.size(); ++row) {
        if (records_.at(row).current) return row;
    }
    return -1;
}

OccupationModel::OccupationModel(QObject *parent) : QAbstractListModel(parent) {}

int OccupationModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : records_.size();
}

QVariant OccupationModel::data(const QModelIndex &index, int role) const {
    const Record *record = recordAt(index.row());
    if (!record || index.column() != 0) return {};
    switch (role) {
    case NameRole: return record->name;
    case KindRole: return record->kind;
    case IconNameRole: return record->iconName;
    case LogicalSizeRole: return record->logicalSize;
    case AllocatedSizeRole: return record->allocatedSize;
    case LogicalBytesRole: return record->logicalBytes;
    case AllocatedBytesRole: return record->allocatedBytes;
    case FileCountRole: return record->fileCount;
    case DirectoryCountRole: return record->directoryCount;
    case OtherCountRole: return record->otherCount;
    case UnreadableCountRole: return record->unreadableCount;
    case SharePermilleRole: return record->sharePermille;
    case NavigableRole: return record->navigable;
    case CompleteRole: return record->complete;
    default: return {};
    }
}

QHash<int, QByteArray> OccupationModel::roleNames() const {
    return {{NameRole, "name"}, {KindRole, "kind"}, {IconNameRole, "iconName"},
            {LogicalSizeRole, "logicalSize"}, {AllocatedSizeRole, "allocatedSize"},
            {LogicalBytesRole, "logicalBytes"}, {AllocatedBytesRole, "allocatedBytes"},
            {FileCountRole, "fileCount"}, {DirectoryCountRole, "directoryCount"},
            {OtherCountRole, "otherCount"}, {UnreadableCountRole, "unreadableCount"},
            {SharePermilleRole, "sharePermille"}, {NavigableRole, "navigable"},
            {CompleteRole, "complete"}};
}

void OccupationModel::replace(QVector<Record> records) {
    beginResetModel();
    records_ = std::move(records);
    endResetModel();
}

void OccupationModel::clear() {
    if (records_.isEmpty()) return;
    beginResetModel();
    records_.clear();
    endResetModel();
}

const OccupationModel::Record *OccupationModel::recordAt(int row) const {
    return row >= 0 && row < records_.size() ? &records_.at(row) : nullptr;
}

ArchiveEntryModel::ArchiveEntryModel(QObject *parent) : QAbstractListModel(parent) {}

int ArchiveEntryModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : records_.size();
}

QVariant ArchiveEntryModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.column() != 0 || index.row() < 0 ||
        index.row() >= records_.size()) return {};
    const Record &record = records_.at(index.row());
    switch (role) {
    case MemberRole: return record.member;
    case KindRole: return record.kind;
    case SizeBytesRole: return record.sizeBytes;
    case SafeRole: return record.safe;
    default: return {};
    }
}

QHash<int, QByteArray> ArchiveEntryModel::roleNames() const {
    return {{MemberRole, "member"}, {KindRole, "kind"},
            {SizeBytesRole, "sizeBytes"}, {SafeRole, "safe"}};
}

void ArchiveEntryModel::replace(QVector<Record> records) {
    beginResetModel();
    records_ = std::move(records);
    endResetModel();
}

void ArchiveEntryModel::clear() {
    if (records_.isEmpty()) return;
    beginResetModel();
    records_.clear();
    endResetModel();
}

SearchResultModel::SearchResultModel(QObject *parent) : QAbstractListModel(parent) {}

int SearchResultModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : records_.size();
}

QVariant SearchResultModel::data(const QModelIndex &index, int role) const {
    const Record *record = recordAt(index.row());
    if (!record || index.column() != 0) return {};
    switch (role) {
    case NameRole: return record->name;
    case LocationRole: return record->location;
    case KindRole: return record->kind;
    case IconNameRole: return record->iconName;
    case SizeRole: return record->size;
    case ModifiedEpochRole: return record->modifiedEpoch;
    case ScoreRole: return record->score;
    case NavigableRole: return record->navigable;
    default: return {};
    }
}

QHash<int, QByteArray> SearchResultModel::roleNames() const {
    return {{NameRole, "name"}, {LocationRole, "location"}, {KindRole, "kind"},
            {IconNameRole, "iconName"}, {SizeRole, "size"},
            {ModifiedEpochRole, "modifiedEpoch"}, {ScoreRole, "score"},
            {NavigableRole, "navigable"}};
}

void SearchResultModel::replace(QVector<Record> records) {
    beginResetModel();
    records_ = std::move(records);
    endResetModel();
}

void SearchResultModel::clear() {
    if (records_.isEmpty()) return;
    beginResetModel();
    records_.clear();
    endResetModel();
}

const SearchResultModel::Record *SearchResultModel::recordAt(int row) const {
    return row >= 0 && row < records_.size() ? &records_.at(row) : nullptr;
}

LocationCompletionModel::LocationCompletionModel(QObject *parent)
    : QAbstractListModel(parent) {}

int LocationCompletionModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : records_.size();
}

QVariant LocationCompletionModel::data(const QModelIndex &index, int role) const {
    const Record *record = recordAt(index.row());
    if (!record || index.column() != 0) return {};
    switch (role) {
    case NameRole: return record->name;
    case PathRole: return record->path;
    case LabelIdRole: return record->labelId;
    default: return {};
    }
}

QHash<int, QByteArray> LocationCompletionModel::roleNames() const {
    return {{NameRole, "name"}, {PathRole, "path"}, {LabelIdRole, "labelId"}};
}

void LocationCompletionModel::replace(QVector<Record> records) {
    beginResetModel();
    records_ = std::move(records);
    endResetModel();
}

void LocationCompletionModel::clear() {
    if (records_.isEmpty()) return;
    beginResetModel();
    records_.clear();
    endResetModel();
}

const LocationCompletionModel::Record *LocationCompletionModel::recordAt(int row) const {
    return row >= 0 && row < records_.size() ? &records_.at(row) : nullptr;
}

CommandModel::CommandModel(FilesBackend *backend)
    : QAbstractListModel(backend), backend_(backend), records_({
        {QStringLiteral("navigation.back"), QStringLiteral("synapse.files.command.back"),
         QStringLiteral("Alt+Left")},
        {QStringLiteral("navigation.forward"), QStringLiteral("synapse.files.command.forward"),
         QStringLiteral("Alt+Right")},
        {QStringLiteral("navigation.up"), QStringLiteral("synapse.files.command.up"),
         QStringLiteral("Alt+Up")},
        {QStringLiteral("navigation.home"), QStringLiteral("synapse.files.command.home"),
         QString()},
        {QStringLiteral("navigation.refresh"), QStringLiteral("synapse.files.command.refresh"),
         QStringLiteral("F5")},
        {QStringLiteral("history.undo"), QStringLiteral("synapse.files.command.undo"),
         QStringLiteral("Ctrl+Z")},
        {QStringLiteral("history.redo"), QStringLiteral("synapse.files.command.redo"),
         QStringLiteral("Ctrl+Shift+Z")},
        {QStringLiteral("view.grid"), QStringLiteral("synapse.files.command.grid"), QString()},
        {QStringLiteral("view.list"), QStringLiteral("synapse.files.command.list"), QString()},
        {QStringLiteral("visibility.hidden-toggle"),
         QStringLiteral("synapse.files.command.hidden-toggle"), QString()},
        {QStringLiteral("selection.open"), QStringLiteral("synapse.files.command.open"),
         QStringLiteral("Ctrl+O")},
        {QStringLiteral("selection.copy"), QStringLiteral("synapse.files.command.copy"),
         QStringLiteral("Ctrl+C")},
        {QStringLiteral("selection.cut"), QStringLiteral("synapse.files.command.cut"),
         QStringLiteral("Ctrl+X")},
        {QStringLiteral("selection.paste"), QStringLiteral("synapse.files.command.paste"),
         QStringLiteral("Ctrl+V")},
        {QStringLiteral("selection.trash"), QStringLiteral("synapse.files.command.trash"),
         QStringLiteral("Delete")},
        {QStringLiteral("selection.delete"), QStringLiteral("synapse.files.command.delete"),
         QStringLiteral("Shift+Delete")},
        {QStringLiteral("selection.archive-list"),
         QStringLiteral("synapse.files.command.archive-list"), QString()},
        {QStringLiteral("selection.clear"), QStringLiteral("synapse.files.command.clear-selection"),
         QString()}
    }) {
    rebuildVisible();
}

int CommandModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : visible_.size();
}

QVariant CommandModel::data(const QModelIndex &index, int role) const {
    const Record *record = recordAt(index.row());
    if (!record || index.column() != 0) return {};
    switch (role) {
    case LabelIdRole: return record->labelId;
    case ShortcutRole: return record->shortcut;
    case EnabledRole: return backend_ && backend_->commandEnabled(record->actionId);
    case PinnedRole: return record->pinned;
    default: return {};
    }
}

QHash<int, QByteArray> CommandModel::roleNames() const {
    return {{LabelIdRole, "labelId"}, {ShortcutRole, "shortcut"},
            {EnabledRole, "actionEnabled"}, {PinnedRole, "pinned"}};
}

void CommandModel::setFilter(const QString &query) {
    const QString bounded = query.left(128);
    if (filter_ == bounded) return;
    filter_ = bounded;
    rebuildVisible();
}

void CommandModel::retranslate() { rebuildVisible(); }

void CommandModel::refreshEnabled() {
    if (!visible_.isEmpty())
        emit dataChanged(index(0, 0), index(visible_.size() - 1, 0), {EnabledRole});
}

void CommandModel::setShortcut(const QString &actionId, const QString &sequence) {
    for (int source = 0; source < records_.size(); ++source) {
        if (records_[source].actionId != actionId || records_[source].shortcut == sequence) continue;
        records_[source].shortcut = sequence;
        for (int row = 0; row < visible_.size(); ++row) {
            if (visible_.at(row) == source)
                emit dataChanged(index(row, 0), index(row, 0), {ShortcutRole});
        }
        return;
    }
}

void CommandModel::togglePinned(int row) {
    if (row < 0 || row >= visible_.size()) return;
    const int source = visible_.at(row);
    if (source < 0 || source >= records_.size()) return;
    records_[source].pinned = !records_[source].pinned;
    rebuildVisible();
}

const CommandModel::Record *CommandModel::recordAt(int row) const {
    if (row < 0 || row >= visible_.size()) return nullptr;
    const int source = visible_.at(row);
    return source >= 0 && source < records_.size() ? &records_.at(source) : nullptr;
}

void CommandModel::rebuildVisible() {
    beginResetModel();
    visible_.clear();
    for (int index = 0; index < records_.size(); ++index) {
        const Record &record = records_.at(index);
        const QString translated = qtTrId(record.labelId.toUtf8().constData());
        if (filter_.isEmpty() || translated.contains(filter_, Qt::CaseInsensitive)
            || record.actionId.contains(filter_, Qt::CaseInsensitive)) visible_.append(index);
    }
    std::stable_sort(visible_.begin(), visible_.end(), [this](int left, int right) {
        if (records_.at(left).pinned != records_.at(right).pinned)
            return records_.at(left).pinned;
        return left < right;
    });
    endResetModel();
}

BatchRenameModel::BatchRenameModel(QObject *parent) : QAbstractListModel(parent) {}

int BatchRenameModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : records_.size();
}

QVariant BatchRenameModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.column() != 0 || index.row() < 0
        || index.row() >= records_.size()) return {};
    const Record &record = records_.at(index.row());
    switch (role) {
    case SourceNameRole: return record.sourceName;
    case DestinationNameRole: return record.destinationName;
    default: return {};
    }
}

QHash<int, QByteArray> BatchRenameModel::roleNames() const {
    return {{SourceNameRole, "sourceName"}, {DestinationNameRole, "destinationName"}};
}

void BatchRenameModel::replace(QVector<Record> records) {
    beginResetModel();
    records_ = std::move(records);
    endResetModel();
}

void BatchRenameModel::clear() {
    if (records_.isEmpty()) return;
    beginResetModel();
    records_.clear();
    endResetModel();
}

const QVector<BatchRenameModel::Record> &BatchRenameModel::records() const { return records_; }

PlaceModel::PlaceModel(QObject *parent) : QAbstractListModel(parent) {}

int PlaceModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : records_.size();
}

QVariant PlaceModel::data(const QModelIndex &index, int role) const {
    const Record *record = recordAt(index.row());
    if (!record || index.column() != 0) return {};
    switch (role) {
    case LabelIdRole: return record->labelId;
    case NameRole: return record->name;
    case IconNameRole: return record->iconName;
    case AvailableRole: return record->available;
    case ActiveRole: return normalizedAbsolute(record->path) == normalizedAbsolute(activePath_);
    default: return {};
    }
}

QHash<int, QByteArray> PlaceModel::roleNames() const {
    return {{LabelIdRole, "labelId"}, {NameRole, "name"},
            {IconNameRole, "iconName"}, {AvailableRole, "available"},
            {ActiveRole, "active"}};
}

void PlaceModel::replace(QVector<Record> records) {
    beginResetModel();
    records_ = std::move(records);
    endResetModel();
}

const PlaceModel::Record *PlaceModel::recordAt(int row) const {
    return row >= 0 && row < records_.size() ? &records_.at(row) : nullptr;
}

const QVector<PlaceModel::Record> &PlaceModel::records() const { return records_; }

void PlaceModel::setActivePath(const QString &path) {
    if (activePath_ == path) return;
    activePath_ = path;
    if (!records_.isEmpty()) emit dataChanged(index(0, 0), index(records_.size() - 1, 0), {ActiveRole});
}

FilesBackend::FilesBackend(QString backendPath, QString initialPath, bool showHidden, QObject *parent,
                           bool readOnly, QString indexProviderPath)
    : QObject(parent), backendPath_(std::move(backendPath)),
      indexProviderPath_(std::move(indexProviderPath)), initialPath_(std::move(initialPath)),
      items_(this), places_(this), millerColumns_(this), treeRows_(this),
      recursiveResults_(this), occupationRows_(this), archiveEntries_(this), batchRenameRows_(this),
      locationCompletions_(this), commands_(this),
      showHidden_(showHidden), readOnly_(readOnly) {
    connect(&items_, &ItemModel::selectionChanged, this, [this]() {
        emit selectionChanged();
        commands_.refreshEnabled();
        const QVector<ItemModel::Record> selected = selectedRecords();
        if (selected.size() == 1) loadPreview(selected.first());
        else clearPreview();
    });
    const auto refreshCommands = [this]() { commands_.refreshEnabled(); };
    connect(this, &FilesBackend::navigationChanged, this, refreshCommands);
    connect(this, &FilesBackend::showHiddenChanged, this, refreshCommands);
    connect(this, &FilesBackend::viewModeChanged, this, refreshCommands);
    connect(this, &FilesBackend::busyChanged, this, refreshCommands);
    connect(this, &FilesBackend::mutationBusyChanged, this, refreshCommands);
    connect(this, &FilesBackend::planChanged, this, refreshCommands);
    connect(this, &FilesBackend::batchRenameChanged, this, refreshCommands);
    connect(this, &FilesBackend::journalChanged, this, refreshCommands);
    directoryReloadTimer_.setSingleShot(true);
    directoryReloadTimer_.setInterval(120);
    connect(&directoryWatcher_, &QFileSystemWatcher::directoryChanged, this,
            [this](const QString &) { directoryReloadTimer_.start(); });
    connect(&directoryReloadTimer_, &QTimer::timeout, this, [this]() {
        if (currentPath_.isEmpty()) return;
        if (mutationBusy_ || pendingPlan_.valid || pendingBatchRename_.valid) {
            directoryReloadTimer_.start();
            return;
        }
        loadDirectory(currentPath_, HistoryMode::Refresh);
    });
}

QAbstractItemModel *FilesBackend::items() { return &items_; }
QAbstractItemModel *FilesBackend::places() { return &places_; }
QAbstractItemModel *FilesBackend::millerColumns() { return &millerColumns_; }
QAbstractItemModel *FilesBackend::treeRows() { return &treeRows_; }
int FilesBackend::treeCurrentRow() const { return treeRows_.currentRow(); }
bool FilesBackend::treeReady() const { return treeReady_; }
QAbstractItemModel *FilesBackend::recursiveResults() { return &recursiveResults_; }
QAbstractItemModel *FilesBackend::occupationRows() { return &occupationRows_; }
bool FilesBackend::occupationBusy() const { return occupationBusy_; }
QString FilesBackend::occupationAllocatedSize() const { return occupationAllocatedSize_; }
QString FilesBackend::occupationLogicalSize() const { return occupationLogicalSize_; }
int FilesBackend::occupationScannedEntries() const { return occupationScannedEntries_; }
int FilesBackend::occupationFileCount() const { return occupationFileCount_; }
int FilesBackend::occupationDirectoryCount() const { return occupationDirectoryCount_; }
bool FilesBackend::occupationPartial() const { return occupationPartial_; }
QAbstractItemModel *FilesBackend::archiveEntries() { return &archiveEntries_; }
bool FilesBackend::archiveVisible() const { return !archiveName_.isEmpty(); }
QString FilesBackend::archiveName() const { return archiveName_; }
QString FilesBackend::archiveFormat() const { return archiveFormat_; }
int FilesBackend::archiveEntryCount() const { return archiveEntryCount_; }
int FilesBackend::archiveUnsafeCount() const { return archiveUnsafeCount_; }
bool FilesBackend::canUndo() const { return !undoJournal_.isEmpty(); }
bool FilesBackend::canRedo() const { return !redoJournal_.isEmpty(); }
bool FilesBackend::recursiveSearchBusy() const { return recursiveSearchBusy_; }
QString FilesBackend::recursiveSearchQuery() const { return recursiveSearchQuery_; }
QString FilesBackend::recursiveSearchProvider() const { return recursiveSearchProvider_; }
bool FilesBackend::recursiveSearchTruncated() const { return recursiveSearchTruncated_; }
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
QString FilesBackend::groupMode() const { return groupMode_; }
QString FilesBackend::densityMode() const { return densityMode_; }
int FilesBackend::thumbnailSize() const { return thumbnailSize_; }
bool FilesBackend::busy() const { return busyCount_ > 0; }
bool FilesBackend::mutationBusy() const { return mutationBusy_; }
bool FilesBackend::canGoBack() const { return historyIndex_ > 0; }
bool FilesBackend::canGoForward() const { return historyIndex_ >= 0 && historyIndex_ + 1 < history_.size(); }
bool FilesBackend::canGoUp() const { return !currentPath_.isEmpty() && currentPath_ != QStringLiteral("/"); }
int FilesBackend::selectedCount() const { return items_.selectedCount(); }
bool FilesBackend::canOpenSelected() const {
    const QVector<ItemModel::Record> selected = selectedRecords();
    return selected.size() == 1 && !selected.first().navigable;
}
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
int FilesBackend::previewChildCount() const { return previewChildCount_; }
int FilesBackend::previewFileCount() const { return previewFileCount_; }
int FilesBackend::previewDirectoryCount() const { return previewDirectoryCount_; }
QString FilesBackend::previewTotalFileSize() const { return previewTotalFileSize_; }
bool FilesBackend::previewSummaryTruncated() const { return previewSummaryTruncated_; }
bool FilesBackend::planVisible() const { return pendingPlan_.valid; }
QString FilesBackend::planTitleId() const {
    return pendingPlan_.valid ? QStringLiteral("synapse.files.plan.") + pendingPlan_.action : QString();
}
QString FilesBackend::planAction() const { return pendingPlan_.action; }
QString FilesBackend::planDestination() const { return pendingPlan_.destinationDisplay; }
QString FilesBackend::planConfirmation() const { return pendingPlan_.typedConfirmation; }
int FilesBackend::planCount() const { return pendingPlan_.count; }
bool FilesBackend::planDestructive() const { return pendingPlan_.destructive; }
QAbstractItemModel *FilesBackend::batchRenameRows() { return &batchRenameRows_; }
bool FilesBackend::batchRenameVisible() const { return pendingBatchRename_.valid; }
QString FilesBackend::batchRenameConfirmation() const {
    return pendingBatchRename_.typedConfirmation;
}
int FilesBackend::batchRenameCount() const { return pendingBatchRename_.rows.size(); }
QAbstractItemModel *FilesBackend::locationCompletions() { return &locationCompletions_; }
QAbstractItemModel *FilesBackend::commands() { return &commands_; }

void FilesBackend::start() {
    if (started_) return;
    started_ = true;
    loadPlaces();
    loadDirectory(initialPath_.isEmpty() ? QDir::homePath() : initialPath_, HistoryMode::Initial);
}

void FilesBackend::finishInitialLoad(bool success) {
    if (initialFinished_) return;
    initialFinished_ = true;
    emit initialLoadFinished(success);
}

bool FilesBackend::configureSession(const QStringList &history, int historyIndex,
                                    const QString &filter, const QString &viewMode,
                                    const QString &groupMode, const QString &densityMode,
                                    int thumbnailSize) {
    if (started_ || filter.contains(QChar::Null) || filter.toUtf8().size() > 255
        || !validViewMode(viewMode) || !validGroupMode(groupMode)
        || !validDensityMode(densityMode) || !validThumbnailSize(thumbnailSize)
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
    groupMode_ = groupMode;
    densityMode_ = densityMode;
    thumbnailSize_ = thumbnailSize;
    items_.setGroupMode(groupMode_);
    return true;
}

QStringList FilesBackend::historyForLayout() const { return history_; }
int FilesBackend::historyIndexForLayout() const { return historyIndex_; }
QStringList FilesBackend::selectedPathsForWorkspace() const {
    QStringList paths;
    for (const ItemModel::Record &record : selectedRecords()) paths.append(record.path);
    return paths;
}

void FilesBackend::setSharedClipboard(const QStringList &paths, bool move) {
    if (readOnly_ || paths.size() > kMaximumOperands) return;
    for (const QString &path : paths) {
        if (!validNormalizedAbsolutePath(path)) return;
    }
    const bool normalizedMove = move && !paths.isEmpty();
    if (clipboardPaths_ == paths && clipboardMove_ == normalizedMove) return;
    clipboardPaths_ = paths;
    clipboardMove_ = normalizedMove;
    emit clipboardChanged();
}

void FilesBackend::setClipboardPublisher(ClipboardPublisher publisher) {
    clipboardPublisher_ = std::move(publisher);
}

void FilesBackend::setCommandShortcuts(const QHash<QString, QString> &shortcuts) {
    for (auto it = shortcuts.cbegin(); it != shortcuts.cend(); ++it)
        commands_.setShortcut(it.key(), it.value());
}

void FilesBackend::setOccupationDetailsEnabled(bool enabled) {
    if (occupationDetailsEnabled_ == enabled) return;
    occupationDetailsEnabled_ = enabled;
    if (!enabled) {
        cancelOccupation();
        occupationRows_.clear();
        items_.clearOccupation();
        occupationAllocatedSize_.clear();
        occupationLogicalSize_.clear();
        occupationScannedEntries_ = 0;
        occupationFileCount_ = 0;
        occupationDirectoryCount_ = 0;
        occupationPartial_ = false;
        emit occupationChanged();
    } else if (started_ && viewMode_ == QStringLiteral("details")) {
        runOccupation();
    }
}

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

void FilesBackend::refreshDirectoryWatches() {
    const QStringList watched = directoryWatcher_.directories();
    if (!watched.isEmpty()) directoryWatcher_.removePaths(watched);
    QStringList next;
    if (!currentPath_.isEmpty() && QFileInfo(currentPath_).isDir()) next.append(currentPath_);
    const QString parent = QFileInfo(currentPath_).absolutePath();
    if (!parent.isEmpty() && parent != currentPath_ && QFileInfo(parent).isDir()) next.append(parent);
    if (!next.isEmpty()) directoryWatcher_.addPaths(next);
}

void FilesBackend::loadDirectory(const QString &path, HistoryMode mode, int historyIndex) {
    if (recursiveSearchBusy_ || recursiveResults_.rowCount() > 0)
        cancelRecursiveSearch();
    cancelOccupation();
    ++treeExpansionRevision_;
    if (viewMode_ == QStringLiteral("tree") || viewMode_ == QStringLiteral("miller")) {
        ++millerRevision_;
        pendingMillerSnapshot_ = {};
    }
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
            finishInitialLoad(false);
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
        if (viewMode_ == QStringLiteral("tree") && mode != HistoryMode::Refresh) {
            QString ancestor = currentPath_;
            while (!ancestor.isEmpty()) {
                collapsedTreePaths_.remove(ancestor);
                if (ancestor == QStringLiteral("/")) break;
                const QString parent = pathParent(ancestor);
                if (parent == ancestor) break;
                ancestor = parent;
            }
        }
        refreshDirectoryWatches();
        const QString nextSearch = mode == HistoryMode::Initial ? restoreSearch_ : QString();
        if (searchQuery_ != nextSearch) {
            searchQuery_ = nextSearch;
            emit searchQueryChanged();
        }
        items_.setFilter(searchQuery_);
        items_.replace(std::move(records), truncated);
        if (!pendingMillerSelection_.isEmpty()) {
            const QString pendingPath = pendingMillerSelection_;
            const bool openAfterSelection = pendingMillerOpen_;
            pendingMillerSelection_.clear();
            pendingMillerOpen_ = false;
            if (items_.selectPath(pendingPath) && openAfterSelection) openSelected();
        }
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
        if (viewMode_ == QStringLiteral("tree") || viewMode_ == QStringLiteral("miller"))
            rebuildMillerColumns();
        if (viewMode_ == QStringLiteral("details") && occupationDetailsEnabled_)
            runOccupation();
        if (viewMode_ != QStringLiteral("tree") && viewMode_ != QStringLiteral("miller"))
            finishInitialLoad(true);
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

void FilesBackend::requestLocationCompletions(const QString &query) {
    const quint64 revision = ++completionRevision_;
    if (query.isEmpty()) {
        completionPending_ = false;
        pendingCompletionQuery_.clear();
        loadLocationSuggestions();
        return;
    }
    if (!validLocationQuery(query)) {
        completionPending_ = false;
        pendingCompletionQuery_.clear();
        locationCompletions_.clear();
        setStatus(QStringLiteral("synapse.files.status.goto-invalid"));
        return;
    }
    if (completionInFlight_) {
        completionPending_ = true;
        pendingCompletionQuery_ = query;
        return;
    }
    completionInFlight_ = true;
    runJson({QStringLiteral("complete"), query, QStringLiteral("--limit"),
             QStringLiteral("64"), QStringLiteral("--format"), QStringLiteral("json")},
            1024 * 1024, 5000,
            [this, revision, query](int exitCode, const QJsonObject &object,
                                    const QString &reason) {
        completionInFlight_ = false;
        if (revision == completionRevision_) {
            QVector<LocationCompletionModel::Record> records;
            bool truncated = false;
            if (!reason.isEmpty() || exitCode != 0
                || !parseCompletions(object, query, &records, &truncated)) {
                locationCompletions_.clear();
                setStatus(QStringLiteral("synapse.files.status.goto-failed"));
            } else {
                locationCompletions_.replace(std::move(records));
                setStatus(truncated ? QStringLiteral("synapse.files.status.goto-truncated")
                                    : QStringLiteral("synapse.files.status.goto-results"),
                          QString::number(locationCompletions_.rowCount()));
            }
        }
        if (completionPending_) {
            const QString pending = pendingCompletionQuery_;
            completionPending_ = false;
            pendingCompletionQuery_.clear();
            requestLocationCompletions(pending);
        }
    });
}

void FilesBackend::activateLocationCompletion(int row) {
    const LocationCompletionModel::Record *record = locationCompletions_.recordAt(row);
    if (!record) return;
    const QString path = record->path;
    clearLocationCompletions();
    loadDirectory(path, HistoryMode::Push);
}

void FilesBackend::goToPath(const QString &path) {
    QString target = path;
    while (target.size() > 1 && target.endsWith(QLatin1Char('/'))) target.chop(1);
    if (!validLocationQuery(target)) {
        setStatus(QStringLiteral("synapse.files.status.goto-invalid"));
        return;
    }
    clearLocationCompletions();
    loadDirectory(target, HistoryMode::Push);
}

void FilesBackend::clearLocationCompletions() {
    ++completionRevision_;
    completionPending_ = false;
    pendingCompletionQuery_.clear();
    locationCompletions_.clear();
}

void FilesBackend::setCommandFilter(const QString &query) { commands_.setFilter(query); }
void FilesBackend::retranslateCommands() { commands_.retranslate(); }

void FilesBackend::invokeCommand(int row) {
    const CommandModel::Record *record = commands_.recordAt(row);
    if (!record || !commandEnabled(record->actionId)) return;
    invokeCommandId(record->actionId);
}

void FilesBackend::toggleCommandPinned(int row) { commands_.togglePinned(row); }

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
    openPath(selected.first().path);
}

void FilesBackend::openPath(const QString &path) {
    if (!QDir::isAbsolutePath(path) || QDir::cleanPath(path) != path) {
        setStatus(QStringLiteral("synapse.files.status.contract-error"));
        return;
    }
    runJson({QStringLiteral("open"), path, QStringLiteral("--format"),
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
    if (!validViewMode(mode) || viewMode_ == mode) return;
    if (viewMode_ == QStringLiteral("details")) {
        cancelOccupation();
        items_.clearOccupation();
    }
    viewMode_ = mode;
    emit viewModeChanged();
    if (mode == QStringLiteral("tree") || mode == QStringLiteral("miller"))
        rebuildMillerColumns();
    if (mode == QStringLiteral("details") && occupationDetailsEnabled_)
        runOccupation();
}

void FilesBackend::setGroupMode(const QString &mode) {
    if (!validGroupMode(mode) || groupMode_ == mode) return;
    groupMode_ = mode;
    items_.setGroupMode(mode);
    emit groupModeChanged();
}

void FilesBackend::setDensityMode(const QString &mode) {
    if (!validDensityMode(mode) || densityMode_ == mode) return;
    densityMode_ = mode;
    emit densityModeChanged();
}

void FilesBackend::setThumbnailSize(int size) {
    if (!validThumbnailSize(size) || thumbnailSize_ == size) return;
    thumbnailSize_ = size;
    emit thumbnailSizeChanged();
}

void FilesBackend::rebuildMillerColumns() {
    const quint64 revision = ++millerRevision_;
    pendingMillerSnapshot_ = {};
    if (currentPath_.isEmpty()) {
        millerColumns_.reset({});
        treeRows_.replace({});
        treeReady_ = true;
        emit treeProjectionChanged();
        return;
    }
    QVector<QString> paths;
    QString cursor = currentPath_;
    while (!cursor.isEmpty()) {
        paths.prepend(cursor);
        if (cursor == QStringLiteral("/")) break;
        QDir directory(cursor);
        if (!directory.cdUp()) break;
        const QString parent = QDir::cleanPath(directory.absolutePath());
        if (parent == cursor) break;
        cursor = parent;
    }
    if (viewMode_ == QStringLiteral("tree")) {
        int anchoredAt = -1;
        for (int index = 0; index < paths.size(); ++index) {
            if (normalizedAbsolute(paths.at(index)) == normalizedAbsolute(treeRootPath_)) {
                anchoredAt = index;
                break;
            }
        }
        if (anchoredAt >= 0) {
            paths.erase(paths.begin(), paths.begin() + anchoredAt);
        } else {
            while (paths.size() > 4) paths.removeFirst();
        }
        while (paths.size() > kMaximumTreeDepth) paths.removeFirst();
        const QString nextRoot = paths.isEmpty() ? QString() : paths.first();
        if (treeRootPath_ != nextRoot) {
            treeRootPath_ = nextRoot;
            collapsedTreePaths_.clear();
            expandedTreePaths_.clear();
            treeExpansionRecords_.clear();
        }
    } else {
        while (paths.size() > 4) paths.removeFirst();
    }

    QVector<MillerColumnModel::Definition> definitions;
    definitions.reserve(paths.size());
    for (int index = 0; index < paths.size(); ++index) {
        MillerColumnModel::Definition definition;
        definition.path = paths.at(index);
        definition.title = paths.at(index) == QStringLiteral("/")
            ? QStringLiteral("/") : QFileInfo(paths.at(index)).fileName();
        if (definition.title.isEmpty()) definition.title = paths.at(index);
        if (index + 1 < paths.size()) definition.selectedPath = paths.at(index + 1);
        definitions.append(std::move(definition));
    }
    pendingMillerSnapshot_.valid = true;
    pendingMillerSnapshot_.revision = revision;
    pendingMillerSnapshot_.definitions = definitions;
    pendingMillerSnapshot_.records.resize(paths.size());
    pendingMillerSnapshot_.truncated = QVector<bool>(paths.size(), false);
    pendingMillerSnapshot_.received = QVector<bool>(paths.size(), false);
    pendingMillerSnapshot_.remaining = paths.size();
    for (int index = 0; index < paths.size(); ++index)
        loadMillerColumn(index, paths.at(index), revision);
}

void FilesBackend::loadMillerColumn(int column, const QString &path, quint64 revision) {
    QStringList arguments = {QStringLiteral("list"), path, QStringLiteral("--format"),
                             QStringLiteral("json"), QStringLiteral("--limit"),
                             QString::number(kMaximumItems)};
    if (showHidden_) arguments.append(QStringLiteral("--hidden"));
    runJson(arguments, 8 * 1024 * 1024, 8000,
            [this, column, path, revision](int exitCode, const QJsonObject &object,
                                           const QString &reason) {
        if (revision != millerRevision_ || !pendingMillerSnapshot_.valid ||
            pendingMillerSnapshot_.revision != revision)
            return;
        if (column < 0 || column >= pendingMillerSnapshot_.definitions.size() ||
            pendingMillerSnapshot_.received.at(column)) {
            pendingMillerSnapshot_.valid = false;
            setStatus(QStringLiteral("synapse.files.status.contract-error"));
            finishInitialLoad(false);
            return;
        }
        QVector<ItemModel::Record> records;
        QString canonicalPath;
        bool truncated = false;
        const bool parsed = reason.isEmpty() && exitCode == 0
            && parseListing(object, &records, &canonicalPath, &truncated);
        if (!parsed || canonicalPath != QDir::cleanPath(path)) {
            pendingMillerSnapshot_.valid = false;
            setStatus(QStringLiteral("synapse.files.status.contract-error"));
            finishInitialLoad(false);
            return;
        }
        pendingMillerSnapshot_.records[column] = std::move(records);
        pendingMillerSnapshot_.truncated[column] = truncated;
        pendingMillerSnapshot_.received[column] = true;
        --pendingMillerSnapshot_.remaining;
        if (pendingMillerSnapshot_.remaining != 0) return;

        PendingMillerSnapshot complete = std::move(pendingMillerSnapshot_);
        pendingMillerSnapshot_ = {};
        if (viewMode_ == QStringLiteral("tree")) {
            QHash<QString, QVector<ItemModel::Record>> nextTreeRecords;
            nextTreeRecords.reserve(expandedTreePaths_.size());
            for (const QString &expandedPath : std::as_const(expandedTreePaths_)) {
                const auto cached = treeExpansionRecords_.constFind(expandedPath);
                if (cached != treeExpansionRecords_.cend())
                    nextTreeRecords.insert(expandedPath, cached.value());
            }
            treeExpansionRecords_ = std::move(nextTreeRecords);
        }
        if (!millerColumns_.replaceComplete(complete.definitions,
                                            std::move(complete.records),
                                            complete.truncated)) {
            setStatus(QStringLiteral("synapse.files.status.contract-error"));
            finishInitialLoad(false);
            return;
        }
        rebuildTreeProjection();
        finishInitialLoad(true);
    });
}

void FilesBackend::loadTreeExpansion(const QString &path) {
    if (expandedTreePaths_.size() >= kMaximumTreeExpandedDirectories
        && !expandedTreePaths_.contains(path)) {
        setStatus(QStringLiteral("synapse.files.status.truncated"));
        return;
    }
    const quint64 revision = ++treeExpansionRevision_;
    QStringList arguments = {QStringLiteral("list"), path, QStringLiteral("--format"),
                             QStringLiteral("json"), QStringLiteral("--limit"),
                             QString::number(kMaximumItems)};
    if (showHidden_) arguments.append(QStringLiteral("--hidden"));
    runJson(arguments, 8 * 1024 * 1024, 8000,
            [this, path, revision](int exitCode, const QJsonObject &object,
                                   const QString &reason) {
        if (revision != treeExpansionRevision_ || viewMode_ != QStringLiteral("tree")) return;
        QVector<ItemModel::Record> records;
        QString canonicalPath;
        bool truncated = false;
        const bool parsed = reason.isEmpty() && exitCode == 0
            && parseListing(object, &records, &canonicalPath, &truncated);
        if (!parsed || canonicalPath != QDir::cleanPath(path)) {
            setStatus(reason.isEmpty() ? QStringLiteral("synapse.files.status.contract-error")
                                       : QStringLiteral("synapse.files.status.backend-error"));
            return;
        }
        const QString rootPrefix = treeRootPath_ == QStringLiteral("/")
            ? QStringLiteral("/") : treeRootPath_ + QLatin1Char('/');
        if (path != treeRootPath_ && !path.startsWith(rootPrefix)) return;
        int cachedItems = 0;
        for (auto cached = treeExpansionRecords_.cbegin();
             cached != treeExpansionRecords_.cend(); ++cached) {
            if (cached.key() != path) cachedItems += cached.value().size();
        }
        const int available = std::max(0, kMaximumTreeCachedItems - cachedItems);
        if (available == 0) {
            setStatus(QStringLiteral("synapse.files.status.truncated"));
            return;
        }
        if (records.size() > available) {
            records.resize(available);
            truncated = true;
        }
        treeExpansionRecords_.insert(path, std::move(records));
        collapsedTreePaths_.remove(path);
        expandedTreePaths_.insert(path);
        setStatus(truncated ? QStringLiteral("synapse.files.status.truncated")
                            : QStringLiteral("synapse.files.status.items"),
                  QString::number(treeExpansionRecords_.value(path).size()));
        rebuildTreeProjection();
    });
}

void FilesBackend::rebuildTreeProjection() {
    QVector<TreeRowModel::Record> rows;
    const int columnCount = millerColumns_.rowCount();
    if (columnCount <= 0) {
        treeRows_.replace({});
        treeReady_ = true;
        emit treeProjectionChanged();
        return;
    }

    const auto samePath = [](const QString &left, const QString &right) {
        return normalizedAbsolute(left) == normalizedAbsolute(right);
    };
    const int firstColumn = std::max(0, columnCount - kMaximumTreeDepth);
    TreeRowModel::Record root;
    root.name = millerColumns_.titleAt(firstColumn);
    root.path = millerColumns_.pathAt(firstColumn);
    root.iconName = QStringLiteral("file-folder-open");
    root.depth = 0;
    root.expandable = true;
    root.expanded = !collapsedTreePaths_.contains(root.path);
    root.current = samePath(root.path, currentPath_);
    root.lastSibling = true;
    rows.append(root);

    std::function<void(QVector<ItemModel::Record>, int, int, quint32)> appendChildren;
    appendChildren = [this, &rows, columnCount, &samePath, &appendChildren](
                         QVector<ItemModel::Record> children, int column,
                         int depth, quint32 guideMask) {
        if (depth > kMaximumTreeDepth || rows.size() >= kMaximumItems) return;
        const bool onSelectedSpine = column >= 0 && column < columnCount;
        const QString selectedPath = onSelectedSpine
            ? millerColumns_.selectedPathAt(column) : QString();
        const bool needsSelected = onSelectedSpine && column + 1 < columnCount
            && !selectedPath.isEmpty();
        int selectedIndex = -1;
        if (needsSelected) {
            for (int index = 0; index < children.size(); ++index) {
                if (children.at(index).navigable
                    && samePath(children.at(index).path, selectedPath)) {
                    selectedIndex = index;
                    break;
                }
            }
            if (selectedIndex < 0) {
                ItemModel::Record selected;
                selected.name = millerColumns_.titleAt(column + 1);
                selected.path = selectedPath;
                selected.kind = QStringLiteral("directory");
                selected.iconName = QStringLiteral("file-folder");
                selected.navigable = true;
                int insertion = 0;
                while (insertion < children.size() && children.at(insertion).navigable)
                    ++insertion;
                children.insert(insertion, std::move(selected));
                selectedIndex = insertion;
            }
        }

        const int available = kMaximumItems - rows.size();
        const int reservedDescendants = needsSelected
            ? std::max(0, columnCount - column - 2) : 0;
        const int maximumHere = std::max(0, available - reservedDescendants);
        if (children.size() > maximumHere) {
            if (needsSelected && maximumHere > 0 && selectedIndex >= maximumHere) {
                ItemModel::Record selected = children.at(selectedIndex);
                children.resize(maximumHere - 1);
                children.append(std::move(selected));
            } else {
                children.resize(maximumHere);
            }
        }

        for (int index = 0; index < children.size() && rows.size() < kMaximumItems; ++index) {
            const ItemModel::Record &source = children.at(index);
            const bool last = index + 1 == children.size();
            const bool selectedBranch = needsSelected && source.navigable
                && samePath(source.path, selectedPath);
            const bool explicitlyExpanded = source.navigable
                && expandedTreePaths_.contains(source.path);
            const bool expanded = source.navigable
                && !collapsedTreePaths_.contains(source.path)
                && (selectedBranch || explicitlyExpanded);
            TreeRowModel::Record record;
            record.name = source.name;
            record.path = source.path;
            record.iconName = source.navigable
                ? (expanded ? QStringLiteral("file-folder-open") : source.iconName)
                : source.iconName;
            record.depth = depth;
            record.guideMask = guideMask;
            record.expandable = source.navigable;
            record.expanded = expanded;
            record.current = samePath(source.path, currentPath_);
            record.lastSibling = last;
            rows.append(std::move(record));
            if (!expanded) continue;
            quint32 childMask = guideMask;
            if (!last && depth > 0 && depth <= 32)
                childMask |= quint32(1) << (depth - 1);
            if (selectedBranch) {
                appendChildren(millerColumns_.recordsAt(column + 1), column + 1,
                               depth + 1, childMask);
            } else {
                const auto cached = treeExpansionRecords_.constFind(source.path);
                if (cached != treeExpansionRecords_.cend())
                    appendChildren(cached.value(), -1, depth + 1, childMask);
            }
        }
    };
    if (root.expanded)
        appendChildren(millerColumns_.recordsAt(firstColumn), firstColumn, 1, 0);
    for (int index = 0; index < rows.size(); ++index) {
        rows[index].branchContinues = index + 1 < rows.size()
            && rows.at(index + 1).depth > rows.at(index).depth;
    }
    const bool revealCurrent = !samePath(treeProjectedCurrentPath_, currentPath_);
    treeRows_.replace(std::move(rows));
    treeProjectedCurrentPath_ = currentPath_;
    treeReady_ = true;
    const int currentRow = treeRows_.currentRow();
    emit treeProjectionChanged();
    if (revealCurrent && currentRow >= 0) emit treeRevealRequested(currentRow);
}

void FilesBackend::toggleTreeItem(int row) {
    if (busy() || mutationBusy_ || pendingPlan_.valid || pendingBatchRename_.valid) return;
    const TreeRowModel::Record *record = treeRows_.recordAt(row);
    if (!record || !record->expandable) return;
    const QString path = record->path;
    if (record->expanded) {
        if (collapsedTreePaths_.size() >= 64) collapsedTreePaths_.clear();
        collapsedTreePaths_.insert(path);
        expandedTreePaths_.remove(path);
        rebuildTreeProjection();
        return;
    }
    collapsedTreePaths_.remove(path);
    for (int column = 0; column < millerColumns_.rowCount(); ++column) {
        if (normalizedAbsolute(millerColumns_.pathAt(column)) == normalizedAbsolute(path)) {
            rebuildTreeProjection();
            return;
        }
    }
    const auto cached = treeExpansionRecords_.constFind(path);
    if (cached != treeExpansionRecords_.cend()) {
        expandedTreePaths_.insert(path);
        rebuildTreeProjection();
        return;
    }
    loadTreeExpansion(path);
}

void FilesBackend::activateTreeItem(int row) {
    if (mutationBusy_ || pendingPlan_.valid || pendingBatchRename_.valid) return;
    const TreeRowModel::Record *record = treeRows_.recordAt(row);
    if (!record) return;
    const QString path = record->path;
    if (!record->expandable) {
        openPath(path);
        return;
    }
    collapsedTreePaths_.remove(path);
    if (normalizedAbsolute(path) != normalizedAbsolute(currentPath_))
        loadDirectory(path, HistoryMode::Push);
    else
        rebuildTreeProjection();
}

void FilesBackend::cancelOccupation() {
    ++occupationRevision_;
    QObject *command = occupationCommand_;
    occupationCommand_ = nullptr;
    if (command) static_cast<JsonCommand *>(command)->cancel();
    if (occupationBusy_) {
        occupationBusy_ = false;
        emit occupationChanged();
    }
}

void FilesBackend::runOccupation() {
    cancelOccupation();
    if (currentPath_.isEmpty() || viewMode_ != QStringLiteral("details")
        || !occupationDetailsEnabled_) return;
    items_.clearOccupation();
    occupationRows_.clear();
    const quint64 revision = ++occupationRevision_;
    const QString root = currentPath_;
    QStringList arguments = {
        QStringLiteral("occupation"), root,
        QStringLiteral("--limit"), QStringLiteral("256"),
        QStringLiteral("--entry-limit"), QStringLiteral("65536"),
        QStringLiteral("--depth-limit"), QStringLiteral("64"),
        QStringLiteral("--deadline-ms"), QStringLiteral("2500"),
        QStringLiteral("--format"), QStringLiteral("json")};
    if (showHidden_) arguments.append(QStringLiteral("--hidden"));
    occupationBusy_ = true;
    emit occupationChanged();
    setBusyDelta(1);
    occupationCommand_ = new JsonCommand(backendPath_, arguments, 8 * 1024 * 1024, 4000,
        [this, revision, root](int exitCode, const QJsonObject &object,
                               const QString &reason) {
            setBusyDelta(-1);
            if (revision != occupationRevision_) return;
            occupationCommand_ = nullptr;
            occupationBusy_ = false;
            QVector<OccupationModel::Record> records;
            QString allocatedSize;
            QString logicalSize;
            int scannedEntries = 0;
            int fileCount = 0;
            int directoryCount = 0;
            bool partial = false;
            if (!reason.isEmpty() || exitCode != 0
                || !parseOccupation(object, root, &records, &allocatedSize,
                                    &logicalSize, &scannedEntries, &fileCount,
                                    &directoryCount, &partial)) {
                occupationRows_.clear();
                items_.clearOccupation();
                occupationAllocatedSize_.clear();
                occupationLogicalSize_.clear();
                occupationScannedEntries_ = 0;
                occupationFileCount_ = 0;
                occupationDirectoryCount_ = 0;
                occupationPartial_ = true;
                setStatus(QStringLiteral("synapse.files.status.occupation-failed"));
            } else {
                QVector<ItemModel::OccupationProjection> projection;
                projection.reserve(records.size());
                for (const OccupationModel::Record &record : std::as_const(records)) {
                    projection.append(ItemModel::OccupationProjection{
                        record.path, record.logicalSize, record.allocatedSize,
                        record.sharePermille, record.fileCount, record.directoryCount,
                        record.complete});
                }
                items_.replaceOccupation(projection);
                occupationRows_.replace(std::move(records));
                occupationAllocatedSize_ = allocatedSize;
                occupationLogicalSize_ = logicalSize;
                occupationScannedEntries_ = scannedEntries;
                occupationFileCount_ = fileCount;
                occupationDirectoryCount_ = directoryCount;
                occupationPartial_ = partial;
                setStatus(partial ? QStringLiteral("synapse.files.status.occupation-partial")
                                  : QStringLiteral("synapse.files.status.occupation-complete"),
                          allocatedSize);
            }
            emit occupationChanged();
        }, this);
}

void FilesBackend::refreshOccupation() {
    if (viewMode_ == QStringLiteral("details") && occupationDetailsEnabled_)
        runOccupation();
}

void FilesBackend::selectOccupationItem(int row) {
    const OccupationModel::Record *record = occupationRows_.recordAt(row);
    if (record) (void)items_.selectPath(record->path);
}

void FilesBackend::activateOccupationItem(int row) {
    if (mutationBusy_ || pendingPlan_.valid || pendingBatchRename_.valid) return;
    const OccupationModel::Record *record = occupationRows_.recordAt(row);
    if (!record) return;
    const QString path = record->path;
    if (record->navigable) {
        loadDirectory(path, HistoryMode::Push);
    } else if (items_.selectPath(path)) {
        openSelected();
    }
}

void FilesBackend::activateMillerColumn(int column) {
    if (mutationBusy_ || pendingPlan_.valid || pendingBatchRename_.valid) return;
    const QString path = millerColumns_.pathAt(column);
    if (!path.isEmpty() && path != currentPath_) loadDirectory(path, HistoryMode::Push);
}

void FilesBackend::selectMillerItem(int column, int row) {
    if (mutationBusy_ || pendingPlan_.valid || pendingBatchRename_.valid) return;
    const ItemModel::Record *record = millerColumns_.recordAt(column, row);
    if (!record) return;
    const ItemModel::Record selected = *record;
    if (selected.navigable) {
        loadDirectory(selected.path, HistoryMode::Push);
        return;
    }
    const QString columnPath = millerColumns_.pathAt(column);
    if (columnPath == currentPath_) {
        (void)items_.selectPath(selected.path);
        return;
    }
    pendingMillerSelection_ = selected.path;
    pendingMillerOpen_ = false;
    loadDirectory(columnPath, HistoryMode::Push);
}

void FilesBackend::openMillerItem(int column, int row) {
    if (mutationBusy_ || pendingPlan_.valid || pendingBatchRename_.valid) return;
    const ItemModel::Record *record = millerColumns_.recordAt(column, row);
    if (!record) return;
    const ItemModel::Record selected = *record;
    if (selected.navigable) {
        loadDirectory(selected.path, HistoryMode::Push);
        return;
    }
    const QString columnPath = millerColumns_.pathAt(column);
    if (columnPath == currentPath_) {
        if (items_.selectPath(selected.path)) openSelected();
        return;
    }
    pendingMillerSelection_ = selected.path;
    pendingMillerOpen_ = true;
    loadDirectory(columnPath, HistoryMode::Push);
}

void FilesBackend::requestRecursiveSearch(const QString &query, const QString &type,
                                          const QString &extension) {
    static const QRegularExpression extensionPattern(QStringLiteral("^[A-Za-z0-9_+-]{0,32}$"));
    const QByteArray encoded = query.toUtf8();
    if (currentPath_.isEmpty() || query.isEmpty() || encoded.size() > 128 ||
        query.contains(QLatin1Char('/')) || query.contains(QChar::Null) ||
        (type != QStringLiteral("any") && type != QStringLiteral("file") &&
         type != QStringLiteral("directory")) ||
        !extensionPattern.match(extension).hasMatch()) {
        setStatus(QStringLiteral("synapse.files.status.search-invalid"));
        return;
    }
    for (const QChar character : query) {
        if (character.unicode() < 0x20 || character.unicode() == 0x7f) {
            setStatus(QStringLiteral("synapse.files.status.search-invalid"));
            return;
        }
    }
    cancelRecursiveSearch();
    const quint64 revision = ++recursiveSearchRevision_;
    recursiveSearchQuery_ = query;
    recursiveSearchProvider_.clear();
    recursiveSearchTruncated_ = false;
    recursiveSearchBusy_ = true;
    emit recursiveSearchChanged();
    runRecursiveSearch(revision, query, type, extension, !indexProviderPath_.isEmpty());
}

void FilesBackend::runRecursiveSearch(quint64 revision, const QString &query,
                                      const QString &type, const QString &extension,
                                      bool tryIndex) {
    QString program;
    QStringList arguments;
    int timeout = 3000;
    if (tryIndex) {
        program = indexProviderPath_;
        arguments = {QStringLiteral("query"), currentPath_, query,
                     QStringLiteral("--limit"), QStringLiteral("128"),
                     QStringLiteral("--entry-limit"), QStringLiteral("1000000"),
                     QStringLiteral("--deadline-ms"), QStringLiteral("1000"),
                     QStringLiteral("--type"), type};
        timeout = 1600;
    } else {
        program = backendPath_;
        arguments = {QStringLiteral("search"), currentPath_, query,
                     QStringLiteral("--limit"), QStringLiteral("128"),
                     QStringLiteral("--entry-limit"), QStringLiteral("65536"),
                     QStringLiteral("--depth-limit"), QStringLiteral("64"),
                     QStringLiteral("--deadline-ms"), QStringLiteral("2000"),
                     QStringLiteral("--type"), type};
    }
    if (!extension.isEmpty()) arguments.append({QStringLiteral("--extension"), extension});
    if (showHidden_) arguments.append(QStringLiteral("--hidden"));
    arguments.append({QStringLiteral("--format"), QStringLiteral("json")});
    recursiveSearchCommand_ = new JsonCommand(
        program, arguments, 8 * 1024 * 1024, timeout,
        [this, revision, query, type, extension, tryIndex](
            int exitCode, const QJsonObject &object, const QString &reason) {
            if (revision != recursiveSearchRevision_) return;
            recursiveSearchCommand_ = nullptr;
            QVector<SearchResultModel::Record> records;
            QString provider;
            bool truncated = false;
            const bool valid = reason.isEmpty() && exitCode == 0 &&
                parseRecursiveSearch(object, query, &records, &provider, &truncated) &&
                provider == (tryIndex ? QStringLiteral("index") : QStringLiteral("streaming"));
            if (!valid && tryIndex) {
                runRecursiveSearch(revision, query, type, extension, false);
                return;
            }
            recursiveSearchBusy_ = false;
            if (!valid) {
                recursiveResults_.clear();
                recursiveSearchProvider_.clear();
                recursiveSearchTruncated_ = false;
                setStatus(QStringLiteral("synapse.files.status.search-failed"));
                emit recursiveSearchChanged();
                return;
            }
            recursiveResults_.replace(std::move(records));
            recursiveSearchProvider_ = provider;
            recursiveSearchTruncated_ = truncated;
            setStatus(truncated ? QStringLiteral("synapse.files.status.search-truncated")
                                : QStringLiteral("synapse.files.status.search-results"),
                      QString::number(recursiveResults_.rowCount()));
            emit recursiveSearchChanged();
        }, this);
}

void FilesBackend::cancelRecursiveSearch() {
    ++recursiveSearchRevision_;
    if (recursiveSearchCommand_) {
        delete recursiveSearchCommand_;
        recursiveSearchCommand_ = nullptr;
    }
    const bool changed = recursiveSearchBusy_ || !recursiveSearchQuery_.isEmpty() ||
        !recursiveSearchProvider_.isEmpty() || recursiveSearchTruncated_ ||
        recursiveResults_.rowCount() > 0;
    recursiveSearchBusy_ = false;
    recursiveSearchQuery_.clear();
    recursiveSearchProvider_.clear();
    recursiveSearchTruncated_ = false;
    recursiveResults_.clear();
    if (changed) emit recursiveSearchChanged();
}

void FilesBackend::activateRecursiveResult(int row) {
    if (recursiveSearchBusy_ || mutationBusy_ || pendingPlan_.valid ||
        pendingBatchRename_.valid) return;
    const SearchResultModel::Record *record = recursiveResults_.recordAt(row);
    if (!record) return;
    const SearchResultModel::Record selected = *record;
    cancelRecursiveSearch();
    if (selected.navigable) {
        loadDirectory(selected.path, HistoryMode::Push);
        return;
    }
    pendingMillerSelection_ = selected.path;
    pendingMillerOpen_ = true;
    loadDirectory(QFileInfo(selected.path).absolutePath(), HistoryMode::Push);
}

void FilesBackend::toggleHidden() {
    showHidden_ = !showHidden_;
    expandedTreePaths_.clear();
    treeExpansionRecords_.clear();
    emit showHiddenChanged();
    refresh();
}

QVector<ItemModel::Record> FilesBackend::selectedRecords() const { return items_.selectedRecords(); }

bool FilesBackend::rejectReadOnlyMutation() {
    if (!readOnly_) return false;
    setStatus(QStringLiteral("synapse.files.status.invalid-operation"));
    return true;
}

void FilesBackend::publishClipboard() {
    if (clipboardPublisher_) clipboardPublisher_(clipboardPaths_, clipboardMove_);
}

void FilesBackend::copySelected() {
    if (rejectReadOnlyMutation()) return;
    const QVector<ItemModel::Record> selected = selectedRecords();
    if (selected.isEmpty()) return;
    QStringList paths;
    for (const ItemModel::Record &record : selected) paths.append(record.path);
    setSharedClipboard(paths, false);
    publishClipboard();
    setStatus(QStringLiteral("synapse.files.status.copied"), QString::number(selected.size()));
}

void FilesBackend::cutSelected() {
    if (rejectReadOnlyMutation()) return;
    const QVector<ItemModel::Record> selected = selectedRecords();
    if (selected.isEmpty()) return;
    QStringList paths;
    for (const ItemModel::Record &record : selected) paths.append(record.path);
    setSharedClipboard(paths, true);
    publishClipboard();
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

void FilesBackend::requestPermanentDelete() {
    if (rejectReadOnlyMutation()) return;
    const QVector<ItemModel::Record> selected = selectedRecords();
    if (selected.isEmpty()) return;
    QStringList paths;
    for (const ItemModel::Record &record : selected) paths.append(record.path);
    beginPlan(QStringLiteral("delete"), paths, QString(), QString(), false);
}

void FilesBackend::requestCreateArchive(const QString &name) {
    if (rejectReadOnlyMutation() || !validateLeafName(name)) {
        setStatus(QStringLiteral("synapse.files.status.archive-invalid"));
        return;
    }
    const QString lower = name.toLower();
    if (!lower.endsWith(QStringLiteral(".zip")) &&
        !lower.endsWith(QStringLiteral(".tar")) &&
        !lower.endsWith(QStringLiteral(".tar.gz")) &&
        !lower.endsWith(QStringLiteral(".tgz")) &&
        !lower.endsWith(QStringLiteral(".tar.zst"))) {
        setStatus(QStringLiteral("synapse.files.status.archive-invalid"));
        return;
    }
    const QVector<ItemModel::Record> selected = selectedRecords();
    if (selected.isEmpty()) return;
    QStringList paths;
    for (const ItemModel::Record &record : selected) paths.append(record.path);
    const QString destination = QDir(currentPath_).absoluteFilePath(name);
    beginPlan(QStringLiteral("archive"), paths, destination, destination, true);
}

void FilesBackend::requestExtractArchive(const QString &folderName) {
    if (rejectReadOnlyMutation() || !validateLeafName(folderName)) {
        setStatus(QStringLiteral("synapse.files.status.archive-invalid"));
        return;
    }
    const QVector<ItemModel::Record> selected = selectedRecords();
    if (selected.size() != 1 || selected.first().navigable) {
        setStatus(QStringLiteral("synapse.files.status.archive-invalid"));
        return;
    }
    const QString destination = QDir(currentPath_).absoluteFilePath(folderName);
    beginPlan(QStringLiteral("extract"), {selected.first().path}, destination,
              destination, true);
}

void FilesBackend::requestArchiveList() {
    if (mutationBusy_ || pendingPlan_.valid || pendingBatchRename_.valid) return;
    const QVector<ItemModel::Record> selected = selectedRecords();
    if (selected.size() != 1 || selected.first().navigable) {
        setStatus(QStringLiteral("synapse.files.status.archive-invalid"));
        return;
    }
    const QString path = selected.first().path;
    setMutationBusy(true);
    runJson({QStringLiteral("archive-list"), path, QStringLiteral("--format"),
             QStringLiteral("json")}, 8 * 1024 * 1024, 10000,
            [this, path](int exitCode, const QJsonObject &object, const QString &reason) {
        setMutationBusy(false);
        QVector<ArchiveEntryModel::Record> records;
        QString format;
        int count = 0, unsafe = 0;
        if (!reason.isEmpty() || exitCode != 0 ||
            !parseArchiveList(object, path, &records, &format, &count, &unsafe)) {
            setStatus(QStringLiteral("synapse.files.status.archive-list-failed"));
            return;
        }
        archiveName_ = QFileInfo(path).fileName();
        archiveFormat_ = format;
        archiveEntryCount_ = count;
        archiveUnsafeCount_ = unsafe;
        archiveEntries_.replace(std::move(records));
        emit archiveChanged();
    });
}

void FilesBackend::closeArchiveList() {
    if (archiveName_.isEmpty() && archiveEntries_.rowCount() == 0) return;
    archiveName_.clear();
    archiveFormat_.clear();
    archiveEntryCount_ = 0;
    archiveUnsafeCount_ = 0;
    archiveEntries_.clear();
    emit archiveChanged();
}

void FilesBackend::requestUndo() {
    if (rejectReadOnlyMutation() || undoJournal_.isEmpty() || mutationBusy_ ||
        pendingPlan_.valid || pendingBatchRename_.valid) return;
    const JournalEntry &entry = undoJournal_.last();
    beginPlan(entry.reverseAction, entry.reverseSources,
              entry.reverseDestinationArgument, entry.reverseDestinationDisplay,
              entry.reverseHasDestination, false, 1);
}

void FilesBackend::requestRedo() {
    if (rejectReadOnlyMutation() || redoJournal_.isEmpty() || mutationBusy_ ||
        pendingPlan_.valid || pendingBatchRename_.valid) return;
    const JournalEntry &entry = redoJournal_.last();
    beginPlan(entry.action, entry.sources, entry.destinationArgument,
              entry.destinationDisplay, entry.hasDestination, false, 2);
}

void FilesBackend::requestBatchRename(const QString &rule, const QString &text,
                                      const QString &match, const QString &replacement) {
    if (rejectReadOnlyMutation() || mutationBusy_ || pendingPlan_.valid
        || pendingBatchRename_.valid) return;
    const bool replace = rule == QStringLiteral("replace");
    if ((rule != QStringLiteral("prefix") && rule != QStringLiteral("suffix") && !replace)
        || (replace && (!text.isEmpty() || !validBatchText(match, false)
            || !validBatchText(replacement, true)))
        || (!replace && (!validBatchText(text, false) || !match.isEmpty()
            || !replacement.isEmpty()))) {
        setStatus(QStringLiteral("synapse.files.status.batch-rename-invalid"));
        return;
    }
    const QVector<ItemModel::Record> selected = selectedRecords();
    if (selected.isEmpty() || selected.size() > kMaximumOperands) {
        setStatus(QStringLiteral("synapse.files.status.batch-rename-invalid"));
        return;
    }
    PendingBatchRename expected;
    expected.rule = rule;
    expected.text = text;
    expected.match = match;
    expected.replacement = replacement;
    expected.contextRevision = listRevision_;
    for (const ItemModel::Record &record : selected) expected.sources.append(record.path);
    setMutationBusy(true);
    runJson(batchRenameArguments(expected, false), 8 * 1024 * 1024, 10000,
            [this, expected](int exitCode, const QJsonObject &object, const QString &reason) {
        setMutationBusy(false);
        PendingBatchRename validated;
        if (expected.contextRevision != listRevision_) {
            setStatus(QStringLiteral("synapse.files.status.plan-stale"));
            return;
        }
        if (!reason.isEmpty() || exitCode != 0
            || !validateBatchRenamePlan(object, expected, &validated)) {
            setStatus(QStringLiteral("synapse.files.status.batch-rename-plan-failed"));
            return;
        }
        pendingBatchRename_ = validated;
        batchRenameRows_.replace(validated.rows);
        emit batchRenameChanged();
    });
}

void FilesBackend::beginPlan(const QString &action, const QStringList &sources,
                             const QString &destinationArgument, const QString &destinationDisplay,
                             bool hasDestination, bool clipboardMove, int journalMode) {
    if (rejectReadOnlyMutation()) return;
    static const QSet<QString> allowed = {QStringLiteral("mkdir"), QStringLiteral("touch"),
        QStringLiteral("rename"), QStringLiteral("copy"), QStringLiteral("move"),
        QStringLiteral("trash"), QStringLiteral("restore"), QStringLiteral("delete"),
        QStringLiteral("archive"), QStringLiteral("extract")};
    if (!allowed.contains(action) || sources.isEmpty() || sources.size() > kMaximumOperands
        || pendingPlan_.valid || pendingBatchRename_.valid || mutationBusy_) {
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
    expected.destinationWasDirectory = hasDestination
        && QFileInfo(destinationDisplay).isDir();
    expected.journalMode = journalMode;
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

bool FilesBackend::validateApply(const QJsonObject &object, const PendingPlan &expected,
                                 QStringList *trashIds) const {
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
    const QJsonValue trashValue = object.value(QStringLiteral("trashIds"));
    if (!trashValue.isArray()) return false;
    const QJsonArray values = trashValue.toArray();
    if ((expected.action == QStringLiteral("trash") && values.size() != expected.count) ||
        (expected.action != QStringLiteral("trash") && !values.isEmpty()))
        return false;
    QStringList parsedTrashIds;
    QSet<QString> unique;
    static const QRegularExpression idPattern(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9._-]{0,254}$"));
    for (const QJsonValue &value : values) {
        if (!value.isString() || !idPattern.match(value.toString()).hasMatch() ||
            unique.contains(value.toString()))
            return false;
        unique.insert(value.toString());
        parsedTrashIds.append(value.toString());
    }
    if (trashIds) *trashIds = std::move(parsedTrashIds);
    return true;
}

bool FilesBackend::validBatchText(const QString &text, bool allowEmpty) const {
    if ((!allowEmpty && text.isEmpty()) || text.contains(QChar::Null)
        || text.contains(QLatin1Char('/')) || text.toUtf8().size() > 128) return false;
    for (int index = 0; index < text.size(); ++index) {
        const QChar value = text.at(index);
        if (value.isHighSurrogate()) {
            if (index + 1 >= text.size() || !text.at(index + 1).isLowSurrogate()) return false;
            ++index;
        } else if (value.isLowSurrogate() || value.unicode() < 0x20
                   || value.unicode() == 0x7f) {
            return false;
        }
    }
    return true;
}

QStringList FilesBackend::batchRenameArguments(const PendingBatchRename &plan, bool apply) const {
    QStringList arguments = {apply ? QStringLiteral("apply") : QStringLiteral("plan"),
                             QStringLiteral("batch-rename")};
    arguments.append(plan.sources);
    arguments.append({QStringLiteral("--rule"), plan.rule});
    if (plan.rule == QStringLiteral("replace")) {
        arguments.append({QStringLiteral("--match"), plan.match,
                          QStringLiteral("--replacement"), plan.replacement});
    } else {
        arguments.append({QStringLiteral("--text"), plan.text});
    }
    if (apply)
        arguments.append({QStringLiteral("--confirm"), plan.confirmationToken});
    arguments.append({QStringLiteral("--format"), QStringLiteral("json")});
    return arguments;
}

bool FilesBackend::validateBatchRenamePlan(const QJsonObject &object,
                                           const PendingBatchRename &expected,
                                           PendingBatchRename *validated) const {
    QString schema;
    QString phase;
    QString action;
    QString revision;
    QString confirmation;
    if (!boundedString(object, QStringLiteral("schema"), 128, &schema)
        || schema != QStringLiteral("synapse.files.batch-rename.plan/v1")
        || !boundedString(object, QStringLiteral("phase"), 16, &phase)
        || phase != QStringLiteral("plan")
        || !boundedString(object, QStringLiteral("action"), 32, &action)
        || action != QStringLiteral("batch-rename")
        || !object.value(QStringLiteral("destructive")).isBool()
        || !object.value(QStringLiteral("destructive")).toBool()
        || !boundedString(object, QStringLiteral("revision"), 16, &revision)
        || !QRegularExpression(QStringLiteral("^[0-9a-f]{16}$")).match(revision).hasMatch()
        || !boundedString(object, QStringLiteral("confirmation"), 64, &confirmation)
        || confirmation != QStringLiteral("batch-rename:%1:%2")
            .arg(expected.sources.size()).arg(revision)
        || !object.value(QStringLiteral("appliedCount")).isDouble()
        || object.value(QStringLiteral("appliedCount")).toInt(-1) != 0
        || !object.value(QStringLiteral("rollbackPerformed")).isBool()
        || object.value(QStringLiteral("rollbackPerformed")).toBool()
        || !object.value(QStringLiteral("rule")).isObject()
        || !object.value(QStringLiteral("rows")).isArray()) return false;

    const QJsonObject rule = object.value(QStringLiteral("rule")).toObject();
    QString kind;
    if (!boundedString(rule, QStringLiteral("kind"), 16, &kind) || kind != expected.rule)
        return false;
    if (kind == QStringLiteral("replace")) {
        QString match;
        QString replacement;
        if (!rule.value(QStringLiteral("text")).isNull()
            || !boundedString(rule, QStringLiteral("match"), 128, &match)
            || !boundedString(rule, QStringLiteral("replacement"), 128, &replacement)
            || match != expected.match || replacement != expected.replacement) return false;
    } else {
        QString text;
        if (!boundedString(rule, QStringLiteral("text"), 128, &text)
            || text != expected.text || !rule.value(QStringLiteral("match")).isNull()
            || !rule.value(QStringLiteral("replacement")).isNull()) return false;
    }

    const QJsonArray rows = object.value(QStringLiteral("rows")).toArray();
    if (rows.size() != expected.sources.size() || rows.isEmpty()
        || rows.size() > kMaximumOperands) return false;
    QSet<QString> remaining(expected.sources.cbegin(), expected.sources.cend());
    QSet<QString> destinations;
    QVector<BatchRenameModel::Record> parsed;
    parsed.reserve(rows.size());
    QByteArray previousSource;
    for (const QJsonValue &value : rows) {
        if (!value.isObject()) return false;
        const QJsonObject row = value.toObject();
        BatchRenameModel::Record record;
        if (!boundedString(row, QStringLiteral("source"), kMaximumPathBytes - 1,
                           &record.source)
            || !boundedString(row, QStringLiteral("destination"), kMaximumPathBytes - 1,
                              &record.destination)
            || !boundedString(row, QStringLiteral("sourceName"), kMaximumNameBytes,
                              &record.sourceName)
            || !boundedString(row, QStringLiteral("destinationName"), kMaximumNameBytes,
                              &record.destinationName)
            || !validNormalizedAbsolutePath(record.source)
            || !validNormalizedAbsolutePath(record.destination)
            || !validLeafContract(record.sourceName)
            || !validLeafContract(record.destinationName)
            || !remaining.remove(record.source)
            || destinations.contains(record.destination)
            || pathParent(record.source) != pathParent(record.destination)
            || record.source.mid(record.source.lastIndexOf(QLatin1Char('/')) + 1)
                != record.sourceName
            || record.destination.mid(record.destination.lastIndexOf(QLatin1Char('/')) + 1)
                != record.destinationName
            || record.destinationName != expectedBatchDestinationName(
                record.sourceName, expected.rule, expected.text, expected.match,
                expected.replacement)
            || record.source == record.destination) return false;
        const QByteArray sourceBytes = record.source.toUtf8();
        if (!previousSource.isEmpty() && previousSource.compare(sourceBytes) >= 0)
            return false;
        previousSource = sourceBytes;
        destinations.insert(record.destination);
        parsed.append(std::move(record));
    }
    if (!remaining.isEmpty()) return false;
    *validated = expected;
    validated->valid = true;
    validated->rows = std::move(parsed);
    validated->revision = revision;
    validated->confirmationToken = confirmation;
    validated->typedConfirmation = QStringLiteral("BATCH RENAME %1").arg(rows.size());
    return true;
}

bool FilesBackend::validateBatchRenameApply(const QJsonObject &object,
                                            const PendingBatchRename &expected) const {
    QString schema;
    QString phase;
    QString action;
    QString revision;
    QString confirmation;
    if (!boundedString(object, QStringLiteral("schema"), 128, &schema)
        || schema != QStringLiteral("synapse.files.batch-rename.apply/v1")
        || !boundedString(object, QStringLiteral("phase"), 16, &phase)
        || phase != QStringLiteral("apply")
        || !boundedString(object, QStringLiteral("action"), 32, &action)
        || action != QStringLiteral("batch-rename")
        || !object.value(QStringLiteral("destructive")).isBool()
        || !object.value(QStringLiteral("destructive")).toBool()
        || !boundedString(object, QStringLiteral("revision"), 16, &revision)
        || revision != expected.revision
        || !boundedString(object, QStringLiteral("confirmation"), 64, &confirmation)
        || confirmation != expected.confirmationToken
        || !object.value(QStringLiteral("appliedCount")).isDouble()
        || object.value(QStringLiteral("appliedCount")).toInt(-1) != expected.rows.size()
        || !object.value(QStringLiteral("rollbackPerformed")).isBool()
        || object.value(QStringLiteral("rollbackPerformed")).toBool()
        || !object.value(QStringLiteral("rule")).isObject()
        || !object.value(QStringLiteral("rows")).isArray()) return false;
    const QJsonObject rule = object.value(QStringLiteral("rule")).toObject();
    QString kind;
    if (!boundedString(rule, QStringLiteral("kind"), 16, &kind) || kind != expected.rule)
        return false;
    if (kind == QStringLiteral("replace")) {
        QString match;
        QString replacement;
        if (!rule.value(QStringLiteral("text")).isNull()
            || !boundedString(rule, QStringLiteral("match"), 128, &match)
            || !boundedString(rule, QStringLiteral("replacement"), 128, &replacement)
            || match != expected.match || replacement != expected.replacement) return false;
    } else {
        QString text;
        if (!boundedString(rule, QStringLiteral("text"), 128, &text)
            || text != expected.text || !rule.value(QStringLiteral("match")).isNull()
            || !rule.value(QStringLiteral("replacement")).isNull()) return false;
    }
    const QJsonArray rows = object.value(QStringLiteral("rows")).toArray();
    if (rows.size() != expected.rows.size()) return false;
    for (int index = 0; index < rows.size(); ++index) {
        if (!rows.at(index).isObject()) return false;
        const QJsonObject row = rows.at(index).toObject();
        QString source;
        QString destination;
        QString sourceName;
        QString destinationName;
        const BatchRenameModel::Record &retained = expected.rows.at(index);
        if (!boundedString(row, QStringLiteral("source"), kMaximumPathBytes - 1, &source)
            || !boundedString(row, QStringLiteral("destination"), kMaximumPathBytes - 1,
                              &destination)
            || !boundedString(row, QStringLiteral("sourceName"), kMaximumNameBytes,
                              &sourceName)
            || !boundedString(row, QStringLiteral("destinationName"), kMaximumNameBytes,
                              &destinationName)
            || source != retained.source || destination != retained.destination
            || sourceName != retained.sourceName
            || destinationName != retained.destinationName) return false;
    }
    return true;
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
        QStringList trashIds;
        const bool valid = reason.isEmpty() && exitCode == 0
            && validateApply(object, applying, &trashIds);
        clearPlan();
        if (!valid) {
            setStatus(QStringLiteral("synapse.files.status.apply-failed"));
            refresh();
            return;
        }
        if (applying.clipboardMove) {
            setSharedClipboard({}, false);
            publishClipboard();
        }
        recordJournal(applying, trashIds);
        items_.clearSelection();
        setStatus(QStringLiteral("synapse.files.status.applied"), QString::number(applying.count));
        refresh();
    });
}

void FilesBackend::recordJournal(const PendingPlan &applied,
                                 const QStringList &trashIds) {
    if (applied.journalMode == 1) {
        if (undoJournal_.isEmpty()) return;
        const JournalEntry entry = undoJournal_.takeLast();
        redoJournal_.append(entry);
        while (redoJournal_.size() > 32) redoJournal_.removeFirst();
        emit journalChanged();
        return;
    }
    if (applied.journalMode == 2) {
        if (!redoJournal_.isEmpty()) redoJournal_.removeLast();
    } else {
        redoJournal_.clear();
    }

    JournalEntry entry;
    entry.action = applied.action;
    entry.sources = applied.sources;
    entry.destinationArgument = applied.destinationArgument;
    entry.destinationDisplay = applied.destinationDisplay;
    entry.hasDestination = applied.hasDestination;
    if (applied.action == QStringLiteral("rename") && applied.sources.size() == 1) {
        entry.reverseAction = QStringLiteral("rename");
        entry.reverseSources = {applied.destinationDisplay};
        entry.reverseDestinationArgument = QFileInfo(applied.sources.first()).fileName();
        entry.reverseDestinationDisplay = applied.sources.first();
        entry.reverseHasDestination = true;
    } else if (applied.action == QStringLiteral("move")) {
        const QString parent = QFileInfo(applied.sources.first()).absolutePath();
        for (const QString &source : applied.sources) {
            if (QFileInfo(source).absolutePath() != parent) return;
            entry.reverseSources.append(applied.destinationWasDirectory
                ? QDir(applied.destinationDisplay).absoluteFilePath(QFileInfo(source).fileName())
                : applied.destinationDisplay);
        }
        entry.reverseAction = QStringLiteral("move");
        entry.reverseDestinationArgument = applied.sources.size() == 1 &&
                !applied.destinationWasDirectory ? applied.sources.first() : parent;
        entry.reverseDestinationDisplay = entry.reverseDestinationArgument;
        entry.reverseHasDestination = true;
    } else if (applied.action == QStringLiteral("trash") &&
               trashIds.size() == applied.sources.size()) {
        entry.reverseAction = QStringLiteral("restore");
        entry.reverseSources = trashIds;
        entry.reverseHasDestination = false;
    } else {
        if (applied.journalMode == 2) emit journalChanged();
        return;
    }
    undoJournal_.append(std::move(entry));
    while (undoJournal_.size() > 32) undoJournal_.removeFirst();
    emit journalChanged();
}

void FilesBackend::cancelPendingPlan() {
    if (!mutationBusy_) clearPlan();
}

void FilesBackend::clearPlan() {
    if (!pendingPlan_.valid) return;
    pendingPlan_ = PendingPlan();
    emit planChanged();
}

void FilesBackend::applyPendingBatchRename(const QString &typedConfirmation) {
    if (rejectReadOnlyMutation() || !pendingBatchRename_.valid || mutationBusy_) return;
    if (pendingBatchRename_.contextRevision != listRevision_) {
        clearBatchRename();
        setStatus(QStringLiteral("synapse.files.status.plan-stale"));
        return;
    }
    if (typedConfirmation != pendingBatchRename_.typedConfirmation) {
        setStatus(QStringLiteral("synapse.files.status.confirmation-mismatch"));
        return;
    }
    const PendingBatchRename applying = pendingBatchRename_;
    setMutationBusy(true);
    runJson(batchRenameArguments(applying, true), 8 * 1024 * 1024, 30000,
            [this, applying](int exitCode, const QJsonObject &object, const QString &reason) {
        setMutationBusy(false);
        const bool valid = reason.isEmpty() && exitCode == 0
            && validateBatchRenameApply(object, applying);
        clearBatchRename();
        if (!valid) {
            setStatus(QStringLiteral("synapse.files.status.batch-rename-apply-failed"));
            refresh();
            return;
        }
        items_.clearSelection();
        setStatus(QStringLiteral("synapse.files.status.batch-rename-applied"),
                  QString::number(applying.rows.size()));
        refresh();
    });
}

void FilesBackend::cancelPendingBatchRename() {
    if (!mutationBusy_) clearBatchRename();
}

void FilesBackend::clearBatchRename() {
    if (!pendingBatchRename_.valid && batchRenameRows_.rowCount() == 0) return;
    pendingBatchRename_ = PendingBatchRename();
    batchRenameRows_.clear();
    emit batchRenameChanged();
}

void FilesBackend::loadPreview(const ItemModel::Record &record) {
    const quint64 revision = ++previewRevision_;
    previewName_ = record.name;
    previewKind_ = record.kind;
    previewSize_ = record.size;
    previewText_.clear();
    previewIconName_ = record.iconName;
    previewUrl_ = QUrl();
    previewChildCount_ = 0;
    previewFileCount_ = 0;
    previewDirectoryCount_ = 0;
    previewTotalFileSize_.clear();
    previewSummaryTruncated_ = false;
    emit previewChanged();
    QStringList arguments;
    if (record.kind == QStringLiteral("directory")) {
        arguments = {QStringLiteral("directory-summary"), record.path,
                     QStringLiteral("--limit"), QStringLiteral("4096"),
                     QStringLiteral("--format"), QStringLiteral("json")};
        if (showHidden_) arguments.append(QStringLiteral("--hidden"));
    } else {
        arguments = {QStringLiteral("preview"), record.path, QStringLiteral("--format"),
                     QStringLiteral("json")};
    }
    runJson(arguments, 256 * 1024, 5000,
            [this, revision, record](int exitCode, const QJsonObject &object,
                                     const QString &reason) {
        if (revision != previewRevision_) return;
        const bool valid = record.kind == QStringLiteral("directory")
            ? parseDirectorySummary(object, record) : parsePreview(object, record);
        if (!reason.isEmpty() || exitCode != 0 || !valid) {
            previewText_.clear();
            previewUrl_ = QUrl();
            previewChildCount_ = 0;
            previewFileCount_ = 0;
            previewDirectoryCount_ = 0;
            previewTotalFileSize_.clear();
            previewSummaryTruncated_ = false;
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
    previewChildCount_ = 0;
    previewFileCount_ = 0;
    previewDirectoryCount_ = 0;
    previewTotalFileSize_.clear();
    previewSummaryTruncated_ = false;
    emit previewChanged();
}

bool FilesBackend::validLocationQuery(const QString &query) const {
    if (!query.startsWith(QLatin1Char('/')) || query.contains(QChar::Null)
        || query.toUtf8().size() >= kMaximumPathBytes) return false;
    for (int index = 0; index < query.size(); ++index) {
        const QChar value = query.at(index);
        if (value.isHighSurrogate()) {
            if (index + 1 >= query.size() || !query.at(index + 1).isLowSurrogate()) return false;
            ++index;
        } else if (value.isLowSurrogate() || value.unicode() < 0x20
                   || value.unicode() == 0x7f) {
            return false;
        }
    }
    const QStringList components = query.split(QLatin1Char('/'), Qt::KeepEmptyParts);
    for (int index = 1; index < components.size(); ++index) {
        const QString &component = components.at(index);
        const bool trailing = index + 1 == components.size() && component.isEmpty();
        if ((!trailing && component.isEmpty()) || component == QStringLiteral(".")
            || component == QStringLiteral("..") || component.toUtf8().size() > 255)
            return false;
    }
    return true;
}

void FilesBackend::loadLocationSuggestions() {
    QVector<LocationCompletionModel::Record> records;
    QSet<QString> paths;
    for (const PlaceModel::Record &place : places_.records()) {
        if (!place.available || paths.contains(place.path)
            || !validNormalizedAbsolutePath(place.path)) continue;
        LocationCompletionModel::Record record;
        record.path = place.path;
        record.name = QFileInfo(place.path).fileName();
        if (record.name.isEmpty()) record.name = QStringLiteral("/");
        record.labelId = QStringLiteral("synapse.files.place.") + place.id;
        paths.insert(record.path);
        records.append(std::move(record));
    }
    for (int index = history_.size() - 1; index >= 0 && records.size() < 64; --index) {
        const QString &path = history_.at(index);
        if (paths.contains(path) || !validNormalizedAbsolutePath(path)) continue;
        LocationCompletionModel::Record record;
        record.path = path;
        record.name = QFileInfo(path).fileName();
        if (record.name.isEmpty()) record.name = QStringLiteral("/");
        paths.insert(path);
        records.append(std::move(record));
    }
    locationCompletions_.replace(std::move(records));
    setStatus(QStringLiteral("synapse.files.status.goto-results"),
              QString::number(locationCompletions_.rowCount()));
}

bool FilesBackend::commandEnabled(const QString &actionId) const {
    if (mutationBusy_ || pendingPlan_.valid || pendingBatchRename_.valid) return false;
    if (actionId == QStringLiteral("navigation.back")) return canGoBack();
    if (actionId == QStringLiteral("navigation.forward")) return canGoForward();
    if (actionId == QStringLiteral("navigation.up")) return canGoUp();
    if (actionId == QStringLiteral("navigation.home"))
        return currentPath_ != QDir::homePath();
    if (actionId == QStringLiteral("navigation.refresh")) return !currentPath_.isEmpty();
    if (actionId == QStringLiteral("history.undo")) return canUndo();
    if (actionId == QStringLiteral("history.redo")) return canRedo();
    if (actionId == QStringLiteral("view.grid")) return viewMode_ != QStringLiteral("grid");
    if (actionId == QStringLiteral("view.list")) return viewMode_ != QStringLiteral("list");
    if (actionId == QStringLiteral("visibility.hidden-toggle")) return !currentPath_.isEmpty();
    if (actionId == QStringLiteral("selection.open")) {
        const QVector<ItemModel::Record> selected = selectedRecords();
        return selected.size() == 1 && !selected.first().navigable;
    }
    if (actionId == QStringLiteral("selection.copy") ||
        actionId == QStringLiteral("selection.cut") ||
        actionId == QStringLiteral("selection.trash") ||
        actionId == QStringLiteral("selection.delete"))
        return !readOnly_ && selectedCount() > 0;
    if (actionId == QStringLiteral("selection.paste")) return canPaste();
    if (actionId == QStringLiteral("selection.archive-list")) {
        const QVector<ItemModel::Record> selected = selectedRecords();
        return selected.size() == 1 && !selected.first().navigable;
    }
    if (actionId == QStringLiteral("selection.clear")) return selectedCount() > 0;
    return false;
}

void FilesBackend::invokeCommandId(const QString &actionId) {
    if (actionId == QStringLiteral("navigation.back")) goBack();
    else if (actionId == QStringLiteral("navigation.forward")) goForward();
    else if (actionId == QStringLiteral("navigation.up")) goUp();
    else if (actionId == QStringLiteral("navigation.home"))
        loadDirectory(QDir::homePath(), HistoryMode::Push);
    else if (actionId == QStringLiteral("navigation.refresh")) refresh();
    else if (actionId == QStringLiteral("history.undo")) requestUndo();
    else if (actionId == QStringLiteral("history.redo")) requestRedo();
    else if (actionId == QStringLiteral("view.grid")) setViewMode(QStringLiteral("grid"));
    else if (actionId == QStringLiteral("view.list")) setViewMode(QStringLiteral("list"));
    else if (actionId == QStringLiteral("visibility.hidden-toggle")) toggleHidden();
    else if (actionId == QStringLiteral("selection.open")) openSelected();
    else if (actionId == QStringLiteral("selection.copy")) copySelected();
    else if (actionId == QStringLiteral("selection.cut")) cutSelected();
    else if (actionId == QStringLiteral("selection.paste")) pasteClipboard();
    else if (actionId == QStringLiteral("selection.trash")) requestTrash();
    else if (actionId == QStringLiteral("selection.delete")) requestPermanentDelete();
    else if (actionId == QStringLiteral("selection.archive-list")) requestArchiveList();
    else if (actionId == QStringLiteral("selection.clear")) items_.clearSelection();
}

bool FilesBackend::parseArchiveList(const QJsonObject &object, const QString &expectedPath,
                                    QVector<ArchiveEntryModel::Record> *records,
                                    QString *format, int *entryCount,
                                    int *unsafeCount) const {
    QString schema;
    QString path;
    QString parsedFormat;
    QString filter;
    if (!boundedString(object, QStringLiteral("schema"), 96, &schema) ||
        schema != QStringLiteral("synapse.files.archive/v1") ||
        !boundedString(object, QStringLiteral("path"), kMaximumPathBytes - 1, &path) ||
        path != expectedPath || !boundedString(object, QStringLiteral("format"), 96,
                                                &parsedFormat) ||
        !boundedString(object, QStringLiteral("filter"), 64, &filter) ||
        !object.value(QStringLiteral("items")).isArray() ||
        !object.value(QStringLiteral("entryCount")).isDouble() ||
        !object.value(QStringLiteral("unsafeCount")).isDouble() ||
        !object.value(QStringLiteral("totalBytes")).isDouble())
        return false;
    const QJsonArray values = object.value(QStringLiteral("items")).toArray();
    const int count = object.value(QStringLiteral("entryCount")).toInt(-1);
    const int unsafe = object.value(QStringLiteral("unsafeCount")).toInt(-1);
    if (count != values.size() || count < 0 || count > 10000 || unsafe < 0 ||
        unsafe > count || object.value(QStringLiteral("totalBytes")).toDouble() < 0)
        return false;
    QVector<ArchiveEntryModel::Record> parsed;
    parsed.reserve(std::min(count, 256));
    int computedUnsafe = 0;
    static const QSet<QString> kinds = {QStringLiteral("file"), QStringLiteral("directory"),
                                        QStringLiteral("symlink"), QStringLiteral("unsupported")};
    for (int index = 0; index < values.size(); ++index) {
        if (!values.at(index).isObject()) return false;
        const QJsonObject value = values.at(index).toObject();
        ArchiveEntryModel::Record record;
        qint64 sizeBytes = 0;
        if (!boundedString(value, QStringLiteral("path"), kMaximumPathBytes - 1,
                           &record.member) || record.member.isEmpty() ||
            !boundedString(value, QStringLiteral("kind"), 32, &record.kind) ||
            !kinds.contains(record.kind) ||
            !exactJsonInteger(value.value(QStringLiteral("sizeBytes")), 0,
                              INT64_C(9007199254740991), &sizeBytes) ||
            !value.value(QStringLiteral("safe")).isBool() ||
            !value.value(QStringLiteral("pathTruncated")).isBool())
            return false;
        for (const QChar character : record.member)
            if (character.unicode() < 0x20 || character.unicode() == 0x7f) return false;
        record.sizeBytes = sizeBytes;
        record.safe = value.value(QStringLiteral("safe")).toBool() &&
            !value.value(QStringLiteral("pathTruncated")).toBool();
        if (!record.safe) computedUnsafe++;
        if (index < 256) parsed.append(std::move(record));
    }
    if (computedUnsafe != unsafe) return false;
    *records = std::move(parsed);
    *format = parsedFormat;
    *entryCount = count;
    *unsafeCount = unsafe;
    return true;
}

bool FilesBackend::parseRecursiveSearch(const QJsonObject &object, const QString &query,
                                        QVector<SearchResultModel::Record> *records,
                                        QString *provider, bool *truncated) const {
    QString schema;
    QString parsedProvider;
    QString root;
    QString parsedQuery;
    if (!boundedString(object, QStringLiteral("schema"), 96, &schema) ||
        schema != QStringLiteral("synapse.files.search/v1") ||
        !boundedString(object, QStringLiteral("provider"), 32, &parsedProvider) ||
        (parsedProvider != QStringLiteral("streaming") &&
         parsedProvider != QStringLiteral("index")) ||
        !boundedString(object, QStringLiteral("root"), kMaximumPathBytes - 1, &root) ||
        root != currentPath_ || !boundedString(object, QStringLiteral("query"), 128,
                                                &parsedQuery) || parsedQuery != query)
        return false;
    const QJsonValue values = object.value(QStringLiteral("items"));
    const QJsonValue returned = object.value(QStringLiteral("returnedCount"));
    const QJsonValue scanned = object.value(QStringLiteral("scannedEntries"));
    const QJsonValue matched = object.value(QStringLiteral("matchedEntries"));
    const QJsonValue opened = object.value(QStringLiteral("openedDirectories"));
    const QJsonValue skipped = object.value(QStringLiteral("skippedDirectories"));
    const QJsonValue depth = object.value(QStringLiteral("maximumDepth"));
    const QJsonValue entryHit = object.value(QStringLiteral("entryLimitHit"));
    const QJsonValue resultHit = object.value(QStringLiteral("resultLimitHit"));
    const QJsonValue deadlineHit = object.value(QStringLiteral("deadlineHit"));
    if (!values.isArray() || !returned.isDouble() || !scanned.isDouble() ||
        !matched.isDouble() || !opened.isDouble() || !skipped.isDouble() ||
        !depth.isDouble() || !entryHit.isBool() || !resultHit.isBool() ||
        !deadlineHit.isBool())
        return false;
    const QJsonArray items = values.toArray();
    if (items.size() > 128 || returned.toInt(-1) != items.size() ||
        scanned.toDouble() < 0 || matched.toDouble() < 0 || opened.toDouble() < 0 ||
        skipped.toDouble() < 0 || depth.toInt(-1) < 0 || depth.toInt() > 64)
        return false;
    QVector<SearchResultModel::Record> parsed;
    parsed.reserve(items.size());
    QSet<QString> paths;
    int previousScore = std::numeric_limits<int>::max();
    QString previousPath;
    static const QSet<QString> kinds = {QStringLiteral("directory"), QStringLiteral("file"),
        QStringLiteral("symlink"), QStringLiteral("character-device"),
        QStringLiteral("block-device"), QStringLiteral("fifo"),
        QStringLiteral("socket"), QStringLiteral("other")};
    const QString rootPrefix = root == QStringLiteral("/") ? root : root + QLatin1Char('/');
    for (const QJsonValue &value : items) {
        if (!value.isObject()) return false;
        const QJsonObject item = value.toObject();
        SearchResultModel::Record record;
        qint64 sizeBytes = 0;
        if (!boundedString(item, QStringLiteral("name"), kMaximumNameBytes, &record.name) ||
            !boundedString(item, QStringLiteral("path"), kMaximumPathBytes - 1, &record.path) ||
            !boundedString(item, QStringLiteral("kind"), 32, &record.kind) ||
            !boundedString(item, QStringLiteral("icon"), 96, &record.iconName) ||
            !boundedString(item, QStringLiteral("size"), 64, &record.size) ||
            !validLeafContract(record.name) || !validNormalizedAbsolutePath(record.path) ||
            !record.path.startsWith(rootPrefix) || paths.contains(record.path) ||
            QFileInfo(record.path).fileName() != record.name || !kinds.contains(record.kind) ||
            !validIconName(record.iconName) ||
            !exactJsonInteger(item.value(QStringLiteral("sizeBytes")), 0,
                              INT64_C(9007199254740991), &sizeBytes) ||
            !exactJsonInteger(item.value(QStringLiteral("modifiedEpoch")), 0,
                              INT64_C(9007199254740991), &record.modifiedEpoch))
            return false;
        const QJsonValue scoreValue = item.value(QStringLiteral("score"));
        if (!scoreValue.isDouble()) return false;
        record.score = scoreValue.toInt(-1);
        if (record.score <= 0 || scoreValue.toDouble() != record.score ||
            record.score > previousScore ||
            (record.score == previousScore && !previousPath.isEmpty() &&
             record.path < previousPath))
            return false;
        previousScore = record.score;
        previousPath = record.path;
        record.location = QFileInfo(record.path).absolutePath();
        record.navigable = record.kind == QStringLiteral("directory");
        paths.insert(record.path);
        parsed.append(std::move(record));
    }
    *records = std::move(parsed);
    *provider = parsedProvider;
    *truncated = entryHit.toBool() || resultHit.toBool() || deadlineHit.toBool();
    return true;
}

bool FilesBackend::parseOccupation(const QJsonObject &object, const QString &expectedRoot,
                                   QVector<OccupationModel::Record> *records,
                                   QString *allocatedSize, QString *logicalSize,
                                   int *scannedEntries, int *fileCount,
                                   int *directoryCount, bool *partial) const {
    QString schema;
    QString root;
    QString parsedAllocatedSize;
    QString parsedLogicalSize;
    qint64 returned = 0, scanned = 0, logical = 0, allocated = 0;
    qint64 files = 0, directories = 0, other = 0, unreadable = 0, skippedMounts = 0;
    if (!boundedString(object, QStringLiteral("schema"), 96, &schema)
        || schema != QStringLiteral("synapse.files.occupation/v1")
        || !boundedString(object, QStringLiteral("root"), kMaximumPathBytes - 1, &root)
        || !validNormalizedAbsolutePath(root) || root != expectedRoot
        || !exactJsonInteger(object.value(QStringLiteral("returnedCount")), 0, 512, &returned)
        || !exactJsonInteger(object.value(QStringLiteral("scannedEntries")), 0, 1000000, &scanned)
        || !exactJsonInteger(object.value(QStringLiteral("logicalBytes")), 0,
                             INT64_C(9007199254740991), &logical)
        || !boundedString(object, QStringLiteral("logicalSize"), 64, &parsedLogicalSize)
        || !exactJsonInteger(object.value(QStringLiteral("allocatedBytes")), 0,
                             INT64_C(9007199254740991), &allocated)
        || !boundedString(object, QStringLiteral("allocatedSize"), 64, &parsedAllocatedSize)
        || !exactJsonInteger(object.value(QStringLiteral("fileCount")), 0, 1000000, &files)
        || !exactJsonInteger(object.value(QStringLiteral("directoryCount")), 0, 1000000,
                             &directories)
        || !exactJsonInteger(object.value(QStringLiteral("otherCount")), 0, 1000000, &other)
        || !exactJsonInteger(object.value(QStringLiteral("unreadableCount")), 0, 1000000,
                             &unreadable)
        || !exactJsonInteger(object.value(QStringLiteral("skippedMounts")), 0, 1000000,
                             &skippedMounts)
        || files + directories + other != scanned
        || !object.value(QStringLiteral("entryLimitHit")).isBool()
        || !object.value(QStringLiteral("resultLimitHit")).isBool()
        || !object.value(QStringLiteral("depthLimitHit")).isBool()
        || !object.value(QStringLiteral("deadlineHit")).isBool()
        || !object.value(QStringLiteral("overflowHit")).isBool()
        || !object.value(QStringLiteral("items")).isArray()) return false;
    const QJsonArray values = object.value(QStringLiteral("items")).toArray();
    if (values.size() != returned) return false;

    QVector<OccupationModel::Record> parsed;
    parsed.reserve(values.size());
    QSet<QString> names;
    static const QSet<QString> kinds = {QStringLiteral("directory"), QStringLiteral("file"),
        QStringLiteral("symlink"), QStringLiteral("other")};
    qint64 summedLogical = 0, summedAllocated = 0;
    qint64 summedFiles = 0, summedDirectories = 0, summedOther = 0, summedUnreadable = 0;
    qint64 previousAllocated = INT64_MAX;
    bool incompleteItem = false;
    for (const QJsonValue &value : values) {
        if (!value.isObject()) return false;
        const QJsonObject item = value.toObject();
        OccupationModel::Record record;
        qint64 itemFiles = 0, itemDirectories = 0, itemOther = 0, itemUnreadable = 0;
        if (!boundedString(item, QStringLiteral("name"), kMaximumNameBytes, &record.name)
            || !validLeafContract(record.name) || names.contains(record.name)
            || !boundedString(item, QStringLiteral("path"), kMaximumPathBytes - 1, &record.path)
            || !validNormalizedAbsolutePath(record.path)
            || record.path != (root == QStringLiteral("/")
                ? root + record.name : root + QLatin1Char('/') + record.name)
            || !boundedString(item, QStringLiteral("kind"), 24, &record.kind)
            || !kinds.contains(record.kind)
            || !boundedString(item, QStringLiteral("logicalSize"), 64, &record.logicalSize)
            || !boundedString(item, QStringLiteral("allocatedSize"), 64, &record.allocatedSize)
            || !exactJsonInteger(item.value(QStringLiteral("logicalBytes")), 0,
                                 INT64_C(9007199254740991), &record.logicalBytes)
            || !exactJsonInteger(item.value(QStringLiteral("allocatedBytes")), 0,
                                 INT64_C(9007199254740991), &record.allocatedBytes)
            || !exactJsonInteger(item.value(QStringLiteral("fileCount")), 0, 1000000,
                                 &itemFiles)
            || !exactJsonInteger(item.value(QStringLiteral("directoryCount")), 0, 1000000,
                                 &itemDirectories)
            || !exactJsonInteger(item.value(QStringLiteral("otherCount")), 0, 1000000,
                                 &itemOther)
            || !exactJsonInteger(item.value(QStringLiteral("unreadableCount")), 0, 1000000,
                                 &itemUnreadable)
            || !item.value(QStringLiteral("navigable")).isBool()
            || !item.value(QStringLiteral("complete")).isBool()
            || record.allocatedBytes > previousAllocated) return false;
        record.fileCount = static_cast<int>(itemFiles);
        record.directoryCount = static_cast<int>(itemDirectories);
        record.otherCount = static_cast<int>(itemOther);
        record.unreadableCount = static_cast<int>(itemUnreadable);
        record.navigable = item.value(QStringLiteral("navigable")).toBool();
        record.complete = item.value(QStringLiteral("complete")).toBool();
        if (record.navigable != (record.kind == QStringLiteral("directory"))) return false;
        record.iconName = record.navigable ? QStringLiteral("file-folder")
                                           : QStringLiteral("file-document");
        record.sharePermille = allocated > 0
            ? static_cast<int>((record.allocatedBytes * 1000) / allocated) : 0;
        previousAllocated = record.allocatedBytes;
        if (summedLogical > INT64_C(9007199254740991) - record.logicalBytes
            || summedAllocated > INT64_C(9007199254740991) - record.allocatedBytes)
            return false;
        summedLogical += record.logicalBytes;
        summedAllocated += record.allocatedBytes;
        summedFiles += itemFiles;
        summedDirectories += itemDirectories;
        summedOther += itemOther;
        summedUnreadable += itemUnreadable;
        incompleteItem = incompleteItem || !record.complete;
        names.insert(record.name);
        parsed.append(std::move(record));
    }
    const bool overflow = object.value(QStringLiteral("overflowHit")).toBool();
    if ((!overflow && (summedLogical != logical || summedAllocated != allocated))
        || summedFiles != files || summedDirectories != directories
        || summedOther != other || summedUnreadable != unreadable) return false;
    *records = std::move(parsed);
    *allocatedSize = parsedAllocatedSize;
    *logicalSize = parsedLogicalSize;
    *scannedEntries = static_cast<int>(scanned);
    *fileCount = static_cast<int>(files);
    *directoryCount = static_cast<int>(directories);
    *partial = incompleteItem || unreadable > 0 || skippedMounts > 0 || overflow
        || object.value(QStringLiteral("entryLimitHit")).toBool()
        || object.value(QStringLiteral("resultLimitHit")).toBool()
        || object.value(QStringLiteral("depthLimitHit")).toBool()
        || object.value(QStringLiteral("deadlineHit")).toBool();
    return true;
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
        record.permissions = QStringLiteral("----------");
        record.owner = QStringLiteral("-");
        record.allocatedSize = record.size;
        record.allocatedBytes = record.sizeBytes;
        record.inode = QStringLiteral("-");
        const bool hasExtended = item.contains(QStringLiteral("permissions"))
            || item.contains(QStringLiteral("uid")) || item.contains(QStringLiteral("gid"))
            || item.contains(QStringLiteral("allocatedSize"))
            || item.contains(QStringLiteral("allocatedBytes"))
            || item.contains(QStringLiteral("linkCount"))
            || item.contains(QStringLiteral("inode"));
        if (hasExtended) {
            QString permissions;
            QString allocatedSize;
            QString inode;
            qint64 uid = 0, gid = 0, allocatedBytes = 0, linkCount = 0;
            static const QRegularExpression permissionPattern(
                QStringLiteral("^[bcdlps-][rwx-]{9}$"));
            static const QRegularExpression inodePattern(QStringLiteral("^[0-9]{1,20}$"));
            if (!boundedString(item, QStringLiteral("permissions"), 10, &permissions)
                || !permissionPattern.match(permissions).hasMatch()
                || !boundedString(item, QStringLiteral("allocatedSize"), 64, &allocatedSize)
                || !exactJsonInteger(item.value(QStringLiteral("uid")), 0, 4294967295LL, &uid)
                || !exactJsonInteger(item.value(QStringLiteral("gid")), 0, 4294967295LL, &gid)
                || !exactJsonInteger(item.value(QStringLiteral("allocatedBytes")), 0,
                                     INT64_C(9007199254740991), &allocatedBytes)
                || !exactJsonInteger(item.value(QStringLiteral("linkCount")), 0,
                                     INT64_C(9007199254740991), &linkCount)
                || !boundedString(item, QStringLiteral("inode"), 20, &inode)
                || !inodePattern.match(inode).hasMatch()) return false;
            record.permissions = permissions;
            record.owner = QString::number(uid) + QLatin1Char(':') + QString::number(gid);
            record.allocatedSize = allocatedSize;
            record.allocatedBytes = allocatedBytes;
            record.linkCount = linkCount;
            record.inode = inode;
        }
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
        || (schema != QStringLiteral("synapse.files.places/v1")
            && schema != QStringLiteral("synapse.files.places/v2"))
        || !object.value(QStringLiteral("items")).isArray()) return false;
    const bool versionTwo = schema == QStringLiteral("synapse.files.places/v2");
    if (versionTwo && !object.value(QStringLiteral("networkTruncated")).isBool()) return false;
    const QJsonArray items = object.value(QStringLiteral("items")).toArray();
    if (items.size() > 40) return false;
    static const QSet<QString> allowedIds = {QStringLiteral("home"), QStringLiteral("desktop"),
        QStringLiteral("documents"), QStringLiteral("downloads"), QStringLiteral("pictures"),
        QStringLiteral("root"), QStringLiteral("trash"), QStringLiteral("temporary")};
    static const QRegularExpression networkId(QStringLiteral("^network-([1-9]|[12][0-9]|3[0-2])$"));
    QVector<PlaceModel::Record> parsed;
    QSet<QString> ids;
    int expectedNetwork = 1;
    for (const QJsonValue &value : items) {
        if (!value.isObject()) return false;
        const QJsonObject item = value.toObject();
        PlaceModel::Record record;
        if (!boundedString(item, QStringLiteral("id"), 32, &record.id)
            || ids.contains(record.id)
            || !boundedString(item, QStringLiteral("path"), kMaximumPathBytes - 1, &record.path)
            || !validNormalizedAbsolutePath(record.path)
            || !boundedString(item, QStringLiteral("icon"), 96, &record.iconName)
            || !validIconName(record.iconName)
            || !item.value(QStringLiteral("available")).isBool()) return false;
        const bool network = networkId.match(record.id).hasMatch();
        if ((!allowedIds.contains(record.id) && !network) || (network && !versionTwo)) return false;
        if (versionTwo) {
            if (!boundedString(item, QStringLiteral("labelId"), 96, &record.labelId)
                || !boundedString(item, QStringLiteral("name"), 95, &record.name)) return false;
            const QString expectedLabel = network ? QStringLiteral("synapse.files.place.network")
                : QStringLiteral("synapse.files.place.") + record.id;
            if (record.labelId != expectedLabel || (network && record.name.isEmpty())
                || (!network && !record.name.isEmpty())) return false;
            if (network) {
                if (record.id != QStringLiteral("network-") + QString::number(expectedNetwork++)
                    || !validLeafContract(record.name) || record.iconName != QStringLiteral("file-drive"))
                    return false;
            }
        } else {
            record.labelId = QStringLiteral("synapse.files.place.") + record.id;
        }
        record.available = item.value(QStringLiteral("available")).toBool();
        ids.insert(record.id);
        parsed.append(std::move(record));
    }
    *records = std::move(parsed);
    return true;
}

bool FilesBackend::parseCompletions(const QJsonObject &object, const QString &query,
                                    QVector<LocationCompletionModel::Record> *records,
                                    bool *truncated) const {
    QString schema;
    QString echoedQuery;
    QString base;
    if (!boundedString(object, QStringLiteral("schema"), 96, &schema)
        || schema != QStringLiteral("synapse.files.completion/v1")
        || !boundedString(object, QStringLiteral("query"), kMaximumPathBytes - 1,
                          &echoedQuery)
        || echoedQuery != query
        || !boundedString(object, QStringLiteral("base"), kMaximumPathBytes - 1, &base)
        || !validNormalizedAbsolutePath(base)
        || !object.value(QStringLiteral("returnedCount")).isDouble()
        || !object.value(QStringLiteral("truncated")).isBool()
        || !object.value(QStringLiteral("items")).isArray()) return false;
    const QJsonArray items = object.value(QStringLiteral("items")).toArray();
    if (items.size() > 64
        || object.value(QStringLiteral("returnedCount")).toInt(-1) != items.size()) return false;
    const QString prefix = query.mid(query.lastIndexOf(QLatin1Char('/')) + 1);
    QVector<LocationCompletionModel::Record> parsed;
    QSet<QString> paths;
    QByteArray previousName;
    for (const QJsonValue &value : items) {
        if (!value.isObject()) return false;
        const QJsonObject item = value.toObject();
        LocationCompletionModel::Record record;
        if (!boundedString(item, QStringLiteral("name"), kMaximumNameBytes, &record.name)
            || !boundedString(item, QStringLiteral("path"), kMaximumPathBytes - 1,
                              &record.path)
            || !validLeafContract(record.name)
            || !validNormalizedAbsolutePath(record.path)
            || !record.name.startsWith(prefix, Qt::CaseSensitive)
            || record.path != (base == QStringLiteral("/")
                ? base + record.name : base + QLatin1Char('/') + record.name)
            || paths.contains(record.path)) return false;
        const QByteArray nameBytes = record.name.toUtf8();
        if (!previousName.isEmpty() && previousName.compare(nameBytes) >= 0) return false;
        previousName = nameBytes;
        paths.insert(record.path);
        parsed.append(std::move(record));
    }
    *records = std::move(parsed);
    *truncated = object.value(QStringLiteral("truncated")).toBool();
    return true;
}

bool FilesBackend::parseDirectorySummary(const QJsonObject &object,
                                         const ItemModel::Record &record) {
    QString schema;
    QString path;
    QString totalSize;
    qint64 scanned = 0, files = 0, directories = 0, other = 0, totalBytes = 0;
    if (!boundedString(object, QStringLiteral("schema"), 96, &schema) ||
        schema != QStringLiteral("synapse.files.directory-summary/v1") ||
        !boundedString(object, QStringLiteral("path"), kMaximumPathBytes - 1, &path) ||
        path != record.path || !validNormalizedAbsolutePath(path) ||
        !exactJsonInteger(object.value(QStringLiteral("scannedCount")), 0, 4096, &scanned) ||
        !exactJsonInteger(object.value(QStringLiteral("fileCount")), 0, 4096, &files) ||
        !exactJsonInteger(object.value(QStringLiteral("directoryCount")), 0, 4096,
                          &directories) ||
        !exactJsonInteger(object.value(QStringLiteral("otherCount")), 0, 4096, &other) ||
        files + directories + other != scanned ||
        !exactJsonInteger(object.value(QStringLiteral("totalFileBytes")), 0,
                          INT64_C(9007199254740991), &totalBytes) ||
        !boundedString(object, QStringLiteral("totalFileSize"), 64, &totalSize) ||
        !object.value(QStringLiteral("truncated")).isBool())
        return false;
    previewChildCount_ = (int)scanned;
    previewFileCount_ = (int)files;
    previewDirectoryCount_ = (int)directories;
    previewTotalFileSize_ = totalSize;
    previewSummaryTruncated_ = object.value(QStringLiteral("truncated")).toBool();
    emit previewChanged();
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
