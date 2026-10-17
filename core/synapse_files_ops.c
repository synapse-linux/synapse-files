/* SPDX-License-Identifier: MIT */
#define _GNU_SOURCE

#include "synapse_files_ops.h"
#include "synapse_files_archive.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#define COPY_BUFFER_SIZE (128U * 1024U)
#define TRASH_INFO_LIMIT (64U * 1024U)

typedef struct {
    char *id;
    char *original_path;
    char *deletion_date;
    char trashed_path[SYNAPSE_PATH_MAX];
    struct stat info;
} trash_item;

typedef struct {
    trash_item *items;
    size_t count;
    size_t capacity;
} trash_model;

static void set_error(char *buffer, size_t size, const char *format, ...) {
    if (!buffer || !size) return;
    va_list arguments;
    va_start(arguments, format);
    (void)vsnprintf(buffer, size, format, arguments);
    va_end(arguments);
}

static char *copy_string(const char *text) {
    char *copy = strdup(text ? text : "");
    if (!copy) errno = ENOMEM;
    return copy;
}

static int valid_leaf(const char *name) {
    return name && *name && strcmp(name, ".") != 0 && strcmp(name, "..") != 0 && !strchr(name, '/');
}

static int valid_trash_id(const char *id) {
    if (!valid_leaf(id) || strlen(id) > 255 || id[0] == '.') return 0;
    for (const unsigned char *cursor = (const unsigned char *)id; *cursor; cursor++)
        if (*cursor < 0x20 || *cursor == 0x7f) return 0;
    return 1;
}

static int split_input_path(const char *input, char *parent, size_t parent_size,
                            char *leaf, size_t leaf_size) {
    if (!input || !*input || strlen(input) >= SYNAPSE_PATH_MAX) { errno = EINVAL; return -1; }
    char copy[SYNAPSE_PATH_MAX];
    snprintf(copy, sizeof(copy), "%s", input);
    size_t length = strlen(copy);
    while (length > 1 && copy[length - 1] == '/') copy[--length] = '\0';
    char *slash = strrchr(copy, '/');
    const char *name;
    if (!slash) {
        snprintf(parent, parent_size, ".");
        name = copy;
    } else if (slash == copy) {
        snprintf(parent, parent_size, "/");
        name = slash + 1;
    } else {
        *slash = '\0';
        snprintf(parent, parent_size, "%s", copy);
        name = slash + 1;
    }
    if (!valid_leaf(name)) { errno = EINVAL; return -1; }
    int written = snprintf(leaf, leaf_size, "%s", name);
    if (written < 0 || (size_t)written >= leaf_size) { errno = ENAMETOOLONG; return -1; }
    return 0;
}

static int normalize_path(const char *input, char output[SYNAPSE_PATH_MAX], int must_exist) {
    char parent_input[SYNAPSE_PATH_MAX], parent[SYNAPSE_PATH_MAX], leaf[SYNAPSE_PATH_MAX];
    if (split_input_path(input, parent_input, sizeof(parent_input), leaf, sizeof(leaf)) != 0) return -1;
    if (!realpath(parent_input, parent)) return -1;
    int written = snprintf(output, SYNAPSE_PATH_MAX, "%s%s%s", parent,
                           strcmp(parent, "/") == 0 ? "" : "/", leaf);
    if (written < 0 || written >= SYNAPSE_PATH_MAX) { errno = ENAMETOOLONG; return -1; }
    struct stat info;
    if (lstat(output, &info) != 0) {
        if (must_exist || errno != ENOENT) return -1;
    } else if (!must_exist) {
        errno = EEXIST;
        return -1;
    }
    return 0;
}

static int destination_for_source(const synapse_file_plan *plan, size_t index,
                                  char output[SYNAPSE_PATH_MAX]) {
    struct stat destination_info;
    int destination_is_directory = lstat(plan->destination, &destination_info) == 0
        && S_ISDIR(destination_info.st_mode);
    if (plan->source_count > 1 && !destination_is_directory) { errno = ENOTDIR; return -1; }
    if (!destination_is_directory && plan->source_count == 1) {
        snprintf(output, SYNAPSE_PATH_MAX, "%s", plan->destination);
        return 0;
    }
    const char *base = strrchr(plan->sources[index], '/');
    base = base ? base + 1 : plan->sources[index];
    int written = snprintf(output, SYNAPSE_PATH_MAX, "%s/%s", plan->destination, base);
    if (written < 0 || written >= SYNAPSE_PATH_MAX) { errno = ENAMETOOLONG; return -1; }
    return 0;
}

/* Unica fonte di verita' per la politica delle azioni: ogni azione e' una riga.
 * Aggiungere un'azione significa aggiungere una riga, non modificare piu' rami. */
typedef struct {
    const char *action;
    unsigned char single_operand;    /* accetta esattamente un elemento */
    unsigned char needs_destination; /* richiede --to DEST */
    unsigned char destructive;       /* irreversibile o quasi */
} synapse_file_action_rule;

static const synapse_file_action_rule *action_rule(const char *action) {
    static const synapse_file_action_rule rules[] = {
        /* azione     singolo  --to  distruttiva */
        { "mkdir",   1, 0, 0 },
        { "touch",   1, 0, 0 },
        { "rename",  1, 1, 1 },
        { "copy",    0, 1, 0 },
        { "move",    0, 1, 1 },
        { "trash",   0, 0, 1 },
        { "restore", 0, 0, 1 },
        { "delete",  0, 0, 1 },
        { "extract", 1, 1, 0 },
        { "archive", 0, 1, 0 },
    };
    if (!action) return NULL;
    for (size_t i = 0; i < sizeof(rules) / sizeof(rules[0]); i++)
        if (strcmp(action, rules[i].action) == 0) return &rules[i];
    return NULL;
}

