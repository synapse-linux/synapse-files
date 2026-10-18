/* SPDX-License-Identifier: MIT */
#define _POSIX_C_SOURCE 200809L

#include <synapse/core.h>

#include "tui.h"
#include "files_core.h"
#include "synapse_files_ops.h"
#include "synapse_files_archive.h"
#include "synapse_files_search.h"
#include "synapse_files_mounts.h"
#include "synapse_files_occupation.h"
#include "synapse_files_batch_rename.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <langinfo.h>
#include <locale.h>
#include <ncurses.h>
#include <panel.h>
#include <pwd.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static void add_mounted_place(browser *state, const char *label, const char *unicode_icon,
                              const char *nerd_icon, tui_color_pair color_pair,
                              const char *path) {
    if (!path || state->place_count >= sizeof(state->places) / sizeof(state->places[0])) return;
    place *item = &state->places[state->place_count++];
    int written = snprintf(item->label, sizeof(item->label), "%s", label);
    if (written < 0 || (size_t)written >= sizeof(item->label)) {
        state->place_count--;
        return;
    }
    item->unicode_icon = unicode_icon;
    item->nerd_icon = nerd_icon;
    item->color_pair = color_pair;
    snprintf(item->path, sizeof(item->path), "%s", path);
}

static void add_place(browser *state, const char *label, const char *unicode_icon,
                      const char *nerd_icon, tui_color_pair color_pair, const char *path) {
    struct stat info;
    if (!path || stat(path, &info) != 0 || !S_ISDIR(info.st_mode)) return;
    add_mounted_place(state, label, unicode_icon, nerd_icon, color_pair, path);
}

static void initialize_places(browser *state) {
    const char *home = getenv("HOME");
    char path[SYNAPSE_PATH_MAX];
    add_place(state, "Home", "⌂", "", TUI_COLOR_ACCENT, home);
    if (home) {
        snprintf(path, sizeof(path), "%s/Desktop", home); add_place(state, "Desktop", "▦", "󰍹", TUI_COLOR_FOLDER, path);
        snprintf(path, sizeof(path), "%s/Documents", home); add_place(state, "Documents", "≡", "󰲃", TUI_COLOR_DOCUMENT, path);
        snprintf(path, sizeof(path), "%s/Downloads", home); add_place(state, "Download", "↓", "󰉍", TUI_COLOR_EXECUTABLE, path);
        snprintf(path, sizeof(path), "%s/Pictures", home); add_place(state, "Pictures", "▧", "󰉏", TUI_COLOR_IMAGE, path);
    }
    add_place(state, "Root", "◆", "󰆍", TUI_COLOR_FOLDER, "/");
    const char *data = getenv("XDG_DATA_HOME");
    if (data && data[0] == '/') snprintf(path, sizeof(path), "%s/Trash/files", data);
    else if (home) snprintf(path, sizeof(path), "%s/.local/share/Trash/files", home);
    else path[0] = '\0';
    if (path[0]) (void)synapse_mkdir_p(path, 0700);
    add_place(state, "Trash", "♲", "󰩺", TUI_COLOR_TRASH, path);
    add_place(state, "Temporary", "◇", "󰪺", TUI_COLOR_CONFIG, "/tmp");
    synapse_network_share shares[SYNAPSE_NETWORK_SHARE_LIMIT];
    size_t count = 0;
    int truncated = 0;
    if (synapse_files_read_network_mounts("/proc/self/mountinfo", shares,
                                         SYNAPSE_NETWORK_SHARE_LIMIT,
                                         &count, &truncated) == 0) {
        for (size_t index = 0; index < count; ++index)
            add_mounted_place(state, shares[index].label, "◇", "󰡰", TUI_COLOR_ACCENT,
                              shares[index].path);
    }
    (void)truncated;
}

static void sync_place_selection(browser *state) {
    for (size_t i = 0; i < state->place_count; i++) {
        if (strcmp(state->cwd, state->places[i].path) == 0) {
            state->place_selected = i;
            return;
        }
    }
    if (state->place_selected >= state->place_count) state->place_selected = 0;
}

static int browser_reload(browser *state) {
    if (load_directory(&state->directory, state->cwd, state->filter, state->show_hidden,
                       DIRECTORY_SCAN_LIMIT, &state->directory_truncated) != 0) {
        snprintf(state->message, sizeof(state->message), "Error: %s", strerror(errno));
        return -1;
    }
    if (state->directory_truncated)
        snprintf(state->message, sizeof(state->message), "View limited to %u items", DIRECTORY_SCAN_LIMIT);
    if (state->selected >= state->directory.count) state->selected = state->directory.count ? state->directory.count - 1 : 0;
    if (state->scroll > state->selected) state->scroll = state->selected;
    return 0;
}

static int path_index(char *const *items, size_t count, const char *path) {
    for (size_t i = 0; i < count; i++) if (strcmp(items[i], path) == 0) return (int)i;
    return -1;
}

static void string_list_clear(char ***items, size_t *count) {
    for (size_t i = 0; i < *count; i++) free((*items)[i]);
    free(*items);
    *items = NULL;
    *count = 0;
}

static int marked_push(browser *state, const char *path) {
    if (path_index(state->marked, state->marked_count, path) >= 0) return 0;
    if (state->marked_count == state->marked_capacity) {
        size_t next = state->marked_capacity ? state->marked_capacity * 2 : 16;
        char **grown = realloc(state->marked, next * sizeof(*grown));
        if (!grown) return -1;
        state->marked = grown;
        state->marked_capacity = next;
    }
    state->marked[state->marked_count] = strdup(path);
    if (!state->marked[state->marked_count]) return -1;
    state->marked_count++;
    return 0;
}

static void toggle_mark(browser *state) {
    if (!state->directory.count || state->selected >= state->directory.count) return;
    const char *path = state->directory.items[state->selected].path;
    int index = path_index(state->marked, state->marked_count, path);
    if (index >= 0) {
        free(state->marked[index]);
        memmove(&state->marked[index], &state->marked[index + 1],
                (state->marked_count - (size_t)index - 1) * sizeof(*state->marked));
        state->marked_count--;
    } else if (marked_push(state, path) != 0) {
        snprintf(state->message, sizeof(state->message), "Selection error: %s", strerror(errno));
    }
}

static void clear_marks(browser *state) {
    string_list_clear(&state->marked, &state->marked_count);
    state->marked_capacity = 0;
}

static void clear_clipboard(browser *state) {
    string_list_clear(&state->clipboard, &state->clipboard_count);
    state->clipboard_move = 0;
}

static int selected_paths(browser *state, const char ***paths, size_t *count) {
    if (state->marked_count) {
        *paths = (const char **)state->marked;
        *count = state->marked_count;
        return 0;
    }
    if (!state->directory.count || state->selected >= state->directory.count) return -1;
    state->single_selection = state->directory.items[state->selected].path;
    *paths = &state->single_selection;
    *count = 1;
    return 0;
}

static int tui_pair_available(const browser *state, tui_color_pair pair) {
    return state->palette != TUI_PALETTE_NONE && pair > 0 && (int)pair < COLOR_PAIRS;
}

