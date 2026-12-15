# Copyright (C) 2026 Interpretica Unipessoal Lda
# SPDX-License-Identifier: Apache-2.0
#
# rbus-ts agent RPC library. It goes into the RPC provider of the agent
# (see conf/builder.conf). librbus is not linked: rbus_client_get() loads
# the build under test with dlopen(), so one agent serves every build.

sources += files(
    'rpcs_rbus.c',
)

deps += [ meson.get_compiler('c').find_library('dl', required: false) ]

te_libs += [
    'rpcserver',
    'agentlib',
]
