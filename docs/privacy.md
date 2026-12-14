# QuickDC privacy notice (draft)

Draft for quickdc.org, written from what the code and the servers do as of
December 2026. Items in **[brackets]** are for the owner to fill in or confirm
before publishing. `docs/distribution.md` holds the technical detail behind each
section.

---

## Who we are

QuickDC is a Direct Connect file-sharing client, developed by
**[name of the controller]**. For anything in this notice, write to
**[contact address]**.

This notice covers what QuickDC itself sends to servers run for the project:
`download.quickdc.org`, `drop.quickdc.org` and `crash.quickdc.org`. It also says
what goes to other parties when you use the program, which we do not control.

## In short

- QuickDC has no account and no tracking.
- Crash reports and a daily usage count are sent only if you say yes. The question
  is asked once, and its default answer is no.
- Update checks and the connection check are on by default. Each sends only what
  the request itself needs, and you can turn both off.
- What you share, say and search for goes to the hubs and people you connect to,
  never to us.

## What QuickDC sends, and to whom

### Update checks - download.quickdc.org

Packaged builds check for a new version between three and ten minutes after start,
then about once a day. The request fetches the feed for your channel (stable or
nightly) and platform, and, if there is a newer version, the package.

- **Sent:** the request itself, with a User-Agent of `QuickDC/<version>`. Like any
  web request, it reveals your IP address to the server.
- **Kept:** **[the download server's web log: whether it records IP addresses, and
  for how long]**.
- **Why:** to keep the program secure and up to date (legitimate interest). Turn it
  off under Settings → Updates.

### Connection check - drop.quickdc.org

To tell you whether other users can connect to you, QuickDC asks a reachability
server to try the ports it listens on. This happens in the automatic connection
mode, which is the default for a new installation. It can also be started from
Settings → Connection.

- **Sent:** the ports to try. The server connects back to your IP address, so it
  necessarily sees it.
- **Kept:** **[what the DROP server logs, if anything, and for how long]**.
- **Why:** to set the connection up so that transfers work (legitimate interest).
  The passive mode, and the advanced mode with the check off, contact no one.

In automatic mode QuickDC also asks your router, on your own network, to forward a
port (UPnP). That request does not leave your network.

### Crash reports and usage count - crash.quickdc.org (only if you agree)

QuickDC asks once, at first start, whether to send crash reports. If you say no,
nothing below is ever sent. You can change your answer under Settings →
Diagnostics. Turning it off stops all reporting and deletes reports that have not
been sent yet.

If you agree, QuickDC creates a random **install ID**. It does not identify you,
only an installation, and it is how reports from the same installation are told
apart.

**When QuickDC crashes**, it sends:

- a **minidump**: the state of the crashed program, meaning its threads' stacks
  and the memory they point to, the program's environment variables, and the paths
  of the libraries it had loaded. It is made to find the cause of the crash, but it
  can contain whatever the program had in memory at that moment, such as a nickname,
  a hub address or a file name;
- the QuickDC **version** and **channel**;
- the **install ID**;
- the **operating system**: its name, version and build. On Linux this includes the
  distribution's name and version;
- the time of the crash, a random report ID and random trace IDs, and the version of
  the crash-reporting library.

**For some errors that are not crashes**, such as a failed update, it sends a short
report: the error message, the same version, channel, install ID and OS details,
and the paths of the loaded libraries.

**Each time QuickDC runs**, it sends a usage count (a "session"):

- the install ID and a random session ID;
- the version and channel;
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

### Lists of public hubs - third parties

When you open the list of public hubs and the copy QuickDC holds is older than 12
hours, it downloads hub lists from `dchublist.org`, `te-home.net` and `hublist.eu`,
or from lists you have added yourself. These are not run by the project. They see
your IP address and the User-Agent `QuickDC/<version>`, under their own policies.

### Hubs and other users - third parties

Direct Connect is a peer-to-peer network, and using it means telling others about
yourself:

- the hubs you join see your IP address, nickname, description, share size and
  client version, and what you say and search for there;
- other users can see your nickname, share size and the files you share, and the
  ones you exchange files with see your IP address.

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
Send it to **[contact address]** and we will send or delete what we hold under it.
If you think we got this wrong, you may complain to your data protection authority
**[or name the lead authority, e.g. Datatilsynet]**.

## Where the servers are

**[hosting provider and the country the servers are in]**

## Changes

We will update this notice when QuickDC starts sending anything new, and say so in
the release notes. Last changed: **[date of publication]**.