static chtype tui_attributes(const browser *state, tui_color_pair pair, chtype attributes) {
    return attributes | (tui_pair_available(state, pair) ? COLOR_PAIR(pair) : 0);
}

static void panel_title(WINDOW *window, const browser *state, const char *title,
                        int focused, tui_color_pair pair) {
    box(window, 0, 0);
    chtype attributes = tui_attributes(state, pair, A_BOLD | (focused ? A_REVERSE : 0));
    wattron(window, attributes);
    mvwprintw(window, 0, 2, " %s ", title);
    wattroff(window, attributes);
}

static void truncate_text(char *text, int width) {
    if (width <= 0) { text[0] = '\0'; return; }
    size_t length = strlen(text);
    if ((int)length <= width) return;
    if (width < 2) { text[0] = '\0'; return; }
    text[width - 1] = '\0';
}

static void draw_places(WINDOW *window, browser *state) {
    int height, width;
    getmaxyx(window, height, width);
    panel_title(window, state, "Places", state->focus == TUI_FOCUS_PLACES,
                TUI_COLOR_ACCENT);
    int visible = height - 2;
    if (visible <= 0) return;
    if (state->place_selected < state->place_scroll) state->place_scroll = state->place_selected;
    if (state->place_selected >= state->place_scroll + (size_t)visible)
        state->place_scroll = state->place_selected - (size_t)visible + 1;
    for (int row = 0; row < visible; row++) {
        size_t i = state->place_scroll + (size_t)row;
        if (i >= state->place_count) break;
        char label[128];
        const char *icon = state->icon_style == SYNAPSE_FILE_ICONS_NERD
            ? state->places[i].nerd_icon
            : (state->icon_style == SYNAPSE_FILE_ICONS_UNICODE ? state->places[i].unicode_icon : ">");
        snprintf(label, sizeof(label), "%s", state->places[i].label);
        truncate_text(label, width - 6);
        int selected = state->focus == TUI_FOCUS_PLACES && i == state->place_selected;
        int active = strcmp(state->cwd, state->places[i].path) == 0;
        const char *marker = active
            ? (state->icon_style == SYNAPSE_FILE_ICONS_ASCII ? "*" : "•") : " ";
        chtype marker_attributes = tui_attributes(state, TUI_COLOR_MARKED, A_BOLD);
        wattron(window, marker_attributes);
        mvwaddstr(window, row + 1, 1, marker);
        wattroff(window, marker_attributes);
        chtype icon_attributes = tui_attributes(state, state->places[i].color_pair,
                                                 A_BOLD | (selected ? A_UNDERLINE : 0));
        wattron(window, icon_attributes);
        mvwaddstr(window, row + 1, 3, icon);
        wattroff(window, icon_attributes);
        chtype label_attributes = selected ? (A_BOLD | A_REVERSE)
            : (active ? (A_BOLD | A_UNDERLINE) : A_NORMAL);
        wattron(window, label_attributes);
        mvwaddnstr(window, row + 1, 5, label, width - 6);
        wattroff(window, label_attributes);
    }
}

static int extension_in(const char *name, const char *const *extensions, size_t count) {
    const char *dot = strrchr(name, '.');
    const char *extension = dot && dot[1] ? dot + 1 : "";
    for (size_t i = 0; i < count; i++) if (synapse_ascii_casecmp(extension, extensions[i]) == 0) return 1;
    return 0;
}

/* Nomi di directory reali: sono dati confrontati, non presentazione, quindi
 * restano locale-neutrali e includono le varianti XDG in italiano. Le etichette
 * mostrate all'utente seguono invece la politica en_US. */
static tui_color_pair dir_color_for_name(const char *name) {
    if (synapse_ascii_casecmp(name, "Pictures") == 0
        || synapse_ascii_casecmp(name, "Immagini") == 0) return TUI_COLOR_IMAGE;
    if (synapse_ascii_casecmp(name, "Music") == 0
        || synapse_ascii_casecmp(name, "Musica") == 0) return TUI_COLOR_AUDIO;
    if (synapse_ascii_casecmp(name, "Videos") == 0
        || synapse_ascii_casecmp(name, "Video") == 0) return TUI_COLOR_VIDEO;
    if (synapse_ascii_casecmp(name, "Documents") == 0
        || synapse_ascii_casecmp(name, "Documenti") == 0) return TUI_COLOR_DOCUMENT;
    if (synapse_ascii_casecmp(name, "Downloads") == 0
        || synapse_ascii_casecmp(name, "Download") == 0) return TUI_COLOR_EXECUTABLE;
    if (strcmp(name, ".config") == 0) return TUI_COLOR_CONFIG;
    if (strcmp(name, ".git") == 0 || synapse_ascii_casecmp(name, "src") == 0)
        return TUI_COLOR_CODE;
    return TUI_COLOR_FOLDER;
}

static tui_color_pair entry_color_pair(const file_entry *entry) {
    if (S_ISDIR(entry->info.st_mode)) return dir_color_for_name(entry->name);
    if (S_ISLNK(entry->info.st_mode)) return TUI_COLOR_LINK;
    if (!S_ISREG(entry->info.st_mode)) return TUI_COLOR_MUTED;
    if (entry->info.st_mode & 0111) return TUI_COLOR_EXECUTABLE;

    const char *semantic = synapse_file_semantic_icon(entry->name, entry->info.st_mode);
    if (strcmp(semantic, "image-x-generic") == 0) return TUI_COLOR_IMAGE;
    if (strcmp(semantic, "package-x-generic") == 0) return TUI_COLOR_ARCHIVE;
    if (strcmp(semantic, "audio-x-generic") == 0) return TUI_COLOR_AUDIO;
    if (strcmp(semantic, "video-x-generic") == 0) return TUI_COLOR_VIDEO;

    static const char *const code[] = {"c", "h", "cpp", "cc", "hpp", "rs", "go", "py", "js", "mjs", "ts", "tsx", "jsx", "qml", "sh", "bash", "zsh", "html", "htm", "css"};
    static const char *const config[] = {"json", "jsonc", "toml", "yaml", "yml", "ini", "conf", "lock"};
    static const char *const documents[] = {"txt", "md", "markdown", "epub", "doc", "docx", "odt", "xls", "xlsx", "ods", "ppt", "pptx"};
    static const char *const databases[] = {"db", "sqlite", "sqlite3", "sql"};
    static const char *const fonts[] = {"ttf", "otf", "woff", "woff2"};
    static const char *const pdf[] = {"pdf"};
    if (extension_in(entry->name, code, sizeof(code) / sizeof(code[0]))
        || synapse_ascii_casecmp(entry->name, "Makefile") == 0
        || synapse_ascii_casecmp(entry->name, "Dockerfile") == 0) return TUI_COLOR_CODE;
    if (extension_in(entry->name, config, sizeof(config) / sizeof(config[0]))) return TUI_COLOR_CONFIG;
    if (extension_in(entry->name, pdf, sizeof(pdf) / sizeof(pdf[0]))) return TUI_COLOR_PDF;
    if (extension_in(entry->name, databases, sizeof(databases) / sizeof(databases[0]))) return TUI_COLOR_DATABASE;
    if (extension_in(entry->name, fonts, sizeof(fonts) / sizeof(fonts[0]))) return TUI_COLOR_FONT;
    if (extension_in(entry->name, documents, sizeof(documents) / sizeof(documents[0]))) return TUI_COLOR_DOCUMENT;
    return TUI_COLOR_MUTED;
}

