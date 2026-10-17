// SPDX-License-Identifier: MIT
#define _POSIX_C_SOURCE 200809L

#include "synapse_files_occupation.h"

#include <synapse/core.h>

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#define OCCUPATION_MAX_RESULTS 512U
#define OCCUPATION_MAX_ENTRIES UINT64_C(1000000)
#define OCCUPATION_MAX_DEPTH 64U
#define OCCUPATION_MAX_DEADLINE_MS UINT64_C(60000)
#define OCCUPATION_MAX_JSON UINT64_C(9007199254740991)

typedef struct {
    dev_t device;
    ino_t inode;
    unsigned char used;
} inode_slot;

typedef struct {
    char *name;
    char *path;
    struct stat information;
} root_entry;

typedef struct {
    synapse_files_occupation_result *result;
    const synapse_files_occupation_config *config;
    dev_t root_device;
    inode_slot *inodes;
    size_t inode_capacity;
    struct timespec started;
    int stopped;
} scan_context;

static void set_error(char *error, size_t capacity, const char *format, ...) {
    if (!error || capacity == 0) return;
    va_list arguments;
    va_start(arguments, format);
    (void)vsnprintf(error, capacity, format, arguments);
    va_end(arguments);
}

static uint64_t mix64(uint64_t value) {
    value ^= value >> 30;
    value *= UINT64_C(0xbf58476d1ce4e5b9);
    value ^= value >> 27;
    value *= UINT64_C(0x94d049bb133111eb);
    return value ^ (value >> 31);
}

static size_t next_power_of_two(size_t value) {
    size_t result = 1;
    while (result < value && result <= SIZE_MAX / 2) result <<= 1;
    return result;
}

static int inode_first_seen(scan_context *context, const struct stat *information) {
    if (!context->inodes || context->inode_capacity == 0) return 1;
    const uint64_t key = mix64((uint64_t)information->st_dev)
        ^ mix64((uint64_t)information->st_ino + UINT64_C(0x9e3779b97f4a7c15));
    size_t slot = (size_t)key & (context->inode_capacity - 1);
    for (size_t probe = 0; probe < context->inode_capacity; ++probe) {
        inode_slot *entry = &context->inodes[slot];
        if (!entry->used) {
            entry->used = 1;
            entry->device = information->st_dev;
            entry->inode = information->st_ino;
            return 1;
        }
        if (entry->device == information->st_dev && entry->inode == information->st_ino)
            return 0;
        slot = (slot + 1) & (context->inode_capacity - 1);
    }
    context->result->overflow_hit = 1;
    return 1;
}

static uint64_t elapsed_milliseconds(const struct timespec *started) {
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) return 0;
    uint64_t seconds = now.tv_sec >= started->tv_sec
        ? (uint64_t)(now.tv_sec - started->tv_sec) : 0;
    int64_t nanoseconds = (int64_t)now.tv_nsec - (int64_t)started->tv_nsec;
    if (nanoseconds < 0 && seconds > 0) {
        seconds--;
        nanoseconds += INT64_C(1000000000);
    }
    if (seconds > UINT64_MAX / 1000) return UINT64_MAX;
    return seconds * 1000 + (uint64_t)(nanoseconds > 0 ? nanoseconds : 0) / UINT64_C(1000000);
}

static int should_stop(scan_context *context) {
    if (context->stopped) return 1;
    if (context->result->scanned_entries >= context->config->entry_limit) {
        context->result->entry_limit_hit = 1;
        context->stopped = 1;
        return 1;
    }
    if (context->config->deadline_ms > 0
        && elapsed_milliseconds(&context->started) >= context->config->deadline_ms) {
        context->result->deadline_hit = 1;
        context->stopped = 1;
        return 1;
    }
    return 0;
}

static void saturating_add(uint64_t *target, uint64_t value,
                           synapse_files_occupation_result *result) {
    if (*target > OCCUPATION_MAX_JSON - value) {
        *target = OCCUPATION_MAX_JSON;
        result->overflow_hit = 1;
    } else {
        *target += value;
    }
}

static uint64_t stat_logical_bytes(const struct stat *information) {
    return S_ISREG(information->st_mode) && information->st_size > 0
        ? (uint64_t)information->st_size : 0;
}

