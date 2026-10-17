/* SPDX-License-Identifier: MIT */
#define _GNU_SOURCE

#include "synapse_files_archive.h"

#include <archive.h>
#include <archive_entry.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/fs.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <unistd.h>

#define ARCHIVE_IO_BLOCK (128U * 1024U)
#define ARCHIVE_MAX_DEPTH 64U
#define ARCHIVE_LIST_LIMIT SYNAPSE_ARCHIVE_MAX_ENTRIES

typedef struct {
    struct archive *writer;
    size_t entry_count;
    uint64_t total_bytes;
    char error[512];
} create_context;

static void set_error(char *buffer, size_t size, const char *format, ...) {
    if (!buffer || !size) return;
    va_list arguments;
    va_start(arguments, format);
    (void)vsnprintf(buffer, size, format, arguments);
    va_end(arguments);
}

static int archive_failure(char *error, size_t error_size, struct archive *archive,
                           const char *context) {
    const char *detail = archive ? archive_error_string(archive) : NULL;
    set_error(error, error_size, "%s: %s", context, detail ? detail : strerror(errno));
    if (!errno) errno = EIO;
    return -1;
}

static int rename_no_replace(const char *source, const char *destination) {
#ifdef SYS_renameat2
    if (syscall(SYS_renameat2, AT_FDCWD, source, AT_FDCWD, destination, RENAME_NOREPLACE) == 0)
        return 0;
    if (errno != ENOSYS && errno != EINVAL) return -1;
#endif
    errno = ENOTSUP;
    return -1;
}

static int remove_tree(const char *path) {
    struct stat info;
    if (lstat(path, &info) != 0) return errno == ENOENT ? 0 : -1;
    if (!S_ISDIR(info.st_mode) || S_ISLNK(info.st_mode)) return unlink(path);
    DIR *directory = opendir(path);
    if (!directory) return -1;
    int status = 0;
    struct dirent *entry;
    while ((entry = readdir(directory))) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
        char child[SYNAPSE_PATH_MAX];
        int written = snprintf(child, sizeof(child), "%s/%s", path, entry->d_name);
        if (written < 0 || (size_t)written >= sizeof(child) || remove_tree(child) != 0) {
            status = -1;
            break;
        }
    }
    int saved = errno;
    if (closedir(directory) != 0 && status == 0) { status = -1; saved = errno; }
    if (status == 0 && rmdir(path) != 0) { status = -1; saved = errno; }
    errno = saved;
    return status;
}

static int invalid_path_byte(unsigned char value) {
    return value < 0x20 || value == 0x7f;
}

static int normalize_member_path(const char *input, char output[SYNAPSE_PATH_MAX],
                                 size_t *depth_out) {
    if (!input || !*input || input[0] == '/') { errno = EPERM; return -1; }
    if (strnlen(input, SYNAPSE_PATH_MAX) >= SYNAPSE_PATH_MAX) { errno = ENAMETOOLONG; return -1; }
    if (((input[0] >= 'A' && input[0] <= 'Z') || (input[0] >= 'a' && input[0] <= 'z'))
        && input[1] == ':') { errno = EPERM; return -1; }
    size_t output_length = 0;
    size_t depth = 0;
    const char *cursor = input;
    while (*cursor) {
        while (*cursor == '/' || *cursor == '\\') cursor++;
        if (!*cursor) break;
        const char *start = cursor;
        while (*cursor && *cursor != '/' && *cursor != '\\') {
            if (invalid_path_byte((unsigned char)*cursor)) { errno = EINVAL; return -1; }
            cursor++;
        }
        size_t length = (size_t)(cursor - start);
        if (length == 1 && start[0] == '.') continue;
        if (length == 2 && start[0] == '.' && start[1] == '.') { errno = EPERM; return -1; }
        if (!length || ++depth > ARCHIVE_MAX_DEPTH) { errno = E2BIG; return -1; }
        size_t needed = output_length + (output_length ? 1U : 0U) + length;
        if (needed >= SYNAPSE_PATH_MAX) { errno = ENAMETOOLONG; return -1; }
        if (output_length) output[output_length++] = '/';
        memcpy(output + output_length, start, length);
        output_length += length;
    }
    if (!output_length) { errno = EINVAL; return -1; }
    output[output_length] = '\0';
    if (depth_out) *depth_out = depth;
    return 0;
}

