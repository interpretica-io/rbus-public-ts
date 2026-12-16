# Open questions and assumptions

| Id | Question | Affects | What the suite does |
|---|---|---|---|
| A-1 | How long may one client hold up the broker? rbus states no bound. | REQ-SEC-3 | assumes 3 s: the probe client must be served within 3 s; the fix uses 2 s |
| A-2 | Is an interval of 0 a plain value-change subscription? | REQ-SEC-9 | yes, by the code (`interval == 0` skips the interval thread); the test allows 2 events |
| Q-1 | Should a client be able to subscribe to `_RTROUTED.*` topics at all? | REQ-SEC-1 | the fix keeps such messages for the router only; refusing the subscribe would be stricter |
| Q-2 | Tracing: the suite proves the target was reached with the sanitizer stack (vuln builds). Uprobes, strace and coverage are not run. | all security tests | `trace.not-assessed` for those layers; decisions.md D-5 |
| Q-4 | Are RDK images built with NDEBUG? With asserts off, rbus#557 does not stop the provider: it writes a cache entry with no value, and the next start of the provider drops the cached subscriptions. rbus#542 then reads a value of another type as an int32. | REQ-SEC-12, REQ-SEC-14 | the builds of the suite are Debug (asserts on), as the documented desktop build |
| Q-3 | Host baseline on the lab host: 68 files owned by UID 2001 with no account, 6 setuid/setgid programs off the default list | REQ-HOST-2, REQ-HOST-3 | expected failures in TRC for this agent |
