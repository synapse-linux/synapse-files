// SPDX-License-Identifier: MIT
#define _POSIX_C_SOURCE 200809L

#include "synapse_files_mounts.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static FILE *fixture(const char *text) {
    FILE *stream = tmpfile();
    assert(stream != NULL);
    assert(fwrite(text, 1, strlen(text), stream) == strlen(text));
    rewind(stream);
    return stream;
}

int main(void) {
    const char *input =
        "36 25 0:32 / / rw,relatime - ext4 /dev/root rw\n"
        "40 25 0:41 / /run/user/1001/gvfs/smb-share:server=nas,share=media rw - fuse.gvfsd-fuse gvfsd-fuse rw\n"
        "41 25 0:42 / /mnt/team\\040share rw,nosuid - cifs //nas/team rw\n"
        "42 25 0:43 / /mnt/projects rw - nfs4 server:/projects rw\n"
        "43 25 0:44 / /mnt/projects rw - nfs4 server:/projects rw\n"
        "44 25 0:45 / relative rw - cifs //bad/share rw\n"
        "45 25 0:46 / /mnt/cloud rw - fuse.rclone remote: rw\n";
    FILE *stream = fixture(input);
    synapse_network_share shares[SYNAPSE_NETWORK_SHARE_LIMIT];
    size_t count = 0;
    int truncated = 0;
    assert(synapse_files_parse_network_mounts(stream, shares,
                                               SYNAPSE_NETWORK_SHARE_LIMIT,
                                               &count, &truncated) == 0);
    fclose(stream);
    assert(count == 2);
    assert(truncated == 0);
    assert(strcmp(shares[0].path, "/mnt/projects") == 0);
    assert(strcmp(shares[0].label, "projects") == 0);
    assert(strcmp(shares[1].path, "/mnt/team share") == 0);
    assert(strcmp(shares[1].label, "team share") == 0);
    stream = fixture(
        "1 1 0:1 / /mnt/a rw - cifs //x/a rw\n"
        "2 1 0:2 / /mnt/b rw - cifs //x/b rw\n");
    count = 0;
    truncated = 0;
    assert(synapse_files_parse_network_mounts(stream, shares, 1,
                                               &count, &truncated) == 0);
    fclose(stream);
    assert(count == 1);
    assert(truncated == 1);

    stream = fixture("1 1 0:1 / /mnt/bad\\077name rw - cifs //x/bad rw\n");
    count = 0;
    truncated = 0;
    assert(synapse_files_parse_network_mounts(stream, shares,
                                               SYNAPSE_NETWORK_SHARE_LIMIT,
                                               &count, &truncated) == 0);
    fclose(stream);
    assert(count == 0);

    puts("network mount parser tests: PASS");
    return 0;
}
