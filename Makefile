# SPDX-License-Identifier: MIT
CC ?= cc
CXX ?= c++
PREFIX ?= /usr
BINDIR ?= $(PREFIX)/bin
LIBDIR ?= $(PREFIX)/lib
DATADIR ?= $(PREFIX)/share
BUILD_DIR ?= build
VERSION := 0.2.0-alpha.20
CPPFLAGS ?= -D_FORTIFY_SOURCE=3
CFLAGS ?= -O2 -g -std=c11 -Wall -Wextra -Wpedantic -Werror -fstack-protector-strong -fPIE -march=x86-64 -mtune=generic
CXXFLAGS ?= -O2 -g -std=c++17 -Wall -Wextra -Wpedantic -Werror -fstack-protector-strong -fPIC -march=x86-64 -mtune=generic
LDFLAGS ?= -Wl,-z,relro,-z,now -pie
REPRO_FLAGS := -ffile-prefix-map=$(abspath $(BUILD_DIR))=build \
	-fdebug-prefix-map=$(abspath $(BUILD_DIR))=build \
	-fmacro-prefix-map=$(abspath $(BUILD_DIR))=build \
	-ffile-prefix-map=$(BUILD_DIR)=build \
	-fdebug-prefix-map=$(BUILD_DIR)=build \
	-fmacro-prefix-map=$(BUILD_DIR)=build \
	-ffile-prefix-map=$(CURDIR)=. -fdebug-prefix-map=$(CURDIR)=. -fmacro-prefix-map=$(CURDIR)=.
PKG_CONFIG ?= pkg-config
CORE_ROOT ?=
BUILD_GUI ?= auto
PACKAGES := ncursesw libarchive
GUI_PACKAGES := Qt6Core Qt6Gui Qt6Qml Qt6Quick Qt6QuickControls2
GUI_TEST_PACKAGES := Qt6Core Qt6Gui Qt6Test
VIEWPORT_TEST_PACKAGES := Qt6Core Qt6Gui Qt6Qml Qt6Quick
GUI_CXX_COMPAT := $(if $(findstring clang,$(shell $(CXX) --version 2>/dev/null)),-Wno-c++26-extensions,)
GUI_TEST_COMPAT := $(if $(findstring GCC,$(shell $(CXX) --version 2>/dev/null)),-Wno-sfinae-incomplete,)
QMAKE6 ?= qmake6
QT6_LIBEXECS := $(shell $(QMAKE6) -query QT_HOST_LIBEXECS 2>/dev/null)
MOC6 ?= $(QT6_LIBEXECS)/moc
RCC6 ?= $(QT6_LIBEXECS)/rcc
LRELEASE6 ?= lrelease6
SEMANTIC_ICONS_ROOT ?=
SEMANTIC_ICON_INDEX_SHA256 := 8477f31d6163055bac49c61e304024b66ed0adb5393d43f75f2727d6afce49f8
SEMANTIC_ICON_IDS := action-back action-batch-rename action-close action-command-palette \
	action-copy action-cut action-forward action-go-to action-grid-view action-hidden-hide \
	action-hidden-show action-language action-list-view action-more action-new-file \
	action-new-folder action-new-tab action-next-tab action-paste action-preview \
	action-previous-tab action-refresh action-rename action-save-layout action-search \
	action-sidebar action-split-pane action-swap-panes action-trash action-up file-archive \
	file-audio file-code file-config file-document file-drive file-executable file-folder \
	file-folder-open file-home file-image file-trash file-video
GUI_DEPS_AVAILABLE := $(shell $(PKG_CONFIG) --exists $(GUI_PACKAGES) >/dev/null 2>&1 \
	&& test -x "$(MOC6)" && test -x "$(RCC6)" && command -v "$(LRELEASE6)" >/dev/null 2>&1 \
	&& echo 1 || echo 0)
