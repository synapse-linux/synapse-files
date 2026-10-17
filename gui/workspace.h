// SPDX-License-Identifier: MIT
#ifndef SYNAPSE_FILES_GUI_WORKSPACE_H
#define SYNAPSE_FILES_GUI_WORKSPACE_H

#include "backend.h"

#include <QAbstractListModel>
#include <QHash>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QVector>

class FilesWorkspace;

class QuickAccessModel final : public QAbstractListModel {
    Q_OBJECT

public:
    enum Role { NameRole = Qt::UserRole + 1, GroupRole, IconNameRole };
    struct Record { QString name; QString group; QString path; };

    explicit QuickAccessModel(QObject *parent = nullptr);
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    void replace(QVector<Record> records);
    const Record *recordAt(int row) const;

private:
    QVector<Record> records_;
};

class WorkspaceTabModel final : public QAbstractListModel {
    Q_OBJECT

  public:
    enum Role { TitleRole = Qt::UserRole + 1, PaneCountRole, ActiveRole };

    explicit WorkspaceTabModel(FilesWorkspace *workspace);
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

  private:
    friend class FilesWorkspace;
    void reset();
    void tabChanged(int row);

    FilesWorkspace *workspace_ = nullptr;
};

class FilesWorkspace final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QAbstractItemModel *tabs READ tabs CONSTANT)
    Q_PROPERTY(QAbstractItemModel *quickAccess READ quickAccess CONSTANT)
    Q_PROPERTY(QAbstractItemModel *recentLocations READ recentLocations CONSTANT)
    Q_PROPERTY(QStringList quickAccessGroups READ quickAccessGroups NOTIFY stateChanged)
    Q_PROPERTY(bool canReopenClosedTab READ canReopenClosedTab NOTIFY stateChanged)
    Q_PROPERTY(int tabCount READ tabCount NOTIFY workspaceChanged)
    Q_PROPERTY(int activeTab READ activeTab NOTIFY workspaceChanged)
    Q_PROPERTY(QObject *primaryPane READ primaryPane NOTIFY workspaceChanged)
    Q_PROPERTY(QObject *secondaryPane READ secondaryPane NOTIFY workspaceChanged)
    Q_PROPERTY(QObject *activePane READ activePane NOTIFY activePaneChanged)
    Q_PROPERTY(QObject *actionPane READ actionPane NOTIFY actionPaneChanged)
    Q_PROPERTY(bool operationLocked READ operationLocked NOTIFY actionPaneChanged)
    Q_PROPERTY(bool split READ split NOTIFY workspaceChanged)
    Q_PROPERTY(bool canAddTab READ canAddTab NOTIFY workspaceChanged)
    Q_PROPERTY(bool canCloseTab READ canCloseTab NOTIFY workspaceChanged)
    Q_PROPERTY(bool layoutLoaded READ layoutLoaded CONSTANT)
    Q_PROPERTY(QStringList detailColumns READ detailColumns NOTIFY detailColumnsChanged)
    Q_PROPERTY(QStringList shortcutActionIds READ shortcutActionIds CONSTANT)
    Q_PROPERTY(int shortcutRevision READ shortcutRevision NOTIFY shortcutsChanged)
    Q_PROPERTY(QString layoutStatusMessageId READ layoutStatusMessageId NOTIFY layoutStatusChanged)
    Q_PROPERTY(bool startupFinished READ startupFinished NOTIFY startupFinishedChanged)

  public:
    explicit FilesWorkspace(QString backendPath, QString initialPath, bool showHidden,
                            QString layoutPath, QString indexProviderPath = QString(),
                            QObject *parent = nullptr);
    ~FilesWorkspace() override;

    QAbstractItemModel *tabs();
    QAbstractItemModel *quickAccess();
    QAbstractItemModel *recentLocations();
    QStringList quickAccessGroups() const;
    bool canReopenClosedTab() const;
    int tabCount() const;
    int activeTab() const;
    QObject *primaryPane() const;
    QObject *secondaryPane() const;
    QObject *activePane() const;
    QObject *actionPane() const;
    bool operationLocked() const;
    bool split() const;
    bool canAddTab() const;
    bool canCloseTab() const;
    bool layoutLoaded() const;
    QStringList detailColumns() const;
    QStringList shortcutActionIds() const;
    int shortcutRevision() const;
    QString layoutStatusMessageId() const;
    bool startupFinished() const;

    void start();

    Q_INVOKABLE void addTab();
    Q_INVOKABLE void closeActiveTab();
    Q_INVOKABLE void activateTab(int row);
    Q_INVOKABLE void moveTab(int from, int to);
    Q_INVOKABLE void toggleSplit();
    Q_INVOKABLE void swapPanes();
    Q_INVOKABLE void activatePane(int slot);
    Q_INVOKABLE void navigateActivePlace(int row);
    Q_INVOKABLE void navigateQuickAccess(int row);
    Q_INVOKABLE void navigateRecent(int row);
    Q_INVOKABLE bool addActiveToQuickAccess(int group);
    Q_INVOKABLE bool addActiveToNewQuickAccessGroup(const QString &name);
    Q_INVOKABLE void removeQuickAccess(int row);
    Q_INVOKABLE void reopenClosedTab();
    Q_INVOKABLE QString beginInternalDrag(int slot);
    Q_INVOKABLE bool dropInternalDrag(const QString &token, int slot, bool move);
    Q_INVOKABLE void cancelInternalDrag(const QString &token);
    Q_INVOKABLE bool detailColumnVisible(const QString &id) const;
    Q_INVOKABLE bool setDetailColumnVisible(const QString &id, bool visible);
    Q_INVOKABLE void resetDetailColumns();
    Q_INVOKABLE QString shortcutFor(const QString &actionId) const;
    Q_INVOKABLE QString shortcutChoice(const QString &actionId) const;
    Q_INVOKABLE QString shortcutLabelId(const QString &actionId) const;
    Q_INVOKABLE QString shortcutSequenceFor(const QString &actionId,
                                             const QString &choice) const;
    Q_INVOKABLE bool setShortcutChoice(const QString &actionId, const QString &choice);
    Q_INVOKABLE void resetShortcuts();
    Q_INVOKABLE bool saveLayout();

  signals:
    void workspaceChanged();
    void activePaneChanged();
    void actionPaneChanged();
    void stateChanged();
    void detailColumnsChanged();
    void shortcutsChanged();
    void layoutStatusChanged();
    void startupFinishedChanged();
    void initialLoadFinished(bool success);

  private:
    struct PaneDefinition {
        QString path;
        QStringList history;
        int historyIndex = -1;
        QString filter;
        QString viewMode = QStringLiteral("grid");
        QString groupMode = QStringLiteral("none");
        QString densityMode = QStringLiteral("comfortable");
        int thumbnailSize = 64;
        bool showHidden = false;
    };

    struct TabDefinition {
        QVector<PaneDefinition> panes;
    };

    struct Tab {
        QVector<FilesBackend *> panes;
    };

    struct QuickGroup {
        QString name;
        QStringList paths;
    };

    bool readLayout(QVector<TabDefinition> *definitions, int *activeTab);
    bool parseLayout(const QByteArray &content, QVector<TabDefinition> *definitions,
                     int *activeTab) const;
    bool readState();
    bool parseState(const QByteArray &content);
    bool writeState();
    void scheduleStateSave();
    void rebuildStateModels();
    void recordRecent(const QString &path);
    TabDefinition snapshotTab(const Tab &tab) const;
    FilesBackend *createPane(const PaneDefinition &definition);
    void createTab(const TabDefinition &definition);
    void connectPane(FilesBackend *pane);
    void propagateClipboard(const QStringList &paths, bool move);
    void propagateDetailColumns();
    void propagateShortcuts();
    void refreshOperationOwner();
    void updateWorkspaceSignals();
    Tab *currentTab();
    const Tab *currentTab() const;
    FilesBackend *paneAt(int slot) const;
    QString tabTitle(int row) const;
    void setLayoutStatus(const QString &messageId);

    static constexpr int kMaximumTabs = 4;
    static constexpr int kMaximumPanesPerTab = 2;
    static constexpr int kMaximumHistoryEntries = 32;
    static constexpr int kMaximumLayoutBytes = 256 * 1024;
    static constexpr int kMaximumStateBytes = 256 * 1024;
    static constexpr int kMaximumQuickGroups = 8;
    static constexpr int kMaximumQuickPathsPerGroup = 16;
    static constexpr int kMaximumRecents = 64;
    static constexpr int kMaximumClosedTabs = 8;

    QString backendPath_;
    QString indexProviderPath_;
    QString initialPath_;
    bool initialShowHidden_ = false;
    QString layoutPath_;
    QString statePath_;
    QVector<Tab> tabs_;
    QVector<QuickGroup> quickGroups_;
    QStringList recents_;
    QVector<TabDefinition> closedTabs_;
    QuickAccessModel quickAccessModel_;
    QuickAccessModel recentModel_;
    QTimer stateSaveTimer_;
    int activeTab_ = 0;
    int activePaneSlot_ = 0;
    FilesBackend *operationPane_ = nullptr;
    QStringList clipboardPaths_;
    bool clipboardMove_ = false;
    QStringList detailColumns_;
    QHash<QString, QString> shortcutChoices_;
    int shortcutRevision_ = 0;
    QString dragToken_;
    QStringList dragPaths_;
    bool layoutLoaded_ = false;
    bool started_ = false;
    bool initialSignalSent_ = false;
    bool startupFinished_ = false;
    QString layoutStatusMessageId_;
    WorkspaceTabModel tabModel_;

    friend class WorkspaceTabModel;
};

#endif
