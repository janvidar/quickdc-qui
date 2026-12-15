# Tor mode

A fourth connection mode, beside automatic, advanced and passive. It is for a
user who does not want hubs, other users or the servers QuickDC talks to to
learn their IP address. Work happens on `tor` branches in the superproject and
in the `quickdc` submodule, and stays off GitHub until it is ready.

## What Tor can and cannot hide

Tor hides where a connection comes from. It does not hide who is talking:

- The CID, the nickname, the description, the client name and the share
  identify a user as well as an address does. A profile that is on ordinary
  hubs and onion hubs at the same time can be linked by anyone on both.
- A transfer's content is what it is. TLS protects it between the two peers.
  Without TLS, a Tor exit can read it.
- Many hubs refuse connections from Tor exits, and banning one exit bans
  every Tor user behind it.

Tor mode is therefore a mode for the whole profile, not a per-hub switch, and
the Connection page says that the nickname and share still identify you.

**An identity of its own.** Tor mode has a CID of its own (`[User] Tor private
ID`), made the first time Tor mode is used and kept after that. The two
identities are never sent in the same mode, so nobody can tie a Tor user to
the same profile's ordinary use. Each stays the same within its mode, so a hub
still recognises you. `[User] Client ID` holds the CID in use. Switching
modes takes on the other identity before hubs reconnect, and rebuilds the file
list, which carries the CID.

## What is already there

Samurai had most of the client side before this work (`samurai/io/net/proxy.h`):

- SOCKS5 CONNECT, with the peer's name sent to the proxy and never resolved
  here (always `socks5h` semantics).
- `ProxySettings::tor()` (127.0.0.1:9050) and Tor's RESOLVE extensions.
- Username and password per socket, which Tor reads as a stream isolation key
  (`IsolateSOCKSAuth`, on by default).
- Refusing to ask a proxy for a loopback or private address, which no exit
  could reach.
- A proxied socket reports itself as such, and the core already declines NAT
  traversal and IPv6 publishing for one.

What a proxy cannot carry: UDP, multicast, UPnP and listening sockets.

## Phase 1: connecting out through Tor (this branch)

A client in Tor mode is passive, and everything it does on the network goes
through Tor's SOCKS port or is not done at all.

**Settings.** `[Network] Mode=tor`, and `[Network] Tor proxy`, host:port with
or without `socks5://`, defaulting to 127.0.0.1:9050. Tor Browser's is
127.0.0.1:9150. The mode derives the same keys as passive: not active, no
UPnP, no forced claim.

**What goes through Tor**, each with an isolation key of its own so that no
exit sees two of them together (`network/tor.h`):

| Connection | Isolation key |
|---|---|
| An ADC or ADCS hub | `hub <canonical url>` |
| A peer we dial after a CTM | `peer <hub url> <peer SID>` |
| The local hub's check of a claimed address | `claim check` |
| Hub lists, the hub directory, updates | `web` (through `webProxy()`, which gives way to Tor) |
| Crash reports | Through `socks5h://` from the Tor setting. Reports are held where that is unusable or carries a password, which the handler's command line would show. |

**What is not done at all:**

- **UDP.** The peer port has no datagram socket (`Endpoint::udp`). Search
  results go back through the hub (DRES), also to an active searcher. Before
  this branch, a client whose UDP port failed to bind dropped those results.
  The same applies to partial-file offers (DPSR).
- **NMDC hubs.** NMDC can only answer an active searcher over UDP, and can
  only tell a peer an address to dial. A client hiding its address could only
  take part in half of it, so NMDC hubs are not connected to: the hub tab says
  "NMDC hubs are not connected to in Tor mode; use an ADC hub".
- **The reachability check and the address lookup.** They would measure this
  host rather than Tor, and tell a third party where it is.
  `ReachabilityCheckFailed` says `TorMode`.
- **UPnP** is off, as in passive mode.
- **NAT traversal.** It needs the real address and a local port that peers
  can reach.
- **The configured external address** is never announced. I4 is always
  `0.0.0.0`, so the hub fills in the exit it sees. I6 is never sent.

**Listening.** The peer port binds 127.0.0.1 only, with no IPv6 and no UDP.
Nothing is told to connect to it yet. It is where the onion service of phase 2
forwards to, and where the local hub stays reachable from this machine.

**Failing closed.** Where the Tor setting is not a usable address (empty, an
HTTP proxy, garbage), nothing connects: hubs report "Tor mode is on and the
Tor proxy in the settings is not a host:port; not connecting", and web
requests are not made. Nothing falls back to a direct connection.

