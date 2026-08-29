// SPDX-License-Identifier: GPL-3.0-or-later
#define _GNU_SOURCE

#include "synapse_files_batch_rename.h"

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <unistd.h>

#ifndef RENAME_NOREPLACE
#define RENAME_NOREPLACE (1U << 0)
#endif

static void set_error(char *buffer, size_t size, const char *format, ...) {
    if (!buffer || size == 0)
        return;
    va_list arguments;
    va_start(arguments, format);
    (void)vsnprintf(buffer, size, format, arguments);
    va_end(arguments);
}

static int valid_utf8_text(const char *text, size_t maximum, int allow_empty, int leaf) {
    if (!text)
        return 0;
    const unsigned char *cursor = (const unsigned char *)text;
    size_t length = strlen(text);
    if ((!allow_empty && length == 0) || length > maximum)
        return 0;
    while (*cursor) {
        uint32_t codepoint;
        size_t width;
        if (*cursor < 0x80) {
            codepoint = *cursor;
            width = 1;
        } else if ((*cursor & 0xe0) == 0xc0) {
            codepoint = *cursor & 0x1f;
            width = 2;
            if (codepoint < 2)
                return 0;
        } else if ((*cursor & 0xf0) == 0xe0) {
            codepoint = *cursor & 0x0f;
            width = 3;
        } else if ((*cursor & 0xf8) == 0xf0) {
            codepoint = *cursor & 0x07;
            width = 4;
            if (codepoint > 4)
                return 0;
        } else {
            return 0;
        }
        for (size_t index = 1; index < width; index++) {
            if ((cursor[index] & 0xc0) != 0x80)
                return 0;
            codepoint = (codepoint << 6) | (cursor[index] & 0x3f);
        }
        if ((width == 3 && codepoint < 0x800) || (width == 4 && codepoint < 0x10000) ||
            codepoint > 0x10ffff || (codepoint >= 0xd800 && codepoint <= 0xdfff) ||
            codepoint < 0x20 || codepoint == 0x7f || (leaf && codepoint == '/'))
            return 0;
        cursor += width;
    }
    if (leaf && (strcmp(text, ".") == 0 || strcmp(text, "..") == 0))
        return 0;
    return 1;
}

int synapse_file_valid_utf8_component(const char *text, size_t maximum, int allow_empty) {
    return valid_utf8_text(text, maximum, allow_empty, 1);
}

int synapse_file_valid_utf8_path(const char *text, size_t maximum) {
    return valid_utf8_text(text, maximum, 0, 0);
}

static int split_input_path(const char *input, char parent[SYNAPSE_PATH_MAX], char leaf[256]) {
    if (!input || !*input || strlen(input) >= SYNAPSE_PATH_MAX) {
        errno = EINVAL;
        return -1;
    }
    char copy[SYNAPSE_PATH_MAX];
    (void)snprintf(copy, sizeof(copy), "%s", input);
    size_t length = strlen(copy);
    while (length > 1 && copy[length - 1] == '/')
        copy[--length] = '\0';
    char *slash = strrchr(copy, '/');
    const char *name;
    if (!slash) {
        (void)snprintf(parent, SYNAPSE_PATH_MAX, ".");
        name = copy;
    } else if (slash == copy) {
        (void)snprintf(parent, SYNAPSE_PATH_MAX, "/");
        name = slash + 1;
    } else {
        *slash = '\0';
        (void)snprintf(parent, SYNAPSE_PATH_MAX, "%s", copy);
        name = slash + 1;
    }
    if (!valid_utf8_text(name, 255, 0, 1)) {
        errno = EINVAL;
        return -1;
    }
    int written = snprintf(leaf, 256, "%s", name);
    if (written < 0 || written >= 256) {
        errno = ENAMETOOLONG;
        return -1;
    }
    return 0;
}

static int normalize_source(const char *input, char source[SYNAPSE_PATH_MAX],
                            char parent[SYNAPSE_PATH_MAX], char leaf[256], struct stat *identity) {
    char parent_input[SYNAPSE_PATH_MAX];
    if (split_input_path(input, parent_input, leaf) != 0 || !realpath(parent_input, parent))
        return -1;
    if (!valid_utf8_text(parent, SYNAPSE_PATH_MAX - 1, 0, 0)) {
        errno = EINVAL;
        return -1;
    }
    int written = snprintf(source, SYNAPSE_PATH_MAX, "%s%s%s", parent,
                           strcmp(parent, "/") == 0 ? "" : "/", leaf);
    if (written < 0 || written >= SYNAPSE_PATH_MAX) {
        errno = ENAMETOOLONG;
        return -1;
    }
    if (lstat(source, identity) != 0)
        return -1;
    return 0;
}

