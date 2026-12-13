# atfw
Another Tiny Firewall — firewall para Windows 10/11 (x64) baseado na Windows Filtering Platform (WFP).

Especificação: [docs/SPEC.md](docs/SPEC.md).

## Estrutura

| Projeto | Linguagem | Descrição |
|---|---|---|
| `FwCommon`  | C++20 | lib estática: GUIDs, RAII da WFP, modelo de regras, SQLite, protocolo do pipe |
| `FwService` | C++20 | serviço Windows, único dono dos filtros WFP |
| `FwCli`     | C++20 | linha de comando (`fw.exe`) |
| `FwUI`      | C# / WPF (.NET 10) | interface gráfica |

## Pré-requisitos

- Visual Studio 2026 com a carga "Desenvolvimento para desktop com C++" (toolset v145) e ".NET desktop"
- Windows SDK 10.0
- .NET SDK 10
- **Um clone git do vcpkg** (o vcpkg embutido no VS não serve, porque o `vcpkg.json` usa `builtin-baseline`).
  Defina `VCPKG_ROOT` apontando para ele, ou deixe-o em `C:\vcpkg`.

As dependências C++ (`sqlite3`, `nlohmann-json`, triplet `x64-windows-static-md`) são instaladas automaticamente
pelo MSBuild em `vcpkg_installed\` no primeiro build.

## Compilar

Abra `Firewall.slnx` no Visual Studio, ou pela linha de comando:

```
msbuild Firewall.slnx -restore -p:Configuration=Debug -p:Platform=x64
```

Saída dos projetos C++: `bin\x64\<Configuração>\` (`fw.exe`, `FwService.exe`).

> ⚠️ A partir da etapa M1 o programa cria filtros que bloqueiam a rede. **Teste sempre em máquina virtual**
> com checkpoint (SPEC seção 12).
