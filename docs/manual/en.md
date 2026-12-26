# User guide

**atfw (Another Tiny Firewall)** is a firewall for Windows 10 and 11 (64-bit) that **blocks every program until you allow it**. Nothing uses the network without your permission: you decide, program by program, who may connect.

> **Warning:** right after the installation, **no program reaches the network**, not even your web browser. This is on purpose. Read [Getting started](#getting-started) before installing.

## How atfw works

- **Blocks everything by default**, in both directions: what leaves this computer for the network (**outbound**) and what arrives from the network (**inbound**), over IPv4 and IPv6.
- **Only what a rule allows gets through.** A rule says which program may use the network, with which protocol (TCP, UDP, ICMP) and on which ports; it can also restrict the addresses.
- **Recognizes each program by the content of its file** (its SHA-256 fingerprint), not just by its name. If the file changes, through an update or tampering, the permission no longer applies and atfw asks again.
- **Tells you when it blocks** a program, so you can allow or deny it right there.
- Replies to connections this computer started get through automatically: allowing your browser's outbound traffic is enough for web pages to load.
- Works **alongside the Windows Firewall**, which stays on. A connection only gets through if both allow it.

atfw has three parts:

| Part | What it does |
|---|---|
| **AtfwService** | Windows service that enforces the rules. Always running, with no window. |
| **AtfwUI** | The icon in the notification area, the block notices and the rules window. |
| **atfw.exe** | The command line, for administration and emergencies. |

## Requirements

- Windows 10 or 11, 64-bit (x64).
- An **administrator** account to install and to create or change rules.

## Installation

1. Run the installer `atfw-setup-<version>.exe` and confirm the Windows permission prompt (UAC).
2. Choose the language. The language you choose also becomes the language of AtfwUI.
3. Read the license (GNU GPL v3) and accept it.
4. Choose the tasks:
   - **Start AtfwUI with Windows**: recommended, because AtfwUI is what shows the block notices.
   - **Add atfw.exe to the PATH**: lets you type `atfw` in any command prompt.
   - **Create a desktop shortcut**.
5. Read the **Before you install** notice and click **Install**.
6. At the end, leave **Open AtfwUI** checked.

atfw is installed in `C:\Program Files\atfw`. You cannot choose another folder: in `Program Files` only administrators can change the files, which protects the firewall.

## Getting started

As soon as the installation finishes, everything is blocked. To use the network again, allow the programs you use, one at a time:

1. Open your web browser and try to open a website.
2. The **Connection blocked** notice appears in the corner of the screen, with the name of the program and what it tried to do.
3. Click **Allow…**. The rule wizard opens, already filled in with a suggestion. For a browser: TCP, ports 80 and 443, with **Also allow UDP 443 (HTTP/3, QUIC)** checked. If the browser also tried to query DNS directly, **Also allow DNS (UDP 53)** is shown, checked.
4. Click **Allow** and confirm the Windows permission prompt (UAC).
5. Reload the page.

Repeat with the other programs that use the internet: e-mail, messengers, games, file sync. Each one shows its own notice the first time it tries to connect.

> **Tip:** in the first few days, open your usual programs one by one and allow what shows up. After that, notices become rare.

What already works without doing anything: the computer itself (loopback), getting an address on the network (DHCP, DHCPv6, ICMPv6) and name resolution (DNS). See [Rules that come with atfw](#rules-that-come-with-atfw).

## The notification area icon

The AtfwUI icon (a shield with a brick wall) sits next to the clock:

- **Blue**: connected to the service; the firewall is working and notices arrive.
- **Red**: you blocked everything. See [Block everything](#block-everything).
- **Orange**: you allowed everything. See [Allow everything](#allow-everything).
- **Grey**: no connection to the service. If the service is stopped, **the network is blocked**. See [Troubleshooting](#troubleshooting).

Double-click the icon to open the window. Right-click it for **Open**, **User guide**, **Block everything**, **Allow everything…**, **Back to normal** and **Exit**. Exit only closes AtfwUI: the firewall keeps working, but you no longer get the notices.

## The block notice

When a program tries to connect and there is no rule for it, the **Connection blocked** notice appears. It shows the program, the description and company the file itself declares (for example, "Background Task Host · Microsoft Corporation"), the path of its file and what it tried to do (for example, "connect to 203.0.113.10 (TCP 443)"). If the program tried several times, the notice shows how many.

> **Warning:** the description and company are written by whoever made the program, and atfw doesn't check them. A malicious program can claim to be "Microsoft". When in doubt, look at the file path: Windows programs live in `C:\Windows`. If it tried different destinations, it shows all of them, for example "Tried: TCP 443, UDP 443, UDP 53." The wizard opened by **Allow…** starts from the most useful attempt (web comes before DNS) and offers the others as options.

After you allow a program, its blocks that happened before the rule don't show another notice. If the program tries a destination the rule doesn't cover, a new notice appears.

| Button | What it does |
|---|---|
| **Allow…** | Opens the wizard to create a rule for the program. |
| **Don't allow** | The program stays blocked and **no longer shows notices**. It goes to the **Denied programs** list, where you can remove it later. |
| **Decide later** | Closes the notice. The same program will not show another notice for 30 minutes. |

If several programs are blocked at the same time, one notice appears at a time, with "+N waiting".

Not every block shows a notice. These don't:

- **inbound** connections (coming from the network);
- **Windows services** running inside `svchost.exe`, and the **System** process: see [Windows services](#windows-services);
- programs in the **Denied programs** list;
- connections to **multicast or broadcast** addresses (discovery of devices on the local network, such as mDNS, SSDP and LLMNR). They stay blocked; they just don't show a notice.

Every block, with or without a notice, appears in the **Blocks** tab. To turn notices off, clear **Show block notices** in the **Status** tab.

## The AtfwUI window

### Rules

All the rules, with name, direction, protocol, ports and programs. The **On** column shows whether the rule is in effect. There are four kinds of rules:

| Kind | What they are |
|---|---|
| **System** | The basics for the network to work (loopback, DHCP, ICMPv6). Disabling one of them can cut the network off, so atfw asks first. |
| **Default** | Enabled from the start (DNS). |
| **Catalog** | Ready to use but disabled: enable them only if you need them. |
| **User** | The ones you created. |

Buttons: **Enable / disable**, **New rule…**, **Edit…** and **Delete**. The rules that come with atfw (System, Default and Catalog) can only be enabled or disabled, not changed or deleted.

### Denied programs

The programs that got **Don't allow**. They stay blocked and show no notices. The list shows when each one was denied and how many blocks it has had since.

- **Allow…** opens the wizard to create a rule for the program; once saved, it leaves the list.
- **Remove from list** makes the next block show a notice again, without allowing the program.

### Blocks

The log of blocked connections, grouped by program and destination, with the program's description, how many times they happened and when the last one was. Select a line and click **Allow…** to create a rule from it, or **Don't allow** to deny the program. **Clear log** deletes the block log; rules and denied programs don't change.

### Status

The state of the service (running or stopped, version), how many rules are enabled, how many filters are applied in Windows, and any warnings from the service. The options are here too:

- **Show block notices (Allow / Don't allow)**;
- **Start with Windows (in the tray), for this user**;
- **Language**: English, Português (Brasil) or Español;
- **Shortcut to block everything**.

## Block everything

If something looks wrong (a suspicious program, a possible virus), cut off the network for **all** programs at once, including the allowed ones:

- press **Ctrl+Alt+Shift+B**, from any program; or
- click **Block everything**, at the top of the AtfwUI window or in the icon's menu (right-click).

The block takes effect at once, without asking for permission. The icon turns red and the block notices stop; whatever is blocked still shows up in the **Blocks** tab. Only traffic inside the computer itself continues.

To go back, click **Back to normal** and confirm the Windows permission prompt (UAC). Your rules are not deleted and apply again as before. The block **stays on after a restart**, until you go back to normal.

The shortcut only blocks, it never allows, and it only works while AtfwUI is running (the icon next to the clock). To change it or turn it off, use **Shortcut to block everything** in the **Status** tab.

## Allow everything

To find out whether atfw is what is getting in a program's way, or to sort something out quickly, you can allow everything for a while: click **Allow everything…**, at the top of the AtfwUI window or in the icon's menu, confirm, and accept the Windows permission prompt (UAC).

> **Warning:** with everything allowed, **atfw does not protect the computer**: any program, even a malicious one, uses the network without a rule and without notices. Only Windows Firewall still applies. Use it for as short a time as possible.

The icon turns orange. To go back, click **Back to normal**; your rules apply again as before. If you forget, atfw goes back to normal by itself when the computer restarts. The [Block everything](#block-everything) shortcut also works while everything is allowed.

## Creating and changing rules

The rule wizard opens from **Allow…** in the notice, **Allow…** in the Blocks tab, and **New rule…** or **Edit…** in the Rules tab.

| Field | What it means |
|---|---|
| **Name** | A name so you can recognize the rule. |
| **Program** | **File (.exe)**: a specific program (recommended). **Windows service**: the service's short name, for example `wuauserv`. **Any program**: discouraged, because any program, including malware, could use the rule. |
| **Direction** | **Outbound** (this computer → network), **Inbound** (network → this computer) or **Both**. |
| **Protocol** | TCP, UDP, TCP and UDP, ICMP, ICMPv6 or Any. |
| **Remote ports** | For outbound: the server's ports (for example `443`). |
| **Local ports** | For inbound: the ports on this computer that receive the connection. |
| **ICMP types** | For ICMP and ICMPv6: the message types (for example `8` for ping). |
| **Remote addresses** | Optional: limits the rule to certain addresses. |

Accepted formats:

- Ports: `443`, `80, 443` or `1024-65535`. Empty = any port.
- Addresses: `192.168.1.10`, `10.0.0.0/8` or `2001:db8::/32`, separated by commas. Empty = any address.

To save, Windows asks for administrator permission (UAC). Denying a program (**Don't allow**) and removing it from the denied list don't.

## Rules that come with atfw

Enabled from the installation:

| Rule | Kind | What it allows |
|---|---|---|
| Loopback | System | Traffic inside the computer itself (127.0.0.1, ::1). |
| DHCP (out and in) | System | Getting an IPv4 address on the network. |
| DHCPv6 | System | Getting an IPv6 address on the network. |
| Essential ICMPv6 | System | Error messages and neighbor discovery; IPv6 does not work without them. |
| DNS | Default | Name resolution by the Windows DNS client (Dnscache service). |

From the catalog, disabled until you enable them in the Rules tab:

| Rule | What it allows |
|---|---|
| NTP (time) | Setting the clock through the Windows Time service (UDP 123). |
| Ping (IPv4) and Ping (IPv6) | Using the `ping` command. |
| Remote Desktop | Accepting Remote Desktop connections to this computer (TCP 3389). |
| SSH server | Accepting SSH connections (OpenSSH Server, TCP 22). |
| File sharing (SMB) | Accepting access to this computer's shared folders (TCP 445). |

No program is allowed out of the box: not the browser, not Windows Update.

## When a program is updated

atfw stores the fingerprint (SHA-256) of each allowed program and watches the file. When it changes, for example in a browser update:

- the program is taken out of the rule (if it was the rule's only program, the rule is deleted);
- on its next connection attempt, the block notice appears again;
- just allow it again.

This stops a tampered program from using the permission of the original. Moving a program to another folder also counts as a different program.

Browsers and other programs that update themselves will ask to be allowed again after each update.

## Windows services

Many Windows services run inside the same program, `svchost.exe`. Their blocks **don't show notices** (there would be many, and they would be unclear), but they appear in the **Blocks** tab.

To allow a service, create a rule with **Program: Windows service** and the service's short name. Some examples:

| For | Services |
|---|---|
| Windows Update | `wuauserv`, `BITS` and `DoSvc` (Delivery Optimization) |
| Clock | `W32Time`: just enable the **NTP (time)** catalog rule |

To find a service's name, open **Task Manager**, **Services** tab: the first column is the short name.

Some services have no identity of their own in Windows. For them, the rule allows **any** service in `svchost.exe` on that protocol and port, and atfw shows a warning in the Status tab.

## Command line

`atfw.exe` does from the command line what AtfwUI does. If you checked the PATH task during installation, type `atfw` in any command prompt; otherwise, use the full path: `"C:\Program Files\atfw\atfw.exe"`.

| Command | What it does |
|---|---|
| `atfw status` | Service state, enabled rules and filters. |
| `atfw list` | Enabled rules (`--all`: all of them, with each program's SHA-256). |
| `atfw events` | Latest blocks (`--last 100`, `--follow` to keep watching). |
| `atfw allow <program> <protocol> <ports>` | Creates a rule. Options: `--in` (inbound), `--remote <addresses>`, `--name <name>`. |
| `atfw enable <id or name>` | Enables a rule. |
| `atfw disable <id or name>` | Disables a rule. |
| `atfw delete <id or name>` | Deletes a rule you created. |
| `atfw deny <program>` | Denies a program (no notices). |
| `atfw undeny <program>` | Removes a program from the denied list. |
| `atfw denied` | Lists the denied programs. |
| `atfw lockdown` | Blocks everything, even allowed programs. See [Block everything](#block-everything). |
| `atfw lockdown off` | Back to normal. |
| `atfw panic` | Emergency: turns the firewall off. See below. |
| `atfw version` | Program versions. |
| `atfw help` | Every option. |

In `allow`, the program can be the path to an `.exe`, `svc:<service>` (a Windows service), `system` (the System process) or `any` (any program). Examples:

```
atfw allow "C:\Program Files\Mozilla Firefox\firefox.exe" tcp 80,443
atfw allow svc:wuauserv tcp 80,443
atfw enable "Ping (IPv4)"
```

The commands that change rules (`allow`, `enable`, `disable`, `delete`), `lockdown off` and `panic` require an **administrator** prompt (right-click "Command Prompt" → **Run as administrator**). The read-only commands, `deny`/`undeny` and `lockdown` work from a normal prompt.

## Emergency: the computer has no network

If the icon is red, click **Back to normal**. If nothing can connect and you can't fix it from AtfwUI, turn the firewall off. In an **administrator** prompt:

```
"C:\Program Files\atfw\atfw.exe" panic
```

This stops the service, keeps it from starting again by itself and removes every atfw filter. The network comes back at once. The rules are not deleted.

To turn the firewall back on, also in an administrator prompt:

```
sc config AtfwService start= auto
sc start AtfwService
```

> **Warning:** stopping the service (for example with `sc stop AtfwService`) does **not** turn the firewall off: with the service stopped, **everything is blocked**, because nobody checks the programs. To turn it off, always use `atfw panic`.

## Updating and uninstalling

**Updating:** run the installer of the new version. Rules, denied programs and options are kept. While the files are replaced, the network is blocked for a few seconds. The installer does not install an older version over a newer one.

**Uninstalling:** in **Settings → Apps**, choose **Another Tiny Firewall** → **Uninstall**. Uninstalling removes the service and every filter, and the network goes back to normal. At the end, it asks whether to also delete the rules and logs: answer **No** to keep them for a future installation.

## Where the data is kept

| File | Contents |
|---|---|
| `C:\ProgramData\atfw\atfw.db` | Rules, denied programs, block log and settings. |
| `C:\ProgramData\atfw\service.log` | The service's log, useful to diagnose problems. |

Only Windows (SYSTEM) and administrators can access the folder.

## Troubleshooting

**The icon is grey.** AtfwUI is not connected to the service. Open the **Status** tab: if the service is not running, the network is blocked. In an administrator prompt, run `sc start AtfwService`. If it doesn't start, check `service.log` and, if you need the network, use `atfw panic`.

**I allowed the program and it is still blocked.** Look at the **Blocks** tab: it probably uses another protocol or port. Change the rule, or create another one from the block with **Allow…**. Browsers also use UDP 443 (QUIC).

**A program is suddenly blocked again.** It was updated and its file changed. Allow it again. See [When a program is updated](#when-a-program-is-updated).

**No notice appears for a program.** It may be in **Denied programs**, be a Windows service (`svchost.exe`), or notices may be turned off in the **Status** tab. There are no notices for inbound connections either. In every case, the block appears in the **Blocks** tab.

**Windows Update doesn't work.** Allow the `wuauserv`, `BITS` and `DoSvc` services. See [Windows services](#windows-services).

**Ping doesn't work.** Enable the **Ping (IPv4)** or **Ping (IPv6)** catalog rule.

**The Windows clock doesn't sync.** Enable the **NTP (time)** catalog rule.

**I want to turn the firewall off for a while.** Use [Allow everything](#allow-everything), which goes back to normal by itself on restart. To turn the firewall off completely, use `atfw panic` and, to turn it back on, the commands in [Emergency](#emergency-the-computer-has-no-network).

## License

atfw is free software, distributed under the **GNU GPL v3** license. The license text is in `C:\Program Files\atfw\LICENSE.txt`.

Source code, news and bug reports: <https://github.com/rchostakovis/atfw>
