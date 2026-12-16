# Findings intake

Revision under test: rdkcentral/rbus `develop` at 4c66b06. Fixed build:
`develop` with the fixes of rdkcentral/rbus pull requests 550 to 557,
and the same fixes as open PR 542 for the two known defects.

Inputs: no issue tracker export and no analyzer report were given. The
known-bug input is the list of open and closed upstream pull requests,
read to tell new defects from known ones (decisions.md, D-4). The
findings below come from code reading and the runs of this suite.

| Upstream PR | Defect | CWE | Status upstream | Test | vuln | fixed |
|---|---|---|---|---|---|---|
| rbus#550 | rtrouted: use after free in the dispatch loop when a client unsubscribes from `_RTROUTED.INBOX.SUBSCRIBE` | CWE-416 | new (PR 542 limits a client to one .INBOX. subscription, but a client whose first subscription is this topic still triggers it on a PR 542 build) | broker/dispatch_uaf | FAILED (heap-use-after-free, frame rtRouter_DispatchMessageFromClient) | PASSED |
| rbus#553 | provider: stack overflow releasing an object with many sibling children | CWE-674 | new (PR 542 caps lists and depth, not siblings) | provider/sibling_release | FAILED at 100000 (stack-overflow) | PASSED |
| rbus#554 | provider: endless loop in `_convert_reg_name_to_instance_name()` | CWE-835 | new (PR 542 adds bounds, the loop stays) | provider/partial_path_loop | FAILED | PASSED |
| rbus#555 | provider: interval * 1000 overflows; 536870912 gives thousands of events per second | CWE-190 | new (PRs cap the number of subscriptions only) | provider/interval_overflow | FAILED (4 iterations) | PASSED |
| rbus#551 | rtrouted: blocking sendmsg() with no timeout; one client that does not read freezes the broker | CWE-400 | new (closed PR 463 touched direct mode only) | broker/slow_reader | FAILED | PASSED |
| rbus#557 | provider: `assert(false)` in `rbusValue_Encode()` when the subscription cache stores a filter whose value is none, object or property | CWE-617 | new (PR 542 bounds the filter depth, not the value type) | provider/filter_value_type | FAILED (3 types, assertion in rbusValue_Encode) | PASSED |
| rbus#556 | provider: `rbusValue_Compare()` reads a byte value over the length of the other one; two byte filters of different lengths give a heap overflow read | CWE-125 | new | provider/filter_bytes_compare | FAILED (65/64 and 4096/1, heap-buffer-overflow in rbusValue_Compare) | PASSED |
| rbus#542 | rbus_session_mgr: `rbusValue_GetInt32()` asserts on the type of the session id that the caller of end_of_s chooses | CWE-617 | known: open PR 542 has the same check | provider/session_end_type | FAILED (string, boolean, none) | PASSED |
| rbus#552 | rbus_open(): `fopen("/tmp/.rbus/<pid>_<id>", "w")` follows links and waits on FIFOs; rtrouted accepts a /tmp/.rbus that another user owns | CWE-59, CWE-379 | new (no open or merged PR touches it) | broker/marker_dir | FAILED (root file truncated to 0 bytes, provider hangs in rbus_open, directory stays the user's) | PASSED |
| rbus#542 | rtrouted: NULL dereference on a subscribe payload that is not JSON | CWE-476 | known: open PR 542 | broker/subscribe_badjson | FAILED (2 iterations) | PASSED |

Variant hunt:

- rbus#550: every route the router adds for itself (`_RTROUTED.*`) can be
  subscribed by a client; the fix stops the walk at the router's handler
  for all of them. The EBADF path cleared routes inside the same walk; the
  fix moves it after the walk.
- rbus#553: `rbusProperty` lists have the same recursive release; fixed
  in the same commit. Method inParams use the same decoder (same class).
- rbus#554: the other callers of the conversion pass the same buffer;
  the fix also bounds the writes to `RBUS_MAX_NAME_LENGTH`.
- rbus#555: duration is checked for negative values in the same commit.
- rbus#557: the same assert(false) is in `rbusValue_Decode()`; it is
  reached only from the cache file, which the fix keeps free of such
  values. The depth of a filter tree is bounded by open PR 542 (not
  claimed).
- rbus#556: the comparison also runs when a filter is applied to a
  byte property at publish time (same function, same fix).
- rbus#542 (session id): `rbusValue_Get<Type>()` asserts the type in every getter.
  rbusSampleProvider and rbusTestProvider check the type before the
  call; rbus_session_mgr was the only shipped program found that does
  not.
- Table add and remove with template names (`{i}`), nested tables, rows
  removed twice, and wildcard subscribes with publish on subscribe: not
  triggered on the vuln build (research rig, not in the suite).
- rtrouted diagnostics: administrative commands already check the peer
  UID; discover handlers handle empty route lists.
