# Printing fork notes

This repository is a **stock OrcaSlicer** fork used by [/Users/dan/Printing](https://github.com/DanHenton) (local path: Printing `tools/orca` submodule).

| Item | Value |
|------|--------|
| Upstream | [OrcaSlicer/OrcaSlicer](https://github.com/OrcaSlicer/OrcaSlicer) |
| Base tag | `v2.5.1` |
| Working branch | `printing-v2.5.1` |
| Reference only | [MaxEllis/OrcaSlicer](https://github.com/MaxEllis/OrcaSlicer) (`remote-api-250` / `v2.5.0-mcp.18`) — study, do not merge as parent |

We will add our own Remote API for the Printing HITL / full-slice workflow. MaxEllis is an example of where SoftFever must be hooked (server, prefs, plater, GUI thread)—not code we inherit wholesale.

**Build (macOS, local binary — no installer):**

```bash
./build_release_macos.sh -a arm64
open build/arm64/OrcaSlicer/OrcaSlicer.app
```

Strategy + reference map live in the Printing repo: `docs/orca-fork-strategy.md`, `docs/orca-remote-api-reference-map.md`.
