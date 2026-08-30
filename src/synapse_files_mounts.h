// SPDX-License-Identifier: MIT
#ifndef SYNAPSE_FILES_MOUNTS_H
#define SYNAPSE_FILES_MOUNTS_H

#include <synapse/core.h>

#include <stddef.h>
#include <stdio.h>

#define SYNAPSE_NETWORK_SHARE_LIMIT 32U
#define SYNAPSE_NETWORK_SHARE_LABEL_MAX 96U

typedef struct {
    char path[SYNAPSE_PATH_MAX];
    char label[SYNAPSE_NETWORK_SHARE_LABEL_MAX];
} synapse_network_share;

int synapse_files_parse_network_mounts(FILE *stream, synapse_network_share *shares,
                                       size_t capacity, size_t *count, int *truncated);
int synapse_files_read_network_mounts(const char *mountinfo_path,
                                      synapse_network_share *shares,
                                      size_t capacity, size_t *count,
                                      int *truncated);

#endif
