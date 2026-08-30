// SPDX-License-Identifier: MIT
#define _POSIX_C_SOURCE 200809L

#include <synapse/core.h>

#include "synapse_files_ops.h"
#include "synapse_files_archive.h"
#include "synapse_files_batch_rename.h"
#include "synapse_files_search.h"
#include "synapse_files_occupation.h"
#include "synapse_files_mounts.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <locale.h>
#include <langinfo.h>
#include <ncurses.h>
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

#define PREVIEW_LIMIT (64U * 1024U)
#define FILTER_MAX 255
#define DIRECTORY_SCAN_LIMIT 16384U
#define LIST_DEFAULT_LIMIT 4096U
#define LIST_MAX_LIMIT 4096U
#define COMPLETION_DEFAULT_LIMIT 64U
#define COMPLETION_MAX_LIMIT 128U
#define COMPLETION_SCAN_LIMIT 4096U

#ifndef SYNAPSE_FILES_VERSION
#define SYNAPSE_FILES_VERSION "0.2.0-alpha.19"
#endif

typedef struct {
    char *name;
    char path[SYNAPSE_PATH_MAX];
    struct stat info;
} file_entry;

typedef struct {
    file_entry *items;
    size_t count;
    size_t capacity;
} directory_model;

typedef struct {
    char **names;
    size_t count;
    size_t capacity;
    int truncated;
} completion_model;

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
    char label[SYNAPSE_NETWORK_SHARE_LABEL_MAX];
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
    place places[8U + SYNAPSE_NETWORK_SHARE_LIMIT];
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

static void directory_clear(directory_model *model) {
    for (size_t i = 0; i < model->count; i++) free(model->items[i].name);
    free(model->items);
    memset(model, 0, sizeof(*model));
}

static int directory_push(directory_model *model, const char *name, const char *path, const struct stat *info) {
    if (model->count == model->capacity) {
        size_t next = model->capacity ? model->capacity * 2 : 128;
        if (next > SIZE_MAX / sizeof(*model->items)) {
            errno = ENOMEM;
            return -1;
        }
        file_entry *grown = realloc(model->items, next * sizeof(*model->items));
        if (!grown) return -1;
        model->items = grown;
        model->capacity = next;
    }
    file_entry *entry = &model->items[model->count];
    memset(entry, 0, sizeof(*entry));
    entry->name = strdup(name);
    if (!entry->name) return -1;
    int written = snprintf(entry->path, sizeof(entry->path), "%s", path);
    if (written < 0 || (size_t)written >= sizeof(entry->path)) {
        free(entry->name);
        errno = ENAMETOOLONG;
        return -1;
    }
    entry->info = *info;
    model->count++;
    return 0;
}

static int compare_entries(const void *left, const void *right) {
    const file_entry *a = left;
    const file_entry *b = right;
    int a_directory = S_ISDIR(a->info.st_mode);
    int b_directory = S_ISDIR(b->info.st_mode);
    if (a_directory != b_directory) return b_directory - a_directory;
    return synapse_ascii_casecmp(a->name, b->name);
}

static int contains_case(const char *text, const char *needle) {
    return !needle[0] || synapse_fuzzy_score(needle, text) > 0;
}

static int load_directory(directory_model *model, const char *path, const char *filter,
                          int show_hidden, size_t max_items, int *truncated) {
    DIR *stream = opendir(path);
    if (!stream) return -1;
    directory_model next = {0};
    int was_truncated = 0;
    size_t candidates = 0;
    struct dirent *dir_entry;
    while ((dir_entry = readdir(stream))) {
        if (strcmp(dir_entry->d_name, ".") == 0 || strcmp(dir_entry->d_name, "..") == 0) continue;
        if (!show_hidden && dir_entry->d_name[0] == '.') continue;
        if (filter && *filter && !contains_case(dir_entry->d_name, filter)) continue;
        if (candidates >= max_items) {
            was_truncated = 1;
            break;
        }
        candidates++;

        char full_path[SYNAPSE_PATH_MAX];
        int written = snprintf(full_path, sizeof(full_path), "%s%s%s", path,
                               strcmp(path, "/") == 0 ? "" : "/", dir_entry->d_name);
        if (written < 0 || (size_t)written >= sizeof(full_path)) continue;
        struct stat info;
        if (lstat(full_path, &info) != 0) continue;
        if (directory_push(&next, dir_entry->d_name, full_path, &info) != 0) {
            directory_clear(&next);
            closedir(stream);
            return -1;
        }
    }
    closedir(stream);
    if (next.count > 1) qsort(next.items, next.count, sizeof(*next.items), compare_entries);
    directory_clear(model);
    *model = next;
    if (truncated) *truncated = was_truncated;
    return 0;
}

static const char *file_kind(mode_t mode) {
    if (S_ISDIR(mode)) return "directory";
    if (S_ISREG(mode)) return "file";
    if (S_ISLNK(mode)) return "symlink";
    if (S_ISCHR(mode)) return "character-device";
    if (S_ISBLK(mode)) return "block-device";
    if (S_ISFIFO(mode)) return "fifo";
    if (S_ISSOCK(mode)) return "socket";
    return "other";
}

static void human_size(off_t size, char *buffer, size_t capacity) {
    static const char *units[] = {"B", "KiB", "MiB", "GiB", "TiB"};
    double value = size < 0 ? 0 : (double)size;
    size_t unit = 0;
    while (value >= 1024.0 && unit + 1 < sizeof(units) / sizeof(units[0])) {
        value /= 1024.0;
        unit++;
    }
    if (unit == 0) snprintf(buffer, capacity, "%.0f %s", value, units[unit]);
    else snprintf(buffer, capacity, "%.1f %s", value, units[unit]);
}

static void permission_text(mode_t mode, char output[10]);

static char mode_type_character(mode_t mode) {
    if (S_ISDIR(mode)) return 'd';
    if (S_ISLNK(mode)) return 'l';
    if (S_ISBLK(mode)) return 'b';
    if (S_ISCHR(mode)) return 'c';
    if (S_ISFIFO(mode)) return 'p';
    if (S_ISSOCK(mode)) return 's';
    return '-';
}

static void print_entry_json(const file_entry *entry) {
    char size[64];
    char allocated_size[64];
    char permission_bits[10];
    char permissions[11];
    human_size(entry->info.st_size, size, sizeof(size));
    uint64_t allocated_bytes = 0;
    if (entry->info.st_blocks > 0) {
        const uint64_t blocks = (uint64_t)entry->info.st_blocks;
        allocated_bytes = blocks > UINT64_C(9007199254740991) / UINT64_C(512)
            ? UINT64_C(9007199254740991) : blocks * UINT64_C(512);
    }
    human_size((off_t)allocated_bytes, allocated_size, sizeof(allocated_size));
    permission_text(entry->info.st_mode, permission_bits);
    permissions[0] = mode_type_character(entry->info.st_mode);
    memcpy(permissions + 1, permission_bits, sizeof(permission_bits));
    fputs("{\"name\":", stdout); synapse_json_string(stdout, entry->name);
    fputs(",\"path\":", stdout); synapse_json_string(stdout, entry->path);
    fputs(",\"kind\":", stdout); synapse_json_string(stdout, file_kind(entry->info.st_mode));
    fputs(",\"icon\":", stdout); synapse_json_string(stdout, synapse_file_semantic_icon(entry->name, entry->info.st_mode));
    fputs(",\"size\":", stdout); synapse_json_string(stdout, size);
    struct stat target;
    int navigable = S_ISDIR(entry->info.st_mode)
        || (S_ISLNK(entry->info.st_mode) && stat(entry->path, &target) == 0 && S_ISDIR(target.st_mode));
    fprintf(stdout, ",\"sizeBytes\":%lld,\"allocatedSize\":", (long long)entry->info.st_size);
    synapse_json_string(stdout, allocated_size);
    fprintf(stdout, ",\"allocatedBytes\":%" PRIu64 ",\"modifiedEpoch\":%lld,\"permissions\":",
            allocated_bytes, (long long)entry->info.st_mtime);
    synapse_json_string(stdout, permissions);
    fprintf(stdout, ",\"uid\":%ju,\"gid\":%ju,\"linkCount\":%ju,\"inode\":\"%ju\",\"navigable\":%s}",
            (uintmax_t)entry->info.st_uid, (uintmax_t)entry->info.st_gid,
            (uintmax_t)entry->info.st_nlink, (uintmax_t)entry->info.st_ino,
            navigable ? "true" : "false");
}