static int append_bytes(char output[256], size_t *used, const char *value, size_t count) {
    if (count > 255 - *used) {
        errno = ENAMETOOLONG;
        return -1;
    }
    memcpy(output + *used, value, count);
    *used += count;
    output[*used] = '\0';
    return 0;
}

static int replace_literal(const char *source, const char *match, const char *replacement,
                           char output[256]) {
    size_t used = 0;
    int replacements = 0;
    size_t match_length = strlen(match);
    size_t replacement_length = strlen(replacement);
    const char *cursor = source;
    const char *found;
    output[0] = '\0';
    while ((found = strstr(cursor, match))) {
        if (append_bytes(output, &used, cursor, (size_t)(found - cursor)) != 0 ||
            append_bytes(output, &used, replacement, replacement_length) != 0)
            return -1;
        cursor = found + match_length;
        replacements++;
    }
    if (append_bytes(output, &used, cursor, strlen(cursor)) != 0)
        return -1;
    if (replacements == 0) {
        errno = EINVAL;
        return -1;
    }
    return 0;
}

static int transform_name(const synapse_batch_rename_plan *plan, const char *source,
                          char output[256]) {
    int written;
    if (strcmp(plan->rule, "prefix") == 0) {
        written = snprintf(output, 256, "%s%s", plan->text, source);
        if (written < 0 || written >= 256) {
            errno = ENAMETOOLONG;
            return -1;
        }
    } else if (strcmp(plan->rule, "suffix") == 0) {
        const char *dot = strrchr(source, '.');
        if (dot && dot != source && dot[1]) {
            size_t base_length = (size_t)(dot - source);
            written = snprintf(output, 256, "%.*s%s%s", (int)base_length, source, plan->text, dot);
        } else {
            written = snprintf(output, 256, "%s%s", source, plan->text);
        }
        if (written < 0 || written >= 256) {
            errno = ENAMETOOLONG;
            return -1;
        }
    } else if (replace_literal(source, plan->match, plan->replacement, output) != 0) {
        return -1;
    }
    if (!valid_utf8_text(output, 255, 0, 1) || strcmp(output, source) == 0) {
        errno = EINVAL;
        return -1;
    }
    return 0;
}

static int compare_rows(const void *left, const void *right) {
    const synapse_batch_rename_row *a = left;
    const synapse_batch_rename_row *b = right;
    return strcmp(a->source, b->source);
}

static uint64_t fnv_bytes(uint64_t hash, const void *data, size_t size) {
    const unsigned char *cursor = data;
    for (size_t index = 0; index < size; index++) {
        hash ^= cursor[index];
        hash *= UINT64_C(1099511628211);
    }
    hash ^= UINT64_C(0xff);
    hash *= UINT64_C(1099511628211);
    return hash;
}

static uint64_t fnv_text(uint64_t hash, const char *text) {
    return fnv_bytes(hash, text, strlen(text));
}

static uint64_t fnv_identity(uint64_t hash, const struct stat *identity) {
    char value[256];
    int written = snprintf(
        value, sizeof(value),
        "%" PRIuMAX ":%" PRIuMAX ":%" PRIuMAX ":%" PRIuMAX ":%" PRIuMAX ":%" PRIuMAX ":%" PRIdMAX
        ":%" PRIuMAX ":%" PRIdMAX ":%ld:%" PRIdMAX ":%ld",
        (uintmax_t)identity->st_dev, (uintmax_t)identity->st_ino, (uintmax_t)identity->st_mode,
        (uintmax_t)identity->st_uid, (uintmax_t)identity->st_gid, (uintmax_t)identity->st_rdev,
        (intmax_t)identity->st_size, (uintmax_t)identity->st_nlink,
        (intmax_t)identity->st_mtim.tv_sec, identity->st_mtim.tv_nsec,
        (intmax_t)identity->st_ctim.tv_sec, identity->st_ctim.tv_nsec);
    if (written < 0 || (size_t)written >= sizeof(value))
        return 0;
    return fnv_text(hash, value);
}

static int same_moved_identity(const struct stat *left, const struct stat *right) {
    return left->st_dev == right->st_dev && left->st_ino == right->st_ino &&
           left->st_mode == right->st_mode && left->st_uid == right->st_uid &&
           left->st_gid == right->st_gid && left->st_rdev == right->st_rdev &&
           left->st_size == right->st_size && left->st_nlink == right->st_nlink &&
           left->st_mtim.tv_sec == right->st_mtim.tv_sec &&
           left->st_mtim.tv_nsec == right->st_mtim.tv_nsec;
}

