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

**The local hub as an onion service (phase 2c).** In Tor mode with the local
hub on, the hub is an onion service of its own: `adc://xxxx.onion:port`, an
address that can be shared without saying where the hub is, or whose it is.

- A second `ADD_ONION` with a key of its own, kept as `[Local hub] Onion key`,
  on the configured port. `CoreStatus` carries `hubOnion`, `hubOnionPort` and
  `hubOnionProblem`; the Local hub page shows the address in Tor mode.
- **Doors.** The peer port serves both the hub and peers, so in Tor mode
  `DCServer` opens two more ports on the loopback, and each onion service
  delivers to one of its own (`peerDoor()`, `hubDoor()`). The peer door takes
  ADC peer connections only and the hub door hub logins only: neither onion
  leads to the other, so the hub's address does not give away its owner's
  peer onion, and the owner's does not lead to the hub. No reachability check
  is answered through either.
- **Users through Tor** arrive from the loopback, which says nothing about
  them. The hub marks them (`User::viaTor`) and gives them no address: I4, I6,
  U4 and U6 are dropped rather than filled in, nothing is banned or counted
  by address, the limit per address does not apply (the handshake and user
  limits do), and the loopback earns them nothing - not even in a build with
  `QUICKDC_ALLOW_LOOPBACK_AUTH`, which in Tor mode also no longer authorises
  peers by the loopback. Their `OA` is passed on like any other field.
- The owner joins over the loopback as before: in Tor mode a hub at a
  loopback address written out (127.0.0.0/8, ::1) is dialled directly, since
  nothing leaves the machine. A name such as `localhost` still goes through
  Tor, and a peer's address never gets this.
- Hubs at `.onion` addresses are not warned about as unencrypted: Tor
  encrypts to the address's key. An `adc://` one has an onion where other hubs
  have a padlock, in the header, the list of hubs and the hub lists; `adcs://`
  has TLS as well, and the padlock that goes with it.

**Tests.** `adchub.tcc`: users through Tor are not held to the limit per
address, get no address and no CT, and their OA is passed on. `tor.tcc`: each
door takes only its protocol, and a hub on the loopback is reached directly.
`torprocess.tcc`: the core keeps two onions with different keys, delivered to
their doors, and drops the hub's when the hub is turned off.

Checked against the real Tor network: two `qdc` cores, each with its own
bundled `tor`. One runs the hub and joins it; the other joins at the hub's
onion address, finds the first by its peer onion, searches, and downloads 3 MB
onion to onion, intact.

## Phase 3: Tor included

Tor mode is one click: QuickDC runs a Tor of its own (`network/torprocess.h`),
on by default (`[Network] Built-in Tor`). Turned off, the proxy and control
settings of phases 1 and 2 are used for a Tor already running.

**Which Tor.** The Tor Project's expert bundle, the same `tor` that Tor Browser
runs, unmodified. `packaging/tor/fetch.sh` downloads it for one platform and
checks it against a SHA-256 pinned in the script; the pins come from the
release's `sha256sums-signed-build.txt`, whose signature was checked against
the Tor Browser Developers key. Each package carries `tor` and the libraries it
loads, about 10 MB, plus its licences. Left out are the pluggable transports
(bridges are not offered yet) and the GeoIP files (a client needs them only to
exclude countries).