static int safe_symlink_target(const char *member, const char *target) {
    if (!target || !*target || target[0] == '/') { errno = EPERM; return -1; }
    if (strnlen(target, SYNAPSE_PATH_MAX) >= SYNAPSE_PATH_MAX) { errno = ENAMETOOLONG; return -1; }
    if (((target[0] >= 'A' && target[0] <= 'Z') || (target[0] >= 'a' && target[0] <= 'z'))
        && target[1] == ':') { errno = EPERM; return -1; }
    size_t depth = 0;
    for (const char *cursor = member; *cursor; cursor++) if (*cursor == '/') depth++;
    const char *cursor = target;
    while (*cursor) {
        while (*cursor == '/' || *cursor == '\\') cursor++;
        if (!*cursor) break;
        const char *start = cursor;
        while (*cursor && *cursor != '/' && *cursor != '\\') {
            if (invalid_path_byte((unsigned char)*cursor)) { errno = EINVAL; return -1; }
            cursor++;
        }
        size_t length = (size_t)(cursor - start);
        if (!length || (length == 1 && start[0] == '.')) continue;
        if (length == 2 && start[0] == '.' && start[1] == '.') {
            if (!depth) { errno = EPERM; return -1; }
            depth--;
        } else if (++depth > ARCHIVE_MAX_DEPTH) {
            errno = E2BIG;
            return -1;
        }
    }
    return 0;
}

static const char *entry_kind(mode_t type) {
    if (type == AE_IFREG) return "file";
    if (type == AE_IFDIR) return "directory";
    if (type == AE_IFLNK) return "symlink";
    return "unsupported";
}

static int open_reader(struct archive **reader_out, const char *path,
                       char *error, size_t error_size) {
    struct stat info;
    if (lstat(path, &info) != 0) {
        set_error(error, error_size, "archivio non valido: %s", strerror(errno));
        return -1;
    }
    if (!S_ISREG(info.st_mode) || S_ISLNK(info.st_mode)) {
        set_error(error, error_size, "archivio non valido: non è un file regolare");
        errno = EINVAL;
        return -1;
    }
    struct archive *reader = archive_read_new();
    if (!reader) { set_error(error, error_size, "memoria insufficiente"); errno = ENOMEM; return -1; }
    archive_read_support_filter_all(reader);
    archive_read_support_format_all(reader);
    if (archive_read_open_filename(reader, path, ARCHIVE_IO_BLOCK) != ARCHIVE_OK) {
        archive_failure(error, error_size, reader, "apertura archivio");
        archive_read_free(reader);
        return -1;
    }
    *reader_out = reader;
    return 0;
}

int synapse_archive_probe(const char *path, char *error, size_t error_size) {
    struct archive *reader = NULL;
    if (open_reader(&reader, path, error, error_size) != 0) return -1;
    struct archive_entry *entry = NULL;
    int result = archive_read_next_header(reader, &entry);
    if (result != ARCHIVE_OK && result != ARCHIVE_EOF) {
        archive_failure(error, error_size, reader, "lettura archivio");
        archive_read_close(reader);
        archive_read_free(reader);
        return -1;
    }
    int close_result = archive_read_close(reader);
    archive_read_free(reader);
    if (close_result != ARCHIVE_OK) { set_error(error, error_size, "chiusura archivio fallita"); errno = EIO; return -1; }
    return 0;
}

