# Requirements register

Sources: U = the user's request (find real bugs in rbus as an untrusted
client of rtrouted and of a provider); E = ETSI EN 303 645; D = derived;
K = known bug (findings-intake.md); A = assumption (open-questions.md).

| ID | Source | Text | Class | Risk | Assessment | Verification |
|---|---|---|---|---|---|---|
| REQ-SEC-1 | U, E 5.6, K rbus#550 | A client cannot make rtrouted free memory it still uses: subscribing to and unsubscribing from a topic of the router leaves the router running and serving | security | high | verifiable, atomic | broker/dispatch_uaf (2 topics x 2 builds) |
| REQ-SEC-2 | U, K rbus#542 (payload that is not JSON) | A subscribe payload that is not valid JSON, or lacks a field, is rejected; the router keeps serving | robustness | high | verifiable | broker/subscribe_badjson (4 payloads x 2 builds) |
| REQ-SEC-3 | U, E 5.9, K rbus#551 | A client that stops reading cannot stop the router from serving other clients for more than a bounded time (assumption A-1: 3 s) | security | high | verifiable with A-1 | broker/slow_reader |
| REQ-SEC-4 | U, D | A frame with a header field at or past its limit (marker, version, header length 6 and 65535, topic length past the header and 0xFFFFFFFF, payload length 0xFFFFFFF0, a 119-byte topic) leaves the router running, with no sanitizer report | robustness | medium | verifiable | broker/header_bounds (9 cases x 2 builds) |
| REQ-SEC-5 | U, K rbus#553 | A provider releases a value of any shape a client can send without exhausting its stack; boundaries 1000 and 100000 siblings | robustness | high | verifiable | provider/sibling_release |
| REQ-SEC-6 | U, K rbus#554 | A partial path get with any name gets an answer within 5 s and leaves the provider answering | robustness | high | verifiable | provider/partial_path_loop (3 queries x 2 builds) |
| REQ-SEC-7 | E 5.6, D | The broker socket and the broker process are recorded: owner, mode, whether an unprivileged account can connect | security (posture) | medium | verifiable | deployment/broker_socket |
| REQ-SEC-8 | E 5.6, D | The unit that starts the broker drops root, restarts on failure and uses systemd hardening | security (posture) | medium | verifiable | deployment/unit_file |
| REQ-SEC-9 | U, K rbus#555 | An interval subscription publishes no faster than its interval allows; a negative interval or one whose wait in ms overflows 32 bits is rejected. Boundaries 0, 1, 4294967, 4294968, 536870912, 2147483647, -1 | security | high | verifiable | provider/interval_overflow |
| REQ-SEC-12 | U, K rbus#557 | A provider rejects a subscription filter it cannot store (a value of type none, object or property) with a status, and keeps running | robustness | high | verifiable | provider/filter_value_type (6 types x 2 builds) |
| REQ-SEC-13 | U, K rbus#556 | A provider compares two byte filters inside both values; equal filters are one subscription, different ones two. Boundaries: 64/64, 65/64 (inline block of the buffer), 4096/1, 1/4096 | security | high | verifiable | provider/filter_bytes_compare (4 pairs x 2 builds) |
| REQ-SEC-14 | U, K rbus#542 (session id) | rbus_session_mgr answers an end of session whose session id has any type and keeps running | robustness | high | verifiable | provider/session_end_type (4 types x 2 builds) |
| REQ-SEC-15 | U, K rbus#552, E 5.6, review of rbus#552 | When another user made /tmp/.rbus before the broker (a directory, or a link to one), a root component does not write through a link or wait on a FIFO there, and rtrouted leaves neither the directory, the link nor any entry of that user at /tmp/.rbus. A link at /tmp/.rbus itself, made after the broker started or with no local broker, does not make a root component write its marker in the directory it points to. A link that points nowhere at a marker name does not make a root component create a file, and the component still has a marker | security | medium (needs the directory before rtrouted starts) | verifiable | broker/marker_dir (none, link, fifo, dirlink, rootlink x 2 builds) |
| REQ-SEC-16 | U, K rbus#555, review of rbus#555 | A provider that restores an interval subscription from its cache checks the interval as a subscribe request is checked: a cached interval whose wait overflows publishes no events | robustness | medium (needs a cache written by an older version) | verifiable | provider/cached_interval (1, 536870912 x 2 builds) |
| REQ-SEC-17 | U, K rbus#557, review of rbus#557 | A provider refuses a filter it cannot parse with status 2 (it does not subscribe with no filter), a filter of any shape it accepts (AND, NOT) is kept in the subscription cache over a restart, and a string or byte value that does not fit the 16-bit length of the cache is refused | robustness | medium | verifiable | provider/filter_shape (and, not, unknown_root, bytes_max, bytes_long, string_max, string_long x 2 builds) |
| REQ-SEC-18 | D, review of rbus#551 | When a send of rtrouted to a client fails after part of a message went out, rtrouted drops that connection | security | medium | verifiable with fault injection (D-10) | broker/partial_send (2 builds x fault) |
| REQ-OBS-1 | D, review of rbus#550 | In a build with MSG_ROUNDTRIP_TIME, a reply of rtrouted to a request on its own topic carries the dispatch time T3 | observability | low | verifiable | broker/router_reply_time (2 builds) |
| REQ-FUN-1 | U | librbus gets a value of a provider | functional | control | verifiable | bus/wire_get, deployment/smoke |
| REQ-FUN-2 | D | The frames the suite builds are answered by the provider with status 0 | functional (control of the suite) | control | verifiable | bus/wire_get |
| REQ-FUN-3 | D | The router delivers a frame to an inbox once, unchanged, not back to the sender, also after repeated subscribes | functional | control | verifiable | bus/inbox_route (0, 1, 3 extra subscribes) |
| REQ-FUN-4 | D, review of rbus#550 | A message to a topic that ends with a dot reaches a client subscribed below it, also below _RTROUTED.INBOX. | functional | medium | verifiable | broker/router_topic_prefix (plain, router x 2 builds) |
| REQ-DEP-1 | D (deployment) | The install prefix holds every file of the manifest, with the right type, executable bits, not writable by group or others | installability | medium | verifiable | deployment/install_manifest |
| REQ-DEP-2 | D (deployment) | = REQ-SEC-8 | | | | deployment/unit_file |
| REQ-DEP-3 | D (deployment) | = REQ-SEC-7 | | | | deployment/broker_socket |
| REQ-DEP-4 | D (deployment) | The installed broker and sample provider answer a get, with no sanitizer report | functional | medium | verifiable | deployment/smoke |
| REQ-HOST-1 | skill baseline | No account of the agent has a hash in passwd, an empty or weak password, or a second UID 0 | security (posture) | medium | verifiable | host-baseline/accounts |
| REQ-HOST-2 | skill baseline | No two accounts share a UID; every file under the roots has an owning account | security (posture) | medium | verifiable | host-baseline/account_integrity |
| REQ-HOST-3 | skill baseline | No file under the roots is setuid/setgid off the usual list or world-writable; sensitive paths have safe modes | security (posture) | medium | verifiable | host-baseline/fs_perm |
| REQ-HOST-4 | skill baseline | No process runs with real and effective UIDs that differ, except allowed programs | security (posture) | medium | verifiable | host-baseline/proc_owners |
| REQ-SEC-10 | D, T-7 | A provider ties a subscription to the client that made it (no `sender` of another client) | security | medium | feasible | excluded: idea I-3, not implemented in this iteration |
| REQ-SEC-11 | D, T-9 | Access control per parameter | security | n/a | rbus has none by design | excluded: design, recorded in threat-model.md |
