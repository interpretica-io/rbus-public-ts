/* Copyright (C) 2026 Interpretica Unipessoal Lda
 * SPDX-License-Identifier: Apache-2.0 */
/** @file
 * @brief rtrouted and rbus_open(): a /tmp/.rbus made by another user
 *
 * Every component marks itself alive with a file /tmp/.rbus/<pid>_<id>
 * that rbus_open() writes, and rtrouted makes /tmp/.rbus when it starts.
 * The test lets the local user make /tmp/.rbus first and put an entry at
 * the marker names of the next process IDs: nothing, links to a root-owned
 * file, or FIFOs. Then it starts rtrouted and rbusTestProvider as root and
 * checks that the file is intact, the provider registers, and the
 * directory no longer belongs to the user.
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
    te_errno        start_rc;
    bool            prepared = false;

    TEST_START;
    TEST_GET_STRING_PARAM(build);
    TEST_GET_STRING_PARAM(entry);

    CHECK_RC(rbus_ts_ctx_init(&ctx, build));

    TEST_STEP("As root, remove %s and write the root-owned file %s",
              MARKER_DIR, CANARY);
    CHECK_RC(rpc_rbus_rm_tree(ctx.iut, MARKER_DIR));
    prepared = true;
    CHECK_RC(tapi_file_create_ta(ctx.iut_ta, CANARY, "%s", CANARY_TEXT));

    TEST_STEP("As the local user, make %s and put %s at the next %d "
              "marker names", MARKER_DIR, entry, PLANT_COUNT);
    if (strcmp(entry, "none") == 0)
        CHECK_RC(rpc_rbus_plant(ctx.user, MARKER_DIR, CANARY, 0, false,
                                &plant));
    else
        CHECK_RC(rpc_rbus_plant(ctx.user, MARKER_DIR, CANARY, PLANT_COUNT,
                                strcmp(entry, "fifo") == 0, &plant));
    RING("%d entries from pid %d, directory uid %u", plant.planted,
         plant.first_pid, plant.dir_uid);

    TEST_STEP("Start rtrouted and rbusTestProvider (%s) as root", build);
    CHECK_RC(rbus_ts_broker_start(&ctx));
    start_rc = rbus_ts_provider_start(&ctx, "rbusTestProvider",
                                      RBUS_TS_PARAM_BOOL);

    TEST_STEP("Check the file, the provider and the directory");
    CHECK_RC(rpc_rbus_path_stat(ctx.iut, CANARY, &canary));
    CHECK_RC(rpc_rbus_path_stat(ctx.iut, MARKER_DIR, &dir));
    TEST_ARTIFACT("entries %s: %s is %llu bytes (was %zu), provider %s, "
                  "%s owned by uid %u mode %o", entry, CANARY,
                  (unsigned long long)canary.size, strlen(CANARY_TEXT),
                  start_rc == 0 ? "registered" : "did not register",
                  MARKER_DIR, dir.uid, dir.mode & 07777);
    if (!canary.exists || canary.size != strlen(CANARY_TEXT))
        TEST_VERDICT("a root rbus component truncated a file through a link "
                     "in a /tmp/.rbus that another user owns");
    if (start_rc != 0)
        TEST_VERDICT("a root rbus component hung on a FIFO in a /tmp/.rbus "
                     "that another user owns");
    if (dir.uid == plant.dir_uid && plant.dir_uid != 0)
        TEST_VERDICT("rtrouted kept a /tmp/.rbus that another user owns");
    TEST_SUCCESS;

cleanup:
    rbus_ts_ctx_fini(&ctx);
    if (prepared)
    {
        /* the next broker makes a fresh /tmp/.rbus as root */
        CLEANUP_CHECK_RC(rpc_rbus_rm_tree(ctx.iut, MARKER_DIR));
        RPC_AWAIT_ERROR(ctx.iut);
        rpc_unlink(ctx.iut, CANARY);
    }
    TEST_END;
}
