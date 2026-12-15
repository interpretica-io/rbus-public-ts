# Findings intake

Revision under test: rdkcentral/rbus `develop` at 4c66b06. Fixed build:
branch `aob/fixes` of the suite author's rbus checkout (six commits).

Inputs: no issue tracker export and no analyzer report were given. The
known-bug input is the list of open and closed upstream pull requests,
read to tell new defects from known ones (decisions.md, D-4). The
findings below come from code reading and the runs of this suite.

| Id | Defect | CWE | Status upstream | Test | vuln | fixed |
|---|---|---|---|---|---|---|
| RBUS-TS-1 | rtrouted: use after free in the dispatch loop when a client unsubscribes from `_RTROUTED.INBOX.SUBSCRIBE` | CWE-416 | new | broker/dispatch_uaf | FAILED (heap-use-after-free, frame rtRouter_DispatchMessageFromClient) | PASSED |
| RBUS-TS-2 | provider: stack overflow releasing an object with many sibling children | CWE-674 | new (PR 542 caps lists and depth, not siblings) | provider/sibling_release | FAILED at 100000 (stack-overflow) | PASSED |
| RBUS-TS-3 | provider: endless loop in `_convert_reg_name_to_instance_name()` | CWE-835 | new (PR 542 adds bounds, the loop stays) | provider/partial_path_loop | FAILED | PASSED |
| RBUS-TS-4 | provider: interval * 1000 overflows; 536870912 gives thousands of events per second | CWE-190 | new (PRs cap the number of subscriptions only) | provider/interval_overflow | FAILED (4 iterations) | PASSED |
| RBUS-TS-5 | rtrouted: blocking sendmsg() with no timeout; one client that does not read freezes the broker | CWE-400 | new (closed PR 463 touched direct mode only) | broker/slow_reader | FAILED | PASSED |
| RBUS-TS-6 | rtrouted: NULL dereference on a subscribe payload that is not JSON | CWE-476 | known: open PR 542 | broker/subscribe_badjson | FAILED (2 iterations) | PASSED |

Variant hunt:

- RBUS-TS-1: every route the router adds for itself (`_RTROUTED.*`) can be
  subscribed by a client; the fix stops the walk at the router's handler
  for all of them. The EBADF path cleared routes inside the same walk; the
  fix moves it after the walk.
- RBUS-TS-2: `rbusProperty` lists have the same recursive release; fixed
  in the same commit. Method inParams use the same decoder (same class).
- RBUS-TS-3: the other callers of the conversion pass the same buffer;
  the fix also bounds the writes to `RBUS_MAX_NAME_LENGTH`.
- RBUS-TS-4: duration is checked for negative values in the same commit.
- RBUS-TS-5: both send paths of rtrouted (`SendMessage`, `ForwardMessage`)
  use the new bounded send.
- header bounds (9 iterations): not triggered on either build; the
  checks of `rtMessageHeader_Decode()` and the preamble hold. The
  "payload length" drop path that blocks when realloc fails is covered by
  open PRs and does not trigger on a 64-bit host with overcommit.

Upstream regression check: `rbusTestConsumer -a` against
`rbusTestProvider` gives 282 PASS, 0 FAIL on both builds (cut by the same
400 s timeout at the same point).
