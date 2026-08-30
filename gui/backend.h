// SPDX-License-Identifier: MIT
#ifndef SYNAPSE_FILES_GUI_BACKEND_H
#define SYNAPSE_FILES_GUI_BACKEND_H

#include <QAbstractListModel>
#include <QFileSystemWatcher>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVector>

#include <functional>

class ItemModel final : public QAbstractListModel {
    Q_OBJECT

public:
    enum Role {
        NameRole = Qt::UserRole + 1,
        KindRole,
        IconNameRole,
        SizeRole,
        SizeBytesRole,
        ModifiedEpochRole,
        PermissionsRole,
        OwnerRole,
        AllocatedSizeRole,
        AllocatedBytesRole,
        LinkCountRole,
        InodeRole,
        OccupationLogicalSizeRole,
        OccupationAllocatedSizeRole,
        OccupationSharePermilleRole,
        OccupationFileCountRole,
        OccupationDirectoryCountRole,
        OccupationReadyRole,
        OccupationCompleteRole,
        NavigableRole,
        SelectedRole,
        GroupIdRole,
        GroupStartRole
    };

    struct Record {
        QString name;
        QString path;
        QString kind;
        QString iconName;
        QString size;
        qint64 sizeBytes = 0;
        qint64 modifiedEpoch = 0;
        QString permissions;
        QString owner;
        QString allocatedSize;
        qint64 allocatedBytes = 0;
        qint64 linkCount = 0;
        QString inode;
        QString occupationLogicalSize;
        QString occupationAllocatedSize;
        int occupationSharePermille = 0;
        int occupationFileCount = 0;
        int occupationDirectoryCount = 0;
        bool occupationReady = false;
        bool occupationComplete = false;
        bool navigable = false;
    };

    explicit ItemModel(QObject *parent = nullptr);
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    struct OccupationProjection {
        QString path;
        QString logicalSize;
        QString allocatedSize;
        int sharePermille = 0;
        int fileCount = 0;
        int directoryCount = 0;
        bool complete = false;
    };

    void replace(QVector<Record> records, bool truncated);
    void replaceOccupation(const QVector<OccupationProjection> &records);
    void clearOccupation();
    void setFilter(const QString &filter);
    void setGroupMode(const QString &mode);
    const Record *recordAt(int visibleRow) const;
    QVector<Record> selectedRecords() const;
    void select(int visibleRow, bool additive);
    bool selectPath(const QString &path);
    void clearSelection();
    int selectedCount() const;
    bool truncated() const;
    const QVector<Record> &records() const;

signals:
    void selectionChanged();

private:
    void rebuildVisible();
    void emitAllChanged();
    QString groupIdFor(const Record &record) const;
    int groupRank(const Record &record) const;

    QVector<Record> records_;
    QVector<int> visible_;
    QSet<QString> selectedPaths_;
    QString filter_;
    QString groupMode_ = QStringLiteral("none");
    bool truncated_ = false;
};

class PlaceModel final : public QAbstractListModel {
    Q_OBJECT

public:
    enum Role {
        LabelIdRole = Qt::UserRole + 1,
        NameRole,
        IconNameRole,
        AvailableRole,
        ActiveRole
    };

    struct Record {
        QString id;
        QString path;
        QString labelId;
        QString name;
        QString iconName;
        bool available = false;
    };

    explicit PlaceModel(QObject *parent = nullptr);
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void replace(QVector<Record> records);
    const Record *recordAt(int row) const;
    const QVector<Record> &records() const;
    void setActivePath(const QString &path);

private:
    QVector<Record> records_;
    QString activePath_;
};

class BatchRenameModel final : public QAbstractListModel {
    Q_OBJECT

public:
    enum Role {
        SourceNameRole = Qt::UserRole + 1,
        DestinationNameRole
    };

    struct Record {
        QString source;
        QString destination;
        QString sourceName;
        QString destinationName;
    };

    explicit BatchRenameModel(QObject *parent = nullptr);
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    void replace(QVector<Record> records);
    void clear();
    const QVector<Record> &records() const;

private:
    QVector<Record> records_;
};

