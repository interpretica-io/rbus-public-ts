# Security test ideas

| Id | Idea | Source | Result |
|---|---|---|---|
| I-1 | Subscribe to every `_RTROUTED.*` topic, then unsubscribe | T-1, pitfall "reserved names" | broker/dispatch_uaf; RBUS-TS-1 |
| I-2 | Non-reading client | T-2 | broker/slow_reader; RBUS-TS-5 |
| I-3 | Subscribe with `sender` set to another client's inbox, aim the flood | T-6, T-7 | partly: interval_overflow shows the flood; aiming it is not tested yet |
| I-4 | Header field limits | T-3 | broker/header_bounds; not triggered |
| I-5 | Deep and long values in set and method inParams | T-4 | provider/sibling_release (long); depth is fixed by PR 542 |
| I-6 | Names with `{i}`, `..`, trailing dots | T-5 | provider/partial_path_loop; RBUS-TS-3 |
| I-7 | Interval and duration at the limits | T-6 | provider/interval_overflow; RBUS-TS-4 |
| I-8 | rbusValue_Compare of BYTES in a subscription filter (memcmp length) | code reading | not implemented in this iteration |
| I-9 | Filter persisted to the subscription cache (assert in rbusValue_Encode) | code reading | not implemented in this iteration |
| I-10 | Payload length that realloc cannot satisfy: drop path blocks the broker | code reading | rejected: covered by open PRs, and not reachable on a 64-bit host with overcommit |
| I-11 | Forged `_RTROUTED.ADVISORY` | code reading | rejected: the disconnect handler that reads it is disabled (`#if 0`) |