int synapse_archive_preview_read(const char *path, synapse_archive_preview *preview,
                                 char *error, size_t error_size) {
    memset(preview, 0, sizeof(*preview));
    struct archive *reader = NULL;
    if (open_reader(&reader, path, error, error_size) != 0) return -1;
    struct archive_entry *entry = NULL;
    int result = archive_read_next_header(reader, &entry);
    if (result != ARCHIVE_OK && result != ARCHIVE_EOF) {
        archive_failure(error, error_size, reader, "lettura archivio");
        archive_read_close(reader);
        archive_read_free(reader);
        return -1;
    }
    snprintf(preview->format, sizeof(preview->format), "%s",
             archive_format_name(reader) ? archive_format_name(reader) : "unknown");
    snprintf(preview->filter, sizeof(preview->filter), "%s",
             archive_filter_name(reader, 0) ? archive_filter_name(reader, 0) : "none");
    while (result == ARCHIVE_OK && preview->entry_count < SYNAPSE_ARCHIVE_PREVIEW_SCAN) {
        const char *raw = archive_entry_pathname(entry);
        char normalized[SYNAPSE_PATH_MAX];
        int safe = normalize_member_path(raw, normalized, NULL) == 0;
        mode_t type = archive_entry_filetype(entry);
        if (safe && type == AE_IFLNK)
            safe = safe_symlink_target(normalized, archive_entry_symlink(entry)) == 0;
        if (archive_entry_hardlink(entry) || (type != AE_IFREG && type != AE_IFDIR && type != AE_IFLNK)) safe = 0;
        la_int64_t declared = archive_entry_size_is_set(entry) ? archive_entry_size(entry) : 0;
        uint64_t size = declared > 0 ? (uint64_t)declared : 0;
        if (UINT64_MAX - preview->total_bytes < size) {
            preview->total_bytes = UINT64_MAX;
            safe = 0;
        } else {
            preview->total_bytes += size;
        }
        if (!safe) preview->unsafe_count++;
        if (preview->item_count < SYNAPSE_ARCHIVE_PREVIEW_ITEMS) {
            char *target = preview->items[preview->item_count++];
            size_t length = raw ? strnlen(raw, 255) : 0;
            if (raw) memcpy(target, raw, length);
            target[length] = '\0';
            for (char *cursor = target; *cursor; cursor++)
                if (invalid_path_byte((unsigned char)*cursor)) *cursor = '?';
        }
        preview->entry_count++;
        archive_read_data_skip(reader);
        result = archive_read_next_header(reader, &entry);
    }
    if (result == ARCHIVE_OK) preview->truncated = 1;
    else if (result != ARCHIVE_EOF) {
        archive_failure(error, error_size, reader, "lettura archivio");
        archive_read_close(reader);
        archive_read_free(reader);
        return -1;
    }
    int close_result = archive_read_close(reader);
    archive_read_free(reader);
    if (close_result != ARCHIVE_OK) { set_error(error, error_size, "chiusura archivio fallita"); errno = EIO; return -1; }
    return 0;
}

static int ends_with_case(const char *text, const char *suffix) {
    size_t text_length = strlen(text), suffix_length = strlen(suffix);
    if (suffix_length > text_length) return 0;
    return synapse_ascii_casecmp(text + text_length - suffix_length, suffix) == 0;
}

int synapse_archive_destination_supported(const char *path) {
    static const char *const suffixes[] = {
        ".zip", ".tar", ".tar.gz", ".tgz", ".tar.bz2", ".tbz2",
        ".tar.xz", ".txz", ".tar.zst", ".tzst"
    };
    if (!path) return 0;
    for (size_t i = 0; i < sizeof(suffixes) / sizeof(suffixes[0]); i++)
        if (ends_with_case(path, suffixes[i])) return 1;
    return 0;
}