class FilesBackend;

class LocationCompletionModel final : public QAbstractListModel {
    Q_OBJECT

public:
    enum Role {
        NameRole = Qt::UserRole + 1,
        PathRole,
        LabelIdRole
    };

    struct Record {
        QString name;
        QString path;
        QString labelId;
    };

    explicit LocationCompletionModel(QObject *parent = nullptr);
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    void replace(QVector<Record> records);
    void clear();
    const Record *recordAt(int row) const;

private:
    QVector<Record> records_;
};

class CommandModel final : public QAbstractListModel {
    Q_OBJECT

public:
    enum Role {
        LabelIdRole = Qt::UserRole + 1,
        ShortcutRole,
        EnabledRole,
        PinnedRole
    };

    struct Record {
        QString actionId;
        QString labelId;
        QString shortcut;
        bool pinned = false;
    };

    explicit CommandModel(FilesBackend *backend);
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    void setFilter(const QString &query);
    void retranslate();
    void refreshEnabled();
    void setShortcut(const QString &actionId, const QString &sequence);
    void togglePinned(int row);
    const Record *recordAt(int row) const;

private:
    void rebuildVisible();

    FilesBackend *backend_ = nullptr;
    QVector<Record> records_;
    QVector<int> visible_;
    QString filter_;
};

class MillerColumnModel final : public QAbstractListModel {
    Q_OBJECT

public:
    enum Role {
        TitleRole = Qt::UserRole + 1,
        ItemsRole,
        LoadingRole
    };

    struct Definition {
        QString path;
        QString title;
        QString selectedPath;
    };

    explicit MillerColumnModel(QObject *parent = nullptr);
    ~MillerColumnModel() override;
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    void reset(const QVector<Definition> &definitions);
    void setRecords(int column, QVector<ItemModel::Record> records, bool truncated);
    bool replaceComplete(const QVector<Definition> &definitions,
                         QVector<QVector<ItemModel::Record>> records,
                         const QVector<bool> &truncated);
    const ItemModel::Record *recordAt(int column, int row) const;
    QString pathAt(int column) const;
    QString titleAt(int column) const;
    QString selectedPathAt(int column) const;
    QVector<ItemModel::Record> recordsAt(int column) const;

private:
    struct Column {
        QString path;
        QString title;
        QString selectedPath;
        ItemModel *items = nullptr;
        bool loading = true;
    };

    void clear();
    QVector<Column> columns_;
};

class TreeRowModel final : public QAbstractListModel {
    Q_OBJECT

public:
    enum Role {
        NameRole = Qt::UserRole + 1,
        IconNameRole,
        DepthRole,
        ExpandableRole,
        ExpandedRole,
        CurrentRole,
        LastSiblingRole,
        GuideMaskRole,
        BranchContinuesRole
    };

    struct Record {
        QString name;
        QString path;
        QString iconName;
        int depth = 0;
        quint32 guideMask = 0;
        bool expandable = false;
        bool expanded = false;
        bool current = false;
        bool lastSibling = false;
        bool branchContinues = false;
    };

    explicit TreeRowModel(QObject *parent = nullptr);
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    void replace(QVector<Record> records);
    const Record *recordAt(int row) const;
    int currentRow() const;

private:
    QVector<Record> records_;
};

class OccupationModel final : public QAbstractListModel {
    Q_OBJECT

public:
    enum Role {
        NameRole = Qt::UserRole + 1,
        KindRole,
        IconNameRole,
        LogicalSizeRole,
        AllocatedSizeRole,
        LogicalBytesRole,
        AllocatedBytesRole,
        FileCountRole,
        DirectoryCountRole,
        OtherCountRole,
        UnreadableCountRole,
        SharePermilleRole,
        NavigableRole,
        CompleteRole
    };

    struct Record {
        QString name;
        QString path;
        QString kind;
        QString iconName;
        QString logicalSize;
        QString allocatedSize;
        qint64 logicalBytes = 0;
        qint64 allocatedBytes = 0;
        int fileCount = 0;
        int directoryCount = 0;
        int otherCount = 0;
        int unreadableCount = 0;
        int sharePermille = 0;
        bool navigable = false;
        bool complete = false;
    };

