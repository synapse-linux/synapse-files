// SPDX-License-Identifier: GPL-3.0-or-later
#include "backend.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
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

private slots:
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

        const int trashRow = rowNamed(model, QStringLiteral("renamed.txt"));
        QVERIFY(trashRow >= 0);
        backend.selectItem(trashRow, false);
        backend.requestTrash();
        QTRY_VERIFY_WITH_TIMEOUT(backend.planVisible(), 8000);
        QCOMPARE(backend.planConfirmation(), QStringLiteral("TRASH 1"));
        backend.applyPendingPlan(backend.planConfirmation());
        QTRY_VERIFY_WITH_TIMEOUT(!QFileInfo::exists(root + QStringLiteral("/renamed.txt")), 8000);
        QVERIFY(QDir(temporary.path() + QStringLiteral("/data/Trash/files")).exists());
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
