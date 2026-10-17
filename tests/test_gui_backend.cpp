// SPDX-License-Identifier: MIT
#include "backend.h"
#include "workspace.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

class GuiBackendTest final : public QObject {
    Q_OBJECT

private:
    static int rowNamed(ItemModel *model, const QString &name) {
        for (int row = 0; row < model->rowCount(); ++row) {
            if (model->data(model->index(row, 0), ItemModel::NameRole).toString() == name)
                return row;
        }
        return -1;
    }

    static int treeRowNamed(TreeRowModel *model, const QString &name) {
        for (int row = 0; row < model->rowCount(); ++row) {
            if (model->data(model->index(row, 0), TreeRowModel::NameRole).toString() == name)
                return row;
        }
        return -1;
    }

private slots:
    void boundedGoToAndOpaqueCommands() {
        const QString backendPath = qEnvironmentVariable("SYNAPSE_FILES_TEST_BACKEND");
        QVERIFY2(QFileInfo(backendPath).isExecutable(), "test backend is unavailable");
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString root = temporary.path() + QStringLiteral("/files");
        const QString alpha = root + QStringLiteral("/Alpha");
        const QString beta = root + QStringLiteral("/Beta");
        QVERIFY(QDir().mkpath(alpha));
        QVERIFY(QDir().mkpath(beta));
        QFile file(root + QStringLiteral("/Alpha-file.txt"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write("file\n"), qint64(5));
        file.close();

        FilesBackend backend(backendPath, root, false);
        QSignalSpy initial(&backend, &FilesBackend::initialLoadFinished);
        backend.start();
        QTRY_COMPARE_WITH_TIMEOUT(initial.size(), 1, 8000);
        QVERIFY(initial.first().first().toBool());
        backend.requestLocationCompletions(root + QStringLiteral("/A"));
        auto *locations = qobject_cast<LocationCompletionModel *>(backend.locationCompletions());
        QVERIFY(locations);
        QTRY_COMPARE_WITH_TIMEOUT(locations->rowCount(), 1, 8000);
        QCOMPARE(locations->data(locations->index(0, 0),
                                 LocationCompletionModel::NameRole).toString(),
                 QStringLiteral("Alpha"));
        QCOMPARE(locations->data(locations->index(0, 0),
                                 LocationCompletionModel::PathRole).toString(), alpha);
        const QHash<int, QByteArray> locationRoles = locations->roleNames();
        QCOMPARE(locationRoles.size(), 3);
        QVERIFY(!locationRoles.values().contains(QByteArray("argv")));
        backend.activateLocationCompletion(0);
        QTRY_COMPARE_WITH_TIMEOUT(backend.currentPath(), alpha, 8000);
        QCOMPARE(locations->rowCount(), 0);
        backend.goBack();
        QTRY_COMPARE_WITH_TIMEOUT(backend.currentPath(), root, 8000);
        backend.goToPath(beta);
        QTRY_COMPARE_WITH_TIMEOUT(backend.currentPath(), beta, 8000);
        backend.goToPath(root + QStringLiteral("/../files"));
        QCOMPARE(backend.currentPath(), beta);
        QCOMPARE(backend.statusMessageId(), QStringLiteral("synapse.files.status.goto-invalid"));
        backend.requestLocationCompletions(QString());
        QVERIFY(locations->rowCount() >= 2);

        auto *commands = qobject_cast<CommandModel *>(backend.commands());
        QVERIFY(commands);
        QCOMPARE(commands->rowCount(), 18);
        const QHash<int, QByteArray> commandRoles = commands->roleNames();
        QCOMPARE(commandRoles.size(), 4);
        QVERIFY(!commandRoles.values().contains(QByteArray("actionId")));
        backend.setCommandFilter(QStringLiteral("view.list"));
        QCOMPARE(commands->rowCount(), 1);
        QVERIFY(commands->data(commands->index(0, 0), CommandModel::EnabledRole).toBool());
        QVERIFY(!commands->data(commands->index(0, 0), CommandModel::PinnedRole).toBool());
        backend.toggleCommandPinned(0);
        QVERIFY(commands->data(commands->index(0, 0), CommandModel::PinnedRole).toBool());
        backend.invokeCommand(0);
        QCOMPARE(backend.viewMode(), QStringLiteral("list"));
        backend.setCommandFilter(QStringLiteral("view.grid"));
        QCOMPARE(commands->rowCount(), 1);
        backend.invokeCommand(0);
        QCOMPARE(backend.viewMode(), QStringLiteral("grid"));
        backend.setCommandFilter(QStringLiteral("does-not-exist"));
        QCOMPARE(commands->rowCount(), 0);
        backend.setCommandFilter(QString());
        QCOMPARE(commands->rowCount(), 18);
        QCOMPARE(commands->data(commands->index(0, 0), CommandModel::LabelIdRole).toString(),
                 QStringLiteral("synapse.files.command.list"));
        backend.retranslateCommands();
        QCOMPARE(commands->rowCount(), 18);
    }

    void tamperedCompletionFailsClosed() {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString root = temporary.path() + QStringLiteral("/files");
        QVERIFY(QDir().mkpath(root));
        const QString scriptPath = temporary.path() + QStringLiteral("/backend");
        QFile script(scriptPath);
        QVERIFY(script.open(QIODevice::WriteOnly));
        const QByteArray listing = QByteArray("{\"schema\":\"synapse.files.list/v1\",\"path\":\"")
            + root.toUtf8() + QByteArray("\",\"returnedCount\":0,\"truncated\":false,\"items\":[]}");
        const QByteArray completion = QByteArray("{\"schema\":\"synapse.files.completion/v1\",\"query\":\"")
            + (root + QStringLiteral("/A")).toUtf8()
            + QByteArray("\",\"base\":\"") + root.toUtf8()
            + QByteArray("\",\"returnedCount\":1,\"truncated\":false,\"items\":[{\"name\":\"Alpha\",\"path\":\"/etc\"}]}");
        const QByteArray body = QByteArray("#!/bin/sh\ncase \"$1\" in\nplaces) printf '%s\\n' '")
            + QByteArray("{\"schema\":\"synapse.files.places/v1\",\"items\":[]}")
            + QByteArray("';;\nlist) printf '%s\\n' '") + listing
            + QByteArray("';;\ncomplete) printf '%s\\n' '") + completion + QByteArray("';;\nesac\n");
        QCOMPARE(script.write(body), qint64(body.size()));
        script.close();
        QVERIFY(QFile::setPermissions(scriptPath, QFileDevice::ReadOwner | QFileDevice::WriteOwner
            | QFileDevice::ExeOwner));
        FilesBackend backend(scriptPath, root, false);
        QSignalSpy initial(&backend, &FilesBackend::initialLoadFinished);
        backend.start();
        QTRY_COMPARE_WITH_TIMEOUT(initial.size(), 1, 5000);
        QVERIFY(initial.first().first().toBool());
        backend.requestLocationCompletions(root + QStringLiteral("/A"));
        QTRY_VERIFY_WITH_TIMEOUT(!backend.busy(), 5000);
        auto *locations = qobject_cast<LocationCompletionModel *>(backend.locationCompletions());
        QVERIFY(locations);
        QCOMPARE(locations->rowCount(), 0);
        QCOMPARE(backend.statusMessageId(), QStringLiteral("synapse.files.status.goto-failed"));
    }

    void completionRequestsKeepOnlyLatestPendingQuery() {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString root = temporary.path() + QStringLiteral("/files");
        QVERIFY(QDir().mkpath(root));
        const QString logPath = temporary.path() + QStringLiteral("/completion.log");
        qputenv("SYNAPSE_COMPLETION_TEST_LOG", logPath.toUtf8());
        const QString scriptPath = temporary.path() + QStringLiteral("/backend");
        QFile script(scriptPath);
        QVERIFY(script.open(QIODevice::WriteOnly));
        const QByteArray listing = QByteArray("{\"schema\":\"synapse.files.list/v1\",\"path\":\"")
            + root.toUtf8() + QByteArray("\",\"returnedCount\":0,\"truncated\":false,\"items\":[]}");
        const QByteArray body = QByteArray("#!/bin/sh\ncase \"$1\" in\nplaces) printf '%s\\n' '")
            + QByteArray("{\"schema\":\"synapse.files.places/v1\",\"items\":[]}")
            + QByteArray("';;\nlist) printf '%s\\n' '") + listing
            + QByteArray("';;\ncomplete) printf '%s\\n' \"$2\" >>\"$SYNAPSE_COMPLETION_TEST_LOG\"; sleep 0.2; printf '%s\\n' '{\"invalid\":true}';;\nesac\n");
        QCOMPARE(script.write(body), qint64(body.size()));
        script.close();
        QVERIFY(QFile::setPermissions(scriptPath, QFileDevice::ReadOwner | QFileDevice::WriteOwner
            | QFileDevice::ExeOwner));
        FilesBackend backend(scriptPath, root, false);
        QSignalSpy initial(&backend, &FilesBackend::initialLoadFinished);
        backend.start();
        QTRY_COMPARE_WITH_TIMEOUT(initial.size(), 1, 5000);
        backend.requestLocationCompletions(root + QStringLiteral("/A"));
        backend.requestLocationCompletions(root + QStringLiteral("/B"));
        backend.requestLocationCompletions(root + QStringLiteral("/C"));
        QTRY_VERIFY_WITH_TIMEOUT(!backend.busy(), 8000);
        QFile log(logPath);
        QVERIFY(log.open(QIODevice::ReadOnly));
        const QList<QByteArray> lines = log.readAll().trimmed().split('\n');
        QCOMPARE(lines, QList<QByteArray>({(root + QStringLiteral("/A")).toUtf8(),
                                          (root + QStringLiteral("/C")).toUtf8()}));
        qunsetenv("SYNAPSE_COMPLETION_TEST_LOG");
    }

    void guardedMutationsUsePlans() {
        const QString backendPath = qEnvironmentVariable("SYNAPSE_FILES_TEST_BACKEND");
        QVERIFY2(QFileInfo(backendPath).isExecutable(), "test backend is unavailable");
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString root = temporary.path() + QStringLiteral("/files");
        const QString home = temporary.path() + QStringLiteral("/home");
        QVERIFY(QDir().mkpath(root));
        QVERIFY(QDir().mkpath(home));
        qputenv("HOME", home.toUtf8());
        qputenv("XDG_DATA_HOME", (temporary.path() + QStringLiteral("/data")).toUtf8());
        auto writeFixture = [](const QString &path, const QByteArray &content) {
            QFile file(path);
            if (!file.open(QIODevice::WriteOnly)) return false;
            const bool complete = file.write(content) == content.size();
            file.close();
            return complete;
        };
        QVERIFY(writeFixture(root + QStringLiteral("/rename.txt"), QByteArray("payload\n")));
        QVERIFY(writeFixture(root + QStringLiteral("/copy.txt"), QByteArray("copy\n")));
        QVERIFY(writeFixture(root + QStringLiteral("/move.txt"), QByteArray("move\n")));
        QVERIFY(writeFixture(root + QStringLiteral("/pixel.png"), QByteArray::fromBase64(
            "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNk+A8AAQUBAScY42YAAAAASUVORK5CYII=")));
        QVERIFY(QDir().mkpath(root + QStringLiteral("/copy-target")));
        QVERIFY(QDir().mkpath(root + QStringLiteral("/move-target")));

        FilesBackend backend(backendPath, root, false);
        QSignalSpy initial(&backend, &FilesBackend::initialLoadFinished);
        backend.start();
        QTRY_COMPARE_WITH_TIMEOUT(initial.size(), 1, 8000);
        QVERIFY(initial.first().first().toBool());
        auto *model = qobject_cast<ItemModel *>(backend.items());
        QVERIFY(model);
        int imageRow = rowNamed(model, QStringLiteral("pixel.png"));
        QVERIFY(imageRow >= 0);
        backend.selectItem(imageRow, false);
        QTRY_VERIFY_WITH_TIMEOUT(backend.previewUrl().toString().startsWith(QStringLiteral("data:image/png;base64,")), 8000);

        backend.requestCreateFolder(QStringLiteral("created"));
        QTRY_VERIFY_WITH_TIMEOUT(backend.planVisible(), 8000);
        QCOMPARE(backend.planAction(), QStringLiteral("mkdir"));
        QVERIFY(!backend.planDestructive());
        backend.applyPendingPlan(QString());
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(root + QStringLiteral("/created")), 8000);
        QTRY_VERIFY_WITH_TIMEOUT(!backend.planVisible(), 8000);
        QTRY_VERIFY_WITH_TIMEOUT(rowNamed(model, QStringLiteral("rename.txt")) >= 0, 8000);

        int row = rowNamed(model, QStringLiteral("copy.txt"));
        QVERIFY(row >= 0);
        backend.selectItem(row, false);
        backend.copySelected();
        row = rowNamed(model, QStringLiteral("copy-target"));
        QVERIFY(row >= 0);
        backend.activateItem(row);
        QTRY_COMPARE_WITH_TIMEOUT(backend.currentPath(), root + QStringLiteral("/copy-target"), 8000);
        QVERIFY(backend.canPaste());
        backend.pasteClipboard();
        QTRY_VERIFY_WITH_TIMEOUT(backend.planVisible(), 8000);
        QCOMPARE(backend.planAction(), QStringLiteral("copy"));
        QVERIFY(!backend.planDestructive());
        backend.applyPendingPlan(QString());
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(root + QStringLiteral("/copy-target/copy.txt")), 8000);
        backend.goBack();
        QTRY_COMPARE_WITH_TIMEOUT(backend.currentPath(), root, 8000);