/* Titolo e scroll dell'elenco file: estratti da draw_files. Il calcolo dello
 * scroll e' una funzione pura perche' e' una decisione, non disegno: un errore
 * di clamp non emerge dai flussi del terminale se non in condizioni di bordo, e
 * qui puo' essere affermato senza terminale. */
static void files_title(const browser *state, char *title, size_t title_size) {
    const char *base = strrchr(state->cwd, '/');
    snprintf(title, title_size, "%.220s%s", base && base[1] ? base + 1 : state->cwd,
             state->filter[0] ? " | search" : "");
}

static size_t files_scroll_for(size_t selected, size_t scroll, int visible) {
    if (selected < scroll) scroll = selected;
    if (selected >= scroll + (size_t)visible) scroll = selected - (size_t)visible + 1;
    return scroll;
}

static void draw_file_row(WINDOW *window, int row, int width, size_t index, browser *state) {
        file_entry *entry = &state->directory.items[index];
        char size_text[32];
        human_size(entry->info.st_size, size_text, sizeof(size_text));
        const char *icon = synapse_file_tui_icon(entry->name, entry->info.st_mode, state->icon_style);
        int marked = path_index(state->marked, state->marked_count, entry->path) >= 0;
        const char *mark = marked
            ? (state->icon_style == SYNAPSE_FILE_ICONS_ASCII ? "+" : "✓") : " ";
        int selected = index == state->selected;
        int show_size = !S_ISDIR(entry->info.st_mode) && width > 24;
        int name_capacity = show_size ? width - 16 : width - 6;
        if (name_capacity < 1) name_capacity = 1;
        char name[SYNAPSE_PATH_MAX + 1];
        snprintf(name, sizeof(name), "%s", entry->name);
        truncate_text(name, name_capacity);

        chtype mark_attributes = tui_attributes(state,
            marked ? TUI_COLOR_MARKED : TUI_COLOR_MUTED, marked ? A_BOLD : A_NORMAL);
        wattron(window, mark_attributes);
        mvwaddstr(window, row + 1, 1, mark);
        wattroff(window, mark_attributes);

        tui_color_pair pair = entry_color_pair(entry);
        chtype icon_attributes = tui_attributes(state, pair,
            A_BOLD | (selected ? A_UNDERLINE : 0));
        wattron(window, icon_attributes);
        mvwaddstr(window, row + 1, 3, icon);
        wattroff(window, icon_attributes);

        chtype name_attributes = selected
            ? (state->focus == TUI_FOCUS_FILES ? (A_REVERSE | A_BOLD) : A_BOLD)
            : A_NORMAL;
        wattron(window, name_attributes);
        if (selected && state->focus == TUI_FOCUS_FILES)
            mvwhline(window, row + 1, 5, ' ', name_capacity);
        mvwaddnstr(window, row + 1, 5, name, name_capacity);
        wattroff(window, name_attributes);

        if (show_size) {
            chtype size_attributes = selected && state->focus == TUI_FOCUS_FILES
                ? (A_REVERSE | A_BOLD) : A_DIM;
            wattron(window, size_attributes);
            mvwaddnstr(window, row + 1, width - 10, size_text, 9);
            wattroff(window, size_attributes);
        }
}

static void draw_files(WINDOW *window, browser *state) {
    int height, width;
    getmaxyx(window, height, width);
    char title[256];
    files_title(state, title, sizeof(title));
    panel_title(window, state, title, state->focus == TUI_FOCUS_FILES,
                TUI_COLOR_ACCENT);
    int visible = height - 2;
    if (visible <= 0) return;
    if (!state->directory.count) {
        const char *empty = state->show_hidden
            ? " Empty directory"
            : " No visible files | press . to show hidden files";
        mvwaddnstr(window, 2, 1, empty, width - 2);
        return;
    }
    state->scroll = files_scroll_for(state->selected, state->scroll, visible);

    for (int row = 0; row < visible; row++) {
        size_t index = state->scroll + (size_t)row;
        if (index >= state->directory.count) break;
        draw_file_row(window, row, width, index, state);
    }
}
static void preview_line(WINDOW *window, int row, int width, const char *label, const char *value) {
    if (row >= getmaxy(window) - 1) return;
    char line[SYNAPSE_PATH_MAX + 128];
    snprintf(line, sizeof(line), "%s%s", label, value ? value : "");
    truncate_text(line, width - 2);
    mvwaddnstr(window, row, 1, line, width - 2);
}

/* Intestazione, archivio e contenuto del pannello Preview: estratti da
 * draw_preview. I `return;` del ramo archivio diventano `return 1`, cioe'
 * "contenuto gia' disegnato": il codice originale usciva dalla funzione intera
 * dopo aver disegnato l'archivio, e questo e' l'unico modo di conservarlo. */
static void preview_identity(WINDOW *window, int width, const browser *state,
                             const file_entry *entry) {
    char size_text[64];
    human_size(entry->info.st_size, size_text, sizeof(size_text));
    preview_line(window, 1, width, "Name: ", entry->name);
    preview_line(window, 2, width, "Type: ", file_kind(entry->info.st_mode));
    mvwaddnstr(window, 3, 1, "Icon:", width - 2);
    const char *preview_icon = synapse_file_tui_icon(entry->name, entry->info.st_mode,
                                                      state->icon_style);
    chtype preview_icon_attributes = tui_attributes(state, entry_color_pair(entry), A_BOLD);
    wattron(window, preview_icon_attributes);
    mvwaddstr(window, 3, 8, preview_icon);
    wattroff(window, preview_icon_attributes);
    mvwaddnstr(window, 3, 10, synapse_file_semantic_icon(entry->name, entry->info.st_mode),
                width > 11 ? width - 11 : 0);
    preview_line(window, 4, width, "Size: ", size_text);
    char permissions[10];
    permission_text(entry->info.st_mode, permissions);
    preview_line(window, 5, width, "Permissions: ", permissions);

    char modified[64] = "-";
    struct tm local;
    if (localtime_r(&entry->info.st_mtime, &local)) strftime(modified, sizeof(modified), "%Y-%m-%d %H:%M", &local);
    preview_line(window, 6, width, "Modified: ", modified);
}

