// SPDX-License-Identifier: MIT
#include "theme.h"
#include "typography.h"

#include <QElapsedTimer>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

class ThemeTest final : public QObject {
    Q_OBJECT

  private:
    static bool writeProvider(const QString &path, const QByteArray &command) {
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
            return false;
        const QByteArray body = QByteArray("#!/bin/sh\nset -eu\n") + command + QByteArray("\n");
        if (file.write(body) != body.size())
            return false;
        file.close();
        return QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                                               QFileDevice::ExeOwner);
    }

    static QByteArray validPayload() {
        return QByteArrayLiteral(
            "{\"schema\":\"synapse.theme.current/v3\",\"id\":\"white\","
            "\"theme\":{\"id\":\"white\",\"ignoredPath\":\"/secret\",\"palette\":{"
            "\"background\":\"#FFFFFF\",\"surface\":\"#F5F5F5\","
            "\"surfaceHover\":\"#C0C0C0\",\"border\":\"#808080\","
            "\"accent\":\"#6E6E6E\",\"text\":\"#000000\","
            "\"muted\":\"#737373\",\"urgent\":\"#A42A2A\"}}}");
    }

  private slots:
    void globalTypographyUsesGenericMonospaceAndPreservesScale() {
        QFont base(QStringLiteral("Sans Serif"), 13, QFont::DemiBold);
        base.setItalic(true);
        const QFont font = SynapseTypography::interfaceFont(base);
        QCOMPARE(font.family(), QStringLiteral("monospace"));
        QCOMPARE(font.styleHint(), QFont::Monospace);
        QVERIFY(font.fixedPitch());
        QCOMPARE(font.pointSize(), 13);
        QCOMPARE(font.weight(), QFont::DemiBold);
        QVERIFY(font.italic());
    }

    void acceptsTypedV3AndDerivesContrast() {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString provider = temporary.path() + QStringLiteral("/theme-provider");
        const QByteArray command =
            QByteArray("printf '%s\\n' '") + validPayload() + QByteArray("'");
        QVERIFY(writeProvider(provider, command));
        FilesTheme theme(provider);
        QSignalSpy paletteChanged(&theme, &FilesTheme::paletteChanged);
        QVERIFY(theme.reload());
        QCOMPARE(theme.id(), QStringLiteral("white"));
        QCOMPARE(theme.background(), QColor(QStringLiteral("#ffffff")));
        QCOMPARE(theme.surfaceHover(), QColor(QStringLiteral("#c0c0c0")));
        QCOMPARE(theme.accent(), QColor(QStringLiteral("#6e6e6e")));
        QCOMPARE(theme.onAccent(), QColor(Qt::white));
        QCOMPARE(theme.onUrgent(), QColor(Qt::white));
        QCOMPARE(theme.accentSoft().alpha(), 72);
        QVERIFY(theme.providerValid());
        QVERIFY(theme.reasonId().isEmpty());
        QCOMPARE(theme.revision(), quint64(1));
        QCOMPARE(paletteChanged.size(), 1);
        QVERIFY(theme.reload());
        QCOMPARE(theme.revision(), quint64(1));
        QCOMPARE(paletteChanged.size(), 1);
    }

    void rejectsUnknownMajorAndRetainsLastPalette() {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString provider = temporary.path() + QStringLiteral("/theme-provider");
        QVERIFY(writeProvider(provider,
                              QByteArray("printf '%s\\n' '") + validPayload() + QByteArray("'")));
        FilesTheme theme(provider);
        QVERIFY(theme.reload());
        const QColor accepted = theme.background();
        QByteArray incompatible = validPayload();
        incompatible.replace("synapse.theme.current/v3", "synapse.theme.current/v4");
        QVERIFY(writeProvider(provider,
                              QByteArray("printf '%s\\n' '") + incompatible + QByteArray("'")));
        QVERIFY(!theme.reload());
        QVERIFY(!theme.providerValid());
        QCOMPARE(theme.reasonId(), QStringLiteral("invalid-schema"));
        QCOMPARE(theme.background(), accepted);
        QCOMPARE(theme.revision(), quint64(1));
    }

    void rejectsHostilePaletteAndBoundsOutputAndTime() {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString provider = temporary.path() + QStringLiteral("/theme-provider");
        QByteArray hostile = validPayload();
        hostile.replace("#FFFFFF", "red;rm -rf /");
        QVERIFY(
            writeProvider(provider, QByteArray("printf '%s\\n' '") + hostile + QByteArray("'")));
        FilesTheme theme(provider);
        QVERIFY(!theme.reload());
        QCOMPARE(theme.reasonId(), QStringLiteral("invalid-palette"));
        QCOMPARE(theme.id(), QStringLiteral("fallback"));

        QVERIFY(writeProvider(provider, QByteArrayLiteral("head -c 40000 /dev/zero | tr '\\0' x")));
        QVERIFY(!theme.reload());
        QCOMPARE(theme.reasonId(), QStringLiteral("output-too-large"));

        QVERIFY(writeProvider(provider, QByteArrayLiteral("sleep 3")));
        QElapsedTimer elapsed;
        elapsed.start();
        QVERIFY(!theme.reload());
        QVERIFY(elapsed.elapsed() < 2500);
        QCOMPARE(theme.reasonId(), QStringLiteral("provider-timeout"));
    }

    void watchedConfigReloadsThroughTheTypedProvider() {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString provider = temporary.path() + QStringLiteral("/theme-provider");
        const QString payloadPath = temporary.path() + QStringLiteral("/payload.json");
        const QString configPath = temporary.path() + QStringLiteral("/theme.conf");
        QFile payload(payloadPath);
        QVERIFY(payload.open(QIODevice::WriteOnly));
        QCOMPARE(payload.write(validPayload()), qint64(validPayload().size()));
        payload.close();
        QVERIFY(
            writeProvider(provider, QByteArray("cat '") + payloadPath.toUtf8() + QByteArray("'")));
        FilesTheme theme(provider);
        theme.watchConfig(configPath);
        QVERIFY(theme.reload());
        QCOMPARE(theme.id(), QStringLiteral("white"));

        QByteArray dark = validPayload();
        dark.replace("\"white\"", "\"kanagawa\"");
        dark.replace("#FFFFFF", "#1F1F28");
        QVERIFY(payload.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QCOMPARE(payload.write(dark), qint64(dark.size()));
        payload.close();
        QFile config(configPath);
        QVERIFY(config.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QCOMPARE(config.write("id=kanagawa\n"), qint64(12));
        config.close();
        QTRY_COMPARE_WITH_TIMEOUT(theme.id(), QStringLiteral("kanagawa"), 3000);
        QCOMPARE(theme.revision(), quint64(2));
        QVERIFY(theme.providerValid());
    }

    void watchSetupClosesInitialReloadRace() {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString provider = temporary.path() + QStringLiteral("/theme-provider");
        const QString payloadPath = temporary.path() + QStringLiteral("/payload.json");
        const QString configPath = temporary.path() + QStringLiteral("/theme.conf");
        QFile payload(payloadPath);
        QVERIFY(payload.open(QIODevice::WriteOnly));
        QCOMPARE(payload.write(validPayload()), qint64(validPayload().size()));
        payload.close();
        QVERIFY(
            writeProvider(provider, QByteArray("cat '") + payloadPath.toUtf8() + QByteArray("'")));

        FilesTheme theme(provider);
        QVERIFY(theme.reload());
        QCOMPARE(theme.id(), QStringLiteral("white"));

        QByteArray dark = validPayload();
        dark.replace("\"white\"", "\"matte-black\"");
        dark.replace("#FFFFFF", "#121212");
        QVERIFY(payload.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QCOMPARE(payload.write(dark), qint64(dark.size()));
        payload.close();

        theme.watchConfig(configPath);
        QTRY_COMPARE_WITH_TIMEOUT(theme.id(), QStringLiteral("matte-black"), 3000);
        QCOMPARE(theme.revision(), quint64(2));
        QVERIFY(theme.providerValid());
    }

    void unavailableProviderUsesBoundedFallback() {
        FilesTheme theme(QStringLiteral("/nonexistent/synapse-theme"));
        QVERIFY(!theme.reload());
        QVERIFY(!theme.providerValid());
        QCOMPARE(theme.reasonId(), QStringLiteral("provider-unavailable"));
        QCOMPARE(theme.id(), QStringLiteral("fallback"));
        QCOMPARE(theme.revision(), quint64(0));
    }
};

QTEST_MAIN(ThemeTest)
#include "test_theme.moc"