int synapse_archive_list(const char *path, int json, char *error, size_t error_size) {
    struct archive *reader = NULL;
    if (open_reader(&reader, path, error, error_size) != 0) return -1;
    struct archive_entry *entry = NULL;
    int result = archive_read_next_header(reader, &entry);
    if (result != ARCHIVE_OK && result != ARCHIVE_EOF) {
        archive_failure(error, error_size, reader, "lettura archivio");
        archive_read_close(reader);
        archive_read_free(reader);
        return -1;
    }
    char *document = NULL;
    size_t document_size = 0;
    FILE *output = stdout;
    if (json) {
        output = open_memstream(&document, &document_size);
        if (!output) { archive_read_close(reader); archive_read_free(reader); return -1; }
        fputs("{\"schema\":\"synapse.files.archive/v1\",\"path\":", output);
        synapse_json_string(output, path);
        fputs(",\"format\":", output);
        synapse_json_string(output, archive_format_name(reader) ? archive_format_name(reader) : "unknown");
        fputs(",\"filter\":", output);
        synapse_json_string(output, archive_filter_name(reader, 0) ? archive_filter_name(reader, 0) : "none");
        fputs(",\"items\":[", output);
    }
    size_t count = 0;
    size_t unsafe_count = 0;
    uint64_t total = 0;
    int first = 1;
    int limit_exceeded = 0;
    while (result == ARCHIVE_OK) {
        if (count >= ARCHIVE_LIST_LIMIT) { limit_exceeded = 1; result = ARCHIVE_FATAL; break; }
        const char *raw = archive_entry_pathname(entry);
        char listed[SYNAPSE_PATH_MAX];
        size_t listed_length = raw ? strnlen(raw, sizeof(listed)) : 0;
        int path_truncated = raw && listed_length >= sizeof(listed);
        if (path_truncated) listed_length = sizeof(listed) - 1;
        if (raw) memcpy(listed, raw, listed_length);
        listed[listed_length] = '\0';
        char normalized[SYNAPSE_PATH_MAX];
        int safe = !path_truncated && normalize_member_path(raw, normalized, NULL) == 0;
        mode_t type = archive_entry_filetype(entry);
        if (safe && type == AE_IFLNK)
            safe = safe_symlink_target(normalized, archive_entry_symlink(entry)) == 0;
        if (archive_entry_hardlink(entry)) safe = 0;
        if (type != AE_IFREG && type != AE_IFDIR && type != AE_IFLNK) safe = 0;
        la_int64_t declared = archive_entry_size_is_set(entry) ? archive_entry_size(entry) : 0;
        uint64_t size = declared > 0 ? (uint64_t)declared : 0;
        if (UINT64_MAX - total < size) { safe = 0; total = UINT64_MAX; }
        else total += size;
        if (!safe) unsafe_count++;
        if (json) {
            if (!first) fputc(',', output);
            first = 0;
            fputs("{\"path\":", output); synapse_json_string(output, listed);
            fputs(",\"kind\":", output); synapse_json_string(output, entry_kind(type));
            fprintf(output, ",\"sizeBytes\":%llu,\"safe\":%s,\"pathTruncated\":%s}",
                    (unsigned long long)size, safe ? "true" : "false",
                    path_truncated ? "true" : "false");
        } else {
            for (char *cursor = listed; *cursor; cursor++)
                if (invalid_path_byte((unsigned char)*cursor)) *cursor = '?';
            fprintf(output, "%s\t%llu\t%s\t%s%s\n", listed, (unsigned long long)size,
                    entry_kind(type), safe ? "safe" : "unsafe",
                    path_truncated ? " (truncated)" : "");
        }
        count++;
        archive_read_data_skip(reader);
        result = archive_read_next_header(reader, &entry);
    }
    if (result != ARCHIVE_EOF) {
        if (json) { fclose(output); free(document); }
        if (limit_exceeded) {
            set_error(error, error_size, "archivio oltre il limite di %u elementi", ARCHIVE_LIST_LIMIT);
            errno = E2BIG;
        } else archive_failure(error, error_size, reader, "lettura archivio");
        archive_read_close(reader);
        archive_read_free(reader);
        return -1;
    }
    if (json) fprintf(output, "],\"entryCount\":%zu,\"unsafeCount\":%zu,\"totalBytes\":%llu}\n",
                      count, unsafe_count, (unsigned long long)total);
    else fprintf(output, "Elementi: %zu · non sicuri: %zu · dimensione dichiarata: %llu byte\n",
                 count, unsafe_count, (unsigned long long)total);
    int close_result = archive_read_close(reader);
    archive_read_free(reader);
    if (close_result != ARCHIVE_OK) {
        if (json) { fclose(output); free(document); }
        set_error(error, error_size, "chiusura archivio fallita"); errno = EIO; return -1;
    }
    if (json) {
        if (fclose(output) != 0) { free(document); return -1; }
        if (fwrite(document, 1, document_size, stdout) != document_size) {
            free(document); errno = EIO; return -1;
        }
        free(document);
    }
    return 0;
}

static int make_directory_stage(const char *destination, char stage[SYNAPSE_PATH_MAX]) {
    int written = snprintf(stage, SYNAPSE_PATH_MAX, "%s.synapse-partial.XXXXXX", destination);
    if (written < 0 || written >= SYNAPSE_PATH_MAX) { errno = ENAMETOOLONG; return -1; }
    return mkdtemp(stage) ? 0 : -1;
}

