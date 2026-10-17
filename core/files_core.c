/* SPDX-License-Identifier: MIT */
#define _POSIX_C_SOURCE 200809L

#include <synapse/core.h>

#include "files_core.h"
#include "synapse_files_ops.h"
#include "synapse_files_archive.h"
#include "synapse_files_mounts.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <limits.h>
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

void directory_clear(directory_model *model) {
    for (size_t i = 0; i < model->count; i++) free(model->items[i].name);
    free(model->items);
    memset(model, 0, sizeof(*model));
}

int directory_push(directory_model *model, const char *name, const char *path, const struct stat *info) {
    if (model->count == model->capacity) {
        size_t next = model->capacity ? model->capacity * 2 : 128;
        if (next > SIZE_MAX / sizeof(*model->items)) {
            errno = ENOMEM;
            return -1;
        }
        file_entry *grown = realloc(model->items, next * sizeof(*model->items));
        if (!grown) return -1;
        model->items = grown;
        model->capacity = next;
    }
    file_entry *entry = &model->items[model->count];
    memset(entry, 0, sizeof(*entry));
    entry->name = strdup(name);
    if (!entry->name) return -1;
    int written = snprintf(entry->path, sizeof(entry->path), "%s", path);
    if (written < 0 || (size_t)written >= sizeof(entry->path)) {
        free(entry->name);
        errno = ENAMETOOLONG;
        return -1;
    }
    entry->info = *info;
    model->count++;
    return 0;
}

int compare_entries(const void *left, const void *right) {
    const file_entry *a = left;
    const file_entry *b = right;
    int a_directory = S_ISDIR(a->info.st_mode);
    int b_directory = S_ISDIR(b->info.st_mode);
    if (a_directory != b_directory) return b_directory - a_directory;
    return synapse_ascii_casecmp(a->name, b->name);
}

int contains_case(const char *text, const char *needle) {
    return !needle[0] || synapse_fuzzy_score(needle, text) > 0;
}

int load_directory(directory_model *model, const char *path, const char *filter,
                          int show_hidden, size_t max_items, int *truncated) {
    DIR *stream = opendir(path);
    if (!stream) return -1;
    directory_model next = {0};
    int was_truncated = 0;
    size_t candidates = 0;
    struct dirent *dir_entry;
    while ((dir_entry = readdir(stream))) {
        if (strcmp(dir_entry->d_name, ".") == 0 || strcmp(dir_entry->d_name, "..") == 0) continue;
        if (!show_hidden && dir_entry->d_name[0] == '.') continue;
        if (filter && *filter && !contains_case(dir_entry->d_name, filter)) continue;
        if (candidates >= max_items) {
            was_truncated = 1;
            break;
        }
        candidates++;

        char full_path[SYNAPSE_PATH_MAX];
        int written = snprintf(full_path, sizeof(full_path), "%s%s%s", path,
                               strcmp(path, "/") == 0 ? "" : "/", dir_entry->d_name);
        if (written < 0 || (size_t)written >= sizeof(full_path)) continue;
        struct stat info;
        if (lstat(full_path, &info) != 0) continue;
        if (directory_push(&next, dir_entry->d_name, full_path, &info) != 0) {
            directory_clear(&next);
            closedir(stream);
            return -1;
        }
    }
    closedir(stream);
    if (next.count > 1) qsort(next.items, next.count, sizeof(*next.items), compare_entries);
    directory_clear(model);
    *model = next;
    if (truncated) *truncated = was_truncated;
    return 0;
}

const char *file_kind(mode_t mode) {
    if (S_ISDIR(mode)) return "directory";
    if (S_ISREG(mode)) return "file";
    if (S_ISLNK(mode)) return "symlink";
    if (S_ISCHR(mode)) return "character-device";
    if (S_ISBLK(mode)) return "block-device";
    if (S_ISFIFO(mode)) return "fifo";
    if (S_ISSOCK(mode)) return "socket";
    return "other";
}

void human_size(off_t size, char *buffer, size_t capacity) {
    static const char *units[] = {"B", "KiB", "MiB", "GiB", "TiB"};
    double value = size < 0 ? 0 : (double)size;
    size_t unit = 0;
    while (value >= 1024.0 && unit + 1 < sizeof(units) / sizeof(units[0])) {
        value /= 1024.0;
        unit++;
    }
    if (unit == 0) snprintf(buffer, capacity, "%.0f %s", value, units[unit]);
    else snprintf(buffer, capacity, "%.1f %s", value, units[unit]);
}

int compare_completion_names(const void *left, const void *right) {
    const char *const *a = left;
    const char *const *b = right;
    return strcmp(*a, *b);
}

int looks_binary(const unsigned char *data, size_t size) {
    size_t suspicious = 0;
    size_t sample = size > 4096 ? 4096 : size;
    for (size_t i = 0; i < sample; i++) {
        if (data[i] == 0) return 1;
        if (data[i] < 0x09 || (data[i] > 0x0d && data[i] < 0x20)) suspicious++;
    }
    return sample && suspicious > sample / 20;
}