static uint64_t fnv_update(uint64_t hash, const char *text) {
    const unsigned char *cursor = (const unsigned char *)text;
    while (*cursor) { hash ^= *cursor++; hash *= UINT64_C(1099511628211); }
    hash ^= 0xff; hash *= UINT64_C(1099511628211);
    return hash;
}

static void create_confirmation(synapse_file_plan *plan) {
    uint64_t hash = UINT64_C(1469598103934665603);
    hash = fnv_update(hash, plan->action);
    for (size_t i = 0; i < plan->source_count; i++) hash = fnv_update(hash, plan->sources[i]);
    if (plan->has_destination) hash = fnv_update(hash, plan->destination);
    snprintf(plan->confirmation, sizeof(plan->confirmation), "%s:%zu:%016llx",
             plan->action, plan->source_count, (unsigned long long)hash);
}

static const char *data_home(char buffer[SYNAPSE_PATH_MAX]) {
    const char *configured = getenv("XDG_DATA_HOME");
    if (configured && configured[0] == '/') return configured;
    const char *home = getenv("HOME");
    if (!home || home[0] != '/') { errno = ENOENT; return NULL; }
    int written = snprintf(buffer, SYNAPSE_PATH_MAX, "%s/.local/share", home);
    if (written < 0 || written >= SYNAPSE_PATH_MAX) { errno = ENAMETOOLONG; return NULL; }
    return buffer;
}

static int trash_paths(char files[SYNAPSE_PATH_MAX], char info[SYNAPSE_PATH_MAX]) {
    char buffer[SYNAPSE_PATH_MAX];
    const char *data = data_home(buffer);
    if (!data) return -1;
    int first = snprintf(files, SYNAPSE_PATH_MAX, "%s/Trash/files", data);
    int second = snprintf(info, SYNAPSE_PATH_MAX, "%s/Trash/info", data);
    if (first < 0 || first >= SYNAPSE_PATH_MAX || second < 0 || second >= SYNAPSE_PATH_MAX) {
        errno = ENAMETOOLONG;
        return -1;
    }
    return 0;
}

static char *percent_encode(const char *text) {
    size_t length = strlen(text);
    if (length > (SIZE_MAX - 1) / 3) { errno = ENOMEM; return NULL; }
    char *output = malloc(length * 3 + 1);
    if (!output) return NULL;
    char *destination = output;
    static const char digits[] = "0123456789ABCDEF";
    for (const unsigned char *cursor = (const unsigned char *)text; *cursor; cursor++) {
        if (isalnum(*cursor) || *cursor == '/' || *cursor == '-' || *cursor == '_' || *cursor == '.' || *cursor == '~') {
            *destination++ = (char)*cursor;
        } else {
            *destination++ = '%';
            *destination++ = digits[*cursor >> 4];
            *destination++ = digits[*cursor & 15];
        }
    }
    *destination = '\0';
    return output;
}

static int hex_value(unsigned char value) {
    if (value >= '0' && value <= '9') return value - '0';
    if (value >= 'a' && value <= 'f') return value - 'a' + 10;
    if (value >= 'A' && value <= 'F') return value - 'A' + 10;
    return -1;
}

static char *percent_decode(const char *text) {
    size_t length = strlen(text);
    char *output = malloc(length + 1);
    if (!output) return NULL;
    char *destination = output;
    for (size_t i = 0; i < length; i++) {
        if (text[i] == '%' && i + 2 < length) {
            int high = hex_value((unsigned char)text[i + 1]);
            int low = hex_value((unsigned char)text[i + 2]);
            if (high < 0 || low < 0) { free(output); errno = EINVAL; return NULL; }
            unsigned char decoded = (unsigned char)((high << 4) | low);
            if (decoded == 0) { free(output); errno = EINVAL; return NULL; }
            *destination++ = (char)decoded;
            i += 2;
        } else {
            *destination++ = text[i];
        }
    }
    *destination = '\0';
    return output;
}

