/* Copyright (C) 2026 Interpretica Unipessoal Lda
 * SPDX-License-Identifier: Apache-2.0 */
/** @file
 * @brief rtrouted and rbus_open(): a /tmp/.rbus made by another user
 *
 * Every component marks itself alive with a file /tmp/.rbus/<pid>_<id>
 * that rbus_open() writes, and rtrouted makes /tmp/.rbus when it starts.
 * The test lets the local user make /tmp/.rbus first and put an entry at
 * the marker names of the next process IDs: nothing ("none"), links to a
 * root-owned file ("link"), or FIFOs ("fifo"). With "dirlink" the user
 * makes /tmp/.rbus a link to a directory of the user that holds such links.
 * Then it starts rtrouted and rbusTestProvider as root and checks that the
 * file is intact, the provider registers, /tmp/.rbus is a directory (not a
 * link) that the user does not own, and no entry of the user is left in
 * it.
 *
 * With "late_dirlink" rtrouted has made /tmp/.rbus, and then the user puts
 * a link to an empty directory of the user at its name, as on a host where
 * the broker runs elsewhere and no local rtrouted makes /tmp/.rbus. The
 * provider must not make its marker in the directory of the user.
 *
 * With "rootlink" root itself made /tmp/.rbus and left links that point
 * nowhere at the marker names (as an earlier, unsafe /tmp/.rbus that the
 * broker moved aside could not, but a crash or an old version can). The
 * provider must not create a file through such a link, and must still have
 * a marker of its own: without it a provider that restarts drops the
 * cached subscriptions of its consumers.
 *
 * Copyright (C) 2026 Interpretica Unipessoal Lda
 */
#define TE_TEST_NAME "broker/marker_dir"

#include "te_config.h"
#include <string.h>
#include "tapi_test.h"
#include "tapi_file.h"
#include "tapi_rpc_unistd.h"
#include "rbus_ts.h"

#define MARKER_DIR  "/tmp/.rbus"
#define CANARY      "/tmp/rbus-ts-canary"
#define CANARY_TEXT "root-owned file that no rbus component writes\n"
#define USER_DIR    "/tmp/rbus-ts-userdir"
#define NOWHERE     "/tmp/rbus-ts-nowhere"
/* process IDs the agents may take between the planting and the provider */
#define PLANT_COUNT 3000

