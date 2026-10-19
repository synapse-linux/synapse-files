// SPDX-License-Identifier: MIT
#include "backend.h"
#include "localization.h"
#include "theme.h"
#include "typography.h"
#include "workspace.h"

#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QFontInfo>
#include <QHash>
#include <QImage>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickImageProvider>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSet>
#include <QStandardPaths>
#include <QTimer>

#include <cstdio>
#include <cstring>
#include <memory>

#ifndef SYNAPSE_FILES_VERSION
#define SYNAPSE_FILES_VERSION "0.2.0-alpha.20"
#endif

class SemanticIconProvider final : public QQuickImageProvider {
public:
    SemanticIconProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}

    QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override {
        const QString requested = id.section(QLatin1Char('/'), 0, 0);
        QString canonical = aliases().value(requested);
        if (canonical.isEmpty() && canonicalIds().contains(requested)) canonical = requested;
        if (canonical.isEmpty()) canonical = QStringLiteral("file-document");
        QImage image(QStringLiteral(":/semantic-icons/soft/96/%1.png").arg(canonical));
        if (image.isNull())
            image.load(QStringLiteral(":/semantic-icons/soft/96/file-document.png"));
        int side = requestedSize.width() > 0 ? requestedSize.width() : requestedSize.height();
        side = qBound(16, side > 0 ? side : 64, 256);
        image = image.scaled(QSize(side, side), Qt::KeepAspectRatio, Qt::SmoothTransformation);
        if (size) *size = image.size();
        return image;
    }

