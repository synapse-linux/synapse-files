// SPDX-License-Identifier: GPL-3.0-or-later
#define _GNU_SOURCE

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <locale.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define PROBE_VERSION "0.1.0"
#define PATH_LIMIT 4096U
#define QUERY_LIMIT 128U
#define MAX_ENTRY_LIMIT UINT64_C(10000000)
#define MAX_RESULT_LIMIT UINT64_C(1000000)
#define MAX_DEPTH_LIMIT 64U
#define MAX_DEADLINE_MS UINT64_C(60000)

typedef struct {
    const char *query;
    uint64_t entry_limit;
    uint64_t result_limit;
    unsigned depth_limit;
    uint64_t deadline_ns;
} search_config;

typedef struct {
    uint64_t scanned_entries;
    uint64_t matched_entries;
    uint64_t emitted_results;
    uint64_t opened_directories;
    uint64_t skipped_directories;
    unsigned maximum_depth;
    int entry_limit_hit;
    int result_limit_hit;
    int deadline_hit;
    int stopped;
} search_result;

static void usage(FILE *output) {
    fputs("Usage: bounded-search-probe ROOT QUERY --entry-limit N --result-limit N "
          "--depth-limit N [--deadline-ms N] [--format json|text]\n",
          output);
}

static int parse_u64(const char *text, uint64_t minimum, uint64_t maximum, uint64_t *value) {
    if (!text || !*text)
        return -1;
    errno = 0;
    char *end = NULL;
    uintmax_t parsed = strtoumax(text, &end, 10);
    if (errno || !end || *end || parsed < minimum || parsed > maximum)
        return -1;
    *value = (uint64_t)parsed;
    return 0;
}

static int valid_query(const char *query) {
    if (!query)
        return 0;
    size_t length = strlen(query);
    if (length == 0 || length > QUERY_LIMIT)
        return 0;
    for (const unsigned char *cursor = (const unsigned char *)query; *cursor; cursor++)
        if (*cursor < 0x20 || *cursor == 0x7f || *cursor == '/')
            return 0;
    return 1;
}

static uint64_t monotonic_ns(void) {
    struct timespec value;
    if (clock_gettime(CLOCK_MONOTONIC, &value) != 0)
        return 0;
    return (uint64_t)value.tv_sec * UINT64_C(1000000000) + (uint64_t)value.tv_nsec;
}

static int deadline_reached(const search_config *config, search_result *result) {
    if (config->deadline_ns == 0)
        return 0;
    uint64_t now = monotonic_ns();
    if (now != 0 && now >= config->deadline_ns) {
        result->deadline_hit = 1;
        result->stopped = 1;
        return 1;
    }
    return 0;
}

static int name_matches(const char *name, const char *query) { return strstr(name, query) != NULL; }

static int walk_directory(int directory, unsigned depth, const search_config *config,
                          search_result *result) {
    if (result->stopped || deadline_reached(config, result))
        return 0;
    int duplicate = dup(directory);
    if (duplicate < 0)
        return -1;
    DIR *stream = fdopendir(duplicate);
    if (!stream) {
        int saved = errno;
        close(duplicate);
        errno = saved;
        return -1;
    }
    result->opened_directories++;
    if (depth > result->maximum_depth)
        result->maximum_depth = depth;
    int read_error = 0;
    for (;;) {
        if (result->stopped || deadline_reached(config, result))
            break;
        errno = 0;
        struct dirent *entry = readdir(stream);
        if (!entry) {
            read_error = errno;
            break;
        }
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0)
            continue;
        if (result->scanned_entries >= config->entry_limit) {
            result->entry_limit_hit = 1;
            result->stopped = 1;
            break;
        }
        result->scanned_entries++;
        if (name_matches(entry->d_name, config->query)) {
            result->matched_entries++;
            if (result->emitted_results < config->result_limit)
                result->emitted_results++;
            if (result->emitted_results >= config->result_limit) {
                result->result_limit_hit = 1;
                result->stopped = 1;
                break;
            }
        }
        if (depth >= config->depth_limit)
            continue;
        struct stat information;
        if (fstatat(directory, entry->d_name, &information, AT_SYMLINK_NOFOLLOW) != 0)
            continue;
        if (!S_ISDIR(information.st_mode))
            continue;
        int child =
            openat(directory, entry->d_name, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
        if (child < 0) {
            result->skipped_directories++;
            continue;
        }
        int status = walk_directory(child, depth + 1, config, result);
        int saved = errno;
        close(child);
        if (status != 0) {
            closedir(stream);
            errno = saved;
            return -1;
        }
    }
    int saved = read_error;
    if (closedir(stream) != 0 && saved == 0)
        saved = errno;
    if (saved != 0) {
        errno = saved;
        return -1;
    }
    return 0;
}

static long peak_resident_kib(void) {
    FILE *stream = fopen("/proc/self/status", "r");
    if (!stream)
        return -1;
    char line[256];
    long value = -1;
    while (fgets(line, sizeof(line), stream)) {
        if (sscanf(line, "VmHWM: %ld kB", &value) == 1)
            break;
    }
    fclose(stream);
    return value;
}

