# Distribution, CI/CD, updates and crash reporting

The plan agreed on 2026-11-26. Nothing below is built yet except where it says so.

## Decisions

| Subject | Decision |
|---|---|
| Platforms | Linux, macOS and Windows, started together; the first release waits for all three. |
| Oldest supported | Linux: Debian stable, now Debian 13 (glibc 2.41, GLIBCXX 3.4.33); the AppImage is built on Ubuntu 24.04 with its own compiler and uses the system's libstdc++. macOS 13.3, universal (arm64 and x86_64). Windows 10 1809, Qt 6.5's own floor. |
| Linux package | AppImage. The Flatpak (`packaging/flatpak`) and the Snap plan (`packaging/snap.md`) stay as they are, outside CI. |
| macOS package | `QuickDC.app` in a DMG (`packaging/macos/build.sh`). |
| Windows package | An Inno Setup installer around a `windeployqt` tree (Qt, OpenSSL, the MSVC runtime). |
| Signing | None for now. Every signing step is written but runs only when its secrets exist: Developer ID + notarisation on macOS, Azure Trusted Signing or an OV certificate on Windows. |
| CI host | GitHub Actions, on the public repositories of all five. |
| Cadence | A tag `vX.Y.Z` builds a release; master builds a nightly once a day when it changed. |
| Downloads | `download.quickdc.org`, pushed by CI over SSH to a deploy user confined to one directory (`rrsync`). |
| Updates | An updater of our own in the core, fully silent, the channel fixed by the package, a signed feed, an off switch in Settings. |
| Crash reports | Crashpad on all three platforms, uploading to `quickdc-crashd` at `crash.quickdc.org`: a receiver of our own that writes plain files, with no database, web interface or third-party service. Debug symbols are uploaded by CI and read offline by `quickdc-crashreport`. |
| Diagnostics | Crashes, non-fatal errors (assertions, failed checks, failed updates) and an anonymous daily usage ping. All of it only after a single opt-in at first run. |

## CI

- **Repositories:** `quickdc-qui`, `quickdc`, `samurai`, `libdrop-cpp` and `exotic` are public on GitHub. `.gitmodules` uses relative URLs (`../quickdc.git`), so a recursive clone finds the submodules beside the superproject.
- **Workflows:** each submodule keeps its own `.github/workflows/ci.yml`. The superproject gets its own, with these jobs:
  - `build` on ubuntu, macos and windows: configure, build, and run ctest without the `net` label. GUI tests run offscreen.
  - `sanitizers` on ubuntu (ASan/UBSan/LSan), as in the submodules.
  - `package (AppImage)` on ubuntu: the AppImage built as `package.yml` builds it and thrown away, so that a push which only fails with the packages' compiler and settings is seen before the nightly is.
  - `net` on ubuntu: the rootless-podman suite (`ctest -L net`). It runs nightly rather than per push, because it takes minutes and needs podman.
  - `package` on all three for nightlies and tags: AppImage, DMG and installer, plus debug symbols.
  - `publish`: signs the update feed entries and rsyncs to `download.quickdc.org`.
  - `symbols`: rsyncs each published build's Breakpad symbols to the crash server.
  - `crash-e2e`: sends a test crash to `quickdc-crashd` on the loopback and reads it back symbolicated.
- **Fuzzing:** `fuzz.yml` runs the fuzzers of `quickdc/core/test/fuzz` and `tests/fuzz` every night, ten minutes each, and keeps the inputs that reached something new. Logs and artifacts of a public repository are public, so it names the fuzzer that found something and encrypts the rest to `.github/fuzz-findings.pem`; the private key is on a machine of yours, as `~/quickdc-keys/fuzz-findings.key`. To run them here: configure with Clang, `-DQUICKDC_SANITIZE=ON -DQUICKDC_FUZZ=ON`, build the target `fuzzers`, and see `fuzz.sh`.
- **Toolchains:** on Linux, the AppImage is built on Ubuntu 24.04, older than Debian stable in both glibc and libstdc++, with `linuxdeploy` and its Qt plugin. CI checks that nothing in it needs more than Debian stable has. On macOS, Qt comes from `aqtinstall` and OpenSSL from vcpkg for both architectures, merged with lipo. On Windows, MSVC with `aqtinstall` Qt and OpenSSL from vcpkg. The AppImage links vcpkg's OpenSSL statically too, since Ubuntu 24.04's 3.0 has no ML-DSA; a build for a channel will not configure with OpenSSL older than 3.5.
- **Secrets on GitHub:** the deploy SSH key, and a second key for the crash server's symbols in an environment of its own. The update-signing key never goes to GitHub (see below). Signing certificates come later.

