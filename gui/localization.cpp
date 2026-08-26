// SPDX-License-Identifier: GPL-3.0-or-later
#include "localization.h"

#include <QCoreApplication>
#include <QLocale>
#include <QQmlApplicationEngine>

LocalizationManager::LocalizationManager(QObject *parent) : QObject(parent) {}

QString LocalizationManager::currentLocale() const { return currentLocale_; }

QStringList LocalizationManager::availableLocales() const {
    return {QStringLiteral("it_IT"), QStringLiteral("en_US")};
}

QString LocalizationManager::normalizedLocale(const QString &locale) const {
    const QString normalized = locale.trimmed().replace(QLatin1Char('-'), QLatin1Char('_'));
    if (normalized.startsWith(QStringLiteral("it"), Qt::CaseInsensitive))
        return QStringLiteral("it_IT");
    if (normalized.startsWith(QStringLiteral("en"), Qt::CaseInsensitive))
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