ifeq ($(BUILD_GUI),1)
ifeq ($(GUI_DEPS_AVAILABLE),0)
$(error BUILD_GUI=1 requires Qt 6 Core/Gui/Qml/Quick/QuickControls2 and Qt 6 moc/rcc/lrelease)
endif
GUI_ENABLED := 1
else ifeq ($(BUILD_GUI),0)
GUI_ENABLED := 0
else
GUI_ENABLED := $(GUI_DEPS_AVAILABLE)
endif
ifeq ($(strip $(CORE_ROOT)),)
CORE_CFLAGS := $(shell $(PKG_CONFIG) --cflags synapse-core)
CORE_LIBS := $(shell $(PKG_CONFIG) --libs synapse-core)
TEST_ENV :=
else
CORE_CFLAGS := -I$(CORE_ROOT)$(PREFIX)/include
CORE_LIBS := -L$(CORE_ROOT)$(LIBDIR) -lsynapse-core
TEST_ENV := LD_LIBRARY_PATH=$(CORE_ROOT)$(LIBDIR)
endif
CORE_REPRO_FLAGS = $(if $(strip $(CORE_ROOT)),-ffile-prefix-map=$(abspath $(CORE_ROOT))=core \
	-fdebug-prefix-map=$(abspath $(CORE_ROOT))=core \
	-fmacro-prefix-map=$(abspath $(CORE_ROOT))=core,)

SOURCES := cli/main.c tui/tui.c core/files_core.c core/synapse_files_ops.c core/synapse_files_archive.c \
	core/synapse_files_batch_rename.c core/synapse_files_search.c \
	core/synapse_files_occupation.c core/synapse_files_mounts.c
HEADERS := core/files_core.h core/synapse_files_ops.h core/synapse_files_archive.h tui/tui.h \
	core/synapse_files_batch_rename.h core/synapse_files_search.h \
	core/synapse_files_occupation.h core/synapse_files_mounts.h
LAYER_INCLUDES := -Icore -Itui
BINARY := $(BUILD_DIR)/synapse-files
TUI_MOUSE_TEST_BINARY := $(BUILD_DIR)/test-tui-mouse
TUI_SCROLL_TEST_BINARY := $(BUILD_DIR)/test-tui-scroll
TUI_DIR_COLOR_TEST_BINARY := $(BUILD_DIR)/test-tui-dir-color
# Il test include tui.c per raggiungere le sue funzioni statiche, quindi tui.c
# e il main CLI restano fuori dalla lista di link: altrimenti simboli duplicati.
TUI_MOUSE_SRCS := $(filter-out cli/main.c tui/tui.c,$(SOURCES))
TUI_SCROLL_SRCS := $(TUI_MOUSE_SRCS)
TUI_DIR_COLOR_SRCS := $(TUI_MOUSE_SRCS)
GUI_BINARY := $(BUILD_DIR)/synapse-files-gui
GUI_SOURCES := gui/main.cpp gui/backend.cpp gui/workspace.cpp gui/localization.cpp gui/theme.cpp \
	gui/typography.cpp
GUI_HEADERS := gui/backend.h gui/workspace.h gui/localization.h gui/theme.h gui/typography.h
GUI_MOC := $(BUILD_DIR)/moc_backend.cpp $(BUILD_DIR)/moc_workspace.cpp \
	$(BUILD_DIR)/moc_localization.cpp $(BUILD_DIR)/moc_theme.cpp
LOCALE_IDS := $(shell /usr/bin/python3 -c "import json;print(' '.join(v['synapseId'] for v in json.load(open('gui/i18n/locales.json'))['locales']))")
GUI_QM := $(addprefix $(BUILD_DIR)/i18n/synapse-files_,$(addsuffix .qm,$(LOCALE_IDS)))
SEMANTIC_ICON_DIR := $(BUILD_DIR)/semantic-icons/soft/96
SEMANTIC_ICON_INDEX := $(SEMANTIC_ICON_DIR)/consumer-index.json
SEMANTIC_ICON_FILES := $(addprefix $(SEMANTIC_ICON_DIR)/,$(addsuffix .png,$(SEMANTIC_ICON_IDS)))
GUI_QRC_FILE := $(BUILD_DIR)/resources.qrc
GUI_LOCALES_INC := gui/locales.inc
GUI_LOCALES_INVENTORY := gui/i18n/locales.json
GUI_RCC := $(BUILD_DIR)/qrc_resources.cpp
GUI_TEST_MOC := $(BUILD_DIR)/test_gui_backend.moc
GUI_TEST_BINARY := $(BUILD_DIR)/test-gui-backend
VIEWPORT_TEST_BINARY := $(BUILD_DIR)/test-tree-viewport
THEME_TEST_MOC := $(BUILD_DIR)/test_theme.moc
THEME_TEST_BINARY := $(BUILD_DIR)/test-theme
LOC_TEST_BINARY := $(BUILD_DIR)/test-localization
LOC_TEST_PACKAGES := Qt6Core Qt6Gui Qt6Test Qt6Qml
BATCH_TEST_BINARY := $(BUILD_DIR)/test-batch-rename
MOUNTS_TEST_BINARY := $(BUILD_DIR)/test-network-mounts
SEARCH_PROBE := $(BUILD_DIR)/bounded-search-probe
BENCHMARK_OUTPUT ?= .work/bounded-search-benchmark
BENCHMARK_REPETITIONS ?= 7
ALL_TARGETS := $(BINARY)
ifeq ($(GUI_ENABLED),1)
ALL_TARGETS += $(GUI_BINARY)
endif