## Versions and channels

- **Versions:** a release is its tag. A nightly is `X.Y.Z~nightlyYYYYMMDD.HHMM.<sha>`, stamped with its commit's time in UTC so that every platform's build of a commit names it alike and two nightlies of one day are told apart. Nightlies before the time was added are `X.Y.Z~nightlyYYYYMMDD.<sha>`; a client from then reads `HHMM.<sha>` as the commit and orders by day.
- **Channels:** each package carries its channel as a build-time constant (`stable` or `nightly`). A hidden setting overrides it for testers. Nobody on stable gets a nightly.

## The updater

- **Where it lives:** in the core, as an Api feature (`CheckForUpdate`, events `UpdateAvailable`, `UpdateReady`, `UpdateFailed`), so qdc can drive and test it the way it does everything else. The GUI only shows that an update was applied.
- **Feed:** `https://download.quickdc.org/<channel>/<platform>.json` holds the version, the package URL, its size and SHA-256, and an Ed25519 and an ML-DSA-87 signature over all of that.
  - The public key is compiled into the app.
  - The private key stays on a machine of yours, never on the web server or on GitHub. CI produces unsigned feed entries, and a signing step run by you, or a dedicated offline signer, publishes them.
  - With no code signing, this signature is the only thing between a compromised server and every install, so it is not optional.
- **Behaviour (silent):**
  - It checks a few minutes after start and then daily, with jitter. It downloads in the background and verifies the size, hash and signature.
  - It installs on quit: the AppImage file is replaced in place, the `.app` bundle is swapped, and on Windows the installer runs with `/VERYSILENT`.
  - It never interrupts a running session. A failure becomes an `UpdateFailed` event (and a diagnostic, if opted in) and is retried on the next check.
- **Settings:** `[Updates] Enabled` (default on), shown on the Settings page; `[Updates] Channel` (hidden override).
- **Not chosen:** rollback and staged rollout. Silent installs with no rollback mean a broken release reaches every install, so the nightly channel and the release checklist have to carry that weight.

### The feed, as built (phase 5)

- **Where:** `<feed>/<channel>/<platform>.json`. `<feed>` is `[Updates] Feed`, by default `https://download.quickdc.org`; `<platform>` is `linux-x86_64`, `macos-universal` or `windows-x86_64`.
- **What:** one JSON object.

  ```json
  {
    "format": 1,
    "channel": "nightly",
    "platform": "linux-x86_64",
    "version": "0.1.1~nightly20261128.1a2b3c4",
    "url": "0.1.1~nightly20261128.1a2b3c4/QuickDC-0.1.1~nightly20261128.1a2b3c4-x86_64.AppImage",
    "size": 63350664,
    "sha256": "<64 lowercase hex digits>",
    "signature": "<128 lowercase hex digits>",
    "mldsa87": "<9254 lowercase hex digits>"
  }
  ```

  About 10 KB with both signatures. Builds before ML-DSA read at most 16 KB and
  ignore fields they do not know, so they go on checking the Ed25519 signature
  alone; later builds read up to 32 KB.

- **What is signed:** both signatures cover these lines, each ending in a line feed, not the JSON, so no serialiser has to agree with another about spacing or order:

  ```
  quickdc-update 1
  channel <channel>
  platform <platform>
  version <version>
  url <url>
  size <size in decimal>
  sha256 <sha256>
  ```

  The channel and platform are part of it, so a feed for one cannot be served as the feed for another.
