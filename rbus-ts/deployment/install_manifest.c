/* Copyright (C) 2026 Interpretica Unipessoal Lda
 * SPDX-License-Identifier: Apache-2.0 */
/** @file
 * @brief Deployment: what "cmake --install" put on the agent
 *
 * harness/build-live.sh builds the bus the documented way (cmake with
 * BUILD_FOR_DESKTOP, then install into a prefix). The test checks every
 * file of the install manifest on the IUT agent with tapi_fs: present, of
 * the right type, executable where it must be, and not writable by group
 * or others. The libraries resolving is checked by the bus group, which
 * loads them with dlopen() and runs the binaries.
 *
 * Copyright (C) 2026 Interpretica Unipessoal Lda
 */
#define TE_TEST_NAME "deployment/install_manifest"

#include "te_config.h"
#include <string.h>
#include "tapi_test.h"
#include "tapi_fs.h"
#include "rbus_ts.h"

typedef struct manifest_entry {
    const char *rel;
    bool        exec;
} manifest_entry;

static const manifest_entry manifest[] = {
    { "bin/rtrouted", true },
    { "bin/rbuscli", true },
    { "bin/rbus_session_mgr", true },
    { "bin/rtrouted_diag", true },
    { "lib/librbus.so.0", false },
    { "lib/librbuscore.so.0", false },
    { "lib/librtMessage.so.0", false },
    { "include/rbus/rbus.h", false },
    { "include/rtmessage/rtMessage.h", false },
};

int
main(int argc, char **argv)
{
    const char        *build;
    rbus_ts_ctx        ctx = { .factory = NULL };
    tapi_kernel_issues issues;
    te_string          verdict = TE_STRING_INIT;
    size_t             i;

    TEST_START;
    TEST_GET_STRING_PARAM(build);
    tapi_kernel_issues_init(&issues);

    CHECK_RC(rbus_ts_ctx_init(&ctx, build));

    TEST_STEP("Check the install manifest of %s", ctx.prefix);
    for (i = 0; i < TE_ARRAY_LEN(manifest); i++)
    {
        tapi_fs_entry e;
        char          path[512];
        te_errno      rc;

        memset(&e, 0, sizeof(e));
        rbus_ts_path(&ctx, manifest[i].rel, path, sizeof(path));
        rc = tapi_fs_stat(ctx.factory, path, &e);
        if (TE_RC_GET_ERROR(rc) == TE_ENOENT)
        {
            tapi_kernel_issues_add(&issues, "deploy.missing", manifest[i].rel,
                                   "%s is not installed", path);
            continue;
        }
        CHECK_RC(rc);
        RING("%s mode %o uid %u", path, e.mode, e.uid);
        if (TAPI_FS_TYPE(e.mode) != TAPI_FS_TYPE_REG)
            tapi_kernel_issues_add(&issues, "deploy.type", manifest[i].rel,
                                   "mode %o", e.mode);
        if (manifest[i].exec && (e.mode & 0111) == 0)
            tapi_kernel_issues_add(&issues, "deploy.not-executable",
                                   manifest[i].rel, "mode %o", e.mode);
        if ((e.mode & 0022) != 0)
            tapi_kernel_issues_add(&issues, "deploy.writable",
                                   manifest[i].rel, "mode %o", e.mode);
        tapi_fs_entry_free(&e);
    }

    tapi_kernel_issues_log(&issues);
    if (tapi_kernel_issues_verdict(&issues, &verdict))
        TEST_VERDICT("%s", verdict.ptr);
    TEST_SUCCESS;

cleanup:
    te_string_free(&verdict);
    tapi_kernel_issues_free(&issues);
    rbus_ts_ctx_fini(&ctx);
    TEST_END;
}