static uint64_t stat_allocated_bytes(const struct stat *information) {
    if (information->st_blocks <= 0) return 0;
    const uint64_t blocks = (uint64_t)information->st_blocks;
    return blocks > OCCUPATION_MAX_JSON / UINT64_C(512)
        ? OCCUPATION_MAX_JSON : blocks * UINT64_C(512);
}

static const char *kind_for_mode(mode_t mode) {
    if (S_ISDIR(mode)) return "directory";
    if (S_ISREG(mode)) return "file";
    if (S_ISLNK(mode)) return "symlink";
    return "other";
}

static void account_stat(scan_context *context, synapse_files_occupation_item *item,
                         const struct stat *information) {
    context->result->scanned_entries++;
    if (S_ISREG(information->st_mode)) item->file_count++;
    else if (S_ISDIR(information->st_mode)) item->directory_count++;
    else item->other_count++;
    if (inode_first_seen(context, information)) {
        saturating_add(&item->logical_bytes, stat_logical_bytes(information), context->result);
        saturating_add(&item->allocated_bytes, stat_allocated_bytes(information), context->result);
    }
}

static int hidden_name(const char *name, int show_hidden) {
    return !show_hidden && name[0] == '.';
}

static void mark_unreadable(scan_context *context, synapse_files_occupation_item *item) {
    saturating_add(&item->unreadable_count, 1, context->result);
    item->complete = 0;
}

static void scan_directory(scan_context *context, int directory_fd, unsigned depth,
                           synapse_files_occupation_item *item) {
    DIR *stream = fdopendir(directory_fd);
    if (!stream) {
        close(directory_fd);
        mark_unreadable(context, item);
        return;
    }
    const int stream_fd = dirfd(stream);
    if (stream_fd < 0) {
        mark_unreadable(context, item);
        closedir(stream);
        return;
    }
    while (!should_stop(context)) {
        errno = 0;
        struct dirent *entry = readdir(stream);
        if (!entry) {
            if (errno != 0) mark_unreadable(context, item);
            break;
        }
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0
            || hidden_name(entry->d_name, context->config->show_hidden))
            continue;
        struct stat information;
        if (fstatat(stream_fd, entry->d_name, &information, AT_SYMLINK_NOFOLLOW) != 0) {
            mark_unreadable(context, item);
            errno = 0;
            continue;
        }
        account_stat(context, item, &information);
        if (!S_ISDIR(information.st_mode)) continue;
        if (information.st_dev != context->root_device) {
            context->result->skipped_mounts++;
            item->complete = 0;
            continue;
        }
        if (depth >= context->config->depth_limit) {
            context->result->depth_limit_hit = 1;
            item->complete = 0;
            continue;
        }
        int child = openat(stream_fd, entry->d_name,
                           O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
        if (child < 0) {
            mark_unreadable(context, item);
            continue;
        }
        scan_directory(context, child, depth + 1, item);
    }
    if (context->stopped) item->complete = 0;
    closedir(stream);
}

static int compare_root_entries(const void *left, const void *right) {
    const root_entry *a = left;
    const root_entry *b = right;
    return strcmp(a->name, b->name);
}

static int compare_items(const void *left, const void *right) {
    const synapse_files_occupation_item *a = left;
    const synapse_files_occupation_item *b = right;
    if (a->allocated_bytes != b->allocated_bytes)
        return a->allocated_bytes > b->allocated_bytes ? -1 : 1;
    if (a->logical_bytes != b->logical_bytes)
        return a->logical_bytes > b->logical_bytes ? -1 : 1;
    return strcmp(a->name, b->name);
}

static void root_entries_destroy(root_entry *entries, size_t count) {
    for (size_t index = 0; index < count; ++index) {
        free(entries[index].name);
        free(entries[index].path);
    }
    free(entries);
}