- **The package's address:** relative to the feed's directory (`<feed>/<channel>/`) as above, or a full https URL. A relative one may not climb out of that directory. The address is signed as it is written.
- **Signing:** `quickdc/tools/update-feed` writes a signed feed from the private seeds (64 hex digits in a file each: `--seed` for Ed25519, `--mldsa-seed` for ML-DSA-87) and the package. `quickdc/tools/sign-feed.sh` does the same with OpenSSL's command line, 3.5 or newer for ML-DSA-87.
- **Why two:** ML-DSA-87 (FIPS 204) is the post-quantum signature CNSA 2.0 approves for signing software, and NSA's advisory of December 2026 lists EdDSA among the algorithms to move away from. Ed25519 stays beside it: builds before ML-DSA can check nothing else, and a forger has to break both.
- **What is refused:**
  - a signature that does not verify against the channel's key;
  - for a channel with an ML-DSA-87 key, a feed without that signature, or a build whose OpenSSL cannot check it;
  - a channel or platform other than the one asked for;
  - a version that is not newer than the running one, so there are no downgrades;
  - a package that is not https, or a relative one that climbs out of the feed's directory;
  - a download whose size or SHA-256 differs from the feed's.
- **Versions:** `X.Y.Z` releases and `X.Y.Z~nightlyYYYYMMDD.HHMM.<sha>` nightlies, ordered as Debian orders them: a nightly comes before the release of the same number. So after a release is tagged, `project(VERSION)` moves to the next number at once, or the nightlies that follow would be older than it. A build whose version has a `+` (a local build) has no channel and never updates.
- **Channels:** set by the package as a build-time constant (`QUICKDC_QUI_CHANNEL`): `stable` for a tag, `nightly` for a nightly, empty for anything else. `[Updates] Channel` overrides it for testers.
- **Keys:** each channel's public keys, Ed25519 and ML-DSA-87, are compiled into the core (`core/update/keys.cpp`). A channel without an ML-DSA-87 key yet takes Ed25519 alone; once it has one, its feeds need both. The nightly seeds are the `NIGHTLY_SIGNING_SEED` and `NIGHTLY_MLDSA_SEED` secrets of the `download` environment, so nightlies sign themselves, and the publish job will not run without the second once the nightly channel has that key. It signs ML-DSA-87 in a Debian 13 container, whose OpenSSL is 3.5: the image is pinned by digest, and the container that sees the seeds has no network. Before anything is uploaded, `quickdc/tools/verify-feed.sh` checks each signed feed against the keys in `keys.cpp`, so a seed that does not match its key stops the job rather than every install's updates; `release-feeds.sh` does the same. The stable seeds stay offline with whoever makes a release (`~/quickdc-keys/stable.seed` and `stable-mldsa.seed`, read by `packaging/release-feeds.sh`). The `test` channel's key belongs to the test suite, whose private half is committed, and is accepted only from a feed on the loopback, which only something already running on the machine can serve.
- **The package an update fetches:** the AppImage on Linux, the installer on Windows, and on macOS a zip of `QuickDC.app` (the DMG is for people, not for swapping a bundle).

### Making a release

1. `project(VERSION)` in `CMakeLists.txt` says the version, say `0.2.0`; tag that commit `v0.2.0` and push the tag. The packaging workflow builds the three packages and uploads them, with their unsigned feed entries, to `stable/0.2.0/`. No feed changes yet, so nobody is offered it.
2. Try the packages from `https://download.quickdc.org/stable/0.2.0/`.
3. On your own machine, with the stable key: `packaging/release-feeds.sh 0.2.0`. It takes the packages and their entries from the tag's CI run on GitHub rather than from the download server, checks that GitHub attests the packaging workflow built each from the tagged commit, compares each package with the one served, signs the entries, and uploads the three feeds. It needs `gh`, logged in, and the tag in your checkout, and has to be run while the run still has its artifacts, 14 days. Every stable install takes the update from then on.
4. Move `project(VERSION)` to the next number (`0.2.1`) straight away, so the nightlies that follow are newer than the release.

### What CI is trusted with

- **Actions:** every action is pinned to a commit, with its version in a comment, since a tag can be moved to other code. `install-qt-action` uses further actions by tag itself, which cannot be pinned from here; no job that holds a secret or can attest uses it.
- **Permissions:** the workflows' token can only read, but for the `attest` job, which can also state what the run built.
- **Attestations:** `attest` signs a provenance statement for each package and unsigned entry, and nothing is published without it. Anyone can check a package with `gh attestation verify <file> -R janvidar/quickdc-qui`.

### The download server

