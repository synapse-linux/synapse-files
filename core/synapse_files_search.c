// SPDX-License-Identifier: MIT
#define _GNU_SOURCE

#include "synapse_files_search.h"
#include "synapse_files_ops.h"
#include "synapse_files_batch_rename.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define SEARCH_QUERY_MAX 128U
#define SEARCH_EXTENSION_MAX 32U
#define SEARCH_RESULT_MAX 256U
#define SEARCH_ENTRY_MAX UINT64_C(1000000)
#define SEARCH_DEPTH_MAX 64U
#define SEARCH_DEADLINE_MAX UINT64_C(60000)

typedef struct {
    const synapse_files_search_config *config;
    synapse_files_search_result *result;
    dev_t root_device;
    uint64_t deadline_ns;
} search_state;

static void set_error(char *buffer, size_t size, const char *format, ...) {
    if (!buffer || size == 0) return;
    va_list arguments;
    va_start(arguments, format);
    (void)vsnprintf(buffer, size, format, arguments);
    va_end(arguments);
}

static uint64_t monotonic_ns(void) {
    struct timespec value;
    if (clock_gettime(CLOCK_MONOTONIC, &value) != 0) return 0;
    return (uint64_t)value.tv_sec * UINT64_C(1000000000) + (uint64_t)value.tv_nsec;
}

static int valid_query(const char *query) {
    if (!query || !*query || strlen(query) > SEARCH_QUERY_MAX ||
        !synapse_file_valid_utf8_component(query, SEARCH_QUERY_MAX, 0))
        return 0;
    for (const unsigned char *cursor = (const unsigned char *)query; *cursor; ++cursor)
        if (*cursor < 0x20 || *cursor == 0x7f || *cursor == '/') return 0;
    return 1;
}

static int valid_extension(const char *extension) {
    if (!extension || !*extension) return 1;
    const size_t length = strlen(extension);
    if (length > SEARCH_EXTENSION_MAX) return 0;
    for (const unsigned char *cursor = (const unsigned char *)extension; *cursor; ++cursor) {
        if ((*cursor >= 'A' && *cursor <= 'Z') || (*cursor >= 'a' && *cursor <= 'z') ||
            (*cursor >= '0' && *cursor <= '9') || *cursor == '_' || *cursor == '-' ||
            *cursor == '+')
            continue;
        return 0;
    }
    return 1;
}

static const char *kind_for_mode(mode_t mode) {
    if (S_ISDIR(mode)) return "directory";
    if (S_ISREG(mode)) return "file";
    if (S_ISLNK(mode)) return "symlink";
    if (S_ISCHR(mode)) return "character-device";
    if (S_ISBLK(mode)) return "block-device";
    if (S_ISFIFO(mode)) return "fifo";
    if (S_ISSOCK(mode)) return "socket";
    return "other";
}

static int type_matches(mode_t mode, synapse_files_search_type type) {
    if (type == SYNAPSE_FILES_SEARCH_ANY) return 1;
    if (type == SYNAPSE_FILES_SEARCH_FILE) return S_ISREG(mode);
    return type == SYNAPSE_FILES_SEARCH_DIRECTORY && S_ISDIR(mode);
}

static int extension_matches(const char *name, const char *extension) {
    if (!extension || !*extension) return 1;
    const char *dot = strrchr(name, '.');
    return dot && dot[1] && synapse_ascii_casecmp(dot + 1, extension) == 0;
}

static int deadline_reached(search_state *state) {
    if (state->deadline_ns == 0) return 0;
    const uint64_t now = monotonic_ns();
    if (now != 0 && now >= state->deadline_ns) {
        state->result->deadline_hit = 1;
        return 1;
    }
    return 0;
}

static int compare_items(const void *left, const void *right) {
    const synapse_files_search_item *a = left;
    const synapse_files_search_item *b = right;
    if (a->score != b->score) return b->score - a->score;
    return strcmp(a->path, b->path);
}

static size_t worst_item(const synapse_files_search_result *result) {
    size_t worst = 0;
    for (size_t index = 1; index < result->count; ++index) {
        const synapse_files_search_item *candidate = &result->items[index];
        const synapse_files_search_item *current = &result->items[worst];
        if (candidate->score < current->score ||
            (candidate->score == current->score && strcmp(candidate->path, current->path) > 0))
            worst = index;
    }
    return worst;
}

