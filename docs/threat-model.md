# Threat model

## Assets

| Asset | Why it matters |
|---|---|
| Availability of rtrouted | every RDK component talks through it; `Restart=no`, so a crash lasts until reboot |
| Availability of each provider | a provider that hangs or dies takes its TR-181 subtree with it |
| Integrity of TR-181 values | configuration of the gateway |
| Confidentiality of values | Wi-Fi keys and credentials pass through the bus |
| The host | rtrouted and most providers run as root |

## Entry points

| Entry point | Who reaches it | Privilege | Authentication |
|---|---|---|---|
| `/tmp/rtrouted` (Unix socket) | any local process | none: the socket is mode 0666 | none |
| rtrouted control topics `_RTROUTED.*` | any client of the socket | none | none |
| provider request handlers (get, set, subscribe, tables, methods) | any client of the socket, through the broker | none | none; the `by` and `sender` fields are what the client writes |
| `conf/rbus.service` | the system | root | n/a |

The attacker is a local process with no privileges: an app, a container
with the socket in reach, or a process taken over through another bug.
That is the USER agent of the suite (topology.md).

## Threats (STRIDE)

| Id | Threat | Entry point | CWE | Tests |
|---|---|---|---|---|
| T-1 | DoS: kill rtrouted with one message | control topics | CWE-416, CWE-476 | broker/dispatch_uaf, broker/subscribe_badjson |
| T-2 | DoS: freeze rtrouted by not reading | socket | CWE-400, CWE-833 | broker/slow_reader |
| T-3 | DoS: kill rtrouted with a bad header | socket | CWE-20, CWE-125 | broker/header_bounds |
| T-4 | DoS: kill a provider with a deep or long value | provider set/method | CWE-674 | provider/sibling_release |
| T-5 | DoS: hang a provider with a crafted name | provider get | CWE-835 | provider/partial_path_loop |
| T-6 | DoS and amplification: an event flood to any inbox | provider subscribe | CWE-190, CWE-400 | provider/interval_overflow |
| T-7 | Spoofing: a client acts as another (`sender`, `by`, inbox) | provider requests | CWE-290 | not tested, see security-ideas.md |
| T-8 | Elevation: the root broker and providers parse untrusted input | all | CWE-250 | deployment/broker_socket, deployment/unit_file |
| T-9 | Information disclosure: any client reads any parameter | provider get | CWE-284 | by design (no access control in rbus); recorded, not tested |

## Existing controls

rbus has no authentication on the socket and no authorization of
requests. The SPAKE2+ code in rtrouted encrypts some traffic when
configured; it is off in the default build and out of scope. The only
controls are the input checks of the decoders, which the tests drive.

## Rating

T-1, T-2, T-4, T-5: high (one local unprivileged process stops the bus or
a component of a root-run gateway stack until reboot). T-6: high (CPU and
bus saturation, and the flood can be aimed at a third client). T-3: medium
(checked, no defect found). T-7, T-9: medium, by design. T-8: posture.
