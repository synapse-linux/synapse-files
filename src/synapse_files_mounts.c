// SPDX-License-Identifier: MIT
#define _POSIX_C_SOURCE 200809L

#include "synapse_files_mounts.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#define MOUNTINFO_LINE_MAX 8192U
#define MOUNTINFO_LINE_LIMIT 4096U

static int valid_utf8(const unsigned char *value) {
    while (*value) {
        if (*value < 0x80) {
            if (*value < 0x20 || *value == 0x7f) return 0;
            value++;
            continue;
        }
        unsigned int needed = 0;
        unsigned int code = 0;
        if ((*value & 0xe0U) == 0xc0U) { needed = 1; code = *value & 0x1fU; }
        else if ((*value & 0xf0U) == 0xe0U) { needed = 2; code = *value & 0x0fU; }
        else if ((*value & 0xf8U) == 0xf0U) { needed = 3; code = *value & 0x07U; }
        else return 0;
        value++;
        for (unsigned int index = 0; index < needed; ++index) {
            if ((value[index] & 0xc0U) != 0x80U) return 0;
            code = (code << 6U) | (value[index] & 0x3fU);
        }
        if ((needed == 1 && code < 0x80U) || (needed == 2 && code < 0x800U)
            || (needed == 3 && code < 0x10000U) || code > 0x10ffffU
            || (code >= 0xd800U && code <= 0xdfffU)) return 0;
        value += needed;
    }
    return 1;
}

static int decode_mount_field(const char *encoded, char *decoded, size_t capacity) {
    size_t output = 0;
    if (!encoded || !decoded || capacity == 0) return -1;
    for (size_t input = 0; encoded[input]; ++input) {
        unsigned char value = (unsigned char)encoded[input];
        if (value == '\\') {
            if (!encoded[input + 1] || !encoded[input + 2] || !encoded[input + 3]) return -1;
            const char *escape = encoded + input + 1;
            if (memcmp(escape, "040", 3) == 0) value = ' ';
            else if (memcmp(escape, "011", 3) == 0) value = '\t';
            else if (memcmp(escape, "012", 3) == 0) value = '\n';
            else if (memcmp(escape, "134", 3) == 0) value = '\\';
            else return -1;
            input += 3;
        }
        if (value == 0 || value == '\n' || value == '\r' || value == '\t'
            || output + 1 >= capacity) return -1;
        decoded[output++] = (char)value;
    }
    decoded[output] = '\0';
    return valid_utf8((const unsigned char *)decoded) ? 0 : -1;
}

static int normalized_absolute_path(const char *path) {
    if (!path || path[0] != '/' || path[1] == '\0') return 0;
    if (strlen(path) >= SYNAPSE_PATH_MAX || path[strlen(path) - 1] == '/') return 0;
    const char *segment = path + 1;
    while (*segment) {
        const char *slash = strchr(segment, '/');
        size_t length = slash ? (size_t)(slash - segment) : strlen(segment);
        if (length == 0 || (length == 1 && segment[0] == '.')
            || (length == 2 && segment[0] == '.' && segment[1] == '.')) return 0;
        segment = slash ? slash + 1 : segment + length;
    }
    return 1;
}

static int network_filesystem(const char *filesystem, const char *mountpoint) {
    static const char *const allowed[] = {
        "nfs", "nfs4", "cifs", "smb3", "sshfs", "fuse.sshfs",
        "davfs", "fuse.davfs"};
    for (size_t index = 0; index < sizeof(allowed) / sizeof(allowed[0]); ++index)
        if (strcmp(filesystem, allowed[index]) == 0) return 1;
    (void)mountpoint;
    return 0;
}

static int compare_share(const void *left, const void *right) {
    const synapse_network_share *a = left;
    const synapse_network_share *b = right;
    return strcmp(a->path, b->path);
}

static int already_present(const synapse_network_share *shares, size_t count,
                           const char *path) {
    for (size_t index = 0; index < count; ++index)
        if (strcmp(shares[index].path, path) == 0) return 1;
    return 0;
}

int synapse_files_parse_network_mounts(FILE *stream, synapse_network_share *shares,
                                       size_t capacity, size_t *count, int *truncated) {
    if (!stream || (!shares && capacity != 0) || !count || !truncated) {
        errno = EINVAL;
        return -1;
    }
    *count = 0;
    *truncated = 0;
    char line[MOUNTINFO_LINE_MAX];
    size_t lines = 0;
    for (;;) {
        if (ferror(stream)) return -1;
        if (feof(stream)) break;
        char *read = fgets(line, sizeof(line), stream);
        if (!read) {
            if (ferror(stream)) return -1;
            break;
        }
        if (++lines > MOUNTINFO_LINE_LIMIT) {
            *truncated = 1;
            break;
        }
        const size_t length = strlen(line);
        if (length == 0) continue;
        if (line[length - 1] != '\n' && !feof(stream)) {
            int next;
            while ((next = fgetc(stream)) != '\n' && next != EOF) {}
            *truncated = 1;
            continue;
        }
        line[strcspn(line, "\r\n")] = '\0';
        char *tokens[128];
        size_t token_count = 0;
        char *save = NULL;
        for (char *token = strtok_r(line, " ", &save); token && token_count < 128;
             token = strtok_r(NULL, " ", &save)) tokens[token_count++] = token;
        if (token_count < 10 || token_count == 128) continue;
        size_t separator = 6;
        while (separator < token_count && strcmp(tokens[separator], "-") != 0) separator++;
        if (separator + 2 >= token_count) continue;
        char mountpoint[SYNAPSE_PATH_MAX];
        if (decode_mount_field(tokens[4], mountpoint, sizeof(mountpoint)) != 0
            || !normalized_absolute_path(mountpoint)) continue;
        if (!network_filesystem(tokens[separator + 1], mountpoint)
            || already_present(shares, *count, mountpoint)) continue;
        if (*count >= capacity) {
            *truncated = 1;
            continue;
        }
        synapse_network_share *share = &shares[(*count)++];
        int written = snprintf(share->path, sizeof(share->path), "%s", mountpoint);
        if (written < 0 || (size_t)written >= sizeof(share->path)) {
            (*count)--;
            *truncated = 1;
            continue;
        }
        const char *base = strrchr(mountpoint, '/');
        base = base && base[1] ? base + 1 : "Network share";
        written = snprintf(share->label, sizeof(share->label), "%s", base);
        if (written < 0 || (size_t)written >= sizeof(share->label)) {
            snprintf(share->label, sizeof(share->label), "Network share %zu", *count);
        }
    }
    if (*count > 1) qsort(shares, *count, sizeof(*shares), compare_share);
    return 0;
}

int synapse_files_read_network_mounts(const char *mountinfo_path,
                                      synapse_network_share *shares,
                                      size_t capacity, size_t *count,
                                      int *truncated) {
    if (!mountinfo_path) {
        errno = EINVAL;
        return -1;
    }
    FILE *stream = fopen(mountinfo_path, "r");
    if (!stream) return -1;
    const int result = synapse_files_parse_network_mounts(stream, shares, capacity,
                                                           count, truncated);
    const int saved = errno;
    if (fclose(stream) != 0 && result == 0) return -1;
    errno = saved;
    return result;
}
