/* SPDX-License-Identifier: MIT */
#ifndef SYNAPSE_FILES_ARCHIVE_H
#define SYNAPSE_FILES_ARCHIVE_H

#include <stddef.h>
#include <stdint.h>

#include <synapse/core.h>

#define SYNAPSE_ARCHIVE_MAX_SOURCES 256U
#define SYNAPSE_ARCHIVE_MAX_ENTRIES 10000U
#define SYNAPSE_ARCHIVE_MAX_TOTAL_BYTES (UINT64_C(16) * 1024U * 1024U * 1024U)
#define SYNAPSE_ARCHIVE_MAX_ENTRY_BYTES (UINT64_C(8) * 1024U * 1024U * 1024U)
#define SYNAPSE_ARCHIVE_PREVIEW_ITEMS 16U
#define SYNAPSE_ARCHIVE_PREVIEW_SCAN 128U

typedef struct {
    char format[96];
    char filter[64];
    char items[SYNAPSE_ARCHIVE_PREVIEW_ITEMS][256];
    size_t item_count;
    size_t entry_count;
    size_t unsafe_count;
    uint64_t total_bytes;
    int truncated;
} synapse_archive_preview;

int synapse_archive_probe(const char *path, char *error, size_t error_size);
int synapse_archive_destination_supported(const char *path);
int synapse_archive_preview_read(const char *path, synapse_archive_preview *preview,
                                 char *error, size_t error_size);
int synapse_archive_list(const char *path, int json, char *error, size_t error_size);
int synapse_archive_extract(const char *source, const char *destination,
                            char *error, size_t error_size);
int synapse_archive_create(const char *const *sources, size_t source_count,
                           const char *destination, char *error, size_t error_size);

#endif