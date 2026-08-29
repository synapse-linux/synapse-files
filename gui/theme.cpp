// SPDX-License-Identifier: GPL-3.0-or-later
#include "theme.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>

namespace {
constexpr qsizetype kMaximumOutput = qsizetype{32} * 1024;
constexpr int kStartTimeoutMs = 500;
constexpr int kRunTimeoutMs = 1500;

bool parseColor(const QJsonObject &object, const char *key, QColor *color) {
    const QJsonValue value = object.value(QLatin1String(key));
    if (!value.isString())
        return false;
    static const QRegularExpression expression(QStringLiteral("^#[0-9A-Fa-f]{6}$"));
    const QString text = value.toString();
    if (!expression.match(text).hasMatch())
        return false;
    const QColor candidate(text);
    if (!candidate.isValid() || candidate.alpha() != 255)
        return false;
    *color = candidate;
    return true;
}

} // namespace

FilesTheme::FilesTheme(QString providerPath, QObject *parent)
    : QObject(parent), providerPath_(std::move(providerPath)) {
    palette_.id = QStringLiteral("fallback");
    palette_.background = QColor(QStringLiteral("#0a0f1e"));
    palette_.surface = QColor(QStringLiteral("#11182a"));
    palette_.surfaceHover = QColor(QStringLiteral("#202b45"));
    palette_.border = QColor(QStringLiteral("#29334a"));
    palette_.accent = QColor(QStringLiteral("#7c8cff"));
    palette_.text = QColor(QStringLiteral("#f4f7ff"));
    palette_.muted = QColor(QStringLiteral("#aab4ca"));
    palette_.urgent = QColor(QStringLiteral("#ff6b7a"));

    reloadTimer_.setSingleShot(true);
    reloadTimer_.setInterval(120);
    connect(&reloadTimer_, &QTimer::timeout, this, [this]() {
        refreshWatchPaths();
        (void)reload();
    });
    connect(&watcher_, &QFileSystemWatcher::fileChanged, this,
            [this](const QString &) { scheduleReload(); });
    connect(&watcher_, &QFileSystemWatcher::directoryChanged, this,
            [this](const QString &) { scheduleReload(); });
}

QString FilesTheme::id() const { return palette_.id; }
QColor FilesTheme::background() const { return palette_.background; }
QColor FilesTheme::surface() const { return palette_.surface; }
QColor FilesTheme::surfaceHover() const { return palette_.surfaceHover; }
QColor FilesTheme::border() const { return palette_.border; }
QColor FilesTheme::accent() const { return palette_.accent; }
QColor FilesTheme::text() const { return palette_.text; }
QColor FilesTheme::muted() const { return palette_.muted; }
QColor FilesTheme::urgent() const { return palette_.urgent; }
QColor FilesTheme::accentSoft() const { return translucent(palette_.accent, 72); }
QColor FilesTheme::onAccent() const { return contrastingText(palette_.accent); }
QColor FilesTheme::onUrgent() const { return contrastingText(palette_.urgent); }
bool FilesTheme::providerValid() const { return providerValid_; }
QString FilesTheme::reasonId() const { return reasonId_; }
quint64 FilesTheme::revision() const { return revision_; }

bool FilesTheme::reload() {
    const QFileInfo provider(providerPath_);
    if (!provider.isAbsolute() || !provider.isFile() || !provider.isExecutable()) {
        setFailure(QStringLiteral("provider-unavailable"));
        return false;
    }

    QProcess process;
    process.setProgram(provider.canonicalFilePath());
    process.setArguments(
        {QStringLiteral("current"), QStringLiteral("--format"), QStringLiteral("json")});
    QProcessEnvironment environment;
    environment.insert(QStringLiteral("HOME"), QDir::homePath());
    const QByteArray configHome = qgetenv("XDG_CONFIG_HOME");
    const QByteArray stateHome = qgetenv("XDG_STATE_HOME");
    if (!configHome.isEmpty())
        environment.insert(QStringLiteral("XDG_CONFIG_HOME"), QString::fromLocal8Bit(configHome));
    if (!stateHome.isEmpty())
        environment.insert(QStringLiteral("XDG_STATE_HOME"), QString::fromLocal8Bit(stateHome));
    environment.insert(QStringLiteral("LANG"), QStringLiteral("C.UTF-8"));
    environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C.UTF-8"));
    process.setProcessEnvironment(environment);
    process.setProcessChannelMode(QProcess::SeparateChannels);
    process.start(QIODevice::ReadOnly);
    if (!process.waitForStarted(kStartTimeoutMs)) {
        setFailure(QStringLiteral("provider-failed"));
        return false;
    }

    QByteArray output;
    QElapsedTimer elapsed;
    elapsed.start();
    while (process.state() != QProcess::NotRunning && elapsed.elapsed() < kRunTimeoutMs) {
        (void)process.waitForReadyRead(40);
        output.append(process.readAllStandardOutput());
        (void)process.readAllStandardError();
        if (output.size() > kMaximumOutput) {
            process.kill();
            (void)process.waitForFinished(200);
            setFailure(QStringLiteral("output-too-large"));
            return false;
        }
    }
    if (process.state() != QProcess::NotRunning) {
        process.kill();
        (void)process.waitForFinished(200);
        setFailure(QStringLiteral("provider-timeout"));
        return false;
    }
    output.append(process.readAllStandardOutput());
    (void)process.readAllStandardError();
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        setFailure(QStringLiteral("provider-failed"));
        return false;
    }
    if (output.size() > kMaximumOutput) {
        setFailure(QStringLiteral("output-too-large"));
        return false;
    }

    Palette candidate;
    QString failure;
    if (!parsePayload(output, &candidate, &failure)) {
        setFailure(failure);
        return false;
    }

    const bool changed =
        palette_.id != candidate.id || palette_.background != candidate.background ||
        palette_.surface != candidate.surface || palette_.surfaceHover != candidate.surfaceHover ||
        palette_.border != candidate.border || palette_.accent != candidate.accent ||
        palette_.text != candidate.text || palette_.muted != candidate.muted ||
        palette_.urgent != candidate.urgent;
    const bool statusChangedValue = !providerValid_ || !reasonId_.isEmpty();
    palette_ = candidate;
    providerValid_ = true;
    reasonId_.clear();
    if (changed) {
        ++revision_;
        emit paletteChanged();
    }
    if (statusChangedValue)
        emit statusChanged();
    return true;
}