private:
    static const QSet<QString> &canonicalIds() {
        static const QSet<QString> value = {
            QStringLiteral("action-back"), QStringLiteral("action-batch-rename"),
            QStringLiteral("action-close"), QStringLiteral("action-command-palette"),
            QStringLiteral("action-copy"), QStringLiteral("action-cut"),
            QStringLiteral("action-forward"), QStringLiteral("action-go-to"),
            QStringLiteral("action-grid-view"), QStringLiteral("action-hidden-hide"),
            QStringLiteral("action-hidden-show"), QStringLiteral("action-language"),
            QStringLiteral("action-list-view"), QStringLiteral("action-more"),
            QStringLiteral("action-new-file"), QStringLiteral("action-new-folder"),
            QStringLiteral("action-new-tab"), QStringLiteral("action-next-tab"),
            QStringLiteral("action-paste"), QStringLiteral("action-preview"),
            QStringLiteral("action-previous-tab"), QStringLiteral("action-refresh"),
            QStringLiteral("action-rename"), QStringLiteral("action-save-layout"),
            QStringLiteral("action-search"), QStringLiteral("action-sidebar"),
            QStringLiteral("action-split-pane"), QStringLiteral("action-swap-panes"),
            QStringLiteral("action-trash"), QStringLiteral("action-up"),
            QStringLiteral("file-archive"), QStringLiteral("file-audio"),
            QStringLiteral("file-code"), QStringLiteral("file-config"),
            QStringLiteral("file-document"), QStringLiteral("file-drive"),
            QStringLiteral("file-executable"), QStringLiteral("file-folder"),
            QStringLiteral("file-folder-open"), QStringLiteral("file-home"),
            QStringLiteral("file-image"), QStringLiteral("file-trash"),
            QStringLiteral("file-video"),
        };
        return value;
    }

    static const QHash<QString, QString> &aliases() {
        static const QHash<QString, QString> value = {
            {QStringLiteral("application-json"), QStringLiteral("file-code")},
            {QStringLiteral("application-x-archive"), QStringLiteral("file-archive")},
            {QStringLiteral("application-x-config"), QStringLiteral("file-config")},
            {QStringLiteral("application-x-executable"), QStringLiteral("file-executable")},
            {QStringLiteral("application-x-shellscript"), QStringLiteral("file-executable")},
            {QStringLiteral("audio-x-generic"), QStringLiteral("file-audio")},
            {QStringLiteral("document-new"), QStringLiteral("action-new-file")},
            {QStringLiteral("document-preview"), QStringLiteral("action-preview")},
            {QStringLiteral("document-save"), QStringLiteral("action-save-layout")},
            {QStringLiteral("drive-harddisk"), QStringLiteral("file-drive")},
            {QStringLiteral("drive-removable-media"), QStringLiteral("file-drive")},
            {QStringLiteral("edit-copy"), QStringLiteral("action-copy")},
            {QStringLiteral("edit-cut"), QStringLiteral("action-cut")},
            {QStringLiteral("edit-delete"), QStringLiteral("action-trash")},
            {QStringLiteral("edit-find"), QStringLiteral("action-search")},
            {QStringLiteral("edit-paste"), QStringLiteral("action-paste")},
            {QStringLiteral("edit-rename"), QStringLiteral("action-rename")},
            {QStringLiteral("edit-rename-batch"), QStringLiteral("action-batch-rename")},
            {QStringLiteral("emblem-symbolic-link"), QStringLiteral("file-document")},
            {QStringLiteral("folder"), QStringLiteral("file-folder")},
            {QStringLiteral("folder-config"), QStringLiteral("file-config")},
            {QStringLiteral("folder-documents"), QStringLiteral("file-folder")},
            {QStringLiteral("folder-download"), QStringLiteral("file-folder")},
            {QStringLiteral("folder-music"), QStringLiteral("file-audio")},
            {QStringLiteral("folder-new"), QStringLiteral("action-new-folder")},
            {QStringLiteral("folder-open"), QStringLiteral("file-folder-open")},
            {QStringLiteral("folder-pictures"), QStringLiteral("file-folder")},
            {QStringLiteral("folder-videos"), QStringLiteral("file-video")},
            {QStringLiteral("go-next"), QStringLiteral("action-forward")},
            {QStringLiteral("go-previous"), QStringLiteral("action-back")},
            {QStringLiteral("go-up"), QStringLiteral("action-up")},
            {QStringLiteral("image-x-generic"), QStringLiteral("file-image")},
            {QStringLiteral("media-flash"), QStringLiteral("file-drive")},
            {QStringLiteral("package-x-generic"), QStringLiteral("file-archive")},
            {QStringLiteral("preferences-desktop-locale"), QStringLiteral("action-language")},
            {QStringLiteral("preferences-system"), QStringLiteral("file-config")},
            {QStringLiteral("sidebar-show"), QStringLiteral("action-sidebar")},
            {QStringLiteral("synapse-command-palette"), QStringLiteral("action-command-palette")},
            {QStringLiteral("synapse-go-to"), QStringLiteral("action-go-to")},
            {QStringLiteral("tab-new"), QStringLiteral("action-new-tab")},
            {QStringLiteral("tab-next"), QStringLiteral("action-next-tab")},
            {QStringLiteral("tab-previous"), QStringLiteral("action-previous-tab")},
            {QStringLiteral("text-x-generic"), QStringLiteral("file-document")},
            {QStringLiteral("text-x-script"), QStringLiteral("file-code")},
            {QStringLiteral("text-x-source"), QStringLiteral("file-code")},
            {QStringLiteral("unknown"), QStringLiteral("file-document")},
            {QStringLiteral("user-home"), QStringLiteral("file-home")},
            {QStringLiteral("user-trash"), QStringLiteral("file-trash")},
            {QStringLiteral("user-trash-full"), QStringLiteral("file-trash")},
            {QStringLiteral("video-x-generic"), QStringLiteral("file-video")},
            {QStringLiteral("view-grid"), QStringLiteral("action-grid-view")},
            {QStringLiteral("view-hidden-hide"), QStringLiteral("action-hidden-hide")},
            {QStringLiteral("view-hidden-show"), QStringLiteral("action-hidden-show")},
            {QStringLiteral("view-list"), QStringLiteral("action-list-view")},
            {QStringLiteral("view-more"), QStringLiteral("action-more")},
            {QStringLiteral("view-refresh"), QStringLiteral("action-refresh")},
            {QStringLiteral("view-split"), QStringLiteral("action-split-pane")},
            {QStringLiteral("view-split-swap"), QStringLiteral("action-swap-panes")},
            {QStringLiteral("window-close"), QStringLiteral("action-close")},
        };
        return value;
    }
};

static QString defaultBackendPath() {
    const QString sibling = QCoreApplication::applicationDirPath() + QStringLiteral("/synapse-files");
    if (QFileInfo(sibling).isExecutable()) return QFileInfo(sibling).canonicalFilePath();
    return QStringLiteral("/usr/bin/synapse-files");
}

