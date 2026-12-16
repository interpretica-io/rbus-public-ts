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

## D-9 Review comments on the pull requests
The automated review of rdkcentral/rbus pull requests 550 to 557 found
gaps in the fixes. Each one was fixed on its branch. Where a run can
show the gap, the suite has a test that fails on the earlier fix and
passes on the current one:

- 552: a /tmp/.rbus that is a link, entries of the other user left in a
  directory the broker took over, a link that points nowhere at a marker
  name. broker/marker_dir, entries dirlink and rootlink, and the check
  for entries of the user.
- 555: an interval restored from the subscription cache skipped the
  check. provider/cached_interval.
- 557: a NOT filter in the cache, and a filter whose root type is not
  known. provider/filter_shape.
- 554 and 556 asked for upstream unit tests. They are in the branches
  (rbus_gtest.bin), and the suite already covers both defects.

- 550: the call of the router's own handler did not write the dispatch
  time T3, which a build with MSG_ROUNDTRIP_TIME returns in the reply.
  BUILD_FOR_DESKTOP turns MSG_ROUNDTRIP_TIME on, so the builds of the
  suite have it. broker/router_reply_time.

- 551: a send that failed after part of a message went out did not drop
  the connection. broker/partial_send, with the fault injection of D-10.

The second review of the pull requests added:

- 550: a message to "_RTROUTED.INBOX." went to the router alone and not
  to a client subscribed below that name. broker/router_topic_prefix.
- 551: EINTR without end after part of a message kept the router in its
  send loop past the timeout. broker/partial_send, fault=eintr.
- 552: a client followed a link at /tmp/.rbus itself, as on a host with
  no local rtrouted. broker/marker_dir, entry=late_dirlink.
- 552: rtrouted went on when it could not make /tmp/.rbus. That needs a
  failing mkdir() of root, which the suite does not make. Unit tests of
  the markers are in the branch (rbusMarkerTest).
- 555: unit tests of the limits are in the branch
  (rbusApiIntervalSubTest.test2). The suite checks the cache in
  provider/cached_interval.
- 557: a string or byte filter value longer than the 16-bit length of the
  cache. provider/filter_shape, shapes *_max and *_long. The branch has
  the unit test rbusApiValueChangeTest.test3 for the same filters made
  through the API. On develop it stops on the assertion in
  rbusValue_Encode().

One gap is fixed in the code and has no test here:

- 553: the reference count of a list element with NO_ATOMICS, where
  rtAtomic.h falls back to a mutex of each file. No build of the suite
  uses NO_ATOMICS, and a race on a count does not show in a bounded run.

## D-10 Fault injection in the sends of rtrouted

Context: broker/partial_send needs sendmsg() of rtrouted to fail with an
error other than EAGAIN after part of a message went out. A Unix stream
socket does not do that on request.

Options: a kernel probe that fails the send (needs a crashable agent and
does not split one message), a client that resets its socket (the router
sees the end of the stream in any case, so the fix makes no difference),
or a library loaded into rtrouted that wraps sendmsg().

Choice: harness/sendfault.c, built by harness/build-live.sh as
rbus-ts-sendfault.so and loaded with LD_PRELOAD only in the fault
iterations. With RBUS_TS_SENDFAULT_MIN set, the first message of at least
that size goes out in part and the next send on that socket fails once
with ENOBUFS. It writes one line to stderr for each fault, and the test
reads these lines through a tapi_job filter: a run where no fault
happened fails with trace.target-not-reached. ASan needs
verify_asan_link_order=0 for a library before its runtime.

Consequences: the fault is not a real kernel error, but the code path of
rtrouted after sendmsg() returns is the same. The fault=FALSE iterations
run the same messages with no library loaded, as the control.