- rbus#552: rbus_close() removes the same name (unlink does not follow
  the link, no effect on the target). The provider's loadCache() reads
  the same names with access() to decide whether a listener is alive, so
  the user who owns the directory can also make dead listeners look
  alive. The subscription cache /tmp/rbus_subs_<component> is opened
  with O_NOFOLLOW and an owner check already; a user who makes it first
  only stops the provider from saving its subscriptions (recorded, not
  claimed).
- rbus#551: both send paths of rtrouted (`SendMessage`, `ForwardMessage`)
  use the new bounded send.

Review of the pull requests. The automated review of pull requests 550
to 557 found gaps in the first version of the fixes (decisions.md, D-9).
The suite got tests for those that a run can show. Each one fails on the
first version of the fixes and is run on the current one:

- rbus#551: a send that failed after part of a message went out left the
  connection open, so the client read the next message as the rest of
  this one (`partial_send`, with fault injection). Upstream does not look
  at partial sends at all and fails the same way.
- rbus#550, second review: a message to a topic prefix under _RTROUTED
  went to the router alone (`router_topic_prefix`).
- rbus#557, second review: a filter value longer than 65535 bytes was
  accepted and cut in the cache (`filter_shape` *_long).
- rbus#550: the router's own handler was called without writing the
  dispatch time T3 into the request, so its reply carried none
  (`router_reply_time`). Upstream writes it in the walk of the routes.