int synapse_archive_extract(const char *source, const char *destination,
                            char *error, size_t error_size) {
    struct stat existing;
    if (lstat(destination, &existing) == 0) {
        set_error(error, error_size, "la destinazione esiste già"); errno = EEXIST; return -1;
    }
    if (errno != ENOENT) { set_error(error, error_size, "%s", strerror(errno)); return -1; }
    char stage[SYNAPSE_PATH_MAX];
    if (make_directory_stage(destination, stage) != 0) {
        set_error(error, error_size, "staging estrazione: %s", strerror(errno)); return -1;
    }
    struct archive *reader = NULL;
    struct archive *disk = NULL;
    int status = -1;
    if (open_reader(&reader, source, error, error_size) != 0) goto done;
    disk = archive_write_disk_new();
    if (!disk) { set_error(error, error_size, "memoria insufficiente"); errno = ENOMEM; goto done; }
    int options = ARCHIVE_EXTRACT_TIME | ARCHIVE_EXTRACT_PERM | ARCHIVE_EXTRACT_NO_OVERWRITE
        | ARCHIVE_EXTRACT_SECURE_NODOTDOT | ARCHIVE_EXTRACT_SECURE_SYMLINKS;
#ifdef ARCHIVE_EXTRACT_SAFE_WRITES
    options |= ARCHIVE_EXTRACT_SAFE_WRITES;
#endif
    archive_write_disk_set_options(disk, options);
    archive_write_disk_set_standard_lookup(disk);

    size_t count = 0;
    uint64_t total = 0;
    struct archive_entry *entry = NULL;
    int result;
    while ((result = archive_read_next_header(reader, &entry)) == ARCHIVE_OK) {
        if (++count > SYNAPSE_ARCHIVE_MAX_ENTRIES) {
            set_error(error, error_size, "archivio oltre il limite di %u elementi", SYNAPSE_ARCHIVE_MAX_ENTRIES);
            errno = E2BIG; goto done;
        }
        const char *raw = archive_entry_pathname(entry);
        char normalized[SYNAPSE_PATH_MAX];
        if (normalize_member_path(raw, normalized, NULL) != 0) {
            set_error(error, error_size, "percorso archivio non sicuro: %s", raw ? raw : ""); goto done;
        }
        mode_t type = archive_entry_filetype(entry);
        if (type != AE_IFREG && type != AE_IFDIR && type != AE_IFLNK) {
            set_error(error, error_size, "tipo archivio non supportato: %s", normalized); errno = ENOTSUP; goto done;
        }
        if (archive_entry_hardlink(entry)) {
            set_error(error, error_size, "hard link archivio non consentito: %s", normalized); errno = EPERM; goto done;
        }
        if (type == AE_IFLNK && safe_symlink_target(normalized, archive_entry_symlink(entry)) != 0) {
            set_error(error, error_size, "collegamento archivio non sicuro: %s", normalized); goto done;
        }
        if (type == AE_IFREG) {
            if (!archive_entry_size_is_set(entry) || archive_entry_size(entry) < 0) {
                set_error(error, error_size, "dimensione archivio assente: %s", normalized); errno = EFBIG; goto done;
            }
            uint64_t size = (uint64_t)archive_entry_size(entry);
            if (size > SYNAPSE_ARCHIVE_MAX_ENTRY_BYTES || total > SYNAPSE_ARCHIVE_MAX_TOTAL_BYTES - size) {
                set_error(error, error_size, "limite di estrazione superato: %s", normalized); errno = EFBIG; goto done;
            }
            total += size;
        }
        char target[SYNAPSE_PATH_MAX];
        int written = snprintf(target, sizeof(target), "%s/%s", stage, normalized);
        if (written < 0 || (size_t)written >= sizeof(target)) {
            set_error(error, error_size, "percorso estratto troppo lungo"); errno = ENAMETOOLONG; goto done;
        }
        archive_entry_set_pathname(entry, target);
        archive_entry_set_perm(entry, archive_entry_perm(entry) & 0777);
        archive_entry_set_uid(entry, getuid());
        archive_entry_set_gid(entry, getgid());
        if (archive_read_extract2(reader, entry, disk) != ARCHIVE_OK) {
            archive_failure(error, error_size, reader, "estrazione archivio"); goto done;
        }
    }
    if (result != ARCHIVE_EOF) { archive_failure(error, error_size, reader, "lettura archivio"); goto done; }
    if (archive_write_close(disk) != ARCHIVE_OK) { archive_failure(error, error_size, disk, "chiusura estrazione"); goto done; }
    archive_write_free(disk); disk = NULL;
    if (archive_read_close(reader) != ARCHIVE_OK) { archive_failure(error, error_size, reader, "chiusura archivio"); goto done; }
    archive_read_free(reader); reader = NULL;
    if (rename_no_replace(stage, destination) != 0) {
        set_error(error, error_size, "pubblicazione estrazione: %s", strerror(errno)); goto done;
    }
    status = 0;

done:
    if (disk) { archive_write_close(disk); archive_write_free(disk); }
    if (reader) { archive_read_close(reader); archive_read_free(reader); }
    if (status != 0) {
        int saved = errno;
        (void)remove_tree(stage);
        errno = saved;
    }
    return status;
}