static int preview_archive(WINDOW *window, int width, int height, const file_entry *entry) {
    (void)height;
    if (strcmp(synapse_file_semantic_icon(entry->name, entry->info.st_mode), "package-x-generic") == 0) {
        synapse_archive_preview archive_preview;
        char archive_error[256] = "";
        if (synapse_archive_preview_read(entry->path, &archive_preview,
                                         archive_error, sizeof(archive_error)) == 0) {
            char format[192], totals[128];
            snprintf(format, sizeof(format), "%s · %s", archive_preview.format, archive_preview.filter);
            off_t bounded_total = archive_preview.total_bytes > (uint64_t)INT64_MAX
                ? (off_t)INT64_MAX : (off_t)archive_preview.total_bytes;
            human_size(bounded_total, totals, sizeof(totals));
            preview_line(window, 8, width, "Archive: ", format);
            char count_text[256];
            snprintf(count_text, sizeof(count_text), "%zu%s | %s | unsafe: %zu",
                     archive_preview.entry_count, archive_preview.truncated ? "+" : "",
                     totals, archive_preview.unsafe_count);
            preview_line(window, 9, width, "Items: ", count_text);
            int row = 11;
            for (size_t i = 0; i < archive_preview.item_count && row < height - 1; i++) {
                truncate_text(archive_preview.items[i], width - 4);
                mvwaddnstr(window, row++, 2, archive_preview.items[i], width - 4);
            }
            return 1;
        }
    }

    return 0;
}

static void preview_content(WINDOW *window, int width, int height, const file_entry *entry) {
    size_t size = 0;
    char *content = synapse_read_file(entry->path, PREVIEW_LIMIT, &size);
    if (!content) {
        preview_line(window, 8, width, "", strerror(errno));
        return;
    }
    if (looks_binary((const unsigned char *)content, size)) {
        preview_line(window, 8, width, "", "Binary file | press Enter to open");
        free(content);
        return;
    }
    int row = 8;
    char *save = NULL;
    for (char *line = strtok_r(content, "\n", &save); line && row < height - 1; line = strtok_r(NULL, "\n", &save)) {
        for (char *cursor = line; *cursor; cursor++) if ((unsigned char)*cursor < 0x20 && *cursor != '\t') *cursor = ' ';
        truncate_text(line, width - 2);
        mvwaddnstr(window, row++, 1, line, width - 2);
    }
    free(content);
}

static void draw_preview(WINDOW *window, const browser *state) {
    int height, width;
    getmaxyx(window, height, width);
    panel_title(window, state, "Preview", 0, TUI_COLOR_IMAGE);
    if (!state->directory.count || state->selected >= state->directory.count) {
        preview_line(window, 2, width, "", "No item selected");
        return;
    }
    const file_entry *entry = &state->directory.items[state->selected];
    preview_identity(window, width, state, entry);
    if (!S_ISREG(entry->info.st_mode) || height <= 9) return;
    if (preview_archive(window, width, height, entry)) return;
    preview_content(window, width, height, entry);
}
static void draw_footer(const browser *state) {
    int row = LINES - 1;
    move(row, 0);
    clrtoeol();
    if (state->filtering) {
        printw(" Search: %s_", state->filter);
    } else {
        addstr(" [");
        chtype focus_attributes = tui_attributes(state, TUI_COLOR_ACCENT, A_BOLD);
        attron(focus_attributes);
        addstr(state->focus == TUI_FOCUS_PLACES ? "Places" : "File");
        attroff(focus_attributes);
        printw("] %zu/%zu  selected:%zu  %s  [Tab] pane  [?] help  [Space] mark  [q] quit",
               state->directory.count ? state->selected + 1 : 0, state->directory.count,
               state->marked_count, state->message[0] ? state->message : state->cwd);
    }
}

static int change_directory(browser *state, const char *path) {
    char resolved[SYNAPSE_PATH_MAX];
    if (!realpath(path, resolved)) {
        snprintf(state->message, sizeof(state->message), "Error: %s", strerror(errno));
        return -1;
    }
    struct stat info;
    if (stat(resolved, &info) != 0 || !S_ISDIR(info.st_mode)) {
        snprintf(state->message, sizeof(state->message), "Not a directory");
        return -1;
    }
    snprintf(state->cwd, sizeof(state->cwd), "%s", resolved);
    state->selected = 0;
    state->scroll = 0;
    state->filter[0] = '\0';
    state->filter_length = 0;
    state->message[0] = '\0';
    int result = browser_reload(state);
    if (result == 0) sync_place_selection(state);
    return result;
}

static void enter_selected(browser *state) {
    if (!state->directory.count) return;
    file_entry *entry = &state->directory.items[state->selected];
    struct stat target;
    if (S_ISDIR(entry->info.st_mode)
        || (S_ISLNK(entry->info.st_mode) && stat(entry->path, &target) == 0 && S_ISDIR(target.st_mode))) {
        (void)change_directory(state, entry->path);
        return;
    }
    (void)open_external(entry, state->message, sizeof(state->message), NULL);
}

static void parent_directory(browser *state) {
    if (strcmp(state->cwd, "/") == 0) return;
    char parent[SYNAPSE_PATH_MAX];
    snprintf(parent, sizeof(parent), "%s", state->cwd);
    char *slash = strrchr(parent, '/');
    if (!slash) return;
    if (slash == parent) slash[1] = '\0';
    else *slash = '\0';
    change_directory(state, parent);
}

static void activate_selected_place(browser *state) {
    if (!state->place_count || state->place_selected >= state->place_count) return;
    if (change_directory(state, state->places[state->place_selected].path) == 0)
        state->focus = TUI_FOCUS_FILES;
}

static int prompt_input(const char *label, char *buffer, size_t capacity) {
    if (!capacity) return -1;
    move(LINES - 1, 0);
    clrtoeol();
    attron(A_BOLD);
    addstr(label);
    attroff(A_BOLD);
    echo();
    curs_set(1);
    buffer[0] = '\0';
    int result = getnstr(buffer, (int)capacity - 1);
    noecho();
    curs_set(0);
    return result == OK && buffer[0] ? 0 : -1;
}

static const char *confirmation_phrase(const char *action, size_t count, char buffer[64]) {
    const char *verb = "CONFERMA";
    if (strcmp(action, "trash") == 0) verb = "TRASH";
    else if (strcmp(action, "delete") == 0) verb = "DELETE";
    else if (strcmp(action, "restore") == 0) verb = "RESTORE";
    else if (strcmp(action, "move") == 0) verb = "MOVE";
    else if (strcmp(action, "rename") == 0) verb = "RENAME";
    else if (strcmp(action, "copy") == 0) verb = "COPY";
    else if (strcmp(action, "extract") == 0) verb = "EXTRACT";
    else if (strcmp(action, "archive") == 0) verb = "ARCHIVE";
    else if (strcmp(action, "mkdir") == 0 || strcmp(action, "touch") == 0) verb = "CREATE";
    snprintf(buffer, 64, "%s %zu", verb, count);
    return buffer;
}

