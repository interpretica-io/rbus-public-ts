# Agent topology

| Role | Agent | Placement | Privilege | Used by | Why separate |
|---|---|---|---|---|---|
| IUT | `Agt_A` (`TE_RBUS_TA_IUT`) | local, `rcf.conf` | root (sudo) | starts rtrouted and the providers, reads files and `/proc` | rbus.service runs the broker as root |
| USER (local attacker) | `Agt_U` (`TE_RBUS_TA_USER`) | local, `rcf.conf` | the account that runs TE, no sudo | every hostile client of the broker and provider groups | the threat is a local process with no privileges; the same test as root proves nothing |

The prologue checks that the IUT agent has euid 0 and the USER agent does
not.

Both agents share the kernel and `/tmp` of one host. That is the real
setup: rbus is local IPC, the attacker is on the same machine. A remote
attacker is out of scope (the socket is not on the network).
