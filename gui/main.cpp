// SPDX-License-Identifier: GPL-3.0-or-later
#include "backend.h"
#include "localization.h"
#include "theme.h"
#include "workspace.h"

#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickImageProvider>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QTimer>

#include <atomic>
#include <memory>

#ifndef SYNAPSE_FILES_VERSION
#define SYNAPSE_FILES_VERSION "0.2.0-alpha.5"
#endif

class ThemeIconProvider final : public QQuickImageProvider {
public:
    ThemeIconProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}

    void setPalette(const QColor &accent, const QColor &surface, const QColor &onAccent) {
        primary_.store(accent.rgba(), std::memory_order_relaxed);
        secondary_.store(accent.lighter(125).rgba(), std::memory_order_relaxed);
        canvas_.store(surface.rgba(), std::memory_order_relaxed);
        ink_.store(onAccent.rgba(), std::memory_order_relaxed);
    }

    QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override {
        QString iconName = id.section(QLatin1Char('/'), 0, 0);
        if (iconName.size() > 96) iconName = QStringLiteral("text-x-generic");
        int side = requestedSize.width() > 0 ? requestedSize.width() : requestedSize.height();
        side = qBound(16, side > 0 ? side : 64, 256);
        const QSize target(side, side);
        QIcon icon = QIcon::fromTheme(iconName);
        if (icon.isNull()) icon = QIcon::fromTheme(QStringLiteral("text-x-generic"));
        QImage image;
        if (!icon.isNull()) image = icon.pixmap(target).toImage();
        if (image.isNull()) {
            image = QImage(target, QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::transparent);
            QPainter painter(&image);
            painter.setRenderHint(QPainter::Antialiasing);
            const qreal scale = side / 64.0;
            painter.scale(scale, scale);
            const QColor primary = QColor::fromRgba(primary_.load(std::memory_order_relaxed));
            const QColor secondary = QColor::fromRgba(secondary_.load(std::memory_order_relaxed));
            const QColor canvas = QColor::fromRgba(canvas_.load(std::memory_order_relaxed));
            const QColor ink = QColor::fromRgba(ink_.load(std::memory_order_relaxed));
            const QString semantic = iconName.toLower();
            painter.setPen(Qt::NoPen);

            if (semantic.contains(QStringLiteral("folder"))
                || semantic == QStringLiteral("user-home")) {
                QPainterPath folder;
                folder.addRoundedRect(QRectF(5, 17, 54, 39), 8, 8);
                folder.addRoundedRect(QRectF(8, 10, 24, 18), 6, 6);
                painter.fillPath(folder, primary);
                painter.setBrush(secondary);
                painter.drawRoundedRect(QRectF(7, 23, 50, 31), 7, 7);
                if (semantic == QStringLiteral("user-home")) {
                    QPainterPath roof;
                    roof.moveTo(20, 38); roof.lineTo(32, 28); roof.lineTo(44, 38);
                    roof.lineTo(44, 49); roof.lineTo(20, 49); roof.closeSubpath();
                    painter.fillPath(roof, ink);
                }
            } else if (semantic.contains(QStringLiteral("image"))) {
                painter.setBrush(primary);
                painter.drawRoundedRect(QRectF(8, 7, 48, 50), 8, 8);
                painter.setBrush(canvas);
                painter.drawRoundedRect(QRectF(13, 12, 38, 40), 5, 5);
                painter.setBrush(secondary);
                painter.drawEllipse(QRectF(37, 17, 8, 8));
                QPainterPath mountains;
                mountains.moveTo(15, 47); mountains.lineTo(26, 32); mountains.lineTo(34, 41);
                mountains.lineTo(40, 34); mountains.lineTo(50, 47); mountains.closeSubpath();
                painter.fillPath(mountains, primary);
            } else if (semantic.contains(QStringLiteral("trash"))) {
                painter.setBrush(primary);
                painter.drawRoundedRect(QRectF(17, 18, 30, 38), 6, 6);
                painter.drawRoundedRect(QRectF(13, 12, 38, 7), 3, 3);
                painter.drawRoundedRect(QRectF(25, 7, 14, 6), 3, 3);
                QPen pen(ink, 3); pen.setCapStyle(Qt::RoundCap); painter.setPen(pen);
                painter.drawLine(QPointF(26, 27), QPointF(26, 47));
                painter.drawLine(QPointF(38, 27), QPointF(38, 47));
            } else if (semantic.contains(QStringLiteral("drive"))) {
                painter.setBrush(primary);
                painter.drawRoundedRect(QRectF(7, 13, 50, 39), 8, 8);
                painter.setBrush(canvas);
                painter.drawRoundedRect(QRectF(12, 18, 40, 22), 4, 4);
                painter.setBrush(ink);
                painter.drawEllipse(QRectF(43, 44, 6, 6));
            } else {
                QPainterPath page;
                page.moveTo(14, 6); page.lineTo(39, 6); page.lineTo(52, 19);
                page.lineTo(52, 58); page.lineTo(14, 58); page.closeSubpath();
                painter.fillPath(page, primary);
                QPainterPath fold;
                fold.moveTo(39, 6); fold.lineTo(39, 20); fold.lineTo(52, 20); fold.closeSubpath();
                painter.fillPath(fold, secondary);
                QPen pen(ink, 3); pen.setCapStyle(Qt::RoundCap); painter.setPen(pen);
                painter.drawLine(QPointF(22, 30), QPointF(44, 30));
                painter.drawLine(QPointF(22, 39), QPointF(44, 39));
                painter.drawLine(QPointF(22, 48), QPointF(37, 48));
            }
        }
        if (size) *size = image.size();
        return image;
    }