void FilesTheme::watchConfig(const QString &path) {
    configPath_ = QFileInfo(path).absoluteFilePath();
    refreshWatchPaths();
    scheduleReload();
}

bool FilesTheme::parsePayload(const QByteArray &payload, Palette *palette, QString *reasonId) {
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(payload, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject()) {
        *reasonId = QStringLiteral("invalid-json");
        return false;
    }
    const QJsonObject root = document.object();
    if (root.value(QStringLiteral("schema")).toString() !=
        QStringLiteral("synapse.theme.current/v3")) {
        *reasonId = QStringLiteral("invalid-schema");
        return false;
    }
    const QString id = root.value(QStringLiteral("id")).toString();
    static const QRegularExpression idExpression(QStringLiteral("^[a-z0-9][a-z0-9-]{0,63}$"));
    const QJsonValue themeValue = root.value(QStringLiteral("theme"));
    if (!idExpression.match(id).hasMatch() || !themeValue.isObject()) {
        *reasonId = QStringLiteral("invalid-theme");
        return false;
    }
    const QJsonObject theme = themeValue.toObject();
    if (theme.value(QStringLiteral("id")).toString() != id ||
        !theme.value(QStringLiteral("palette")).isObject()) {
        *reasonId = QStringLiteral("invalid-theme");
        return false;
    }
    const QJsonObject colors = theme.value(QStringLiteral("palette")).toObject();
    Palette candidate;
    candidate.id = id;
    if (!parseColor(colors, "background", &candidate.background) ||
        !parseColor(colors, "surface", &candidate.surface) ||
        !parseColor(colors, "surfaceHover", &candidate.surfaceHover) ||
        !parseColor(colors, "border", &candidate.border) ||
        !parseColor(colors, "accent", &candidate.accent) ||
        !parseColor(colors, "text", &candidate.text) ||
        !parseColor(colors, "muted", &candidate.muted) ||
        !parseColor(colors, "urgent", &candidate.urgent)) {
        *reasonId = QStringLiteral("invalid-palette");
        return false;
    }
    *palette = candidate;
    reasonId->clear();
    return true;
}

QColor FilesTheme::contrastingText(const QColor &color) {
    const double luminance =
        0.2126 * color.redF() + 0.7152 * color.greenF() + 0.0722 * color.blueF();
    return luminance > 0.56 ? QColor(Qt::black) : QColor(Qt::white);
}

QColor FilesTheme::translucent(const QColor &color, int alpha) {
    QColor result = color;
    result.setAlpha(qBound(0, alpha, 255));
    return result;
}

void FilesTheme::setFailure(const QString &reasonId) {
    const bool changed = providerValid_ || reasonId_ != reasonId;
    providerValid_ = false;
    reasonId_ = reasonId;
    if (changed)
        emit statusChanged();
}

void FilesTheme::scheduleReload() { reloadTimer_.start(); }

void FilesTheme::refreshWatchPaths() {
    if (configPath_.isEmpty())
        return;
    const QStringList currentFiles = watcher_.files();
    const QStringList currentDirectories = watcher_.directories();
    if (!currentFiles.isEmpty())
        watcher_.removePaths(currentFiles);
    if (!currentDirectories.isEmpty())
        watcher_.removePaths(currentDirectories);
    const QFileInfo config(configPath_);
    if (config.exists() && config.isFile())
        (void)watcher_.addPath(config.absoluteFilePath());
    const QDir directory = config.absoluteDir();
    if (directory.exists())
        (void)watcher_.addPath(directory.absolutePath());
}
