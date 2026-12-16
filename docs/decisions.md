# Decisions

## D-1 Standards
Context: rbus runs on home gateways. Choice: ETSI EN 303 645 provisions
5.6 and 5.9 as the source of the availability requirements; no
certification target. Verified by: requirements.md sources.

## D-2 How the DUT is reached
Options: drive rbuscli (a CLI, output to parse); link librbus into the
test (runs on the engine); a native RPC module on the agent. Choice: the
agent module `agent/rpcs_rbus`. It speaks the rtMessage wire protocol over
the Unix socket (the attacker's view: any bytes) and loads the real
librbus with dlopen() for the health probe (the product's own client).
Frames are built on the engine (pure logic). No script and no CLI is run
by a test. bus/wire_get is the control that the frames are right.

## D-3 Builds and the known-bad control
Every security test runs on the upstream build (vuln, ASan + UBSan) and
the fixed build. The vuln iteration is the known-bad control: its
expected verdict in TRC proves the test can see the defect. The probe
uses the plain build (an ASan library cannot be loaded into the RPC
server).

## D-4 What counts as new
A defect is claimed new only if no open or closed upstream pull request
fixes it (all were read on the revision date). Two defects the suite found
(the subscribe payload that is not JSON and the type of the session id)
are fixed by open PR 542 too. They are kept as regression guards, not as
new findings.

## D-5 Tracing
The evidence that a test reached its target is the symbolized ASan stack
of the vuln build (the defect's function must be a frame, else
`trace.target-not-reached`). For the fixed build the fix's own effect is
observed (the slow client is disconnected, the subscribe is rejected with
status 2). strace, uprobes and coverage are not run in this iteration:
recorded as not assessed (open-questions.md Q-2).

## D-6 Topology
Two local agents: IUT as root, USER without sudo (topology.md). The
prologue fails the session if the USER agent is root.

## D-8 Shared state in /tmp between tests
rbusTestProvider keeps its subscriptions in /tmp/rbus_subs_TestProvider
and refuses a file owned by another user. The filter tests remove it
before they start the provider, so a file left by another run cannot hide
the defect. broker/marker_dir removes /tmp/.rbus as root after it runs,
so the next broker makes it again as root.

## D-7 tapi_fs_stat and sockets
tapi_fs_stat() does not list sockets, and the stat RPC of TE is not
built into this RPC provider (ERPCNOTSUPP). deployment/broker_socket uses
the rbus_path_stat RPC of the suite (lstat on the agent) for
/tmp/rtrouted.