nginx serves `/web/download.quickdc.org` (`nightly/` and `stable/`), feeds with `Cache-Control: no-cache`, packages as immutable, and no dot-files. CI writes there as `deploy`, whose one key is held to `rrsync /web/download.quickdc.org`. `packaging/server/prune-nightlies.sh /web/download.quickdc.org 14`, from deploy's crontab, removes nightlies older than two weeks that no feed names.

## Crash reporting and diagnostics

- **Client:** sentry-native (MIT) with its Crashpad backend, fetched pinned by URL and SHA-256 when `QUICKDC_QUI_CRASH_REPORTS` is on, which only the package builds turn on. It is a CMake project, where Crashpad alone needs Chromium's gn. The handler (`crashpad_handler`) runs as a separate process beside the program from the first second of start, so a corrupted process can still be dumped. The client is `src/app/diagnostics.cpp`; the core knows nothing of it.
- **Where reports go:** `QUICKDC_QUI_CRASH_DSN`, from the `QUICKDC_CRASH_DSN` secret in CI. Without it, dumps stay in the local crash database and are never sent.
- **What a report carries:**
  - the minidump;
  - the version, channel, OS and a random install ID, created at opt-in and kept if reporting is turned off; deleting the setting makes a new one;
  - for non-fatal errors, a Sentry event with the message and a stack.
- **On the server:** no IP address is written anywhere, by nginx or by the receiver, and the client sends none.
- **What a report does not carry:** no logs, chat, nicknames or hub addresses beyond what happens to be in the minidump's memory. The opt-in text says that plainly.
- **Usage ping:** the sessions sentry-native records, one per run, carrying only the release, channel and install ID. It goes only from opted-in installs.
- **Consent:** one question in the first start's setup (`src/gui/setupview.cpp`), which defaults to no - an installation from before the setup goes through it once too, with its earlier answer shown; nothing at all is contacted until the setup is finished (the core's `[Setup] Done`). Turning it off later in Settings stops all reporting and deletes the pending dumps. A privacy notice on quickdc.org says what is sent, where it goes and how long it is kept; the GDPR applies.
- **Server:** `quickdc-crashd` (its own repository, `~/source/quickdc-crashd`) at `crash.quickdc.org`. It takes Sentry's minidump and envelope endpoints and writes files. CI uploads Breakpad `.sym` files for every published build, so `quickdc-crashreport` can symbolicate stacks offline. See below.

### The crash server, as designed (phase 6)

The protocol details below come from reading sentry-native 0.17.6's source.
quickdc-crashd's README marks the ones that still wait for a payload captured in CI
(the `crash-capture-*` and `crash-e2e` artifacts of the packaging workflow).

- **What arrives:**
  - **A crash.** `crashpad_handler` sends
    `POST /api/1/minidump/?sentry_client=sentry.native/0.17.6&sentry_key=<key>`: a
    gzipped multipart form with the minidump (`upload_file_minidump`), Crashpad's
    client `guid`, `__sentry-event` (MessagePack) and two empty breadcrumb files.
  - **A session.** sentry-native sends `POST /api/1/envelope/`, with the key in
    `X-Sentry-Auth`, uncompressed. There is one session per run, sent as it starts
    and again as it ends: at exit, or at the next start after a crash. QuickDC starts
    it itself, after setting the install ID, as sentry-native would otherwise send the
    start with an ID of its own.
  - **A non-fatal report**, such as a failed update, comes the same way.
- **What a crash's metadata holds** (`__sentry-event`):
  - `event_id` and `timestamp`;
  - `platform: native` and `level: fatal`;
  - `release` (`quickdc@<version>`);
  - `environment` (the channel: `nightly`, `stable` or `local`);
  - `user.id` (the install ID);
  - `contexts.os`: `name`, `version` and `build`. On Linux `build` is the kernel's
    build string, and `distribution_name`, `distribution_version` and
    `distribution_pretty_name` are added;
  - `contexts.trace`: `trace_id` and `span_id`, random for each run;
  - `sdk`: the name and version of sentry-native and its integrations.

  There is no host name, user name or address. The minidump itself holds the crashed
  process's memory (its stacks and what they point to, the environment strings
  included) and the paths of its loaded modules.