static int command_list(const char *path, int json, int show_hidden, size_t limit) {
    char resolved[SYNAPSE_PATH_MAX];
    if (!realpath(path, resolved)) {
        perror("synapse-files: path");
        return 1;
    }
    directory_model model = {0};
    int scan_truncated = 0;
    if (load_directory(&model, resolved, "", show_hidden, limit,
                       &scan_truncated) != 0) {
        perror("synapse-files: list");
        return 1;
    }
    size_t emitted = model.count < limit ? model.count : limit;
    int truncated = scan_truncated || emitted < model.count;
    if (json) {
        fputs("{\"schema\":\"synapse.files.list/v1\",\"path\":", stdout);
        synapse_json_string(stdout, resolved);
        fprintf(stdout, ",\"returnedCount\":%zu,\"truncated\":%s,\"items\":[",
                emitted, truncated ? "true" : "false");
    }
    for (size_t i = 0; i < emitted; i++) {
        if (json) {
            if (i) fputc(',', stdout);
            print_entry_json(&model.items[i]);
        } else {
            printf("%s\t%s\t%s\n", synapse_file_tui_icon(model.items[i].name, model.items[i].info.st_mode, SYNAPSE_FILE_ICONS_ASCII),
                   model.items[i].name, model.items[i].path);
        }
    }
    if (json) fputs("]}\n", stdout);
    directory_clear(&model);
    return 0;
}

static void completion_clear(completion_model *model) {
    for (size_t index = 0; index < model->count; index++) free(model->names[index]);
    free(model->names);
    memset(model, 0, sizeof(*model));
}

static int completion_push(completion_model *model, const char *name) {
    if (model->count == model->capacity) {
        size_t next = model->capacity ? model->capacity * 2 : 64;
        if (next > COMPLETION_SCAN_LIMIT) next = COMPLETION_SCAN_LIMIT;
        if (next <= model->capacity || next > SIZE_MAX / sizeof(*model->names)) {
            errno = ENOMEM;
            return -1;
        }
        char **grown = realloc(model->names, next * sizeof(*model->names));
        if (!grown) return -1;
        model->names = grown;
        model->capacity = next;
    }
    model->names[model->count] = strdup(name);
    if (!model->names[model->count]) return -1;
    model->count++;
    return 0;
}

static int compare_completion_names(const void *left, const void *right) {
    const char *const *a = left;
    const char *const *b = right;
    return strcmp(*a, *b);
}

static int valid_completion_query(const char *query) {
    if (!query || query[0] != '/' || strlen(query) >= SYNAPSE_PATH_MAX
        || !synapse_file_valid_utf8_path(query, SYNAPSE_PATH_MAX - 1)) return 0;
    const char *component = query + 1;
    for (const char *cursor = query + 1;; cursor++) {
        if (*cursor != '/' && *cursor != '\0') continue;
        size_t length = (size_t)(cursor - component);
        if (length == 0 && *cursor != '\0') return 0;
        if ((length == 1 && component[0] == '.')
            || (length == 2 && component[0] == '.' && component[1] == '.')) return 0;
        if (*cursor == '\0') break;
        component = cursor + 1;
    }
    return 1;
}

static int command_complete(const char *query, int json, size_t limit) {
    if (!valid_completion_query(query) || limit == 0 || limit > COMPLETION_MAX_LIMIT) {
        errno = EINVAL;
        fputs("synapse-files: completion query must be a bounded absolute path\n", stderr);
        return 2;
    }
    const char *slash = strrchr(query, '/');
    char parent_input[SYNAPSE_PATH_MAX];
    const char *prefix = slash + 1;
    if (!synapse_file_valid_utf8_component(prefix, 255, 1)) {
        fputs("synapse-files: completion prefix is invalid\n", stderr);
        return 2;
    }
    const size_t prefix_length = strlen(prefix);
    if (slash == query) {
        (void)snprintf(parent_input, sizeof(parent_input), "/");
    } else {
        size_t parent_length = (size_t)(slash - query);
        if (parent_length >= sizeof(parent_input)) return 2;
        memcpy(parent_input, query, parent_length);
        parent_input[parent_length] = '\0';
    }
    char base[SYNAPSE_PATH_MAX];
    if (!realpath(parent_input, base)) {
        perror("synapse-files: completion base");
        return 1;
    }
    DIR *stream = opendir(base);
    if (!stream) {
        perror("synapse-files: completion base");
        return 1;
    }
    int descriptor = dirfd(stream);
    if (descriptor < 0) {
        int saved = errno;
        closedir(stream);
        errno = saved;
        perror("synapse-files: completion base");
        return 1;
    }
    completion_model model = {0};
    struct dirent *entry;
    size_t scanned = 0;
    int read_error = 0;
    for (;;) {
        errno = 0;
        entry = readdir(stream);
        if (!entry) {
            read_error = errno;
            break;
        }
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
        if (scanned++ >= COMPLETION_SCAN_LIMIT) {
            model.truncated = 1;
            break;
        }
        if (!synapse_file_valid_utf8_component(entry->d_name, 255, 0)
            || strncmp(entry->d_name, prefix, prefix_length) != 0) continue;
        struct stat link_info;
        struct stat target_info;
        if (fstatat(descriptor, entry->d_name, &link_info, AT_SYMLINK_NOFOLLOW) != 0)
            continue;
        int directory = S_ISDIR(link_info.st_mode)
            || (S_ISLNK(link_info.st_mode)
                && fstatat(descriptor, entry->d_name, &target_info, 0) == 0
                && S_ISDIR(target_info.st_mode));
        if (!directory) continue;
        size_t path_length = strlen(base) + strlen(entry->d_name)
            + (strcmp(base, "/") == 0 ? 0U : 1U);
        if (path_length >= SYNAPSE_PATH_MAX) {
            model.truncated = 1;
            continue;
        }
        if (completion_push(&model, entry->d_name) != 0) {
            int saved = errno;
            closedir(stream);
            completion_clear(&model);
            errno = saved;
            perror("synapse-files: completion");
            return 1;
        }
    }
    if (read_error != 0) {
        closedir(stream);
        completion_clear(&model);
        errno = read_error;
        perror("synapse-files: completion");
        return 1;
    }
    closedir(stream);
    if (model.count > 1)
        qsort(model.names, model.count, sizeof(*model.names), compare_completion_names);
    size_t returned = model.count < limit ? model.count : limit;
    if (model.count > limit) model.truncated = 1;
    if (json) {
        fputs("{\"schema\":\"synapse.files.completion/v1\",\"query\":", stdout);
        synapse_json_string(stdout, query);
        fputs(",\"base\":", stdout);
        synapse_json_string(stdout, base);
        fprintf(stdout, ",\"returnedCount\":%zu,\"truncated\":%s,\"items\":[",
                returned, model.truncated ? "true" : "false");
    }
    for (size_t index = 0; index < returned; index++) {
        char path[SYNAPSE_PATH_MAX];
        int written = snprintf(path, sizeof(path), "%s%s%s", base,
                               strcmp(base, "/") == 0 ? "" : "/", model.names[index]);
        if (written < 0 || (size_t)written >= sizeof(path)) {
            completion_clear(&model);
            errno = ENAMETOOLONG;
            return 1;
        }
        if (json) {
            if (index) fputc(',', stdout);
            fputs("{\"name\":", stdout);
            synapse_json_string(stdout, model.names[index]);
            fputs(",\"path\":", stdout);
            synapse_json_string(stdout, path);
            fputc('}', stdout);
        } else {
            puts(path);
        }
    }
    if (json) fputs("]}\n", stdout);
    completion_clear(&model);
    return 0;
}

static int looks_binary(const unsigned char *data, size_t size) {
    size_t suspicious = 0;
    size_t sample = size > 4096 ? 4096 : size;
    for (size_t i = 0; i < sample; i++) {
        if (data[i] == 0) return 1;
        if (data[i] < 0x09 || (data[i] > 0x0d && data[i] < 0x20)) suspicious++;
    }
    return sample && suspicious > sample / 20;
}

