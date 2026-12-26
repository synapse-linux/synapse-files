<!-- SPDX-License-Identifier: MIT -->
# ADR-0005: 64-Locale GUI Catalog Architecture and Deterministic `en_US` CLI

- **Status:** Accepted
- **Date:** 2026-10-19
- **Deciders:** Synapse Files maintainers

## Context

Synapse Linux localization policy mandates deterministic `en_US` human output for all first-party CLI and TUI tools, locale-neutral machine JSON contracts, and support for all 64 pinned CachyOS release locales in first-party GUIs with deterministic `en_US` fallback and no application-local language selector.

## Decision

1. Keep all `synapse-files` CLI/TUI prose and both executables' `--help`/`--version` outputs deterministic `en_US`, bypassing Qt's locale-sensitive CLI parser help before constructing `QGuiApplication` command-line output.
2. Keep all JSON schema keys, enums, action IDs, error IDs, and message IDs strictly locale-neutral and byte-identical across locales.
3. Pin the 64-locale inventory in `gui/i18n/locales.json` (verified by SHA-256 in `tools/catalogs.py`), generate the compile-time allowlist `gui/locales.inc`, and embed all 64 compiled `.qm` catalogs (272 `synapse.files.*` IDs each) in the GUI Qt resource bundle.
4. Select the GUI locale exclusively from the managed session or validated `--locale` startup argument (no visible in-app language picker); hostile or unknown locale strings always normalize inside the 64-entry allowlist or fall back to `en_US`.
5. Track translation completeness honestly in `gui/i18n/coverage.json` (`en_US` and `it_IT` authored; 62 explicit `en_US` development fallbacks; `productionComplete: false`).

## Consequences

- **Positive:** Resource lookup paths are built solely from compile-time allowlist constants (verified by 115/115 headless checks in `test_localization.cpp`), preventing path traversal via `LC_ALL`/`LANG`/`--locale`.
- **Positive:** Adding reviewed human translations for the remaining 62 locales requires updating `.ts` catalogs and `coverage.json` without changing C++ or QML code.
- **Negative:** All 62 fallback locales currently display `en_US` strings until human-reviewed translations are authored and promoted.