void permission_text(mode_t mode, char output[10]) {
    static const mode_t bits[] = {S_IRUSR, S_IWUSR, S_IXUSR, S_IRGRP, S_IWGRP, S_IXGRP, S_IROTH, S_IWOTH, S_IXOTH};
    static const char letters[] = "rwxrwxrwx";
    for (size_t i = 0; i < 9; i++) output[i] = mode & bits[i] ? letters[i] : '-';
    output[9] = '\0';
}

int spawn_detached(char *const arguments[]) {
    int status_pipe[2];
    if (pipe(status_pipe) != 0) return -1;
    (void)fcntl(status_pipe[1], F_SETFD, FD_CLOEXEC);
    pid_t child = fork();
    if (child < 0) { close(status_pipe[0]); close(status_pipe[1]); return -1; }
    if (child == 0) {
        close(status_pipe[0]);
        pid_t grandchild = fork();
        if (grandchild < 0) { int saved = errno; ssize_t reported = write(status_pipe[1], &saved, sizeof(saved)); (void)reported; _exit(127); }
        if (grandchild > 0) _exit(0);
        (void)setsid();
        int null_fd = open("/dev/null", O_RDWR | O_CLOEXEC);
        if (null_fd >= 0) {
            (void)dup2(null_fd, STDIN_FILENO);
            (void)dup2(null_fd, STDOUT_FILENO);
            (void)dup2(null_fd, STDERR_FILENO);
            if (null_fd > STDERR_FILENO) close(null_fd);
        }
        execvp(arguments[0], arguments);
        int saved = errno;
        ssize_t reported = write(status_pipe[1], &saved, sizeof(saved));
        (void)reported;
        _exit(127);
    }
    close(status_pipe[1]);
    int wait_status;
    while (waitpid(child, &wait_status, 0) < 0 && errno == EINTR) {}
    int saved = 0;
    ssize_t amount;
    do { amount = read(status_pipe[0], &saved, sizeof(saved)); } while (amount < 0 && errno == EINTR);
    close(status_pipe[0]);
    if (amount > 0) { errno = saved; return -1; }
    return 0;
}

int spawn_wait_bounded(char *const arguments[], unsigned timeout_ms) {
    pid_t child = fork();
    if (child < 0) return -1;
    if (child == 0) {
        (void)setpgid(0, 0);
        int null_fd = open("/dev/null", O_RDWR | O_CLOEXEC);
        if (null_fd >= 0) {
            (void)dup2(null_fd, STDIN_FILENO);
            (void)dup2(null_fd, STDOUT_FILENO);
            (void)dup2(null_fd, STDERR_FILENO);
            if (null_fd > STDERR_FILENO) close(null_fd);
        }
        execvp(arguments[0], arguments);
        _exit(127);
    }
    (void)setpgid(child, child);
    unsigned elapsed = 0;
    int status = 0;
    while (elapsed < timeout_ms) {
        pid_t result = waitpid(child, &status, WNOHANG);
        if (result == child) return WIFEXITED(status) ? WEXITSTATUS(status) : 128;
        if (result < 0 && errno != EINTR) return -1;
        struct timespec delay = {.tv_sec = 0, .tv_nsec = 50 * 1000 * 1000};
        while (nanosleep(&delay, &delay) != 0 && errno == EINTR) {}
        elapsed += 50;
    }
    (void)kill(-child, SIGTERM);
    struct timespec grace = {.tv_sec = 0, .tv_nsec = 100 * 1000 * 1000};
    while (nanosleep(&grace, &grace) != 0 && errno == EINTR) {}
    if (waitpid(child, &status, WNOHANG) == 0) (void)kill(-child, SIGKILL);
    while (waitpid(child, &status, 0) < 0 && errno == EINTR) {}
    errno = ETIMEDOUT;
    return -1;
}

int regular_file_is_text(const char *path) {
    size_t size = 0;
    char *content = synapse_read_file(path, 4096, &size);
    if (!content) return 0;
    int text = !looks_binary((const unsigned char *)content, size);
    free(content);
    return text;
}

const char *document_format_for_name(const char *name) {
    const char *dot = strrchr(name, '.');
    if (!dot) return NULL;
    if (synapse_ascii_casecmp(dot, ".md") == 0
        || synapse_ascii_casecmp(dot, ".markdown") == 0
        || synapse_ascii_casecmp(dot, ".mdown") == 0) return "markdown";
    if (synapse_ascii_casecmp(dot, ".adoc") == 0
        || synapse_ascii_casecmp(dot, ".asciidoc") == 0) return "asciidoc";
    if (synapse_ascii_casecmp(dot, ".rst") == 0
        || synapse_ascii_casecmp(dot, ".rest") == 0) return "rst";
    return NULL;
}

int name_is_synchart(const char *name) {
    const char *dot = strrchr(name, '.');
    return dot && synapse_ascii_casecmp(dot, ".synchart") == 0;
}

