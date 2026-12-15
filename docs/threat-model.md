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
| rbus_session_mgr methods (get_curr_s, req_new_s, end_of_s) | any client of the socket, through the broker | root (rbus_session_mgr.service) | none |
| provider request handlers (get, set, subscribe, tables, methods) | any client of the socket, through the broker | none | none; the `by` and `sender` fields are what the client writes |
| /tmp/.rbus (marker files of the components) | any local user, if made before rtrouted | root components write there | none |
| WebPA `RDK.Operate` (parodus2ccsp, webpa_method.c) | the operator cloud (XMiDT) through Parodus | root, through rbusMethod_Invoke | the cloud's WebPA access; no list of allowed methods on the device |
| WebPA GET of a name that ends with '.' (parodus2ccsp, then rbus_getExt) | the operator cloud | the rbus-native provider that owns the table | the cloud's WebPA access; length is the only check, plus an index map for three Device.WiFi tables |
| `conf/rbus.service` | the system | root | n/a |

The attacker is a local process with no privileges: an app, a container
with the socket in reach, or a process taken over through another bug.
That is the USER agent of the suite (topology.md).

A second attacker is a party with WebPA access in the operator cloud. The
suite does not run Parodus or parodus2ccsp. It sends the bus request that
the WebPA path makes (provider/session_end_type, provider/instance_name),
so the remote reach is from code reading: see findings-intake.md, "Remote
reach".

## Threats (STRIDE)

| Id | Threat | Entry point | CWE | Tests |
|---|---|---|---|---|
| T-1 | DoS: kill rtrouted with one message | control topics | CWE-416, CWE-476 | broker/dispatch_uaf, broker/subscribe_badjson |
| T-2 | DoS: freeze rtrouted by not reading | socket | CWE-400, CWE-833 | broker/slow_reader |
| T-3 | DoS: kill rtrouted with a bad header | socket | CWE-20, CWE-125 | broker/header_bounds |
| T-4 | DoS: kill a provider with a deep or long value | provider set/method | CWE-674 | provider/sibling_release |
| T-5 | DoS: hang a provider with a crafted name | provider get | CWE-835 | provider/partial_path_loop |
| T-6 | DoS and amplification: an event flood to any inbox | provider subscribe | CWE-190, CWE-400 | provider/interval_overflow |
| T-10 | DoS: stop a provider with a subscription filter it cannot store | provider subscribe | CWE-617 | provider/filter_value_type |
| T-11 | Information disclosure and DoS: read past a value in a filter comparison | provider subscribe | CWE-125 | provider/filter_bytes_compare |
| T-12 | DoS: stop rbus_session_mgr, after which no client can open a session | session manager methods | CWE-617 | provider/session_end_type |
| T-13 | Tampering and DoS: a user who owns /tmp/.rbus makes root components truncate files or hang at start | /tmp/.rbus | CWE-59, CWE-379 | broker/marker_dir |
| T-7 | Spoofing: a client acts as another (`sender`, `by`, inbox) | provider requests | CWE-290 | not tested, see security-ideas.md |
| T-8 | Elevation: the root broker and providers parse untrusted input | all | CWE-250 | deployment/broker_socket, deployment/unit_file |
| T-9 | Information disclosure: any client reads any parameter | provider get | CWE-284 | by design (no access control in rbus); recorded, not tested |

## Existing controls

rbus has no authentication on the socket and no authorization of
requests. The SPAKE2+ code in rtrouted encrypts some traffic when
configured; it is off in the default build and out of scope. The only
controls are the input checks of the decoders, which the tests drive.

## Rating

T-10, T-12: high (one request, the unit does not restart the process). T-11:
high (heap read past the buffer in a root process). T-1, T-2, T-4, T-5: high (one local unprivileged process stops the bus or
a component of a root-run gateway stack until reboot). T-6: high (CPU and
bus saturation, and the flood can be aimed at a third client). T-3: medium
(checked, no defect found). T-7, T-9: medium, by design. T-8: posture.
