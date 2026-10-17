/* SPDX-License-Identifier: MIT */
#define _POSIX_C_SOURCE 200809L

#include <synapse/core.h>

#include "files_core.h"
#include "synapse_files_ops.h"
#include "synapse_files_archive.h"
#include "synapse_files_search.h"
#include "synapse_files_occupation.h"
#include "synapse_files_batch_rename.h"
#include "tui.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <locale.h>
#include <pwd.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static char mode_type_character(mode_t mode) {
    if (S_ISDIR(mode)) return 'd';
    if (S_ISLNK(mode)) return 'l';
    if (S_ISBLK(mode)) return 'b';
    if (S_ISCHR(mode)) return 'c';
    if (S_ISFIFO(mode)) return 'p';
    if (S_ISSOCK(mode)) return 's';
    return '-';
}

static void print_entry_json(const file_entry *entry) {
    char size[64];
    char allocated_size[64];
    char permission_bits[10];
    char permissions[11];
    human_size(entry->info.st_size, size, sizeof(size));
    uint64_t allocated_bytes = 0;
    if (entry->info.st_blocks > 0) {
        const uint64_t blocks = (uint64_t)entry->info.st_blocks;
        allocated_bytes = blocks > UINT64_C(9007199254740991) / UINT64_C(512)
            ? UINT64_C(9007199254740991) : blocks * UINT64_C(512);
    }
    human_size((off_t)allocated_bytes, allocated_size, sizeof(allocated_size));
    permission_text(entry->info.st_mode, permission_bits);
    permissions[0] = mode_type_character(entry->info.st_mode);
    memcpy(permissions + 1, permission_bits, sizeof(permission_bits));
    fputs("{\"name\":", stdout); synapse_json_string(stdout, entry->name);
    fputs(",\"path\":", stdout); synapse_json_string(stdout, entry->path);
    fputs(",\"kind\":", stdout); synapse_json_string(stdout, file_kind(entry->info.st_mode));
    fputs(",\"icon\":", stdout); synapse_json_string(stdout, synapse_file_semantic_icon(entry->name, entry->info.st_mode));
    fputs(",\"size\":", stdout); synapse_json_string(stdout, size);
    struct stat target;
    int navigable = S_ISDIR(entry->info.st_mode)
        || (S_ISLNK(entry->info.st_mode) && stat(entry->path, &target) == 0 && S_ISDIR(target.st_mode));
    fprintf(stdout, ",\"sizeBytes\":%lld,\"allocatedSize\":", (long long)entry->info.st_size);
    synapse_json_string(stdout, allocated_size);
    fprintf(stdout, ",\"allocatedBytes\":%" PRIu64 ",\"modifiedEpoch\":%lld,\"permissions\":",
            allocated_bytes, (long long)entry->info.st_mtime);
    synapse_json_string(stdout, permissions);
    fprintf(stdout, ",\"uid\":%ju,\"gid\":%ju,\"linkCount\":%ju,\"inode\":\"%ju\",\"navigable\":%s}",
            (uintmax_t)entry->info.st_uid, (uintmax_t)entry->info.st_gid,
            (uintmax_t)entry->info.st_nlink, (uintmax_t)entry->info.st_ino,
            navigable ? "true" : "false");
}

static int command_list(const char *path, int json, int show_hidden, size_t limit) {
    char resolved[SYNAPSE_PATH_MAX];
    if (!realpath(path, resolved)) {
        perror("synapse-files: path");
        return 1;
    }
    directory_model model = {0};
    int scan_truncated = 0;
    if (load_directory(&model, resolved, "", show_hidden, limit,
                       &scan_truncated) != 0) {
        perror("synapse-files: list");
        return 1;
    }
    size_t emitted = model.count < limit ? model.count : limit;
    int truncated = scan_truncated || emitted < model.count;
    if (json) {
        fputs("{\"schema\":\"synapse.files.list/v1\",\"path\":", stdout);
        synapse_json_string(stdout, resolved);
        fprintf(stdout, ",\"returnedCount\":%zu,\"truncated\":%s,\"items\":[",
                emitted, truncated ? "true" : "false");
    }
    for (size_t i = 0; i < emitted; i++) {
        if (json) {
            if (i) fputc(',', stdout);
            print_entry_json(&model.items[i]);
        } else {
            printf("%s\t%s\t%s\n", synapse_file_tui_icon(model.items[i].name, model.items[i].info.st_mode, SYNAPSE_FILE_ICONS_ASCII),
                   model.items[i].name, model.items[i].path);
        }
    }
    if (json) fputs("]}\n", stdout);
    directory_clear(&model);
    return 0;
}

static void completion_clear(completion_model *model) {
    for (size_t index = 0; index < model->count; index++) free(model->names[index]);
    free(model->names);
    memset(model, 0, sizeof(*model));
}