static int read_trash_info(const char *id, char original[SYNAPSE_PATH_MAX],
                           char deletion[64], char trashed[SYNAPSE_PATH_MAX]) {
    char files[SYNAPSE_PATH_MAX], info_directory[SYNAPSE_PATH_MAX], info_path[SYNAPSE_PATH_MAX];
    if (!valid_trash_id(id) || trash_paths(files, info_directory) != 0) { errno = EINVAL; return -1; }
    int written = snprintf(info_path, sizeof(info_path), "%s/%s.trashinfo", info_directory, id);
    if (written < 0 || (size_t)written >= sizeof(info_path)) { errno = ENAMETOOLONG; return -1; }
    char *content = synapse_read_file(info_path, TRASH_INFO_LIMIT, NULL);
    if (!content) return -1;
    char *encoded_path = NULL;
    deletion[0] = '\0';
    char *save = NULL;
    for (char *line = strtok_r(content, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        if (strncmp(line, "Path=", 5) == 0) encoded_path = line + 5;
        else if (strncmp(line, "DeletionDate=", 13) == 0) snprintf(deletion, 64, "%s", line + 13);
    }
    if (!encoded_path) { free(content); errno = EINVAL; return -1; }
    char *decoded = percent_decode(encoded_path);
    if (!decoded || decoded[0] != '/' || strlen(decoded) >= SYNAPSE_PATH_MAX) {
        free(decoded); free(content); errno = EINVAL; return -1;
    }
    snprintf(original, SYNAPSE_PATH_MAX, "%s", decoded);
    free(decoded);
    written = snprintf(trashed, SYNAPSE_PATH_MAX, "%s/%s", files, id);
    free(content);
    if (written < 0 || written >= SYNAPSE_PATH_MAX) { errno = ENAMETOOLONG; return -1; }
    return 0;
}

void synapse_file_plan_destroy(synapse_file_plan *plan) {
    if (!plan) return;
    for (size_t i = 0; i < plan->source_count; i++) free(plan->sources[i]);
    free(plan->sources);
    memset(plan, 0, sizeof(*plan));
}

void synapse_file_result_destroy(synapse_file_result *result) {
    if (!result) return;
    for (size_t i = 0; i < result->trash_id_count; i++) free(result->trash_ids[i]);
    free(result->trash_ids);
    memset(result, 0, sizeof(*result));
}

static int plan_push_source(synapse_file_plan *plan, const char *source) {
    char **grown = realloc(plan->sources, (plan->source_count + 1) * sizeof(*grown));
    if (!grown) return -1;
    plan->sources = grown;
    plan->sources[plan->source_count] = copy_string(source);
    if (!plan->sources[plan->source_count]) return -1;
    plan->source_count++;
    return 0;
}

static int source_duplicate(const synapse_file_plan *plan, const char *source) {
    for (size_t i = 0; i < plan->source_count; i++) if (strcmp(plan->sources[i], source) == 0) return 1;
    return 0;
}

int synapse_file_plan_build(const char *action, const char *const *operands, size_t operand_count,
                            const char *destination, synapse_file_plan *plan,
                            char *error, size_t error_size) {
    memset(plan, 0, sizeof(*plan));
    const synapse_file_action_rule *rule = action_rule(action);
    if (!rule) {
        set_error(error, error_size, "azione non supportata: %s", action ? action : "");
        errno = EINVAL;
        return -1;
    }
    if (!operand_count || operand_count > SYNAPSE_FILES_MAX_OPERANDS) {
        set_error(error, error_size, "numero di elementi non valido"); errno = E2BIG; return -1;
    }
    if (rule->single_operand && operand_count != 1) {
        set_error(error, error_size, "%s richiede un elemento", action); errno = EINVAL; return -1;
    }
    if (rule->needs_destination != !!destination) {
        set_error(error, error_size, "%s richiede --to DEST", action); errno = EINVAL; return -1;
    }
    if (strcmp(action, "archive") == 0 && !synapse_archive_destination_supported(destination)) {
        set_error(error, error_size, "formato archivio non supportato"); errno = EINVAL; return -1;
    }
    snprintf(plan->action, sizeof(plan->action), "%s", action);
    plan->destructive = rule->destructive;

    for (size_t i = 0; i < operand_count; i++) {
        char normalized[SYNAPSE_PATH_MAX];
        const char *value = operands[i];
        if (strcmp(action, "restore") == 0) {
            char original[SYNAPSE_PATH_MAX], deletion[64], trashed[SYNAPSE_PATH_MAX];
            if (!valid_trash_id(value) || read_trash_info(value, original, deletion, trashed) != 0) {
                set_error(error, error_size, "elemento cestino non valido: %s", value); goto fail;
            }
            value = operands[i];
        } else if (strcmp(action, "mkdir") == 0 || strcmp(action, "touch") == 0) {
            if (normalize_path(value, normalized, 0) != 0) {
                set_error(error, error_size, "destinazione non valida: %s: %s", value, strerror(errno)); goto fail;
            }
            value = normalized;
        } else {
            struct stat info;
            if (normalize_path(value, normalized, 1) != 0 || lstat(normalized, &info) != 0) {
                set_error(error, error_size, "elemento non valido: %s: %s", value, strerror(errno)); goto fail;
            }
            if ((strcmp(action, "trash") == 0 || strcmp(action, "delete") == 0
                 || strcmp(action, "move") == 0 || strcmp(action, "archive") == 0)
                && strcmp(normalized, "/") == 0) {
                set_error(error, error_size, "operazione vietata sulla radice"); errno = EPERM; goto fail;
            }
            value = normalized;
        }
        if (source_duplicate(plan, value)) { set_error(error, error_size, "elemento duplicato: %s", value); errno = EINVAL; goto fail; }
        if (plan_push_source(plan, value) != 0) { set_error(error, error_size, "memoria insufficiente"); goto fail; }
    }

    if (destination) {
        char destination_input[SYNAPSE_PATH_MAX];
        if (strcmp(action, "rename") == 0 && !strchr(destination, '/')) {
            const char *slash = strrchr(plan->sources[0], '/');
            size_t parent_length = slash ? (size_t)(slash - plan->sources[0]) : 0;
            if (!valid_leaf(destination) || parent_length + strlen(destination) + 2 >= sizeof(destination_input)) {
                set_error(error, error_size, "nome non valido"); errno = EINVAL; goto fail;
            }
            if (parent_length == 0) snprintf(destination_input, sizeof(destination_input), "/%s", destination);
            else snprintf(destination_input, sizeof(destination_input), "%.*s/%s", (int)parent_length, plan->sources[0], destination);
        } else {
            snprintf(destination_input, sizeof(destination_input), "%s", destination);
        }
        struct stat destination_info;
        if (lstat(destination_input, &destination_info) == 0) {
            if (strcmp(action, "copy") != 0 && strcmp(action, "move") != 0) {
                set_error(error, error_size, "la destinazione esiste già"); errno = EEXIST; goto fail;
            }
            char resolved[SYNAPSE_PATH_MAX];
            if (!realpath(destination_input, resolved) || !S_ISDIR(destination_info.st_mode)) {
                set_error(error, error_size, "destinazione esistente non è una cartella"); errno = ENOTDIR; goto fail;
            }
            snprintf(plan->destination, sizeof(plan->destination), "%s", resolved);
        } else {
            if (operand_count > 1) { set_error(error, error_size, "destinazione multipla deve essere una cartella"); errno = ENOTDIR; goto fail; }
            if (normalize_path(destination_input, plan->destination, 0) != 0) {
                set_error(error, error_size, "destinazione non valida: %s", strerror(errno)); goto fail;
            }
        }
        plan->has_destination = 1;
        for (size_t i = 0; i < plan->source_count; i++) {
            char target[SYNAPSE_PATH_MAX];
            if (destination_for_source(plan, i, target) != 0) { set_error(error, error_size, "destinazione non valida"); goto fail; }
            struct stat target_info;
            if (lstat(target, &target_info) == 0) { set_error(error, error_size, "esiste già: %s", target); errno = EEXIST; goto fail; }
            size_t source_length = strlen(plan->sources[i]);
            if (strncmp(target, plan->sources[i], source_length) == 0 && target[source_length] == '/') {
                set_error(error, error_size, "destinazione interna alla sorgente"); errno = EINVAL; goto fail;
            }
        }
    }
    if (strcmp(action, "extract") == 0
        && synapse_archive_probe(plan->sources[0], error, error_size) != 0) goto fail;
    if (strcmp(action, "archive") == 0) {
        for (size_t i = 0; i < plan->source_count; i++) {
            const char *left = strrchr(plan->sources[i], '/');
            left = left ? left + 1 : plan->sources[i];
            for (size_t j = 0; j < i; j++) {
                const char *right = strrchr(plan->sources[j], '/');
                right = right ? right + 1 : plan->sources[j];
                if (strcmp(left, right) == 0) {
                    set_error(error, error_size, "nomi radice duplicati: %s", left);
                    errno = EEXIST;
                    goto fail;
                }
            }
        }
    }
    create_confirmation(plan);
    return 0;
fail:
    synapse_file_plan_destroy(plan);
    return -1;
}

static int write_all(int descriptor, const void *data, size_t size) {
    const unsigned char *cursor = data;
    while (size) {
        ssize_t written = write(descriptor, cursor, size);
        if (written < 0) { if (errno == EINTR) continue; return -1; }
        if (written == 0) { errno = EIO; return -1; }
        cursor += (size_t)written;
        size -= (size_t)written;
    }
    return 0;
}

static int remove_node(const char *path) {
    struct stat info;
    if (lstat(path, &info) != 0) return -1;
    if (!S_ISDIR(info.st_mode) || S_ISLNK(info.st_mode)) return unlink(path);
    DIR *stream = opendir(path);
    if (!stream) return -1;
    struct dirent *entry;
    int status = 0;
    while ((entry = readdir(stream))) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
        char child[SYNAPSE_PATH_MAX];
        int written = snprintf(child, sizeof(child), "%s/%s", path, entry->d_name);
        if (written < 0 || (size_t)written >= sizeof(child) || remove_node(child) != 0) { status = -1; break; }
    }
    int saved = errno;
    closedir(stream);
    if (status != 0) { errno = saved; return -1; }
    return rmdir(path);
}