static int string_compare(const void *left, const void *right) {
    const char *const *a = left;
    const char *const *b = right;
    return strcmp(*a, *b);
}

static void string_array_destroy(char **items, size_t count) {
    for (size_t i = 0; i < count; i++) free(items[i]);
    free(items);
}

static int directory_names(const char *path, char ***items_out, size_t *count_out) {
    int descriptor = open(path, O_RDONLY | O_CLOEXEC | O_DIRECTORY | O_NOFOLLOW);
    if (descriptor < 0) return -1;
    DIR *directory = fdopendir(descriptor);
    if (!directory) { int saved = errno; close(descriptor); errno = saved; return -1; }
    char **items = NULL;
    size_t count = 0;
    struct dirent *entry;
    while ((entry = readdir(directory))) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
        if (count >= SYNAPSE_ARCHIVE_MAX_ENTRIES) { errno = E2BIG; string_array_destroy(items, count); closedir(directory); return -1; }
        char **grown = realloc(items, (count + 1) * sizeof(*grown));
        if (!grown) { string_array_destroy(items, count); closedir(directory); return -1; }
        items = grown;
        items[count] = strdup(entry->d_name);
        if (!items[count]) { string_array_destroy(items, count); closedir(directory); return -1; }
        count++;
    }
    int saved = errno;
    if (closedir(directory) != 0) { string_array_destroy(items, count); return -1; }
    errno = saved;
    if (count > 1) qsort(items, count, sizeof(*items), string_compare);
    *items_out = items;
    *count_out = count;
    return 0;
}

static int write_archive_data(struct archive *writer, int descriptor, uint64_t size,
                              char *error, size_t error_size) {
    unsigned char *buffer = malloc(ARCHIVE_IO_BLOCK);
    if (!buffer) return -1;
    uint64_t remaining = size;
    while (remaining) {
        size_t amount = remaining > ARCHIVE_IO_BLOCK ? ARCHIVE_IO_BLOCK : (size_t)remaining;
        ssize_t count = read(descriptor, buffer, amount);
        if (count < 0) {
            if (errno == EINTR) continue;
            set_error(error, error_size, "lettura sorgente: %s", strerror(errno));
            free(buffer); return -1;
        }
        if (count == 0) { set_error(error, error_size, "sorgente modificata durante l'archiviazione"); errno = EIO; free(buffer); return -1; }
        size_t offset = 0;
        while (offset < (size_t)count) {
            la_ssize_t written = archive_write_data(writer, buffer + offset, (size_t)count - offset);
            if (written <= 0) { archive_failure(error, error_size, writer, "scrittura archivio"); free(buffer); return -1; }
            offset += (size_t)written;
        }
        remaining -= (uint64_t)count;
    }
    free(buffer);
    return 0;
}