static int completion_push(completion_model *model, const char *name) {
    if (model->count == model->capacity) {
        size_t next = model->capacity ? model->capacity * 2 : 64;
        if (next > COMPLETION_SCAN_LIMIT) next = COMPLETION_SCAN_LIMIT;
        if (next <= model->capacity || next > SIZE_MAX / sizeof(*model->names)) {
            errno = ENOMEM;
            return -1;
        }
        char **grown = realloc(model->names, next * sizeof(*model->names));
        if (!grown) return -1;
        model->names = grown;
        model->capacity = next;
    }
    model->names[model->count] = strdup(name);
    if (!model->names[model->count]) return -1;
    model->count++;
    return 0;
}

static int valid_completion_query(const char *query) {
    if (!query || query[0] != '/' || strlen(query) >= SYNAPSE_PATH_MAX
        || !synapse_file_valid_utf8_path(query, SYNAPSE_PATH_MAX - 1)) return 0;
    const char *component = query + 1;
    for (const char *cursor = query + 1;; cursor++) {
        if (*cursor != '/' && *cursor != '\0') continue;
        size_t length = (size_t)(cursor - component);
        if (length == 0 && *cursor != '\0') return 0;
        if ((length == 1 && component[0] == '.')
            || (length == 2 && component[0] == '.' && component[1] == '.')) return 0;
        if (*cursor == '\0') break;
        component = cursor + 1;
    }
    return 1;
}

static int command_complete(const char *query, int json, size_t limit) {
    if (!valid_completion_query(query) || limit == 0 || limit > COMPLETION_MAX_LIMIT) {
        errno = EINVAL;
        fputs("synapse-files: completion query must be a bounded absolute path\n", stderr);
        return 2;
    }
    const char *slash = strrchr(query, '/');
    char parent_input[SYNAPSE_PATH_MAX];
    const char *prefix = slash + 1;
    if (!synapse_file_valid_utf8_component(prefix, 255, 1)) {
        fputs("synapse-files: completion prefix is invalid\n", stderr);
        return 2;
    }
    const size_t prefix_length = strlen(prefix);
    if (slash == query) {
        (void)snprintf(parent_input, sizeof(parent_input), "/");
    } else {
        size_t parent_length = (size_t)(slash - query);
        if (parent_length >= sizeof(parent_input)) return 2;
        memcpy(parent_input, query, parent_length);
        parent_input[parent_length] = '\0';
    }
    char base[SYNAPSE_PATH_MAX];
    if (!realpath(parent_input, base)) {
        perror("synapse-files: completion base");
        return 1;
    }
    DIR *stream = opendir(base);
    if (!stream) {
        perror("synapse-files: completion base");
        return 1;
    }
    int descriptor = dirfd(stream);
    if (descriptor < 0) {
        int saved = errno;
        closedir(stream);
        errno = saved;
        perror("synapse-files: completion base");
        return 1;
    }
    completion_model model = {0};
    struct dirent *entry;
    size_t scanned = 0;
    int read_error = 0;
    for (;;) {
        errno = 0;
        entry = readdir(stream);
        if (!entry) {
            read_error = errno;
            break;
        }
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
        if (scanned++ >= COMPLETION_SCAN_LIMIT) {
            model.truncated = 1;
            break;
        }
        if (!synapse_file_valid_utf8_component(entry->d_name, 255, 0)
            || strncmp(entry->d_name, prefix, prefix_length) != 0) continue;
        struct stat link_info;
        struct stat target_info;
        if (fstatat(descriptor, entry->d_name, &link_info, AT_SYMLINK_NOFOLLOW) != 0)
            continue;
        int directory = S_ISDIR(link_info.st_mode)
            || (S_ISLNK(link_info.st_mode)
                && fstatat(descriptor, entry->d_name, &target_info, 0) == 0
                && S_ISDIR(target_info.st_mode));
        if (!directory) continue;
        size_t path_length = strlen(base) + strlen(entry->d_name)
            + (strcmp(base, "/") == 0 ? 0U : 1U);
        if (path_length >= SYNAPSE_PATH_MAX) {
            model.truncated = 1;
            continue;
        }
        if (completion_push(&model, entry->d_name) != 0) {
            int saved = errno;
            closedir(stream);
            completion_clear(&model);
            errno = saved;
            perror("synapse-files: completion");
            return 1;
        }
    }
    if (read_error != 0) {
        closedir(stream);
        completion_clear(&model);
        errno = read_error;
        perror("synapse-files: completion");
        return 1;
    }
    closedir(stream);
    if (model.count > 1)
        qsort(model.names, model.count, sizeof(*model.names), compare_completion_names);
    size_t returned = model.count < limit ? model.count : limit;
    if (model.count > limit) model.truncated = 1;
    if (json) {
        fputs("{\"schema\":\"synapse.files.completion/v1\",\"query\":", stdout);
        synapse_json_string(stdout, query);
        fputs(",\"base\":", stdout);
        synapse_json_string(stdout, base);
        fprintf(stdout, ",\"returnedCount\":%zu,\"truncated\":%s,\"items\":[",
                returned, model.truncated ? "true" : "false");
    }
    for (size_t index = 0; index < returned; index++) {
        char path[SYNAPSE_PATH_MAX];
        int written = snprintf(path, sizeof(path), "%s%s%s", base,
                               strcmp(base, "/") == 0 ? "" : "/", model.names[index]);
        if (written < 0 || (size_t)written >= sizeof(path)) {
            completion_clear(&model);
            errno = ENAMETOOLONG;
            return 1;
        }
        if (json) {
            if (index) fputc(',', stdout);
            fputs("{\"name\":", stdout);
            synapse_json_string(stdout, model.names[index]);
            fputs(",\"path\":", stdout);
            synapse_json_string(stdout, path);
            fputc('}', stdout);
        } else {
            puts(path);
        }
    }
    if (json) fputs("]}\n", stdout);
    completion_clear(&model);
    return 0;
}