static QString defaultThemeProviderPath() {
    return QStringLiteral("/usr/bin/synapse-theme");
}

static QString defaultIndexProviderPath() {
    return QStringLiteral("/usr/bin/synapse-files-index");
}

static QString validatedExecutable(const QString &candidate) {
    const QFileInfo information(candidate);
    if (!information.isAbsolute() || !information.exists() || !information.isFile()
        || !information.isExecutable()) return {};
    return information.canonicalFilePath();
}

static void printDeterministicHelp(const char *program) {
    std::printf(
        "Usage: %s [options] [directory]\n"
        "Synapse Files graphical presentation\n\n"
        "Options:\n"
        "  -h, --help                            Show this help.\n"
        "  --help-all                            Show this help.\n"
        "  -v, --version                         Show version information.\n"
        "  --backend PATH                        Authoritative backend (testing only).\n"
        "  --theme-provider PATH                 Authoritative theme provider (testing only).\n"
        "  --index-provider PATH                 Optional index provider (testing only).\n"
        "  --start PATH                          Initial directory.\n"
        "  --hidden                              Show hidden entries initially.\n"
        "  --locale LOCALE                       Managed interface locale.\n"
        "  --workspace-preview                   Open the bounded advanced workspace.\n"
        "  --layout PATH                         Absolute workspace layout path.\n"
        "  --test-ready-timeout MILLISECONDS     Bounded testing timeout.\n"
        "  --test-screenshot PATH                Absolute screenshot output for testing.\n"
        "  --test-window-size WIDTHxHEIGHT       Bounded testing window size.\n"
        "  --test-batch-rename-preview           Open batch-rename test preview.\n"
        "  --test-goto-preview                   Open Go To test preview.\n"
        "  --test-command-palette-preview        Open command-palette test preview.\n"
        "  --test-more-menu-preview              Open More-menu test preview.\n"
        "  --test-view-mode MODE                 Select a workspace test view.\n"
        "  --test-context-actions-preview        Open context-action test preview.\n"
        "  --test-recursive-search-preview       Open recursive-search test preview.\n"
        "  --test-inspector-preview              Open Inspector test preview.\n"
        "  --test-details-fields-preview         Open Details field chooser preview.\n"
        "  --test-shortcuts-preview              Open managed-shortcuts test preview.\n"
        "  --test-archive-preview                Open archive test preview.\n",
        program ? program : "synapse-files-gui");
}

