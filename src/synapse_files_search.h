// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef SYNAPSE_FILES_SEARCH_H
#define SYNAPSE_FILES_SEARCH_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/types.h>

#include <synapse/core.h>

typedef enum {
    SYNAPSE_FILES_SEARCH_ANY = 0,
    SYNAPSE_FILES_SEARCH_FILE,
    SYNAPSE_FILES_SEARCH_DIRECTORY
} synapse_files_search_type;

typedef struct {
    uint64_t entry_limit;
    size_t result_limit;
    unsigned depth_limit;
    uint64_t deadline_ms;
    int show_hidden;
    synapse_files_search_type type;
    const char *extension;
} synapse_files_search_config;

typedef struct {
    char name[256];
    char path[SYNAPSE_PATH_MAX];
    char kind[24];
    char icon[96];
    off_t size;
    time_t modified;
    int score;
} synapse_files_search_item;

typedef struct {
    char root[SYNAPSE_PATH_MAX];
    char query[129];
    synapse_files_search_item *items;
    size_t count;
    uint64_t scanned_entries;
    uint64_t matched_entries;
    uint64_t opened_directories;
    uint64_t skipped_directories;
    unsigned maximum_depth;
    int entry_limit_hit;
    int result_limit_hit;
    int deadline_hit;
} synapse_files_search_result;

int synapse_files_search_run(const char *root, const char *query,
                             const synapse_files_search_config *config,
                             synapse_files_search_result *result,
                             char *error, size_t error_size);
void synapse_files_search_destroy(synapse_files_search_result *result);
void synapse_files_search_print_json(const synapse_files_search_result *result);
void synapse_files_search_print_text(const synapse_files_search_result *result);

#endif