static int command_preview(const char *path, int json) {
    char resolved[SYNAPSE_PATH_MAX];
    if (!realpath(path, resolved)) {
        perror("synapse-files: path");
        return 1;
    }
    struct stat info;
    if (stat(resolved, &info) != 0) {
        perror("synapse-files: stat");
        return 1;
    }
    char size_text[64];
    human_size(info.st_size, size_text, sizeof(size_text));
    char *content = NULL;
    size_t size = 0;
    if (S_ISREG(info.st_mode)) content = synapse_read_file(resolved, PREVIEW_LIMIT, &size);
    int binary = content ? looks_binary((const unsigned char *)content, size) : 0;

    if (json) {
        fputs("{\"schema\":\"synapse.files.preview/v1\",\"path\":", stdout); synapse_json_string(stdout, resolved);
        fputs(",\"kind\":", stdout); synapse_json_string(stdout, file_kind(info.st_mode));
        fputs(",\"icon\":", stdout); synapse_json_string(stdout, synapse_file_semantic_icon(resolved, info.st_mode));
        fputs(",\"size\":", stdout); synapse_json_string(stdout, size_text);
        fputs(",\"binary\":", stdout); fputs(binary ? "true" : "false", stdout);
        fputs(",\"preview\":", stdout);
        if (content && !binary) synapse_json_string(stdout, content);
        else synapse_json_string(stdout, "");
        fputs("}\n", stdout);
    } else {
        printf("Path: %s\nType: %s\nSize: %s\n", resolved, file_kind(info.st_mode), size_text);
        if (content && !binary) fwrite(content, 1, size, stdout);
        else if (binary) fputs("Binary preview unavailable\n", stdout);
    }
    free(content);
    return 0;
}