static int tui_execute(browser *state, const char *action, const char *const *operands,
                       size_t operand_count, const char *destination) {
    char error[512] = "";
    synapse_file_plan plan;
    if (synapse_file_plan_build(action, operands, operand_count, destination, &plan, error, sizeof(error)) != 0) {
        snprintf(state->message, sizeof(state->message), "Error: %.220s", error[0] ? error : strerror(errno));
        return -1;
    }
    char expected[64], prompt[160], entered[64];
    confirmation_phrase(action, operand_count, expected);
    snprintf(prompt, sizeof(prompt), " Type '%s' to apply: ", expected);
    if (prompt_input(prompt, entered, sizeof(entered)) != 0 || strcmp(entered, expected) != 0) {
        snprintf(state->message, sizeof(state->message), "Operation cancelled");
        synapse_file_plan_destroy(&plan);
        return -1;
    }
    synapse_file_result result;
    if (synapse_file_plan_apply(&plan, &result, error, sizeof(error)) != 0) {
        snprintf(state->message, sizeof(state->message), "Error: %.220s", error[0] ? error : strerror(errno));
        synapse_file_result_destroy(&result);
        synapse_file_plan_destroy(&plan);
        browser_reload(state);
        return -1;
    }
    if (result.trash_id_count) snprintf(state->last_trash_id, sizeof(state->last_trash_id), "%s", result.trash_ids[result.trash_id_count - 1]);
    snprintf(state->message, sizeof(state->message), "%s: %zu item%s", action,
             result.applied_count, result.applied_count == 1 ? "o" : "i");
    synapse_file_result_destroy(&result);
    synapse_file_plan_destroy(&plan);
    clear_marks(state);
    browser_reload(state);
    return 0;
}

static int clipboard_set(browser *state, int move) {
    const char **paths;
    size_t count;
    if (selected_paths(state, &paths, &count) != 0) return -1;
    clear_clipboard(state);
    state->clipboard = calloc(count, sizeof(*state->clipboard));
    if (!state->clipboard) return -1;
    for (size_t i = 0; i < count; i++) {
        state->clipboard[i] = strdup(paths[i]);
        if (!state->clipboard[i]) { clear_clipboard(state); return -1; }
        state->clipboard_count++;
    }
    state->clipboard_move = move;
    snprintf(state->message, sizeof(state->message), "%zu item%s %s", count,
             count == 1 ? "o" : "i", move ? "to move" : "to copy");
    return 0;
}

static void tui_paste(browser *state) {
    if (!state->clipboard_count) { snprintf(state->message, sizeof(state->message), "Clipboard is empty"); return; }
    const char *action = state->clipboard_move ? "move" : "copy";
    if (tui_execute(state, action, (const char *const *)state->clipboard,
                    state->clipboard_count, state->cwd) == 0 && state->clipboard_move) clear_clipboard(state);
}

static void tui_create(browser *state, int directory) {
    char name[256], path[SYNAPSE_PATH_MAX];
    if (prompt_input(directory ? " New directory name: " : " New file name: ", name, sizeof(name)) != 0) return;
    int written = snprintf(path, sizeof(path), "%s/%s", state->cwd, name);
    if (written < 0 || (size_t)written >= sizeof(path)) { snprintf(state->message, sizeof(state->message), "Name is too long"); return; }
    const char *operand = path;
    (void)tui_execute(state, directory ? "mkdir" : "touch", &operand, 1, NULL);
}

static void tui_rename(browser *state) {
    if (!state->directory.count || state->marked_count > 1) { snprintf(state->message, sizeof(state->message), "Rename requires one item"); return; }
    const char **paths;
    size_t count;
    if (selected_paths(state, &paths, &count) != 0 || count != 1) return;
    char name[256];
    if (prompt_input(" New name: ", name, sizeof(name)) != 0) return;
    (void)tui_execute(state, "rename", paths, 1, name);
}

static void tui_selected_action(browser *state, const char *action) {
    const char **paths;
    size_t count;
    if (selected_paths(state, &paths, &count) != 0) return;
    (void)tui_execute(state, action, paths, count, NULL);
}

static size_t archive_suffix_length(const char *name) {
    static const char *const suffixes[] = {
        ".tar.zst", ".tar.bz2", ".tar.gz", ".tar.xz", ".tzst", ".tbz2",
        ".tgz", ".txz", ".zip", ".tar"
    };
    size_t length = strlen(name);
    for (size_t i = 0; i < sizeof(suffixes) / sizeof(suffixes[0]); i++) {
        size_t suffix_length = strlen(suffixes[i]);
        if (suffix_length <= length
            && synapse_ascii_casecmp(name + length - suffix_length, suffixes[i]) == 0)
            return suffix_length;
    }
    return 0;
}

static void tui_extract(browser *state) {
    const char **paths;
    size_t count;
    if (selected_paths(state, &paths, &count) != 0 || count != 1) {
        snprintf(state->message, sizeof(state->message), "Extraction requires an archive");
        return;
    }
    const char *name = strrchr(paths[0], '/');
    name = name ? name + 1 : paths[0];
    size_t name_length = strlen(name);
    size_t suffix_length = archive_suffix_length(name);
    if (!suffix_length || name_length == suffix_length) {
        snprintf(state->message, sizeof(state->message), "Unrecognized archive format");
        return;
    }
    char destination[SYNAPSE_PATH_MAX];
    int written = snprintf(destination, sizeof(destination), "%s/%.*s", state->cwd,
                           (int)(name_length - suffix_length), name);
    if (written < 0 || (size_t)written >= sizeof(destination)) {
        snprintf(state->message, sizeof(state->message), "Destination is too long");
        return;
    }
    (void)tui_execute(state, "extract", paths, 1, destination);
}

static void tui_create_archive(browser *state) {
    const char **paths;
    size_t count;
    if (selected_paths(state, &paths, &count) != 0) return;
    char name[256], destination[SYNAPSE_PATH_MAX];
    if (prompt_input(" Archive name (.tar.zst or .zip): ", name, sizeof(name)) != 0) return;
    int written = snprintf(destination, sizeof(destination), "%s/%s", state->cwd, name);
    if (written < 0 || (size_t)written >= sizeof(destination)) {
        snprintf(state->message, sizeof(state->message), "Archive name is too long");
        return;
    }
    (void)tui_execute(state, "archive", paths, count, destination);
}

static void tui_restore(browser *state) {
    if (!strstr(state->cwd, "/Trash/files") && state->last_trash_id[0]) {
        const char *id = state->last_trash_id;
        if (tui_execute(state, "restore", &id, 1, NULL) == 0) state->last_trash_id[0] = '\0';
        return;
    }
    const char **paths;
    size_t count;
    if (selected_paths(state, &paths, &count) != 0) return;
    const char **ids = calloc(count, sizeof(*ids));
    if (!ids) { snprintf(state->message, sizeof(state->message), "Out of memory"); return; }
    for (size_t i = 0; i < count; i++) {
        const char *slash = strrchr(paths[i], '/');
        ids[i] = slash ? slash + 1 : paths[i];
    }
    (void)tui_execute(state, "restore", ids, count, NULL);
    free(ids);
}

static void tui_mark_all(browser *state) {
    for (size_t i = 0; i < state->directory.count; i++) (void)marked_push(state, state->directory.items[i].path);
    snprintf(state->message, sizeof(state->message), "%zu items selected", state->marked_count);
}