static void consider_result(search_state *state, const char *name, const char *path,
                            const struct stat *information, int score) {
    synapse_files_search_result *result = state->result;
    size_t destination = result->count;
    if (result->count >= state->config->result_limit) {
        result->result_limit_hit = 1;
        destination = worst_item(result);
        const synapse_files_search_item *worst = &result->items[destination];
        if (score < worst->score || (score == worst->score && strcmp(path, worst->path) >= 0))
            return;
    } else {
        result->count++;
    }
    synapse_files_search_item *item = &result->items[destination];
    memset(item, 0, sizeof(*item));
    (void)snprintf(item->name, sizeof(item->name), "%s", name);
    (void)snprintf(item->path, sizeof(item->path), "%s", path);
    (void)snprintf(item->kind, sizeof(item->kind), "%s", kind_for_mode(information->st_mode));
    (void)snprintf(item->icon, sizeof(item->icon), "%s",
                   synapse_file_semantic_icon(name, information->st_mode));
    item->size = information->st_size;
    item->modified = information->st_mtime;
    item->score = score;
}

static int walk_directory(int descriptor, const char *path, unsigned depth, search_state *state) {
    if (deadline_reached(state)) return 0;
    int duplicate = dup(descriptor);
    if (duplicate < 0) return -1;
    DIR *stream = fdopendir(duplicate);
    if (!stream) {
        const int saved = errno;
        close(duplicate);
        errno = saved;
        return -1;
    }
    state->result->opened_directories++;
    if (depth > state->result->maximum_depth) state->result->maximum_depth = depth;
    int read_error = 0;
    for (;;) {
        if (deadline_reached(state)) break;
        errno = 0;
        struct dirent *entry = readdir(stream);
        if (!entry) {
            read_error = errno;
            break;
        }
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0)
            continue;
        if (!state->config->show_hidden && entry->d_name[0] == '.') continue;
        if (!synapse_file_valid_utf8_component(entry->d_name, 255, 0)) continue;
        if (state->result->scanned_entries >= state->config->entry_limit) {
            state->result->entry_limit_hit = 1;
            break;
        }
        state->result->scanned_entries++;
        struct stat information;
        if (fstatat(descriptor, entry->d_name, &information, AT_SYMLINK_NOFOLLOW) != 0)
            continue;
        char full_path[SYNAPSE_PATH_MAX];
        const int written = snprintf(full_path, sizeof(full_path), "%s%s%s", path,
                                     strcmp(path, "/") == 0 ? "" : "/", entry->d_name);
        if (written < 0 || (size_t)written >= sizeof(full_path)) continue;

        const int score = synapse_fuzzy_score(state->result->query, entry->d_name);
        if (score > 0 && type_matches(information.st_mode, state->config->type) &&
            extension_matches(entry->d_name, state->config->extension)) {
            state->result->matched_entries++;
            consider_result(state, entry->d_name, full_path, &information, score);
        }
        if (depth >= state->config->depth_limit || !S_ISDIR(information.st_mode)) continue;
        if (information.st_dev != state->root_device) {
            state->result->skipped_directories++;
            continue;
        }
        int child = openat(descriptor, entry->d_name,
                           O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
        if (child < 0) {
            state->result->skipped_directories++;
            continue;
        }
        const int status = walk_directory(child, full_path, depth + 1, state);
        const int saved = errno;
        close(child);
        if (status != 0) {
            (void)closedir(stream);
            errno = saved;
            return -1;
        }
        if (state->result->entry_limit_hit || state->result->deadline_hit) break;
    }
    int saved = read_error;
    if (closedir(stream) != 0 && saved == 0) saved = errno;
    if (saved != 0) {
        errno = saved;
        return -1;
    }
    return 0;
}

