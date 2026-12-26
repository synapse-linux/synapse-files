// SPDX-License-Identifier: MIT
workspace "Synapse Files" "CLI-first file manager for Synapse Linux with authoritative C11 core, three-pane ncursesw TUI, and unprivileged Qt 6 / QML GUI." {

    model {
        user = person "Desktop & Terminal User" "Browses directories, searches metadata, inspects archives/occupation, and runs guarded file mutations via CLI, TUI, or GUI."
        automation = person "Script / Automation Caller" "Invokes deterministic CLI commands with --format json and versioned synapse.files.*/v1 contracts."

        fs = softwareSystem "Linux Filesystem & Trash" "Local POSIX filesystems, /proc/self/mountinfo (NFS/SMB/SSHFS/WebDAV), and Freedesktop Trash storage." "External"
        themeProvider = softwareSystem "synapse-theme" "First-party theme provider emitting synapse.theme.current/v3 palettes over direct argv." "External"
        indexProvider = softwareSystem "synapse-files-index" "Optional independent C17 metadata index provider emitting synapse.files.search/v1 (streaming fallback when absent/unhealthy)." "External"
        viewers = softwareSystem "Owned External Viewers" "First-party Synapse Doc (Markdown/AsciiDoc/reST), Synapse Chart via fixed Foot argv (.synchart), and desktop opener." "External"
        coreLib = softwareSystem "libsynapse-core" "Released first-party C shared library (libsynapse-core.so.0) providing shared JSON/string/path helpers." "External"

        synapseFiles = softwareSystem "Synapse Files" "Guarded CLI/TUI and unprivileged Qt Quick file manager." {
            cliTui = container "synapse-files (CLI & TUI)" "Authoritative C11 executable combining cli/ dispatcher, tui/ three-pane ncursesw browser, and core/ domain modules." "C11, libsynapse-core, ncursesw, libarchive" {
                cliEntry = component "CLI Dispatcher (cli/main.c)" "Parses deterministic en_US subcommands, emits versioned JSON or text, enforces plan/apply confirmation." "C11"
                tuiBrowser = component "3-Pane TUI (tui/tui.c)" "Places, Files, and Preview ncursesw interface with semantic 256/ANSI/NO_COLOR palettes and guarded prompts." "C11, ncursesw"
                coreEngine = component "Authoritative Core (core/*)" "Directory listing, ops/Trash, libarchive safety, atomic batch-rename, bounded search, occupation, mountinfo parser." "C11, libarchive"
            }
            guiHost = container "synapse-files-gui (Qt Host)" "Unprivileged C++17 / Qt 6 bridge validating JSON contracts, owning canonical paths, confirmation tokens, icons, theme, typography, and 64-locale catalogs." "C++17, Qt 6 Core/Gui/Qml/Quick"
            qmlUi = container "QML Presentation Layer" "Presentation-only Qt Quick surfaces (Main, Workspace, GoTo, CommandPalette, ContextActions, RecursiveSearch) consuming typed models and opaque indexes." "QML, Qt Quick Controls 2"
            buildTools = container "Build-Time Verification & Asset Tools" "catalogs.py (64-locale allowlist/coverage check) and prepare-semantic-icons.py (pinned SHA-256 43-asset icon packer)." "Python 3, lrelease6, rcc"
        }

        user -> cliTui "Runs CLI subcommands or interactive TUI" "Terminal / PTY"
        user -> qmlUi "Interacts with desktop GUI or --workspace-preview" "Wayland / Qt Quick"
        automation -> cliTui "Executes read and plan/apply commands" "Direct argv / JSON stdout"

        qmlUi -> guiHost "Invokes typed slots with opaque row/action indexes and leaf names" "Qt Meta-Object / Models"
        guiHost -> cliTui "Spawns fixed direct-argv requests with timeouts and stdout caps" "QProcess / synapse.files.*/v1 JSON"
        guiHost -> themeProvider "Queries current --format json and watches config/state" "QProcess / synapse.theme.current/v3"
        guiHost -> indexProvider "Optionally queries indexed metadata before streaming fallback" "QProcess / synapse.files.search/v1"

        cliTui -> fs "Reads metadata, mountinfo, and executes guarded POSIX/renameat2/Trash ops" "POSIX syscalls / dir-fd"
        cliTui -> viewers "Launches owned document/chart viewers via fixed direct argv" "fork/exec (no shell)"
        cliTui -> coreLib "Uses shared JSON escaping and safe helpers" "Dynamic link (libsynapse-core.so.0)"
        buildTools -> guiHost "Generates locales.inc, compiled .qm catalogs, and embedded .qrc icons" "Make build pipeline"
    }

    views {
        systemContext synapseFiles "SystemContext" "Business and technical context for Synapse Files." {
            include *
            autoLayout
        }

        container synapseFiles "Containers" "Level 1 building blocks of Synapse Files." {
            include *
            autoLayout
        }

        component cliTui "CliTuiComponents" "Level 2 components inside the authoritative C11 binary." {
            include *
            autoLayout
        }

        styles {
            element "Person" {
                shape Person
                background "#0f4c81"
                color "#ffffff"
            }
            element "Software System" {
                background "#1f6fb2"
                color "#ffffff"
            }
            element "External" {
                background "#64748b"
                color "#ffffff"
            }
            element "Container" {
                background "#2b7ec4"
                color "#ffffff"
            }
            element "Component" {
                background "#0369a1"
                color "#ffffff"
            }
        }
    }
}