int main(int argc, char **argv) {
    if (argc == 2 && (std::strcmp(argv[1], "--version") == 0 ||
                      std::strcmp(argv[1], "-v") == 0)) {
        std::printf("synapse-files-gui %s\n", SYNAPSE_FILES_VERSION);
        return 0;
    }
    for (int index = 1; index < argc; ++index) {
        if (std::strcmp(argv[index], "--help") == 0 ||
            std::strcmp(argv[index], "--help-all") == 0 ||
            std::strcmp(argv[index], "-h") == 0) {
            printDeterministicHelp(argv[0]);
            return 0;
        }
    }
    QGuiApplication application(argc, argv);
    application.setFont(SynapseTypography::interfaceFont(application.font()));
    const QFontInfo resolvedInterfaceFont(application.font());
    const QByteArray resolvedFamily = resolvedInterfaceFont.family().toUtf8();
    std::fprintf(stderr, "synapse-files-gui: typography=monospace resolved=%s\n",
                 resolvedFamily.constData());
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
    const QCommandLineOption indexProviderOption(QStringLiteral("index-provider"),
        QStringLiteral("Optional Synapse Files index executable (development/testing only)."),
        QStringLiteral("path"));
    const QCommandLineOption startOption(QStringLiteral("start"),
        QStringLiteral("Initial directory."), QStringLiteral("path"));
    const QCommandLineOption hiddenOption(QStringLiteral("hidden"),
        QStringLiteral("Show hidden entries initially."));
    const QCommandLineOption localeOption(QStringLiteral("locale"),
        QStringLiteral("Interface locale from the pinned catalog set (unknown values fall back to en_US)."),
        QStringLiteral("locale"));
    const QCommandLineOption workspaceOption(QStringLiteral("workspace-preview"),
        QStringLiteral("Open the bounded tabs and split-panes workspace."));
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
    const QCommandLineOption testMoreMenuOption(QStringLiteral("test-more-menu-preview"),
        QStringLiteral("Open the responsive overflow menu during screenshot testing."));
    const QCommandLineOption testViewModeOption(QStringLiteral("test-view-mode"),
        QStringLiteral("Select one workspace view mode during screenshot testing."),
        QStringLiteral("mode"));
    const QCommandLineOption testContextActionsOption(
        QStringLiteral("test-context-actions-preview"),
        QStringLiteral("Open the first-party context action surface during workspace testing."));
    const QCommandLineOption testRecursiveSearchOption(
        QStringLiteral("test-recursive-search-preview"),
        QStringLiteral("Open a fixed bounded recursive search during workspace testing."));
    const QCommandLineOption testInspectorOption(
        QStringLiteral("test-inspector-preview"),
        QStringLiteral("Select the first item for bounded inspector workspace testing."));
    const QCommandLineOption testDetailsFieldsOption(
        QStringLiteral("test-details-fields-preview"),
        QStringLiteral("Open the bounded Details field chooser during workspace testing."));
    const QCommandLineOption testShortcutsOption(
        QStringLiteral("test-shortcuts-preview"),
        QStringLiteral("Open managed shortcuts during bounded workspace testing."));
    const QCommandLineOption testArchiveOption(
        QStringLiteral("test-archive-preview"),
        QStringLiteral("Inspect the first archive during bounded workspace testing."));
    parser.addOptions({backendOption, themeProviderOption, indexProviderOption, startOption,
                       hiddenOption, localeOption,
                       workspaceOption, layoutOption, testTimeoutOption, testScreenshotOption,
                       testWindowSizeOption, testBatchRenameOption, testGoToOption,
                       testPaletteOption, testMoreMenuOption, testViewModeOption,
                       testContextActionsOption, testRecursiveSearchOption,
                       testInspectorOption, testDetailsFieldsOption, testShortcutsOption,
                       testArchiveOption});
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
    const QString requestedIndexProvider = parser.isSet(indexProviderOption)
        ? parser.value(indexProviderOption) : defaultIndexProviderPath();
    const QString indexProviderPath = validatedExecutable(requestedIndexProvider);
    if (parser.isSet(indexProviderOption) && indexProviderPath.isEmpty()) {
        qCritical("synapse-files-gui: index provider is unavailable");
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
    const QString testViewMode = parser.value(testViewModeOption);
    static const QSet<QString> testViewModes = {
        QStringLiteral("grid"), QStringLiteral("list"), QStringLiteral("details"),
        QStringLiteral("columns"), QStringLiteral("tree"), QStringLiteral("miller")};
    if (!testViewMode.isEmpty() &&
        (!workspacePreview || testTimeout == 0 || !testViewModes.contains(testViewMode))) {
        qCritical("synapse-files-gui: test view mode requires a supported workspace test");
        return 2;
    }

    std::unique_ptr<FilesBackend> backend;
    std::unique_ptr<FilesWorkspace> workspace;
    if (workspacePreview) {
        workspace = std::make_unique<FilesWorkspace>(backendPath, initialPath,
            parser.isSet(hiddenOption), layoutPath, indexProviderPath);
        if (!testViewMode.isEmpty()) {
            auto *pane = qobject_cast<FilesBackend *>(workspace->activePane());
            if (!pane) return 3;
            pane->setViewMode(testViewMode);
        }
    } else {
        backend = std::make_unique<FilesBackend>(backendPath, initialPath,
            parser.isSet(hiddenOption), nullptr, false, indexProviderPath);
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
    const auto reportTheme = [&theme]() {
        const QByteArray id = theme.id().toUtf8();
        const QByteArray reason = (theme.reasonId().isEmpty()
            ? QStringLiteral("none") : theme.reasonId()).toUtf8();
        std::fprintf(stderr, "synapse-files-gui: theme=%s valid=%s reason=%s\n",
                     id.constData(), theme.providerValid() ? "true" : "false",
                     reason.constData());
        std::fflush(stderr);
    };
    reportTheme();
    QObject::connect(&theme, &FilesTheme::paletteChanged, &application, reportTheme);
    QObject::connect(&theme, &FilesTheme::statusChanged, &application, reportTheme);

    QQmlApplicationEngine engine;
    localization.attachEngine(&engine);
    if (workspacePreview)
        engine.rootContext()->setContextProperty(QStringLiteral("filesWorkspace"), workspace.get());
    else
        engine.rootContext()->setContextProperty(QStringLiteral("filesBackend"), backend.get());
    engine.rootContext()->setContextProperty(QStringLiteral("localization"), &localization);
    engine.rootContext()->setContextProperty(QStringLiteral("filesTheme"), &theme);
    engine.addImageProvider(QStringLiteral("synapseicons"), new SemanticIconProvider());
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
    const bool testMoreMenu = parser.isSet(testMoreMenuOption);
    const bool testContextActions = parser.isSet(testContextActionsOption);
    const bool testRecursiveSearch = parser.isSet(testRecursiveSearchOption);
    const bool testInspector = parser.isSet(testInspectorOption);
    const bool testDetailsFields = parser.isSet(testDetailsFieldsOption);
    const bool testShortcuts = parser.isSet(testShortcutsOption);
    const bool testArchive = parser.isSet(testArchiveOption);
    const int testOverlayCount = (testBatchRename ? 1 : 0) + (testGoTo ? 1 : 0)
        + (testPalette ? 1 : 0) + (testMoreMenu ? 1 : 0) + (testContextActions ? 1 : 0)
        + (testRecursiveSearch ? 1 : 0) + (testInspector ? 1 : 0)
        + (testDetailsFields ? 1 : 0) + (testShortcuts ? 1 : 0)
        + (testArchive ? 1 : 0);
    if (testOverlayCount > 0
        && (testOverlayCount != 1 || testTimeout == 0 || testScreenshot.isEmpty()
            || (workspacePreview && !testMoreMenu && !testContextActions
                && !testRecursiveSearch && !testInspector && !testDetailsFields
                && !testShortcuts && !testArchive)
            || (!workspacePreview && (testContextActions || testRecursiveSearch
                                      || testInspector || testDetailsFields
                                      || testShortcuts || testArchive)))) {
        qCritical("synapse-files-gui: overlay preview requires one compatible screenshot mode");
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
        const auto openRootReviewSurface = [&engine, ready, testContextActions,
                                            testRecursiveSearch, testInspector,
                                            testDetailsFields, testShortcuts](bool success) {
            if (!success || engine.rootObjects().isEmpty()) {
                ready(false);
                return;
            }
            QObject *root = engine.rootObjects().first();
            const char *method = testContextActions ? "openReviewContextActions"
                : (testRecursiveSearch ? "openReviewRecursiveSearch"
                   : (testInspector ? "openReviewInspector"
                      : (testDetailsFields ? "openReviewDetailsFields"
                         : (testShortcuts ? "openReviewShortcuts"
                                          : "openReviewMoreMenu"))));
            if (!QMetaObject::invokeMethod(root, method)) {
                ready(false);
                return;
            }
            ready(true);
        };
        if (workspacePreview) {
            if (testArchive) {
                auto *pane = qobject_cast<FilesBackend *>(workspace->activePane());
                if (!pane) return 3;
                QObject::connect(pane, &FilesBackend::archiveChanged, &application,
                                 [pane, ready]() {
                    if (pane->archiveVisible()) ready(true);
                });
                QObject::connect(workspace.get(), &FilesWorkspace::initialLoadFinished,
                                 &application, [&engine, ready](bool success) {
                    if (!success || engine.rootObjects().isEmpty() ||
                        !QMetaObject::invokeMethod(engine.rootObjects().first(),
                                                   "openReviewArchive")) {
                        ready(false);
                    }
                });
            } else if (testMoreMenu || testContextActions || testRecursiveSearch
                       || testInspector || testDetailsFields || testShortcuts) {
                QObject::connect(workspace.get(), &FilesWorkspace::initialLoadFinished,
                                 &application, openRootReviewSurface);
            } else {
                QObject::connect(workspace.get(), &FilesWorkspace::initialLoadFinished,
                                 &application, ready);
            }
        } else if (testMoreMenu) {
            QObject::connect(backend.get(), &FilesBackend::initialLoadFinished,
                             &application, openRootReviewSurface);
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