.PHONY: all cli gui clean test test-tui-mouse test-tui-scroll test-tui-dir-color i18n-check benchmark-search install
all: $(ALL_TARGETS)
cli: $(BINARY)

gui:
ifeq ($(GUI_ENABLED),1)
	$(MAKE) --no-print-directory "$(GUI_BINARY)" BUILD_GUI=1 CORE_ROOT="$(CORE_ROOT)"
else
	@echo "synapse-files: Qt 6 GUI SDK unavailable" >&2; exit 1
endif

$(BUILD_DIR):
	install -d -m 0755 "$@"

$(BINARY): $(SOURCES) $(HEADERS) | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -DSYNAPSE_FILES_VERSION='"$(VERSION)"' $(CFLAGS) $(REPRO_FLAGS) \
		$(LAYER_INCLUDES) $(CORE_REPRO_FLAGS) $(CORE_CFLAGS) $$( $(PKG_CONFIG) --cflags $(PACKAGES) ) -o "$@" $(SOURCES) \
		$(LDFLAGS) $(CORE_LIBS) $$( $(PKG_CONFIG) --libs $(PACKAGES) )

$(BUILD_DIR)/moc_backend.cpp: gui/backend.h | $(BUILD_DIR)
	"$(MOC6)" -f backend.h -o "$@" "$<"

$(BUILD_DIR)/moc_workspace.cpp: gui/workspace.h | $(BUILD_DIR)
	"$(MOC6)" -f workspace.h -o "$@" "$<"

$(BUILD_DIR)/moc_localization.cpp: gui/localization.h | $(BUILD_DIR)
	"$(MOC6)" -f localization.h -o "$@" "$<"

$(BUILD_DIR)/moc_theme.cpp: gui/theme.h | $(BUILD_DIR)
	"$(MOC6)" -f theme.h -o "$@" "$<"

$(BUILD_DIR)/i18n/%.qm: gui/i18n/%.ts | $(BUILD_DIR)
	install -d -m 0755 "$(BUILD_DIR)/i18n"
	"$(LRELEASE6)" -silent -fail-on-unfinished -fail-on-invalid "$<" -qm "$@"

$(SEMANTIC_ICON_INDEX): tools/prepare-semantic-icons.py | $(BUILD_DIR)
	@test -n "$(strip $(SEMANTIC_ICONS_ROOT))" || { \
		echo 'GUI builds require the pinned SEMANTIC_ICONS_ROOT $(SEMANTIC_ICON_INDEX_SHA256)' >&2; exit 1; }
	/usr/bin/python3 tools/prepare-semantic-icons.py --input "$(abspath $(SEMANTIC_ICONS_ROOT))" \
		--output "$(abspath $(SEMANTIC_ICON_DIR))"

$(SEMANTIC_ICON_FILES): $(SEMANTIC_ICON_INDEX)
	@test -f "$@"