static int same_revision_identity(const struct stat *left, const struct stat *right) {
    return same_moved_identity(left, right) && left->st_ctim.tv_sec == right->st_ctim.tv_sec &&
           left->st_ctim.tv_nsec == right->st_ctim.tv_nsec;
}

static void create_revision(synapse_batch_rename_plan *plan) {
    uint64_t hash = UINT64_C(1469598103934665603);
    hash = fnv_text(hash, "batch-rename");
    hash = fnv_text(hash, plan->rule);
    hash = fnv_text(hash, plan->text);
    hash = fnv_text(hash, plan->match);
    hash = fnv_text(hash, plan->replacement);
    hash = fnv_text(hash, plan->parent);
    hash = fnv_identity(hash, &plan->parent_identity);
    for (size_t index = 0; index < plan->row_count; index++) {
        hash = fnv_text(hash, plan->rows[index].source);
        hash = fnv_text(hash, plan->rows[index].destination);
        hash = fnv_identity(hash, &plan->rows[index].identity);
    }
    (void)snprintf(plan->revision, sizeof(plan->revision), "%016" PRIx64, hash);
    (void)snprintf(plan->confirmation, sizeof(plan->confirmation), "batch-rename:%zu:%s",
                   plan->row_count, plan->revision);
}

void synapse_batch_rename_plan_destroy(synapse_batch_rename_plan *plan) {
    if (!plan)
        return;
    free(plan->rows);
    memset(plan, 0, sizeof(*plan));
}

int synapse_batch_rename_plan_build(const char *const *operands, size_t operand_count,
                                    const char *rule, const char *text, const char *match,
                                    const char *replacement, synapse_batch_rename_plan *plan,
                                    char *error, size_t error_size) {
    memset(plan, 0, sizeof(*plan));
    if (!operands || operand_count == 0 || operand_count > SYNAPSE_FILES_MAX_OPERANDS) {
        set_error(error, error_size, "batch rename requires 1..%u sources",
                  SYNAPSE_FILES_MAX_OPERANDS);
        errno = E2BIG;
        return -1;
    }
    if (!rule || (strcmp(rule, "prefix") != 0 && strcmp(rule, "suffix") != 0 &&
                  strcmp(rule, "replace") != 0)) {
        set_error(error, error_size, "batch rename rule must be prefix, suffix, or replace");
        errno = EINVAL;
        return -1;
    }
    (void)snprintf(plan->rule, sizeof(plan->rule), "%s", rule);
    if (strcmp(rule, "replace") == 0) {
        if (text || !valid_utf8_text(match, SYNAPSE_BATCH_RENAME_TEXT_MAX, 0, 1) ||
            !valid_utf8_text(replacement, SYNAPSE_BATCH_RENAME_TEXT_MAX, 1, 1)) {
            set_error(error, error_size, "replace requires bounded --match and --replacement");
            errno = EINVAL;
            return -1;
        }
        (void)snprintf(plan->match, sizeof(plan->match), "%s", match);
        (void)snprintf(plan->replacement, sizeof(plan->replacement), "%s", replacement);
    } else {
        if (!valid_utf8_text(text, SYNAPSE_BATCH_RENAME_TEXT_MAX, 0, 1) || match || replacement) {
            set_error(error, error_size, "%s requires bounded --text", rule);
            errno = EINVAL;
            return -1;
        }
        (void)snprintf(plan->text, sizeof(plan->text), "%s", text);
    }

    plan->rows = calloc(operand_count, sizeof(*plan->rows));
    if (!plan->rows) {
        set_error(error, error_size, "memory allocation failed");
        return -1;
    }
    plan->row_count = operand_count;
    for (size_t index = 0; index < operand_count; index++) {
        synapse_batch_rename_row *row = &plan->rows[index];
        char parent[SYNAPSE_PATH_MAX];
        if (normalize_source(operands[index], row->source, parent, row->source_name,
                             &row->identity) != 0) {
            set_error(error, error_size, "invalid batch rename source: %s", strerror(errno));
            goto fail;
        }
        if (index == 0) {
            (void)snprintf(plan->parent, sizeof(plan->parent), "%s", parent);
            if (stat(plan->parent, &plan->parent_identity) != 0 ||
                !S_ISDIR(plan->parent_identity.st_mode)) {
                set_error(error, error_size, "batch rename parent is unavailable");
                goto fail;
            }
        } else if (strcmp(plan->parent, parent) != 0) {
            set_error(error, error_size, "batch rename sources must share one directory");
            errno = EXDEV;
            goto fail;
        }
        if (transform_name(plan, row->source_name, row->destination_name) != 0) {
            set_error(error, error_size, "rule does not produce a safe new name for %s",
                      row->source_name);
            goto fail;
        }
        int written = snprintf(row->destination, sizeof(row->destination), "%s%s%s", plan->parent,
                               strcmp(plan->parent, "/") == 0 ? "" : "/", row->destination_name);
        if (written < 0 || (size_t)written >= sizeof(row->destination)) {
            set_error(error, error_size, "batch rename destination is too long");
            errno = ENAMETOOLONG;
            goto fail;
        }
        struct stat destination_info;
        if (lstat(row->destination, &destination_info) == 0) {
            set_error(error, error_size, "batch rename destination already exists: %s",
                      row->destination_name);
            errno = EEXIST;
            goto fail;
        }
        if (errno != ENOENT) {
            set_error(error, error_size, "batch rename destination is unavailable: %s",
                      row->destination_name);
            goto fail;
        }
    }
    if (plan->row_count > 1)
        qsort(plan->rows, plan->row_count, sizeof(*plan->rows), compare_rows);
    for (size_t index = 0; index < plan->row_count; index++) {
        if (index > 0 && strcmp(plan->rows[index - 1].source, plan->rows[index].source) == 0) {
            set_error(error, error_size, "duplicate batch rename source");
            errno = EINVAL;
            goto fail;
        }
        for (size_t previous = 0; previous < index; previous++) {
            if (plan->rows[previous].identity.st_dev == plan->rows[index].identity.st_dev &&
                plan->rows[previous].identity.st_ino == plan->rows[index].identity.st_ino) {
                set_error(error, error_size, "hard-linked batch rename sources are not supported");
                errno = EMLINK;
                goto fail;
            }
            if (strcmp(plan->rows[previous].destination, plan->rows[index].destination) == 0) {
                set_error(error, error_size, "batch rename destination collision: %s",
                          plan->rows[index].destination_name);
                errno = EEXIST;
                goto fail;
            }
        }
    }
    create_revision(plan);
    return 0;

fail:
    synapse_batch_rename_plan_destroy(plan);
    return -1;
}

