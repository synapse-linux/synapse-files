/* SPDX-License-Identifier: GPL-3.0-or-later */
#define _POSIX_C_SOURCE 200809L

#include <synapse/core.h>

#include "files_core.h"
#include "synapse_files_ops.h"
#include "synapse_files_archive.h"
#include "tui.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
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

#define PREVIEW_LIMIT (64U * 1024U)

static void print_entry_json(const file_entry *entry) {
    char size[64];
    human_size(entry->info.st_size, size, sizeof(size));
    fputs("{\"name\":", stdout); synapse_json_string(stdout, entry->name);
    fputs(",\"path\":", stdout); synapse_json_string(stdout, entry->path);
    fputs(",\"kind\":", stdout); synapse_json_string(stdout, file_kind(entry->info.st_mode));
    fputs(",\"icon\":", stdout); synapse_json_string(stdout, synapse_file_semantic_icon(entry->name, entry->info.st_mode));
    fputs(",\"size\":", stdout); synapse_json_string(stdout, size);
    struct stat target;
    int navigable = S_ISDIR(entry->info.st_mode)
        || (S_ISLNK(entry->info.st_mode) && stat(entry->path, &target) == 0 && S_ISDIR(target.st_mode));
    fprintf(stdout, ",\"sizeBytes\":%lld,\"modifiedEpoch\":%lld,\"navigable\":%s}",
            (long long)entry->info.st_size, (long long)entry->info.st_mtime,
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
                                 int json, int *first) {
    int available = directory_available(path);
    if (json) {
        if (!*first) fputc(',', stdout);
        *first = 0;
        fputs("{\"id\":", stdout); synapse_json_string(stdout, id);
        fputs(",\"path\":", stdout); synapse_json_string(stdout, path);
        fputs(",\"icon\":", stdout); synapse_json_string(stdout, icon);
        fprintf(stdout, ",\"available\":%s}", available ? "true" : "false");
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

    int first = 1;
    if (json) fputs("{\"schema\":\"synapse.files.places/v1\",\"items\":[", stdout);
    if (home) {
        print_place_contract("home", home, "user-home", json, &first);
        print_place_contract("desktop", desktop, "user-desktop", json, &first);
        print_place_contract("documents", documents, "folder-documents", json, &first);
        print_place_contract("downloads", downloads, "folder-download", json, &first);
        print_place_contract("pictures", pictures, "folder-pictures", json, &first);
    }
    print_place_contract("root", "/", "drive-harddisk", json, &first);
    if (home) print_place_contract("trash", trash, "user-trash", json, &first);
    print_place_contract("temporary", "/tmp", "folder", json, &first);
    if (json) fputs("]}\n", stdout);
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
          "  synapse-files open PATH [--format text|json]\n"
          "  synapse-files archive-list PATH [--format text|json]\n"
          "  synapse-files trash-list [--format text|json]\n"
          "  synapse-files plan ACTION PATH... [--to DEST] [--format text|json]\n"
          "  synapse-files apply ACTION PATH... [--to DEST] --confirm TOKEN [--format text|json]\n"
          "\nActions: mkdir touch rename copy move trash restore delete extract archive\n", out);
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

static int command_mutation(int argc, char **argv, int apply) {
    if (argc < 4) { usage(stderr); return 2; }
    const char *action = argv[2], *destination = NULL, *confirmation = NULL, *format = "text";
    const char *operands[SYNAPSE_FILES_MAX_OPERANDS];
    size_t operand_count = 0;
    for (int index = 3; index < argc; index++) {
        if (strcmp(argv[index], "--to") == 0 && index + 1 < argc) destination = argv[++index];
        else if (strcmp(argv[index], "--confirm") == 0 && index + 1 < argc) confirmation = argv[++index];
        else if (strcmp(argv[index], "--format") == 0 && index + 1 < argc) format = argv[++index];
        else if (strcmp(argv[index], "--json") == 0) format = "json";
        else if (argv[index][0] == '-' && strcmp(argv[index], "-") != 0) { usage(stderr); return 2; }
        else if (operand_count < SYNAPSE_FILES_MAX_OPERANDS) operands[operand_count++] = argv[index];
        else { fputs("synapse-files: too many operands\n", stderr); return 2; }
    }
    if (!valid_format(format)) { fputs("synapse-files: format must be text or json\n", stderr); return 2; }
    char error[512] = "";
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
    if (strcmp(command, "open") == 0 && path_set && !hidden && !limit_set) return command_open(path, json);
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
