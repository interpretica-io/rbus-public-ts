/** @file
 * @brief rbus-ts suite prologue
 *
 * Check the agent topology: the IUT role (runs the bus as root) and the
 * USER role (an ordinary local account) resolve to running agents, and the
 * USER agent really is not root. Log the topology.
 *
 * Copyright (C) 2026 Interpretica Unipessoal Lda
 */
#define TE_TEST_NAME "prologue"

#include "te_config.h"
#include <stdlib.h>
#include <string.h>
#include "tapi_test.h"
#include "tapi_rpc_unistd.h"
#include "rbus_ts.h"

int
main(int argc, char **argv)
{
    rbus_ts_ctx ctx = { .factory = NULL };
    tarpc_uid_t iut_uid;
    tarpc_uid_t user_uid;

    TEST_START;
    TEST_STEP("Resolve the agents by role");
    CHECK_RC(rbus_ts_ctx_init(&ctx, "vuln"));

    TEST_STEP("Check who each agent runs as");
    iut_uid = rpc_geteuid(ctx.iut);
    user_uid = rpc_geteuid(ctx.user);
    TEST_ARTIFACT("topology: IUT -> %s (euid %u, runs rtrouted and the "
                  "providers); USER -> %s (euid %u, the local attacker); "
                  "both local; builds under %s",
                  ctx.iut_ta, (unsigned)iut_uid, ctx.user_ta,
                  (unsigned)user_uid, ctx.prefix);
    if (iut_uid != 0)
        TEST_FAIL("the IUT agent must run as root, as rbus.service does");
    if (user_uid == 0)
        TEST_FAIL("the USER agent runs as root: the local-attacker tests "
                  "would prove nothing");
    TEST_SUCCESS;

cleanup:
    rbus_ts_ctx_fini(&ctx);
    TEST_END;
}