    explicit OccupationModel(QObject *parent = nullptr);
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    void replace(QVector<Record> records);
    void clear();
    const Record *recordAt(int row) const;

private:
    QVector<Record> records_;
};

class ArchiveEntryModel final : public QAbstractListModel {
    Q_OBJECT

public:
    enum Role { MemberRole = Qt::UserRole + 1, KindRole, SizeBytesRole, SafeRole };
    struct Record { QString member; QString kind; qint64 sizeBytes = 0; bool safe = false; };

    explicit ArchiveEntryModel(QObject *parent = nullptr);
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    void replace(QVector<Record> records);
    void clear();

private:
    QVector<Record> records_;
};

class SearchResultModel final : public QAbstractListModel {
    Q_OBJECT

public:
    enum Role {
        NameRole = Qt::UserRole + 1,
        LocationRole,
        KindRole,
        IconNameRole,
        SizeRole,
        ModifiedEpochRole,
        ScoreRole,
        NavigableRole
    };

    struct Record {
        QString name;
        QString path;
        QString location;
        QString kind;
        QString iconName;
        QString size;
        qint64 modifiedEpoch = 0;
        int score = 0;
        bool navigable = false;
    };

    explicit SearchResultModel(QObject *parent = nullptr);
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    void replace(QVector<Record> records);
    void clear();
    const Record *recordAt(int row) const;

private:
    QVector<Record> records_;
};