static void show_help(const browser *state) {
    static const char *const lines[] = {
        "PANNELLI", " Tab / Shift+Tab  switch between Places and Files", " Left from Files  move to Places", " Esc from Places  return to Files",
        "", "NAVIGATION", " j/k or arrows    selection", " Enter / Right    activate place or open", " h / Backspace    parent directory", " /                filter Files", " .                hidden files",
        "", "SELECTION AND FILES", " Space            mark", " A                mark all", " c / F5           copy", " x / F6           move", " p                paste",
        " r / F2           rename", " n / F7           new directory", " N                new file", " a                create archive", " e                extract archive", " d / F8           move to Trash", " D / Shift+Del    permanently delete", " u                restore from Trash", " o / Enter        open file",
        "", "ICONS AND COLORS", "@ICON1@", "@ICON2@", " colors by type   folders, code, images, media, archives", " SYNAPSE_FILES_COLORS=never disables colors", "", " q / Esc          close help"
    };
    int height = (int)(sizeof(lines) / sizeof(lines[0])) + 2;
    if (height > LINES - 2) height = LINES - 2;
    int width = COLS > 68 ? 66 : COLS - 2;
    WINDOW *window = newwin(height, width, (LINES - height) / 2, (COLS - width) / 2);
    panel_title(window, state,
                state->icon_style == SYNAPSE_FILE_ICONS_ASCII ? "Help - Synapse Files" : "Help | Synapse Files",
                1, TUI_COLOR_ACCENT);
    const char *icon_line1 = state->icon_style == SYNAPSE_FILE_ICONS_NERD
        ? " 󰉋 folder   text  󰋩 image   archive"
        : " ▸ folder  ≡ text  ▧ image  ▣ archive";
    const char *icon_line2 = state->icon_style == SYNAPSE_FILE_ICONS_NERD
        ? " 󰎆 audio     󰕧 video   executable  󰌷 symlink"
        : " ♪ audio     ▶ video  ◆ executable  ↗ symlink";
    for (int row = 0; row < height - 2 && (size_t)row < sizeof(lines) / sizeof(lines[0]); row++) {
        const char *line = strcmp(lines[row], "@ICON1@") == 0 ? icon_line1
            : (strcmp(lines[row], "@ICON2@") == 0 ? icon_line2 : lines[row]);
        mvwaddnstr(window, row + 1, 2, line, width - 4);
    }
    wrefresh(window);
    for (;;) { int key = getch(); if (key == 'q' || key == 27 || key == '?' || key == '\n') break; }
    delwin(window);
}

static synapse_file_icon_style detect_icon_style(void) {
    const char *icon_mode = getenv("SYNAPSE_FILES_ICONS");
    const char *codeset = nl_langinfo(CODESET);
    int utf8 = codeset && (strstr(codeset, "UTF-8") || strstr(codeset, "utf8"));
    if (!utf8 || (icon_mode && strcmp(icon_mode, "ascii") == 0)) return SYNAPSE_FILE_ICONS_ASCII;
    if (icon_mode && strcmp(icon_mode, "unicode") == 0) return SYNAPSE_FILE_ICONS_UNICODE;
    if (icon_mode && strcmp(icon_mode, "nerd") == 0) return SYNAPSE_FILE_ICONS_NERD;
    if (getenv("SSH_CONNECTION") || getenv("SSH_TTY")) return SYNAPSE_FILE_ICONS_UNICODE;
    static const char *const font_paths[] = {
        "/usr/share/fonts/TTF/SymbolsNerdFontMono-Regular.ttf",
        "/usr/share/fonts/nerd-fonts/SymbolsNerdFontMono-Regular.ttf",
        "/usr/share/fonts/nerd-fonts-symbols-mono/SymbolsNerdFontMono-Regular.ttf"
    };
    for (size_t i = 0; i < sizeof(font_paths) / sizeof(font_paths[0]); i++)
        if (access(font_paths[i], R_OK) == 0) return SYNAPSE_FILE_ICONS_NERD;
    return SYNAPSE_FILE_ICONS_UNICODE;
}

static tui_palette initialize_tui_palette(void) {
    const char *setting = getenv("SYNAPSE_FILES_COLORS");
    if ((setting && strcmp(setting, "never") == 0)
        || ((!setting || !setting[0]) && getenv("NO_COLOR"))) return TUI_PALETTE_NONE;
    if (!has_colors()) return TUI_PALETTE_NONE;

    if (start_color() != OK) return TUI_PALETTE_NONE;
    short background = use_default_colors() == OK ? -1 : COLOR_BLACK;
    int force_ansi = setting && strcmp(setting, "ansi") == 0;
    int use_256 = !force_ansi && COLORS >= 256;
    tui_palette palette = use_256 ? TUI_PALETTE_256 : TUI_PALETTE_ANSI;
    static const struct {
        tui_color_pair pair;
        short ansi;
        short extended;
    } definitions[] = {
        {TUI_COLOR_FOLDER, COLOR_CYAN, 33},
        {TUI_COLOR_LINK, COLOR_CYAN, 37},
        {TUI_COLOR_EXECUTABLE, COLOR_GREEN, 70},
        {TUI_COLOR_IMAGE, COLOR_MAGENTA, 127},
        {TUI_COLOR_ARCHIVE, COLOR_YELLOW, 172},
        {TUI_COLOR_VIDEO, COLOR_RED, 160},
        {TUI_COLOR_CODE, COLOR_GREEN, 35},
        {TUI_COLOR_CONFIG, COLOR_CYAN, 30},
        {TUI_COLOR_DOCUMENT, COLOR_YELLOW, 136},
        {TUI_COLOR_AUDIO, COLOR_MAGENTA, 99},
        {TUI_COLOR_DATABASE, COLOR_CYAN, 33},
        {TUI_COLOR_FONT, COLOR_MAGENTA, 162},
        {TUI_COLOR_PDF, COLOR_RED, 160},
        {TUI_COLOR_TRASH, COLOR_RED, 160},
        {TUI_COLOR_ACCENT, COLOR_CYAN, 33},
        {TUI_COLOR_MUTED, COLOR_WHITE, 244},
        {TUI_COLOR_MARKED, COLOR_GREEN, 70}
    };
    for (size_t i = 0; i < sizeof(definitions) / sizeof(definitions[0]); i++) {
        if ((int)definitions[i].pair >= COLOR_PAIRS) continue;
        short foreground = use_256 ? definitions[i].extended : definitions[i].ansi;
        (void)init_pair((short)definitions[i].pair, foreground, background);
    }
    return palette;
}

/* Layout, rendering e distribuzione dei tasti, estratti da run_tui: la funzione
 * originale aveva 248 righe e 34 blocchi. L'ordine degli effetti collaterali e'
 * quello preesistente, non riordinato: layout, creazione finestre, draw,
 * wnoutrefresh in sequenza, doupdate, getch, distruzione finestre, poi il tasto.
 * I `continue` del ciclo diventano `return 1` e il chiamante continua il ciclo:
 * il flusso di controllo resta identico all'originale. */
typedef struct {
    int body_height;
    int places_width;
    int preview_width;
    int files_width;
    int places_available;
} tui_layout;

typedef struct {
    WINDOW *places;
    WINDOW *files;
    WINDOW *preview;
} tui_windows;