static int collect_root_entries(int root_fd, const char *root,
                                const synapse_files_occupation_config *config,
                                root_entry **entries_out, size_t *count_out,
                                int *limit_hit, int *entry_limit_hit,
                                char *error, size_t error_capacity) {
    int duplicate = dup(root_fd);
    if (duplicate < 0) {
        set_error(error, error_capacity, "cannot duplicate root directory");
        return -1;
    }
    DIR *stream = fdopendir(duplicate);
    if (!stream) {
        close(duplicate);
        set_error(error, error_capacity, "cannot enumerate root directory");
        return -1;
    }
    root_entry *entries = calloc(config->result_limit, sizeof(*entries));
    if (!entries) {
        closedir(stream);
        set_error(error, error_capacity, "cannot allocate occupation rows");
        return -1;
    }
    size_t count = 0;
    int read_error = 0;
    uint64_t candidates = 0;
    while (1) {
        errno = 0;
        struct dirent *entry = readdir(stream);
        if (!entry) {
            read_error = errno;
            break;
        }
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0
            || hidden_name(entry->d_name, config->show_hidden))
            continue;
        if (candidates >= config->entry_limit) {
            *entry_limit_hit = 1;
            break;
        }
        candidates++;
        struct stat information;
        if (fstatat(root_fd, entry->d_name, &information, AT_SYMLINK_NOFOLLOW) != 0)
            continue;
        const size_t root_length = strlen(root);
        const size_t name_length = strlen(entry->d_name);
        if (root_length + name_length + 2 >= SYNAPSE_PATH_MAX) continue;
        root_entry candidate = {0};
        candidate.name = strdup(entry->d_name);
        candidate.path = malloc(root_length + name_length + 2);
        if (!candidate.name || !candidate.path) {
            free(candidate.name);
            free(candidate.path);
            root_entries_destroy(entries, count);
            closedir(stream);
            set_error(error, error_capacity, "cannot allocate occupation row");
            return -1;
        }
        size_t path_offset = 0;
        if (strcmp(root, "/") == 0) {
            candidate.path[path_offset++] = '/';
        } else {
            memcpy(candidate.path, root, root_length);
            path_offset = root_length;
            candidate.path[path_offset++] = '/';
        }
        memcpy(candidate.path + path_offset, entry->d_name, name_length);
        candidate.path[path_offset + name_length] = '\0';
        candidate.information = information;
        if (count < config->result_limit) {
            entries[count++] = candidate;
        } else {
            *limit_hit = 1;
            size_t largest = 0;
            for (size_t index = 1; index < count; ++index) {
                if (strcmp(entries[index].name, entries[largest].name) > 0) largest = index;
            }
            if (strcmp(candidate.name, entries[largest].name) < 0) {
                free(entries[largest].name);
                free(entries[largest].path);
                entries[largest] = candidate;
            } else {
                free(candidate.name);
                free(candidate.path);
            }
        }
    }
    if (read_error != 0) {
        root_entries_destroy(entries, count);
        closedir(stream);
        errno = read_error;
        set_error(error, error_capacity, "cannot enumerate root directory");
        return -1;
    }
    closedir(stream);
    if (count > 1) qsort(entries, count, sizeof(*entries), compare_root_entries);
    *entries_out = entries;
    *count_out = count;
    return 0;
}

static void aggregate_result(synapse_files_occupation_result *result) {
    for (size_t index = 0; index < result->item_count; ++index) {
        synapse_files_occupation_item *item = &result->items[index];
        saturating_add(&result->logical_bytes, item->logical_bytes, result);
        saturating_add(&result->allocated_bytes, item->allocated_bytes, result);
        saturating_add(&result->file_count, item->file_count, result);
        saturating_add(&result->directory_count, item->directory_count, result);
        saturating_add(&result->other_count, item->other_count, result);
        saturating_add(&result->unreadable_count, item->unreadable_count, result);
    }
}

