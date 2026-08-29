// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef SYNAPSE_FILES_BATCH_RENAME_H
#define SYNAPSE_FILES_BATCH_RENAME_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/stat.h>

#include <synapse/core.h>

#include "synapse_files_ops.h"

#define SYNAPSE_BATCH_RENAME_TEXT_MAX 128U

typedef struct {
    char source[SYNAPSE_PATH_MAX];
    char destination[SYNAPSE_PATH_MAX];
    char source_name[256];
    char destination_name[256];
    struct stat identity;
} synapse_batch_rename_row;

typedef struct {
    char rule[16];
    char text[SYNAPSE_BATCH_RENAME_TEXT_MAX + 1];
    char match[SYNAPSE_BATCH_RENAME_TEXT_MAX + 1];
    char replacement[SYNAPSE_BATCH_RENAME_TEXT_MAX + 1];
    char parent[SYNAPSE_PATH_MAX];
    struct stat parent_identity;
    synapse_batch_rename_row *rows;
    size_t row_count;
    char revision[17];
    char confirmation[64];
} synapse_batch_rename_plan;

typedef struct {
    size_t applied_count;
    int rollback_performed;
} synapse_batch_rename_result;

int synapse_file_valid_utf8_component(const char *text, size_t maximum, int allow_empty);
int synapse_file_valid_utf8_path(const char *text, size_t maximum);

void synapse_batch_rename_plan_destroy(synapse_batch_rename_plan *plan);
int synapse_batch_rename_plan_build(const char *const *operands, size_t operand_count,
                                    const char *rule, const char *text, const char *match,
                                    const char *replacement, synapse_batch_rename_plan *plan,
                                    char *error, size_t error_size);
int synapse_batch_rename_plan_apply(const synapse_batch_rename_plan *plan,
                                    synapse_batch_rename_result *result, char *error,
                                    size_t error_size);
void synapse_batch_rename_print_json(const synapse_batch_rename_plan *plan, const char *phase,
                                     const synapse_batch_rename_result *result);
void synapse_batch_rename_print_text(const synapse_batch_rename_plan *plan, const char *phase,
                                     const synapse_batch_rename_result *result);

#endif
