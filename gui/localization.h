// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef SYNAPSE_FILES_GUI_LOCALIZATION_H
#define SYNAPSE_FILES_GUI_LOCALIZATION_H

#include <QObject>
#include <QStringList>
#include <QTranslator>

class QQmlApplicationEngine;

class LocalizationManager final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString currentLocale READ currentLocale NOTIFY currentLocaleChanged)
    Q_PROPERTY(QStringList availableLocales READ availableLocales CONSTANT)

public:
    explicit LocalizationManager(QObject *parent = nullptr);
    QString currentLocale() const;
    QStringList availableLocales() const;
    bool initialize(const QString &requestedLocale);
    void attachEngine(QQmlApplicationEngine *engine);

    Q_INVOKABLE bool setLocale(const QString &locale);

signals:
    void currentLocaleChanged();

private:
    QString normalizedLocale(const QString &locale) const;

    QTranslator translator_;
    QString currentLocale_;
    QQmlApplicationEngine *engine_ = nullptr;
};

#endif