private:
    std::atomic<QRgb> primary_{QColor(QStringLiteral("#7183f5")).rgba()};
    std::atomic<QRgb> secondary_{QColor(QStringLiteral("#9aa8ff")).rgba()};
    std::atomic<QRgb> canvas_{QColor(QStringLiteral("#1a2440")).rgba()};
    std::atomic<QRgb> ink_{QColor(QStringLiteral("#eef2ff")).rgba()};
};

static QString defaultBackendPath() {
    const QString sibling = QCoreApplication::applicationDirPath() + QStringLiteral("/synapse-files");
    if (QFileInfo(sibling).isExecutable()) return QFileInfo(sibling).canonicalFilePath();
    return QStringLiteral("/usr/bin/synapse-files");
}

static QString defaultThemeProviderPath() {
    return QStringLiteral("/usr/bin/synapse-theme");
}

static QString validatedExecutable(const QString &candidate) {
    const QFileInfo information(candidate);
    if (!information.isAbsolute() || !information.exists() || !information.isFile()
        || !information.isExecutable()) return {};
    return information.canonicalFilePath();
}

int main(int argc, char **argv) {
    QGuiApplication application(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("synapse-files-gui"));
    QCoreApplication::setApplicationVersion(QStringLiteral(SYNAPSE_FILES_VERSION));
    QGuiApplication::setOrganizationName(QStringLiteral("Synapse"));
    QGuiApplication::setDesktopFileName(QStringLiteral("org.synapse.Files"));
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Synapse Files graphical presentation"));
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption backendOption(QStringLiteral("backend"),
        QStringLiteral("Authoritative synapse-files executable (development/testing only)."),
        QStringLiteral("path"));
    const QCommandLineOption themeProviderOption(QStringLiteral("theme-provider"),
        QStringLiteral("Authoritative synapse-theme executable (development/testing only)."),
        QStringLiteral("path"));
    const QCommandLineOption startOption(QStringLiteral("start"),
        QStringLiteral("Initial directory."), QStringLiteral("path"));
    const QCommandLineOption hiddenOption(QStringLiteral("hidden"),
        QStringLiteral("Show hidden entries initially."));
    const QCommandLineOption localeOption(QStringLiteral("locale"),
        QStringLiteral("Interface locale (it_IT or en_US)."), QStringLiteral("locale"));
    const QCommandLineOption workspaceOption(QStringLiteral("workspace-preview"),
        QStringLiteral("Open the bounded read-only tabs and split-panes preview."));
    const QCommandLineOption layoutOption(QStringLiteral("layout"),
        QStringLiteral("Absolute workspace layout path (preview only)."), QStringLiteral("path"));
    const QCommandLineOption testTimeoutOption(QStringLiteral("test-ready-timeout"),
        QStringLiteral("Exit after the initial directory contract is validated."),
        QStringLiteral("milliseconds"));
    const QCommandLineOption testScreenshotOption(QStringLiteral("test-screenshot"),
        QStringLiteral("Capture the validated test window before exiting."),
        QStringLiteral("absolute-path"));
    const QCommandLineOption testWindowSizeOption(QStringLiteral("test-window-size"),
        QStringLiteral("Resize the validated test window (testing only)."),
        QStringLiteral("WIDTHxHEIGHT"));
    const QCommandLineOption testBatchRenameOption(QStringLiteral("test-batch-rename-preview"),
        QStringLiteral("Open a fixed batch-rename preview during screenshot testing."));
    const QCommandLineOption testGoToOption(QStringLiteral("test-goto-preview"),
        QStringLiteral("Open Go To during screenshot testing."));
    const QCommandLineOption testPaletteOption(QStringLiteral("test-command-palette-preview"),
        QStringLiteral("Open the command palette during screenshot testing."));
    parser.addOptions({backendOption, themeProviderOption, startOption, hiddenOption, localeOption,
                       workspaceOption, layoutOption, testTimeoutOption, testScreenshotOption,
                       testWindowSizeOption, testBatchRenameOption, testGoToOption,
                       testPaletteOption});
    parser.addPositionalArgument(QStringLiteral("directory"),
                                 QStringLiteral("Directory to open."),
                                 QStringLiteral("[directory]"));
    parser.process(application);
    if (parser.positionalArguments().size() > 1
        || (parser.isSet(startOption) && !parser.positionalArguments().isEmpty())) {
        qCritical("synapse-files-gui: provide exactly one initial directory");
        return 2;
    }

    const QString requestedBackend = parser.isSet(backendOption)
        ? parser.value(backendOption) : defaultBackendPath();
    const QString backendPath = validatedExecutable(requestedBackend);
    if (backendPath.isEmpty()) {
        qCritical("synapse-files-gui: authoritative backend is unavailable");
        return 2;
    }
    const QString requestedThemeProvider = parser.isSet(themeProviderOption)
        ? parser.value(themeProviderOption) : defaultThemeProviderPath();
    const QString themeProviderPath = validatedExecutable(requestedThemeProvider);
    if (parser.isSet(themeProviderOption) && themeProviderPath.isEmpty()) {
        qCritical("synapse-files-gui: authoritative theme provider is unavailable");
        return 2;
    }

    int testTimeout = 0;
    if (parser.isSet(testTimeoutOption)) {
        bool ok = false;
        testTimeout = parser.value(testTimeoutOption).toInt(&ok);
        if (!ok || testTimeout < 250 || testTimeout > 30000) {
            qCritical("synapse-files-gui: test timeout must be between 250 and 30000 ms");
            return 2;
        }
    }

    QSize testWindowSize;
    if (parser.isSet(testWindowSizeOption)) {
        const QStringList dimensions = parser.value(testWindowSizeOption).split(QLatin1Char('x'));
        bool widthOk = false;
        bool heightOk = false;
        const int width = dimensions.size() == 2 ? dimensions.at(0).toInt(&widthOk) : 0;
        const int height = dimensions.size() == 2 ? dimensions.at(1).toInt(&heightOk) : 0;
        if (testTimeout == 0 || !widthOk || !heightOk || width < 560 || width > 3840
            || height < 420 || height > 2160) {
            qCritical("synapse-files-gui: test window size must be WIDTHxHEIGHT within bounds");
            return 2;
        }
        testWindowSize = QSize(width, height);
    }

    const QString initialPath = parser.isSet(startOption) ? parser.value(startOption)
        : (!parser.positionalArguments().isEmpty() ? parser.positionalArguments().first()
                                                   : QDir::homePath());
    const bool workspacePreview = parser.isSet(workspaceOption);
    if (parser.isSet(layoutOption) && !workspacePreview) {
        qCritical("synapse-files-gui: --layout requires --workspace-preview");
        return 2;
    }
    QString layoutPath = parser.value(layoutOption);
    if (layoutPath.isEmpty()) {
        layoutPath = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
            + QStringLiteral("/synapse-files/layout-v1.json");
    }
    if (workspacePreview && (!QFileInfo(layoutPath).isAbsolute()
        || layoutPath.contains(QChar::Null) || layoutPath.toUtf8().size() >= 4096)) {
        qCritical("synapse-files-gui: workspace layout path must be bounded and absolute");
        return 2;
    }

    std::unique_ptr<FilesBackend> backend;
    std::unique_ptr<FilesWorkspace> workspace;
    if (workspacePreview) {
        workspace = std::make_unique<FilesWorkspace>(backendPath, initialPath,
            parser.isSet(hiddenOption), layoutPath);
    } else {
        backend = std::make_unique<FilesBackend>(backendPath, initialPath,
            parser.isSet(hiddenOption));
    }
    LocalizationManager localization;
    if (!localization.initialize(parser.value(localeOption))) {
        qCritical("synapse-files-gui: translation catalog unavailable");
        return 2;
    }
    FilesTheme theme(themeProviderPath.isEmpty() ? requestedThemeProvider : themeProviderPath);
    (void)theme.reload();
    theme.watchConfig(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
                      + QStringLiteral("/synapse/theme.conf"));

    QQmlApplicationEngine engine;
    localization.attachEngine(&engine);
    if (workspacePreview)
        engine.rootContext()->setContextProperty(QStringLiteral("filesWorkspace"), workspace.get());
    else
        engine.rootContext()->setContextProperty(QStringLiteral("filesBackend"), backend.get());
    engine.rootContext()->setContextProperty(QStringLiteral("localization"), &localization);
    engine.rootContext()->setContextProperty(QStringLiteral("filesTheme"), &theme);
    auto *iconProvider = new ThemeIconProvider();
    const auto updateIconPalette = [&theme, iconProvider]() {
        iconProvider->setPalette(theme.accent(), theme.surfaceHover(), theme.onAccent());
    };
    updateIconPalette();
    QObject::connect(&theme, &FilesTheme::paletteChanged, &engine, updateIconPalette);
    engine.addImageProvider(QStringLiteral("synapseicons"), iconProvider);
    engine.load(QUrl(workspacePreview ? QStringLiteral("qrc:/qml/Workspace.qml")
                                     : QStringLiteral("qrc:/qml/Main.qml")));
    if (engine.rootObjects().isEmpty()) return 3;
    if (testWindowSize.isValid()) {
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        if (!window) return 3;
        window->resize(testWindowSize);
    }

    const QString testScreenshot = parser.value(testScreenshotOption);
    if (!testScreenshot.isEmpty()
        && (testTimeout == 0 || !QFileInfo(testScreenshot).isAbsolute())) {
        qCritical("synapse-files-gui: test screenshot requires an absolute path and test timeout");
        return 2;
    }
    const bool testBatchRename = parser.isSet(testBatchRenameOption);
    const bool testGoTo = parser.isSet(testGoToOption);
    const bool testPalette = parser.isSet(testPaletteOption);
    const int testOverlayCount = (testBatchRename ? 1 : 0) + (testGoTo ? 1 : 0)
        + (testPalette ? 1 : 0);
    if (testOverlayCount > 0
        && (testOverlayCount != 1 || workspacePreview || testTimeout == 0
            || testScreenshot.isEmpty())) {
        qCritical("synapse-files-gui: overlay preview requires one legacy screenshot test mode");
        return 2;
    }

    if (testTimeout > 0) {
        QTimer timeout;
        timeout.setSingleShot(true);
        QObject::connect(&timeout, &QTimer::timeout, &application, [&application]() {
            application.exit(4);
        });
        const auto ready = [&application, &timeout, &engine, testScreenshot](bool success) {
            timeout.stop();
            QTimer::singleShot(testScreenshot.isEmpty() ? 50 : 500, &application,
                               [success, &application, &engine, testScreenshot]() {
                if (success && !testScreenshot.isEmpty()) {
                    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
                    if (!window || !window->grabWindow().save(testScreenshot)) {
                        application.exit(6);
                        return;
                    }
                }
                application.exit(success ? 0 : 5);
            });
        };
        if (workspacePreview) {
            QObject::connect(workspace.get(), &FilesWorkspace::initialLoadFinished,
                             &application, ready);
        } else if (testBatchRename) {
            QObject::connect(backend.get(), &FilesBackend::batchRenameChanged, &application,
                             [backendPointer = backend.get(), ready]() {
                if (backendPointer->batchRenameVisible()) ready(true);
            });
            QObject::connect(backend.get(), &FilesBackend::initialLoadFinished, &application,
                             [backendPointer = backend.get(), ready](bool success) {
                if (!success || backendPointer->items()->rowCount() == 0) {
                    ready(false);
                    return;
                }
                backendPointer->selectItem(0, false);
                if (backendPointer->items()->rowCount() > 1)
                    backendPointer->selectItem(1, true);
                backendPointer->requestBatchRename(QStringLiteral("prefix"),
                                                   QStringLiteral("preview-"),
                                                   QString(), QString());
            });
        } else if (testGoTo || testPalette) {
            QObject::connect(backend.get(), &FilesBackend::initialLoadFinished, &application,
                             [testGoTo, &engine, ready](bool success) {
                if (!success || engine.rootObjects().isEmpty()) {
                    ready(false);
                    return;
                }
                const char *name = testGoTo ? "synapseFilesGoTo"
                                            : "synapseFilesCommandPalette";
                QObject *overlay = engine.rootObjects().first()->findChild<QObject *>(name);
                if (!overlay || !QMetaObject::invokeMethod(overlay, "show")) {
                    ready(false);
                    return;
                }
                ready(true);
            });
        } else {
            QObject::connect(backend.get(), &FilesBackend::initialLoadFinished,
                             &application, ready);
        }
        timeout.start(testTimeout);
        if (workspacePreview) workspace->start();
        else backend->start();
        return application.exec();
    }

    if (workspacePreview) workspace->start();
    else backend->start();
    return application.exec();
}