int resolve_path_executable(const char *name, char *resolved, size_t resolved_size) {
    const char *path = getenv("PATH");
    if (!path || strlen(path) > 16384) {
        errno = ENOENT;
        return -1;
    }
    const char *cursor = path;
    while (1) {
        const char *separator = strchr(cursor, ':');
        size_t directory_size = separator ? (size_t)(separator - cursor) : strlen(cursor);
        if (directory_size > 0 && cursor[0] == '/' && directory_size < SYNAPSE_PATH_MAX / 2) {
            char candidate[SYNAPSE_PATH_MAX];
            int written = snprintf(candidate, sizeof(candidate), "%.*s/%s",
                                   (int)directory_size, cursor, name);
            if (written > 0 && (size_t)written < sizeof(candidate)) {
                char canonical[SYNAPSE_PATH_MAX];
                struct stat status;
                if (realpath(candidate, canonical) && lstat(canonical, &status) == 0
                    && S_ISREG(status.st_mode) && access(canonical, X_OK) == 0) {
                    size_t length = strlen(canonical);
                    if (length >= resolved_size) {
                        errno = ENAMETOOLONG;
                        return -1;
                    }
                    memcpy(resolved, canonical, length + 1);
                    return 0;
                }
            }
        }
        if (!separator) break;
        cursor = separator + 1;
    }
    errno = ENOENT;
    return -1;
}

int open_external(file_entry *entry, char *message, size_t message_size,
                         const char **message_id) {
    struct stat target = entry->info;
    if (S_ISLNK(target.st_mode) && stat(entry->path, &target) != 0) {
        snprintf(message, message_size, "Invalid symbolic link");
        if (message_id) *message_id = "synapse.files.open.broken-link";
        return -1;
    }
    if (S_ISREG(target.st_mode)) {
        const char *document_format = document_format_for_name(entry->name);
        if (document_format) {
            char provider[SYNAPSE_PATH_MAX], terminal[SYNAPSE_PATH_MAX];
            if (resolve_path_executable("synapse-doc", provider, sizeof(provider)) != 0
                || resolve_path_executable("foot", terminal, sizeof(terminal)) != 0) {
                snprintf(message, message_size, "Document viewer unavailable");
                if (message_id) *message_id = "synapse.files.open.document-unavailable";
                return -1;
            }
            char *arguments[] = {terminal, "--title=Synapse Doc", provider, "tui",
                                 entry->path, "--input", (char *)document_format, NULL};
            if (spawn_detached(arguments) == 0) {
                snprintf(message, message_size, "Opened in Synapse Doc");
                if (message_id) *message_id = "synapse.files.open.document";
                return 0;
            }
            snprintf(message, message_size, "Document viewer unavailable");
            if (message_id) *message_id = "synapse.files.open.document-unavailable";
            return -1;
        }
        if (name_is_synchart(entry->name)) {
            char provider[SYNAPSE_PATH_MAX], terminal[SYNAPSE_PATH_MAX];
            if (resolve_path_executable("synapse-chart", provider, sizeof(provider)) != 0
                || resolve_path_executable("foot", terminal, sizeof(terminal)) != 0) {
                snprintf(message, message_size, "Chart viewer unavailable");
                if (message_id) *message_id = "synapse.files.open.chart-unavailable";
                return -1;
            }
            char *arguments[] = {terminal, "--title=Synapse Chart", provider,
                                 "tui", entry->path, NULL};
            if (spawn_detached(arguments) == 0) {
                snprintf(message, message_size, "Opened in Synapse Chart");
                if (message_id) *message_id = "synapse.files.open.chart";
                return 0;
            }
            snprintf(message, message_size, "Chart viewer unavailable");
            if (message_id) *message_id = "synapse.files.open.chart-unavailable";
            return -1;
        }
    }
    const char *semantic = synapse_file_semantic_icon(entry->name, target.st_mode);
    int visual_media = strcmp(semantic, "image-x-generic") == 0
        || strcmp(semantic, "video-x-generic") == 0 || strcmp(semantic, "audio-x-generic") == 0;
    if (S_ISREG(target.st_mode) && !visual_media && regular_file_is_text(entry->path)) {
        char *arguments[] = {"foot", "--title=Synapse Editor", "nano", "--", entry->path, NULL};
        if (spawn_detached(arguments) == 0) {
            snprintf(message, message_size, "Opened in Nano");
            if (message_id) *message_id = "synapse.files.open.editor";
            return 0;
        }
        snprintf(message, message_size, "Editor unavailable: %s", strerror(errno));
        if (message_id) *message_id = "synapse.files.open.editor-unavailable";
        return -1;
    }
    char *arguments[] = {"xdg-open", entry->path, NULL};
    int result = spawn_wait_bounded(arguments, 3000);
    if (result == 0) {
        snprintf(message, message_size, "Open requested");
        if (message_id) *message_id = "synapse.files.open.requested";
        return 0;
    }
    snprintf(message, message_size, result < 0 && errno == ETIMEDOUT
             ? "Open timed out" : "No associated application");
    if (message_id) *message_id = result < 0 && errno == ETIMEDOUT
        ? "synapse.files.open.timeout" : "synapse.files.open.unassociated";
    return -1;
}