- **What a session holds:**
  - `sid`, random;
  - `did` (the install ID);
  - `status`, `errors`, `started` and `duration`;
  - `init`;
  - `attrs.release` and `attrs.environment`.
- **What a non-fatal report holds:** the message, the same release, environment,
  install ID and OS as a crash, and the loaded modules by path. There is no stack.
- **Client reports:** sentry-native may also send counts of events it discarded.
- **Where it is kept:** `/var/lib/quickdc-crashd` on the server:
  - `crashes/YYYY-MM-DD/<event-id>.dmp` and `.json` (the decoded event plus the time
    received);
  - `envelopes/YYYY-MM-DD.jsonl`, one envelope per line;
  - `processed/`, the report tool's summaries;
  - `symbols/`, the Breakpad symbols.

  None of it is under a web root, and nginx serves only the two API paths.
- **How long:** a daily timer deletes crashes, envelopes and summaries 90 days after
  they arrived. A nightly's symbols are deleted 90 days after they were uploaded, so a
  report that comes late from an old nightly may have none. The newest nightly's are
  kept whatever their age, and a release's until someone deletes them.
- **What is never stored:**
  - the IP address: nginx has no access or error log for the site and passes no
    forwarding headers, and the receiver logs none;
  - cookies;
  - Crashpad's `guid`, which is dropped;
  - the user's name in paths: `/home/<name>`, `/Users/<name>` and `C:\Users\<name>`
    are blanked in every event, breadcrumb and envelope before they are written, and
    in everything `quickdc-crashreport` prints or keeps.

  The minidump is the exception and is kept as sent.
- **Reading it:** `quickdc-crashreport crashes` walks new dumps with rust-minidump's
  `minidump-stackwalk` against the symbols and groups crashes by the top frames of
  the crashing thread. `quickdc-crashreport sessions` counts distinct install IDs per
  day, version and channel.
- **Symbols:** `packaging/symbols.sh` runs Mozilla's `dump_syms` (v2.3.9, pinned by
  SHA-256) in each package job:
  - Linux: the stripped `quickdc-qui` with `quickdc-qui.debug`;
  - macOS: `QuickDC.dSYM`, once per architecture;
  - Windows: `QuickDC.pdb`;
  - and the Crashpad handler on each.

  The `symbols` job rsyncs them, laid out as `<module>/<debug-id>/<module>.sym`, to
  `symbols/` as `deploy`, under a key of its own held there by `rrsync`. Its secrets,
  in the `symbols` environment, are `SYMBOLS_SSH_KEY`, `SYMBOLS_HOST` and
  `SYMBOLS_KNOWN_HOSTS`. Until they are set, the job warns and uploads nothing.

  A build's symbols are about 390 MB. Before them the job uploads a list of their
  paths, `builds/<channel>/<version>-<run>-<attempt>.txt`.
  `packaging/server/prune-symbols.sh`, daily from `deploy`'s crontab, removes what
  only old nightlies' lists name. Symbols in no list are kept, and a list it cannot
  rely on stops it before it removes anything. With `-s` it also keeps the store
  within a size, taking the oldest nightlies first and never the newest nightly, a
  release, or anything uploaded in the last day: the crontab line is
  `prune-symbols.sh -s 20G /var/lib/quickdc-crashd/symbols 90`. The upload is
  compressed only on the wire, so the store holds the symbols at their full size.
- **The end-to-end check:** `crash-e2e` builds an AppImage whose DSN is
  `http://<test key>@127.0.0.1:8095/1` and starts `quickdc-crashd` there. It crashes
  the build until a dump and a session have both arrived, then requires
  `quickdc-crashreport`'s stack to start in `src/app/main.cpp`. It runs once the
  repository variable `CRASHD_REPOSITORY` names quickdc-crashd's GitHub repository.

### The web proxy

`[Network] Web proxy` (Settings, Connection) is `http://` or `socks5://`, with `user:password@` before the host where the proxy needs it. Hub lists, updates and crash reports use it and never go around it. Hub and peer connections do not use it, and neither does the reachability check, which would measure the proxy.

