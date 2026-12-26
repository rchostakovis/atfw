# atfw — Another Tiny Firewall

A small, default-deny firewall for Windows 10/11 (x64), built on the
**Windows Filtering Platform (WFP)**.

> **Status:** early development, version 0.0.1. Phase 1 (user mode) milestones M0–M8b (M5 dropped) are done
> and accepted in a VM. Progress and decisions: [docs/PROGRESSO.md](docs/PROGRESSO.md).
>
> The default-deny is *persistent*: when the service is stopped (and after a reboot, until it starts) the
> network is **blocked**. To turn the firewall off, use `atfw panic` (or `AtfwService.exe uninstall`).

**User guide:** [English](docs/manual/en.md) · [Português (Brasil)](docs/manual/pt-BR.md) ·
[Español](docs/manual/es.md). The installer also installs it as HTML (Start menu, and "User guide" in AtfwUI).

## What it does

- **Blocks everything by default**, inbound and outbound, IPv4 and IPv6, and only lets through what is explicitly
  allowed (an *allowlist*).
- Tells **outbound** connections (local → internet) apart from **inbound** ones (internet → local). Replies to
  connections started locally are not affected, since WFP tracks the flow.
- Identifies the **program** or **Windows service** behind each connection. Rules combine
  *program + protocol + port*, and optionally a remote address. A Windows service is identified by its own
  SID; for the few services configured without one, a `svc:` rule allows **any** service in `svchost.exe` on
  that protocol and port, and a warning says so.
- **Pins each allowed executable** by its exact path **and SHA-256**. The service watches the files: if an allowed
  executable changes (an update, or tampering), its rule is removed at once and the program is treated as unknown
  again. Moving it to another folder also counts as a different program.
- **Allows only while the service runs:** without the service nobody checks the executables, so nothing goes out.
- **Logs blocked connections** and shows a notification, so that a rule can be created straight from a block
  ("Allow") or the program silenced ("Don't allow").
- Ships with a minimal set of **default rules** for basic Windows networking (loopback, DHCP, DHCPv6, essential
  ICMPv6, DNS) and a **catalog** of optional rules (NTP, ping, Remote Desktop, SSH server, file sharing) that
  are off until the user turns them on. **No program is allowed out of the box**, not even the browser.
- Interface in English, Brazilian Portuguese and Spanish.
- Runs alongside the built-in Windows Firewall.

## Architecture

```
┌────────────────┐  named pipe  ┌────────────────────┐     WFP API      ┌─────────┐
│  AtfwUI (C#)   │ ───────────▶ │ AtfwService (C++)  │ ───────────────▶ │  BFE /  │
│  user          │ ◀─────────── │ runs as SYSTEM     │ ◀── net events ─ │  WFP    │
└────────────────┘              │                    │                  └─────────┘
┌────────────────┐  named pipe  │  SQLite (rules     │
│  AtfwCli (C++) │ ───────────▶ │  + log)            │
└────────────────┘              └────────────────────┘
```

| Project | Language | Role |
|---|---|---|
| `AtfwCommon`  | C++20 | static library: GUIDs, WFP RAII wrappers, rule model, SQLite access, pipe protocol |
| `AtfwService` | C++20 | Windows service; the only component that creates or removes WFP filters |
| `AtfwCli`     | C++20 | command line tool (`atfw.exe`): administration, testing and emergency recovery |
| `AtfwUI`      | C# / WPF (.NET 10) | tray app: block notifications (allow / don't allow), rules, denied programs, live block log, rule wizard, status. The tray icon is blue when connected to the service and grey when not |
| `AtfwTests`   | C++20 | unit tests for `AtfwCommon` (no admin rights or WFP needed): run `bin\x64\Debug\AtfwTests.exe` |

**Phase 1** (current) runs entirely in user mode: static WFP filters plus a log of what was blocked.
**Phase 2** (future) adds a WFP callout driver that holds unknown connections and asks the user in real time.

Rules, the block log and settings are kept in `%ProgramData%\atfw\atfw.db` (SQLite); the service log is
`%ProgramData%\atfw\service.log`. The folder is only accessible to SYSTEM and Administrators.

The full specification (in Portuguese) is in [docs/SPEC.md](docs/SPEC.md); progress, decisions and open
items are in [docs/PROGRESSO.md](docs/PROGRESSO.md).

## Requirements