$(GUI_QRC_FILE): gui/qml/Main.qml gui/qml/Workspace.qml gui/qml/GoTo.qml \
		gui/qml/CommandPalette.qml gui/qml/ContextActions.qml \
		gui/qml/RecursiveSearch.qml $(GUI_QM) $(SEMANTIC_ICON_INDEX) $(SEMANTIC_ICON_FILES) | $(BUILD_DIR)
	printf '%s\n' '<!DOCTYPE RCC><RCC version="1.0"><qresource prefix="/">' \
		'<file alias="qml/Main.qml">$(abspath gui/qml/Main.qml)</file>' \
		'<file alias="qml/Workspace.qml">$(abspath gui/qml/Workspace.qml)</file>' \
		'<file alias="qml/GoTo.qml">$(abspath gui/qml/GoTo.qml)</file>' \
		'<file alias="qml/CommandPalette.qml">$(abspath gui/qml/CommandPalette.qml)</file>' \
		'<file alias="qml/ContextActions.qml">$(abspath gui/qml/ContextActions.qml)</file>' \
		'<file alias="qml/RecursiveSearch.qml">$(abspath gui/qml/RecursiveSearch.qml)</file>' \
		$(foreach loc,$(LOCALE_IDS),'<file alias="i18n/synapse-files_$(loc).qm">$(abspath $(BUILD_DIR)/i18n/synapse-files_$(loc).qm)</file>' \
		) \
		'<file alias="semantic-icons/consumer-index.json">$(abspath $(SEMANTIC_ICON_INDEX))</file>' \
		$(foreach icon,$(SEMANTIC_ICON_IDS),'<file alias="semantic-icons/soft/96/$(icon).png">$(abspath $(SEMANTIC_ICON_DIR)/$(icon).png)</file>' \
		) '</qresource></RCC>' >"$@"

$(GUI_RCC): $(GUI_QRC_FILE) | $(BUILD_DIR)
	"$(RCC6)" -o "$@" "$<"

$(GUI_BINARY): $(GUI_SOURCES) $(GUI_HEADERS) $(GUI_MOC) $(GUI_RCC) $(GUI_LOCALES_INC) $(BINARY) | $(BUILD_DIR)
	$(CXX) $(CPPFLAGS) -DSYNAPSE_FILES_VERSION='"$(VERSION)"' $(CXXFLAGS) $(REPRO_FLAGS) $(GUI_CXX_COMPAT) \
		-Igui $$( $(PKG_CONFIG) --cflags $(GUI_PACKAGES) ) -o "$@" \
		$(GUI_SOURCES) $(GUI_MOC) $(GUI_RCC) $(LDFLAGS) \
		$$( $(PKG_CONFIG) --libs $(GUI_PACKAGES) )

$(SEARCH_PROBE): tools/bounded-search-probe.c | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(REPRO_FLAGS) -o "$@" "$<" $(LDFLAGS)

$(BATCH_TEST_BINARY): tests/test_batch_rename.c core/synapse_files_batch_rename.c \
		core/synapse_files_batch_rename.h core/synapse_files_ops.h | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(REPRO_FLAGS) $(CORE_REPRO_FLAGS) $(CORE_CFLAGS) -Icore \
		-o "$@" tests/test_batch_rename.c core/synapse_files_batch_rename.c \
		$(LDFLAGS) $(CORE_LIBS)

$(MOUNTS_TEST_BINARY): tests/test_network_mounts.c core/synapse_files_mounts.c \
		core/synapse_files_mounts.h | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(REPRO_FLAGS) $(CORE_REPRO_FLAGS) $(CORE_CFLAGS) -Icore \
		-o "$@" tests/test_network_mounts.c core/synapse_files_mounts.c $(LDFLAGS)

$(GUI_TEST_MOC): tests/test_gui_backend.cpp | $(BUILD_DIR)
	"$(MOC6)" -o "$@" "$<"

$(THEME_TEST_MOC): tests/test_theme.cpp | $(BUILD_DIR)
	"$(MOC6)" -o "$@" "$<"

$(GUI_TEST_BINARY): tests/test_gui_backend.cpp gui/backend.cpp gui/backend.h gui/workspace.cpp gui/workspace.h \
		$(BUILD_DIR)/moc_backend.cpp $(BUILD_DIR)/moc_workspace.cpp $(GUI_TEST_MOC) $(BINARY) | $(BUILD_DIR)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(REPRO_FLAGS) $(GUI_CXX_COMPAT) $(GUI_TEST_COMPAT) -Igui -I$(BUILD_DIR) \
		$$( $(PKG_CONFIG) --cflags $(GUI_TEST_PACKAGES) ) -o "$@" \
		tests/test_gui_backend.cpp gui/backend.cpp gui/workspace.cpp \
		$(BUILD_DIR)/moc_backend.cpp $(BUILD_DIR)/moc_workspace.cpp \
		$(LDFLAGS) $$( $(PKG_CONFIG) --libs $(GUI_TEST_PACKAGES) )

