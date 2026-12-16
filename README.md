# rbus-ts

Robustness and security test suite for
[rdkcentral/rbus](https://github.com/rdkcentral/rbus), the IPC bus of
RDK-B, built on [Test Environment](https://github.com/interpretica-io/test-environment).

rtrouted, the broker of the bus, runs as root and listens on
`/tmp/rtrouted`, which any local account can open. The suite drives the
broker and an rbus provider from an ordinary local account (the USER
agent) and checks that they keep serving everyone else. Each security test
runs on the upstream build, the known-bad control, and on a build with the
fixes.

## Groups

| Group | What it checks |
|---|---|
| host-baseline | accounts, account integrity, file permissions and process owners of the agent (tsf-fs and an RPC on `/proc`) |
| deployment | the install manifest, `conf/rbus.service`, who can reach the broker, a smoke scenario |
| bus | known-good controls: a get through librbus and through the suite's own frames, routing between two clients |
| broker | rtrouted under a hostile client: dispatch use after free, the dispatch time in a reply of the router, a message to a topic prefix under _RTROUTED, bad subscribe JSON, a client that does not read, a send that fails in the middle of a message, header limits, a /tmp/.rbus made by the user or a link to one |
| provider | rbusTestProvider and rbus_session_mgr under a hostile client: sibling release, partial path loop, interval overflow, an interval restored from the subscription cache, filter value types, NOT and unknown filters and values too long for the cache, byte filter comparison, session id types |

## How it reaches rbus

No test runs a script or a CLI. The agent library `agent/rpcs_rbus`
gives the tests these RPCs:

- `rbus_rt_connect`, `rbus_rt_send`, `rbus_rt_recv`, `rbus_rt_drain`: raw
  rtMessage frames over the Unix socket, as any local process sends them.
  The frames and rbusMessage bodies are built on the engine
  (`rbus-ts/lib/rbus_ts_wire.c`).
- `rbus_client_get`: `rbus_open()` and `rbus_get()` of the real librbus,
  loaded with `dlopen()` in a child with a deadline.
- `rbus_proc_owners`: the UIDs of every process, for the host baseline.
- `rbus_path_stat`, `rbus_plant`, `rbus_dir_scan`, `rbus_rm_tree`,
  `rbus_rm_prefix`: the files of `/tmp/.rbus` and of the subscription
  cache, with `O_NOFOLLOW`, as the user or as root.

rtrouted and the providers run as `tapi_job` jobs on the IUT agent (root).
`broker/partial_send` loads `harness/sendfault.c` into rtrouted with
`LD_PRELOAD` to make a send fail in the middle of a message (decision
D-10).
Their ASan reports come through job filters; the function names of the
stack prove the test reached the defect.

## Builds

```
harness/build-live.sh <upstream-src> <fixed-src> [out]
```

builds `rbus-plain`, `rbus-asan`, `rbus-fixed`, `rbus-fixed-asan` and
`rbus-ts-sendfault.so` under
`out` (default `$HOME/aob`, exported to the suite as `RBUS_TS_BUILD`).

`<upstream-src>` is rdkcentral/rbus `develop` at 4c66b06. `<fixed-src>` is
the same revision with the `fix/*` branches of interpretica-io/rbus
merged, the branches of rdkcentral/rbus pull requests 550 to 557. Two
tests, `broker/subscribe_badjson` and `provider/session_end_type`, also
need the fixes for these defects in open pull request 542. Without them
they fail on the fixed build.

## Run

```
git clone https://github.com/interpretica-io/test-environment ../test-environment
./scripts/run.sh guess --cfg=localhost
```

`run.sh` checks `conf/trc.xml` and every `package.xml` with
`scripts/check-ts-xml.py` before TE starts.

## Findings

See `docs/findings-intake.md`. Eight new defects fail on the upstream build
and pass on the fixed one. Their fixes are rdkcentral/rbus pull requests
550 to 557. Two more defects that the suite found are also fixed by the
open pull request 542, and the suite keeps them as regression guards.

The assessment is in `docs/`: domain, requirements, threat model,
findings intake, security ideas, decisions, topology, traceability, open
questions.