static int create_node(create_context *context, const char *source, const char *member,
                       size_t depth) {
    if (depth > ARCHIVE_MAX_DEPTH || ++context->entry_count > SYNAPSE_ARCHIVE_MAX_ENTRIES) {
        set_error(context->error, sizeof(context->error), "limite elementi o profondità superato"); errno = E2BIG; return -1;
    }
    char normalized[SYNAPSE_PATH_MAX];
    if (normalize_member_path(member, normalized, NULL) != 0) {
        set_error(context->error, sizeof(context->error), "nome archivio non valido: %s", member); return -1;
    }
    struct stat info;
    if (lstat(source, &info) != 0) {
        set_error(context->error, sizeof(context->error), "%s: %s", source, strerror(errno)); return -1;
    }
    mode_t type;
    if (S_ISREG(info.st_mode)) type = AE_IFREG;
    else if (S_ISDIR(info.st_mode)) type = AE_IFDIR;
    else if (S_ISLNK(info.st_mode)) type = AE_IFLNK;
    else { set_error(context->error, sizeof(context->error), "tipo non archiviabile: %s", source); errno = ENOTSUP; return -1; }
    if (type == AE_IFREG) {
        uint64_t size = (uint64_t)info.st_size;
        if (info.st_size < 0 || size > SYNAPSE_ARCHIVE_MAX_ENTRY_BYTES
            || context->total_bytes > SYNAPSE_ARCHIVE_MAX_TOTAL_BYTES - size) {
            set_error(context->error, sizeof(context->error), "limite dimensione superato: %s", source); errno = EFBIG; return -1;
        }
        context->total_bytes += size;
    }

    struct archive_entry *entry = archive_entry_new();
    if (!entry) { errno = ENOMEM; return -1; }
    archive_entry_set_pathname(entry, normalized);
    archive_entry_set_filetype(entry, type);
    archive_entry_set_perm(entry, info.st_mode & 0777);
    archive_entry_set_mtime(entry, info.st_mtime, 0);
    archive_entry_set_uid(entry, 0);
    archive_entry_set_gid(entry, 0);
    if (type == AE_IFREG) archive_entry_set_size(entry, info.st_size);
    else archive_entry_set_size(entry, 0);
    char link_target[SYNAPSE_PATH_MAX];
    if (type == AE_IFLNK) {
        ssize_t length = readlink(source, link_target, sizeof(link_target) - 1);
        if (length < 0) { archive_entry_free(entry); return -1; }
        link_target[length] = '\0';
        if (safe_symlink_target(normalized, link_target) != 0) {
            set_error(context->error, sizeof(context->error), "collegamento non sicuro: %s", source);
            archive_entry_free(entry); return -1;
        }
        archive_entry_set_symlink(entry, link_target);
    }
    if (archive_write_header(context->writer, entry) != ARCHIVE_OK) {
        archive_failure(context->error, sizeof(context->error), context->writer, "header archivio");
        archive_entry_free(entry); return -1;
    }
    if (type == AE_IFREG) {
        int descriptor = open(source, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
        if (descriptor < 0) { set_error(context->error, sizeof(context->error), "%s: %s", source, strerror(errno)); archive_entry_free(entry); return -1; }
        int result = write_archive_data(context->writer, descriptor, (uint64_t)info.st_size,
                                        context->error, sizeof(context->error));
        int saved = errno;
        if (close(descriptor) != 0 && result == 0) { result = -1; saved = errno; }
        archive_entry_free(entry);
        if (result != 0) { errno = saved; return -1; }
    } else {
        archive_entry_free(entry);
    }

    if (type == AE_IFDIR) {
        char **names = NULL;
        size_t count = 0;
        if (directory_names(source, &names, &count) != 0) {
            set_error(context->error, sizeof(context->error), "%s: %s", source, strerror(errno)); return -1;
        }
        for (size_t i = 0; i < count; i++) {
            char child_source[SYNAPSE_PATH_MAX], child_member[SYNAPSE_PATH_MAX];
            int first = snprintf(child_source, sizeof(child_source), "%s/%s", source, names[i]);
            int second = snprintf(child_member, sizeof(child_member), "%s/%s", normalized, names[i]);
            if (first < 0 || second < 0 || (size_t)first >= sizeof(child_source)
                || (size_t)second >= sizeof(child_member)
                || create_node(context, child_source, child_member, depth + 1) != 0) {
                string_array_destroy(names, count);
                if (!context->error[0]) set_error(context->error, sizeof(context->error), "percorso troppo lungo");
                if (!errno) errno = ENAMETOOLONG;
                return -1;
            }
        }
        string_array_destroy(names, count);
    }
    return 0;
}

static int configure_writer(struct archive *writer, const char *destination,
                            char *error, size_t error_size) {
    int result;
    if (ends_with_case(destination, ".zip")) {
        result = archive_write_set_format_zip(writer);
    } else {
        result = archive_write_set_format_pax_restricted(writer);
        if (result == ARCHIVE_OK && (ends_with_case(destination, ".tar.gz") || ends_with_case(destination, ".tgz")))
            result = archive_write_add_filter_gzip(writer);
        else if (result == ARCHIVE_OK && (ends_with_case(destination, ".tar.bz2") || ends_with_case(destination, ".tbz2")))
            result = archive_write_add_filter_bzip2(writer);
        else if (result == ARCHIVE_OK && (ends_with_case(destination, ".tar.xz") || ends_with_case(destination, ".txz")))
            result = archive_write_add_filter_xz(writer);
        else if (result == ARCHIVE_OK && (ends_with_case(destination, ".tar.zst") || ends_with_case(destination, ".tzst")))
            result = archive_write_add_filter_zstd(writer);
        else if (result == ARCHIVE_OK && !ends_with_case(destination, ".tar")) result = ARCHIVE_FATAL;
    }
    if (result != ARCHIVE_OK) return archive_failure(error, error_size, writer, "formato archivio non disponibile");
    return 0;
}

static const char *base_name(const char *path) {
    const char *slash = strrchr(path, '/');
    return slash ? slash + 1 : path;
}

int synapse_archive_create(const char *const *sources, size_t source_count,
                           const char *destination, char *error, size_t error_size) {
    if (!source_count || source_count > SYNAPSE_ARCHIVE_MAX_SOURCES
        || !synapse_archive_destination_supported(destination)) {
        set_error(error, error_size, "sorgenti o formato archivio non validi"); errno = EINVAL; return -1;
    }
    for (size_t i = 0; i < source_count; i++) {
        if (strcmp(sources[i], "/") == 0) { set_error(error, error_size, "archiviazione della radice vietata"); errno = EPERM; return -1; }
        for (size_t j = 0; j < i; j++) {
            if (strcmp(base_name(sources[i]), base_name(sources[j])) == 0) {
                set_error(error, error_size, "nomi radice duplicati: %s", base_name(sources[i])); errno = EEXIST; return -1;
            }
        }
    }
    struct stat existing;
    if (lstat(destination, &existing) == 0) { set_error(error, error_size, "l'archivio esiste già"); errno = EEXIST; return -1; }
    if (errno != ENOENT) { set_error(error, error_size, "%s", strerror(errno)); return -1; }

    char temporary[SYNAPSE_PATH_MAX];
    int written = snprintf(temporary, sizeof(temporary), "%s.synapse-partial.XXXXXX", destination);
    if (written < 0 || (size_t)written >= sizeof(temporary)) { errno = ENAMETOOLONG; return -1; }
    int descriptor = mkstemp(temporary);
    if (descriptor < 0) { set_error(error, error_size, "staging archivio: %s", strerror(errno)); return -1; }
    (void)fchmod(descriptor, 0600);
    struct archive *writer = archive_write_new();
    if (!writer) { close(descriptor); unlink(temporary); errno = ENOMEM; return -1; }
    int status = -1;
    if (configure_writer(writer, destination, error, error_size) != 0) goto done;
    if (archive_write_open_fd(writer, descriptor) != ARCHIVE_OK) {
        archive_failure(error, error_size, writer, "apertura archivio"); goto done;
    }
    create_context context = {.writer = writer};
    for (size_t i = 0; i < source_count; i++) {
        if (create_node(&context, sources[i], base_name(sources[i]), 0) != 0) {
            set_error(error, error_size, "%s", context.error[0] ? context.error : strerror(errno)); goto done;
        }
    }
    if (archive_write_close(writer) != ARCHIVE_OK) {
        archive_failure(error, error_size, writer, "chiusura archivio"); goto done;
    }
    archive_write_free(writer); writer = NULL;
    if (fsync(descriptor) != 0 || fchmod(descriptor, 0644) != 0 || close(descriptor) != 0) {
        descriptor = -1;
        set_error(error, error_size, "sincronizzazione archivio: %s", strerror(errno)); goto done;
    }
    descriptor = -1;
    if (rename_no_replace(temporary, destination) != 0) {
        set_error(error, error_size, "pubblicazione archivio: %s", strerror(errno)); goto done;
    }
    status = 0;

done:
    if (writer) { archive_write_close(writer); archive_write_free(writer); }
    if (descriptor >= 0) close(descriptor);
    if (status != 0) {
        int saved = errno;
        unlink(temporary);
        errno = saved;
    }
    return status;
}