static int command_directory_summary(const char *path, int json, int show_hidden,
                                     size_t limit) {
    char resolved[SYNAPSE_PATH_MAX];
    if (!realpath(path, resolved)) {
        perror("synapse-files: directory summary");
        return 1;
    }
    struct stat root;
    if (lstat(resolved, &root) != 0 || !S_ISDIR(root.st_mode)) {
        fputs("synapse-files: directory summary requires a directory\n", stderr);
        return 2;
    }
    int descriptor = open(resolved, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    if (descriptor < 0) {
        perror("synapse-files: directory summary");
        return 1;
    }
    int duplicate = dup(descriptor);
    DIR *stream = duplicate >= 0 ? fdopendir(duplicate) : NULL;
    if (!stream) {
        const int saved = errno;
        if (duplicate >= 0) close(duplicate);
        close(descriptor);
        errno = saved;
        perror("synapse-files: directory summary");
        return 1;
    }
    size_t scanned = 0, files = 0, directories = 0, other = 0;
    uint64_t total_bytes = 0;
    int truncated = 0;
    struct dirent *entry;
    for (;;) {
        errno = 0;
        entry = readdir(stream);
        if (!entry) break;
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
        if (!show_hidden && entry->d_name[0] == '.') continue;
        if (scanned >= limit) { truncated = 1; break; }
        scanned++;
        struct stat information;
        if (fstatat(descriptor, entry->d_name, &information, AT_SYMLINK_NOFOLLOW) != 0) {
            other++;
            continue;
        }
        if (S_ISDIR(information.st_mode)) directories++;
        else if (S_ISREG(information.st_mode)) {
            files++;
            if (information.st_size > 0 &&
                (uint64_t)information.st_size <= UINT64_MAX - total_bytes)
                total_bytes += (uint64_t)information.st_size;
            else if (information.st_size > 0)
                total_bytes = UINT64_MAX;
        } else other++;
    }
    const int read_error = errno;
    closedir(stream);
    close(descriptor);
    if (read_error != 0) {
        errno = read_error;
        perror("synapse-files: directory summary");
        return 1;
    }
    char total_size[64];
    human_size(total_bytes > (uint64_t)INT64_MAX ? INT64_MAX : (off_t)total_bytes,
               total_size, sizeof(total_size));
    if (json) {
        fputs("{\"schema\":\"synapse.files.directory-summary/v1\",\"path\":", stdout);
        synapse_json_string(stdout, resolved);
        fprintf(stdout, ",\"scannedCount\":%zu,\"fileCount\":%zu,"
                "\"directoryCount\":%zu,\"otherCount\":%zu,"
                "\"totalFileBytes\":%" PRIu64 ",\"totalFileSize\":",
                scanned, files, directories, other, total_bytes);
        synapse_json_string(stdout, total_size);
        fprintf(stdout, ",\"truncated\":%s}\n", truncated ? "true" : "false");
    } else {
        printf("Items: %zu\nFiles: %zu\nFolders: %zu\nOther: %zu\nTotal file size: %s\n",
               scanned, files, directories, other, total_size);
    }
    return 0;
}

static const char *effective_home_directory(void) {
    const char *home = getenv("HOME");
    if (home && home[0] == '/') return home;
    struct passwd *account = getpwuid(getuid());
    return account && account->pw_dir && account->pw_dir[0] == '/' ? account->pw_dir : NULL;
}

static int directory_available(const char *path) {
    struct stat info;
    return path && stat(path, &info) == 0 && S_ISDIR(info.st_mode);
}

static void print_place_contract(const char *id, const char *path, const char *icon,
                                 const char *label_id, const char *name,
                                 int availability_override, int json, int *first) {
    int available = availability_override >= 0
        ? availability_override : directory_available(path);
    if (json) {
        if (!*first) fputc(',', stdout);
        *first = 0;
        fputs("{\"id\":", stdout); synapse_json_string(stdout, id);
        fputs(",\"path\":", stdout); synapse_json_string(stdout, path);
        fputs(",\"icon\":", stdout); synapse_json_string(stdout, icon);
        fprintf(stdout, ",\"available\":%s", available ? "true" : "false");
        fputs(",\"labelId\":", stdout); synapse_json_string(stdout, label_id);
        fputs(",\"name\":", stdout); synapse_json_string(stdout, name ? name : "");
        fputc('}', stdout);
    } else {
        printf("%s\t%s\t%s\n", id, available ? "available" : "unavailable", path);
    }
}

static int command_places(int json) {
    const char *home = effective_home_directory();
    char desktop[SYNAPSE_PATH_MAX] = "";
    char documents[SYNAPSE_PATH_MAX] = "";
    char downloads[SYNAPSE_PATH_MAX] = "";
    char pictures[SYNAPSE_PATH_MAX] = "";
    char trash[SYNAPSE_PATH_MAX] = "";
    if (home) {
        int values[] = {
            snprintf(desktop, sizeof(desktop), "%s/Desktop", home),
            snprintf(documents, sizeof(documents), "%s/Documents", home),
            snprintf(downloads, sizeof(downloads), "%s/Downloads", home),
            snprintf(pictures, sizeof(pictures), "%s/Pictures", home)
        };
        for (size_t i = 0; i < sizeof(values) / sizeof(values[0]); i++) {
            if (values[i] < 0 || (size_t)values[i] >= SYNAPSE_PATH_MAX) {
                errno = ENAMETOOLONG;
                return 1;
            }
        }
        const char *data = getenv("XDG_DATA_HOME");
        int written = data && data[0] == '/'
            ? snprintf(trash, sizeof(trash), "%s/Trash/files", data)
            : snprintf(trash, sizeof(trash), "%s/.local/share/Trash/files", home);
        if (written < 0 || (size_t)written >= sizeof(trash)) {
            errno = ENAMETOOLONG;
            return 1;
        }
    }

    synapse_network_share shares[SYNAPSE_NETWORK_SHARE_LIMIT];
    size_t share_count = 0;
    int network_truncated = 0;
    if (synapse_files_read_network_mounts("/proc/self/mountinfo", shares,
                                         SYNAPSE_NETWORK_SHARE_LIMIT,
                                         &share_count, &network_truncated) != 0) {
        share_count = 0;
        network_truncated = 0;
    }

    int first = 1;
    if (json) fputs("{\"schema\":\"synapse.files.places/v2\",\"items\":[", stdout);
    if (home) {
        print_place_contract("home", home, "file-home", "synapse.files.place.home", "", -1, json, &first);
        print_place_contract("desktop", desktop, "file-folder", "synapse.files.place.desktop", "", -1, json, &first);
        print_place_contract("documents", documents, "file-folder", "synapse.files.place.documents", "", -1, json, &first);
        print_place_contract("downloads", downloads, "file-folder", "synapse.files.place.downloads", "", -1, json, &first);
        print_place_contract("pictures", pictures, "file-folder", "synapse.files.place.pictures", "", -1, json, &first);
    }
    print_place_contract("root", "/", "file-drive", "synapse.files.place.root", "", -1, json, &first);
    if (home) print_place_contract("trash", trash, "file-trash", "synapse.files.place.trash", "", -1, json, &first);
    print_place_contract("temporary", "/tmp", "file-folder", "synapse.files.place.temporary", "", -1, json, &first);
    size_t published = 0;
    for (size_t index = 0; index < share_count; ++index) {
        char id[32];
        int written = snprintf(id, sizeof(id), "network-%zu", published + 1);
        if (written < 0 || (size_t)written >= sizeof(id)) continue;
        print_place_contract(id, shares[index].path, "file-drive",
                             "synapse.files.place.network", shares[index].label,
                             1, json, &first);
        published++;
    }
    if (json) fprintf(stdout, "],\"networkTruncated\":%s}\n",
                      network_truncated ? "true" : "false");
    return 0;
}

static int command_open(const char *path, int json) {
    struct stat original;
    if (lstat(path, &original) != 0) {
        perror("synapse-files: path");
        return 1;
    }
    char resolved[SYNAPSE_PATH_MAX];
    struct stat target;
    int broken_symlink = S_ISLNK(original.st_mode) && stat(path, &target) != 0;
    if (broken_symlink) {
        if (path[0] == '/') {
            if (snprintf(resolved, sizeof(resolved), "%s", path) < 0
                || strlen(path) >= sizeof(resolved)) {
                errno = ENAMETOOLONG;
                return 1;
            }
        } else {
            char current[SYNAPSE_PATH_MAX];
            if (!getcwd(current, sizeof(current))) return 1;
            int written = snprintf(resolved, sizeof(resolved), "%s/%s", current, path);
            if (written < 0 || (size_t)written >= sizeof(resolved)) {
                errno = ENAMETOOLONG;
                return 1;
            }
        }
    } else if (!realpath(path, resolved)) {
        perror("synapse-files: path");
        return 1;
    }
    file_entry entry = {0};
    const char *base = strrchr(resolved, '/');
    entry.name = (char *)(base && base[1] ? base + 1 : resolved);
    if (snprintf(entry.path, sizeof(entry.path), "%s", resolved) < 0
        || strlen(resolved) >= sizeof(entry.path)) {
        errno = ENAMETOOLONG;
        return 1;
    }
    entry.info = original;
    char message[256] = "";
    const char *message_id = "synapse.files.open.failed";
    int result = open_external(&entry, message, sizeof(message), &message_id);
    if (json) {
        fputs("{\"schema\":\"synapse.files.open/v1\",\"ok\":", stdout);
        fputs(result == 0 ? "true" : "false", stdout);
        fputs(",\"messageId\":", stdout); synapse_json_string(stdout, message_id);
        fputs("}\n", stdout);
    } else {
        fprintf(result == 0 ? stdout : stderr, "%s\n", message);
    }
    return result == 0 ? 0 : 1;
}

static void usage(FILE *out) {
    fputs("Usage:\n"
          "  synapse-files tui [PATH] [--hidden]\n"
          "  synapse-files list [PATH] [--format text|json] [--hidden] [--limit 1..4096]\n"
          "  synapse-files places [--format text|json]\n"
          "  synapse-files preview PATH [--format text|json]\n"
          "  synapse-files directory-summary PATH [--hidden] [--limit 1..4096] [--format text|json]\n"
          "  synapse-files open PATH [--format text|json]\n"
          "  synapse-files complete ABSOLUTE-PREFIX [--limit 1..128] [--format text|json]\n"
          "  synapse-files search ROOT QUERY [--limit 1..256] [--entry-limit 1..1000000]\n"
          "                       [--depth-limit 0..64] [--deadline-ms 0..60000]\n"
          "                       [--type any|file|directory] [--extension EXT]\n"
          "                       [--hidden] [--format text|json]\n"
          "  synapse-files occupation ROOT [--limit 1..512] [--entry-limit 1..1000000]\n"
          "                           [--depth-limit 0..64] [--deadline-ms 0..60000]\n"
          "                           [--hidden] [--format text|json]\n"
          "  synapse-files archive-list PATH [--format text|json]\n"
          "  synapse-files trash-list [--format text|json]\n"
          "  synapse-files plan ACTION PATH... [--to DEST] [--format text|json]\n"
          "  synapse-files apply ACTION PATH... [--to DEST] --confirm TOKEN [--format text|json]\n"
          "  synapse-files plan batch-rename PATH... --rule prefix|suffix --text TEXT [--format text|json]\n"
          "  synapse-files plan batch-rename PATH... --rule replace --match TEXT --replacement TEXT [--format text|json]\n"
          "\nActions: mkdir touch rename copy move trash restore delete extract archive batch-rename\n", out);
}

static int valid_format(const char *format) {
    return strcmp(format, "text") == 0 || strcmp(format, "json") == 0;
}

static int parse_list_limit(const char *value, size_t *limit) {
    if (!value || !value[0]) return -1;
    errno = 0;
    char *end = NULL;
    unsigned long parsed = strtoul(value, &end, 10);
    if (errno || !end || *end || parsed == 0 || parsed > LIST_MAX_LIMIT) return -1;
    *limit = (size_t)parsed;
    return 0;
}

static int parse_u64_range(const char *value, uint64_t minimum, uint64_t maximum,
                           uint64_t *result) {
    if (!value || !*value || !result) return -1;
    errno = 0;
    char *end = NULL;
    unsigned long long parsed = strtoull(value, &end, 10);
    if (errno || !end || *end || parsed < minimum || parsed > maximum) return -1;
    *result = (uint64_t)parsed;
    return 0;
}

static int command_search(int argc, char **argv) {
    if (argc < 4) { usage(stderr); return 2; }
    const char *root = argv[2];
    const char *query = argv[3];
    const char *format = "text";
    const char *extension = "";
    synapse_files_search_config config = {
        .entry_limit = UINT64_C(65536),
        .result_limit = 128,
        .depth_limit = 64,
        .deadline_ms = UINT64_C(2000),
        .show_hidden = 0,
        .type = SYNAPSE_FILES_SEARCH_ANY,
        .extension = extension,
    };
    for (int index = 4; index < argc; ++index) {
        uint64_t parsed = 0;
        if (strcmp(argv[index], "--format") == 0 && index + 1 < argc) {
            format = argv[++index];
        } else if (strcmp(argv[index], "--json") == 0) {
            format = "json";
        } else if (strcmp(argv[index], "--hidden") == 0) {
            config.show_hidden = 1;
        } else if (strcmp(argv[index], "--limit") == 0 && index + 1 < argc &&
                   parse_u64_range(argv[++index], 1, 256, &parsed) == 0) {
            config.result_limit = (size_t)parsed;
        } else if (strcmp(argv[index], "--entry-limit") == 0 && index + 1 < argc &&
                   parse_u64_range(argv[++index], 1, UINT64_C(1000000), &parsed) == 0) {
            config.entry_limit = parsed;
        } else if (strcmp(argv[index], "--depth-limit") == 0 && index + 1 < argc &&
                   parse_u64_range(argv[++index], 0, 64, &parsed) == 0) {
            config.depth_limit = (unsigned)parsed;
        } else if (strcmp(argv[index], "--deadline-ms") == 0 && index + 1 < argc &&
                   parse_u64_range(argv[++index], 0, UINT64_C(60000), &parsed) == 0) {
            config.deadline_ms = parsed;
        } else if (strcmp(argv[index], "--type") == 0 && index + 1 < argc) {
            const char *type = argv[++index];
            if (strcmp(type, "any") == 0) config.type = SYNAPSE_FILES_SEARCH_ANY;
            else if (strcmp(type, "file") == 0) config.type = SYNAPSE_FILES_SEARCH_FILE;
            else if (strcmp(type, "directory") == 0)
                config.type = SYNAPSE_FILES_SEARCH_DIRECTORY;
            else { fputs("synapse-files: search type must be any, file or directory\n", stderr); return 2; }
        } else if (strcmp(argv[index], "--extension") == 0 && index + 1 < argc) {
            extension = argv[++index];
            config.extension = extension;
        } else {
            fputs("synapse-files: invalid bounded search option\n", stderr);
            return 2;
        }
    }
    if (!valid_format(format)) {
        fputs("synapse-files: format must be text or json\n", stderr);
        return 2;
    }
    synapse_files_search_result result;
    char error[512] = "";
    if (synapse_files_search_run(root, query, &config, &result, error, sizeof(error)) != 0) {
        fprintf(stderr, "synapse-files: %s\n", error[0] ? error : strerror(errno));
        return errno == EINVAL ? 2 : 1;
    }
    if (strcmp(format, "json") == 0) synapse_files_search_print_json(&result);
    else synapse_files_search_print_text(&result);
    synapse_files_search_destroy(&result);
    return 0;
}

static int command_occupation(int argc, char **argv) {
    if (argc < 3) { usage(stderr); return 2; }
    const char *root = argv[2];
    const char *format = "text";
    synapse_files_occupation_config config = {
        .entry_limit = UINT64_C(65536),
        .result_limit = 256,
        .depth_limit = 64,
        .deadline_ms = UINT64_C(2500),
        .show_hidden = 0,
    };
    for (int index = 3; index < argc; ++index) {
        uint64_t parsed = 0;
        if (strcmp(argv[index], "--format") == 0 && index + 1 < argc) {
            format = argv[++index];
        } else if (strcmp(argv[index], "--json") == 0) {
            format = "json";
        } else if (strcmp(argv[index], "--hidden") == 0) {
            config.show_hidden = 1;
        } else if (strcmp(argv[index], "--limit") == 0 && index + 1 < argc
                   && parse_u64_range(argv[++index], 1, 512, &parsed) == 0) {
            config.result_limit = (size_t)parsed;
        } else if (strcmp(argv[index], "--entry-limit") == 0 && index + 1 < argc
                   && parse_u64_range(argv[++index], 1, UINT64_C(1000000), &parsed) == 0) {
            config.entry_limit = parsed;
        } else if (strcmp(argv[index], "--depth-limit") == 0 && index + 1 < argc
                   && parse_u64_range(argv[++index], 0, 64, &parsed) == 0) {
            config.depth_limit = (unsigned)parsed;
        } else if (strcmp(argv[index], "--deadline-ms") == 0 && index + 1 < argc
                   && parse_u64_range(argv[++index], 0, UINT64_C(60000), &parsed) == 0) {
            config.deadline_ms = parsed;
        } else {
            fputs("synapse-files: invalid bounded occupation option\n", stderr);
            return 2;
        }
    }
    if (!valid_format(format)) {
        fputs("synapse-files: format must be text or json\n", stderr);
        return 2;
    }
    synapse_files_occupation_result result;
    char error[512] = "";
    if (synapse_files_occupation_run(root, &config, &result, error, sizeof(error)) != 0) {
        fprintf(stderr, "synapse-files: %s\n", error[0] ? error : strerror(errno));
        return errno == EINVAL ? 2 : 1;
    }
    if (strcmp(format, "json") == 0) synapse_files_occupation_print_json(&result);
    else synapse_files_occupation_print_text(&result);
    synapse_files_occupation_destroy(&result);
    return 0;
}

static int command_mutation(int argc, char **argv, int apply) {
    if (argc < 4) { usage(stderr); return 2; }
    const char *action = argv[2], *destination = NULL, *confirmation = NULL, *format = "text";
    const char *rule = NULL, *text = NULL, *match = NULL, *replacement = NULL;
    const char *operands[SYNAPSE_FILES_MAX_OPERANDS];
    size_t operand_count = 0;
    for (int index = 3; index < argc; index++) {
        if (strcmp(argv[index], "--to") == 0 && index + 1 < argc && !destination)
            destination = argv[++index];
        else if (strcmp(argv[index], "--confirm") == 0 && index + 1 < argc && !confirmation)
            confirmation = argv[++index];
        else if (strcmp(argv[index], "--format") == 0 && index + 1 < argc) format = argv[++index];
        else if (strcmp(argv[index], "--rule") == 0 && index + 1 < argc && !rule)
            rule = argv[++index];
        else if (strcmp(argv[index], "--text") == 0 && index + 1 < argc && !text)
            text = argv[++index];
        else if (strcmp(argv[index], "--match") == 0 && index + 1 < argc && !match)
            match = argv[++index];
        else if (strcmp(argv[index], "--replacement") == 0 && index + 1 < argc && !replacement)
            replacement = argv[++index];
        else if (strcmp(argv[index], "--json") == 0) format = "json";
        else if (argv[index][0] == '-' && strcmp(argv[index], "-") != 0) { usage(stderr); return 2; }
        else if (operand_count < SYNAPSE_FILES_MAX_OPERANDS) operands[operand_count++] = argv[index];
        else { fputs("synapse-files: too many operands\n", stderr); return 2; }
    }
    if (!valid_format(format)) { fputs("synapse-files: format must be text or json\n", stderr); return 2; }
    char error[512] = "";
    if (strcmp(action, "batch-rename") == 0) {
        if (destination || (!apply && confirmation) || !rule) {
            fputs("synapse-files: invalid batch-rename options\n", stderr);
            return 2;
        }
        synapse_batch_rename_plan batch;
        if (synapse_batch_rename_plan_build(operands, operand_count, rule, text, match,
                                            replacement, &batch, error, sizeof(error)) != 0) {
            fprintf(stderr, "synapse-files: %s\n", error[0] ? error : strerror(errno));
            return 1;
        }
        int json = strcmp(format, "json") == 0;
        if (!apply) {
            if (json) synapse_batch_rename_print_json(&batch, "plan", NULL);
            else synapse_batch_rename_print_text(&batch, "plan", NULL);
            synapse_batch_rename_plan_destroy(&batch);
            return 0;
        }
        if (!confirmation || strcmp(confirmation, batch.confirmation) != 0) {
            fprintf(stderr, "synapse-files: exact confirmation required: %s\n",
                    batch.confirmation);
            synapse_batch_rename_plan_destroy(&batch);
            return 2;
        }
        synapse_batch_rename_result result;
        if (synapse_batch_rename_plan_apply(&batch, &result, error, sizeof(error)) != 0) {
            fprintf(stderr, "synapse-files: %s\n", error[0] ? error : strerror(errno));
            synapse_batch_rename_plan_destroy(&batch);
            return 1;
        }
        if (json) synapse_batch_rename_print_json(&batch, "apply", &result);
        else synapse_batch_rename_print_text(&batch, "apply", &result);
        synapse_batch_rename_plan_destroy(&batch);
        return 0;
    }
    if (rule || text || match || replacement) {
        fputs("synapse-files: batch-rename options require the batch-rename action\n", stderr);
        return 2;
    }
    synapse_file_plan plan;
    if (synapse_file_plan_build(action, operands, operand_count, destination, &plan, error, sizeof(error)) != 0) {
        fprintf(stderr, "synapse-files: %s\n", error[0] ? error : strerror(errno));
        return 1;
    }
    int json = strcmp(format, "json") == 0;
    if (!apply) {
        if (json) synapse_file_plan_print_json(&plan, "plan", NULL);
        else synapse_file_plan_print_text(&plan, "plan", NULL);
        synapse_file_plan_destroy(&plan);
        return 0;
    }
    if (!confirmation || strcmp(confirmation, plan.confirmation) != 0) {
        fprintf(stderr, "synapse-files: exact confirmation required: %s\n", plan.confirmation);
        synapse_file_plan_destroy(&plan);
        return 2;
    }
    synapse_file_result result;
    if (synapse_file_plan_apply(&plan, &result, error, sizeof(error)) != 0) {
        fprintf(stderr, "synapse-files: %s\n", error[0] ? error : strerror(errno));
        synapse_file_result_destroy(&result);
        synapse_file_plan_destroy(&plan);
        return 1;
    }
    if (json) synapse_file_plan_print_json(&plan, "apply", &result);
    else synapse_file_plan_print_text(&plan, "apply", &result);
    synapse_file_result_destroy(&result);
    synapse_file_plan_destroy(&plan);
    return 0;
}

int main(int argc, char **argv) {
    if (argc == 2 && strcmp(argv[1], "--version") == 0) {
        printf("synapse-files %s\n", SYNAPSE_FILES_VERSION);
        return 0;
    }
    if (argc < 2 || strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0) {
        usage(argc < 2 ? stderr : stdout);
        return argc < 2 ? 2 : 0;
    }
    if (strcmp(argv[1], "plan") == 0) return command_mutation(argc, argv, 0);
    if (strcmp(argv[1], "apply") == 0) return command_mutation(argc, argv, 1);
    if (strcmp(argv[1], "search") == 0) return command_search(argc, argv);
    if (strcmp(argv[1], "occupation") == 0) return command_occupation(argc, argv);

    const char *command = argv[1], *path = ".", *format = "text";
    int hidden = 0, path_set = 0, limit_set = 0;
    size_t list_limit = LIST_DEFAULT_LIMIT;
    for (int index = 2; index < argc; index++) {
        if (strcmp(argv[index], "--format") == 0 && index + 1 < argc) format = argv[++index];
        else if (strcmp(argv[index], "--json") == 0) format = "json";
        else if (strcmp(argv[index], "--hidden") == 0) hidden = 1;
        else if (strcmp(argv[index], "--limit") == 0 && index + 1 < argc) {
            if (parse_list_limit(argv[++index], &list_limit) != 0) {
                fputs("synapse-files: limit must be between 1 and 4096\n", stderr);
                return 2;
            }
            limit_set = 1;
        }
        else if (!path_set) { path = argv[index]; path_set = 1; }
        else { usage(stderr); return 2; }
    }
    if (!valid_format(format)) { fputs("synapse-files: format must be text or json\n", stderr); return 2; }
    int json = strcmp(format, "json") == 0;
    if (strcmp(command, "tui") == 0 && !limit_set) return run_tui(path, hidden);
    if (strcmp(command, "list") == 0) return command_list(path, json, hidden, list_limit);
    if (strcmp(command, "places") == 0 && !path_set && !hidden && !limit_set) return command_places(json);
    if (strcmp(command, "preview") == 0 && path_set && !hidden && !limit_set) return command_preview(path, json);
    if (strcmp(command, "directory-summary") == 0 && path_set)
        return command_directory_summary(path, json, hidden, list_limit);
    if (strcmp(command, "open") == 0 && path_set && !hidden && !limit_set) return command_open(path, json);
    if (strcmp(command, "complete") == 0 && path_set && !hidden) {
        size_t completion_limit = limit_set ? list_limit : COMPLETION_DEFAULT_LIMIT;
        if (completion_limit > COMPLETION_MAX_LIMIT) {
            fputs("synapse-files: completion limit must be between 1 and 128\n", stderr);
            return 2;
        }
        return command_complete(path, json, completion_limit);
    }
    if (strcmp(command, "archive-list") == 0 && path_set) {
        char error[512] = "";
        if (synapse_archive_list(path, json, error, sizeof(error)) != 0) {
            fprintf(stderr, "synapse-files: %s\n", error[0] ? error : strerror(errno));
            return 1;
        }
        return 0;
    }
    if (strcmp(command, "trash-list") == 0 && !path_set) {
        char error[512] = "";
        if (synapse_file_trash_list(json, error, sizeof(error)) != 0) {
            fprintf(stderr, "synapse-files: %s\n", error[0] ? error : strerror(errno));
            return 1;
        }
        return 0;
    }
    usage(stderr);
    return 2;
}