- **Hub lists and updates** go through samurai (`core/network/webproxy.h`). A setting that is not a proxy address stops them, as a proxy that does not answer does. A change takes effect from the next download; one already under way finishes as it started.
- **Crash reports** go through samurai too, on every platform (`src/crash`). sentry-native sends its own with `src/app/crashtransport.cpp`, and Crashpad's handler, a process of its own, is built with `src/crash/crashpad_transport.cc` in place of its libcurl, NSURLSession or WinHTTP. Neither falls back to a direct connection. With a user name or password in the setting, reports wait on disk, since sentry-native would put them on the handler's command line, which other users can read. They wait too when it is not a proxy address (`src/core/webproxy.cpp`).
- **Changing it while QuickDC runs:** the handler keeps the proxy it was started with, so nothing more is sent until the next start, which also sends what waited - directly, if the proxy has been removed by then.
- **With no proxy set,** crash reports use the one that `https_proxy`, `HTTPS_PROXY`, `all_proxy` or `ALL_PROXY` names, and are not sent if samurai cannot use it. `no_proxy` is ignored. The proxy in the system's settings on macOS and Windows is not used, for these as for hub lists and updates, which do not use the environment's either.

## Phases

1. **Mirror and CI:** relative submodule URLs, the GitHub mirrors, and the superproject workflow building and testing on Linux and macOS.
2. **Windows port:**
   - get samurai (sockets, event loop, files, OpenSSL), libdrop-cpp, the core and the GUI building with MSVC;
   - get the test suite green on the windows runner;
   - the exotic tests and qdc come along, while the podman net tests stay Linux-only.

   This is the largest and least known piece of the plan.
3. **Packages:** AppImage, DMG and Inno Setup installer from CI, with debug symbols and nightly and tag triggers.
4. **Publishing:**
   - on the server: the deploy user, `rrsync`, and the directory layout on `download.quickdc.org`;
   - from CI: the rsync step and the feed generation;
   - the offline feed-signing step.
5. **Updater:** the Api, the per-platform install-on-quit, the Settings switch, and qdc scenarios against a local feed: verified, a bad signature refused, a hash mismatch refused, switched off.
6. **Crash reporting:** `quickdc-crashd` on `crash.quickdc.org`, Crashpad in all three builds, the opt-in, the symbol upload, and a test crash per platform from a hidden debug action.
7. **First release:** the version, release notes, privacy notice and download page.

## Open questions

- Where the offline update-signing key lives, and who runs the signing step for nightlies. A nightly that waits for a person is not nightly.

## Progress

- 2026-11-26, phase 1: public GitHub mirrors of all five repositories (history
  rewritten first so every commit carries janvidar@extatic.org), relative submodule
  URLs, and `.github/workflows/ci.yml` in the superproject: Ubuntu 24.04 and macOS 15
  build and test all ~1500 tests green, the sanitizer job is green, Windows builds
  and fails as expected, the podman net job runs nightly. Getting there fixed real
  bugs: chat layouts leaked when a feed closed; kqueue reported a refused connect
  as a plain disconnect, so NAT traversal gave up on macOS instead of dialling
  again; a proxy hanging up mid-handshake read as a reset; the settings page
  dropped a quick switch back to the previous mode; qdc's free ports were neither
  claimed nor kept out of the ephemeral range on macOS. Left for the user: whether
  to publish `drop` so the CI net job gets dropd. Known flake: samurai's socks5 hang-up test, seen once on
  macOS under the superproject's parallel ctest.