class FilesBackend final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QAbstractItemModel *items READ items CONSTANT)
    Q_PROPERTY(QAbstractItemModel *places READ places CONSTANT)
    Q_PROPERTY(QAbstractItemModel *millerColumns READ millerColumns CONSTANT)
    Q_PROPERTY(QAbstractItemModel *treeRows READ treeRows CONSTANT)
    Q_PROPERTY(int treeCurrentRow READ treeCurrentRow NOTIFY treeProjectionChanged)
    Q_PROPERTY(bool treeReady READ treeReady NOTIFY treeProjectionChanged)
    Q_PROPERTY(QAbstractItemModel *recursiveResults READ recursiveResults CONSTANT)
    Q_PROPERTY(QAbstractItemModel *occupationRows READ occupationRows CONSTANT)
    Q_PROPERTY(bool occupationBusy READ occupationBusy NOTIFY occupationChanged)
    Q_PROPERTY(QString occupationAllocatedSize READ occupationAllocatedSize NOTIFY occupationChanged)
    Q_PROPERTY(QString occupationLogicalSize READ occupationLogicalSize NOTIFY occupationChanged)
    Q_PROPERTY(int occupationScannedEntries READ occupationScannedEntries NOTIFY occupationChanged)
    Q_PROPERTY(int occupationFileCount READ occupationFileCount NOTIFY occupationChanged)
    Q_PROPERTY(int occupationDirectoryCount READ occupationDirectoryCount NOTIFY occupationChanged)
    Q_PROPERTY(bool occupationPartial READ occupationPartial NOTIFY occupationChanged)
    Q_PROPERTY(QAbstractItemModel *archiveEntries READ archiveEntries CONSTANT)
    Q_PROPERTY(bool archiveVisible READ archiveVisible NOTIFY archiveChanged)
    Q_PROPERTY(QString archiveName READ archiveName NOTIFY archiveChanged)
    Q_PROPERTY(QString archiveFormat READ archiveFormat NOTIFY archiveChanged)
    Q_PROPERTY(int archiveEntryCount READ archiveEntryCount NOTIFY archiveChanged)
    Q_PROPERTY(int archiveUnsafeCount READ archiveUnsafeCount NOTIFY archiveChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY journalChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY journalChanged)
    Q_PROPERTY(bool recursiveSearchBusy READ recursiveSearchBusy NOTIFY recursiveSearchChanged)
    Q_PROPERTY(QString recursiveSearchQuery READ recursiveSearchQuery NOTIFY recursiveSearchChanged)
    Q_PROPERTY(QString recursiveSearchProvider READ recursiveSearchProvider NOTIFY recursiveSearchChanged)
    Q_PROPERTY(bool recursiveSearchTruncated READ recursiveSearchTruncated NOTIFY recursiveSearchChanged)
    Q_PROPERTY(QString currentPath READ currentPath NOTIFY navigationChanged)
    Q_PROPERTY(QString currentFolderName READ currentFolderName NOTIFY navigationChanged)
    Q_PROPERTY(QString searchQuery READ searchQuery WRITE setSearchQuery NOTIFY searchQueryChanged)
    Q_PROPERTY(bool showHidden READ showHidden NOTIFY showHiddenChanged)
    Q_PROPERTY(bool readOnly READ readOnly CONSTANT)
    Q_PROPERTY(QString viewMode READ viewMode NOTIFY viewModeChanged)
    Q_PROPERTY(QString groupMode READ groupMode NOTIFY groupModeChanged)
    Q_PROPERTY(QString densityMode READ densityMode NOTIFY densityModeChanged)
    Q_PROPERTY(int thumbnailSize READ thumbnailSize NOTIFY thumbnailSizeChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(bool mutationBusy READ mutationBusy NOTIFY mutationBusyChanged)
    Q_PROPERTY(bool canGoBack READ canGoBack NOTIFY navigationChanged)
    Q_PROPERTY(bool canGoForward READ canGoForward NOTIFY navigationChanged)
    Q_PROPERTY(bool canGoUp READ canGoUp NOTIFY navigationChanged)
    Q_PROPERTY(int selectedCount READ selectedCount NOTIFY selectionChanged)
    Q_PROPERTY(bool canOpenSelected READ canOpenSelected NOTIFY selectionChanged)
    Q_PROPERTY(bool canPaste READ canPaste NOTIFY clipboardChanged)
    Q_PROPERTY(QString statusMessageId READ statusMessageId NOTIFY statusChanged)
    Q_PROPERTY(QString statusArgument READ statusArgument NOTIFY statusChanged)
    Q_PROPERTY(QString previewName READ previewName NOTIFY previewChanged)
    Q_PROPERTY(QString previewKind READ previewKind NOTIFY previewChanged)
    Q_PROPERTY(QString previewSize READ previewSize NOTIFY previewChanged)
    Q_PROPERTY(QString previewText READ previewText NOTIFY previewChanged)
    Q_PROPERTY(QString previewIconName READ previewIconName NOTIFY previewChanged)
    Q_PROPERTY(QUrl previewUrl READ previewUrl NOTIFY previewChanged)
    Q_PROPERTY(int previewChildCount READ previewChildCount NOTIFY previewChanged)
    Q_PROPERTY(int previewFileCount READ previewFileCount NOTIFY previewChanged)
    Q_PROPERTY(int previewDirectoryCount READ previewDirectoryCount NOTIFY previewChanged)
    Q_PROPERTY(QString previewTotalFileSize READ previewTotalFileSize NOTIFY previewChanged)
    Q_PROPERTY(bool previewSummaryTruncated READ previewSummaryTruncated NOTIFY previewChanged)
    Q_PROPERTY(bool planVisible READ planVisible NOTIFY planChanged)
    Q_PROPERTY(QString planTitleId READ planTitleId NOTIFY planChanged)
    Q_PROPERTY(QString planAction READ planAction NOTIFY planChanged)
    Q_PROPERTY(QString planDestination READ planDestination NOTIFY planChanged)
    Q_PROPERTY(QString planConfirmation READ planConfirmation NOTIFY planChanged)
    Q_PROPERTY(int planCount READ planCount NOTIFY planChanged)
    Q_PROPERTY(bool planDestructive READ planDestructive NOTIFY planChanged)
    Q_PROPERTY(QAbstractItemModel *batchRenameRows READ batchRenameRows CONSTANT)
    Q_PROPERTY(bool batchRenameVisible READ batchRenameVisible NOTIFY batchRenameChanged)
    Q_PROPERTY(QString batchRenameConfirmation READ batchRenameConfirmation NOTIFY batchRenameChanged)
    Q_PROPERTY(int batchRenameCount READ batchRenameCount NOTIFY batchRenameChanged)
    Q_PROPERTY(QAbstractItemModel *locationCompletions READ locationCompletions CONSTANT)
    Q_PROPERTY(QAbstractItemModel *commands READ commands CONSTANT)

public:
    explicit FilesBackend(QString backendPath, QString initialPath, bool showHidden,
                          QObject *parent = nullptr, bool readOnly = false,
                          QString indexProviderPath = QString());

    QAbstractItemModel *items();
    QAbstractItemModel *places();
    QAbstractItemModel *millerColumns();
    QAbstractItemModel *treeRows();
    int treeCurrentRow() const;
    bool treeReady() const;
    QAbstractItemModel *recursiveResults();
    QAbstractItemModel *occupationRows();
    bool occupationBusy() const;
    QString occupationAllocatedSize() const;
    QString occupationLogicalSize() const;
    int occupationScannedEntries() const;
    int occupationFileCount() const;
    int occupationDirectoryCount() const;
    bool occupationPartial() const;
    QAbstractItemModel *archiveEntries();
    bool archiveVisible() const;
    QString archiveName() const;
    QString archiveFormat() const;
    int archiveEntryCount() const;
    int archiveUnsafeCount() const;
    bool canUndo() const;
    bool canRedo() const;
    bool recursiveSearchBusy() const;
    QString recursiveSearchQuery() const;
    QString recursiveSearchProvider() const;
    bool recursiveSearchTruncated() const;
    QString currentPath() const;
    QString currentFolderName() const;
    QString searchQuery() const;
    bool showHidden() const;
    bool readOnly() const;
    QString viewMode() const;
    QString groupMode() const;
    QString densityMode() const;
    int thumbnailSize() const;
    bool busy() const;
    bool mutationBusy() const;
    bool canGoBack() const;
    bool canGoForward() const;
    bool canGoUp() const;
    int selectedCount() const;
    bool canOpenSelected() const;
    bool canPaste() const;
    QString statusMessageId() const;
    QString statusArgument() const;
    QString previewName() const;
    QString previewKind() const;
    QString previewSize() const;
    QString previewText() const;
    QString previewIconName() const;
    QUrl previewUrl() const;
    int previewChildCount() const;
    int previewFileCount() const;
    int previewDirectoryCount() const;
    QString previewTotalFileSize() const;
    bool previewSummaryTruncated() const;
    bool planVisible() const;
    QString planTitleId() const;
    QString planAction() const;
    QString planDestination() const;
    QString planConfirmation() const;
    int planCount() const;
    bool planDestructive() const;
    QAbstractItemModel *batchRenameRows();
    bool batchRenameVisible() const;
    QString batchRenameConfirmation() const;
    int batchRenameCount() const;
    QAbstractItemModel *locationCompletions();
    QAbstractItemModel *commands();

    using ClipboardPublisher = std::function<void(const QStringList &, bool)>;

    void start();
    bool configureSession(const QStringList &history, int historyIndex,
                          const QString &filter, const QString &viewMode,
                          const QString &groupMode = QStringLiteral("none"),
                          const QString &densityMode = QStringLiteral("comfortable"),
                          int thumbnailSize = 64);
    QStringList historyForLayout() const;
    int historyIndexForLayout() const;
    QStringList selectedPathsForWorkspace() const;
    void setSharedClipboard(const QStringList &paths, bool move);
    void setClipboardPublisher(ClipboardPublisher publisher);
    void setOccupationDetailsEnabled(bool enabled);
    void setCommandShortcuts(const QHash<QString, QString> &shortcuts);

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void goBack();
    Q_INVOKABLE void goForward();
    Q_INVOKABLE void goUp();
    Q_INVOKABLE void navigatePlace(int row);
    Q_INVOKABLE void selectItem(int row, bool additive);
    Q_INVOKABLE void activateItem(int row);
    Q_INVOKABLE void openSelected();
    Q_INVOKABLE void setSearchQuery(const QString &query);
    Q_INVOKABLE void setViewMode(const QString &mode);
    Q_INVOKABLE void setGroupMode(const QString &mode);
    Q_INVOKABLE void setDensityMode(const QString &mode);
    Q_INVOKABLE void setThumbnailSize(int size);
    Q_INVOKABLE void activateMillerColumn(int column);
    Q_INVOKABLE void selectMillerItem(int column, int row);
    Q_INVOKABLE void openMillerItem(int column, int row);
    Q_INVOKABLE void toggleTreeItem(int row);
    Q_INVOKABLE void activateTreeItem(int row);
    Q_INVOKABLE void refreshOccupation();
    Q_INVOKABLE void selectOccupationItem(int row);
    Q_INVOKABLE void activateOccupationItem(int row);
    Q_INVOKABLE void requestRecursiveSearch(const QString &query, const QString &type,
                                            const QString &extension);
    Q_INVOKABLE void cancelRecursiveSearch();
    Q_INVOKABLE void activateRecursiveResult(int row);
    Q_INVOKABLE void toggleHidden();
    Q_INVOKABLE void copySelected();
    Q_INVOKABLE void cutSelected();
    Q_INVOKABLE void pasteClipboard();
    Q_INVOKABLE void requestCreateFolder(const QString &name);
    Q_INVOKABLE void requestCreateFile(const QString &name);
    Q_INVOKABLE void requestRename(const QString &name);
    Q_INVOKABLE void requestTrash();
    Q_INVOKABLE void requestPermanentDelete();
    Q_INVOKABLE void requestCreateArchive(const QString &name);
    Q_INVOKABLE void requestExtractArchive(const QString &folderName);
    Q_INVOKABLE void requestArchiveList();
    Q_INVOKABLE void closeArchiveList();
    Q_INVOKABLE void requestUndo();
    Q_INVOKABLE void requestRedo();
    Q_INVOKABLE void requestBatchRename(const QString &rule, const QString &text,
                                        const QString &match, const QString &replacement);
    Q_INVOKABLE void applyPendingPlan(const QString &typedConfirmation);
    Q_INVOKABLE void cancelPendingPlan();
    Q_INVOKABLE void applyPendingBatchRename(const QString &typedConfirmation);
    Q_INVOKABLE void cancelPendingBatchRename();
    Q_INVOKABLE void requestLocationCompletions(const QString &query);
    Q_INVOKABLE void activateLocationCompletion(int row);
    Q_INVOKABLE void goToPath(const QString &path);
    Q_INVOKABLE void clearLocationCompletions();
    Q_INVOKABLE void setCommandFilter(const QString &query);
    Q_INVOKABLE void retranslateCommands();
    Q_INVOKABLE void invokeCommand(int row);
    Q_INVOKABLE void toggleCommandPinned(int row);

signals:
    void navigationChanged();
    void searchQueryChanged();
    void showHiddenChanged();
    void viewModeChanged();
    void groupModeChanged();
    void densityModeChanged();
    void thumbnailSizeChanged();
    void busyChanged();
    void mutationBusyChanged();
    void selectionChanged();
    void clipboardChanged();
    void statusChanged();
    void previewChanged();
    void planChanged();
    void batchRenameChanged();
    void archiveChanged();
    void journalChanged();
    void recursiveSearchChanged();
    void treeProjectionChanged();
    void treeRevealRequested(int row);
    void occupationChanged();
    void initialLoadFinished(bool success);

private:
    enum class HistoryMode { Initial, Push, Existing, Refresh };

    struct PendingBatchRename {
        bool valid = false;
        QString rule;
        QString text;
        QString match;
        QString replacement;
        QStringList sources;
        QVector<BatchRenameModel::Record> rows;
        QString revision;
        QString confirmationToken;
        QString typedConfirmation;
        quint64 contextRevision = 0;
    };

    struct PendingPlan {
        bool valid = false;
        QString action;
        QStringList sources;
        QString destinationArgument;
        QString destinationDisplay;
        QString confirmationToken;
        QString typedConfirmation;
        bool hasDestination = false;
        bool destructive = false;
        int count = 0;
        bool clipboardMove = false;
        bool destinationWasDirectory = false;
        int journalMode = 0;
        quint64 contextRevision = 0;
    };

    struct PendingMillerSnapshot {
        bool valid = false;
        quint64 revision = 0;
        QVector<MillerColumnModel::Definition> definitions;
        QVector<QVector<ItemModel::Record>> records;
        QVector<bool> truncated;
        QVector<bool> received;
        int remaining = 0;
    };

    struct JournalEntry {
        QString action;
        QStringList sources;
        QString destinationArgument;
        QString destinationDisplay;
        bool hasDestination = false;
        QString reverseAction;
        QStringList reverseSources;
        QString reverseDestinationArgument;
        QString reverseDestinationDisplay;
        bool reverseHasDestination = false;
    };

    using JsonCallback = std::function<void(int, const QJsonObject &, const QString &)>;

    void runJson(const QStringList &arguments, int outputLimit, int timeoutMs,
                 JsonCallback callback);
    void loadPlaces();
    void refreshDirectoryWatches();
    void loadDirectory(const QString &path, HistoryMode mode, int historyIndex = -1);
    void openPath(const QString &path);
    void loadPreview(const ItemModel::Record &record);
    void clearPreview();
    void runRecursiveSearch(quint64 revision, const QString &query, const QString &type,
                            const QString &extension, bool tryIndex);
    void rebuildMillerColumns();
    void loadMillerColumn(int column, const QString &path, quint64 revision);
    void loadTreeExpansion(const QString &path);
    void rebuildTreeProjection();
    void finishInitialLoad(bool success);
    void runOccupation();
    void cancelOccupation();
    void setStatus(const QString &messageId, const QString &argument = QString());
    void setBusyDelta(int delta);
    void setMutationBusy(bool busy);
    bool parseListing(const QJsonObject &object, QVector<ItemModel::Record> *records,
                      QString *canonicalPath, bool *truncated) const;
    bool parsePlaces(const QJsonObject &object, QVector<PlaceModel::Record> *records) const;
    bool parseCompletions(const QJsonObject &object, const QString &query,
                          QVector<LocationCompletionModel::Record> *records,
                          bool *truncated) const;
    bool parsePreview(const QJsonObject &object, const ItemModel::Record &record);
    bool parseDirectorySummary(const QJsonObject &object,
                               const ItemModel::Record &record);
    bool parseArchiveList(const QJsonObject &object, const QString &expectedPath,
                          QVector<ArchiveEntryModel::Record> *records,
                          QString *format, int *entryCount, int *unsafeCount) const;
    bool parseRecursiveSearch(const QJsonObject &object, const QString &query,
                              QVector<SearchResultModel::Record> *records,
                              QString *provider, bool *truncated) const;
    bool parseOccupation(const QJsonObject &object, const QString &expectedRoot,
                         QVector<OccupationModel::Record> *records,
                         QString *allocatedSize, QString *logicalSize,
                         int *scannedEntries, int *fileCount, int *directoryCount,
                         bool *partial) const;
    QVector<ItemModel::Record> selectedRecords() const;
    bool validateLeafName(const QString &name) const;
    bool rejectReadOnlyMutation();
    void publishClipboard();
    void beginPlan(const QString &action, const QStringList &sources,
                   const QString &destinationArgument, const QString &destinationDisplay,
                   bool hasDestination, bool clipboardMove = false, int journalMode = 0);
    bool validatePlan(const QJsonObject &object, const PendingPlan &expected,
                      PendingPlan *validated) const;
    bool validateApply(const QJsonObject &object, const PendingPlan &expected,
                       QStringList *trashIds) const;
    void recordJournal(const PendingPlan &applied, const QStringList &trashIds);
    bool validBatchText(const QString &text, bool allowEmpty) const;
    QStringList batchRenameArguments(const PendingBatchRename &plan, bool apply) const;
    bool validateBatchRenamePlan(const QJsonObject &object,
                                 const PendingBatchRename &expected,
                                 PendingBatchRename *validated) const;
    bool validateBatchRenameApply(const QJsonObject &object,
                                  const PendingBatchRename &expected) const;
    void clearPlan();
    void clearBatchRename();
    bool validLocationQuery(const QString &query) const;
    void loadLocationSuggestions();
    bool commandEnabled(const QString &actionId) const;
    void invokeCommandId(const QString &actionId);
    QStringList planArguments(const PendingPlan &plan, bool apply) const;

    QString backendPath_;
    QString indexProviderPath_;
    QString initialPath_;
    ItemModel items_;
    PlaceModel places_;
    MillerColumnModel millerColumns_;
    TreeRowModel treeRows_;
    SearchResultModel recursiveResults_;
    OccupationModel occupationRows_;
    ArchiveEntryModel archiveEntries_;
    BatchRenameModel batchRenameRows_;
    LocationCompletionModel locationCompletions_;
    CommandModel commands_;
    QString currentPath_;
    QString searchQuery_;
    bool showHidden_ = false;
    bool readOnly_ = false;
    QString viewMode_ = QStringLiteral("grid");
    QString groupMode_ = QStringLiteral("none");
    QString densityMode_ = QStringLiteral("comfortable");
    int thumbnailSize_ = 64;
    int busyCount_ = 0;
    bool mutationBusy_ = false;
    QStringList history_;
    int historyIndex_ = -1;
    QStringList restoreHistory_;
    int restoreHistoryIndex_ = -1;
    QString restoreSearch_;
    bool started_ = false;
    quint64 listRevision_ = 0;
    quint64 millerRevision_ = 0;
    PendingMillerSnapshot pendingMillerSnapshot_;
    quint64 previewRevision_ = 0;
    QString pendingMillerSelection_;
    bool pendingMillerOpen_ = false;
    QString treeRootPath_;
    QString treeProjectedCurrentPath_;
    QSet<QString> collapsedTreePaths_;
    QSet<QString> expandedTreePaths_;
    QHash<QString, QVector<ItemModel::Record>> treeExpansionRecords_;
    quint64 treeExpansionRevision_ = 0;
    bool treeReady_ = false;
    quint64 recursiveSearchRevision_ = 0;
    QObject *recursiveSearchCommand_ = nullptr;
    bool recursiveSearchBusy_ = false;
    QString recursiveSearchQuery_;
    QString recursiveSearchProvider_;
    bool recursiveSearchTruncated_ = false;
    quint64 occupationRevision_ = 0;
    QObject *occupationCommand_ = nullptr;
    bool occupationBusy_ = false;
    QString occupationAllocatedSize_;
    QString occupationLogicalSize_;
    int occupationScannedEntries_ = 0;
    int occupationFileCount_ = 0;
    int occupationDirectoryCount_ = 0;
    bool occupationPartial_ = false;
    bool occupationDetailsEnabled_ = false;
    quint64 completionRevision_ = 0;
    bool completionInFlight_ = false;
    bool completionPending_ = false;
    QString pendingCompletionQuery_;
    bool initialFinished_ = false;
    QString statusMessageId_;
    QString statusArgument_;
    QFileSystemWatcher directoryWatcher_;
    QTimer directoryReloadTimer_;
    QString previewName_;
    QString previewKind_;
    QString previewSize_;
    QString previewText_;
    QString previewIconName_;
    QUrl previewUrl_;
    int previewChildCount_ = 0;
    int previewFileCount_ = 0;
    int previewDirectoryCount_ = 0;
    QString previewTotalFileSize_;
    bool previewSummaryTruncated_ = false;
    QStringList clipboardPaths_;
    bool clipboardMove_ = false;
    ClipboardPublisher clipboardPublisher_;
    PendingPlan pendingPlan_;
    PendingBatchRename pendingBatchRename_;
    QString archiveName_;
    QString archiveFormat_;
    int archiveEntryCount_ = 0;
    int archiveUnsafeCount_ = 0;
    QVector<JournalEntry> undoJournal_;
    QVector<JournalEntry> redoJournal_;

    friend class CommandModel;
};

#endif
