# Domain: rbus

## Product class and environment

rbus is the IPC bus of RDK-B, the software stack of cable and fibre
gateways (and, in a variant, of RDK-V set-top boxes). It is installed on
the gateway itself. Every RDK component that serves or reads TR-181
parameters (Wi-Fi, WAN, telemetry, the web UI back end, TR-069 and USP
agents) talks through it. When the bus fails, the gateway stops serving
its configuration: the web UI, remote management and many services stop
working until a reboot.

Two processes matter:

- `rtrouted`, the broker. It has one thread, listens on the Unix socket
  `/tmp/rtrouted` and routes every message by topic. `conf/rbus.service`
  starts it as root with `Restart=no`.
- providers and consumers: processes that link `librbus`. A provider
  registers data elements and answers get, set, subscribe, table and
  method requests that come through the broker.

## Actors

| Actor | Trust |
|---|---|
| RDK components (providers, consumers) | trusted, many run as root |
| Any local process, any user | can connect to `/tmp/rtrouted` (no authentication); not trusted |
| Remote management (TR-069, USP, web UI) | reaches the bus through a component |
| Attacker | a compromised or low-privileged local process: a third-party app, a container, a process taken over through a network bug |

## Interfaces

| Interface | Spec |
|---|---|
| Unix socket `/tmp/rtrouted`, rtMessage frames | no spec; `rtMessageHeader.c` |
| Control topics `_RTROUTED.*` (subscribe, discovery, diagnostics) | no spec; `rtrouted.c` |
| rbusMessage bodies (msgpack) of get, set, subscribe, tables, methods | no spec; `rbus.c`, `rbus_message.c` |
| `librbus` C API | `include/rbus.h` |
| `rbuscli` | CLI, `utils/rbuscli` |
| `conf/rbus.service` | systemd |

## Data

TR-181 parameters: configuration of the gateway (Wi-Fi keys, admin
credentials of some components, WAN settings), status, statistics. Their
integrity and availability matter. Secrets pass through the bus as values.

## Lifecycle

Install (part of the firmware image), first start (systemd starts
rtrouted, then every component registers), normal operation, component
restart (re-registration), firmware update (whole image), factory reset
(configuration), shutdown. A broker crash is not recovered
(`Restart=no`).

## Standards

ETSI EN 303 645 (consumer IoT) applies to a home gateway: provision 5.6
(minimize exposed attack surface), 5.5 (communicate securely, here: local
IPC), 5.9 (make systems resilient to outages). The suite takes from it the
requirements that a local process with no privileges must not stop the
bus, and that the bus must recover. CRA Annex I (products with digital
elements sold in the EU) gives the same two in other words. See
decisions.md (D-1).

## Domain pitfalls

- An IPC broker that trusts every client: no authentication, no limit per
  client, blocking writes.
- Message decoders that trust lengths and counts from the peer.
- Reserved topics or names that a client can register.
- Recursion on attacker-controlled structure depth or length.
- Timers computed from attacker-controlled intervals.
