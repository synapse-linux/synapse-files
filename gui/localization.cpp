// SPDX-License-Identifier: MIT
#include "localization.h"

#include <QCoreApplication>
#include <QLocale>
#include <QQmlApplicationEngine>

#include "locales.inc"

LocalizationManager::LocalizationManager(QObject *parent) : QObject(parent) {}

QString LocalizationManager::currentLocale() const { return currentLocale_; }

QStringList LocalizationManager::availableLocales() const {
    QStringList locales;
    locales.reserve(kFilesLocaleCount);
    for (const char *id : kFilesLocales) locales.append(QString::fromLatin1(id));
    return locales;
}

QString LocalizationManager::normalizedLocale(const QString &locale) const {
    // Only bounded locale data reaches the fixed, embedded resource allowlist.
    const QString value = locale.trimmed().replace(QLatin1Char('-'), QLatin1Char('_'));
    if (value.size() > 64) return QStringLiteral("en_US");

    for (const char *id : kFilesLocales) {
        const QString candidate = QString::fromLatin1(id);
        if (value.compare(candidate, Qt::CaseInsensitive) == 0) return candidate;
    }
    // The pinned set carries bare base identifiers as well as specific regions.
    // Accept a base only where it names a catalog, never arbitrary prefix text.
    if (!value.contains(QLatin1Char('@'))) {
        for (const char *id : kFilesLocales) {
            const QString candidate = QString::fromLatin1(id);
            if (candidate.contains(QLatin1Char('@'))) continue;
            if (value.compare(QLocale(candidate).name(), Qt::CaseInsensitive) == 0)
                return candidate;
        }
    }
    // Region variants of an authored language keep their reviewed catalog rather
    // than dropping to English, so accepting the pinned set cannot regress them.
    if (value.startsWith(QStringLiteral("it"), Qt::CaseInsensitive))
        return QStringLiteral("it_IT");
    if (value.startsWith(QStringLiteral("en"), Qt::CaseInsensitive))
        return QStringLiteral("en_US");
    return QStringLiteral("en_US");
}

bool LocalizationManager::initialize(const QString &requestedLocale) {
    const QString requested = requestedLocale.isEmpty() ? QLocale::system().name() : requestedLocale;
    return setLocale(normalizedLocale(requested));
}

void LocalizationManager::attachEngine(QQmlApplicationEngine *engine) { engine_ = engine; }

bool LocalizationManager::setLocale(const QString &locale) {
    const QString selected = normalizedLocale(locale);
    if (selected == currentLocale_) return true;
    QCoreApplication::removeTranslator(&translator_);
    const QString resource = QStringLiteral(":/i18n/synapse-files_%1.qm").arg(selected);
    if (!translator_.load(resource)) {
        if (selected != QStringLiteral("en_US")
            && translator_.load(QStringLiteral(":/i18n/synapse-files_en_US.qm"))) {
            currentLocale_ = QStringLiteral("en_US");
        } else {
            currentLocale_.clear();
            return false;
        }
    } else {
        currentLocale_ = selected;
    }
    QCoreApplication::installTranslator(&translator_);
    if (engine_) engine_->retranslate();
    emit currentLocaleChanged();
    return true;
}