static tui_layout tui_compute_layout(browser *state) {
    int body_height = LINES > 2 ? LINES - 1 : 1;
    int places_width = 0;
    if (COLS >= 90) {
        places_width = COLS / 6;
        if (places_width < 18) places_width = 18;
    } else if (COLS >= 58) {
        places_width = 16;
    }
    int preview_width = COLS >= 90 ? COLS * 36 / 100 : (COLS >= 70 ? COLS / 3 : 0);
    int files_width = COLS - places_width - preview_width;
    if (files_width < 1) files_width = 1;
    int places_available = places_width > 0 && state->place_count > 0;
    if (!places_available && state->focus == TUI_FOCUS_PLACES) state->focus = TUI_FOCUS_FILES;
    tui_layout l;
    l.body_height = body_height;
    l.places_width = places_width;
    l.preview_width = preview_width;
    l.files_width = files_width;
    l.places_available = places_available;
    return l;
}

static tui_windows tui_render(const tui_layout *l, browser *state) {
    const int body_height = l->body_height;
    const int places_width = l->places_width;
    const int preview_width = l->preview_width;
    const int files_width = l->files_width;
    WINDOW *places_window = places_width ? newwin(body_height, places_width, 0, 0) : NULL;
    WINDOW *files_window = newwin(body_height, files_width, 0, places_width);
    WINDOW *preview_window = preview_width ? newwin(body_height, preview_width, 0, places_width + files_width) : NULL;
    if (places_window) draw_places(places_window, state);
    draw_files(files_window, state);
    if (preview_window) draw_preview(preview_window, state);
    draw_footer(state);
    wnoutrefresh(stdscr);
    if (places_window) wnoutrefresh(places_window);
    wnoutrefresh(files_window);
    if (preview_window) wnoutrefresh(preview_window);
    doupdate();
    tui_windows w;
    w.places = places_window;
    w.files = files_window;
    w.preview = preview_window;
    return w;
}

static void tui_destroy_windows(tui_windows *w) {
    if (w->places) delwin(w->places);
    if (w->files) delwin(w->files);
    if (w->preview) delwin(w->preview);
    w->places = w->files = w->preview = NULL;
}

static int tui_handle_filter(int key, browser *state) {
    if (state->filtering) {
        if (key == 27 || key == '\n' || key == KEY_ENTER) {
            state->filtering = 0;
            curs_set(0);
        } else if (key == KEY_BACKSPACE || key == 127 || key == '\b') {
            if (state->filter_length) state->filter[--state->filter_length] = '\0';
            browser_reload(state);
        } else if (key >= 32 && key < 127 && state->filter_length < FILTER_MAX) {
            state->filter[state->filter_length++] = (char)key;
            state->filter[state->filter_length] = '\0';
            browser_reload(state);
        }
        return 1;
    }
    return 0;
}

/* Regione del mouse a partire dalla sola coordinata x: decisione pura, perche'
 * il terminale del test non puo' recapitare eventi KEY_MOUSE. Erano le stesse
 * due condizioni ripetute tre volte, ed e' esattamente qui che una riduzione da
 * in_places a places_available avrebbe spostato la selezione dei Luoghi quando
 * si ruota la rotellina sopra l'elenco dei file. */
enum { TUI_REGION_NONE = 0, TUI_REGION_PLACES = 1, TUI_REGION_FILES = 2 };

static int tui_mouse_region(int x, const tui_layout *l) {
    if (l->places_available && x >= 0 && x < l->places_width) return TUI_REGION_PLACES;
    if (x >= l->places_width && x < l->places_width + l->files_width) return TUI_REGION_FILES;
    return TUI_REGION_NONE;
}

static size_t tui_row_index(size_t scroll, int y, size_t count) {
    /* la riga 0 e' l'intestazione: i contenuti partono da y = 1 */
    size_t index = scroll + (size_t)(y - 1);
    return index < count ? index : (size_t)-1;
}

static int tui_mouse_double_click(const MEVENT *event, const tui_layout *l, browser *state) {
    int region = tui_mouse_region(event->x, l);
    if (region == TUI_REGION_PLACES) {
        size_t index = tui_row_index(state->place_scroll, event->y, state->place_count);
        if (index != (size_t)-1) {
            state->place_selected = index;
            activate_selected_place(state);
        }
        return 1;
    }
    if (region == TUI_REGION_FILES) {
        size_t index = tui_row_index(state->scroll, event->y, state->directory.count);
        if (index != (size_t)-1) {
            state->focus = TUI_FOCUS_FILES;
            state->selected = index;
            enter_selected(state);
        }
        return 1;
    }
    return 0;
}

static int tui_mouse_single_click(const MEVENT *event, const tui_layout *l, browser *state) {
    int region = tui_mouse_region(event->x, l);
    if (region == TUI_REGION_PLACES) {
        size_t index = tui_row_index(state->place_scroll, event->y, state->place_count);
        if (index != (size_t)-1) {
            state->place_selected = index;
            state->focus = TUI_FOCUS_PLACES;
            (void)change_directory(state, state->places[index].path);
            state->focus = TUI_FOCUS_PLACES;
        }
        return 1;
    }
    if (region == TUI_REGION_FILES) {
        size_t index = tui_row_index(state->scroll, event->y, state->directory.count);
        if (index != (size_t)-1) {
            state->focus = TUI_FOCUS_FILES;
            state->selected = index;
        }
        return 1;
    }
    return 0;
}

/* Decisioni di movimento della selezione. Il passo di pagina era il letterale 10
 * ripetuto in due casi distinti: qui diventa un nome, e l'aritmetica con overflow
 * size_t e' affermata una volta sola.
 * Il pannello Places ripeteva la stessa aritmetica in un proprio switch: ora i due
 * pannelli condividono tui_move_index, col passo passato come parametro. */
#define TUI_PAGE_STEP 10u

static size_t tui_index_next(size_t selected, size_t count) {
    return selected + 1u < count ? selected + 1u : selected;
}

static size_t tui_index_down(size_t selected, size_t count, size_t step) {
    if (count == 0u) return 0u;
    return selected + step < count ? selected + step : count - 1u;
}

static size_t tui_index_up(size_t selected, size_t step) {
    return selected > step ? selected - step : 0u;
}

static size_t tui_move_index(int key, size_t selected, size_t count, size_t step) {
    switch (key) {
    case 'j': case KEY_DOWN: return tui_index_next(selected, count);
    case 'k': case KEY_UP: return tui_index_up(selected, 1u);
    case 'g': return 0u;
    case 'G': return count != 0u ? count - 1u : selected;
    case KEY_NPAGE: return tui_index_down(selected, count, step);
    case KEY_PPAGE: return tui_index_up(selected, step);
    default: return selected;
    }
}

/* I due wrapper fissano il passo di ciascun pannello: sono loro, non il singolo
 * tasto, la superficie usata dai siti di chiamata, e sono teste headless. */
static size_t files_move_index(int key, size_t selected, size_t count) {
    return tui_move_index(key, selected, count, TUI_PAGE_STEP);
}