static int command_preview(const char *path, int json) {
    char resolved[SYNAPSE_PATH_MAX];
    if (!realpath(path, resolved)) {
        perror("synapse-files: path");
        return 1;
    }
    struct stat info;
    if (stat(resolved, &info) != 0) {
        perror("synapse-files: stat");
        return 1;
    }
    char size_text[64];
    human_size(info.st_size, size_text, sizeof(size_text));
    char *content = NULL;
    size_t size = 0;
    if (S_ISREG(info.st_mode)) content = synapse_read_file(resolved, PREVIEW_LIMIT, &size);
    int binary = content ? looks_binary((const unsigned char *)content, size) : 0;

    if (json) {
        fputs("{\"schema\":\"synapse.files.preview/v1\",\"path\":", stdout); synapse_json_string(stdout, resolved);
        fputs(",\"kind\":", stdout); synapse_json_string(stdout, file_kind(info.st_mode));
        fputs(",\"icon\":", stdout); synapse_json_string(stdout, synapse_file_semantic_icon(resolved, info.st_mode));
        fputs(",\"size\":", stdout); synapse_json_string(stdout, size_text);
        fputs(",\"binary\":", stdout); fputs(binary ? "true" : "false", stdout);
        fputs(",\"preview\":", stdout);
        if (content && !binary) synapse_json_string(stdout, content);
        else synapse_json_string(stdout, "");
        fputs("}\n", stdout);
    } else {
        printf("Path: %s\nType: %s\nSize: %s\n", resolved, file_kind(info.st_mode), size_text);
        if (content && !binary) fwrite(content, 1, size, stdout);
        else if (binary) fputs("Binary preview unavailable\n", stdout);
    }
    free(content);
    return 0;
}