- Visual Studio 2026 with the "Desktop development with C++" (v145 toolset) and ".NET desktop development" workloads
- Windows SDK 10.0 (targets Windows 10 1809 or later)
- .NET SDK 10
- **A git clone of vcpkg.** The copy bundled with Visual Studio will not work, because `vcpkg.json` uses
  `builtin-baseline`. Point `VCPKG_ROOT` at the clone, or put it in `C:\vcpkg`.

The C++ dependencies (`sqlite3`, `nlohmann-json`, triplet `x64-windows-static`) are installed automatically
by MSBuild into `vcpkg_installed\` on the first build.

## Building

Open `Firewall.slnx` in Visual Studio, or from a Developer Command Prompt:

```
msbuild Firewall.slnx -restore -m -p:Configuration=Release -p:Platform=x64
```

The C++ binaries (`atfw.exe`, `AtfwService.exe`, `AtfwTests.exe`) end up in `bin\x64\<Configuration>\`. They link
the C runtime statically and only depend on Windows DLLs. Warnings are treated as errors.

To get a single `AtfwUI.exe` that needs no .NET installed (for the VM):

```
dotnet publish AtfwUI/AtfwUI.csproj -c Release -p:Platform=x64 -r win-x64 --self-contained true -p:PublishSingleFile=true -p:IncludeNativeLibrariesForSelfExtract=true -p:EnableCompressionInSingleFile=true -o bin\x64\Release\AtfwUI-publish
```

### Version and icons

- The version and product details (name, author, copyright, URL) have a **single source**:
  `AtfwCommon\include\fwcommon\VersionInfo.h`. It feeds `atfw version`, the service log, the version resource of
  the C++ executables (`VersionInfo.rc2`) and AtfwUI (through `Directory.Build.props`). To release a new
  version, change only that file.
- The icons (`assets\icons\*.ico`) are generated by `tools\icons\make-icons.ps1`, with no extra tools:
  `powershell -ExecutionPolicy Bypass -File tools\icons\make-icons.ps1`.

## Usage (in a VM!)

From an elevated prompt ("Run as administrator"):

```
AtfwService.exe install          install and start the service (automatic start)
atfw status                      service state, active rules, filters, warnings
atfw list --all                  all rules (with the SHA-256 of each executable)
atfw allow C:\path\app.exe tcp 443
atfw allow svc:W32Time udp 123   allow a Windows service
atfw enable "Ping (IPv4)"        turn on a catalog rule
atfw disable <id|name>
atfw delete <id|name>
atfw events --follow             watch blocked connections
atfw deny C:\path\app.exe        "don't allow": stays blocked, no more notifications
atfw undeny C:\path\app.exe
atfw denied                      list denied programs
atfw lockdown                    block EVERYTHING, even allowed programs (rules are kept)
atfw lockdown off                back to normal (administrator)
atfw panic                       emergency: remove every firewall filter (the network comes back)
atfw version
AtfwService.exe uninstall        remove the service and its filters
```

Reading (`status`, `list`, `events`, `denied`, `version`) and `deny`/`undeny` work from a normal prompt; the
other commands require an elevated one. Run `atfw help` for every option.

Then start `AtfwUI.exe` (normal user): it sits in the tray and shows a notification for each blocked program.

**Stopping the service does not turn the firewall off:** with `sc stop AtfwService` the network is **blocked**.
Use `atfw panic` to get the network back.

**Upgrading from a build before the rename** (`fw.exe`, `FwService.exe`, `FwUI.exe`): run the old
`FwService.exe uninstall`, replace the files, then `AtfwService.exe install`. The rules database is kept.

## ⚠️ Safety

From milestone M1 on, this program creates filters that **block network traffic**. A wrong rule can cut the
machine off the network.

- **Always test in a virtual machine** (e.g. Hyper-V) and take a checkpoint before each test.
- WFP requires administrator rights.
- The default-deny is *persistent* (and also a boot-time filter); allow rules live in the service's dynamic
  session. Stopping or killing the service therefore **blocks everything** until it runs again (it restarts
  itself after a crash). `atfw test-run` uses a *dynamic* session and only runs when the
  firewall is not installed.
- `atfw panic` removes every filter created by the firewall (persistent and boot-time), even if the service is
  stopped or broken, stops the service and sets it to manual start.

## License

GNU General Public License v3.0 — see [LICENSE](LICENSE).