$(VIEWPORT_TEST_BINARY): tests/test_tree_viewport.cpp gui/backend.cpp gui/backend.h \
		$(BUILD_DIR)/moc_backend.cpp $(BINARY) | $(BUILD_DIR)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(REPRO_FLAGS) $(GUI_CXX_COMPAT) -Igui -I$(BUILD_DIR) \
		$$( $(PKG_CONFIG) --cflags $(VIEWPORT_TEST_PACKAGES) ) -o "$@" \
		tests/test_tree_viewport.cpp gui/backend.cpp $(BUILD_DIR)/moc_backend.cpp \
		$(LDFLAGS) $$( $(PKG_CONFIG) --libs $(VIEWPORT_TEST_PACKAGES) )

$(LOC_TEST_BINARY): tests/test_localization.cpp gui/localization.cpp gui/localization.h \
		$(GUI_LOCALES_INC) $(BUILD_DIR)/moc_localization.cpp | $(BUILD_DIR)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(REPRO_FLAGS) $(GUI_CXX_COMPAT) $(GUI_TEST_COMPAT) \
		-Igui -I$(BUILD_DIR) $$( $(PKG_CONFIG) --cflags $(LOC_TEST_PACKAGES) ) -o "$@" \
		tests/test_localization.cpp gui/localization.cpp $(BUILD_DIR)/moc_localization.cpp \
		$(LDFLAGS) $$( $(PKG_CONFIG) --libs $(LOC_TEST_PACKAGES) )

$(THEME_TEST_BINARY): tests/test_theme.cpp gui/theme.cpp gui/theme.h gui/typography.cpp \
		gui/typography.h $(BUILD_DIR)/moc_theme.cpp $(THEME_TEST_MOC) | $(BUILD_DIR)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(REPRO_FLAGS) $(GUI_CXX_COMPAT) $(GUI_TEST_COMPAT) \
		-Igui -I$(BUILD_DIR) $$( $(PKG_CONFIG) --cflags $(GUI_TEST_PACKAGES) ) -o "$@" \
		tests/test_theme.cpp gui/theme.cpp gui/typography.cpp $(BUILD_DIR)/moc_theme.cpp \
		$(LDFLAGS) $$( $(PKG_CONFIG) --libs $(GUI_TEST_PACKAGES) )

$(TUI_MOUSE_TEST_BINARY): tests/test_tui_mouse.c $(TUI_MOUSE_SRCS) $(HEADERS) | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(REPRO_FLAGS) $(CORE_REPRO_FLAGS) \
		$(LAYER_INCLUDES) $(CORE_CFLAGS) $$( $(PKG_CONFIG) --cflags $(PACKAGES) ) -o "$@" \
		tests/test_tui_mouse.c $(TUI_MOUSE_SRCS) \
		$(LDFLAGS) $(CORE_LIBS) $$( $(PKG_CONFIG) --libs $(PACKAGES) )

# Test eseguibile senza il gate degli icone semantiche: la geometria del mouse
# e lo scroll dell'elenco non dipendono dal GUI e vanno affermati anche quando
# il GUI non e' buildabile.
$(TUI_SCROLL_TEST_BINARY): tests/test_tui_scroll.c $(TUI_SCROLL_SRCS) $(HEADERS) | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(REPRO_FLAGS) $(CORE_REPRO_FLAGS) \
		$(LAYER_INCLUDES) $(CORE_CFLAGS) $$( $(PKG_CONFIG) --cflags $(PACKAGES) ) -o "$@" \
		tests/test_tui_scroll.c $(TUI_SCROLL_SRCS) \
		$(LDFLAGS) $(CORE_LIBS) $$( $(PKG_CONFIG) --libs $(PACKAGES) )