int
main(int argc, char **argv)
{
    const char     *build;
    const char     *entry;
    rbus_ts_ctx     ctx = { .factory = NULL };
    rbus_ts_plant   plant;
    rbus_ts_stat    canary;
    rbus_ts_stat    dir;
    rbus_ts_stat    nowhere;
    rbus_ts_dir     scan;
    te_errno        start_rc;
    bool            prepared = false;
    bool            late;

    TEST_START;
    TEST_GET_STRING_PARAM(build);
    TEST_GET_STRING_PARAM(entry);
    late = strcmp(entry, "late_dirlink") == 0;

    CHECK_RC(rbus_ts_ctx_init(&ctx, build));

    TEST_STEP("As root, remove %s and write the root-owned file %s",
              MARKER_DIR, CANARY);
    CHECK_RC(rpc_rbus_rm_tree(ctx.iut, MARKER_DIR));
    prepared = true;
    CHECK_RC(tapi_file_create_ta(ctx.iut_ta, CANARY, "%s", CANARY_TEXT));

    if (strcmp(entry, "rootlink") == 0)
    {
        TEST_STEP("As root, make %s and put links to the missing %s at the "
                  "next %d marker names", MARKER_DIR, NOWHERE, PLANT_COUNT);
        RPC_AWAIT_ERROR(ctx.iut);
        rpc_unlink(ctx.iut, NOWHERE);
        CHECK_RC(rpc_rbus_plant(ctx.iut, MARKER_DIR, NOWHERE, PLANT_COUNT,
                                false, &plant));
    }
    else if (late)
    {
        TEST_STEP("As the local user, make the empty directory %s",
                  USER_DIR);
        CHECK_RC(rpc_rbus_rm_tree(ctx.iut, USER_DIR));
        CHECK_RC(rpc_rbus_plant(ctx.user, USER_DIR, CANARY, 0, false,
                                &plant));
    }
    else if (strcmp(entry, "dirlink") == 0)
    {
        TEST_STEP("As the local user, make %s with links at the next %d "
                  "marker names, and make %s a link to it", USER_DIR,
                  PLANT_COUNT, MARKER_DIR);
        CHECK_RC(rpc_rbus_rm_tree(ctx.iut, USER_DIR));
        CHECK_RC(rpc_rbus_plant(ctx.user, USER_DIR, CANARY, PLANT_COUNT,
                                false, &plant));
        rpc_symlink(ctx.user, USER_DIR, MARKER_DIR);
    }
    else
    {
        TEST_STEP("As the local user, make %s and put %s at the next %d "
                  "marker names", MARKER_DIR, entry, PLANT_COUNT);
        CHECK_RC(rpc_rbus_plant(ctx.user, MARKER_DIR, CANARY,
                                strcmp(entry, "none") == 0 ? 0 : PLANT_COUNT,
                                strcmp(entry, "fifo") == 0, &plant));
    }
    RING("%d entries from pid %d, directory uid %u", plant.planted,
         plant.first_pid, plant.dir_uid);

    TEST_STEP("Start rtrouted and rbusTestProvider (%s) as root", build);
    CHECK_RC(rbus_ts_broker_start(&ctx));
    if (late)
    {
        TEST_SUBSTEP("Replace %s with a link of the local user to %s",
                     MARKER_DIR, USER_DIR);
        CHECK_RC(rpc_rbus_rm_tree(ctx.iut, MARKER_DIR));
        rpc_symlink(ctx.user, USER_DIR, MARKER_DIR);
    }
    start_rc = rbus_ts_provider_start(&ctx, "rbusTestProvider",
                                      RBUS_TS_PARAM_BOOL);

    if (late)
    {
        rbus_ts_dir user_scan;

        TEST_STEP("Check that the provider made no file in %s", USER_DIR);
        CHECK_RC(rpc_rbus_dir_scan(ctx.iut, USER_DIR, plant.dir_uid,
                                   &user_scan));
        TEST_ARTIFACT("entries %s: provider %s, %s holds %d files, %d links",
                      entry, start_rc == 0 ? "registered" : "did not register",
                      USER_DIR, user_scan.regular, user_scan.links);
        if (start_rc != 0)
            TEST_VERDICT("the provider did not register when /tmp/.rbus is "
                         "a link");
        if (user_scan.regular > 0)
            TEST_VERDICT("a root rbus component made its marker in the "
                         "directory that a link at /tmp/.rbus points to");
        TEST_SUCCESS;
    }

    TEST_STEP("Check the file, the provider and the directory");
    CHECK_RC(rpc_rbus_path_stat(ctx.iut, CANARY, &canary));
    CHECK_RC(rpc_rbus_path_stat(ctx.iut, MARKER_DIR, &dir));
    CHECK_RC(rpc_rbus_path_stat(ctx.iut, NOWHERE, &nowhere));
    CHECK_RC(rpc_rbus_dir_scan(ctx.iut, MARKER_DIR, plant.dir_uid, &scan));
    TEST_ARTIFACT("entries %s: %s is %llu bytes (was %zu), provider %s, "
                  "%s is a %s of uid %u mode %o, it holds %d files, %d links, "
                  "%d FIFOs, %d entries of uid %u; %s %s", entry, CANARY,
                  (unsigned long long)canary.size, strlen(CANARY_TEXT),
                  start_rc == 0 ? "registered" : "did not register",
                  MARKER_DIR, scan.exists ? "directory" : "link or file",
                  dir.uid, dir.mode & 07777, scan.regular, scan.links,
                  scan.fifos, scan.of_uid, plant.dir_uid, NOWHERE,
                  nowhere.exists ? "exists" : "does not exist");
    if (!canary.exists || canary.size != strlen(CANARY_TEXT))
        TEST_VERDICT("a root rbus component truncated a file through a link "
                     "in a /tmp/.rbus that another user owns");
    if (start_rc != 0)
        TEST_VERDICT("a root rbus component hung on a FIFO in a /tmp/.rbus "
                     "that another user owns");
    if (nowhere.exists)
        TEST_VERDICT("a root rbus component created a file through a link "
                     "at its marker name");
    if (plant.dir_uid != 0)
    {
        if (!scan.exists)
            TEST_VERDICT("rtrouted kept a /tmp/.rbus that is a link of "
                         "another user");
        if (dir.uid == plant.dir_uid)
            TEST_VERDICT("rtrouted kept a /tmp/.rbus that another user owns");
        if (scan.of_uid > 0)
            TEST_VERDICT("rtrouted kept entries of another user in "
                         "/tmp/.rbus");
    }
    else if (scan.regular == 0)
    {
        TEST_VERDICT("a root rbus component has no marker of its own when a "
                     "link is at its marker name");
    }
    TEST_SUCCESS;

cleanup:
    rbus_ts_ctx_fini(&ctx);
    if (prepared)
    {
        /* the next broker makes a fresh /tmp/.rbus as root */
        CLEANUP_CHECK_RC(rpc_rbus_rm_tree(ctx.iut, MARKER_DIR));
        /* where the broker moved an unsafe /tmp/.rbus */
        CLEANUP_CHECK_RC(rpc_rbus_rm_prefix(ctx.iut, "/tmp", ".rbus.old.",
                                            NULL));
        CLEANUP_CHECK_RC(rpc_rbus_rm_tree(ctx.iut, USER_DIR));
        RPC_AWAIT_ERROR(ctx.iut);
        rpc_unlink(ctx.iut, CANARY);
        RPC_AWAIT_ERROR(ctx.iut);
        rpc_unlink(ctx.iut, NOWHERE);
    }
    TEST_END;
}
