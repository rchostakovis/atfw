# atfw — Another Tiny Firewall

A small, default-deny firewall for Windows 10/11 (x64), built on the
**Windows Filtering Platform (WFP)**.

> **Status:** early development (milestone M8 — allowed executables are pinned by SHA-256; a changed executable loses its rule).
> The default-deny is *persistent*: when the service is stopped (and after a reboot, until it starts) the
> network is **blocked**; allow rules only apply while the service runs.
> To turn the firewall off, use `fw panic` (or `FwService.exe uninstall`).

## What it does

- **Blocks everything by default**, inbound and outbound, IPv4 and IPv6, and only lets through what is explicitly
  allowed (an *allowlist*).
- Tells **outbound** connections (local → internet) apart from **inbound** ones (internet → local). Replies to
  connections started locally are not affected, since WFP tracks the flow.
- Identifies the **program** or **Windows service** behind each connection. Rules combine
  *program + protocol + port*, and optionally a remote address.
- **Logs blocked connections**, so that a rule can be created straight from a block ("Allow" button).
- Ships with a small set of **default rules** (loopback, DHCP, essential ICMPv6, DNS, HTTP/HTTPS for detected
  browsers, SSH, passive FTP) and a **catalog** of optional rules (NTP, e-mail, ping, Remote Desktop, SSH server,
  SMB) that are off until the user turns them on.
- Runs alongside the built-in Windows Firewall.

## Architecture

```
┌──────────────┐  named pipe  ┌──────────────────┐     WFP API      ┌─────────┐
│  FwUI (C#)   │ ───────────▶ │ FwService (C++)  │ ───────────────▶ │  BFE /  │
│  user        │ ◀─────────── │ runs as SYSTEM   │ ◀── net events ─ │  WFP    │
└──────────────┘              │                  │                  └─────────┘
┌──────────────┐  named pipe  │  SQLite (rules   │
│  FwCli (C++) │ ───────────▶ │  + log)          │
└──────────────┘              └──────────────────┘
```

| Project | Language | Role |
|---|---|---|
| `FwCommon`  | C++20 | static library: GUIDs, WFP RAII wrappers, rule model, SQLite access, pipe protocol |
| `FwService` | C++20 | Windows service; the only component that creates or removes WFP filters |
| `FwCli`     | C++20 | command line tool (`fw.exe`): administration, testing and emergency recovery |
| `FwUI`      | C# / WPF (.NET 10) | tray app: block notifications (allow / don't allow), rules, denied programs, live block log, rule wizard, status |
| `FwTests`   | C++20 | unit tests for `FwCommon` (no admin rights or WFP needed): run `bin\x64\Debug\FwTests.exe` |

**Phase 1** (current) runs entirely in user mode: static WFP filters plus a log of what was blocked.
**Phase 2** (future) adds a WFP callout driver that holds unknown connections and asks the user in real time.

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
msbuild Firewall.slnx -restore -p:Configuration=Debug -p:Platform=x64
```

The C++ binaries (`fw.exe`, `FwService.exe`) end up in `bin\x64\<Configuration>\`. They link the C runtime
statically and only depend on Windows DLLs.

To get a single `FwUI.exe` that needs no .NET installed (for the VM):

```
dotnet publish FwUI/FwUI.csproj -c Release -p:Platform=x64 -r win-x64 --self-contained true -p:PublishSingleFile=true -p:IncludeNativeLibrariesForSelfExtract=true -p:EnableCompressionInSingleFile=true -o bin\x64\Release\FwUI-publish
```

## Usage (in a VM!)

From an elevated prompt ("Run as administrator"):

```
FwService.exe install          install and start the service (automatic start)
fw status                      service state, active rules, filters
fw list --all                  all rules
fw allow C:\path\app.exe tcp 443
fw enable "Ping (IPv4)"
fw events --follow             watch blocked connections
fw deny C:\path\app.exe        "don't allow": stays blocked, no more notifications
fw denied                      list denied programs
sc stop FwService              stop filtering
FwService.exe uninstall        remove the service
```

Reading (`status`, `list`, `events`, `denied`) and `deny`/`undeny` work from a normal prompt; rule changes require an elevated one.
Nothing is allowed out of the box except basic Windows networking (DHCP, DNS client, ICMPv6): every program is allowed explicitly.

## ⚠️ Safety

From milestone M1 on, this program creates filters that **block network traffic**. A wrong rule can cut the
machine off the network.

- **Always test in a virtual machine** (e.g. Hyper-V) and take a checkpoint before each test.
- WFP requires administrator rights.
- The default-deny is *persistent* (and also a boot-time filter); allow rules live in the service's dynamic
  session. Stopping or killing the service therefore **blocks everything** until it runs again (it restarts
  itself after a crash). `fw test-run` uses a *dynamic* session and only runs when the
  firewall is not installed.
- `fw panic` removes every filter created by the firewall (persistent and boot-time), even if the service is
  stopped or broken, stops the service and sets it to manual start.

## License

GNU General Public License v3.0 — see [LICENSE](LICENSE).