| Package | Where | Notes |
|---|---|---|
| AppImage | `usr/bin/tor/` | Its OpenSSL and libevent beside it, found by `LD_LIBRARY_PATH`, ahead of QuickDC's own OpenSSL |
| macOS | `Contents/MacOS/tor/` | `lipo` joins the two architectures; libevent by `@executable_path`; licences in `Contents/Resources/tor-licences` |
| Windows | `tor\` beside `QuickDC.exe` | A single `tor.exe` |

Distribution packages and Flatpak have none, and say so: Tor mode then needs
the box unticked and a Tor running. Neither does a build run from the build
tree, unless configured with `-DQUICKDC_QUI_BUNDLE_TOR=ON`, which runs the same
script after each link (`--keep`: only when the version stamp in `tor/` differs). This build of Tor is GPLv3, as QuickDC is.

**How it runs.** A child process, never in-process: a Tor that fails cannot
take QuickDC down, and it can be started again.

- Its directory is `tor/` in the profile, with `torrc` written afresh at each
  start, `data/` (0700) for Tor's state, and `tor.log`. What Tor says before
  its log is open goes to `tor.out`.
- `SocksPort` and `ControlPort` are `127.0.0.1:auto`. Tor writes the control
  port to a file, the core reads it, authenticates with the cookie, and asks
  for the SOCKS port.
- `TAKEOWNERSHIP` on the control connection, and `__OwningControllerProcess`
  for the time before it: Tor exits when QuickDC does, however QuickDC ends.
- Bootstrap progress comes from `STATUS_CLIENT` events. The SOCKS port is given
  to the routes only at 100%; before that nothing connects ("Tor mode is on and
  Tor is not connected yet"), and hubs are asked again once it has. The hub
  directory and the update check wait for it rather than failing, and are made
  as soon as it has connected (`webWaits()`). Meanwhile each list that would be
  fetched says what it waits for (`HubListSource::waiting`), and so does the hub
  browser's status line.
- The onion service is made through the same Tor, as soon as its control port
  is open.
- A Tor that exits or does not open its control port within 30 seconds is
  reported, and started again 10 seconds later. Leaving Tor mode stops it.
- `CoreStatus` carries `tor` (off, starting, connecting, ready, failed),
  `torProgress`, `torSummary` and `torProblem`, shown on the Connection page, and
  `torSocks` once ready.

**Waiting for it.** Until QuickDC's own Tor has connected, the window is covered
by how far it has come (`src/gui/torgate.h`), and nothing under it can be used:
no hub is joined, and links from outside are kept until it lifts. It is not what
holds the connections - the core does that, with or without a window. It comes
back if Tor goes, since every connection goes with it. "Connect another way" on
it is the way out where Tor never connects: automatic or passive mode (and
advanced where the settings say so), or a Tor already running on this computer.
With such a Tor there is no cover, since nothing says how far it has come.

**For one run.** `quickdc-qui --network-mode tor` (or `auto`, `passive`) puts a
mode in force over what the settings say, from before anything connects, and
writes nothing (`Core::Home::mode`, `Preferences::setModeForRun()`). It lasts
until the program quits or a mode is chosen on the Connection page or on the
cover; the first start's setup only decides later runs. A word that is no mode
is refused rather than ignored, as is starting it while QuickDC already runs,
and "Restart to update" starts the new version the same way.

Crash reports go through QuickDC's own Tor too, but not at once. The crash
handler is a process of its own, given its proxy on its command line when it
starts, and that Tor has no port before it connects and exits with a QuickDC
that crashed. So reporting starts only once Tor is ready, through `socks5h://`
and the port in `torSocks` (`src/app/diagnostics.cpp`); a crash's report is kept,
and the next run's handler sends it once that run's Tor has connected. A crash
before Tor connects is not reported, and a Tor that restarts with another port
holds reports until the next start.

**Tests.** `torprocess.tcc` runs `faketorprogram.cpp` in place of tor. That fake
takes the same arguments, writes the same files and answers the same control
commands, including `PROTOCOLINFO` and `ADD_ONION` so that the onion service is
made through it too. Covered: starting and connecting, the torrc, Tor exiting,
a missing program, a closed control connection, stopping, and the core running
it in Tor mode only.

Checked by hand against the real Tor network: a `qdc` core in Tor mode with the
bundled `tor` connects, makes its onion service, and its own peer port answers
`CSUP` when dialled at `xxxx.onion:port` through Tor. The AppImage starts the
`tor` inside it, connects, and Tor exits with it.

## Phase 4: end-to-end

**Leaks.** `cli_net_tor_leaks` (`ctest -L net`) runs a client in Tor mode on
the podman test networks, sealed: an nftables output chain in its container
lets nothing out but loopback and the Tor node's SOCKS port, and records where
everything else was going. Any entry fails the run and is named, as address,
protocol and port; a DNS query shows up as the container's name server on 53.

- The Tor network is `faketorprogram.cpp` twice. On the client it is the
  built-in Tor, started by QuickDC as the real one is, and its SOCKS port
  forwards to `FAKETOR_UPSTREAM`. On the wan, `faketor --exit` is the exit: it
  resolves names and connects, and logs every connection it was asked for.
- The hub is joined as `hub.test`, a name only the exit can resolve, so a
  lookup made on the client fails the scenario as well as the seal.
- The scenario (`cli/tests/net/tor-leaks.qdc`) joins, chats, searches,
  downloads from an active user, is browsed by it (which has the client dial
  back), and asks for everything that could go out on its own: a hub list, an
  update check, a reachability check, UPnP on, and a network change.
- The seal is checked to catch a leak: the same client in passive mode reports
  the hub's address and both name servers.

**Onion to onion.** `cli_net_tor_onions` puts two sealed clients in Tor mode
behind routers of their own. One runs the hub and joins it; the other joins at
the hub's onion address; they chat and download from each other, every
connection to an onion address, and neither seal records anything.

The fake exit carries onion services for this. A client's faketor offers each
`ADD_ONION` to the exit over a connection that says `SERVE <id>` and stays
open; for each connection asked for, the exit says `OPEN <ticket> <port>` on
it, and the client opens one back that says `ACCEPT <ticket>`, spliced to the
service's target on the loopback. Each fake service has a key and address of
its own per process, so two clients' onions do not collide.

## Open questions

- Updating the bundled Tor is a new QuickDC release. Tor Browser's cadence is
  about monthly; security releases should be followed promptly.
- Bridges (the pluggable transports) for networks that block Tor.

- The names `ONIO` and `OA`, and whether to propose them to the ADC
  extensions list before others ship anything.