static size_t places_move_index(int key, size_t selected, size_t count, int body_height) {
    const size_t page = body_height > 2 ? (size_t)(body_height - 2) : 1u;
    return tui_move_index(key, selected, count, page);
}


static void tui_mouse_wheel(int up, int in_places, const tui_layout *l, browser *state) {
    (void)l;
    /* in_places arriva dal chiamante perche' dipende dalla coordinata x del
     * puntatore, non solo dall'esistenza del pannello: la condizione originale
     * era in_places, e ridurla a places_available avrebbe spostato la selezione
     * dei Luoghi anche ruotando sopra l'elenco dei file */
    if (in_places) {
        /* La rotellina muove la stessa selezione dei tasti: passa dalle stesse
         * decisioni pure, perche' `sel > 0 ? sel - 1 : sel` e` max(sel-1, 0) cioe'
         * tui_index_up(sel, 1), e `sel + 1 < count ? sel + 1 : sel` e`
         * tui_index_next. Scritta a mano qui sarebbe un secondo punto da
         * disallineare: e' gia' successo con places_available. */
        state->focus = TUI_FOCUS_PLACES;
        state->place_selected = up
            ? tui_index_up(state->place_selected, 1u)
            : tui_index_next(state->place_selected, state->place_count);
        return;
    }
    state->focus = TUI_FOCUS_FILES;
    state->selected = up
        ? tui_index_up(state->selected, 1u)
        : tui_index_next(state->selected, state->directory.count);
}

static int tui_handle_mouse(int key, const tui_layout *l, browser *state) {
    const int body_height = l->body_height;
    if (key != KEY_MOUSE) return 0;
    MEVENT event;
    if (getmouse(&event) != OK) return 1;
    if ((event.bstate & BUTTON1_DOUBLE_CLICKED) && event.y > 0 && event.y < body_height) {
        (void)tui_mouse_double_click(&event, l, state);
        return 1;
    }
    if ((event.bstate & BUTTON1_CLICKED) && event.y > 0 && event.y < body_height) {
        (void)tui_mouse_single_click(&event, l, state);
        return 1;
    }
    if (event.bstate & BUTTON4_PRESSED) {
        tui_mouse_wheel(1, tui_mouse_region(event.x, l) == TUI_REGION_PLACES, l, state);
        return 1;
    }
    if (event.bstate & BUTTON5_PRESSED) {
        tui_mouse_wheel(0, tui_mouse_region(event.x, l) == TUI_REGION_PLACES, l, state);
        return 1;
    }
    return 1;
}

static int tui_handle_places_key(int key, const tui_layout *l, browser *state) {
    const int body_height = l->body_height;
    if (state->focus == TUI_FOCUS_PLACES) {
        switch (key) {
        case 27:
            state->focus = TUI_FOCUS_FILES;
            break;
        case 'j': case KEY_DOWN: case 'k': case KEY_UP: case 'g': case 'G':
        case KEY_NPAGE: case KEY_PPAGE:
            state->place_selected = places_move_index(key, state->place_selected, state->place_count, body_height);
            break;
        case 'l': case 'o': case KEY_RIGHT: case '\n': case KEY_ENTER:
            activate_selected_place(state);
            break;




        default:
            break;
        }
        return 1;
    }

    return 0;
}

static void tui_handle_files_key(int key, const tui_layout *l, browser *state, int *running) {
    const int places_available = l->places_available;
    switch (key) {
    case 27:
        if (state->marked_count) clear_marks(state);
        else *running = 0;
        break;
    case ' ':
        toggle_mark(state);
        state->selected = tui_index_next(state->selected, state->directory.count);
        break;
    case 'A': tui_mark_all(state); break;
    case 'c': case KEY_F(5):
        if (clipboard_set(state, 0) != 0) snprintf(state->message, sizeof(state->message), "No items to copy");
        break;
    case 'x': case KEY_F(6):
        if (clipboard_set(state, 1) != 0) snprintf(state->message, sizeof(state->message), "No items to move");
        break;
    case 'p': tui_paste(state); break;
    case 'r': case KEY_F(2): tui_rename(state); break;
    case 'n': case KEY_F(7): tui_create(state, 1); break;
    case 'N': tui_create(state, 0); break;
    case 'a': tui_create_archive(state); break;
    case 'e': tui_extract(state); break;
    case 'd': case KEY_F(8): tui_selected_action(state, "trash"); break;
    case 'D': case KEY_SDC: tui_selected_action(state, "delete"); break;
    case 'u': tui_restore(state); break;
    case 'o': enter_selected(state); break;
    case 'j': case KEY_DOWN: case 'k': case KEY_UP: case 'g': case 'G':
    case KEY_NPAGE: case KEY_PPAGE:
        state->selected = files_move_index(key, state->selected, state->directory.count);
        break;

    case 'l': case KEY_RIGHT: case '\n': case KEY_ENTER:
        enter_selected(state);
        break;
    case KEY_LEFT:
        if (places_available) state->focus = TUI_FOCUS_PLACES;
        else parent_directory(state);
        break;
    case 'h': case KEY_BACKSPACE:
        parent_directory(state);
        break;
    case '/':
        state->filtering = 1;
        curs_set(1);
        break;
    case '.':
        state->show_hidden = !state->show_hidden;
        browser_reload(state);
        break;




    default: break;
    }
}

int run_tui(const char *initial_path, int initial_hidden) {
    setlocale(LC_ALL, "");
    browser state = {0};
    state.icon_style = detect_icon_style();
    state.show_hidden = initial_hidden;
    initialize_places(&state);
    if (!realpath(initial_path, state.cwd)) {
        perror("synapse-files: path");
        return 1;
    }
    if (browser_reload(&state) != 0) {
        perror("synapse-files: directory");
        return 1;
    }
    sync_place_selection(&state);

    initscr();
    cbreak();
    noecho();
    keypad(stdscr, TRUE);
    curs_set(0);
    mousemask(ALL_MOUSE_EVENTS | REPORT_MOUSE_POSITION, NULL);
    set_escdelay(25);
    state.palette = initialize_tui_palette();
    int running = 1;
    while (running) {
        erase();
        tui_layout layout = tui_compute_layout(&state);
        tui_windows windows = tui_render(&layout, &state);
        int key = getch();
        tui_destroy_windows(&windows);
        if (tui_handle_filter(key, &state)) continue;
        if (key == 'q') {
            running = 0;
            continue;
        }
        if (key == '?') {
            show_help(&state);
            continue;
        }
        if (key == '\t' || key == KEY_BTAB) {
            if (layout.places_available) state.focus = state.focus == TUI_FOCUS_FILES
                ? TUI_FOCUS_PLACES : TUI_FOCUS_FILES;
            continue;
        }
        if (tui_handle_mouse(key, &layout, &state)) continue;
        if (tui_handle_places_key(key, &layout, &state)) continue;
        tui_handle_files_key(key, &layout, &state, &running);
    }

    endwin();
    directory_clear(&state.directory);
    clear_marks(&state);
    clear_clipboard(&state);
    return 0;
}