- 2026-11-27, phase 2: Windows builds with MSVC and runs the whole suite (1516 tests,
  qdc and its scenarios included, through Git's sh) green as a required job; samurai
  has a Windows job of its own (7 minutes, against 30 for the superproject). Left
  out there: samurai's poll() monitor tests and descriptors past FD_SETSIZE, the
  core's testdebug program, and the podman net tests (Linux only). Bugs the port
  found beyond Windows itself: a refused connect read as connected, IPv6 local
  ports read into a buffer too short for them, a handshake deadline test that its
  own pauses nearly filled. On Windows: TLS reads its files and the system's root
  store without OpenSSL's stdio, sockets shared for traversal, `%s` in timestamps,
  interfaces from GetAdaptersAddresses, CRLF in settings files.
- 2026-11-27, phase 3: `.github/workflows/package.yml` builds the AppImage (Ubuntu
  24.04 and its own GCC 13, for Debian stable and newer; Wayland and X11), a universal DMG
  (OpenSSL from vcpkg for both architectures at macOS 13.3, merged with lipo) and a
  per-user Inno Setup installer (`packaging/windows`), each with its debug symbols,
  and starts each once before keeping it. `packaging/version.sh` is the one version
  rule. A tag builds a release, the night a nightly when master moved, a manual run
  a nightly. Found on the way: a shipped build verified TLS against the build
  machine's certificate paths, so samurai now loads the keychain's roots on macOS
  and the distribution's bundle on Linux; Windows listed adapters without an
  address. Not yet exercised: a release tag. Not signed: macOS (Developer ID and
  notarisation) and Windows (Trusted Signing or an OV certificate) wait for secrets.
- 2026-11-27, phase 5: the updater, in the core (`core/update`): the feed format
  above, Ed25519 in samurai (RFC 8032's vectors), versions ordered as Debian orders
  them, the package fetched only when newer and kept only when it is the size and
  SHA-256 that was signed for, and installed as the program quits - the AppImage
  renamed over itself, the bundle swapped, the installer run silently. Settings has
  an Updates page with the one switch. qdc scenarios cover a good update, a forged
  signature, a package that is not what was signed, a feed for another channel, a
  package outside the feed's directory, a missing feed, one off the loopback for the
  test key, and updates turned off. Each package names its channel from its version
  and leaves its unsigned feed entry beside it. Left: the real stable and nightly
  keys (`core/update/keys.cpp`), and the signing and publishing of phase 4. The
  installs on macOS and Windows are written but have only been compiled; they want
  a run on each from a published feed. The download is held in memory (up to 512
  MB) rather than streamed to disk.
- 2026-11-27, phase 6, the client: sentry-native 0.17.6 with its Crashpad handler in
  all three packages (`src/app/diagnostics.cpp`), asked once at first start and off
  unless agreed to, with a Diagnostics page in Settings that deletes unsent reports
  when turned off. A failed update is reported as a warning. Each package's CI run
  crashes it on purpose (`--test-crash`) and checks that the handler left a
  minidump, which it does on Linux, macOS and Windows. Left for the server:
  GlitchTip at `crash.quickdc.org` with IP addresses not stored, its DSN as the
  `QUICKDC_CRASH_DSN` secret, and a step uploading each build's symbols.
- 2026-11-28, phase 6, the server: GlitchTip is replaced by `quickdc-crashd`, a
  receiver of our own in Go (standard library only), in a repository of its own. It
  writes minidumps, their decoded events and envelopes to plain files. The repository
  also holds `quickdc-crashreport` for reading them offline, and the nginx blocks,
  systemd units and 90-day prune for `crash.quickdc.org`. The packaging workflow keeps
  what each test crash left beside its dump, makes Breakpad symbols with `dump_syms`
  in every package job and uploads them for published builds, and has an end-to-end
  job against a loopback receiver. The wire format was read from sentry-native's
  source; a payload captured in CI has not confirmed it yet. Left for the owner:
  - DNS and a certificate for `crash.quickdc.org`;
  - the server account and data directory;
  - the DSN key and the `QUICKDC_CRASH_DSN` secret;
  - the `symbols` environment's key;
  - quickdc-crashd's GitHub repository and the `CRASHD_REPOSITORY` variable.
- 2026-12-01, phase 6, the client: crash reports go through samurai on every
  platform, from sentry-native and from Crashpad's handler, and libcurl is gone.
  Tried on Linux with the application itself: direct, through HTTP and SOCKS5
  proxies, and with the proxy down and back. macOS and Windows have not been built
  with it yet, and a package of each wants its handler tried.
- 2026-12-14, phase 6: the nightly of 5 December built all three packages with the
  samurai transport, and each one's crash test left a minidump. Its symbols were
  uploaded and it was published, with feeds signed with ML-DSA-87 as well as
  Ed25519. `crash.quickdc.org` answers, and the `QUICKDC_CRASH_DSN` secret and the
  `symbols` environment are in place. quickdc-crashd stays off GitHub for now, so
  `crash-e2e` is skipped. Only the Linux test client in quickdc-crashd has checked
  the wire format, and no handler on macOS or Windows has sent a report to a
  receiver yet: the crash test only looks for the dump.