**Changing mode.** Into Tor mode or out of it, every open hub connects again by
the new route, and peer connections are dropped, to be made again when asked.
A hub on the loopback or a private address cannot be reached through Tor, and
is refused before anything is sent.

**Front ends.** `NetworkMode::Tor` in the protocol header, `mode tor` in qdc,
and a fourth card on the Connection page. The card shows a "Tor proxy" field
and hides the port, UPnP, the reachability panel and the web proxy section.

**Tests.** `quickdc/core/test/exotic/tor.tcc` runs against a fake SOCKS5 server
that records what it is asked for and then plays the hub:

- a hub is asked for by name, with its own isolation key;
- an unusable setting connects nothing and says so;
- an NMDC hub is not connected to, through Tor or around it;
- a direct hub connection is let go when the mode changes, and an open hub is
  asked for again through Tor;
- Tor mode has an identity of its own, kept across switches and restarts;
- the peer port is loopback-only, without UDP;
- nothing is measured;
- web requests take Tor's route.

`networkmode.tcc`, `tst_bridge` (the crash route) and `tst_settings` (what the
page shows) cover the rest.

## Phase 2: an onion service

Being reachable without an address.

**The service** (`network/onionservice.h`). In Tor mode, while the peer port
listens, the core keeps an onion service through Tor's control port:

- `[Network] Tor control`, default 127.0.0.1:9051 (Tor Browser's is
  127.0.0.1:9151), and `[Network] Tor control password`.
- Authentication is whatever `PROTOCOLINFO` offers that we can do: none, the
  cookie file (the user must be allowed to read it; on Debian, be in the
  `debian-tor` group), or the password. SAFECOOKIE alone is not done.
- `ADD_ONION NEW:ED25519-V3 Port=<peer port>,127.0.0.1:<bound port>`. Tor's key
  is kept as `[Network] Onion key` and given back after that, so the address
  stays the same.
- The service is ephemeral: it lives as long as the control connection. When
  Tor lets go, the address is withdrawn and the connection is tried again
  every 30 seconds.
- `CoreStatus` carries `onion`, `onionPort` and `onionProblem`. The Connection
  page shows the address, or why there is none, under the Tor control fields.

**Protocol.** Two additions to the INF, only ever sent in Tor mode:

- `SU` gains `ONIO`: this client dials onion addresses.
- `OA` is our onion address, `<56 base32>.onion`, once Tor has made it. The
  port is the one a CTM names, as for I4.

A peer's `OA` is taken only if it is a v3 onion address, so a peer cannot have
us dial a host of its choosing through Tor. Who dials whom:

| Situation | What happens |
|---|---|
| We have an onion, the peer claims `ONIO` | Our CTM (or our answer to its RCM) names the onion's port; it dials our onion |
| A CTM from a peer with `OA`, we are in Tor mode | We dial its onion through Tor |
| A CTM from a peer without `OA` | We dial its I4 through an exit, as in phase 1 |
| Neither can be dialled | Not possible: traversal needs both addresses |

Other clients keep reaching a Tor user through the hub for search and chat,
and as a passive peer. An onion address is its own public key, so dialling one
authenticates the peer. That could replace KEYP for onion peers later.

**Tests.** `onionservice.tcc` against a fake control port (`faketor.h`, shared
with `tor.tcc`): a new key made and kept, a kept key reused, cookie and
password authentication, an unreadable cookie, a wrong or missing password,
Tor hanging up, no Tor, and the core keeping a service in Tor mode only.
`tor.tcc` plays a hub through the fake SOCKS port: the INF names our onion and
`ONIO`, a peer's onion is dialled rather than its address, an `OA` that is not
an onion is ignored, and an `ONIO` peer's RCM is answered with the onion port.

**Still to do: the local hub as an onion service.** `adcs://xxxx.onion:port`
is an address that can be shared without showing anyone where the hub is. The
hub has to accept users arriving from the loopback without giving them I4
127.0.0.1, and pass `OA` on.

## Phase 3: Tor included

Start and manage a `tor` process of our own with its own DataDirectory under
the profile, as OnionShare and Ricochet do, so Tor mode is one click. Most of
the work is packaging on three platforms and keeping `tor` updated. Embedding
Arti (Rust) is the alternative. It is in-process, but brings a Rust toolchain
into the build.

## Phase 4: end-to-end

A private Tor network (chutney) on the podman test networks, with
onion-to-onion and onion-to-clearnet transfers driven by `qdc`.

## Open questions

- The names `ONIO` and `OA`, and whether to propose them to the ADC
  extensions list before others ship anything.
- Nothing has been tried against a real Tor yet.