static void print_json(const search_result *result, uint64_t elapsed_us, long peak_kib) {
    printf("{\"schema\":\"synapse.files.search-benchmark/v1\","
           "\"probeVersion\":\"%s\",\"scannedEntries\":%" PRIu64 ",\"matchedEntries\":%" PRIu64
           ",\"emittedResults\":%" PRIu64 ",\"openedDirectories\":%" PRIu64
           ",\"skippedDirectories\":%" PRIu64
           ",\"maximumDepth\":%u,\"entryLimitHit\":%s,\"resultLimitHit\":%s,"
           "\"deadlineHit\":%s,\"elapsedMicros\":%" PRIu64 ",\"peakResidentKiB\":%ld}\n",
           PROBE_VERSION, result->scanned_entries, result->matched_entries, result->emitted_results,
           result->opened_directories, result->skipped_directories, result->maximum_depth,
           result->entry_limit_hit ? "true" : "false", result->result_limit_hit ? "true" : "false",
           result->deadline_hit ? "true" : "false", elapsed_us, peak_kib);
}

static void print_text(const search_result *result, uint64_t elapsed_us, long peak_kib) {
    printf("Scanned: %" PRIu64 "\nMatched: %" PRIu64 "\nEmitted: %" PRIu64 "\nElapsed us: %" PRIu64
           "\nPeak RSS KiB: %ld\n",
           result->scanned_entries, result->matched_entries, result->emitted_results, elapsed_us,
           peak_kib);
}

int main(int argc, char **argv) {
    (void)setlocale(LC_ALL, "C");
    if (argc == 2 && strcmp(argv[1], "--version") == 0) {
        printf("bounded-search-probe %s\n", PROBE_VERSION);
        return 0;
    }
    if (argc < 3) {
        usage(stderr);
        return 2;
    }
    const char *root_input = argv[1];
    const char *query = argv[2];
    const char *format = "json";
    uint64_t entry_limit = 0;
    uint64_t result_limit = 0;
    uint64_t depth_limit = UINT64_MAX;
    uint64_t deadline_ms = 0;
    for (int index = 3; index < argc; index++) {
        if (strcmp(argv[index], "--entry-limit") == 0 && index + 1 < argc) {
            if (parse_u64(argv[++index], 1, MAX_ENTRY_LIMIT, &entry_limit) != 0)
                return 2;
        } else if (strcmp(argv[index], "--result-limit") == 0 && index + 1 < argc) {
            if (parse_u64(argv[++index], 1, MAX_RESULT_LIMIT, &result_limit) != 0)
                return 2;
        } else if (strcmp(argv[index], "--depth-limit") == 0 && index + 1 < argc) {
            if (parse_u64(argv[++index], 0, MAX_DEPTH_LIMIT, &depth_limit) != 0)
                return 2;
        } else if (strcmp(argv[index], "--deadline-ms") == 0 && index + 1 < argc) {
            if (parse_u64(argv[++index], 0, MAX_DEADLINE_MS, &deadline_ms) != 0)
                return 2;
        } else if (strcmp(argv[index], "--format") == 0 && index + 1 < argc) {
            format = argv[++index];
        } else {
            usage(stderr);
            return 2;
        }
    }
    if (entry_limit == 0 || result_limit == 0 || depth_limit == UINT64_MAX ||
        (strcmp(format, "json") != 0 && strcmp(format, "text") != 0) || !valid_query(query) ||
        !root_input || root_input[0] != '/' || strlen(root_input) >= PATH_LIMIT) {
        usage(stderr);
        return 2;
    }
    char root[PATH_LIMIT];
    if (!realpath(root_input, root)) {
        perror("bounded-search-probe: root");
        return 1;
    }
    int root_descriptor = open(root, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    if (root_descriptor < 0) {
        perror("bounded-search-probe: root");
        return 1;
    }
    uint64_t started = monotonic_ns();
    if (started == 0) {
        close(root_descriptor);
        fputs("bounded-search-probe: monotonic clock unavailable\n", stderr);
        return 1;
    }
    search_config config = {
        .query = query,
        .entry_limit = entry_limit,
        .result_limit = result_limit,
        .depth_limit = (unsigned)depth_limit,
        .deadline_ns = deadline_ms ? started + deadline_ms * UINT64_C(1000000) : 0,
    };
    search_result result = {0};
    int status = walk_directory(root_descriptor, 0, &config, &result);
    int saved = errno;
    close(root_descriptor);
    if (status != 0) {
        errno = saved;
        perror("bounded-search-probe: traversal");
        return 1;
    }
    uint64_t finished = monotonic_ns();
    if (finished == 0 || finished < started) {
        fputs("bounded-search-probe: monotonic clock unavailable\n", stderr);
        return 1;
    }
    long peak_kib = peak_resident_kib();
    uint64_t elapsed_us = (finished - started) / UINT64_C(1000);
    if (strcmp(format, "json") == 0)
        print_json(&result, elapsed_us, peak_kib);
    else
        print_text(&result, elapsed_us, peak_kib);
    return 0;
}