- rbus#552: a /tmp/.rbus that is a link to a directory of the user was
  kept (`marker_dir`, entry `dirlink`: "rtrouted kept a /tmp/.rbus that
  is a link of another user"). The links and FIFOs of the user stayed in
  a directory the broker took over ("rtrouted kept entries of another
  user in /tmp/.rbus"). A link that points nowhere at a marker name left
  the provider with no marker (entry `rootlink`). On the upstream build
  the same link makes root create the file it points to.
- rbus#555: an interval subscription restored from the cache skipped the
  check (`cached_interval`, 536870912: 167 events in 3 s on the first
  fix). Upstream floods so hard that the provider stops answering.
- rbus#557: a NOT filter made the provider remove its whole cache at the
  next start (`filter_shape`, shape `not`), on upstream and on the first
  fix. A filter whose root type is not known was taken as no filter
  (`unknown_root`, status 0).
- header bounds (9 iterations): not triggered on either build; the
  checks of `rtMessageHeader_Decode()` and the preamble hold. The
  "payload length" drop path that blocks when realloc fails is covered by
  open PRs and does not trigger on a 64-bit host with overcommit.

## Remote reach

Read from public code on 2026-12-15 (rdkcentral parodus2ccsp 72da033,
common-library 5c7a8c7, tr069-protocol-agent 5f8082b, usp-pa-vendor-rdk
be6914d, webui 9593417, meta-rdk rbus.bb). Not tried on a device.

- rbus#542 (session id) from the cloud. A WebPA SET of the parameter `RDK.Operate`
  goes to handleMethodInvoke() (webpa_adapter.c:288). The method name is
  taken as sent (webpa_method.c:372), the `params` JSON becomes an
  rbusObject with string values for JSON strings (webpa_method.c:388,
  722), and webpa_rbus.c:164 calls rbusMethod_Invoke(). The payload
  `{"method":"end_of_s","params":{"sessionid":"x"}}` reaches the
  assertion. meta-rdk rbus.bb enables rbus_session_mgr.service, and the
  RDK-B TDK scripts check its PID, so it runs on RDK-B.
- rbus#554 from the cloud. A WebPA GET of a name that ends with '.' is
  a wildcard get (webpa_adapter.c:123), and common-library sends it with
  rbus_getExt() (ccsp_base_api.c:706). The only checks are the length and
  an index map that rejects `{i}` for Device.WiFi.Radio, SSID and
  AccessPoint (webpa_internal.c:758, 788). It reaches rbus-native
  providers with tables, for example WanManager
  (`Device.X_RDK_WanManager.Interface.{i}.`). CCSP components are not
  affected: common-library registers them with rbus_registerObj() and
  they do not use the provider code of librbus.
- Blocked: TR-069 (the ACS name must match a namespace a component
  registered, ccsp_ns_comp_operation.c:529), USP (obuspa
  path_resolver.c:268 rejects ".."), WebUI (no get of a name from the
  request that ends with '.').
- Not reachable from any of the four: rbus#555, rbus#557, rbus#556 (none of them
  makes subscriptions with a filter or an interval), rbus#553 by SET
  (values are scalars). The `params` of RDK.Operate can hold many
  sibling keys, so rbus#553 by a method call is possible if the WebPA
  message size allows it. Not determined.
- Recorded, not claimed: common-library keeps its own subscription code
  and calls rbusFilter_Encode() and rbusFilter_Compare() and multiplies
  the interval by 1000 in int32 (ccsp_rbus_subscription.c:105, 375,
  ccsp_rbus_intervalsubscription.c:215). The same defects as rbus#557, rbus#556
  and rbus#555 in CCSP components, for local clients.

## Exploitability of rbus#550

The loop reads `route = treeRoute->route` from the freed rtTreeRoute and
then calls `route->message_handler` (rtrouted.c:1562, 1576). Between the
free and the read nothing is allocated (the router's handler only frees,
and allocates a reply only when the message is a request, and the reply
takes chunks that were freed after the route). So the value read is what
the allocator wrote into the freed chunk, not data from the attacker.

- glibc 2.39 (the lab host): safe-linking mangles the pointer. The process
  dies in strlen() on `route->expression` in rtLog_Debug(), before the
  call.
- glibc 2.31 (Ubuntu 20.04 container, the glibc of Yocto dunfell): the
  call happens. With the tcache bin not full it jumps to the tcache key,
  a heap address (0x555555564010), and dies because the heap is not
  executable. With the bin full (aliases on the route) it jumps to 0x21,
  the size field of the next fastbin chunk. A spray of 0x20 chunks with
  controlled bytes 8..15 does not change this, because a fastbin pointer
  points at the chunk header, not at the data.
- glibc 2.26 to 2.28 (no tcache key): the previous tcache entry is the
  last item of the route's own topic list, whose second word is a NULL
  `next`. Read from the code, not run.

The dereference is call *( *(treeRoute+0) + 8 ). We checked every case
on glibc 2.31 (the glibc of Yocto dunfell, which RDK-B uses):

- treeRoute in tcache: treeRoute+0 is the tcache next, a mem pointer to
  another freed chunk, and *(next+8) is the tcache key (the address of
  tcache_perthread_struct). PC is a fixed heap address.
- treeRoute in fastbin (we filled the tcache with aliases on the route,
  so its topicList frees overflow): glibc keeps chunk pointers (mem-0x10)
  in the fastbins, so *(fd+8) reads the chunk size field, 0x21. PC=0x21.

Neither is attacker content. For the call target to be our data, the
dangling 16-byte chunk itself has to be reclaimed with our bytes, in the
window between its free and the read one loop iteration later. That is
not possible here:

- a non-control message is not parsed as JSON by the broker, so it does
  not allocate from our bytes;
- the response path (rtMessage_Create) does allocate, but rtMessage_Release
  frees it before the read, and the input message's own key strings are
  freed on top of the dangling chunk first, so _rtMessage never lands on
  it;
- the last 0x20 chunk freed before treeRoute is always an internal rbus
  chunk (the subscription or a list item), whose +8 holds allocator or
  list metadata, not our bytes.

We swept the alias count 0..8 and seeded the fastbin with strings that
carry a chosen pointer at +8. The call target was never our value: it was
the tcache key or 0x21 every time.

## Fuzzing the decoders for a write primitive

To check the "no write primitive" claim independently of code reading, we
fuzzed the broker-reachable TLV decoders rbusValue_Decode and
rbusFilter_Decode (libFuzzer + ASan, clang 10, the 4c66b06 sources built
with -DNDEBUG so the known asserts do not mask memory bugs). The harness
builds an rbusBuffer straight from the fuzz bytes, the same shape a
subscribe filter arrives in.

A 6-minute fork-mode run found 1509 unique crashers. Every one is a
heap-buffer-overflow READ (0 writes, 0 SEGV-on-write, 0 stack overflow, 0
integer-overflow-to-write, 0 double-free). The dominant stack is
strlen -> rbusValue_SetString (rbus_value.c:591) -> rbusValue_Decode:591
the RBUS_STRING path trusts the NUL that the decode asserts on, so a value
whose declared length does not match its NUL reads past the buffer. This
is the rbus#556 class (an out-of-bounds read / possible info leak and a
crash), not a write.

So both the code reading and the fuzzer agree: the decoders reachable
from the bus give out-of-bounds reads, not a write primitive. With no
write primitive and the use-after-free pinned to allocator metadata,
there is no code-execution path in these components at 4c66b06. The
harness and the crash corpus are on the lab host (/tmp/fuzz_decode.c, the
aob-rbus-fuzz image, /tmp/crashes).

Result, confirmed by experiment: the use-after-free hijacks control flow
to an address that is not attacker-chosen and not executable (the tcache
key or the constant 0x21). It is a reliable stop of the root broker, not
code execution. We did not test musl or uClibc, where the dereference
would read different allocator metadata; RDK-B ships glibc.

Upstream regression check: `rbusTestConsumer -a` against
`rbusTestProvider` gives 282 PASS, 0 FAIL on both builds (cut by the same
400 s timeout at the same point).
