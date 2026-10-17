/* SPDX-License-Identifier: MIT */
#ifndef SYNAPSE_FILES_OPS_H
#define SYNAPSE_FILES_OPS_H

#include <stddef.h>
#include <stdio.h>
#include <sys/stat.h>

#include <synapse/core.h>

#define SYNAPSE_FILES_MAX_OPERANDS 256U

typedef enum {
    SYNAPSE_FILE_ICONS_ASCII = 0,
    SYNAPSE_FILE_ICONS_UNICODE = 1,
    SYNAPSE_FILE_ICONS_NERD = 2
} synapse_file_icon_style;

typedef struct {
    char action[16];
    char **sources;
    size_t source_count;
    char destination[SYNAPSE_PATH_MAX];
    int has_destination;
    int destructive;
    char confirmation[64];
} synapse_file_plan;

typedef struct {
    size_t applied_count;
    char **trash_ids;
    size_t trash_id_count;
} synapse_file_result;

void synapse_file_plan_destroy(synapse_file_plan *plan);
void synapse_file_result_destroy(synapse_file_result *result);
int synapse_file_plan_build(const char *action, const char *const *operands, size_t operand_count,
                            const char *destination, synapse_file_plan *plan,
                            char *error, size_t error_size);
int synapse_file_plan_apply(const synapse_file_plan *plan, synapse_file_result *result,
                            char *error, size_t error_size);
void synapse_file_plan_print_json(const synapse_file_plan *plan, const char *phase,
                                  const synapse_file_result *result);
void synapse_file_plan_print_text(const synapse_file_plan *plan, const char *phase,
                                  const synapse_file_result *result);
int synapse_file_trash_list(int json, char *error, size_t error_size);
const char *synapse_file_semantic_icon(const char *name, mode_t mode);
const char *synapse_file_tui_icon(const char *name, mode_t mode, synapse_file_icon_style style);

#endif