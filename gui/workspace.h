// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef SYNAPSE_FILES_GUI_WORKSPACE_H
#define SYNAPSE_FILES_GUI_WORKSPACE_H

#include "backend.h"

#include <QAbstractListModel>
#include <QObject>
#include <QString>
#include <QVector>

class FilesWorkspace;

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
    Q_PROPERTY(QString layoutStatusMessageId READ layoutStatusMessageId NOTIFY layoutStatusChanged)

  public:
    explicit FilesWorkspace(QString backendPath, QString initialPath, bool showHidden,
                            QString layoutPath, QString indexProviderPath = QString(),
                            QObject *parent = nullptr);

    QAbstractItemModel *tabs();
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
    QString layoutStatusMessageId() const;

    void start();

    Q_INVOKABLE void addTab();
    Q_INVOKABLE void closeActiveTab();
    Q_INVOKABLE void activateTab(int row);
    Q_INVOKABLE void moveTab(int from, int to);
    Q_INVOKABLE void toggleSplit();
    Q_INVOKABLE void swapPanes();
    Q_INVOKABLE void activatePane(int slot);
    Q_INVOKABLE void navigateActivePlace(int row);
    Q_INVOKABLE QString beginInternalDrag(int slot);
    Q_INVOKABLE bool dropInternalDrag(const QString &token, int slot, bool move);
    Q_INVOKABLE void cancelInternalDrag(const QString &token);
    Q_INVOKABLE bool saveLayout();

  signals:
    void workspaceChanged();
    void activePaneChanged();
    void actionPaneChanged();
    void layoutStatusChanged();
    void initialLoadFinished(bool success);

  private:
    struct PaneDefinition {
        QString path;
        QStringList history;
        int historyIndex = -1;
        QString filter;
        QString viewMode = QStringLiteral("grid");
        bool showHidden = false;
    };

    struct TabDefinition {
        QVector<PaneDefinition> panes;
    };

    struct Tab {
        QVector<FilesBackend *> panes;
    };

    bool readLayout(QVector<TabDefinition> *definitions, int *activeTab);
    bool parseLayout(const QByteArray &content, QVector<TabDefinition> *definitions,
                     int *activeTab) const;
    FilesBackend *createPane(const PaneDefinition &definition);
    void createTab(const TabDefinition &definition);
    void connectPane(FilesBackend *pane);
    void propagateClipboard(const QStringList &paths, bool move);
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

    QString backendPath_;
    QString indexProviderPath_;
    QString initialPath_;
    bool initialShowHidden_ = false;
    QString layoutPath_;
    QVector<Tab> tabs_;
    int activeTab_ = 0;
    int activePaneSlot_ = 0;
    FilesBackend *operationPane_ = nullptr;
    QStringList clipboardPaths_;
    bool clipboardMove_ = false;
    QString dragToken_;
    QStringList dragPaths_;
    bool layoutLoaded_ = false;
    bool started_ = false;
    bool initialSignalSent_ = false;
    QString layoutStatusMessageId_;
    WorkspaceTabModel tabModel_;

    friend class WorkspaceTabModel;
};

#endif