# Anche i colori delle directory sono una decisione pura sui nomi: vanno
# affermati senza terminale e senza il gate degli icone semantiche.
$(TUI_DIR_COLOR_TEST_BINARY): tests/test_tui_dir_color.c $(TUI_DIR_COLOR_SRCS) $(HEADERS) | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(REPRO_FLAGS) $(CORE_REPRO_FLAGS) \
		$(LAYER_INCLUDES) $(CORE_CFLAGS) $$( $(PKG_CONFIG) --cflags $(PACKAGES) ) -o "$@" \
		tests/test_tui_dir_color.c $(TUI_DIR_COLOR_SRCS) \
		$(LDFLAGS) $(CORE_LIBS) $$( $(PKG_CONFIG) --libs $(PACKAGES) )

test-tui-mouse: $(TUI_MOUSE_TEST_BINARY)
	$(TEST_ENV) "$(abspath $(TUI_MOUSE_TEST_BINARY))"

test-tui-scroll: $(TUI_SCROLL_TEST_BINARY)
	$(TEST_ENV) "$(abspath $(TUI_SCROLL_TEST_BINARY))"

test-tui-dir-color: $(TUI_DIR_COLOR_TEST_BINARY)
	$(TEST_ENV) "$(abspath $(TUI_DIR_COLOR_TEST_BINARY))"

i18n-check:
	/usr/bin/python3 tools/catalogs.py --check

test: $(ALL_TARGETS) $(TUI_MOUSE_TEST_BINARY) $(TUI_SCROLL_TEST_BINARY) $(TUI_DIR_COLOR_TEST_BINARY) $(SEARCH_PROBE) $(BATCH_TEST_BINARY) $(MOUNTS_TEST_BINARY) \
		$(if $(filter 1,$(GUI_ENABLED)),$(GUI_TEST_BINARY) $(VIEWPORT_TEST_BINARY) $(THEME_TEST_BINARY) $(LOC_TEST_BINARY),)
	/usr/bin/python3 tools/catalogs.py --check
ifeq ($(GUI_ENABLED),1)
	/usr/bin/python3 tests/test_semantic_icons.py --pack "$(abspath $(SEMANTIC_ICONS_ROOT))"
endif
	$(TEST_ENV) "$(abspath $(TUI_MOUSE_TEST_BINARY))"
	$(TEST_ENV) "$(abspath $(TUI_SCROLL_TEST_BINARY))"
	$(TEST_ENV) "$(abspath $(TUI_DIR_COLOR_TEST_BINARY))"
	./tests/test_bounded_search.sh "$(abspath $(SEARCH_PROBE))"
	$(TEST_ENV) "$(abspath $(BATCH_TEST_BINARY))"
	"$(abspath $(MOUNTS_TEST_BINARY))"
	$(TEST_ENV) ./tests/run.sh "$(abspath $(BINARY))" \
		$(if $(filter 1,$(GUI_ENABLED)),"$(abspath $(GUI_BINARY))",)
ifeq ($(GUI_ENABLED),1)
	$(TEST_ENV) SYNAPSE_FILES_TEST_BACKEND="$(abspath $(BINARY))" "$(abspath $(GUI_TEST_BINARY))"
	$(TEST_ENV) LC_ALL=C.UTF-8 QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
		"$(abspath $(VIEWPORT_TEST_BINARY))" "$(abspath $(BINARY))"
	$(TEST_ENV) QT_QPA_PLATFORM=offscreen "$(abspath $(THEME_TEST_BINARY))"
	$(TEST_ENV) QT_QPA_PLATFORM=offscreen "$(abspath $(LOC_TEST_BINARY))"
endif

benchmark-search: $(SEARCH_PROBE)
	python3 tools/benchmark-bounded-search.py --probe "$(abspath $(SEARCH_PROBE))" \
		--output "$(abspath $(BENCHMARK_OUTPUT))" --repetitions "$(BENCHMARK_REPETITIONS)"

install: $(ALL_TARGETS)
	install -D -m 0755 "$(BINARY)" "$(DESTDIR)$(BINDIR)/synapse-files"
ifeq ($(GUI_ENABLED),1)
	install -D -m 0755 "$(GUI_BINARY)" "$(DESTDIR)$(BINDIR)/synapse-files-gui"
	install -D -m 0644 data/org.synapse.Files.desktop \
		"$(DESTDIR)$(DATADIR)/applications/org.synapse.Files.desktop"
	install -D -m 0644 gui/plugin.json \
		"$(DESTDIR)$(DATADIR)/synapse/plugins/synapse-files/plugin.json"
endif

clean:
	rm -rf "$(BUILD_DIR)"
