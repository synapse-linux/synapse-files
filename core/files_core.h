/* SPDX-License-Identifier: MIT */
#ifndef SYNAPSE_FILES_CORE_H
#define SYNAPSE_FILES_CORE_H

#include <synapse/core.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/stat.h>
#include <time.h>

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

/* Helper condivisi fra CLI e TUI; definizioni in core/files_core.c. */
int compare_completion_names(const void *left, const void *right);
int compare_entries(const void *left, const void *right);
int contains_case(const char *text, const char *needle);
void directory_clear(directory_model *model);
int directory_push(directory_model *model, const char *name, const char *path, const struct stat *info);
const char *document_format_for_name(const char *name);
const char *file_kind(mode_t mode);
void human_size(off_t size, char *buffer, size_t capacity);
int load_directory(directory_model *model, const char *path, const char *filter,
                          int show_hidden, size_t max_items, int *truncated);
int looks_binary(const unsigned char *data, size_t size);
int name_is_synchart(const char *name);
int open_external(file_entry *entry, char *message, size_t message_size,
                         const char **message_id);
void permission_text(mode_t mode, char output[10]);
int regular_file_is_text(const char *path);
int resolve_path_executable(const char *name, char *resolved, size_t resolved_size);
int spawn_detached(char *const arguments[]);
int spawn_wait_bounded(char *const arguments[], unsigned timeout_ms);

#endif