int synapse_files_search_run(const char *root, const char *query,
                             const synapse_files_search_config *config,
                             synapse_files_search_result *result,
                             char *error, size_t error_size) {
    if (!root || root[0] != '/' || !valid_query(query) || !config || !result ||
        config->entry_limit == 0 || config->entry_limit > SEARCH_ENTRY_MAX ||
        config->result_limit == 0 || config->result_limit > SEARCH_RESULT_MAX ||
        config->depth_limit > SEARCH_DEPTH_MAX || config->deadline_ms > SEARCH_DEADLINE_MAX ||
        config->type < SYNAPSE_FILES_SEARCH_ANY ||
        config->type > SYNAPSE_FILES_SEARCH_DIRECTORY || !valid_extension(config->extension)) {
        errno = EINVAL;
        set_error(error, error_size, "invalid bounded search request");
        return -1;
    }
    memset(result, 0, sizeof(*result));
    if (!realpath(root, result->root)) {
        set_error(error, error_size, "cannot resolve search root: %s", strerror(errno));
        return -1;
    }
    struct stat root_information;
    if (lstat(result->root, &root_information) != 0) {
        set_error(error, error_size, "cannot stat search root: %s", strerror(errno));
        return -1;
    }
    if (!S_ISDIR(root_information.st_mode)) {
        errno = ENOTDIR;
        set_error(error, error_size, "search root is not a directory");
        return -1;
    }
    (void)snprintf(result->query, sizeof(result->query), "%s", query);
    result->items = calloc(config->result_limit, sizeof(*result->items));
    if (!result->items) {
        set_error(error, error_size, "cannot allocate bounded search results");
        return -1;
    }
    int descriptor = open(result->root, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    if (descriptor < 0) {
        set_error(error, error_size, "cannot open search root: %s", strerror(errno));
        synapse_files_search_destroy(result);
        return -1;
    }
    const uint64_t started = monotonic_ns();
    if (started == 0) {
        close(descriptor);
        synapse_files_search_destroy(result);
        errno = EIO;
        set_error(error, error_size, "monotonic clock unavailable");
        return -1;
    }
    search_state state = {
        .config = config,
        .result = result,
        .root_device = root_information.st_dev,
        .deadline_ns = config->deadline_ms
            ? started + config->deadline_ms * UINT64_C(1000000) : 0,
    };
    const int status = walk_directory(descriptor, result->root, 0, &state);
    const int saved = errno;
    close(descriptor);
    if (status != 0) {
        errno = saved;
        set_error(error, error_size, "search traversal failed: %s", strerror(errno));
        synapse_files_search_destroy(result);
        return -1;
    }
    if (result->count > 1)
        qsort(result->items, result->count, sizeof(*result->items), compare_items);
    return 0;
}

void synapse_files_search_destroy(synapse_files_search_result *result) {
    if (!result) return;
    free(result->items);
    memset(result, 0, sizeof(*result));
}

static void human_size(off_t size, char *buffer, size_t capacity) {
    static const char *units[] = {"B", "KiB", "MiB", "GiB", "TiB"};
    double value = size < 0 ? 0 : (double)size;
    size_t unit = 0;
    while (value >= 1024.0 && unit + 1 < sizeof(units) / sizeof(units[0])) {
        value /= 1024.0;
        unit++;
    }
    if (unit == 0) (void)snprintf(buffer, capacity, "%.0f %s", value, units[unit]);
    else (void)snprintf(buffer, capacity, "%.1f %s", value, units[unit]);
}

void synapse_files_search_print_json(const synapse_files_search_result *result) {
    if (!result) return;
    fputs("{\"schema\":\"synapse.files.search/v1\",\"provider\":\"streaming\",\"root\":", stdout);
    synapse_json_string(stdout, result->root);
    fputs(",\"query\":", stdout);
    synapse_json_string(stdout, result->query);
    fprintf(stdout,
            ",\"returnedCount\":%zu,\"scannedEntries\":%" PRIu64
            ",\"matchedEntries\":%" PRIu64 ",\"openedDirectories\":%" PRIu64
            ",\"skippedDirectories\":%" PRIu64
            ",\"maximumDepth\":%u,\"entryLimitHit\":%s,\"resultLimitHit\":%s,"
            "\"deadlineHit\":%s,\"items\":[",
            result->count, result->scanned_entries, result->matched_entries,
            result->opened_directories, result->skipped_directories, result->maximum_depth,
            result->entry_limit_hit ? "true" : "false",
            result->result_limit_hit ? "true" : "false",
            result->deadline_hit ? "true" : "false");
    for (size_t index = 0; index < result->count; ++index) {
        const synapse_files_search_item *item = &result->items[index];
        char size[64];
        human_size(item->size, size, sizeof(size));
        if (index) fputc(',', stdout);
        fputs("{\"name\":", stdout); synapse_json_string(stdout, item->name);
        fputs(",\"path\":", stdout); synapse_json_string(stdout, item->path);
        fputs(",\"kind\":", stdout); synapse_json_string(stdout, item->kind);
        fputs(",\"icon\":", stdout); synapse_json_string(stdout, item->icon);
        fputs(",\"size\":", stdout); synapse_json_string(stdout, size);
        fprintf(stdout, ",\"sizeBytes\":%lld,\"modifiedEpoch\":%lld,\"score\":%d}",
                (long long)item->size, (long long)item->modified, item->score);
    }
    fputs("]}\n", stdout);
}

void synapse_files_search_print_text(const synapse_files_search_result *result) {
    if (!result) return;
    printf("Search root: %s\nQuery: %s\nResults: %zu\n", result->root, result->query,
           result->count);
    for (size_t index = 0; index < result->count; ++index)
        printf("%s\t%s\n", result->items[index].name, result->items[index].path);
    printf("Scanned: %" PRIu64 "\nMatched: %" PRIu64 "\n", result->scanned_entries,
           result->matched_entries);
}