static int rename_noreplace(int directory, const char *source_name, const char *destination_name) {
#ifdef SYS_renameat2
    return (int)syscall(SYS_renameat2, directory, source_name, directory, destination_name,
                        RENAME_NOREPLACE);
#else
    (void)directory;
    (void)source_name;
    (void)destination_name;
    errno = ENOTSUP;
    return -1;
#endif
}

static int rollback_rows(const synapse_batch_rename_plan *plan, size_t renamed_count,
                         int directory_descriptor) {
    int status = 0;
    for (size_t count = renamed_count; count > 0; count--) {
        const synapse_batch_rename_row *row = &plan->rows[count - 1];
        if (rename_noreplace(directory_descriptor, row->destination_name, row->source_name) != 0)
            status = -1;
    }
    if (fsync(directory_descriptor) != 0)
        status = -1;
    return status;
}

int synapse_batch_rename_plan_apply(const synapse_batch_rename_plan *plan,
                                    synapse_batch_rename_result *result, char *error,
                                    size_t error_size) {
    memset(result, 0, sizeof(*result));
    int directory = open(plan->parent, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    if (directory < 0) {
        set_error(error, error_size, "batch rename parent is unavailable: %s", strerror(errno));
        return -1;
    }
    struct stat parent_now;
    if (fstat(directory, &parent_now) != 0 || parent_now.st_dev != plan->parent_identity.st_dev ||
        parent_now.st_ino != plan->parent_identity.st_ino) {
        set_error(error, error_size, "batch rename parent revision changed");
        close(directory);
        errno = ESTALE;
        return -1;
    }

    size_t renamed_count = 0;
    int failure_errno = 0;
    const char *failure = "batch rename revision changed";
    for (size_t index = 0; index < plan->row_count; index++) {
        const synapse_batch_rename_row *row = &plan->rows[index];
        struct stat source_now;
        struct stat destination_now;
        if (fstatat(directory, row->source_name, &source_now, AT_SYMLINK_NOFOLLOW) != 0 ||
            !same_revision_identity(&source_now, &row->identity)) {
            failure_errno = ESTALE;
            break;
        }
        if (fstatat(directory, row->destination_name, &destination_now, AT_SYMLINK_NOFOLLOW) == 0) {
            failure = "batch rename destination changed";
            failure_errno = EEXIST;
            break;
        }
        if (errno != ENOENT) {
            failure = "batch rename destination is unavailable";
            failure_errno = errno;
            break;
        }
        if (rename_noreplace(directory, row->source_name, row->destination_name) != 0) {
            failure = "batch rename operation failed";
            failure_errno = errno;
            break;
        }
        renamed_count++;
        if (fstatat(directory, row->destination_name, &destination_now, AT_SYMLINK_NOFOLLOW) != 0 ||
            !same_moved_identity(&destination_now, &row->identity)) {
            failure_errno = ESTALE;
            break;
        }
    }
    if (renamed_count == plan->row_count && fsync(directory) == 0) {
        result->applied_count = plan->row_count;
        close(directory);
        return 0;
    }
    if (failure_errno == 0) {
        failure = "batch rename directory sync failed";
        failure_errno = errno ? errno : EIO;
    }
    if (renamed_count > 0) {
        result->rollback_performed = 1;
        if (rollback_rows(plan, renamed_count, directory) != 0) {
            set_error(error, error_size, "batch rename rollback failed after: %s", failure);
            close(directory);
            errno = EIO;
            return -1;
        }
    }
    close(directory);
    errno = failure_errno;
    set_error(error, error_size, "%s: %s", failure, strerror(errno));
    return -1;
}

void synapse_batch_rename_print_json(const synapse_batch_rename_plan *plan, const char *phase,
                                     const synapse_batch_rename_result *result) {
    const char *bounded_phase = strcmp(phase, "apply") == 0 ? "apply" : "plan";
    fprintf(stdout, "{\"schema\":\"synapse.files.batch-rename.%s/v1\",\"phase\":", bounded_phase);
    synapse_json_string(stdout, bounded_phase);
    fputs(",\"action\":\"batch-rename\",\"destructive\":true,\"rule\":{\"kind\":", stdout);
    synapse_json_string(stdout, plan->rule);
    fputs(",\"text\":", stdout);
    if (strcmp(plan->rule, "replace") == 0)
        fputs("null", stdout);
    else
        synapse_json_string(stdout, plan->text);
    fputs(",\"match\":", stdout);
    if (strcmp(plan->rule, "replace") == 0)
        synapse_json_string(stdout, plan->match);
    else
        fputs("null", stdout);
    fputs(",\"replacement\":", stdout);
    if (strcmp(plan->rule, "replace") == 0)
        synapse_json_string(stdout, plan->replacement);
    else
        fputs("null", stdout);
    fputs("},\"revision\":", stdout);
    synapse_json_string(stdout, plan->revision);
    fputs(",\"rows\":[", stdout);
    for (size_t index = 0; index < plan->row_count; index++) {
        const synapse_batch_rename_row *row = &plan->rows[index];
        if (index)
            fputc(',', stdout);
        fputs("{\"source\":", stdout);
        synapse_json_string(stdout, row->source);
        fputs(",\"sourceName\":", stdout);
        synapse_json_string(stdout, row->source_name);
        fputs(",\"destination\":", stdout);
        synapse_json_string(stdout, row->destination);
        fputs(",\"destinationName\":", stdout);
        synapse_json_string(stdout, row->destination_name);
        fputc('}', stdout);
    }
    fputs("],\"confirmation\":", stdout);
    synapse_json_string(stdout, plan->confirmation);
    fprintf(stdout, ",\"appliedCount\":%zu,\"rollbackPerformed\":%s}\n",
            result ? result->applied_count : 0,
            result && result->rollback_performed ? "true" : "false");
}

void synapse_batch_rename_print_text(const synapse_batch_rename_plan *plan, const char *phase,
                                     const synapse_batch_rename_result *result) {
    const char *bounded_phase = strcmp(phase, "apply") == 0 ? "apply" : "plan";
    printf("%s batch-rename: %zu item(s)\n", bounded_phase, plan->row_count);
    for (size_t index = 0; index < plan->row_count; index++)
        printf("  %s -> %s\n", plan->rows[index].source_name, plan->rows[index].destination_name);
    if (strcmp(bounded_phase, "plan") == 0)
        printf("Confirmation: %s\n", plan->confirmation);
    else
        printf("Applied: %zu\n", result ? result->applied_count : 0);
}
