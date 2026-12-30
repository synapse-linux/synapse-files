// SPDX-License-Identifier: MIT
#define _GNU_SOURCE

#include "synapse_files_batch_rename.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "batch rename test failed at %s:%d: %s\n", __FILE__, __LINE__,         \
                    #condition);                                                                   \
            return -1;                                                                             \
        }                                                                                          \
    } while (0)

static int write_file(const char *path, const char *content) {
    int descriptor = open(path, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (descriptor < 0)
        return -1;
    size_t length = strlen(content);
    ssize_t written = write(descriptor, content, length);
    int status = written == (ssize_t)length ? 0 : -1;
    if (close(descriptor) != 0)
        status = -1;
    if (status != 0)
        unlink(path);
    return status;
}

static int exists(const char *path) {
    struct stat info;
    return lstat(path, &info) == 0;
}

static int path_join(char output[SYNAPSE_PATH_MAX], const char *parent, const char *leaf) {
    int written = snprintf(output, SYNAPSE_PATH_MAX, "%s/%s", parent, leaf);
    return written >= 0 && written < SYNAPSE_PATH_MAX ? 0 : -1;
}

static int test_prefix_and_revision(const char *root) {
    char alpha[SYNAPSE_PATH_MAX], beta[SYNAPSE_PATH_MAX];
    CHECK(path_join(alpha, root, "alpha.txt") == 0);
    CHECK(path_join(beta, root, "beta.txt") == 0);
    CHECK(write_file(alpha, "a") == 0);
    CHECK(write_file(beta, "b") == 0);
    const char *sources[] = {beta, alpha};
    synapse_batch_rename_plan plan;
    char error[256] = "";
    CHECK(synapse_batch_rename_plan_build(sources, 2, "prefix", "new-", NULL, NULL, &plan, error,
                                          sizeof(error)) == 0);
    CHECK(plan.row_count == 2);
    CHECK(strcmp(plan.rows[0].source_name, "alpha.txt") == 0);
    CHECK(strcmp(plan.rows[0].destination_name, "new-alpha.txt") == 0);
    CHECK(strcmp(plan.rows[1].destination_name, "new-beta.txt") == 0);
    CHECK(strlen(plan.revision) == 16);
    CHECK(strncmp(plan.confirmation, "batch-rename:2:", 15) == 0);
    synapse_batch_rename_result result;
    CHECK(synapse_batch_rename_plan_apply(&plan, &result, error, sizeof(error)) == 0);
    CHECK(result.applied_count == 2 && result.rollback_performed == 0);
    CHECK(!exists(alpha) && !exists(beta));
    CHECK(exists(plan.rows[0].destination) && exists(plan.rows[1].destination));
    CHECK(unlink(plan.rows[0].destination) == 0);
    CHECK(unlink(plan.rows[1].destination) == 0);
    synapse_batch_rename_plan_destroy(&plan);
    return 0;
}

static int test_rules_and_collisions(const char *root) {
    char archive[SYNAPSE_PATH_MAX], target[SYNAPSE_PATH_MAX];
    CHECK(path_join(archive, root, "archive.tar.gz") == 0);
    CHECK(path_join(target, root, "archive.tar-old.gz") == 0);
    CHECK(write_file(archive, "value") == 0);
    const char *sources[] = {archive};
    synapse_batch_rename_plan plan;
    char error[256] = "";
    CHECK(synapse_batch_rename_plan_build(sources, 1, "suffix", "-old", NULL, NULL, &plan, error,
                                          sizeof(error)) == 0);
    CHECK(strcmp(plan.rows[0].destination_name, "archive.tar-old.gz") == 0);
    synapse_batch_rename_plan_destroy(&plan);
    CHECK(write_file(target, "collision") == 0);
    CHECK(synapse_batch_rename_plan_build(sources, 1, "suffix", "-old", NULL, NULL, &plan, error,
                                          sizeof(error)) != 0);
    CHECK(errno == EEXIST);
    CHECK(unlink(target) == 0);

    CHECK(synapse_batch_rename_plan_build(sources, 1, "replace", NULL, "archive", "bundle", &plan,
                                          error, sizeof(error)) == 0);
    CHECK(strcmp(plan.rows[0].destination_name, "bundle.tar.gz") == 0);
    synapse_batch_rename_plan_destroy(&plan);
    CHECK(synapse_batch_rename_plan_build(sources, 1, "replace", NULL, "missing", "value", &plan,
                                          error, sizeof(error)) != 0);
    CHECK(unlink(archive) == 0);
    return 0;
}

static int test_stale_revision(const char *root) {
    char source[SYNAPSE_PATH_MAX];
    CHECK(path_join(source, root, "stale.txt") == 0);
    CHECK(write_file(source, "before") == 0);
    const char *sources[] = {source};
    synapse_batch_rename_plan plan;
    char error[256] = "";
    CHECK(synapse_batch_rename_plan_build(sources, 1, "prefix", "new-", NULL, NULL, &plan, error,
                                          sizeof(error)) == 0);
    int descriptor = open(source, O_WRONLY | O_APPEND | O_CLOEXEC);
    CHECK(descriptor >= 0);
    CHECK(write(descriptor, "after", 5) == 5);
    CHECK(close(descriptor) == 0);
    synapse_batch_rename_result result;
    CHECK(synapse_batch_rename_plan_apply(&plan, &result, error, sizeof(error)) != 0);
    CHECK(result.applied_count == 0 && result.rollback_performed == 0);
    CHECK(exists(source) && !exists(plan.rows[0].destination));
    CHECK(unlink(source) == 0);
    synapse_batch_rename_plan_destroy(&plan);
    return 0;
}

static int test_rollback(const char *root) {
    char first[SYNAPSE_PATH_MAX], second[SYNAPSE_PATH_MAX];
    CHECK(path_join(first, root, "first.txt") == 0);
    CHECK(path_join(second, root, "second.txt") == 0);
    CHECK(write_file(first, "first") == 0);
    CHECK(write_file(second, "second") == 0);
    const char *sources[] = {first, second};
    synapse_batch_rename_plan plan;
    char error[256] = "";
    CHECK(synapse_batch_rename_plan_build(sources, 2, "prefix", "renamed-", NULL, NULL, &plan,
                                          error, sizeof(error)) == 0);
    CHECK(write_file(plan.rows[1].destination, "race") == 0);
    synapse_batch_rename_result result;
    CHECK(synapse_batch_rename_plan_apply(&plan, &result, error, sizeof(error)) != 0);
    CHECK(result.applied_count == 0 && result.rollback_performed == 1);
    CHECK(exists(first) && exists(second));
    CHECK(!exists(plan.rows[0].destination));
    CHECK(exists(plan.rows[1].destination));
    CHECK(unlink(plan.rows[1].destination) == 0);
    CHECK(unlink(first) == 0);
    CHECK(unlink(second) == 0);
    synapse_batch_rename_plan_destroy(&plan);
    return 0;
}

static int test_hard_links_are_rejected(const char *root) {
    char first[SYNAPSE_PATH_MAX], second[SYNAPSE_PATH_MAX];
    CHECK(path_join(first, root, "hard-first") == 0);
    CHECK(path_join(second, root, "hard-second") == 0);
    CHECK(write_file(first, "hard") == 0);
    CHECK(link(first, second) == 0);
    const char *sources[] = {first, second};
    synapse_batch_rename_plan plan;
    char error[256] = "";
    CHECK(synapse_batch_rename_plan_build(sources, 2, "prefix", "new-", NULL, NULL, &plan, error,
                                          sizeof(error)) != 0);
    CHECK(errno == EMLINK);
    CHECK(unlink(first) == 0);
    CHECK(unlink(second) == 0);
    return 0;
}

static int test_symlink_and_invalid_name(const char *root) {
    char link_path[SYNAPSE_PATH_MAX], invalid_path[SYNAPSE_PATH_MAX];
    CHECK(path_join(link_path, root, "link") == 0);
    CHECK(symlink("missing-target", link_path) == 0);
    const char *sources[] = {link_path};
    synapse_batch_rename_plan plan;
    char error[256] = "";
    CHECK(synapse_batch_rename_plan_build(sources, 1, "prefix", "new-", NULL, NULL, &plan, error,
                                          sizeof(error)) == 0);
    synapse_batch_rename_result result;
    CHECK(synapse_batch_rename_plan_apply(&plan, &result, error, sizeof(error)) == 0);
    char target[64];
    ssize_t length = readlink(plan.rows[0].destination, target, sizeof(target) - 1);
    CHECK(length == 14);
    target[length] = '\0';
    CHECK(strcmp(target, "missing-target") == 0);
    CHECK(unlink(plan.rows[0].destination) == 0);
    synapse_batch_rename_plan_destroy(&plan);

    CHECK(path_join(invalid_path, root, "line\nbreak") == 0);
    CHECK(write_file(invalid_path, "invalid") == 0);
    const char *invalid_sources[] = {invalid_path};
    CHECK(synapse_batch_rename_plan_build(invalid_sources, 1, "prefix", "new-", NULL, NULL, &plan,
                                          error, sizeof(error)) != 0);
    CHECK(unlink(invalid_path) == 0);

    char invalid_parent[SYNAPSE_PATH_MAX], nested_source[SYNAPSE_PATH_MAX];
    CHECK(path_join(invalid_parent, root, "parent\nbreak") == 0);
    CHECK(mkdir(invalid_parent, 0700) == 0);
    CHECK(path_join(nested_source, invalid_parent, "valid.txt") == 0);
    CHECK(write_file(nested_source, "invalid parent") == 0);
    const char *nested_sources[] = {nested_source};
    CHECK(synapse_batch_rename_plan_build(nested_sources, 1, "prefix", "new-", NULL, NULL, &plan,
                                          error, sizeof(error)) != 0);
    CHECK(unlink(nested_source) == 0);
    CHECK(rmdir(invalid_parent) == 0);
    return 0;
}

int main(void) {
    char template[4096];
    const char *tmpdir = getenv("TMPDIR");
    if (!tmpdir || !tmpdir[0])
        tmpdir = "/tmp";
    if (snprintf(template, sizeof(template), "%s/synapse-batch-rename-test.XXXXXX", tmpdir) >= (int)sizeof(template))
        return 1;
    char *root = mkdtemp(template);
    if (!root) {
        perror("mkdtemp");
        return 1;
    }
    int status = test_prefix_and_revision(root) != 0 || test_rules_and_collisions(root) != 0 ||
                 test_stale_revision(root) != 0 || test_rollback(root) != 0 ||
                 test_hard_links_are_rejected(root) != 0 ||
                 test_symlink_and_invalid_name(root) != 0;
    if (rmdir(root) != 0)
        status = 1;
    if (status)
        return 1;
    puts("synapse-files batch rename tests: PASS");
    return 0;
}