static int copy_node(const char *source, const char *destination) {
    struct stat info;
    if (lstat(source, &info) != 0) return -1;
    if (S_ISREG(info.st_mode)) {
        int input = open(source, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
        if (input < 0) return -1;
        int output = open(destination, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW,
                          info.st_mode & 0777);
        if (output < 0) { int saved = errno; close(input); errno = saved; return -1; }
        unsigned char *buffer = malloc(COPY_BUFFER_SIZE);
        if (!buffer) { close(input); close(output); unlink(destination); return -1; }
        int status = 0;
        for (;;) {
            ssize_t count = read(input, buffer, COPY_BUFFER_SIZE);
            if (count < 0) { if (errno == EINTR) continue; status = -1; break; }
            if (count == 0) break;
            if (write_all(output, buffer, (size_t)count) != 0) { status = -1; break; }
        }
        if (status == 0 && fchmod(output, info.st_mode & 07777) != 0) status = -1;
        if (status == 0 && fsync(output) != 0) status = -1;
        int saved = errno;
        free(buffer); close(input); if (close(output) != 0 && status == 0) { status = -1; saved = errno; }
        if (status != 0) { unlink(destination); errno = saved; return -1; }
        struct timespec times[2] = {info.st_atim, info.st_mtim};
        (void)utimensat(AT_FDCWD, destination, times, AT_SYMLINK_NOFOLLOW);
        return 0;
    }
    if (S_ISLNK(info.st_mode)) {
        char target[SYNAPSE_PATH_MAX];
        ssize_t length = readlink(source, target, sizeof(target) - 1);
        if (length < 0) return -1;
        target[length] = '\0';
        return symlink(target, destination);
    }
    if (S_ISDIR(info.st_mode)) {
        if (mkdir(destination, info.st_mode & 07777) != 0) return -1;
        DIR *stream = opendir(source);
        if (!stream) { int saved = errno; rmdir(destination); errno = saved; return -1; }
        struct dirent *entry;
        int status = 0;
        while ((entry = readdir(stream))) {
            if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
            char source_child[SYNAPSE_PATH_MAX], destination_child[SYNAPSE_PATH_MAX];
            int first = snprintf(source_child, sizeof(source_child), "%s/%s", source, entry->d_name);
            int second = snprintf(destination_child, sizeof(destination_child), "%s/%s", destination, entry->d_name);
            if (first < 0 || second < 0 || (size_t)first >= sizeof(source_child)
                || (size_t)second >= sizeof(destination_child)
                || copy_node(source_child, destination_child) != 0) { status = -1; break; }
        }
        int saved = errno;
        closedir(stream);
        if (status != 0) { (void)remove_node(destination); errno = saved; return -1; }
        (void)chmod(destination, info.st_mode & 07777);
        struct timespec times[2] = {info.st_atim, info.st_mtim};
        (void)utimensat(AT_FDCWD, destination, times, AT_SYMLINK_NOFOLLOW);
        return 0;
    }
    errno = ENOTSUP;
    return -1;
}

static int move_node(const char *source, const char *destination) {
    if (rename(source, destination) == 0) return 0;
    if (errno != EXDEV) return -1;
    if (copy_node(source, destination) != 0) return -1;
    if (remove_node(source) != 0) {
        int saved = errno;
        (void)remove_node(destination);
        errno = saved;
        return -1;
    }
    return 0;
}

static int result_push_trash_id(synapse_file_result *result, const char *id) {
    char **grown = realloc(result->trash_ids, (result->trash_id_count + 1) * sizeof(*grown));
    if (!grown) return -1;
    result->trash_ids = grown;
    result->trash_ids[result->trash_id_count] = copy_string(id);
    if (!result->trash_ids[result->trash_id_count]) return -1;
    result->trash_id_count++;
    return 0;
}

static int choose_trash_id(const char *source, const char *files, const char *info,
                           char id[256]) {
    const char *base = strrchr(source, '/');
    base = base ? base + 1 : source;
    if (!valid_leaf(base) || strlen(base) > 220) base = "element";
    for (unsigned suffix = 0; suffix < 100000; suffix++) {
        if (suffix == 0) snprintf(id, 256, "%s", base);
        else snprintf(id, 256, "%s.%u", base, suffix);
        char file_path[SYNAPSE_PATH_MAX], info_path[SYNAPSE_PATH_MAX];
        int first = snprintf(file_path, sizeof(file_path), "%s/%s", files, id);
        int second = snprintf(info_path, sizeof(info_path), "%s/%s.trashinfo", info, id);
        if (first < 0 || second < 0 || (size_t)first >= sizeof(file_path) || (size_t)second >= sizeof(info_path)) continue;
        if (access(file_path, F_OK) != 0 && access(info_path, F_OK) != 0) return 0;
    }
    errno = EEXIST;
    return -1;
}

static int trash_one(const char *source, char id[256]) {
    char files[SYNAPSE_PATH_MAX], info[SYNAPSE_PATH_MAX], trashed[SYNAPSE_PATH_MAX], info_path[SYNAPSE_PATH_MAX];
    if (trash_paths(files, info) != 0 || synapse_mkdir_p(files, 0700) != 0 || synapse_mkdir_p(info, 0700) != 0) return -1;
    if (choose_trash_id(source, files, info, id) != 0) return -1;
    int first = snprintf(trashed, sizeof(trashed), "%s/%s", files, id);
    int second = snprintf(info_path, sizeof(info_path), "%s/%s.trashinfo", info, id);
    if (first < 0 || second < 0 || (size_t)first >= sizeof(trashed) || (size_t)second >= sizeof(info_path)) {
        errno = ENAMETOOLONG; return -1;
    }
    char *encoded = percent_encode(source);
    if (!encoded) return -1;
    time_t now = time(NULL);
    struct tm local;
    char date[64];
    if (!localtime_r(&now, &local) || !strftime(date, sizeof(date), "%Y-%m-%dT%H:%M:%S", &local)) {
        free(encoded); errno = EIO; return -1;
    }
    size_t needed = strlen(encoded) + strlen(date) + 40;
    char *document = malloc(needed);
    if (!document) { free(encoded); return -1; }
    int written = snprintf(document, needed, "[Trash Info]\nPath=%s\nDeletionDate=%s\n", encoded, date);
    free(encoded);
    if (written < 0 || (size_t)written >= needed) { free(document); errno = EOVERFLOW; return -1; }
    if (synapse_atomic_write(info_path, document, (size_t)written, 0600) != 0) { free(document); return -1; }
    free(document);
    if (move_node(source, trashed) != 0) { int saved = errno; unlink(info_path); errno = saved; return -1; }
    return 0;
}

static int restore_one(const char *id) {
    char original[SYNAPSE_PATH_MAX], deletion[64], trashed[SYNAPSE_PATH_MAX];
    if (read_trash_info(id, original, deletion, trashed) != 0) return -1;
    struct stat info;
    if (lstat(original, &info) == 0) { errno = EEXIST; return -1; }
    char parent_input[SYNAPSE_PATH_MAX], leaf[SYNAPSE_PATH_MAX], parent[SYNAPSE_PATH_MAX];
    if (split_input_path(original, parent_input, sizeof(parent_input), leaf, sizeof(leaf)) != 0
        || !realpath(parent_input, parent)) return -1;
    if (move_node(trashed, original) != 0) return -1;
    char files[SYNAPSE_PATH_MAX], info_directory[SYNAPSE_PATH_MAX], info_path[SYNAPSE_PATH_MAX];
    if (trash_paths(files, info_directory) != 0) return -1;
    int written = snprintf(info_path, sizeof(info_path), "%s/%s.trashinfo", info_directory, id);
    if (written < 0 || (size_t)written >= sizeof(info_path)) return -1;
    if (unlink(info_path) != 0) return -1;
    return 0;
}

int synapse_file_plan_apply(const synapse_file_plan *plan, synapse_file_result *result,
                            char *error, size_t error_size) {
    memset(result, 0, sizeof(*result));
    if (strcmp(plan->action, "archive") == 0) {
        if (synapse_archive_create((const char *const *)plan->sources, plan->source_count,
                                   plan->destination, error, error_size) != 0) return -1;
        result->applied_count = plan->source_count;
        return 0;
    }
    for (size_t i = 0; i < plan->source_count; i++) {
        int status = -1;
        char target[SYNAPSE_PATH_MAX];
        if (strcmp(plan->action, "mkdir") == 0) status = mkdir(plan->sources[i], 0755);
        else if (strcmp(plan->action, "touch") == 0) {
            int descriptor = open(plan->sources[i], O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
            status = descriptor < 0 ? -1 : close(descriptor);
        } else if (strcmp(plan->action, "rename") == 0 || strcmp(plan->action, "move") == 0) {
            if (destination_for_source(plan, i, target) == 0) status = move_node(plan->sources[i], target);
        } else if (strcmp(plan->action, "copy") == 0) {
            if (destination_for_source(plan, i, target) == 0) status = copy_node(plan->sources[i], target);
        } else if (strcmp(plan->action, "trash") == 0) {
            char id[256];
            status = trash_one(plan->sources[i], id);
            if (status == 0 && result_push_trash_id(result, id) != 0) status = -1;
        } else if (strcmp(plan->action, "restore") == 0) status = restore_one(plan->sources[i]);
        else if (strcmp(plan->action, "delete") == 0) status = remove_node(plan->sources[i]);
        else if (strcmp(plan->action, "extract") == 0)
            status = synapse_archive_extract(plan->sources[i], plan->destination, error, error_size);
        if (status != 0) {
            if (!error || !error[0])
                set_error(error, error_size, "%s: %s", plan->sources[i], strerror(errno));
            return -1;
        }
        result->applied_count++;
    }
    return 0;
}

void synapse_file_plan_print_json(const synapse_file_plan *plan, const char *phase,
                                  const synapse_file_result *result) {
    fprintf(stdout, "{\"schema\":\"synapse.files.%s/v1\",\"phase\":", phase);
    synapse_json_string(stdout, phase);
    fputs(",\"action\":", stdout); synapse_json_string(stdout, plan->action);
    fprintf(stdout, ",\"destructive\":%s,\"sources\":[", plan->destructive ? "true" : "false");
    for (size_t i = 0; i < plan->source_count; i++) { if (i) fputc(',', stdout); synapse_json_string(stdout, plan->sources[i]); }
    fputs("],\"destination\":", stdout);
    if (plan->has_destination) synapse_json_string(stdout, plan->destination); else fputs("null", stdout);
    fputs(",\"confirmation\":", stdout); synapse_json_string(stdout, plan->confirmation);
    fprintf(stdout, ",\"appliedCount\":%zu,\"trashIds\":[", result ? result->applied_count : 0);
    if (result) for (size_t i = 0; i < result->trash_id_count; i++) { if (i) fputc(',', stdout); synapse_json_string(stdout, result->trash_ids[i]); }
    fputs("]}\n", stdout);
}

void synapse_file_plan_print_text(const synapse_file_plan *plan, const char *phase,
                                  const synapse_file_result *result) {
    printf("%s %s: %zu element%s\n", phase, plan->action, plan->source_count,
           plan->source_count == 1 ? "o" : "i");
    for (size_t i = 0; i < plan->source_count; i++) printf("  %s\n", plan->sources[i]);
    if (plan->has_destination) printf("  -> %s\n", plan->destination);
    if (strcmp(phase, "plan") == 0) printf("Conferma: %s\n", plan->confirmation);
    else printf("Applicati: %zu\n", result ? result->applied_count : 0);
}

static void trash_model_destroy(trash_model *model) {
    for (size_t i = 0; i < model->count; i++) {
        free(model->items[i].id); free(model->items[i].original_path); free(model->items[i].deletion_date);
    }
    free(model->items);
}

static int trash_model_push(trash_model *model, const char *id, const char *original,
                            const char *deletion, const char *trashed, const struct stat *info) {
    if (model->count == model->capacity) {
        size_t next = model->capacity ? model->capacity * 2 : 32;
        trash_item *grown = realloc(model->items, next * sizeof(*grown));
        if (!grown) return -1;
        model->items = grown; model->capacity = next;
    }
    trash_item *item = &model->items[model->count];
    memset(item, 0, sizeof(*item));
    item->id = copy_string(id); item->original_path = copy_string(original); item->deletion_date = copy_string(deletion);
    if (!item->id || !item->original_path || !item->deletion_date) {
        free(item->id); free(item->original_path); free(item->deletion_date); return -1;
    }
    snprintf(item->trashed_path, sizeof(item->trashed_path), "%s", trashed);
    item->info = *info;
    model->count++;
    return 0;
}

static int compare_trash(const void *left, const void *right) {
    const trash_item *a = left, *b = right;
    return strcmp(b->deletion_date, a->deletion_date);
}

static const char *extension_of(const char *name) {
    const char *dot = strrchr(name ? name : "", '.');
    return dot && dot[1] ? dot + 1 : "";
}

static int extension_is(const char *extension, const char *const *values, size_t count) {
    for (size_t i = 0; i < count; i++) if (synapse_ascii_casecmp(extension, values[i]) == 0) return 1;
    return 0;
}

const char *synapse_file_semantic_icon(const char *name, mode_t mode) {
    if (S_ISDIR(mode)) return "folder";
    if (S_ISLNK(mode)) return "emblem-symbolic-link";
    if (!S_ISREG(mode)) return "unknown";
    if (mode & 0111) return "application-x-executable";
    const char *extension = extension_of(name);
    static const char *const images[] = {"png", "jpg", "jpeg", "gif", "webp", "bmp", "svg", "avif"};
    static const char *const archives[] = {"zip", "tar", "gz", "bz2", "xz", "zst", "7z", "rar", "iso"};
    static const char *const audio[] = {"mp3", "flac", "wav", "ogg", "m4a", "opus"};
    static const char *const video[] = {"mp4", "mkv", "webm", "mov", "avi", "m4v"};
    static const char *const text[] = {"txt", "md", "c", "h", "cpp", "hpp", "rs", "py", "js", "ts", "qml", "json", "toml", "yaml", "yml", "ini", "conf", "log", "sh"};
    if (extension_is(extension, images, sizeof(images) / sizeof(images[0]))) return "image-x-generic";
    if (extension_is(extension, archives, sizeof(archives) / sizeof(archives[0]))) return "package-x-generic";
    if (extension_is(extension, audio, sizeof(audio) / sizeof(audio[0]))) return "audio-x-generic";
    if (extension_is(extension, video, sizeof(video) / sizeof(video[0]))) return "video-x-generic";
    if (extension_is(extension, text, sizeof(text) / sizeof(text[0]))) return "text-x-generic";
    return "text-x-generic";
}

typedef struct {
    const char *extension;
    const char *icon;
} rich_icon_rule;

static const char *rich_directory_icon(const char *name) {
    if (synapse_ascii_casecmp(name, "downloads") == 0 || synapse_ascii_casecmp(name, "download") == 0) return "󰉍";
    if (synapse_ascii_casecmp(name, "documents") == 0 || synapse_ascii_casecmp(name, "documenti") == 0) return "󰲃";
    if (synapse_ascii_casecmp(name, "pictures") == 0 || synapse_ascii_casecmp(name, "immagini") == 0) return "󰉏";
    if (synapse_ascii_casecmp(name, "music") == 0 || synapse_ascii_casecmp(name, "musica") == 0) return "󱍙";
    if (synapse_ascii_casecmp(name, "videos") == 0 || synapse_ascii_casecmp(name, "video") == 0) return "󰕧";
    if (synapse_ascii_casecmp(name, "desktop") == 0 || synapse_ascii_casecmp(name, "scrivania") == 0) return "󰍹";
    if (strcmp(name, ".git") == 0) return "";
    if (strcmp(name, ".config") == 0) return "";
    if (synapse_ascii_casecmp(name, "src") == 0) return "󰉋";
    if (synapse_ascii_casecmp(name, "trash") == 0 || synapse_ascii_casecmp(name, "cestino") == 0) return "󰩺";
    return "󰉋";
}

static const char *rich_regular_icon(const char *name, mode_t mode) {
    static const rich_icon_rule rules[] = {
        {"c", ""}, {"h", ""}, {"cpp", ""}, {"cc", ""}, {"hpp", ""},
        {"rs", ""}, {"go", ""}, {"py", ""}, {"js", ""}, {"mjs", ""},
        {"ts", ""}, {"tsx", ""}, {"jsx", ""}, {"qml", ""}, {"sh", ""},
        {"bash", ""}, {"zsh", ""}, {"html", ""}, {"htm", ""}, {"css", ""},
        {"json", ""}, {"jsonc", ""}, {"toml", ""}, {"yaml", ""}, {"yml", ""},
        {"ini", ""}, {"conf", ""}, {"md", ""}, {"markdown", ""}, {"txt", ""},
        {"log", "󰌱"}, {"pdf", "󰈦"}, {"epub", "󱗖"}, {"doc", "󰈬"}, {"docx", "󰈬"},
        {"odt", "󰈬"}, {"xls", "󰈛"}, {"xlsx", "󰈛"}, {"ods", "󰈛"}, {"ppt", "󰈧"},
        {"pptx", "󰈧"}, {"sqlite", ""}, {"sqlite3", ""}, {"db", ""}, {"sql", ""},
        {"ttf", ""}, {"otf", ""}, {"woff", ""}, {"woff2", ""},
        {"gitignore", ""}, {"dockerfile", ""}, {"lock", "󰌾"}
    };
    const char *extension = extension_of(name);
    for (size_t i = 0; i < sizeof(rules) / sizeof(rules[0]); i++)
        if (synapse_ascii_casecmp(extension, rules[i].extension) == 0) return rules[i].icon;
    if (synapse_ascii_casecmp(name, "Dockerfile") == 0) return "";
    if (synapse_ascii_casecmp(name, "Makefile") == 0) return "";
    if (mode & 0111) return "";
    const char *semantic = synapse_file_semantic_icon(name, mode);
    if (strcmp(semantic, "image-x-generic") == 0) return "󰋩";
    if (strcmp(semantic, "package-x-generic") == 0) return "";
    if (strcmp(semantic, "audio-x-generic") == 0) return "󰎆";
    if (strcmp(semantic, "video-x-generic") == 0) return "󰕧";
    return "󰈔";
}

const char *synapse_file_tui_icon(const char *name, mode_t mode, synapse_file_icon_style style) {
    const char *semantic = synapse_file_semantic_icon(name, mode);
    if (style == SYNAPSE_FILE_ICONS_NERD) {
        if (S_ISDIR(mode)) return rich_directory_icon(name);
        if (S_ISLNK(mode)) return "󰌷";
        if (!S_ISREG(mode)) return "󰋊";
        return rich_regular_icon(name, mode);
    }
    if (style == SYNAPSE_FILE_ICONS_ASCII) {
        if (strcmp(semantic, "folder") == 0) return "D";
        if (strcmp(semantic, "emblem-symbolic-link") == 0) return "L";
        if (strcmp(semantic, "application-x-executable") == 0) return "*";
        if (strcmp(semantic, "image-x-generic") == 0) return "I";
        if (strcmp(semantic, "package-x-generic") == 0) return "A";
        if (strcmp(semantic, "audio-x-generic") == 0) return "M";
        if (strcmp(semantic, "video-x-generic") == 0) return "V";
        return "-";
    }
    if (strcmp(semantic, "folder") == 0) return "▸";
    if (strcmp(semantic, "emblem-symbolic-link") == 0) return "↗";
    if (strcmp(semantic, "application-x-executable") == 0) return "◆";
    if (strcmp(semantic, "image-x-generic") == 0) return "▧";
    if (strcmp(semantic, "package-x-generic") == 0) return "▣";
    if (strcmp(semantic, "audio-x-generic") == 0) return "♪";
    if (strcmp(semantic, "video-x-generic") == 0) return "▶";
    return "≡";
}

int synapse_file_trash_list(int json, char *error, size_t error_size) {
    char files[SYNAPSE_PATH_MAX], info_directory[SYNAPSE_PATH_MAX];
    if (trash_paths(files, info_directory) != 0) { set_error(error, error_size, "%s", strerror(errno)); return -1; }
    DIR *stream = opendir(info_directory);
    if (!stream && errno == ENOENT) {
        if (json) fputs("{\"schema\":\"synapse.files.trash/v1\",\"items\":[]}\n", stdout);
        return 0;
    }
    if (!stream) { set_error(error, error_size, "%s", strerror(errno)); return -1; }
    trash_model model = {0};
    struct dirent *entry;
    while ((entry = readdir(stream))) {
        size_t length = strlen(entry->d_name);
        if (length <= 10 || strcmp(entry->d_name + length - 10, ".trashinfo") != 0) continue;
        char id[256];
        if (length - 10 >= sizeof(id)) continue;
        memcpy(id, entry->d_name, length - 10); id[length - 10] = '\0';
        char original[SYNAPSE_PATH_MAX], deletion[64], trashed[SYNAPSE_PATH_MAX];
        struct stat item_info;
        if (read_trash_info(id, original, deletion, trashed) != 0 || lstat(trashed, &item_info) != 0) continue;
        if (trash_model_push(&model, id, original, deletion, trashed, &item_info) != 0) {
            closedir(stream); trash_model_destroy(&model); set_error(error, error_size, "memoria insufficiente"); return -1;
        }
    }
    closedir(stream);
    if (model.count > 1) qsort(model.items, model.count, sizeof(*model.items), compare_trash);
    if (json) fputs("{\"schema\":\"synapse.files.trash/v1\",\"items\":[", stdout);
    for (size_t i = 0; i < model.count; i++) {
        trash_item *item = &model.items[i];
        if (json) {
            if (i) fputc(',', stdout);
            fputs("{\"id\":", stdout); synapse_json_string(stdout, item->id);
            fputs(",\"originalPath\":", stdout); synapse_json_string(stdout, item->original_path);
            fputs(",\"deletionDate\":", stdout); synapse_json_string(stdout, item->deletion_date);
            fputs(",\"kind\":", stdout);
            synapse_json_string(stdout, S_ISDIR(item->info.st_mode) ? "directory" : (S_ISLNK(item->info.st_mode) ? "symlink" : "file"));
            fputs(",\"icon\":", stdout); synapse_json_string(stdout, synapse_file_semantic_icon(item->id, item->info.st_mode));
            fprintf(stdout, ",\"sizeBytes\":%lld}", (long long)item->info.st_size);
        } else {
            printf("%s\t%s\t%s\n", item->id, item->deletion_date, item->original_path);
        }
    }
    if (json) fputs("]}\n", stdout);
    trash_model_destroy(&model);
    return 0;
}