int synapse_files_occupation_run(const char *root,
                                 const synapse_files_occupation_config *config,
                                 synapse_files_occupation_result *result,
                                 char *error, size_t error_capacity) {
    if (!root || !config || !result || config->entry_limit == 0
        || config->entry_limit > OCCUPATION_MAX_ENTRIES || config->result_limit == 0
        || config->result_limit > OCCUPATION_MAX_RESULTS
        || config->depth_limit > OCCUPATION_MAX_DEPTH
        || config->deadline_ms > OCCUPATION_MAX_DEADLINE_MS) {
        errno = EINVAL;
        set_error(error, error_capacity, "invalid bounded occupation configuration");
        return -1;
    }
    memset(result, 0, sizeof(*result));
    char canonical[SYNAPSE_PATH_MAX];
    if (!realpath(root, canonical)) {
        set_error(error, error_capacity, "cannot resolve occupation root");
        return -1;
    }
    struct stat root_information;
    if (lstat(canonical, &root_information) != 0 || !S_ISDIR(root_information.st_mode)) {
        errno = ENOTDIR;
        set_error(error, error_capacity, "occupation root is not a directory");
        return -1;
    }
    int root_fd = open(canonical, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    if (root_fd < 0) {
        set_error(error, error_capacity, "cannot open occupation root");
        return -1;
    }
    result->root = strdup(canonical);
    if (!result->root) {
        close(root_fd);
        set_error(error, error_capacity, "cannot allocate occupation root");
        return -1;
    }

    root_entry *entries = NULL;
    size_t entry_count = 0;
    if (collect_root_entries(root_fd, canonical, config, &entries, &entry_count,
                             &result->result_limit_hit, &result->entry_limit_hit,
                             error, error_capacity) != 0) {
        close(root_fd);
        synapse_files_occupation_destroy(result);
        return -1;
    }
    result->items = calloc(entry_count ? entry_count : 1, sizeof(*result->items));
    if (!result->items) {
        root_entries_destroy(entries, entry_count);
        close(root_fd);
        synapse_files_occupation_destroy(result);
        set_error(error, error_capacity, "cannot allocate occupation result");
        return -1;
    }
    result->item_count = entry_count;

    size_t requested_slots = (size_t)(config->entry_limit > SIZE_MAX / 2
        ? SIZE_MAX : config->entry_limit * 2);
    if (requested_slots < 16) requested_slots = 16;
    scan_context context = {
        .result = result,
        .config = config,
        .root_device = root_information.st_dev,
        .inode_capacity = next_power_of_two(requested_slots),
    };
    if (context.inode_capacity < requested_slots
        || context.inode_capacity > SIZE_MAX / sizeof(*context.inodes)) {
        root_entries_destroy(entries, entry_count);
        close(root_fd);
        synapse_files_occupation_destroy(result);
        errno = ENOMEM;
        set_error(error, error_capacity, "occupation inode bound is too large");
        return -1;
    }
    context.inodes = calloc(context.inode_capacity, sizeof(*context.inodes));
    if (!context.inodes || clock_gettime(CLOCK_MONOTONIC, &context.started) != 0) {
        free(context.inodes);
        root_entries_destroy(entries, entry_count);
        close(root_fd);
        synapse_files_occupation_destroy(result);
        set_error(error, error_capacity, "cannot initialize occupation scan");
        return -1;
    }

    for (size_t index = 0; index < entry_count; ++index) {
        synapse_files_occupation_item *item = &result->items[index];
        item->name = entries[index].name;
        item->path = entries[index].path;
        entries[index].name = NULL;
        entries[index].path = NULL;
        (void)snprintf(item->kind, sizeof(item->kind), "%s",
                       kind_for_mode(entries[index].information.st_mode));
        item->navigable = S_ISDIR(entries[index].information.st_mode);
        item->complete = 1;
        if (should_stop(&context)) {
            item->complete = 0;
            continue;
        }
        account_stat(&context, item, &entries[index].information);
        if (!item->navigable) continue;
        if (entries[index].information.st_dev != context.root_device) {
            result->skipped_mounts++;
            item->complete = 0;
            continue;
        }
        int child = openat(root_fd, item->name,
                           O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
        if (child < 0) {
            mark_unreadable(&context, item);
            continue;
        }
        scan_directory(&context, child, 0, item);
    }
    if (context.stopped) {
        for (size_t index = 0; index < entry_count; ++index) {
            if (result->items[index].file_count == 0
                && result->items[index].directory_count == 0
                && result->items[index].other_count == 0)
                result->items[index].complete = 0;
        }
    }
    free(context.inodes);
    root_entries_destroy(entries, entry_count);
    close(root_fd);
    aggregate_result(result);
    if (result->item_count > 1)
        qsort(result->items, result->item_count, sizeof(*result->items), compare_items);
    return 0;
}

static void human_size(uint64_t bytes, char output[64]) {
    static const char *units[] = {"B", "KiB", "MiB", "GiB", "TiB", "PiB"};
    double value = (double)bytes;
    size_t unit = 0;
    while (value >= 1024.0 && unit + 1 < sizeof(units) / sizeof(units[0])) {
        value /= 1024.0;
        unit++;
    }
    if (unit == 0) (void)snprintf(output, 64, "%.0f %s", value, units[unit]);
    else (void)snprintf(output, 64, "%.1f %s", value, units[unit]);
}

void synapse_files_occupation_print_json(const synapse_files_occupation_result *result) {
    if (!result) return;
    char logical[64], allocated[64];
    human_size(result->logical_bytes, logical);
    human_size(result->allocated_bytes, allocated);
    fputs("{\"schema\":\"synapse.files.occupation/v1\",\"root\":", stdout);
    synapse_json_string(stdout, result->root);
    printf(",\"returnedCount\":%zu,\"scannedEntries\":%" PRIu64
           ",\"logicalBytes\":%" PRIu64 ",\"logicalSize\":",
           result->item_count, result->scanned_entries, result->logical_bytes);
    synapse_json_string(stdout, logical);
    printf(",\"allocatedBytes\":%" PRIu64 ",\"allocatedSize\":",
           result->allocated_bytes);
    synapse_json_string(stdout, allocated);
    printf(",\"fileCount\":%" PRIu64 ",\"directoryCount\":%" PRIu64
           ",\"otherCount\":%" PRIu64 ",\"unreadableCount\":%" PRIu64
           ",\"skippedMounts\":%" PRIu64
           ",\"entryLimitHit\":%s,\"resultLimitHit\":%s,\"depthLimitHit\":%s"
           ",\"deadlineHit\":%s,\"overflowHit\":%s,\"items\":[",
           result->file_count, result->directory_count, result->other_count,
           result->unreadable_count, result->skipped_mounts,
           result->entry_limit_hit ? "true" : "false",
           result->result_limit_hit ? "true" : "false",
           result->depth_limit_hit ? "true" : "false",
           result->deadline_hit ? "true" : "false",
           result->overflow_hit ? "true" : "false");
    for (size_t index = 0; index < result->item_count; ++index) {
        const synapse_files_occupation_item *item = &result->items[index];
        char item_logical[64], item_allocated[64];
        human_size(item->logical_bytes, item_logical);
        human_size(item->allocated_bytes, item_allocated);
        if (index) fputc(',', stdout);
        fputs("{\"name\":", stdout); synapse_json_string(stdout, item->name);
        fputs(",\"path\":", stdout); synapse_json_string(stdout, item->path);
        fputs(",\"kind\":", stdout); synapse_json_string(stdout, item->kind);
        printf(",\"logicalBytes\":%" PRIu64 ",\"logicalSize\":", item->logical_bytes);
        synapse_json_string(stdout, item_logical);
        printf(",\"allocatedBytes\":%" PRIu64 ",\"allocatedSize\":", item->allocated_bytes);
        synapse_json_string(stdout, item_allocated);
        printf(",\"fileCount\":%" PRIu64 ",\"directoryCount\":%" PRIu64
               ",\"otherCount\":%" PRIu64 ",\"unreadableCount\":%" PRIu64
               ",\"navigable\":%s,\"complete\":%s}",
               item->file_count, item->directory_count, item->other_count,
               item->unreadable_count, item->navigable ? "true" : "false",
               item->complete ? "true" : "false");
    }
    fputs("]}\n", stdout);
}

void synapse_files_occupation_print_text(const synapse_files_occupation_result *result) {
    if (!result) return;
    char allocated[64];
    human_size(result->allocated_bytes, allocated);
    printf("Folder occupation: %s\nAllocated: %s\n", result->root, allocated);
    for (size_t index = 0; index < result->item_count; ++index) {
        char item_allocated[64];
        human_size(result->items[index].allocated_bytes, item_allocated);
        printf("%s\t%s\t%s\n", item_allocated,
               result->items[index].complete ? "complete" : "partial",
               result->items[index].name);
    }
}

void synapse_files_occupation_destroy(synapse_files_occupation_result *result) {
    if (!result) return;
    free(result->root);
    if (result->items) {
        for (size_t index = 0; index < result->item_count; ++index) {
            free(result->items[index].name);
            free(result->items[index].path);
        }
    }
    free(result->items);
    memset(result, 0, sizeof(*result));
}
