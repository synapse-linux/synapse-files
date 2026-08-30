// SPDX-License-Identifier: MIT
#include "backend.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQmlError>
#include <QTemporaryDir>
#include <QThread>

#include <cstdio>
#include <functional>

namespace {

bool waitUntil(const std::function<bool()> &condition, int timeoutMs = 10000) {
    QElapsedTimer timer;
    timer.start();
    while (!condition() && timer.elapsed() < timeoutMs) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(2);
    }
    return condition();
}

} // namespace

int main(int argc, char **argv) {
    QGuiApplication application(argc, argv);
    if (argc != 2 || !QFileInfo(QString::fromLocal8Bit(argv[1])).isExecutable()) return 2;

    QTemporaryDir temporary;
    if (!temporary.isValid()) return 3;
    const QString current = temporary.path() + QStringLiteral("/files/alpha/child");
    if (!QDir().mkpath(current)) return 4;
    for (int index = 0; index < 40; ++index) {
        QFile file(current + QStringLiteral("/file-%1.txt").arg(
            index, 2, 10, QLatin1Char('0')));
        if (!file.open(QIODevice::WriteOnly) || file.write("x") != 1) return 5;
    }

    FilesBackend backend(QString::fromLocal8Bit(argv[1]), current, false);
    if (!backend.configureSession({current}, 0, {}, QStringLiteral("tree"))) return 6;

    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("treeBackend"), &backend);
    QQmlComponent component(&engine);
    component.setData(R"QML(
import QtQuick
ListView {
    width: 320
    height: 160
    clip: true
    model: treeBackend.treeRows
    currentIndex: -1
    delegate: Item {
        required property string name
        width: ListView.view.width
        height: 40
    }
    Connections {
        target: treeBackend
        function onTreeRevealRequested(row) {
            currentIndex = row
            positionViewAtIndex(row, ListView.Contain)
        }
    }
    function topName() {
        const row = indexAt(2, contentY + 2)
        const item = itemAtIndex(row)
        return item ? item.name : ""
    }
}
)QML", QUrl(QStringLiteral("inmemory:/tree-viewport.qml")));
    if (component.isLoading() && !waitUntil([&component]() { return !component.isLoading(); }))
        return 7;
    QObject *view = component.create();
    if (!view) {
        for (const QQmlError &error : component.errors())
            std::fprintf(stderr, "%s\n", qPrintable(error.toString()));
        return 8;
    }

    bool ready = false;
    QObject::connect(&backend, &FilesBackend::initialLoadFinished, &application,
                     [&ready](bool success) { ready = success; });
    backend.start();
    if (!waitUntil([&backend, &ready]() { return ready && !backend.busy(); })) return 9;

    view->setProperty("contentY", 280.0);
    QCoreApplication::processEvents();
    QVariant before;
    if (!QMetaObject::invokeMethod(view, "topName", Q_RETURN_ARG(QVariant, before))
        || before.toString().isEmpty()) return 10;
    const double yBefore = view->property("contentY").toDouble();
    const int currentBefore = view->property("currentIndex").toInt();

    int projections = 0;
    int resets = 0;
    int insertions = 0;
    int reveals = 0;
    QObject::connect(&backend, &FilesBackend::treeProjectionChanged, &application,
                     [&projections]() { ++projections; });
    QObject::connect(backend.treeRows(), &QAbstractItemModel::modelReset, &application,
                     [&resets]() { ++resets; });
    QObject::connect(backend.treeRows(), &QAbstractItemModel::rowsInserted, &application,
                     [&insertions]() { ++insertions; });
    QObject::connect(&backend, &FilesBackend::treeRevealRequested, &application,
                     [&reveals](int) { ++reveals; });

    QFile inserted(current + QStringLiteral("/aaa-inserted.txt"));
    if (!inserted.open(QIODevice::WriteOnly) || inserted.write("x") != 1) return 11;
    inserted.close();
    backend.refresh();
    if (!waitUntil([&backend, &projections]() { return projections > 0 && !backend.busy(); }))
        return 12;
    QCoreApplication::processEvents();

    QVariant after;
    if (!QMetaObject::invokeMethod(view, "topName", Q_RETURN_ARG(QVariant, after))) return 13;
    const double yAfter = view->property("contentY").toDouble();
    const int currentAfter = view->property("currentIndex").toInt();
    const bool stable = before == after && qAbs(yBefore - yAfter) < 0.5
        && currentBefore == currentAfter && resets == 0 && insertions >= 1 && reveals == 0;
    std::printf("tree viewport: before=%s after=%s y_before=%.1f y_after=%.1f "
                "current_before=%d current_after=%d resets=%d insertions=%d reveals=%d\n",
                qPrintable(before.toString()), qPrintable(after.toString()), yBefore, yAfter,
                currentBefore, currentAfter, resets, insertions, reveals);
    delete view;
    return stable ? 0 : 14;
}
