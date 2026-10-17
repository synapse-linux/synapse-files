// SPDX-License-Identifier: MIT
#ifndef SYNAPSE_FILES_OCCUPATION_H
#define SYNAPSE_FILES_OCCUPATION_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

typedef struct {
    uint64_t entry_limit;
    size_t result_limit;
    unsigned depth_limit;
    uint64_t deadline_ms;
    int show_hidden;
} synapse_files_occupation_config;

typedef struct {
    char *name;
    char *path;
    char kind[24];
    uint64_t logical_bytes;
    uint64_t allocated_bytes;
    uint64_t file_count;
    uint64_t directory_count;
    uint64_t other_count;
    uint64_t unreadable_count;
    int navigable;
    int complete;
} synapse_files_occupation_item;

typedef struct {
    char *root;
    synapse_files_occupation_item *items;
    size_t item_count;
    uint64_t scanned_entries;
    uint64_t logical_bytes;
    uint64_t allocated_bytes;
    uint64_t file_count;
    uint64_t directory_count;
    uint64_t other_count;
    uint64_t unreadable_count;
    uint64_t skipped_mounts;
    int entry_limit_hit;
    int result_limit_hit;
    int depth_limit_hit;
    int deadline_hit;
    int overflow_hit;
} synapse_files_occupation_result;

int synapse_files_occupation_run(const char *root,
                                 const synapse_files_occupation_config *config,
                                 synapse_files_occupation_result *result,
                                 char *error, size_t error_capacity);
void synapse_files_occupation_print_json(const synapse_files_occupation_result *result);
void synapse_files_occupation_print_text(const synapse_files_occupation_result *result);
void synapse_files_occupation_destroy(synapse_files_occupation_result *result);

#endif
