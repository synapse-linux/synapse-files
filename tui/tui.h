/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef SYNAPSE_FILES_TUI_H
#define SYNAPSE_FILES_TUI_H

#include <synapse/core.h>
#include "files_core.h"
#include "synapse_files_ops.h"

#include "synapse_files_archive.h"
#include <time.h>
#include <sys/stat.h>

typedef enum {
    TUI_COLOR_FOLDER = 1,
    TUI_COLOR_LINK,
    TUI_COLOR_EXECUTABLE,
    TUI_COLOR_IMAGE,
    TUI_COLOR_ARCHIVE,
    TUI_COLOR_VIDEO,
    TUI_COLOR_CODE,
    TUI_COLOR_CONFIG,
    TUI_COLOR_DOCUMENT,
    TUI_COLOR_AUDIO,
    TUI_COLOR_DATABASE,
    TUI_COLOR_FONT,
    TUI_COLOR_PDF,
    TUI_COLOR_TRASH,
    TUI_COLOR_ACCENT,
    TUI_COLOR_MUTED,
    TUI_COLOR_MARKED
} tui_color_pair;

typedef enum {
    TUI_PALETTE_NONE,
    TUI_PALETTE_ANSI,
    TUI_PALETTE_256
} tui_palette;

typedef struct {
    const char *label;
    const char *unicode_icon;
    const char *nerd_icon;
    char path[SYNAPSE_PATH_MAX];
    tui_color_pair color_pair;
} place;

typedef enum {
    TUI_FOCUS_FILES,
    TUI_FOCUS_PLACES
} tui_focus;

typedef struct {
    char cwd[SYNAPSE_PATH_MAX];
    directory_model directory;
    size_t selected;
    size_t scroll;
    char filter[FILTER_MAX + 1];
    size_t filter_length;
    int filtering;
    int show_hidden;
    char message[256];
    place places[8];
    size_t place_count;
    size_t place_selected;
    size_t place_scroll;
    tui_focus focus;
    char **marked;
    size_t marked_count;
    size_t marked_capacity;
    char **clipboard;
    size_t clipboard_count;
    int clipboard_move;
    synapse_file_icon_style icon_style;
    tui_palette palette;
    char last_trash_id[256];
    const char *single_selection;
    int directory_truncated;
} browser;

/* Frontend ncurses. Definizione in tui/tui.c. */
int run_tui(const char *initial_path, int initial_hidden);

#endif
