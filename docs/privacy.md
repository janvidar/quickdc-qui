# QuickDC privacy notice (draft)

Draft for quickdc.org, written from what the code and the servers do as of
December 2026. Only the date of publication is left to fill in.
`docs/distribution.md` holds the technical detail behind each section.

---

## Who we are

QuickDC is a Direct Connect file-sharing client, developed by the QuickDC
project. For anything in this notice, write to privacy@quickdc.org.

This notice covers what QuickDC itself sends to servers run for the project:
`download.quickdc.org`, `drop.quickdc.org`, `crash.quickdc.org` and
`hublist.uhub.org`. It also says
what goes to other parties when you use the program, which we do not control.

## In short

- QuickDC has no account and no tracking.
- On its first start QuickDC contacts no one until you have been through its
  setup: how to connect (automatically, or only through Tor), updates, crash
  reports, and a nickname. An installation from before there was a setup goes
  through it once too, with what it had already chosen filled in.
- Crash reports and a daily usage count are sent only if you say yes. The question
  is asked in the setup, and its default answer is no.
- Update checks and the connection check are on unless you say otherwise in the
  setup. Each sends only what the request itself needs, and you can turn both off.
- What you share, say and search for goes to the hubs and people you connect to,
  never to us.

## What QuickDC sends, and to whom

### Update checks - download.quickdc.org

Packaged builds check for a new version between three and ten minutes after start,
then about once a day. The request fetches the feed for your channel (stable or
nightly) and platform, and, if there is a newer version, the package.

- **Sent:** the request itself, with a User-Agent of `QuickDC/<version>`. Like any
  web request, it reveals your IP address to the server.
- **Kept:** the web server's log records your IP address, the time and what was
  fetched. It is kept for 14 days and used only to deal with faults and abuse.
- **Why:** to keep the program secure and up to date (legitimate interest). Turn it
  off under Settings → Updates.

### Connection check - drop.quickdc.org

To tell you whether other users can connect to you, QuickDC asks a reachability
server to try the ports it listens on. This happens in the automatic connection
mode, which is one of the two the setup offers a new installation. It can also be
started from Settings → Connection.

- **Sent:** the ports to try. The server connects back to your IP address, so it
  necessarily sees it.
- **Kept:** nothing. The server keeps no record of who asked.
- **Why:** to set the connection up so that transfers work (legitimate interest).
  The passive mode, and the advanced mode with the check off, contact no one.

In automatic mode QuickDC also asks your router, on your own network, to forward a
port (UPnP). That request does not leave your network.

### Crash reports and usage count - crash.quickdc.org (only if you agree)

QuickDC asks once, in the setup at first start, whether to send crash reports. If you say no,
nothing below is ever sent. You can change your answer under Settings →
Diagnostics. Turning it off stops all reporting and deletes reports that have not
been sent yet.

If you agree, QuickDC creates a random **install ID**. It does not identify you,
only an installation, and it is how reports from the same installation are told
apart. It stays in QuickDC's settings if you turn reporting off, so reports sent
after you turn it on again carry the same ID. To start afresh, delete the
`Install ID` setting under `[Diagnostics]` in QuickDC's configuration file.

**When QuickDC crashes**, it sends:

- a **minidump**: the state of the crashed program, meaning its threads' stacks
  and the memory they point to, the program's environment variables, and the paths
  of the libraries it had loaded. It is made to find the cause of the crash, but it
  can contain whatever the program had in memory at that moment, such as a nickname,
  a hub address or a file name;
- the QuickDC **version** and **channel**;
- the **install ID**;
- the **language** your system is set to, such as `nb-NO`;
- the **operating system**: its name, version and build. On Linux this includes the
  distribution's name and version;
- the time of the crash, a random report ID and random trace IDs, and the version of
  the crash-reporting library.

**For some errors that are not crashes**, such as a failed update, it sends a short
report: the error message, the same version, channel, install ID, language and OS details,
and the paths of the loaded libraries.

**Each time QuickDC runs**, it sends a usage count (a "session"):

- the install ID and a random session ID;
- the version and channel;
- the language your system is set to, so that we know which translations are wanted;
- when the run started, how long it lasted, and whether it ended normally or in a
  crash.

The crash-reporting library may also send counts of reports it had to discard.

**What is never stored on our side:**

- your IP address: the web server keeps no log for crash.quickdc.org, and the
  receiver writes none;
- cookies: none are set;
- your user name in file paths: `/home/<name>`, `/Users/<name>` and
  `C:\Users\<name>` are blanked in everything written, except in the minidump
  itself, which is kept as sent.

**How long:** reports and usage counts are deleted automatically **90 days** after
they arrive. They are stored as files on the crash server, are not shared with
anyone, and are read only to fix bugs and count how many installations use each
version.

**Why:** your consent. You can withdraw it at any time under Settings →
Diagnostics.

Crash reports and update checks use the web proxy set under Settings →
Connection, if any. Without one set, they use the proxy named in the environment.
They never go around a proxy.

### List of public hubs - hublist.uhub.org

When you open the list of public hubs and the copy QuickDC holds is older than 12
hours, it downloads the list again.

- **Sent:** the request itself, with a User-Agent of `QuickDC/<version>`. Like any
  web request, it reveals your IP address to the server.
- **Kept:** the web server's log records your IP address, the time and what was
  fetched. It is kept for 14 days and used only to deal with faults and abuse.
- **Why:** to show you which hubs there are (legitimate interest). QuickDC never
  fetches it unless you open the list of public hubs.

Lists you add yourself are fetched the same way. Their servers are not run by the
project, and see your IP address under their own policies.

### Hubs and other users - third parties

Direct Connect is a peer-to-peer network, and using it means telling others about
yourself:

- the hubs you join see your IP address, nickname, description, share size and
  client version, and what you say and search for there;
- while you write in a hub's chat or a private conversation, the others in it can
  see that you are typing, though not what, if their client shows it. The hub passes
  this on. You can turn it off in Settings;
- other users can see your nickname, share size and the files you share, and the
  ones you exchange files with see your IP address.

Boards work the same way. A post is fetched from the users who hold it, and at
first that is only its author, so fetching a post tells them that you read it.
QuickDC fetches posts only when you open them, unless you turn on fetching ahead.
By default, in hubs kept as favourites, it offers the posts you have read to other
users.

All of this goes to the hubs and users themselves, not to the QuickDC project.
Each hub has its own rules.

## What stays on your computer

Your settings, the files you share, your download queue and history, and hub
favourites are kept only on your computer. Crash reports waiting to be sent are
kept there too, and are deleted if you turn reporting off.

## Your rights

Under the GDPR you may ask to see, correct or delete the data we hold about you,
or object to its use. We hold no name, email or IP address, so the only way to find
your crash reports or usage counts is by your install ID. It is the
`Install ID` setting under `[Diagnostics]` in QuickDC's configuration file.
Send it to privacy@quickdc.org and we will send or delete what we hold under it.
You may also complain to the data protection authority where you live.

## Where the servers are

The servers are run on DigitalOcean, in Frankfurt, Germany, inside the EU.

## Changes

We will update this notice when QuickDC starts sending anything new, and say so in
the release notes. Last changed: **[date of publication]**.