static int command_directory_summary(const char *path, int json, int show_hidden,
                                     size_t limit) {
    char resolved[SYNAPSE_PATH_MAX];
    if (!realpath(path, resolved)) {
        perror("synapse-files: directory summary");
        return 1;
    }
    struct stat root;
    if (lstat(resolved, &root) != 0 || !S_ISDIR(root.st_mode)) {
        fputs("synapse-files: directory summary requires a directory\n", stderr);
        return 2;
    }
    int descriptor = open(resolved, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    if (descriptor < 0) {
        perror("synapse-files: directory summary");
        return 1;
    }
    int duplicate = dup(descriptor);
    DIR *stream = duplicate >= 0 ? fdopendir(duplicate) : NULL;
    if (!stream) {
        const int saved = errno;
        if (duplicate >= 0) close(duplicate);
        close(descriptor);
        errno = saved;
        perror("synapse-files: directory summary");
        return 1;
    }
    size_t scanned = 0, files = 0, directories = 0, other = 0;
    uint64_t total_bytes = 0;
    int truncated = 0;
    struct dirent *entry;
    for (;;) {
        errno = 0;
        entry = readdir(stream);
        if (!entry) break;
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
        if (!show_hidden && entry->d_name[0] == '.') continue;
        if (scanned >= limit) { truncated = 1; break; }
        scanned++;
        struct stat information;
        if (fstatat(descriptor, entry->d_name, &information, AT_SYMLINK_NOFOLLOW) != 0) {
            other++;
            continue;
        }
        if (S_ISDIR(information.st_mode)) directories++;
        else if (S_ISREG(information.st_mode)) {
            files++;
            if (information.st_size > 0 &&
                (uint64_t)information.st_size <= UINT64_MAX - total_bytes)
                total_bytes += (uint64_t)information.st_size;
            else if (information.st_size > 0)
                total_bytes = UINT64_MAX;
        } else other++;
    }
    const int read_error = errno;
    closedir(stream);
    close(descriptor);
    if (read_error != 0) {
        errno = read_error;
        perror("synapse-files: directory summary");
        return 1;
    }
    char total_size[64];
    human_size(total_bytes > (uint64_t)INT64_MAX ? INT64_MAX : (off_t)total_bytes,
               total_size, sizeof(total_size));
    if (json) {
        fputs("{\"schema\":\"synapse.files.directory-summary/v1\",\"path\":", stdout);
        synapse_json_string(stdout, resolved);
        fprintf(stdout, ",\"scannedCount\":%zu,\"fileCount\":%zu,"
                "\"directoryCount\":%zu,\"otherCount\":%zu,"
                "\"totalFileBytes\":%" PRIu64 ",\"totalFileSize\":",
                scanned, files, directories, other, total_bytes);
        synapse_json_string(stdout, total_size);
        fprintf(stdout, ",\"truncated\":%s}\n", truncated ? "true" : "false");
    } else {
        printf("Items: %zu\nFiles: %zu\nFolders: %zu\nOther: %zu\nTotal file size: %s\n",
               scanned, files, directories, other, total_size);
    }
    return 0;
}

static const char *effective_home_directory(void) {
    const char *home = getenv("HOME");
    if (home && home[0] == '/') return home;
    struct passwd *account = getpwuid(getuid());
    return account && account->pw_dir && account->pw_dir[0] == '/' ? account->pw_dir : NULL;
}

static int directory_available(const char *path) {
    struct stat info;
    return path && stat(path, &info) == 0 && S_ISDIR(info.st_mode);
}

static void print_place_contract(const char *id, const char *path, const char *icon,
                                 const char *label_id, const char *name,
                                 int availability_override, int json, int *first) {
    int available = availability_override >= 0
        ? availability_override : directory_available(path);
    if (json) {
        if (!*first) fputc(',', stdout);
        *first = 0;
        fputs("{\"id\":", stdout); synapse_json_string(stdout, id);
        fputs(",\"path\":", stdout); synapse_json_string(stdout, path);
        fputs(",\"icon\":", stdout); synapse_json_string(stdout, icon);
        fprintf(stdout, ",\"available\":%s", available ? "true" : "false");
        fputs(",\"labelId\":", stdout); synapse_json_string(stdout, label_id);
        fputs(",\"name\":", stdout); synapse_json_string(stdout, name ? name : "");
        fputc('}', stdout);
    } else {
        printf("%s\t%s\t%s\n", id, available ? "available" : "unavailable", path);
    }
}

static int command_places(int json) {
    const char *home = effective_home_directory();
    char desktop[SYNAPSE_PATH_MAX] = "";
    char documents[SYNAPSE_PATH_MAX] = "";
    char downloads[SYNAPSE_PATH_MAX] = "";
    char pictures[SYNAPSE_PATH_MAX] = "";
    char trash[SYNAPSE_PATH_MAX] = "";
    if (home) {
        int values[] = {
            snprintf(desktop, sizeof(desktop), "%s/Desktop", home),
            snprintf(documents, sizeof(documents), "%s/Documents", home),
            snprintf(downloads, sizeof(downloads), "%s/Downloads", home),
            snprintf(pictures, sizeof(pictures), "%s/Pictures", home)
        };
        for (size_t i = 0; i < sizeof(values) / sizeof(values[0]); i++) {
            if (values[i] < 0 || (size_t)values[i] >= SYNAPSE_PATH_MAX) {
                errno = ENAMETOOLONG;
                return 1;
            }
        }
        const char *data = getenv("XDG_DATA_HOME");
        int written = data && data[0] == '/'
            ? snprintf(trash, sizeof(trash), "%s/Trash/files", data)
            : snprintf(trash, sizeof(trash), "%s/.local/share/Trash/files", home);
        if (written < 0 || (size_t)written >= sizeof(trash)) {
            errno = ENAMETOOLONG;
            return 1;
        }
    }

    synapse_network_share shares[SYNAPSE_NETWORK_SHARE_LIMIT];
    size_t share_count = 0;
    int network_truncated = 0;
    if (synapse_files_read_network_mounts("/proc/self/mountinfo", shares,
                                         SYNAPSE_NETWORK_SHARE_LIMIT,
                                         &share_count, &network_truncated) != 0) {
        share_count = 0;
        network_truncated = 0;
    }

    int first = 1;
    if (json) fputs("{\"schema\":\"synapse.files.places/v2\",\"items\":[", stdout);
    if (home) {
        print_place_contract("home", home, "file-home", "synapse.files.place.home", "", -1, json, &first);
        print_place_contract("desktop", desktop, "file-folder", "synapse.files.place.desktop", "", -1, json, &first);
        print_place_contract("documents", documents, "file-folder", "synapse.files.place.documents", "", -1, json, &first);
        print_place_contract("downloads", downloads, "file-folder", "synapse.files.place.downloads", "", -1, json, &first);
        print_place_contract("pictures", pictures, "file-folder", "synapse.files.place.pictures", "", -1, json, &first);
    }
    print_place_contract("root", "/", "file-drive", "synapse.files.place.root", "", -1, json, &first);
    if (home) print_place_contract("trash", trash, "file-trash", "synapse.files.place.trash", "", -1, json, &first);
    print_place_contract("temporary", "/tmp", "file-folder", "synapse.files.place.temporary", "", -1, json, &first);
    size_t published = 0;
    for (size_t index = 0; index < share_count; ++index) {
        char id[32];
        int written = snprintf(id, sizeof(id), "network-%zu", published + 1);
        if (written < 0 || (size_t)written >= sizeof(id)) continue;
        print_place_contract(id, shares[index].path, "file-drive",
                             "synapse.files.place.network", shares[index].label,
                             1, json, &first);
        published++;
    }
    if (json) fprintf(stdout, "],\"networkTruncated\":%s}\n",
                      network_truncated ? "true" : "false");
    return 0;
}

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

static tui_color_pair entry_color_pair(const file_entry *entry) {
    if (S_ISDIR(entry->info.st_mode)) {
        if (synapse_ascii_casecmp(entry->name, "Pictures") == 0
            || synapse_ascii_casecmp(entry->name, "Pictures") == 0) return TUI_COLOR_IMAGE;
        if (synapse_ascii_casecmp(entry->name, "Music") == 0
            || synapse_ascii_casecmp(entry->name, "Musica") == 0) return TUI_COLOR_AUDIO;
        if (synapse_ascii_casecmp(entry->name, "Videos") == 0
            || synapse_ascii_casecmp(entry->name, "Video") == 0) return TUI_COLOR_VIDEO;
        if (synapse_ascii_casecmp(entry->name, "Documents") == 0
            || synapse_ascii_casecmp(entry->name, "Documents") == 0) return TUI_COLOR_DOCUMENT;
        if (synapse_ascii_casecmp(entry->name, "Downloads") == 0
            || synapse_ascii_casecmp(entry->name, "Download") == 0) return TUI_COLOR_EXECUTABLE;
        if (strcmp(entry->name, ".config") == 0) return TUI_COLOR_CONFIG;
        if (strcmp(entry->name, ".git") == 0 || synapse_ascii_casecmp(entry->name, "src") == 0)
            return TUI_COLOR_CODE;
        return TUI_COLOR_FOLDER;
    }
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

static void draw_files(WINDOW *window, browser *state) {
    int height, width;
    getmaxyx(window, height, width);
    char title[256];
    const char *base = strrchr(state->cwd, '/');
    snprintf(title, sizeof(title), "%.220s%s", base && base[1] ? base + 1 : state->cwd,
             state->filter[0] ? " | search" : "");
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
    if (state->selected < state->scroll) state->scroll = state->selected;
    if (state->selected >= state->scroll + (size_t)visible) state->scroll = state->selected - (size_t)visible + 1;

    for (int row = 0; row < visible; row++) {
        size_t index = state->scroll + (size_t)row;
        if (index >= state->directory.count) break;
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
}

static void preview_line(WINDOW *window, int row, int width, const char *label, const char *value) {
    if (row >= getmaxy(window) - 1) return;
    char line[SYNAPSE_PATH_MAX + 128];
    snprintf(line, sizeof(line), "%s%s", label, value ? value : "");
    truncate_text(line, width - 2);
    mvwaddnstr(window, row, 1, line, width - 2);
}

static void permission_text(mode_t mode, char output[10]) {
    static const mode_t bits[] = {S_IRUSR, S_IWUSR, S_IXUSR, S_IRGRP, S_IWGRP, S_IXGRP, S_IROTH, S_IWOTH, S_IXOTH};
    static const char letters[] = "rwxrwxrwx";
    for (size_t i = 0; i < 9; i++) output[i] = mode & bits[i] ? letters[i] : '-';
    output[9] = '\0';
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
    char size_text[64];
    human_size(entry->info.st_size, size_text, sizeof(size_text));
    preview_line(window, 1, width, "Name: ", entry->name);
    preview_line(window, 2, width, "Type: ", file_kind(entry->info.st_mode));
    mvwaddnstr(window, 3, 1, "Icona:", width - 2);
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
    if (!S_ISREG(entry->info.st_mode) || height <= 9) return;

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
            return;
        }
    }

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

static int spawn_detached(char *const arguments[]) {
    int status_pipe[2];
    if (pipe(status_pipe) != 0) return -1;
    (void)fcntl(status_pipe[1], F_SETFD, FD_CLOEXEC);
    pid_t child = fork();
    if (child < 0) { close(status_pipe[0]); close(status_pipe[1]); return -1; }
    if (child == 0) {
        close(status_pipe[0]);
        pid_t grandchild = fork();
        if (grandchild < 0) { int saved = errno; ssize_t reported = write(status_pipe[1], &saved, sizeof(saved)); (void)reported; _exit(127); }
        if (grandchild > 0) _exit(0);
        (void)setsid();
        int null_fd = open("/dev/null", O_RDWR | O_CLOEXEC);
        if (null_fd >= 0) {
            (void)dup2(null_fd, STDIN_FILENO);
            (void)dup2(null_fd, STDOUT_FILENO);
            (void)dup2(null_fd, STDERR_FILENO);
            if (null_fd > STDERR_FILENO) close(null_fd);
        }
        execvp(arguments[0], arguments);
        int saved = errno;
        ssize_t reported = write(status_pipe[1], &saved, sizeof(saved));
        (void)reported;
        _exit(127);
    }
    close(status_pipe[1]);
    int wait_status;
    while (waitpid(child, &wait_status, 0) < 0 && errno == EINTR) {}
    int saved = 0;
    ssize_t amount;
    do { amount = read(status_pipe[0], &saved, sizeof(saved)); } while (amount < 0 && errno == EINTR);
    close(status_pipe[0]);
    if (amount > 0) { errno = saved; return -1; }
    return 0;
}

static int spawn_wait_bounded(char *const arguments[], unsigned timeout_ms) {
    pid_t child = fork();
    if (child < 0) return -1;
    if (child == 0) {
        (void)setpgid(0, 0);
        int null_fd = open("/dev/null", O_RDWR | O_CLOEXEC);
        if (null_fd >= 0) {
            (void)dup2(null_fd, STDIN_FILENO);
            (void)dup2(null_fd, STDOUT_FILENO);
            (void)dup2(null_fd, STDERR_FILENO);
            if (null_fd > STDERR_FILENO) close(null_fd);
        }
        execvp(arguments[0], arguments);
        _exit(127);
    }
    (void)setpgid(child, child);
    unsigned elapsed = 0;
    int status = 0;
    while (elapsed < timeout_ms) {
        pid_t result = waitpid(child, &status, WNOHANG);
        if (result == child) return WIFEXITED(status) ? WEXITSTATUS(status) : 128;
        if (result < 0 && errno != EINTR) return -1;
        struct timespec delay = {.tv_sec = 0, .tv_nsec = 50 * 1000 * 1000};
        while (nanosleep(&delay, &delay) != 0 && errno == EINTR) {}
        elapsed += 50;
    }
    (void)kill(-child, SIGTERM);
    struct timespec grace = {.tv_sec = 0, .tv_nsec = 100 * 1000 * 1000};
    while (nanosleep(&grace, &grace) != 0 && errno == EINTR) {}
    if (waitpid(child, &status, WNOHANG) == 0) (void)kill(-child, SIGKILL);
    while (waitpid(child, &status, 0) < 0 && errno == EINTR) {}
    errno = ETIMEDOUT;
    return -1;
}

static int regular_file_is_text(const char *path) {
    size_t size = 0;
    char *content = synapse_read_file(path, 4096, &size);
    if (!content) return 0;
    int text = !looks_binary((const unsigned char *)content, size);
    free(content);
    return text;
}

static const char *document_format_for_name(const char *name) {
    const char *dot = strrchr(name, '.');
    if (!dot) return NULL;
    if (synapse_ascii_casecmp(dot, ".md") == 0
        || synapse_ascii_casecmp(dot, ".markdown") == 0
        || synapse_ascii_casecmp(dot, ".mdown") == 0) return "markdown";
    if (synapse_ascii_casecmp(dot, ".adoc") == 0
        || synapse_ascii_casecmp(dot, ".asciidoc") == 0) return "asciidoc";
    if (synapse_ascii_casecmp(dot, ".rst") == 0
        || synapse_ascii_casecmp(dot, ".rest") == 0) return "rst";
    return NULL;
}

static int name_is_synchart(const char *name) {
    const char *dot = strrchr(name, '.');
    return dot && synapse_ascii_casecmp(dot, ".synchart") == 0;
}

static int resolve_path_executable(const char *name, char *resolved, size_t resolved_size) {
    const char *path = getenv("PATH");
    if (!path || strlen(path) > 16384) {
        errno = ENOENT;
        return -1;
    }
    const char *cursor = path;
    while (1) {
        const char *separator = strchr(cursor, ':');
        size_t directory_size = separator ? (size_t)(separator - cursor) : strlen(cursor);
        if (directory_size > 0 && cursor[0] == '/' && directory_size < SYNAPSE_PATH_MAX / 2) {
            char candidate[SYNAPSE_PATH_MAX];
            int written = snprintf(candidate, sizeof(candidate), "%.*s/%s",
                                   (int)directory_size, cursor, name);
            if (written > 0 && (size_t)written < sizeof(candidate)) {
                char canonical[SYNAPSE_PATH_MAX];
                struct stat status;
                if (realpath(candidate, canonical) && lstat(canonical, &status) == 0
                    && S_ISREG(status.st_mode) && access(canonical, X_OK) == 0) {
                    size_t length = strlen(canonical);
                    if (length >= resolved_size) {
                        errno = ENAMETOOLONG;
                        return -1;
                    }
                    memcpy(resolved, canonical, length + 1);
                    return 0;
                }
            }
        }
        if (!separator) break;
        cursor = separator + 1;
    }
    errno = ENOENT;
    return -1;
}

static int open_external(file_entry *entry, char *message, size_t message_size,
                         const char **message_id) {
    struct stat target = entry->info;
    if (S_ISLNK(target.st_mode) && stat(entry->path, &target) != 0) {
        snprintf(message, message_size, "Invalid symbolic link");
        if (message_id) *message_id = "synapse.files.open.broken-link";
        return -1;
    }
    if (S_ISREG(target.st_mode)) {
        const char *document_format = document_format_for_name(entry->name);
        if (document_format) {
            char provider[SYNAPSE_PATH_MAX], terminal[SYNAPSE_PATH_MAX];
            if (resolve_path_executable("synapse-doc", provider, sizeof(provider)) != 0
                || resolve_path_executable("foot", terminal, sizeof(terminal)) != 0) {
                snprintf(message, message_size, "Document viewer unavailable");
                if (message_id) *message_id = "synapse.files.open.document-unavailable";
                return -1;
            }
            char *arguments[] = {terminal, "--title=Synapse Doc", provider, "tui",
                                 entry->path, "--input", (char *)document_format, NULL};
            if (spawn_detached(arguments) == 0) {
                snprintf(message, message_size, "Opened in Synapse Doc");
                if (message_id) *message_id = "synapse.files.open.document";
                return 0;
            }
            snprintf(message, message_size, "Document viewer unavailable");
            if (message_id) *message_id = "synapse.files.open.document-unavailable";
            return -1;
        }
        if (name_is_synchart(entry->name)) {
            char provider[SYNAPSE_PATH_MAX], terminal[SYNAPSE_PATH_MAX];
            if (resolve_path_executable("synapse-chart", provider, sizeof(provider)) != 0
                || resolve_path_executable("foot", terminal, sizeof(terminal)) != 0) {
                snprintf(message, message_size, "Chart viewer unavailable");
                if (message_id) *message_id = "synapse.files.open.chart-unavailable";
                return -1;
            }
            char *arguments[] = {terminal, "--title=Synapse Chart", provider,
                                 "tui", entry->path, NULL};
            if (spawn_detached(arguments) == 0) {
                snprintf(message, message_size, "Opened in Synapse Chart");
                if (message_id) *message_id = "synapse.files.open.chart";
                return 0;
            }
            snprintf(message, message_size, "Chart viewer unavailable");
            if (message_id) *message_id = "synapse.files.open.chart-unavailable";
            return -1;
        }
    }
    const char *semantic = synapse_file_semantic_icon(entry->name, target.st_mode);
    int visual_media = strcmp(semantic, "image-x-generic") == 0
        || strcmp(semantic, "video-x-generic") == 0 || strcmp(semantic, "audio-x-generic") == 0;
    if (S_ISREG(target.st_mode) && !visual_media && regular_file_is_text(entry->path)) {
        char *arguments[] = {"foot", "--title=Synapse Editor", "nano", "--", entry->path, NULL};
        if (spawn_detached(arguments) == 0) {
            snprintf(message, message_size, "Opened in Nano");
            if (message_id) *message_id = "synapse.files.open.editor";
            return 0;
        }
        snprintf(message, message_size, "Editor unavailable: %s", strerror(errno));
        if (message_id) *message_id = "synapse.files.open.editor-unavailable";
        return -1;
    }
    char *arguments[] = {"xdg-open", entry->path, NULL};
    int result = spawn_wait_bounded(arguments, 3000);
    if (result == 0) {
        snprintf(message, message_size, "Open requested");
        if (message_id) *message_id = "synapse.files.open.requested";
        return 0;
    }
    snprintf(message, message_size, result < 0 && errno == ETIMEDOUT
             ? "Open timed out" : "No associated application");
    if (message_id) *message_id = result < 0 && errno == ETIMEDOUT
        ? "synapse.files.open.timeout" : "synapse.files.open.unassociated";
    return -1;
}

static int command_open(const char *path, int json) {
    struct stat original;
    if (lstat(path, &original) != 0) {
        perror("synapse-files: path");
        return 1;
    }
    char resolved[SYNAPSE_PATH_MAX];
    struct stat target;
    int broken_symlink = S_ISLNK(original.st_mode) && stat(path, &target) != 0;
    if (broken_symlink) {
        if (path[0] == '/') {
            if (snprintf(resolved, sizeof(resolved), "%s", path) < 0
                || strlen(path) >= sizeof(resolved)) {
                errno = ENAMETOOLONG;
                return 1;
            }
        } else {
            char current[SYNAPSE_PATH_MAX];
            if (!getcwd(current, sizeof(current))) return 1;
            int written = snprintf(resolved, sizeof(resolved), "%s/%s", current, path);
            if (written < 0 || (size_t)written >= sizeof(resolved)) {
                errno = ENAMETOOLONG;
                return 1;
            }
        }
    } else if (!realpath(path, resolved)) {
        perror("synapse-files: path");
        return 1;
    }
    file_entry entry = {0};
    const char *base = strrchr(resolved, '/');
    entry.name = (char *)(base && base[1] ? base + 1 : resolved);
    if (snprintf(entry.path, sizeof(entry.path), "%s", resolved) < 0
        || strlen(resolved) >= sizeof(entry.path)) {
        errno = ENAMETOOLONG;
        return 1;
    }
    entry.info = original;
    char message[256] = "";
    const char *message_id = "synapse.files.open.failed";
    int result = open_external(&entry, message, sizeof(message), &message_id);
    if (json) {
        fputs("{\"schema\":\"synapse.files.open/v1\",\"ok\":", stdout);
        fputs(result == 0 ? "true" : "false", stdout);
        fputs(",\"messageId\":", stdout); synapse_json_string(stdout, message_id);
        fputs("}\n", stdout);
    } else {
        fprintf(result == 0 ? stdout : stderr, "%s\n", message);
    }
    return result == 0 ? 0 : 1;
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

static int run_tui(const char *initial_path, int initial_hidden) {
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
        int places_available = places_width > 0 && state.place_count > 0;
        if (!places_available && state.focus == TUI_FOCUS_PLACES) state.focus = TUI_FOCUS_FILES;

        WINDOW *places_window = places_width ? newwin(body_height, places_width, 0, 0) : NULL;
        WINDOW *files_window = newwin(body_height, files_width, 0, places_width);
        WINDOW *preview_window = preview_width ? newwin(body_height, preview_width, 0, places_width + files_width) : NULL;
        if (places_window) draw_places(places_window, &state);
        draw_files(files_window, &state);
        if (preview_window) draw_preview(preview_window, &state);
        draw_footer(&state);
        wnoutrefresh(stdscr);
        if (places_window) wnoutrefresh(places_window);
        wnoutrefresh(files_window);
        if (preview_window) wnoutrefresh(preview_window);
        doupdate();

        int key = getch();
        if (places_window) delwin(places_window);
        delwin(files_window);
        if (preview_window) delwin(preview_window);

        if (state.filtering) {
            if (key == 27 || key == '\n' || key == KEY_ENTER) {
                state.filtering = 0;
                curs_set(0);
            } else if (key == KEY_BACKSPACE || key == 127 || key == '\b') {
                if (state.filter_length) state.filter[--state.filter_length] = '\0';
                browser_reload(&state);
            } else if (key >= 32 && key < 127 && state.filter_length < FILTER_MAX) {
                state.filter[state.filter_length++] = (char)key;
                state.filter[state.filter_length] = '\0';
                browser_reload(&state);
            }
            continue;
        }

        if (key == 'q') {
            running = 0;
            continue;
        }
        if (key == '?') {
            show_help(&state);
            continue;
        }
        if (key == '\t' || key == KEY_BTAB) {
            if (places_available) state.focus = state.focus == TUI_FOCUS_FILES
                ? TUI_FOCUS_PLACES : TUI_FOCUS_FILES;
            continue;
        }
        if (key == KEY_MOUSE) {
            MEVENT event;
            if (getmouse(&event) != OK) continue;
            int in_places = places_available && event.x >= 0 && event.x < places_width;
            int in_files = event.x >= places_width && event.x < places_width + files_width;
            if ((event.bstate & BUTTON1_DOUBLE_CLICKED) && event.y > 0 && event.y < body_height) {
                if (in_places) {
                    size_t index = state.place_scroll + (size_t)(event.y - 1);
                    if (index < state.place_count) {
                        state.place_selected = index;
                        activate_selected_place(&state);
                    }
                } else if (in_files) {
                    size_t index = state.scroll + (size_t)(event.y - 1);
                    if (index < state.directory.count) {
                        state.focus = TUI_FOCUS_FILES;
                        state.selected = index;
                        enter_selected(&state);
                    }
                }
            } else if ((event.bstate & BUTTON1_CLICKED) && event.y > 0 && event.y < body_height) {
                if (in_places) {
                    size_t index = state.place_scroll + (size_t)(event.y - 1);
                    if (index < state.place_count) {
                        state.place_selected = index;
                        state.focus = TUI_FOCUS_PLACES;
                        (void)change_directory(&state, state.places[index].path);
                        state.focus = TUI_FOCUS_PLACES;
                    }
                } else if (in_files) {
                    size_t index = state.scroll + (size_t)(event.y - 1);
                    if (index < state.directory.count) {
                        state.focus = TUI_FOCUS_FILES;
                        state.selected = index;
                    }
                }
            } else if (event.bstate & BUTTON4_PRESSED) {
                if (in_places) {
                    state.focus = TUI_FOCUS_PLACES;
                    if (state.place_selected > 0) state.place_selected--;
                } else {
                    state.focus = TUI_FOCUS_FILES;
                    if (state.selected > 0) state.selected--;
                }
            } else if (event.bstate & BUTTON5_PRESSED) {
                if (in_places) {
                    state.focus = TUI_FOCUS_PLACES;
                    if (state.place_selected + 1 < state.place_count) state.place_selected++;
                } else {
                    state.focus = TUI_FOCUS_FILES;
                    if (state.selected + 1 < state.directory.count) state.selected++;
                }
            }
            continue;
        }

        if (state.focus == TUI_FOCUS_PLACES) {
            size_t page = body_height > 2 ? (size_t)(body_height - 2) : 1;
            switch (key) {
            case 27:
                state.focus = TUI_FOCUS_FILES;
                break;
            case 'j': case KEY_DOWN:
                if (state.place_selected + 1 < state.place_count) state.place_selected++;
                break;
            case 'k': case KEY_UP:
                if (state.place_selected > 0) state.place_selected--;
                break;
            case 'l': case 'o': case KEY_RIGHT: case '\n': case KEY_ENTER:
                activate_selected_place(&state);
                break;
            case 'g':
                state.place_selected = 0;
                break;
            case 'G':
                if (state.place_count) state.place_selected = state.place_count - 1;
                break;
            case KEY_NPAGE:
                if (state.place_count) {
                    size_t last = state.place_count - 1;
                    state.place_selected = state.place_selected + page < last
                        ? state.place_selected + page : last;
                }
                break;
            case KEY_PPAGE:
                state.place_selected = state.place_selected > page
                    ? state.place_selected - page : 0;
                break;
            default:
                break;
            }
            continue;
        }

        switch (key) {
        case 27:
            if (state.marked_count) clear_marks(&state);
            else running = 0;
            break;
        case ' ':
            toggle_mark(&state);
            if (state.selected + 1 < state.directory.count) state.selected++;
            break;
        case 'A': tui_mark_all(&state); break;
        case 'c': case KEY_F(5):
            if (clipboard_set(&state, 0) != 0) snprintf(state.message, sizeof(state.message), "No items to copy");
            break;
        case 'x': case KEY_F(6):
            if (clipboard_set(&state, 1) != 0) snprintf(state.message, sizeof(state.message), "No items to move");
            break;
        case 'p': tui_paste(&state); break;
        case 'r': case KEY_F(2): tui_rename(&state); break;
        case 'n': case KEY_F(7): tui_create(&state, 1); break;
        case 'N': tui_create(&state, 0); break;
        case 'a': tui_create_archive(&state); break;
        case 'e': tui_extract(&state); break;
        case 'd': case KEY_F(8): tui_selected_action(&state, "trash"); break;
        case 'D': case KEY_SDC: tui_selected_action(&state, "delete"); break;
        case 'u': tui_restore(&state); break;
        case 'o': enter_selected(&state); break;
        case 'j': case KEY_DOWN:
            if (state.selected + 1 < state.directory.count) state.selected++;
            break;
        case 'k': case KEY_UP:
            if (state.selected > 0) state.selected--;
            break;
        case 'l': case KEY_RIGHT: case '\n': case KEY_ENTER:
            enter_selected(&state);
            break;
        case KEY_LEFT:
            if (places_available) state.focus = TUI_FOCUS_PLACES;
            else parent_directory(&state);
            break;
        case 'h': case KEY_BACKSPACE:
            parent_directory(&state);
            break;
        case '/':
            state.filtering = 1;
            curs_set(1);
            break;
        case '.':
            state.show_hidden = !state.show_hidden;
            browser_reload(&state);
            break;
        case 'g': state.selected = 0; break;
        case 'G': if (state.directory.count) state.selected = state.directory.count - 1; break;
        case KEY_NPAGE:
            state.selected = state.directory.count ? (state.selected + 10 < state.directory.count ? state.selected + 10 : state.directory.count - 1) : 0;
            break;
        case KEY_PPAGE: state.selected = state.selected > 10 ? state.selected - 10 : 0; break;
        default: break;
        }
    }

    endwin();
    directory_clear(&state.directory);
    clear_marks(&state);
    clear_clipboard(&state);
    return 0;
}

static void usage(FILE *out) {
    fputs("Usage:\n"
          "  synapse-files tui [PATH] [--hidden]\n"
          "  synapse-files list [PATH] [--format text|json] [--hidden] [--limit 1..4096]\n"
          "  synapse-files places [--format text|json]\n"
          "  synapse-files preview PATH [--format text|json]\n"
          "  synapse-files directory-summary PATH [--hidden] [--limit 1..4096] [--format text|json]\n"
          "  synapse-files open PATH [--format text|json]\n"
          "  synapse-files complete ABSOLUTE-PREFIX [--limit 1..128] [--format text|json]\n"
          "  synapse-files search ROOT QUERY [--limit 1..256] [--entry-limit 1..1000000]\n"
          "                       [--depth-limit 0..64] [--deadline-ms 0..60000]\n"
          "                       [--type any|file|directory] [--extension EXT]\n"
          "                       [--hidden] [--format text|json]\n"
          "  synapse-files occupation ROOT [--limit 1..512] [--entry-limit 1..1000000]\n"
          "                           [--depth-limit 0..64] [--deadline-ms 0..60000]\n"
          "                           [--hidden] [--format text|json]\n"
          "  synapse-files archive-list PATH [--format text|json]\n"
          "  synapse-files trash-list [--format text|json]\n"
          "  synapse-files plan ACTION PATH... [--to DEST] [--format text|json]\n"
          "  synapse-files apply ACTION PATH... [--to DEST] --confirm TOKEN [--format text|json]\n"
          "  synapse-files plan batch-rename PATH... --rule prefix|suffix --text TEXT [--format text|json]\n"
          "  synapse-files plan batch-rename PATH... --rule replace --match TEXT --replacement TEXT [--format text|json]\n"
          "\nActions: mkdir touch rename copy move trash restore delete extract archive batch-rename\n", out);
}

static int valid_format(const char *format) {
    return strcmp(format, "text") == 0 || strcmp(format, "json") == 0;
}

static int parse_list_limit(const char *value, size_t *limit) {
    if (!value || !value[0]) return -1;
    errno = 0;
    char *end = NULL;
    unsigned long parsed = strtoul(value, &end, 10);
    if (errno || !end || *end || parsed == 0 || parsed > LIST_MAX_LIMIT) return -1;
    *limit = (size_t)parsed;
    return 0;
}

static int parse_u64_range(const char *value, uint64_t minimum, uint64_t maximum,
                           uint64_t *result) {
    if (!value || !*value || !result) return -1;
    errno = 0;
    char *end = NULL;
    unsigned long long parsed = strtoull(value, &end, 10);
    if (errno || !end || *end || parsed < minimum || parsed > maximum) return -1;
    *result = (uint64_t)parsed;
    return 0;
}

static int command_search(int argc, char **argv) {
    if (argc < 4) { usage(stderr); return 2; }
    const char *root = argv[2];
    const char *query = argv[3];
    const char *format = "text";
    const char *extension = "";
    synapse_files_search_config config = {
        .entry_limit = UINT64_C(65536),
        .result_limit = 128,
        .depth_limit = 64,
        .deadline_ms = UINT64_C(2000),
        .show_hidden = 0,
        .type = SYNAPSE_FILES_SEARCH_ANY,
        .extension = extension,
    };
    for (int index = 4; index < argc; ++index) {
        uint64_t parsed = 0;
        if (strcmp(argv[index], "--format") == 0 && index + 1 < argc) {
            format = argv[++index];
        } else if (strcmp(argv[index], "--json") == 0) {
            format = "json";
        } else if (strcmp(argv[index], "--hidden") == 0) {
            config.show_hidden = 1;
        } else if (strcmp(argv[index], "--limit") == 0 && index + 1 < argc &&
                   parse_u64_range(argv[++index], 1, 256, &parsed) == 0) {
            config.result_limit = (size_t)parsed;
        } else if (strcmp(argv[index], "--entry-limit") == 0 && index + 1 < argc &&
                   parse_u64_range(argv[++index], 1, UINT64_C(1000000), &parsed) == 0) {
            config.entry_limit = parsed;
        } else if (strcmp(argv[index], "--depth-limit") == 0 && index + 1 < argc &&
                   parse_u64_range(argv[++index], 0, 64, &parsed) == 0) {
            config.depth_limit = (unsigned)parsed;
        } else if (strcmp(argv[index], "--deadline-ms") == 0 && index + 1 < argc &&
                   parse_u64_range(argv[++index], 0, UINT64_C(60000), &parsed) == 0) {
            config.deadline_ms = parsed;
        } else if (strcmp(argv[index], "--type") == 0 && index + 1 < argc) {
            const char *type = argv[++index];
            if (strcmp(type, "any") == 0) config.type = SYNAPSE_FILES_SEARCH_ANY;
            else if (strcmp(type, "file") == 0) config.type = SYNAPSE_FILES_SEARCH_FILE;
            else if (strcmp(type, "directory") == 0)
                config.type = SYNAPSE_FILES_SEARCH_DIRECTORY;
            else { fputs("synapse-files: search type must be any, file or directory\n", stderr); return 2; }
        } else if (strcmp(argv[index], "--extension") == 0 && index + 1 < argc) {
            extension = argv[++index];
            config.extension = extension;
        } else {
            fputs("synapse-files: invalid bounded search option\n", stderr);
            return 2;
        }
    }
    if (!valid_format(format)) {
        fputs("synapse-files: format must be text or json\n", stderr);
        return 2;
    }
    synapse_files_search_result result;
    char error[512] = "";
    if (synapse_files_search_run(root, query, &config, &result, error, sizeof(error)) != 0) {
        fprintf(stderr, "synapse-files: %s\n", error[0] ? error : strerror(errno));
        return errno == EINVAL ? 2 : 1;
    }
    if (strcmp(format, "json") == 0) synapse_files_search_print_json(&result);
    else synapse_files_search_print_text(&result);
    synapse_files_search_destroy(&result);
    return 0;
}

static int command_occupation(int argc, char **argv) {
    if (argc < 3) { usage(stderr); return 2; }
    const char *root = argv[2];
    const char *format = "text";
    synapse_files_occupation_config config = {
        .entry_limit = UINT64_C(65536),
        .result_limit = 256,
        .depth_limit = 64,
        .deadline_ms = UINT64_C(2500),
        .show_hidden = 0,
    };
    for (int index = 3; index < argc; ++index) {
        uint64_t parsed = 0;
        if (strcmp(argv[index], "--format") == 0 && index + 1 < argc) {
            format = argv[++index];
        } else if (strcmp(argv[index], "--json") == 0) {
            format = "json";
        } else if (strcmp(argv[index], "--hidden") == 0) {
            config.show_hidden = 1;
        } else if (strcmp(argv[index], "--limit") == 0 && index + 1 < argc
                   && parse_u64_range(argv[++index], 1, 512, &parsed) == 0) {
            config.result_limit = (size_t)parsed;
        } else if (strcmp(argv[index], "--entry-limit") == 0 && index + 1 < argc
                   && parse_u64_range(argv[++index], 1, UINT64_C(1000000), &parsed) == 0) {
            config.entry_limit = parsed;
        } else if (strcmp(argv[index], "--depth-limit") == 0 && index + 1 < argc
                   && parse_u64_range(argv[++index], 0, 64, &parsed) == 0) {
            config.depth_limit = (unsigned)parsed;
        } else if (strcmp(argv[index], "--deadline-ms") == 0 && index + 1 < argc
                   && parse_u64_range(argv[++index], 0, UINT64_C(60000), &parsed) == 0) {
            config.deadline_ms = parsed;
        } else {
            fputs("synapse-files: invalid bounded occupation option\n", stderr);
            return 2;
        }
    }
    if (!valid_format(format)) {
        fputs("synapse-files: format must be text or json\n", stderr);
        return 2;
    }
    synapse_files_occupation_result result;
    char error[512] = "";
    if (synapse_files_occupation_run(root, &config, &result, error, sizeof(error)) != 0) {
        fprintf(stderr, "synapse-files: %s\n", error[0] ? error : strerror(errno));
        return errno == EINVAL ? 2 : 1;
    }
    if (strcmp(format, "json") == 0) synapse_files_occupation_print_json(&result);
    else synapse_files_occupation_print_text(&result);
    synapse_files_occupation_destroy(&result);
    return 0;
}

static int command_mutation(int argc, char **argv, int apply) {
    if (argc < 4) { usage(stderr); return 2; }
    const char *action = argv[2], *destination = NULL, *confirmation = NULL, *format = "text";
    const char *rule = NULL, *text = NULL, *match = NULL, *replacement = NULL;
    const char *operands[SYNAPSE_FILES_MAX_OPERANDS];
    size_t operand_count = 0;
    for (int index = 3; index < argc; index++) {
        if (strcmp(argv[index], "--to") == 0 && index + 1 < argc && !destination)
            destination = argv[++index];
        else if (strcmp(argv[index], "--confirm") == 0 && index + 1 < argc && !confirmation)
            confirmation = argv[++index];
        else if (strcmp(argv[index], "--format") == 0 && index + 1 < argc) format = argv[++index];
        else if (strcmp(argv[index], "--rule") == 0 && index + 1 < argc && !rule)
            rule = argv[++index];
        else if (strcmp(argv[index], "--text") == 0 && index + 1 < argc && !text)
            text = argv[++index];
        else if (strcmp(argv[index], "--match") == 0 && index + 1 < argc && !match)
            match = argv[++index];
        else if (strcmp(argv[index], "--replacement") == 0 && index + 1 < argc && !replacement)
            replacement = argv[++index];
        else if (strcmp(argv[index], "--json") == 0) format = "json";
        else if (argv[index][0] == '-' && strcmp(argv[index], "-") != 0) { usage(stderr); return 2; }
        else if (operand_count < SYNAPSE_FILES_MAX_OPERANDS) operands[operand_count++] = argv[index];
        else { fputs("synapse-files: too many operands\n", stderr); return 2; }
    }
    if (!valid_format(format)) { fputs("synapse-files: format must be text or json\n", stderr); return 2; }
    char error[512] = "";
    if (strcmp(action, "batch-rename") == 0) {
        if (destination || (!apply && confirmation) || !rule) {
            fputs("synapse-files: invalid batch-rename options\n", stderr);
            return 2;
        }
        synapse_batch_rename_plan batch;
        if (synapse_batch_rename_plan_build(operands, operand_count, rule, text, match,
                                            replacement, &batch, error, sizeof(error)) != 0) {
            fprintf(stderr, "synapse-files: %s\n", error[0] ? error : strerror(errno));
            return 1;
        }
        int json = strcmp(format, "json") == 0;
        if (!apply) {
            if (json) synapse_batch_rename_print_json(&batch, "plan", NULL);
            else synapse_batch_rename_print_text(&batch, "plan", NULL);
            synapse_batch_rename_plan_destroy(&batch);
            return 0;
        }
        if (!confirmation || strcmp(confirmation, batch.confirmation) != 0) {
            fprintf(stderr, "synapse-files: exact confirmation required: %s\n",
                    batch.confirmation);
            synapse_batch_rename_plan_destroy(&batch);
            return 2;
        }
        synapse_batch_rename_result result;
        if (synapse_batch_rename_plan_apply(&batch, &result, error, sizeof(error)) != 0) {
            fprintf(stderr, "synapse-files: %s\n", error[0] ? error : strerror(errno));
            synapse_batch_rename_plan_destroy(&batch);
            return 1;
        }
        if (json) synapse_batch_rename_print_json(&batch, "apply", &result);
        else synapse_batch_rename_print_text(&batch, "apply", &result);
        synapse_batch_rename_plan_destroy(&batch);
        return 0;
    }
    if (rule || text || match || replacement) {
        fputs("synapse-files: batch-rename options require the batch-rename action\n", stderr);
        return 2;
    }
    synapse_file_plan plan;
    if (synapse_file_plan_build(action, operands, operand_count, destination, &plan, error, sizeof(error)) != 0) {
        fprintf(stderr, "synapse-files: %s\n", error[0] ? error : strerror(errno));
        return 1;
    }
    int json = strcmp(format, "json") == 0;
    if (!apply) {
        if (json) synapse_file_plan_print_json(&plan, "plan", NULL);
        else synapse_file_plan_print_text(&plan, "plan", NULL);
        synapse_file_plan_destroy(&plan);
        return 0;
    }
    if (!confirmation || strcmp(confirmation, plan.confirmation) != 0) {
        fprintf(stderr, "synapse-files: exact confirmation required: %s\n", plan.confirmation);
        synapse_file_plan_destroy(&plan);
        return 2;
    }
    synapse_file_result result;
    if (synapse_file_plan_apply(&plan, &result, error, sizeof(error)) != 0) {
        fprintf(stderr, "synapse-files: %s\n", error[0] ? error : strerror(errno));
        synapse_file_result_destroy(&result);
        synapse_file_plan_destroy(&plan);
        return 1;
    }
    if (json) synapse_file_plan_print_json(&plan, "apply", &result);
    else synapse_file_plan_print_text(&plan, "apply", &result);
    synapse_file_result_destroy(&result);
    synapse_file_plan_destroy(&plan);
    return 0;
}

int main(int argc, char **argv) {
    if (argc == 2 && strcmp(argv[1], "--version") == 0) {
        printf("synapse-files %s\n", SYNAPSE_FILES_VERSION);
        return 0;
    }
    if (argc < 2 || strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0) {
        usage(argc < 2 ? stderr : stdout);
        return argc < 2 ? 2 : 0;
    }
    if (strcmp(argv[1], "plan") == 0) return command_mutation(argc, argv, 0);
    if (strcmp(argv[1], "apply") == 0) return command_mutation(argc, argv, 1);
    if (strcmp(argv[1], "search") == 0) return command_search(argc, argv);
    if (strcmp(argv[1], "occupation") == 0) return command_occupation(argc, argv);

    const char *command = argv[1], *path = ".", *format = "text";
    int hidden = 0, path_set = 0, limit_set = 0;
    size_t list_limit = LIST_DEFAULT_LIMIT;
    for (int index = 2; index < argc; index++) {
        if (strcmp(argv[index], "--format") == 0 && index + 1 < argc) format = argv[++index];
        else if (strcmp(argv[index], "--json") == 0) format = "json";
        else if (strcmp(argv[index], "--hidden") == 0) hidden = 1;
        else if (strcmp(argv[index], "--limit") == 0 && index + 1 < argc) {
            if (parse_list_limit(argv[++index], &list_limit) != 0) {
                fputs("synapse-files: limit must be between 1 and 4096\n", stderr);
                return 2;
            }
            limit_set = 1;
        }
        else if (!path_set) { path = argv[index]; path_set = 1; }
        else { usage(stderr); return 2; }
    }
    if (!valid_format(format)) { fputs("synapse-files: format must be text or json\n", stderr); return 2; }
    int json = strcmp(format, "json") == 0;
    if (strcmp(command, "tui") == 0 && !limit_set) return run_tui(path, hidden);
    if (strcmp(command, "list") == 0) return command_list(path, json, hidden, list_limit);
    if (strcmp(command, "places") == 0 && !path_set && !hidden && !limit_set) return command_places(json);
    if (strcmp(command, "preview") == 0 && path_set && !hidden && !limit_set) return command_preview(path, json);
    if (strcmp(command, "directory-summary") == 0 && path_set)
        return command_directory_summary(path, json, hidden, list_limit);
    if (strcmp(command, "open") == 0 && path_set && !hidden && !limit_set) return command_open(path, json);
    if (strcmp(command, "complete") == 0 && path_set && !hidden) {
        size_t completion_limit = limit_set ? list_limit : COMPLETION_DEFAULT_LIMIT;
        if (completion_limit > COMPLETION_MAX_LIMIT) {
            fputs("synapse-files: completion limit must be between 1 and 128\n", stderr);
            return 2;
        }
        return command_complete(path, json, completion_limit);
    }
    if (strcmp(command, "archive-list") == 0 && path_set) {
        char error[512] = "";
        if (synapse_archive_list(path, json, error, sizeof(error)) != 0) {
            fprintf(stderr, "synapse-files: %s\n", error[0] ? error : strerror(errno));
            return 1;
        }
        return 0;
    }
    if (strcmp(command, "trash-list") == 0 && !path_set) {
        char error[512] = "";
        if (synapse_file_trash_list(json, error, sizeof(error)) != 0) {
            fprintf(stderr, "synapse-files: %s\n", error[0] ? error : strerror(errno));
            return 1;
        }
        return 0;
    }
    usage(stderr);
    return 2;
}