        row = rowNamed(model, QStringLiteral("move.txt"));
        QVERIFY(row >= 0);
        backend.selectItem(row, false);
        backend.cutSelected();
        row = rowNamed(model, QStringLiteral("move-target"));
        QVERIFY(row >= 0);
        backend.activateItem(row);
        QTRY_COMPARE_WITH_TIMEOUT(backend.currentPath(), root + QStringLiteral("/move-target"), 8000);
        backend.pasteClipboard();
        QTRY_VERIFY_WITH_TIMEOUT(backend.planVisible(), 8000);
        QCOMPARE(backend.planAction(), QStringLiteral("move"));
        QCOMPARE(backend.planConfirmation(), QStringLiteral("MOVE 1"));
        backend.applyPendingPlan(backend.planConfirmation());
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(root + QStringLiteral("/move-target/move.txt")), 8000);
        QVERIFY(!QFileInfo::exists(root + QStringLiteral("/move.txt")));
        backend.goBack();
        QTRY_COMPARE_WITH_TIMEOUT(backend.currentPath(), root, 8000);

        const int renameRow = rowNamed(model, QStringLiteral("rename.txt"));
        QVERIFY(renameRow >= 0);
        backend.selectItem(renameRow, false);
        backend.requestRename(QStringLiteral("renamed.txt"));
        QTRY_VERIFY_WITH_TIMEOUT(backend.planVisible(), 8000);
        QCOMPARE(backend.planAction(), QStringLiteral("rename"));
        QVERIFY(backend.planDestructive());
        QCOMPARE(backend.planConfirmation(), QStringLiteral("RENAME 1"));
        backend.applyPendingPlan(QStringLiteral("wrong"));
        QVERIFY(backend.planVisible());
        QVERIFY(QFileInfo::exists(root + QStringLiteral("/rename.txt")));
        backend.applyPendingPlan(backend.planConfirmation());
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(root + QStringLiteral("/renamed.txt")), 8000);
        QTRY_VERIFY_WITH_TIMEOUT(rowNamed(model, QStringLiteral("renamed.txt")) >= 0, 8000);
        QVERIFY(backend.canUndo());
        backend.requestUndo();
        QTRY_VERIFY_WITH_TIMEOUT(backend.planVisible(), 8000);
        QCOMPARE(backend.planAction(), QStringLiteral("rename"));
        backend.applyPendingPlan(backend.planConfirmation());
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(root + QStringLiteral("/rename.txt")), 8000);
        QVERIFY(backend.canRedo());
        backend.requestRedo();
        QTRY_VERIFY_WITH_TIMEOUT(backend.planVisible(), 8000);
        backend.applyPendingPlan(backend.planConfirmation());
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(root + QStringLiteral("/renamed.txt")), 8000);

        const int trashRow = rowNamed(model, QStringLiteral("renamed.txt"));
        QVERIFY(trashRow >= 0);
        backend.selectItem(trashRow, false);
        backend.requestTrash();
        QTRY_VERIFY_WITH_TIMEOUT(backend.planVisible(), 8000);
        QCOMPARE(backend.planConfirmation(), QStringLiteral("TRASH 1"));
        backend.applyPendingPlan(backend.planConfirmation());
        QTRY_VERIFY_WITH_TIMEOUT(!QFileInfo::exists(root + QStringLiteral("/renamed.txt")), 8000);
        QVERIFY(QDir(temporary.path() + QStringLiteral("/data/Trash/files")).exists());
        QVERIFY(backend.canUndo());
        backend.requestUndo();
        QTRY_VERIFY_WITH_TIMEOUT(backend.planVisible(), 8000);
        QCOMPARE(backend.planAction(), QStringLiteral("restore"));
        backend.applyPendingPlan(backend.planConfirmation());
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(root + QStringLiteral("/renamed.txt")), 8000);
    }

    void archiveGuiAndPermanentDeleteUseGuardedPlans() {
        const QString backendPath = qEnvironmentVariable("SYNAPSE_FILES_TEST_BACKEND");
        QVERIFY2(QFileInfo(backendPath).isExecutable(), "test backend is unavailable");
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString root = temporary.path() + QStringLiteral("/files");
        QVERIFY(QDir().mkpath(root));
        QFile item(root + QStringLiteral("/archive-me.txt"));
        QVERIFY(item.open(QIODevice::WriteOnly));
        QCOMPARE(item.write("archive\n"), qint64(8));
        item.close();
        QFile disposable(root + QStringLiteral("/delete-me.txt"));
        QVERIFY(disposable.open(QIODevice::WriteOnly));
        QCOMPARE(disposable.write("delete\n"), qint64(7));
        disposable.close();

        FilesBackend backend(backendPath, root, false);
        QSignalSpy initial(&backend, &FilesBackend::initialLoadFinished);
        backend.start();
        QTRY_COMPARE_WITH_TIMEOUT(initial.size(), 1, 8000);
        auto *model = qobject_cast<ItemModel *>(backend.items());
        QVERIFY(model);
        int row = rowNamed(model, QStringLiteral("archive-me.txt"));
        QVERIFY(row >= 0);
        backend.selectItem(row, false);
        backend.requestCreateArchive(QStringLiteral("bundle.zip"));
        QTRY_VERIFY_WITH_TIMEOUT(backend.planVisible(), 8000);
        QCOMPARE(backend.planAction(), QStringLiteral("archive"));
        backend.applyPendingPlan(QString());
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(root + QStringLiteral("/bundle.zip")), 15000);
        QTRY_VERIFY_WITH_TIMEOUT(rowNamed(model, QStringLiteral("bundle.zip")) >= 0, 8000);
        row = rowNamed(model, QStringLiteral("bundle.zip"));
        backend.selectItem(row, false);
        backend.requestArchiveList();
        QTRY_VERIFY_WITH_TIMEOUT(backend.archiveVisible(), 10000);
        QCOMPARE(backend.archiveEntryCount(), 1);
        QCOMPARE(backend.archiveUnsafeCount(), 0);
        auto *entries = qobject_cast<ArchiveEntryModel *>(backend.archiveEntries());
        QVERIFY(entries);
        QCOMPARE(entries->rowCount(), 1);
        QVERIFY(!entries->roleNames().values().contains(QByteArray("sourcePath")));
        backend.closeArchiveList();
        QVERIFY(!backend.archiveVisible());
        backend.requestExtractArchive(QStringLiteral("extracted"));
        QTRY_VERIFY_WITH_TIMEOUT(backend.planVisible(), 8000);
        QCOMPARE(backend.planAction(), QStringLiteral("extract"));
        backend.applyPendingPlan(QString());
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(root + QStringLiteral("/extracted/archive-me.txt")),
                                 15000);

        QTRY_VERIFY_WITH_TIMEOUT(rowNamed(model, QStringLiteral("delete-me.txt")) >= 0, 8000);
        row = rowNamed(model, QStringLiteral("delete-me.txt"));
        backend.selectItem(row, false);
        backend.requestPermanentDelete();
        QTRY_VERIFY_WITH_TIMEOUT(backend.planVisible(), 8000);
        QCOMPARE(backend.planAction(), QStringLiteral("delete"));
        QCOMPARE(backend.planConfirmation(), QStringLiteral("DELETE 1"));
        backend.applyPendingPlan(backend.planConfirmation());
        QTRY_VERIFY_WITH_TIMEOUT(!QFileInfo::exists(root + QStringLiteral("/delete-me.txt")), 8000);
    }

    void guardedBatchRenameUsesCorePlanAndRevision() {
        const QString backendPath = qEnvironmentVariable("SYNAPSE_FILES_TEST_BACKEND");
        QVERIFY2(QFileInfo(backendPath).isExecutable(), "test backend is unavailable");
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString root = temporary.path() + QStringLiteral("/files");
        QVERIFY(QDir().mkpath(root));
        auto writeFixture = [](const QString &path, const QByteArray &content) {
            QFile file(path);
            if (!file.open(QIODevice::WriteOnly)) return false;
            const bool complete = file.write(content) == content.size();
            file.close();
            return complete;
        };
        QVERIFY(writeFixture(root + QStringLiteral("/alpha.txt"), QByteArray("alpha\n")));
        QVERIFY(writeFixture(root + QStringLiteral("/beta.txt"), QByteArray("beta\n")));

        FilesBackend backend(backendPath, root, false);
        QSignalSpy initial(&backend, &FilesBackend::initialLoadFinished);
        backend.start();
        QTRY_COMPARE_WITH_TIMEOUT(initial.size(), 1, 8000);
        QVERIFY(initial.first().first().toBool());
        auto *items = qobject_cast<ItemModel *>(backend.items());
        QVERIFY(items);
        const int alpha = rowNamed(items, QStringLiteral("alpha.txt"));
        const int beta = rowNamed(items, QStringLiteral("beta.txt"));
        QVERIFY(alpha >= 0 && beta >= 0);
        backend.selectItem(alpha, false);
        backend.selectItem(beta, true);
        QCOMPARE(backend.selectedCount(), 2);
        backend.requestBatchRename(QStringLiteral("prefix"), QStringLiteral("review-"),
                                   QString(), QString());
        QTRY_VERIFY_WITH_TIMEOUT(backend.batchRenameVisible(), 10000);
        QCOMPARE(backend.batchRenameCount(), 2);
        QCOMPARE(backend.batchRenameConfirmation(), QStringLiteral("BATCH RENAME 2"));
        QCOMPARE(backend.metaObject()->indexOfProperty("batchRenameConfirmationToken"), -1);
        QCOMPARE(backend.metaObject()->indexOfProperty("batchRenameRevision"), -1);
        auto *rows = qobject_cast<BatchRenameModel *>(backend.batchRenameRows());
        QVERIFY(rows);
        const QHash<int, QByteArray> batchRoles = rows->roleNames();
        QCOMPARE(batchRoles.size(), 2);
        QVERIFY(!batchRoles.values().contains(QByteArray("source")));
        QVERIFY(!batchRoles.values().contains(QByteArray("destination")));
        QCOMPARE(rows->rowCount(), 2);
        QCOMPARE(rows->data(rows->index(0, 0), BatchRenameModel::SourceNameRole).toString(),
                 QStringLiteral("alpha.txt"));
        QCOMPARE(rows->data(rows->index(0, 0),
                            BatchRenameModel::DestinationNameRole).toString(),
                 QStringLiteral("review-alpha.txt"));
        backend.applyPendingBatchRename(QStringLiteral("wrong"));
        QVERIFY(backend.batchRenameVisible());
        QVERIFY(QFileInfo::exists(root + QStringLiteral("/alpha.txt")));
        backend.applyPendingBatchRename(backend.batchRenameConfirmation());
        QTRY_VERIFY_WITH_TIMEOUT(!backend.batchRenameVisible(), 30000);
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(root + QStringLiteral("/review-alpha.txt")),
                                 10000);
        QVERIFY(QFileInfo::exists(root + QStringLiteral("/review-beta.txt")));
        QCOMPARE(rows->rowCount(), 0);

        QTRY_VERIFY_WITH_TIMEOUT(rowNamed(items, QStringLiteral("review-alpha.txt")) >= 0, 10000);
        const int staleRow = rowNamed(items, QStringLiteral("review-alpha.txt"));
        backend.selectItem(staleRow, false);
        backend.requestBatchRename(QStringLiteral("suffix"), QStringLiteral("-old"),
                                   QString(), QString());
        QTRY_VERIFY_WITH_TIMEOUT(backend.batchRenameVisible(), 10000);
        QVERIFY(writeFixture(root + QStringLiteral("/unrelated.txt"), QByteArray("change\n")));
        backend.applyPendingBatchRename(backend.batchRenameConfirmation());
        QTRY_VERIFY_WITH_TIMEOUT(!backend.batchRenameVisible(), 30000);
        QVERIFY(QFileInfo::exists(root + QStringLiteral("/review-alpha.txt")));
        QVERIFY(!QFileInfo::exists(root + QStringLiteral("/review-alpha-old.txt")));
    }

    void tamperedBatchRenamePlanFailsClosed() {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString root = temporary.path() + QStringLiteral("/files");
        QVERIFY(QDir().mkpath(root));
        const QString source = root + QStringLiteral("/keep.txt");
        QFile item(source);
        QVERIFY(item.open(QIODevice::WriteOnly));
        QCOMPARE(item.write("keep\n"), qint64(5));
        item.close();
        const QString scriptPath = temporary.path() + QStringLiteral("/backend");
        QFile script(scriptPath);
        QVERIFY(script.open(QIODevice::WriteOnly));
        const QByteArray listing = QByteArray("{\"schema\":\"synapse.files.list/v1\",\"path\":\"")
            + root.toUtf8() + QByteArray("\",\"returnedCount\":1,\"truncated\":false,\"items\":[")
            + QByteArray("{\"name\":\"keep.txt\",\"path\":\"") + source.toUtf8()
            + QByteArray("\",\"kind\":\"file\",\"icon\":\"text-x-generic\",\"size\":\"5 B\",\"sizeBytes\":5,\"modifiedEpoch\":1,\"navigable\":false}]} ");
        const QByteArray tampered = QByteArray("{\"schema\":\"synapse.files.batch-rename.plan/v1\",\"phase\":\"plan\",\"action\":\"batch-rename\",\"destructive\":true,\"rule\":{\"kind\":\"prefix\",\"text\":\"new-\",\"match\":null,\"replacement\":null},\"revision\":\"0123456789abcdef\",\"rows\":[{\"source\":\"")
            + source.toUtf8()
            + QByteArray("\",\"sourceName\":\"keep.txt\",\"destination\":\"")
            + (root + QStringLiteral("/evil.txt")).toUtf8()
            + QByteArray("\",\"destinationName\":\"evil.txt\"}],\"confirmation\":\"batch-rename:1:0123456789abcdef\",\"appliedCount\":0,\"rollbackPerformed\":false}");
        const QByteArray body = QByteArray("#!/bin/sh\ncase \"$1\" in\nplaces) printf '%s\\n' '")
            + QByteArray("{\"schema\":\"synapse.files.places/v1\",\"items\":[]}")
            + QByteArray("';;\nlist) printf '%s\\n' '") + listing
            + QByteArray("';;\nplan) printf '%s\\n' '") + tampered + QByteArray("';;\nesac\n");
        QCOMPARE(script.write(body), qint64(body.size()));
        script.close();
        QVERIFY(QFile::setPermissions(scriptPath, QFileDevice::ReadOwner | QFileDevice::WriteOwner
            | QFileDevice::ExeOwner));

        FilesBackend backend(scriptPath, root, false);
        QSignalSpy initial(&backend, &FilesBackend::initialLoadFinished);
        backend.start();
        QTRY_COMPARE_WITH_TIMEOUT(initial.size(), 1, 5000);
        QVERIFY(initial.first().first().toBool());
        backend.selectItem(0, false);
        backend.requestBatchRename(QStringLiteral("prefix"), QStringLiteral("new-"),
                                   QString(), QString());
        QTRY_VERIFY_WITH_TIMEOUT(!backend.mutationBusy(), 5000);
        QVERIFY(!backend.batchRenameVisible());
        QCOMPARE(backend.statusMessageId(),
                 QStringLiteral("synapse.files.status.batch-rename-plan-failed"));
        QVERIFY(QFileInfo::exists(source));
    }

    void tamperedBatchRenameApplyFailsClosed() {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString root = temporary.path() + QStringLiteral("/files");
        QVERIFY(QDir().mkpath(root));
        const QString source = root + QStringLiteral("/keep.txt");
        const QString destination = root + QStringLiteral("/new-keep.txt");
        QFile item(source);
        QVERIFY(item.open(QIODevice::WriteOnly));
        QCOMPARE(item.write("keep\n"), qint64(5));
        item.close();
        const QString scriptPath = temporary.path() + QStringLiteral("/backend");
        QFile script(scriptPath);
        QVERIFY(script.open(QIODevice::WriteOnly));
        const QByteArray listing = QByteArray("{\"schema\":\"synapse.files.list/v1\",\"path\":\"")
            + root.toUtf8() + QByteArray("\",\"returnedCount\":1,\"truncated\":false,\"items\":[")
            + QByteArray("{\"name\":\"keep.txt\",\"path\":\"") + source.toUtf8()
            + QByteArray("\",\"kind\":\"file\",\"icon\":\"text-x-generic\",\"size\":\"5 B\",\"sizeBytes\":5,\"modifiedEpoch\":1,\"navigable\":false}]} ");
        const QByteArray row = QByteArray("{\"source\":\"") + source.toUtf8()
            + QByteArray("\",\"sourceName\":\"keep.txt\",\"destination\":\"")
            + destination.toUtf8()
            + QByteArray("\",\"destinationName\":\"new-keep.txt\"}");
        const QByteArray prefix = QByteArray("\",\"action\":\"batch-rename\",\"destructive\":true,\"rule\":{\"kind\":\"prefix\",\"text\":\"new-\",\"match\":null,\"replacement\":null},\"revision\":\"0123456789abcdef\",\"rows\":[")
            + row + QByteArray("],\"confirmation\":\"batch-rename:1:0123456789abcdef\",");
        const QByteArray plan = QByteArray("{\"schema\":\"synapse.files.batch-rename.plan/v1\",\"phase\":\"plan")
            + prefix + QByteArray("\"appliedCount\":0,\"rollbackPerformed\":false}");
        const QByteArray apply = QByteArray("{\"schema\":\"synapse.files.batch-rename.apply/v1\",\"phase\":\"apply")
            + prefix + QByteArray("\"appliedCount\":0,\"rollbackPerformed\":false}");
        const QByteArray body = QByteArray("#!/bin/sh\ncase \"$1\" in\nplaces) printf '%s\\n' '")
            + QByteArray("{\"schema\":\"synapse.files.places/v1\",\"items\":[]}")
            + QByteArray("';;\nlist) printf '%s\\n' '") + listing
            + QByteArray("';;\nplan) printf '%s\\n' '") + plan
            + QByteArray("';;\napply) printf '%s\\n' '") + apply + QByteArray("';;\nesac\n");
        QCOMPARE(script.write(body), qint64(body.size()));
        script.close();
        QVERIFY(QFile::setPermissions(scriptPath, QFileDevice::ReadOwner | QFileDevice::WriteOwner
            | QFileDevice::ExeOwner));

        FilesBackend backend(scriptPath, root, false);
        QSignalSpy initial(&backend, &FilesBackend::initialLoadFinished);
        backend.start();
        QTRY_COMPARE_WITH_TIMEOUT(initial.size(), 1, 5000);
        QVERIFY(initial.first().first().toBool());
        backend.selectItem(0, false);
        backend.requestBatchRename(QStringLiteral("prefix"), QStringLiteral("new-"),
                                   QString(), QString());
        QTRY_VERIFY_WITH_TIMEOUT(backend.batchRenameVisible(), 5000);
        backend.applyPendingBatchRename(backend.batchRenameConfirmation());
        QTRY_VERIFY_WITH_TIMEOUT(!backend.batchRenameVisible(), 5000);
        QVERIFY(QFileInfo::exists(source));
        QVERIFY(!QFileInfo::exists(destination));
    }

    void tamperedPlanFailsClosed() {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString root = temporary.path() + QStringLiteral("/files");
        QVERIFY(QDir().mkpath(root));
        const QString protectedFile = root + QStringLiteral("/keep.txt");
        QFile item(protectedFile);
        QVERIFY(item.open(QIODevice::WriteOnly));
        QCOMPARE(item.write("keep\n"), qint64(5));
        item.close();

        const QString scriptPath = temporary.path() + QStringLiteral("/backend");
        QFile script(scriptPath);
        QVERIFY(script.open(QIODevice::WriteOnly));
        const QByteArray listing = QByteArray("{\"schema\":\"synapse.files.list/v1\",\"path\":\"")
            + root.toUtf8() + QByteArray("\",\"returnedCount\":1,\"truncated\":false,\"items\":[")
            + QByteArray("{\"name\":\"keep.txt\",\"path\":\"") + protectedFile.toUtf8()
            + QByteArray("\",\"kind\":\"file\",\"icon\":\"text-x-generic\",\"size\":\"5 B\",\"sizeBytes\":5,\"modifiedEpoch\":1,\"navigable\":false}]} ");
        const QByteArray body = QByteArray("#!/bin/sh\ncase \"$1\" in\nplaces) printf '%s\\n' '")
            + QByteArray("{\"schema\":\"synapse.files.places/v1\",\"items\":[]}")
            + QByteArray("';;\nlist) printf '%s\\n' '") + listing
            + QByteArray("';;\nplan) printf '%s\\n' '")
            + QByteArray("{\"schema\":\"synapse.files.plan/v1\",\"phase\":\"plan\",\"action\":\"trash\",\"destructive\":true,\"sources\":[\"/etc/passwd\"],\"destination\":null,\"confirmation\":\"trash:1:0123456789abcdef\",\"appliedCount\":0,\"trashIds\":[]}")
            + QByteArray("';;\nesac\n");
        QCOMPARE(script.write(body), qint64(body.size()));
        script.close();
        QVERIFY(QFile::setPermissions(scriptPath, QFileDevice::ReadOwner | QFileDevice::WriteOwner
            | QFileDevice::ExeOwner));

        FilesBackend backend(scriptPath, root, false);
        QSignalSpy initial(&backend, &FilesBackend::initialLoadFinished);
        backend.start();
        QTRY_COMPARE_WITH_TIMEOUT(initial.size(), 1, 5000);
        QVERIFY(initial.first().first().toBool());
        auto *model = qobject_cast<ItemModel *>(backend.items());
        QVERIFY(model);
        QCOMPARE(model->rowCount(), 1);
        backend.selectItem(0, false);
        backend.requestTrash();
        QTRY_VERIFY_WITH_TIMEOUT(!backend.mutationBusy(), 5000);
        QVERIFY(!backend.planVisible());
        QVERIFY(QFileInfo::exists(protectedFile));
    }

    void recursiveSearchUsesTypedBoundedResultsAndCanCancel() {
        const QString backendPath = qEnvironmentVariable("SYNAPSE_FILES_TEST_BACKEND");
        QVERIFY2(QFileInfo(backendPath).isExecutable(), "test backend is unavailable");
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString root = temporary.path() + QStringLiteral("/files");
        const QString target = root + QStringLiteral("/needle-folder");
        QVERIFY(QDir().mkpath(target));
        QFile item(target + QStringLiteral("/needle.txt"));
        QVERIFY(item.open(QIODevice::WriteOnly));
        QCOMPARE(item.write("value\n"), qint64(6));
        item.close();

        FilesBackend backend(backendPath, root, false);
        QSignalSpy initial(&backend, &FilesBackend::initialLoadFinished);
        backend.start();
        QTRY_COMPARE_WITH_TIMEOUT(initial.size(), 1, 8000);
        backend.requestRecursiveSearch(QStringLiteral("needle"), QStringLiteral("directory"),
                                       QString());
        QTRY_VERIFY_WITH_TIMEOUT(!backend.recursiveSearchBusy(), 8000);
        QCOMPARE(backend.recursiveSearchProvider(), QStringLiteral("streaming"));
        QVERIFY(!backend.recursiveSearchTruncated());
        auto *results = qobject_cast<SearchResultModel *>(backend.recursiveResults());
        QVERIFY(results);
        QCOMPARE(results->rowCount(), 1);
        QCOMPARE(results->data(results->index(0, 0), SearchResultModel::NameRole).toString(),
                 QStringLiteral("needle-folder"));
        const QHash<int, QByteArray> roles = results->roleNames();
        QCOMPARE(roles.size(), 8);
        QVERIFY(!roles.values().contains(QByteArray("path")));
        QVERIFY(!roles.values().contains(QByteArray("argv")));
        backend.activateRecursiveResult(0);
        QTRY_COMPARE_WITH_TIMEOUT(backend.currentPath(), target, 8000);
        QCOMPARE(results->rowCount(), 0);

        backend.requestRecursiveSearch(QStringLiteral("needle"), QStringLiteral("file"),
                                       QStringLiteral("txt"));
        backend.cancelRecursiveSearch();
        QVERIFY(!backend.recursiveSearchBusy());
        QCOMPARE(results->rowCount(), 0);
        backend.requestRecursiveSearch(QStringLiteral("bad/query"), QStringLiteral("any"),
                                       QString());
        QCOMPARE(backend.statusMessageId(), QStringLiteral("synapse.files.status.search-invalid"));
    }

    void indexProviderIsPreferredAndStreamingRemainsFallback() {
        const QString backendPath = qEnvironmentVariable("SYNAPSE_FILES_TEST_BACKEND");
        QVERIFY2(QFileInfo(backendPath).isExecutable(), "test backend is unavailable");
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString root = temporary.path() + QStringLiteral("/files");
        const QString target = root + QStringLiteral("/needle-folder");
        QVERIFY(QDir().mkpath(target));
        const QString providerPath = temporary.path() + QStringLiteral("/index-provider");
        QFile provider(providerPath);
        QVERIFY(provider.open(QIODevice::WriteOnly));
        const QByteArray response = QByteArray("{\"schema\":\"synapse.files.search/v1\",\"provider\":\"index\",\"root\":\"")
            + root.toUtf8()
            + QByteArray("\",\"query\":\"needle\",\"returnedCount\":1,\"scannedEntries\":1,\"matchedEntries\":1,\"openedDirectories\":0,\"skippedDirectories\":0,\"maximumDepth\":0,\"entryLimitHit\":false,\"resultLimitHit\":false,\"deadlineHit\":false,\"items\":[{\"name\":\"needle-folder\",\"path\":\"")
            + target.toUtf8()
            + QByteArray("\",\"kind\":\"directory\",\"icon\":\"file-folder\",\"size\":\"0 B\",\"sizeBytes\":0,\"modifiedEpoch\":1,\"score\":20}]}\n");
        const QByteArray script = QByteArray("#!/bin/sh\nprintf '%s' '") + response + QByteArray("'\n");
        QCOMPARE(provider.write(script), qint64(script.size()));
        provider.close();
        QVERIFY(QFile::setPermissions(providerPath, QFileDevice::ReadOwner | QFileDevice::WriteOwner
            | QFileDevice::ExeOwner));

        FilesBackend indexed(backendPath, root, false, nullptr, false, providerPath);
        QSignalSpy initial(&indexed, &FilesBackend::initialLoadFinished);
        indexed.start();
        QTRY_COMPARE_WITH_TIMEOUT(initial.size(), 1, 8000);
        indexed.requestRecursiveSearch(QStringLiteral("needle"), QStringLiteral("any"),
                                       QString());
        QTRY_VERIFY_WITH_TIMEOUT(!indexed.recursiveSearchBusy(), 5000);
        QCOMPARE(indexed.recursiveSearchProvider(), QStringLiteral("index"));
        QCOMPARE(indexed.recursiveResults()->rowCount(), 1);

        QVERIFY(provider.open(QIODevice::WriteOnly | QIODevice::Truncate));
        const QByteArray failing("#!/bin/sh\nexit 1\n");
        QCOMPARE(provider.write(failing), qint64(failing.size()));
        provider.close();
        QVERIFY(QFile::setPermissions(providerPath, QFileDevice::ReadOwner | QFileDevice::WriteOwner
            | QFileDevice::ExeOwner));
        FilesBackend fallback(backendPath, root, false, nullptr, false, providerPath);
        QSignalSpy fallbackInitial(&fallback, &FilesBackend::initialLoadFinished);
        fallback.start();
        QTRY_COMPARE_WITH_TIMEOUT(fallbackInitial.size(), 1, 8000);
        fallback.requestRecursiveSearch(QStringLiteral("needle"), QStringLiteral("any"),
                                        QString());
        QTRY_VERIFY_WITH_TIMEOUT(!fallback.recursiveSearchBusy(), 8000);
        QCOMPARE(fallback.recursiveSearchProvider(), QStringLiteral("streaming"));
        QCOMPARE(fallback.recursiveResults()->rowCount(), 1);
    }

    void tamperedRecursiveSearchFailsClosed() {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString root = temporary.path() + QStringLiteral("/files");
        QVERIFY(QDir().mkpath(root));
        const QString scriptPath = temporary.path() + QStringLiteral("/backend");
        QFile script(scriptPath);
        QVERIFY(script.open(QIODevice::WriteOnly));
        const QByteArray listing = QByteArray("{\"schema\":\"synapse.files.list/v1\",\"path\":\"")
            + root.toUtf8() + QByteArray("\",\"returnedCount\":0,\"truncated\":false,\"items\":[]}");
        const QByteArray search = QByteArray("{\"schema\":\"synapse.files.search/v1\",\"provider\":\"streaming\",\"root\":\"")
            + root.toUtf8()
            + QByteArray("\",\"query\":\"needle\",\"returnedCount\":1,\"scannedEntries\":1,\"matchedEntries\":1,\"openedDirectories\":1,\"skippedDirectories\":0,\"maximumDepth\":0,\"entryLimitHit\":false,\"resultLimitHit\":false,\"deadlineHit\":false,\"items\":[{\"name\":\"passwd\",\"path\":\"/etc/passwd\",\"kind\":\"file\",\"icon\":\"text-x-generic\",\"size\":\"1 B\",\"sizeBytes\":1,\"modifiedEpoch\":1,\"score\":10}]}");
        const QByteArray body = QByteArray("#!/bin/sh\ncase \"$1\" in\nplaces) printf '%s\\n' '")
            + QByteArray("{\"schema\":\"synapse.files.places/v1\",\"items\":[]}")
            + QByteArray("';;\nlist) printf '%s\\n' '") + listing
            + QByteArray("';;\nsearch) printf '%s\\n' '") + search + QByteArray("';;\nesac\n");
        QCOMPARE(script.write(body), qint64(body.size()));
        script.close();
        QVERIFY(QFile::setPermissions(scriptPath, QFileDevice::ReadOwner | QFileDevice::WriteOwner
            | QFileDevice::ExeOwner));

        FilesBackend backend(scriptPath, root, false);
        QSignalSpy initial(&backend, &FilesBackend::initialLoadFinished);
        backend.start();
        QTRY_COMPARE_WITH_TIMEOUT(initial.size(), 1, 5000);
        backend.requestRecursiveSearch(QStringLiteral("needle"), QStringLiteral("any"),
                                       QString());
        QTRY_VERIFY_WITH_TIMEOUT(!backend.recursiveSearchBusy(), 5000);
        QCOMPARE(backend.recursiveResults()->rowCount(), 0);
        QCOMPARE(backend.statusMessageId(), QStringLiteral("synapse.files.status.search-failed"));
    }

    void advancedViewModesAndMillerColumnsStayTypedAndBounded() {
        const QString backendPath = qEnvironmentVariable("SYNAPSE_FILES_TEST_BACKEND");
        QVERIFY2(QFileInfo(backendPath).isExecutable(), "test backend is unavailable");
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString root = temporary.path() + QStringLiteral("/files");
        const QString nested = root + QStringLiteral("/nested");
        QVERIFY(QDir().mkpath(nested));
        QFile item(nested + QStringLiteral("/needle.txt"));
        QVERIFY(item.open(QIODevice::WriteOnly));
        QCOMPARE(item.write("value\n"), qint64(6));
        item.close();
        QFile rootLeaf(root + QStringLiteral("/zeta.txt"));
        QVERIFY(rootLeaf.open(QIODevice::WriteOnly));
        QCOMPARE(rootLeaf.write("leaf\n"), qint64(5));
        rootLeaf.close();

        FilesBackend backend(backendPath, root, false);
        QSignalSpy initial(&backend, &FilesBackend::initialLoadFinished);
        backend.start();
        QTRY_COMPARE_WITH_TIMEOUT(initial.size(), 1, 8000);
        QVERIFY(initial.first().first().toBool());
        for (const QString &mode : {QStringLiteral("details"), QStringLiteral("columns"),
                                    QStringLiteral("tree"), QStringLiteral("miller")}) {
            backend.setViewMode(mode);
            QCOMPARE(backend.viewMode(), mode);
        }
        backend.setViewMode(QStringLiteral("unsupported"));
        QCOMPARE(backend.viewMode(), QStringLiteral("miller"));
        backend.setViewMode(QStringLiteral("occupation"));
        QCOMPARE(backend.viewMode(), QStringLiteral("miller"));
        QTRY_VERIFY_WITH_TIMEOUT(!backend.busy(), 8000);
        QCOMPARE(backend.statusMessageId(), QStringLiteral("synapse.files.status.items"));

        auto *items = qobject_cast<ItemModel *>(backend.items());
        QVERIFY(items);
        const int initialNestedRow = rowNamed(items, QStringLiteral("nested"));
        QVERIFY(initialNestedRow >= 0);
        const QModelIndex nestedIndex = items->index(initialNestedRow, 0);
        QVERIFY(items->data(nestedIndex, ItemModel::PermissionsRole).toString().startsWith(QLatin1Char('d')));
        QVERIFY(items->data(nestedIndex, ItemModel::OwnerRole).toString().contains(QLatin1Char(':')));
        QVERIFY(!items->data(nestedIndex, ItemModel::AllocatedSizeRole).toString().isEmpty());
        QVERIFY(!items->data(nestedIndex, ItemModel::InodeRole).toString().isEmpty());

        auto *tree = qobject_cast<TreeRowModel *>(backend.treeRows());
        QVERIFY(tree);
        QTRY_VERIFY_WITH_TIMEOUT(tree->rowCount() >= 1, 8000);
        QTRY_VERIFY_WITH_TIMEOUT(backend.treeCurrentRow() >= 0, 8000);
        QCOMPARE(tree->roleNames().value(TreeRowModel::DepthRole), QByteArray("depth"));
        QCOMPARE(tree->roleNames().value(TreeRowModel::BranchContinuesRole),
                 QByteArray("branchContinues"));
        QVERIFY(!tree->roleNames().values().contains(QByteArray("path")));
        QCOMPARE(backend.metaObject()->indexOfProperty("treePath"), -1);
        QTRY_VERIFY_WITH_TIMEOUT(treeRowNamed(tree, QStringLiteral("zeta.txt")) >= 0, 8000);
        const int rootLeafRow = treeRowNamed(tree, QStringLiteral("zeta.txt"));
        QVERIFY(!tree->data(tree->index(rootLeafRow, 0),
                            TreeRowModel::ExpandableRole).toBool());
        QVERIFY(tree->data(tree->index(backend.treeCurrentRow(), 0),
                           TreeRowModel::BranchContinuesRole).toBool());

        auto *columns = qobject_cast<MillerColumnModel *>(backend.millerColumns());
        QVERIFY(columns);
        QTRY_VERIFY_WITH_TIMEOUT(columns->rowCount() >= 1, 8000);
        const int currentColumn = columns->rowCount() - 1;
        QCOMPARE(columns->pathAt(currentColumn), root);
        auto *currentItems = qobject_cast<ItemModel *>(
            columns->data(columns->index(currentColumn, 0), MillerColumnModel::ItemsRole)
                .value<QObject *>());
        QVERIFY(currentItems);
        QTRY_VERIFY_WITH_TIMEOUT(currentItems->rowCount() >= 1, 8000);
        const int nestedRow = rowNamed(currentItems, QStringLiteral("nested"));
        QVERIFY(nestedRow >= 0);
        backend.selectMillerItem(currentColumn, nestedRow);
        QTRY_COMPARE_WITH_TIMEOUT(backend.currentPath(), nested, 8000);
        QTRY_VERIFY_WITH_TIMEOUT(!backend.busy(), 8000);
        QTRY_VERIFY_WITH_TIMEOUT(columns->rowCount() >= 1, 8000);
        const int nestedColumn = columns->rowCount() - 1;
        auto *nestedItems = qobject_cast<ItemModel *>(
            columns->data(columns->index(nestedColumn, 0), MillerColumnModel::ItemsRole)
                .value<QObject *>());
        QVERIFY(nestedItems);
        QTRY_VERIFY_WITH_TIMEOUT(rowNamed(nestedItems, QStringLiteral("needle.txt")) >= 0, 8000);
        QTRY_VERIFY_WITH_TIMEOUT(treeRowNamed(tree, QStringLiteral("needle.txt")) >= 0, 8000);
        const int nestedTreeRow = treeRowNamed(tree, QStringLiteral("nested"));
        const int needleTreeRow = treeRowNamed(tree, QStringLiteral("needle.txt"));
        QVERIFY(nestedTreeRow >= 0);
        const QModelIndex nestedTreeIndex = tree->index(nestedTreeRow, 0);
        const QModelIndex needleTreeIndex = tree->index(needleTreeRow, 0);
        QVERIFY(tree->data(nestedTreeIndex, TreeRowModel::ExpandedRole).toBool());
        QVERIFY(tree->data(nestedTreeIndex, TreeRowModel::BranchContinuesRole).toBool());
        QVERIFY(!tree->data(nestedTreeIndex, TreeRowModel::LastSiblingRole).toBool());
        QVERIFY(!tree->data(needleTreeIndex, TreeRowModel::ExpandableRole).toBool());
        const int nestedDepth = tree->data(nestedTreeIndex, TreeRowModel::DepthRole).toInt();
        const quint32 needleGuides = tree->data(
            needleTreeIndex, TreeRowModel::GuideMaskRole).toUInt();
        QVERIFY(nestedDepth > 0);
        QVERIFY((needleGuides & (quint32(1) << (nestedDepth - 1))) != 0);
        QVERIFY((needleGuides & (quint32(1) << nestedDepth)) == 0);
        backend.selectMillerItem(nestedColumn,
                                 rowNamed(nestedItems, QStringLiteral("needle.txt")));
        QCOMPARE(backend.selectedCount(), 1);
        QCOMPARE(backend.previewName(), QStringLiteral("needle.txt"));
        QCOMPARE(backend.metaObject()->indexOfProperty("millerPath"), -1);
        QCOMPARE(columns->roleNames().value(MillerColumnModel::ItemsRole), QByteArray("columnItems"));
    }

    void treeKeepsHiddenCurrentBranchConnectedAndShowsLeaves() {
        const QString backendPath = qEnvironmentVariable("SYNAPSE_FILES_TEST_BACKEND");
        QVERIFY2(QFileInfo(backendPath).isExecutable(), "test backend is unavailable");
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString root = temporary.path() + QStringLiteral("/files");
        const QString hidden = root + QStringLiteral("/.hidden");
        const QString current = hidden + QStringLiteral("/deep");
        QVERIFY(QDir().mkpath(current));
        QFile leaf(current + QStringLiteral("/visible-leaf.txt"));
        QVERIFY(leaf.open(QIODevice::WriteOnly));
        QCOMPARE(leaf.write("leaf\n"), qint64(5));
        leaf.close();

        FilesBackend backend(backendPath, current, false);
        QSignalSpy initial(&backend, &FilesBackend::initialLoadFinished);
        backend.start();
        QTRY_COMPARE_WITH_TIMEOUT(initial.size(), 1, 8000);
        QVERIFY(initial.first().first().toBool());
        backend.setViewMode(QStringLiteral("tree"));
        auto *tree = qobject_cast<TreeRowModel *>(backend.treeRows());
        QVERIFY(tree);
        QTRY_VERIFY_WITH_TIMEOUT(backend.treeCurrentRow() >= 0, 8000);
        QTRY_VERIFY_WITH_TIMEOUT(treeRowNamed(tree, QStringLiteral(".hidden")) >= 0, 8000);
        QTRY_VERIFY_WITH_TIMEOUT(treeRowNamed(tree, QStringLiteral("deep")) >= 0, 8000);
        QTRY_VERIFY_WITH_TIMEOUT(treeRowNamed(tree, QStringLiteral("visible-leaf.txt")) >= 0,
                                 8000);
        const int hiddenRow = treeRowNamed(tree, QStringLiteral(".hidden"));
        const int currentRow = treeRowNamed(tree, QStringLiteral("deep"));
        const int leafRow = treeRowNamed(tree, QStringLiteral("visible-leaf.txt"));
        QVERIFY(hiddenRow < currentRow && currentRow < leafRow);
        QVERIFY(tree->data(tree->index(hiddenRow, 0),
                           TreeRowModel::BranchContinuesRole).toBool());
        QVERIFY(tree->data(tree->index(currentRow, 0),
                           TreeRowModel::CurrentRole).toBool());
        QVERIFY(tree->data(tree->index(currentRow, 0),
                           TreeRowModel::BranchContinuesRole).toBool());
        QVERIFY(!tree->data(tree->index(leafRow, 0),
                            TreeRowModel::ExpandableRole).toBool());
    }

    void treeRebasesDeepAncestryWithinItsVisibleDepthBound() {
        const QString backendPath = qEnvironmentVariable("SYNAPSE_FILES_TEST_BACKEND");
        QVERIFY2(QFileInfo(backendPath).isExecutable(), "test backend is unavailable");
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        QString current = temporary.path() + QStringLiteral("/files");
        for (int level = 0; level < 16; ++level)
            current += QStringLiteral("/level-%1").arg(level, 2, 10, QLatin1Char('0'));
        QVERIFY(QDir().mkpath(current));
        QFile leaf(current + QStringLiteral("/deep-leaf.txt"));
        QVERIFY(leaf.open(QIODevice::WriteOnly));
        QCOMPARE(leaf.write("deep\n"), qint64(5));
        leaf.close();

        FilesBackend backend(backendPath, current, false);
        QSignalSpy initial(&backend, &FilesBackend::initialLoadFinished);
        backend.start();
        QTRY_COMPARE_WITH_TIMEOUT(initial.size(), 1, 8000);
        backend.setViewMode(QStringLiteral("tree"));
        auto *tree = qobject_cast<TreeRowModel *>(backend.treeRows());
        QVERIFY(tree);
        QTRY_VERIFY_WITH_TIMEOUT(backend.treeCurrentRow() >= 0, 8000);
        QTRY_VERIFY_WITH_TIMEOUT(treeRowNamed(tree, QStringLiteral("deep-leaf.txt")) >= 0,
                                 8000);
        const QModelIndex currentIndex = tree->index(backend.treeCurrentRow(), 0);
        const QModelIndex leafIndex = tree->index(
            treeRowNamed(tree, QStringLiteral("deep-leaf.txt")), 0);
        QCOMPARE(tree->data(currentIndex, TreeRowModel::DepthRole).toInt(), 3);
        QCOMPARE(tree->data(leafIndex, TreeRowModel::DepthRole).toInt(), 4);
        QVERIFY(tree->data(currentIndex, TreeRowModel::BranchContinuesRole).toBool());
        QVERIFY(!tree->data(leafIndex, TreeRowModel::ExpandableRole).toBool());
        for (int row = 0; row < tree->rowCount(); ++row)
            QVERIFY(tree->data(tree->index(row, 0), TreeRowModel::DepthRole).toInt() <= 12);
    }

    void treeRefreshPublishesOneCompleteSnapshot() {
        const QString backendPath = qEnvironmentVariable("SYNAPSE_FILES_TEST_BACKEND");
        QVERIFY2(QFileInfo(backendPath).isExecutable(), "test backend is unavailable");
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString root = temporary.path() + QStringLiteral("/files");
        const QString current = root + QStringLiteral("/alpha/child");
        QVERIFY(QDir().mkpath(current + QStringLiteral("/nested")));
        QFile leaf(current + QStringLiteral("/leaf.txt"));
        QVERIFY(leaf.open(QIODevice::WriteOnly));
        QCOMPARE(leaf.write("leaf\n"), qint64(5));
        leaf.close();

        FilesBackend backend(backendPath, current, false);
        backend.setViewMode(QStringLiteral("tree"));
        QSignalSpy projection(&backend, &FilesBackend::treeProjectionChanged);
        QSignalSpy initial(&backend, &FilesBackend::initialLoadFinished);
        backend.start();
        QTRY_COMPARE_WITH_TIMEOUT(initial.size(), 1, 8000);
        QVERIFY(initial.first().first().toBool());
        QTRY_VERIFY_WITH_TIMEOUT(!backend.busy(), 8000);
        QCOMPARE(projection.size(), 1);
        auto *tree = qobject_cast<TreeRowModel *>(backend.treeRows());
        QVERIFY(tree);
        QVERIFY(tree->rowCount() >= 4);
        QVERIFY(backend.treeCurrentRow() >= 0);
        QVERIFY(treeRowNamed(tree, QStringLiteral("leaf.txt")) >= 0);

        QSignalSpy treeResets(tree, &QAbstractItemModel::modelReset);
        QSignalSpy millerResets(backend.millerColumns(), &QAbstractItemModel::modelReset);
        projection.clear();
        backend.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(!backend.busy(), 8000);
        QCOMPARE(projection.size(), 1);
        QCOMPARE(treeResets.size(), 0);
        QCOMPARE(millerResets.size(), 0);
        QVERIFY(backend.treeCurrentRow() >= 0);
        QVERIFY(treeRowNamed(tree, QStringLiteral("leaf.txt")) >= 0);

        projection.clear();
        backend.refresh();
        backend.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(!backend.busy(), 8000);
        QCOMPARE(projection.size(), 1);
        QCOMPARE(treeResets.size(), 0);
        QCOMPARE(millerResets.size(), 0);
    }

    void treeInitialReadyIncludesStableCurrentProjection() {
        const QString backendPath = qEnvironmentVariable("SYNAPSE_FILES_TEST_BACKEND");
        QVERIFY2(QFileInfo(backendPath).isExecutable(), "test backend is unavailable");
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString current = temporary.path() + QStringLiteral("/files/alpha/child");
        QVERIFY(QDir().mkpath(current));
        QFile leaf(current + QStringLiteral("/leaf.txt"));
        QVERIFY(leaf.open(QIODevice::WriteOnly));
        QCOMPARE(leaf.write("leaf\n"), qint64(5));
        leaf.close();

        FilesBackend backend(backendPath, current, false);
        QVERIFY(backend.configureSession({current}, 0, QString(), QStringLiteral("tree")));
        auto *tree = qobject_cast<TreeRowModel *>(backend.treeRows());
        QVERIFY(tree);
        int rowsWhenReady = -1;
        int currentWhenReady = -1;
        QSignalSpy initial(&backend, &FilesBackend::initialLoadFinished);
        connect(&backend, &FilesBackend::initialLoadFinished, &backend,
                [&rowsWhenReady, &currentWhenReady, tree](bool success) {
            if (!success) return;
            rowsWhenReady = tree->rowCount();
            currentWhenReady = tree->currentRow();
        });
        backend.start();
        QTRY_COMPARE_WITH_TIMEOUT(initial.size(), 1, 8000);
        QVERIFY(initial.first().first().toBool());
        QVERIFY(rowsWhenReady > 0);
        QVERIFY(currentWhenReady >= 0);
        QVERIFY(treeRowNamed(tree, QStringLiteral("leaf.txt")) >= 0);
    }

    void treeDisclosureExpandsInPlaceWithoutNavigation() {
        const QString backendPath = qEnvironmentVariable("SYNAPSE_FILES_TEST_BACKEND");
        QVERIFY2(QFileInfo(backendPath).isExecutable(), "test backend is unavailable");
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString root = temporary.path() + QStringLiteral("/files");
        const QString current = root + QStringLiteral("/alpha/child");
        const QString sibling = root + QStringLiteral("/alpha/omega");
        QVERIFY(QDir().mkpath(current));
        QVERIFY(QDir().mkpath(sibling));
        QFile leaf(sibling + QStringLiteral("/omega.txt"));
        QVERIFY(leaf.open(QIODevice::WriteOnly));
        QCOMPARE(leaf.write("omega\n"), qint64(6));
        leaf.close();

        FilesBackend backend(backendPath, current, false);
        QVERIFY(backend.configureSession({current}, 0, QString(), QStringLiteral("tree")));
        QSignalSpy initial(&backend, &FilesBackend::initialLoadFinished);
        backend.start();
        QTRY_COMPARE_WITH_TIMEOUT(initial.size(), 1, 8000);
        QTRY_VERIFY_WITH_TIMEOUT(!backend.busy(), 8000);
        auto *tree = qobject_cast<TreeRowModel *>(backend.treeRows());
        QVERIFY(tree);
        const int siblingRow = treeRowNamed(tree, QStringLiteral("omega"));
        QVERIFY(siblingRow >= 0);
        QVERIFY(!tree->data(tree->index(siblingRow, 0),
                            TreeRowModel::ExpandedRole).toBool());
        backend.toggleTreeItem(siblingRow);
        QTRY_VERIFY_WITH_TIMEOUT(!backend.busy(), 8000);
        QCOMPARE(backend.currentPath(), current);
        QTRY_VERIFY_WITH_TIMEOUT(treeRowNamed(tree, QStringLiteral("omega.txt")) >= 0, 8000);
        const int expandedSibling = treeRowNamed(tree, QStringLiteral("omega"));
        QVERIFY(tree->data(tree->index(expandedSibling, 0),
                           TreeRowModel::ExpandedRole).toBool());
        backend.toggleTreeItem(expandedSibling);
        QVERIFY(treeRowNamed(tree, QStringLiteral("omega.txt")) < 0);
        backend.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(!backend.busy(), 8000);
        const int collapsedSibling = treeRowNamed(tree, QStringLiteral("omega"));
        QVERIFY(collapsedSibling >= 0);
        QVERIFY(!tree->data(tree->index(collapsedSibling, 0),
                            TreeRowModel::ExpandedRole).toBool());
        QVERIFY(treeRowNamed(tree, QStringLiteral("omega.txt")) < 0);
        QCOMPARE(backend.currentPath(), current);
    }

    void treeRefreshKeepsRootAndUsesIncrementalRows() {
        const QString backendPath = qEnvironmentVariable("SYNAPSE_FILES_TEST_BACKEND");
        QVERIFY2(QFileInfo(backendPath).isExecutable(), "test backend is unavailable");
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString current = temporary.path() + QStringLiteral("/files/alpha/child");
        const QString deeper = current + QStringLiteral("/deep");
        QVERIFY(QDir().mkpath(deeper));

        FilesBackend backend(backendPath, current, false);
        QVERIFY(backend.configureSession({current}, 0, QString(), QStringLiteral("tree")));
        QSignalSpy initial(&backend, &FilesBackend::initialLoadFinished);
        backend.start();
        QTRY_COMPARE_WITH_TIMEOUT(initial.size(), 1, 8000);
        QTRY_VERIFY_WITH_TIMEOUT(!backend.busy(), 8000);
        auto *tree = qobject_cast<TreeRowModel *>(backend.treeRows());
        QVERIFY(tree);
        QVERIFY(tree->rowCount() > 0);
        const QString rootBefore = tree->recordAt(0)->path;
        QSignalSpy resets(tree, &QAbstractItemModel::modelReset);
        QSignalSpy inserted(tree, &QAbstractItemModel::rowsInserted);
        QSignalSpy reveal(&backend, &FilesBackend::treeRevealRequested);

        QFile added(current + QStringLiteral("/added.txt"));
        QVERIFY(added.open(QIODevice::WriteOnly));
        QCOMPARE(added.write("added\n"), qint64(6));
        added.close();
        backend.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(!backend.busy(), 8000);
        QTRY_VERIFY_WITH_TIMEOUT(treeRowNamed(tree, QStringLiteral("added.txt")) >= 0, 8000);
        QCOMPARE(resets.size(), 0);
        QVERIFY(inserted.size() >= 1);
        QCOMPARE(reveal.size(), 0);
        QCOMPARE(tree->recordAt(0)->path, rootBefore);

        backend.goToPath(deeper);
        QTRY_COMPARE_WITH_TIMEOUT(backend.currentPath(), deeper, 8000);
        QTRY_VERIFY_WITH_TIMEOUT(!backend.busy(), 8000);
        QCOMPARE(tree->recordAt(0)->path, rootBefore);
        QCOMPARE(reveal.size(), 1);
        QCOMPARE(reveal.first().first().toInt(), backend.treeCurrentRow());
    }

    void treeFailedRefreshKeepsLastCompleteSnapshot() {
        const QString realBackend = qEnvironmentVariable("SYNAPSE_FILES_TEST_BACKEND");
        QVERIFY2(QFileInfo(realBackend).isExecutable(), "test backend is unavailable");
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString root = temporary.path() + QStringLiteral("/files");
        const QString alpha = root + QStringLiteral("/alpha");
        const QString current = alpha + QStringLiteral("/child");
        const QString failureFlag = temporary.path() + QStringLiteral("/fail-refresh");
        QVERIFY(QDir().mkpath(current + QStringLiteral("/nested")));
        QFile leaf(current + QStringLiteral("/leaf.txt"));
        QVERIFY(leaf.open(QIODevice::WriteOnly));
        QCOMPARE(leaf.write("leaf\n"), qint64(5));
        leaf.close();
        QVERIFY(!realBackend.contains(QLatin1Char('\'')));
        QVERIFY(!alpha.contains(QLatin1Char('\'')));
        QVERIFY(!failureFlag.contains(QLatin1Char('\'')));
        const QString wrapperPath = temporary.path() + QStringLiteral("/backend-wrapper");
        QFile wrapper(wrapperPath);
        QVERIFY(wrapper.open(QIODevice::WriteOnly));
        const QByteArray body = QByteArray("#!/bin/sh\nif [ \"$1\" = list ] && [ -e '")
            + failureFlag.toUtf8() + QByteArray("' ] && [ \"$2\" = '")
            + alpha.toUtf8() + QByteArray("' ]; then printf '%s\\n' '{\"invalid\":true}'; exit 0; fi\nexec '")
            + realBackend.toUtf8() + QByteArray("' \"$@\"\n");
        QCOMPARE(wrapper.write(body), qint64(body.size()));
        wrapper.close();
        QVERIFY(QFile::setPermissions(wrapperPath, QFileDevice::ReadOwner
            | QFileDevice::WriteOwner | QFileDevice::ExeOwner));

        FilesBackend backend(wrapperPath, current, false);
        backend.setViewMode(QStringLiteral("tree"));
        QSignalSpy projection(&backend, &FilesBackend::treeProjectionChanged);
        QSignalSpy initial(&backend, &FilesBackend::initialLoadFinished);
        backend.start();
        QTRY_COMPARE_WITH_TIMEOUT(initial.size(), 1, 8000);
        QVERIFY(initial.first().first().toBool());
        QTRY_VERIFY_WITH_TIMEOUT(!backend.busy(), 8000);
        auto *tree = qobject_cast<TreeRowModel *>(backend.treeRows());
        QVERIFY(tree);
        QStringList namesBefore;
        for (int row = 0; row < tree->rowCount(); ++row)
            namesBefore.append(tree->data(tree->index(row, 0),
                                          TreeRowModel::NameRole).toString());
        QVERIFY(namesBefore.contains(QStringLiteral("leaf.txt")));
        const int currentBefore = backend.treeCurrentRow();
        QVERIFY(currentBefore >= 0);

        QFile flag(failureFlag);
        QVERIFY(flag.open(QIODevice::WriteOnly));
        flag.close();
        QSignalSpy treeResets(tree, &QAbstractItemModel::modelReset);
        QSignalSpy millerResets(backend.millerColumns(), &QAbstractItemModel::modelReset);
        projection.clear();
        backend.refresh();
        QTRY_VERIFY_WITH_TIMEOUT(!backend.busy(), 8000);
        QCOMPARE(projection.size(), 0);
        QCOMPARE(treeResets.size(), 0);
        QCOMPARE(millerResets.size(), 0);
        QCOMPARE(backend.treeCurrentRow(), currentBefore);
        QStringList namesAfter;
        for (int row = 0; row < tree->rowCount(); ++row)
            namesAfter.append(tree->data(tree->index(row, 0),
                                         TreeRowModel::NameRole).toString());
        QCOMPARE(namesAfter, namesBefore);
        QCOMPARE(backend.statusMessageId(),
                 QStringLiteral("synapse.files.status.contract-error"));
    }

    void folderOccupationIsTypedBoundedAndCancellable() {
        const QString backendPath = qEnvironmentVariable("SYNAPSE_FILES_TEST_BACKEND");
        QVERIFY2(QFileInfo(backendPath).isExecutable(), "test backend is unavailable");
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString root = temporary.path() + QStringLiteral("/files");
        QVERIFY(QDir().mkpath(root + QStringLiteral("/large/nested")));
        QVERIFY(QDir().mkpath(root + QStringLiteral("/small")));
        QFile large(root + QStringLiteral("/large/nested/data.bin"));
        QVERIFY(large.open(QIODevice::WriteOnly));
        QCOMPARE(large.write(QByteArray(32768, 'a')), qint64(32768));
        large.close();
        QFile small(root + QStringLiteral("/small/data.bin"));
        QVERIFY(small.open(QIODevice::WriteOnly));
        QCOMPARE(small.write(QByteArray(4096, 'b')), qint64(4096));
        small.close();

        FilesBackend backend(backendPath, root, false);
        QSignalSpy initial(&backend, &FilesBackend::initialLoadFinished);
        backend.start();
        QTRY_COMPARE_WITH_TIMEOUT(initial.size(), 1, 8000);
        backend.setOccupationDetailsEnabled(true);
        backend.setViewMode(QStringLiteral("details"));
        QTRY_VERIFY_WITH_TIMEOUT(!backend.occupationBusy(), 8000);
        auto *occupation = qobject_cast<OccupationModel *>(backend.occupationRows());
        QVERIFY(occupation);
        QCOMPARE(occupation->rowCount(), 2);
        QVERIFY(!occupation->roleNames().values().contains(QByteArray("path")));
        QVERIFY(!backend.occupationAllocatedSize().isEmpty());
        QVERIFY(!backend.occupationLogicalSize().isEmpty());
        QVERIFY(backend.occupationScannedEntries() >= 5);
        QVERIFY(!backend.occupationPartial());
        const QModelIndex first = occupation->index(0, 0);
        const QModelIndex second = occupation->index(1, 0);
        QVERIFY(occupation->data(first, OccupationModel::AllocatedBytesRole).toLongLong()
                >= occupation->data(second, OccupationModel::AllocatedBytesRole).toLongLong());
        QVERIFY(occupation->data(first, OccupationModel::SharePermilleRole).toInt() > 0);
        QCOMPARE(backend.metaObject()->indexOfProperty("occupationPath"), -1);
        auto *details = qobject_cast<ItemModel *>(backend.items());
        QVERIFY(details);
        const int largeRow = rowNamed(details, QStringLiteral("large"));
        QVERIFY(largeRow >= 0);
        const QModelIndex largeIndex = details->index(largeRow, 0);
        QVERIFY(details->data(largeIndex, ItemModel::OccupationReadyRole).toBool());
        QVERIFY(!details->data(largeIndex, ItemModel::OccupationAllocatedSizeRole)
                     .toString().isEmpty());
        QVERIFY(details->data(largeIndex, ItemModel::OccupationSharePermilleRole).toInt() > 0);
        QVERIFY(!details->roleNames().values().contains(QByteArray("path")));

        const QString scriptPath = temporary.path() + QStringLiteral("/slow-backend.py");
        QFile script(scriptPath);
        QVERIFY(script.open(QIODevice::WriteOnly));
        const QByteArray body = QByteArray(
            "#!/usr/bin/python3\nimport json,sys,time\n"
            "cmd=sys.argv[1]\n"
            "if cmd=='places': print(json.dumps({'schema':'synapse.files.places/v1','items':[]}))\n"
            "elif cmd=='list': print(json.dumps({'schema':'synapse.files.list/v1','path':sys.argv[2],"
            "'returnedCount':0,'truncated':False,'items':[]}))\n"
            "elif cmd=='occupation': time.sleep(10)\n");
        QCOMPARE(script.write(body), qint64(body.size()));
        script.close();
        QVERIFY(QFile::setPermissions(scriptPath, QFileDevice::ReadOwner | QFileDevice::WriteOwner
            | QFileDevice::ExeOwner));
        FilesBackend slow(scriptPath, root, false);
        QSignalSpy slowInitial(&slow, &FilesBackend::initialLoadFinished);
        slow.setOccupationDetailsEnabled(true);
        slow.start();
        QTRY_COMPARE_WITH_TIMEOUT(slowInitial.size(), 1, 5000);
        slow.setViewMode(QStringLiteral("details"));
        QTRY_VERIFY_WITH_TIMEOUT(slow.occupationBusy(), 1000);
        slow.setViewMode(QStringLiteral("list"));
        QTRY_VERIFY_WITH_TIMEOUT(!slow.occupationBusy(), 1000);
        QCOMPARE(slow.viewMode(), QStringLiteral("list"));

        const QString hostilePath = temporary.path() + QStringLiteral("/hostile-backend.py");
        QFile hostile(hostilePath);
        QVERIFY(hostile.open(QIODevice::WriteOnly));
        const QByteArray hostileBody = QByteArray(
            "#!/usr/bin/python3\nimport json,sys\ncmd=sys.argv[1];root=sys.argv[2] if len(sys.argv)>2 else ''\n"
            "if cmd=='places': print(json.dumps({'schema':'synapse.files.places/v1','items':[]}))\n"
            "elif cmd=='list': print(json.dumps({'schema':'synapse.files.list/v1','path':root,'returnedCount':0,'truncated':False,'items':[]}))\n"
            "elif cmd=='occupation': print(json.dumps({'schema':'synapse.files.occupation/v1','root':root,'returnedCount':1,'scannedEntries':1,'logicalBytes':1,'logicalSize':'1 B','allocatedBytes':1,'allocatedSize':'1 B','fileCount':1,'directoryCount':0,'otherCount':0,'unreadableCount':0,'skippedMounts':0,'entryLimitHit':False,'resultLimitHit':False,'depthLimitHit':False,'deadlineHit':False,'overflowHit':False,'items':[{'name':'escape','path':'/etc/passwd','kind':'file','logicalBytes':1,'logicalSize':'1 B','allocatedBytes':1,'allocatedSize':'1 B','fileCount':1,'directoryCount':0,'otherCount':0,'unreadableCount':0,'navigable':False,'complete':True}]}))\n");
        QCOMPARE(hostile.write(hostileBody), qint64(hostileBody.size()));
        hostile.close();
        QVERIFY(QFile::setPermissions(hostilePath, QFileDevice::ReadOwner | QFileDevice::WriteOwner
            | QFileDevice::ExeOwner));
        FilesBackend rejected(hostilePath, root, false);
        QSignalSpy rejectedInitial(&rejected, &FilesBackend::initialLoadFinished);
        rejected.setOccupationDetailsEnabled(true);
        rejected.start();
        QTRY_COMPARE_WITH_TIMEOUT(rejectedInitial.size(), 1, 5000);
        rejected.setViewMode(QStringLiteral("details"));
        QTRY_VERIFY_WITH_TIMEOUT(!rejected.occupationBusy(), 5000);
        QCOMPARE(rejected.occupationRows()->rowCount(), 0);
        QCOMPARE(rejected.statusMessageId(),
                 QStringLiteral("synapse.files.status.occupation-failed"));
    }

    void directoryInspectorAndWatcherStayBounded() {
        const QString backendPath = qEnvironmentVariable("SYNAPSE_FILES_TEST_BACKEND");
        QVERIFY2(QFileInfo(backendPath).isExecutable(), "test backend is unavailable");
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString root = temporary.path() + QStringLiteral("/files");
        const QString folder = root + QStringLiteral("/folder");
        QVERIFY(QDir().mkpath(folder + QStringLiteral("/child")));
        QFile item(folder + QStringLiteral("/item.txt"));
        QVERIFY(item.open(QIODevice::WriteOnly));
        QCOMPARE(item.write("1234"), qint64(4));
        item.close();

        FilesBackend backend(backendPath, root, false);
        QSignalSpy initial(&backend, &FilesBackend::initialLoadFinished);
        backend.start();
        QTRY_COMPARE_WITH_TIMEOUT(initial.size(), 1, 8000);
        auto *items = qobject_cast<ItemModel *>(backend.items());
        QVERIFY(items);
        const int folderRow = rowNamed(items, QStringLiteral("folder"));
        QVERIFY(folderRow >= 0);
        backend.selectItem(folderRow, false);
        QTRY_COMPARE_WITH_TIMEOUT(backend.previewChildCount(), 2, 8000);
        QCOMPARE(backend.previewFileCount(), 1);
        QCOMPARE(backend.previewDirectoryCount(), 1);
        QCOMPARE(backend.previewTotalFileSize(), QStringLiteral("4 B"));
        QVERIFY(!backend.previewSummaryTruncated());
        QCOMPARE(backend.metaObject()->indexOfProperty("previewPath"), -1);

        QFile watched(root + QStringLiteral("/watcher.txt"));
        QVERIFY(watched.open(QIODevice::WriteOnly));
        QCOMPARE(watched.write("watch\n"), qint64(6));
        watched.close();
        QTRY_VERIFY_WITH_TIMEOUT(rowNamed(items, QStringLiteral("watcher.txt")) >= 0, 8000);
        QVERIFY(QFile::remove(root + QStringLiteral("/watcher.txt")));
        QTRY_VERIFY_WITH_TIMEOUT(rowNamed(items, QStringLiteral("watcher.txt")) < 0, 8000);
    }

    void workspaceStatePersistsQuickAccessRecentsAndClosedTabs() {
        const QString backendPath = qEnvironmentVariable("SYNAPSE_FILES_TEST_BACKEND");
        QVERIFY2(QFileInfo(backendPath).isExecutable(), "test backend is unavailable");
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString root = temporary.path() + QStringLiteral("/files");
        const QString nested = root + QStringLiteral("/nested");
        QVERIFY(QDir().mkpath(nested));
        const QString layout = temporary.path() + QStringLiteral("/config/layout-v1.json");
        {
            FilesWorkspace workspace(backendPath, root, false, layout);
            QSignalSpy initial(&workspace, &FilesWorkspace::initialLoadFinished);
            workspace.start();
            QTRY_COMPARE_WITH_TIMEOUT(initial.size(), 1, 8000);
            auto *pane = qobject_cast<FilesBackend *>(workspace.primaryPane());
            QVERIFY(pane);
            auto *items = qobject_cast<ItemModel *>(pane->items());
            QVERIFY(items);
            const int nestedRow = rowNamed(items, QStringLiteral("nested"));
            QVERIFY(nestedRow >= 0);
            pane->activateItem(nestedRow);
            QTRY_COMPARE_WITH_TIMEOUT(pane->currentPath(), nested, 8000);
            QVERIFY(workspace.addActiveToQuickAccess(0));
            QVERIFY(workspace.addActiveToNewQuickAccessGroup(QStringLiteral("Work")));
            QCOMPARE(workspace.quickAccess()->rowCount(), 2);
            QVERIFY(workspace.recentLocations()->rowCount() >= 1);
            workspace.addTab();
            QCOMPARE(workspace.tabCount(), 2);
            workspace.closeActiveTab();
            QVERIFY(workspace.canReopenClosedTab());
            QVERIFY(workspace.detailColumnVisible(QStringLiteral("name")));
            QVERIFY(!workspace.setDetailColumnVisible(QStringLiteral("name"), false));
            QVERIFY(!workspace.setDetailColumnVisible(QStringLiteral("unknown"), true));
            QVERIFY(workspace.setDetailColumnVisible(QStringLiteral("allocated"), false));
            QVERIFY(workspace.setDetailColumnVisible(QStringLiteral("permissions"), true));
            QVERIFY(workspace.setDetailColumnVisible(QStringLiteral("occupation"), true));
            QVERIFY(workspace.setDetailColumnVisible(QStringLiteral("contents"), true));
        }
        const QString statePath = temporary.path()
            + QStringLiteral("/config/workspace-state-v1.json");
        QVERIFY(QFileInfo::exists(statePath));
        const QFileDevice::Permissions sharedPermissions = QFileDevice::ReadGroup
            | QFileDevice::WriteGroup | QFileDevice::ExeGroup | QFileDevice::ReadOther
            | QFileDevice::WriteOther | QFileDevice::ExeOther;
        QVERIFY((QFileInfo(statePath).permissions() & sharedPermissions) == 0);
        QFile state(statePath);
        QVERIFY(state.open(QIODevice::ReadOnly));
        const QJsonDocument document = QJsonDocument::fromJson(state.readAll());
        QVERIFY(document.isObject());
        QCOMPARE(document.object().value(QStringLiteral("schema")).toString(),
                 QStringLiteral("synapse.files.workspace-state/v1"));
        const QJsonArray savedColumns =
            document.object().value(QStringLiteral("detailColumns")).toArray();
        QCOMPARE(savedColumns.size(), 7);
        QCOMPARE(savedColumns.first().toString(), QStringLiteral("name"));
        QCOMPARE(savedColumns.last().toString(), QStringLiteral("contents"));

        FilesWorkspace restored(backendPath, root, false, layout);
        QCOMPARE(restored.quickAccess()->rowCount(), 2);
        auto *quickModel = qobject_cast<QuickAccessModel *>(restored.quickAccess());
        QVERIFY(quickModel);
        QCOMPARE(quickModel->roleNames().size(), 3);
        QVERIFY(!quickModel->roleNames().values().contains(QByteArray("path")));
        QVERIFY(restored.recentLocations()->rowCount() >= 1);
        QVERIFY(restored.canReopenClosedTab());
        QVERIFY(restored.detailColumnVisible(QStringLiteral("permissions")));
        QVERIFY(restored.detailColumnVisible(QStringLiteral("occupation")));
        QVERIFY(restored.detailColumnVisible(QStringLiteral("contents")));
        QVERIFY(!restored.detailColumnVisible(QStringLiteral("allocated")));
        restored.start();
        restored.reopenClosedTab();
        QCOMPARE(restored.tabCount(), 2);
        QVERIFY(!restored.canReopenClosedTab());

        const QString linkedConfig = temporary.path() + QStringLiteral("/linked-config");
        QVERIFY(QDir().mkpath(linkedConfig));
        const QString sentinelPath = temporary.path() + QStringLiteral("/state-sentinel");
        QFile sentinel(sentinelPath);
        QVERIFY(sentinel.open(QIODevice::WriteOnly));
        QCOMPARE(sentinel.write("sentinel\n"), qint64(9));
        sentinel.close();
        QVERIFY(QFile::link(sentinelPath,
                            linkedConfig + QStringLiteral("/workspace-state-v1.json")));
        {
            FilesWorkspace linked(backendPath, root, false,
                                  linkedConfig + QStringLiteral("/layout-v1.json"));
            QCOMPARE(linked.quickAccessGroups(), QStringList{QStringLiteral("favorites")});
        }
        QVERIFY(sentinel.open(QIODevice::ReadOnly));
        QCOMPARE(sentinel.readAll(), QByteArray("sentinel\n"));

        const QString invalidConfig = temporary.path() + QStringLiteral("/invalid-columns");
        QVERIFY(QDir().mkpath(invalidConfig));
        QFile invalidState(invalidConfig + QStringLiteral("/workspace-state-v1.json"));
        QVERIFY(invalidState.open(QIODevice::WriteOnly));
        const QByteArray invalidBody =
            "{\"schema\":\"synapse.files.workspace-state/v1\","
            "\"quickAccess\":[{\"name\":\"favorites\",\"paths\":[]}],"
            "\"recents\":[],\"closedTabs\":[],"
            "\"detailColumns\":[\"name\",\"unknown\"]}";
        QCOMPARE(invalidState.write(invalidBody), qint64(invalidBody.size()));
        invalidState.close();
        FilesWorkspace invalidColumns(backendPath, root, false,
            invalidConfig + QStringLiteral("/layout-v1.json"));
        QCOMPARE(invalidColumns.detailColumns(),
                 QStringList({QStringLiteral("name"), QStringLiteral("type"),
                              QStringLiteral("logical-size"), QStringLiteral("allocated"),
                              QStringLiteral("modified")}));

        const QString invalidShortcutsConfig = temporary.path()
            + QStringLiteral("/invalid-shortcuts");
        QVERIFY(QDir().mkpath(invalidShortcutsConfig));
        QFile invalidShortcutsState(invalidShortcutsConfig
            + QStringLiteral("/workspace-state-v1.json"));
        QVERIFY(invalidShortcutsState.open(QIODevice::WriteOnly));
        const QByteArray invalidShortcutsBody =
            "{\"schema\":\"synapse.files.workspace-state/v1\","
            "\"quickAccess\":[{\"name\":\"favorites\",\"paths\":[]}],"
            "\"recents\":[],\"closedTabs\":[],\"detailColumns\":[\"name\"],"
            "\"shortcutChoices\":{\"refresh\":\"alternate\","
            "\"rename\":\"alternate\"}}";
        QCOMPARE(invalidShortcutsState.write(invalidShortcutsBody),
                 qint64(invalidShortcutsBody.size()));
        invalidShortcutsState.close();
        FilesWorkspace invalidShortcuts(backendPath, root, false,
            invalidShortcutsConfig + QStringLiteral("/layout-v1.json"));
        QCOMPARE(invalidShortcuts.shortcutFor(QStringLiteral("refresh")),
                 QStringLiteral("F5"));
        QCOMPARE(invalidShortcuts.shortcutFor(QStringLiteral("rename")),
                 QStringLiteral("F2"));
    }

    void readOnlyPaneRejectsMutations() {
        const QString backendPath = qEnvironmentVariable("SYNAPSE_FILES_TEST_BACKEND");
        QVERIFY2(QFileInfo(backendPath).isExecutable(), "test backend is unavailable");
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString root = temporary.path() + QStringLiteral("/files");
        QVERIFY(QDir().mkpath(root));
        QFile protectedFile(root + QStringLiteral("/protected.txt"));
        QVERIFY(protectedFile.open(QIODevice::WriteOnly));
        QCOMPARE(protectedFile.write("keep\n"), qint64(5));
        protectedFile.close();

        FilesBackend backend(backendPath, root, false, nullptr, true);
        QVERIFY(backend.readOnly());
        QVERIFY(backend.configureSession({root}, 0, QString(), QStringLiteral("grid")));
        QSignalSpy initial(&backend, &FilesBackend::initialLoadFinished);
        backend.start();
        QTRY_COMPARE_WITH_TIMEOUT(initial.size(), 1, 8000);
        QVERIFY(initial.first().first().toBool());
        auto *model = qobject_cast<ItemModel *>(backend.items());
        QVERIFY(model);
        QCOMPARE(model->rowCount(), 1);
        backend.selectItem(0, false);
        backend.requestTrash();
        QCOMPARE(backend.statusMessageId(), QStringLiteral("synapse.files.status.invalid-operation"));
        QVERIFY(!backend.planVisible());
        QVERIFY(QFileInfo::exists(root + QStringLiteral("/protected.txt")));
        backend.requestCreateFolder(QStringLiteral("blocked"));
        QVERIFY(!QFileInfo::exists(root + QStringLiteral("/blocked")));
        backend.requestBatchRename(QStringLiteral("prefix"), QStringLiteral("new-"),
                                   QString(), QString());
        QVERIFY(!backend.batchRenameVisible());
        QCOMPARE(backend.statusMessageId(), QStringLiteral("synapse.files.status.invalid-operation"));
        QTRY_VERIFY_WITH_TIMEOUT(!backend.busy(), 8000);
    }

    void workspaceTabsPanesAndSavedLayoutAreBounded() {
        const QString backendPath = qEnvironmentVariable("SYNAPSE_FILES_TEST_BACKEND");
        QVERIFY2(QFileInfo(backendPath).isExecutable(), "test backend is unavailable");
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString root = temporary.path() + QStringLiteral("/files");
        const QString nested = root + QStringLiteral("/nested");
        QVERIFY(QDir().mkpath(nested));
        QFile item(nested + QStringLiteral("/needle.txt"));
        QVERIFY(item.open(QIODevice::WriteOnly));
        QCOMPARE(item.write("value\n"), qint64(6));
        item.close();
        const QString layout = temporary.path() + QStringLiteral("/config/layout-v1.json");

        FilesWorkspace workspace(backendPath, root, false, layout);
        QCOMPARE(workspace.tabCount(), 1);
        QVERIFY(!workspace.split());
        QVERIFY(!workspace.layoutLoaded());
        QVERIFY(!workspace.startupFinished());
        QSignalSpy startup(&workspace, &FilesWorkspace::startupFinishedChanged);
        QSignalSpy initial(&workspace, &FilesWorkspace::initialLoadFinished);
        workspace.start();
        QTRY_COMPARE_WITH_TIMEOUT(initial.size(), 1, 8000);
        QVERIFY(initial.first().first().toBool());
        QVERIFY(workspace.startupFinished());
        QCOMPARE(startup.size(), 1);
        auto *primary = qobject_cast<FilesBackend *>(workspace.primaryPane());
        QVERIFY(primary && !primary->readOnly());
        auto *primaryModel = qobject_cast<ItemModel *>(primary->items());
        QVERIFY(primaryModel);
        const int nestedRow = rowNamed(primaryModel, QStringLiteral("nested"));
        QVERIFY(nestedRow >= 0);
        primary->activateItem(nestedRow);
        QTRY_COMPARE_WITH_TIMEOUT(primary->currentPath(), nested, 8000);
        primary->setSearchQuery(QStringLiteral("needle"));
        primary->setViewMode(QStringLiteral("list"));

        workspace.toggleSplit();
        QVERIFY(workspace.split());
        auto *secondary = qobject_cast<FilesBackend *>(workspace.secondaryPane());
        QVERIFY(secondary && !secondary->readOnly());
        QTRY_COMPARE_WITH_TIMEOUT(secondary->currentPath(), nested, 8000);
        secondary->goBack();
        QVERIFY(!secondary->canGoBack());
        QCOMPARE(primary->currentPath(), nested);
        QCOMPARE(primary->searchQuery(), QStringLiteral("needle"));
        QCOMPARE(primary->viewMode(), QStringLiteral("list"));
        QVERIFY(workspace.saveLayout());
        QCOMPARE(workspace.layoutStatusMessageId(),
                 QStringLiteral("synapse.files.workspace.layout-saved"));
        QFile saved(layout);
        QVERIFY(saved.open(QIODevice::ReadOnly));
        const QJsonDocument savedDocument = QJsonDocument::fromJson(saved.readAll());
        QVERIFY(savedDocument.isObject());
        QCOMPARE(savedDocument.object().value(QStringLiteral("schema")).toString(),
                 QStringLiteral("synapse.files.layout/v1"));
        const QFileDevice::Permissions sharedPermissions = QFileDevice::ReadGroup
            | QFileDevice::WriteGroup | QFileDevice::ExeGroup | QFileDevice::ReadOther
            | QFileDevice::WriteOther | QFileDevice::ExeOther;
        QVERIFY((QFileInfo(layout).permissions() & sharedPermissions) == 0);

        FilesWorkspace restored(backendPath, root, false, layout);
        QVERIFY(restored.layoutLoaded());
        QCOMPARE(restored.tabCount(), 1);
        QVERIFY(restored.split());
        QSignalSpy restoredInitial(&restored, &FilesWorkspace::initialLoadFinished);
        restored.start();
        QTRY_COMPARE_WITH_TIMEOUT(restoredInitial.size(), 1, 8000);
        QVERIFY(restoredInitial.first().first().toBool());
        auto *restoredPrimary = qobject_cast<FilesBackend *>(restored.primaryPane());
        QVERIFY(restoredPrimary);
        QTRY_COMPARE_WITH_TIMEOUT(restoredPrimary->currentPath(), nested, 8000);
        QCOMPARE(restoredPrimary->searchQuery(), QStringLiteral("needle"));
        QCOMPARE(restoredPrimary->viewMode(), QStringLiteral("list"));
        for (int index = 0; index < 5; ++index) restored.addTab();
        QCOMPARE(restored.tabCount(), 4);
        restored.moveTab(restored.activeTab(), 0);
        QCOMPARE(restored.activeTab(), 0);
        restored.closeActiveTab();
        QCOMPARE(restored.tabCount(), 3);

        QFile invalid(layout);
        QVERIFY(invalid.open(QIODevice::WriteOnly | QIODevice::Truncate));
        const QByteArray invalidLayout =
            "{\"schema\":\"synapse.files.layout/v2\",\"activeTab\":0,\"tabs\":[]}";
        QCOMPARE(invalid.write(invalidLayout), qint64(invalidLayout.size()));
        invalid.close();
        FilesWorkspace rejected(backendPath, root, false, layout);
        QVERIFY(!rejected.layoutLoaded());
        QCOMPARE(rejected.tabCount(), 1);
        QCOMPARE(rejected.layoutStatusMessageId(),
                 QStringLiteral("synapse.files.workspace.layout-invalid"));

        const QString targetPath = temporary.path() + QStringLiteral("/layout-target");
        QFile target(targetPath);
        QVERIFY(target.open(QIODevice::WriteOnly));
        QCOMPARE(target.write("sentinel\n"), qint64(9));
        target.close();
        const QString linkedPath = temporary.path() + QStringLiteral("/layout-link.json");
        QVERIFY(QFile::link(targetPath, linkedPath));
        FilesWorkspace linked(backendPath, root, false, linkedPath);
        QCOMPARE(linked.layoutStatusMessageId(),
                 QStringLiteral("synapse.files.workspace.layout-invalid"));
        QSignalSpy linkedInitial(&linked, &FilesWorkspace::initialLoadFinished);
        linked.start();
        QTRY_COMPARE_WITH_TIMEOUT(linkedInitial.size(), 1, 8000);
        QVERIFY(!linked.saveLayout());
        QCOMPARE(linked.layoutStatusMessageId(),
                 QStringLiteral("synapse.files.workspace.layout-unavailable"));
        QVERIFY(target.open(QIODevice::ReadOnly));
        QCOMPARE(target.readAll(), QByteArray("sentinel\n"));
    }

    void workspaceClipboardAndPlansStayHostOwnedAcrossPanes() {
        const QString backendPath = qEnvironmentVariable("SYNAPSE_FILES_TEST_BACKEND");
        QVERIFY2(QFileInfo(backendPath).isExecutable(), "test backend is unavailable");
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString root = temporary.path() + QStringLiteral("/files");
        const QString destination = root + QStringLiteral("/destination");
        QVERIFY(QDir().mkpath(destination));
        const QString sourcePath = root + QStringLiteral("/source.txt");
        QFile source(sourcePath);
        QVERIFY(source.open(QIODevice::WriteOnly));
        QCOMPARE(source.write("bounded\n"), qint64(8));
        source.close();
        const QString layout = temporary.path() + QStringLiteral("/config/layout-v1.json");

        FilesWorkspace workspace(backendPath, root, false, layout);
        QSignalSpy initial(&workspace, &FilesWorkspace::initialLoadFinished);
        workspace.start();
        QTRY_COMPARE_WITH_TIMEOUT(initial.size(), 1, 8000);
        QVERIFY(initial.first().first().toBool());
        auto *primary = qobject_cast<FilesBackend *>(workspace.primaryPane());
        QVERIFY(primary && !primary->readOnly());
        auto *primaryModel = qobject_cast<ItemModel *>(primary->items());
        QVERIFY(primaryModel);
        const int sourceRow = rowNamed(primaryModel, QStringLiteral("source.txt"));
        QVERIFY(sourceRow >= 0);
        primary->selectItem(sourceRow, false);
        primary->copySelected();
        QVERIFY(primary->canPaste());
        QCOMPARE(primary->metaObject()->indexOfProperty("clipboardPaths"), -1);

        workspace.toggleSplit();
        auto *secondary = qobject_cast<FilesBackend *>(workspace.secondaryPane());
        QVERIFY(secondary && !secondary->readOnly());
        QTRY_COMPARE_WITH_TIMEOUT(secondary->currentPath(), root, 8000);
        QVERIFY(secondary->canPaste());
        auto *secondaryModel = qobject_cast<ItemModel *>(secondary->items());
        QVERIFY(secondaryModel);
        const int destinationRow = rowNamed(secondaryModel, QStringLiteral("destination"));
        QVERIFY(destinationRow >= 0);
        secondary->activateItem(destinationRow);
        QTRY_COMPARE_WITH_TIMEOUT(secondary->currentPath(), destination, 8000);

        workspace.activatePane(1);
        QCOMPARE(workspace.activePane(), static_cast<QObject *>(secondary));
        secondary->pasteClipboard();
        QTRY_VERIFY_WITH_TIMEOUT(secondary->planVisible(), 8000);
        QVERIFY(workspace.operationLocked());
        QCOMPARE(workspace.actionPane(), static_cast<QObject *>(secondary));
        const int tabCount = workspace.tabCount();
        workspace.addTab();
        QCOMPARE(workspace.tabCount(), tabCount);
        secondary->applyPendingPlan(QString());
        QTRY_VERIFY_WITH_TIMEOUT(!secondary->planVisible(), 15000);
        QTRY_VERIFY_WITH_TIMEOUT(!workspace.operationLocked(), 5000);
        QVERIFY(QFileInfo::exists(destination + QStringLiteral("/source.txt")));
        QVERIFY(QFileInfo::exists(sourcePath));
    }

    void internalDragUsesOnlyAnOpaqueHostToken() {
        const QString backendPath = qEnvironmentVariable("SYNAPSE_FILES_TEST_BACKEND");
        QVERIFY2(QFileInfo(backendPath).isExecutable(), "test backend is unavailable");
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString root = temporary.path() + QStringLiteral("/files");
        const QString destination = root + QStringLiteral("/destination");
        QVERIFY(QDir().mkpath(destination));
        const QString sourcePath = root + QStringLiteral("/drag.txt");
        QFile source(sourcePath);
        QVERIFY(source.open(QIODevice::WriteOnly));
        QCOMPARE(source.write("drag\n"), qint64(5));
        source.close();

        FilesWorkspace workspace(backendPath, root, false,
                                 temporary.path() + QStringLiteral("/layout.json"));
        QSignalSpy initial(&workspace, &FilesWorkspace::initialLoadFinished);
        workspace.start();
        QTRY_COMPARE_WITH_TIMEOUT(initial.size(), 1, 8000);
        auto *primary = qobject_cast<FilesBackend *>(workspace.primaryPane());
        QVERIFY(primary);
        auto *primaryItems = qobject_cast<ItemModel *>(primary->items());
        QVERIFY(primaryItems);
        const int sourceRow = rowNamed(primaryItems, QStringLiteral("drag.txt"));
        QVERIFY(sourceRow >= 0);
        primary->selectItem(sourceRow, false);
        workspace.toggleSplit();
        auto *secondary = qobject_cast<FilesBackend *>(workspace.secondaryPane());
        QVERIFY(secondary);
        QTRY_COMPARE_WITH_TIMEOUT(secondary->currentPath(), root, 8000);
        auto *secondaryItems = qobject_cast<ItemModel *>(secondary->items());
        QVERIFY(secondaryItems);
        const int destinationRow = rowNamed(secondaryItems, QStringLiteral("destination"));
        QVERIFY(destinationRow >= 0);
        secondary->activateItem(destinationRow);
        QTRY_COMPARE_WITH_TIMEOUT(secondary->currentPath(), destination, 8000);

        const QString token = workspace.beginInternalDrag(0);
        QVERIFY(!token.isEmpty());
        QCOMPARE(token.size(), 36);
        QVERIFY(!token.contains(QLatin1Char('/')));
        QVERIFY(!token.contains(QStringLiteral("drag.txt")));
        QVERIFY(!workspace.dropInternalDrag(QStringLiteral("invalid"), 1, false));
        QVERIFY(workspace.dropInternalDrag(token, 1, false));
        QTRY_VERIFY_WITH_TIMEOUT(secondary->planVisible(), 8000);
        secondary->applyPendingPlan(QString());
        QTRY_VERIFY_WITH_TIMEOUT(!secondary->planVisible(), 15000);
        QVERIFY(QFileInfo::exists(destination + QStringLiteral("/drag.txt")));
        QVERIFY(QFileInfo::exists(sourcePath));
        QVERIFY(!workspace.dropInternalDrag(token, 1, false));
    }

    void hostileWorkspaceLayoutsFailClosed() {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString layout = temporary.path() + QStringLiteral("/layout.json");
        auto writeLayout = [&layout](const QByteArray &content) {
            QFile file(layout);
            if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
            const bool complete = file.write(content) == content.size();
            file.close();
            return complete;
        };
        const auto onePane = [](const QString &path, const QString &filter = QString()) {
            QJsonObject pane;
            pane.insert(QStringLiteral("path"), path);
            pane.insert(QStringLiteral("history"), QJsonArray{path});
            pane.insert(QStringLiteral("historyIndex"), 0);
            pane.insert(QStringLiteral("filter"), filter);
            pane.insert(QStringLiteral("hidden"), false);
            pane.insert(QStringLiteral("view"), QStringLiteral("grid"));
            QJsonObject tab;
            tab.insert(QStringLiteral("panes"), QJsonArray{pane});
            return tab;
        };
        auto documentFor = [](const QJsonArray &tabs) {
            QJsonObject root;
            root.insert(QStringLiteral("schema"), QStringLiteral("synapse.files.layout/v1"));
            root.insert(QStringLiteral("activeTab"), 0);
            root.insert(QStringLiteral("tabs"), tabs);
            return QJsonDocument(root).toJson(QJsonDocument::Compact);
        };

        QJsonArray excessiveTabs;
        for (int index = 0; index < 5; ++index) excessiveTabs.append(onePane(QStringLiteral("/")));
        QVERIFY(writeLayout(documentFor(excessiveTabs)));
        FilesWorkspace tabsRejected(QStringLiteral("/bin/true"), QStringLiteral("/"), false, layout);
        QVERIFY(!tabsRejected.layoutLoaded());
        QCOMPARE(tabsRejected.layoutStatusMessageId(),
                 QStringLiteral("synapse.files.workspace.layout-invalid"));

        QVERIFY(writeLayout(documentFor(QJsonArray{onePane(QStringLiteral("/tmp/../etc"))})));
        FilesWorkspace traversalRejected(QStringLiteral("/bin/true"), QStringLiteral("/"), false,
                                         layout);
        QVERIFY(!traversalRejected.layoutLoaded());

        QVERIFY(writeLayout(documentFor(QJsonArray{onePane(QStringLiteral("/"),
                                                          QString(256, QLatin1Char('x')))})));
        FilesWorkspace filterRejected(QStringLiteral("/bin/true"), QStringLiteral("/"), false,
                                      layout);
        QVERIFY(!filterRejected.layoutLoaded());

        QJsonObject invalidPresentationPane = onePane(QStringLiteral("/"))
            .value(QStringLiteral("panes")).toArray().first().toObject();
        invalidPresentationPane.insert(QStringLiteral("group"), QStringLiteral("arbitrary"));
        invalidPresentationPane.insert(QStringLiteral("density"), QStringLiteral("tiny"));
        invalidPresentationPane.insert(QStringLiteral("thumbnail"), 79);
        QJsonObject invalidPresentationTab;
        invalidPresentationTab.insert(QStringLiteral("panes"),
                                      QJsonArray{invalidPresentationPane});
        QVERIFY(writeLayout(documentFor(QJsonArray{invalidPresentationTab})));
        FilesWorkspace presentationRejected(QStringLiteral("/bin/true"),
            QStringLiteral("/"), false, layout);
        QVERIFY(!presentationRejected.layoutLoaded());

        QVERIFY(writeLayout(QByteArray(256 * 1024 + 1, 'x')));
        FilesWorkspace sizeRejected(QStringLiteral("/bin/true"), QStringLiteral("/"), false,
                                    layout);
        QVERIFY(!sizeRejected.layoutLoaded());
        QCOMPARE(sizeRejected.tabCount(), 1);
    }

    void viewPresentationOptionsAreBoundedGroupedAndPersistent() {
        const QString backendPath = qEnvironmentVariable("SYNAPSE_FILES_TEST_BACKEND");
        QVERIFY2(QFileInfo(backendPath).isExecutable(), "test backend is unavailable");
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString root = temporary.path() + QStringLiteral("/files");
        QVERIFY(QDir().mkpath(root + QStringLiteral("/folder")));
        QFile image(root + QStringLiteral("/photo.png"));
        QVERIFY(image.open(QIODevice::WriteOnly));
        QCOMPARE(image.write("image\n"), qint64(6));
        image.close();
        QFile text(root + QStringLiteral("/note.txt"));
        QVERIFY(text.open(QIODevice::WriteOnly));
        QCOMPARE(text.write("text\n"), qint64(5));
        text.close();
        const QString layout = temporary.path() + QStringLiteral("/config/layout-v1.json");

        {
            FilesWorkspace workspace(backendPath, root, false, layout);
            QSignalSpy initial(&workspace, &FilesWorkspace::initialLoadFinished);
            workspace.start();
            QTRY_COMPARE_WITH_TIMEOUT(initial.size(), 1, 8000);
            auto *pane = qobject_cast<FilesBackend *>(workspace.primaryPane());
            QVERIFY(pane);
            QCOMPARE(pane->groupMode(), QStringLiteral("none"));
            QCOMPARE(pane->densityMode(), QStringLiteral("comfortable"));
            QCOMPARE(pane->thumbnailSize(), 64);
            pane->setGroupMode(QStringLiteral("kind"));
            pane->setDensityMode(QStringLiteral("compact"));
            pane->setThumbnailSize(80);
            QCOMPARE(pane->groupMode(), QStringLiteral("kind"));
            QCOMPARE(pane->densityMode(), QStringLiteral("compact"));
            QCOMPARE(pane->thumbnailSize(), 80);
            pane->setGroupMode(QStringLiteral("hostile"));
            pane->setDensityMode(QStringLiteral("tiny"));
            pane->setThumbnailSize(79);
            QCOMPARE(pane->groupMode(), QStringLiteral("kind"));
            QCOMPARE(pane->densityMode(), QStringLiteral("compact"));
            QCOMPARE(pane->thumbnailSize(), 80);
            auto *items = qobject_cast<ItemModel *>(pane->items());
            QVERIFY(items);
            QCOMPARE(items->roleNames().value(ItemModel::GroupIdRole), QByteArray("groupId"));
            QCOMPARE(items->roleNames().value(ItemModel::GroupStartRole), QByteArray("groupStart"));
            QVERIFY(items->rowCount() >= 3);
            QVERIFY(items->data(items->index(0, 0), ItemModel::GroupStartRole).toBool());
            QVERIFY(!items->data(items->index(0, 0), ItemModel::GroupIdRole).toString().isEmpty());
            QVERIFY(workspace.saveLayout());
        }

        FilesWorkspace restored(backendPath, root, false, layout);
        QSignalSpy restoredInitial(&restored, &FilesWorkspace::initialLoadFinished);
        restored.start();
        QTRY_COMPARE_WITH_TIMEOUT(restoredInitial.size(), 1, 8000);
        auto *restoredPane = qobject_cast<FilesBackend *>(restored.primaryPane());
        QVERIFY(restoredPane);
        QCOMPARE(restoredPane->groupMode(), QStringLiteral("kind"));
        QCOMPARE(restoredPane->densityMode(), QStringLiteral("compact"));
        QCOMPARE(restoredPane->thumbnailSize(), 80);
    }

    void placesV2AcceptsOnlyBoundedMountedNetworkShares() {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString root = temporary.path() + QStringLiteral("/files");
        const QString share = root + QStringLiteral("/team");
        QVERIFY(QDir().mkpath(share));
        const QString scriptPath = temporary.path() + QStringLiteral("/backend");
        QFile script(scriptPath);
        QVERIFY(script.open(QIODevice::WriteOnly));
        const QJsonObject places{{QStringLiteral("schema"), QStringLiteral("synapse.files.places/v2")},
            {QStringLiteral("items"), QJsonArray{QJsonObject{
                {QStringLiteral("id"), QStringLiteral("network-1")},
                {QStringLiteral("path"), share},
                {QStringLiteral("icon"), QStringLiteral("file-drive")},
                {QStringLiteral("available"), true},
                {QStringLiteral("labelId"), QStringLiteral("synapse.files.place.network")},
                {QStringLiteral("name"), QStringLiteral("team")}}}},
            {QStringLiteral("networkTruncated"), false}};
        const QJsonObject listing{{QStringLiteral("schema"), QStringLiteral("synapse.files.list/v1")},
            {QStringLiteral("path"), root}, {QStringLiteral("returnedCount"), 1},
            {QStringLiteral("truncated"), false},
            {QStringLiteral("items"), QJsonArray{QJsonObject{
                {QStringLiteral("name"), QStringLiteral("team")},
                {QStringLiteral("path"), share}, {QStringLiteral("kind"), QStringLiteral("directory")},
                {QStringLiteral("icon"), QStringLiteral("file-folder")},
                {QStringLiteral("size"), QStringLiteral("0 B")}, {QStringLiteral("sizeBytes"), 0},
                {QStringLiteral("allocatedSize"), QStringLiteral("0 B")}, {QStringLiteral("allocatedBytes"), 0},
                {QStringLiteral("modifiedEpoch"), 1}, {QStringLiteral("permissions"), QStringLiteral("drwx------")},
                {QStringLiteral("uid"), 1001}, {QStringLiteral("gid"), 1001},
                {QStringLiteral("linkCount"), 2}, {QStringLiteral("inode"), QStringLiteral("1")},
                {QStringLiteral("navigable"), true}}}}};
        const QByteArray body = QByteArray("#!/bin/sh\ncase \"$1\" in\nplaces) printf '%s\\n' '")
            + QJsonDocument(places).toJson(QJsonDocument::Compact)
            + QByteArray("';;\nlist) if [ \"$2\" = '") + share.toUtf8()
            + QByteArray("' ]; then printf '%s\\n' '{\"schema\":\"synapse.files.list/v1\",\"path\":\"")
            + share.toUtf8() + QByteArray("\",\"returnedCount\":0,\"truncated\":false,\"items\":[]}'; else printf '%s\\n' '")
            + QJsonDocument(listing).toJson(QJsonDocument::Compact) + QByteArray("'; fi;;\nesac\n");
        QCOMPARE(script.write(body), qint64(body.size()));
        script.close();
        QVERIFY(QFile::setPermissions(scriptPath, QFileDevice::ReadOwner | QFileDevice::WriteOwner
            | QFileDevice::ExeOwner));

        FilesBackend backend(scriptPath, root, false);
        QSignalSpy initial(&backend, &FilesBackend::initialLoadFinished);
        backend.start();
        QTRY_COMPARE_WITH_TIMEOUT(initial.size(), 1, 5000);
        QVERIFY(initial.first().first().toBool());
        auto *placesModel = qobject_cast<PlaceModel *>(backend.places());
        QVERIFY(placesModel);
        QTRY_COMPARE_WITH_TIMEOUT(placesModel->rowCount(), 1, 5000);
        QCOMPARE(placesModel->data(placesModel->index(0, 0), PlaceModel::NameRole).toString(),
                 QStringLiteral("team"));
        QVERIFY(!placesModel->roleNames().values().contains(QByteArray("path")));
        backend.navigatePlace(0);
        QTRY_COMPARE_WITH_TIMEOUT(backend.currentPath(), share, 5000);
    }

    void managedShortcutsAreAllowlistedConflictSafeAndPersistent() {
        const QString backendPath = qEnvironmentVariable("SYNAPSE_FILES_TEST_BACKEND");
        QVERIFY2(QFileInfo(backendPath).isExecutable(), "test backend is unavailable");
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString root = temporary.path() + QStringLiteral("/files");
        QVERIFY(QDir().mkpath(root));
        const QString layout = temporary.path() + QStringLiteral("/config/layout-v1.json");
        {
            FilesWorkspace workspace(backendPath, root, false, layout);
            QVERIFY(workspace.shortcutActionIds().contains(QStringLiteral("refresh")));
            QCOMPARE(workspace.shortcutFor(QStringLiteral("refresh")), QStringLiteral("F5"));
            QVERIFY(workspace.setShortcutChoice(QStringLiteral("refresh"),
                                                QStringLiteral("alternate")));
            QCOMPARE(workspace.shortcutFor(QStringLiteral("refresh")), QStringLiteral("Ctrl+R"));
            QVERIFY(!workspace.setShortcutChoice(QStringLiteral("rename"),
                                                 QStringLiteral("alternate")));
            QCOMPARE(workspace.shortcutChoice(QStringLiteral("rename")), QStringLiteral("default"));
            QVERIFY(workspace.setShortcutChoice(QStringLiteral("batch-rename"),
                                                QStringLiteral("disabled")));
            QCOMPARE(workspace.shortcutFor(QStringLiteral("batch-rename")), QString());
            QVERIFY(!workspace.setShortcutChoice(QStringLiteral("unknown"),
                                                 QStringLiteral("default")));
        }
        FilesWorkspace restored(backendPath, root, false, layout);
        QCOMPARE(restored.shortcutChoice(QStringLiteral("refresh")), QStringLiteral("alternate"));
        QCOMPARE(restored.shortcutFor(QStringLiteral("refresh")), QStringLiteral("Ctrl+R"));
        QCOMPARE(restored.shortcutChoice(QStringLiteral("batch-rename")),
                 QStringLiteral("disabled"));
        restored.resetShortcuts();
        QCOMPARE(restored.shortcutFor(QStringLiteral("refresh")), QStringLiteral("F5"));
        QCOMPARE(restored.shortcutFor(QStringLiteral("batch-rename")),
                 QStringLiteral("Ctrl+Shift+R"));
    }

    void unknownSchemaMajorFailsClosed() {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString scriptPath = temporary.path() + QStringLiteral("/backend");
        QFile script(scriptPath);
        QVERIFY(script.open(QIODevice::WriteOnly));
        const QByteArray body =
            "#!/bin/sh\n"
            "if [ \"$1\" = places ]; then\n"
            "  printf '%s\\n' '{\"schema\":\"synapse.files.places/v1\",\"items\":[]}'\n"
            "else\n"
            "  printf '%s\\n' '{\"schema\":\"synapse.files.list/v2\",\"path\":\"/\",\"returnedCount\":0,\"truncated\":false,\"items\":[]}'\n"
            "fi\n";
        QCOMPARE(script.write(body), qint64(body.size()));
        script.close();
        QVERIFY(QFile::setPermissions(scriptPath, QFileDevice::ReadOwner | QFileDevice::WriteOwner
            | QFileDevice::ExeOwner));

        FilesBackend backend(scriptPath, QStringLiteral("/"), false);
        QSignalSpy initial(&backend, &FilesBackend::initialLoadFinished);
        backend.start();
        QTRY_COMPARE_WITH_TIMEOUT(initial.size(), 1, 5000);
        QVERIFY(!initial.first().first().toBool());
        QCOMPARE(backend.currentPath(), QString());
    }
};

QTEST_GUILESS_MAIN(GuiBackendTest)
#include "test_gui_backend.moc"
