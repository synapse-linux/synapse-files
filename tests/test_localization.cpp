// SPDX-License-Identifier: MIT
// Headless coverage for the pinned GUI locale allowlist and its normalization.
#include "localization.h"

#include <QCoreApplication>
#include <QSet>
#include <QStringList>

#include <cstdio>
#include <string>
#include <vector>

#include "locales.inc"

static int failures = 0;
static int checks = 0;

static void check(bool value, const char *name) {
    ++checks;
    if (!value) {
        std::fprintf(stderr, "FAIL: %s\n", name);
        ++failures;
    }
}

static void checkEquals(const QString &actual, const QString &expected, const char *name) {
    ++checks;
    if (actual != expected) {
        std::fprintf(stderr, "FAIL: %s (got '%s', want '%s')\n", name,
                     actual.toUtf8().constData(), expected.toUtf8().constData());
        ++failures;
    }
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const LocalizationManager localization;

    // The generated allowlist is the single source of truth for the GUI.
    check(kFilesLocaleCount == 64, "pinned locale count is 64");
    const QStringList available = localization.availableLocales();
    check(available.size() == kFilesLocaleCount, "availableLocales matches the allowlist size");
    check(QSet<QString>(available.cbegin(), available.cend()).size() == available.size(),
          "availableLocales has no duplicates");
    for (int index = 0; index < kFilesLocaleCount; ++index)
        checkEquals(available.at(index), QString::fromLatin1(kFilesLocales[index]),
                    "availableLocales preserves the pinned order");
    for (const char *required : {"en_US", "it_IT", "ar", "en_GB", "sr@latin", "zh_TW", "ast"})
        check(available.contains(QLatin1String(required)), "pinned catalog is available");

    // Authored catalogs keep their reviewed language.
    checkEquals(localization.normalizedLocale(QStringLiteral("it_IT")), QStringLiteral("it_IT"),
                "exact it_IT");
    checkEquals(localization.normalizedLocale(QStringLiteral("en_US")), QStringLiteral("en_US"),
                "exact en_US");
    checkEquals(localization.normalizedLocale(QStringLiteral("it-IT")), QStringLiteral("it_IT"),
                "hyphen separator is normalized");
    checkEquals(localization.normalizedLocale(QStringLiteral("IT_it")), QStringLiteral("it_IT"),
                "matching is case-insensitive");
    checkEquals(localization.normalizedLocale(QStringLiteral("  fr  ")), QStringLiteral("fr"),
                "surrounding space is trimmed");

    // A pinned region variant wins over the legacy authored-language prefix.
    checkEquals(localization.normalizedLocale(QStringLiteral("en_GB")), QStringLiteral("en_GB"),
                "pinned en_GB is not swallowed by the en prefix rule");
    checkEquals(localization.normalizedLocale(QStringLiteral("en-gb")), QStringLiteral("en_GB"),
                "pinned en_GB resolves through a hyphen");

    // Region variants of an authored language keep their reviewed catalog.
    checkEquals(localization.normalizedLocale(QStringLiteral("it_CH")), QStringLiteral("it_IT"),
                "unpinned it variant keeps the reviewed it_IT catalog");
    checkEquals(localization.normalizedLocale(QStringLiteral("en_AU")), QStringLiteral("en_US"),
                "unpinned en variant falls back to en_US");

    // Modifiers are matched only when they name a catalog.
    checkEquals(localization.normalizedLocale(QStringLiteral("sr@latin")),
                QStringLiteral("sr@latin"), "pinned modifier form resolves");
    checkEquals(localization.normalizedLocale(QStringLiteral("zh_TW")), QStringLiteral("zh_TW"),
                "traditional Chinese catalog resolves");

    // Unknown, empty and hostile input lands on the declared fallback.
    checkEquals(localization.normalizedLocale(QStringLiteral("zz")), QStringLiteral("en_US"),
                "unknown language falls back to en_US");
    checkEquals(localization.normalizedLocale(QString()), QStringLiteral("en_US"),
                "empty locale falls back to en_US");
    checkEquals(localization.normalizedLocale(QStringLiteral("   ")), QStringLiteral("en_US"),
                "blank locale falls back to en_US");

    // The hard invariant: normalization can only ever return a pinned catalog,
    // so the embedded resource path is always built from a constant.
    const std::vector<std::string> hostile = {
        "../it_IT", "it-evil", "ar@evil", "it_IT\n", "it_ZZ", "%L1", "/i18n/x", "..", "en_US;qm",
        "it_IT\u00e9", "C", "POSIX", "und", "x-klingon", "en_US@bogus", "zh", "sr", "es_MX",
        std::string(200, 'a'), std::string(64, 'a'), "", "\t\n\r", "it_IT/", "en_US\\"};
    for (const std::string &raw : hostile) {
        const QString probe = QString::fromUtf8(raw.c_str());
        const QString resolved = localization.normalizedLocale(probe);
        ++checks;
        if (!available.contains(resolved)) {
            std::fprintf(stderr, "FAIL: hostile input escaped the allowlist: '%s' -> '%s'\n",
                         raw.c_str(), resolved.toUtf8().constData());
            ++failures;
        }
    }
    checkEquals(localization.normalizedLocale(QStringLiteral("C")), QStringLiteral("en_US"),
                "C locale falls back to en_US");
    checkEquals(localization.normalizedLocale(QStringLiteral("POSIX")), QStringLiteral("en_US"),
                "POSIX locale falls back to en_US");
    checkEquals(localization.normalizedLocale(QString(200, QLatin1Char('a'))),
                QStringLiteral("en_US"), "oversized input falls back to en_US");

    std::printf("test localizzazione GUI: %d/%d\n", checks - failures, checks);
    return failures == 0 ? 0 : 1;
}
