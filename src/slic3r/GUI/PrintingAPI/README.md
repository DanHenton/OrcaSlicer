# PrintingAPI

Localhost HTTP API for the Printing fork (`/api/…`, Boost.Beast + nlohmann/json).

**Default port: 13131** (stock `orcaslicer_mcp_plugin` uses 13130 — keep them separate).

**Wired (P0):**
- Prefs + `GUI_App` start/stop lifecycle
- `Server` / `Controller` / `GuiGate` / `ConfigAccess` / `PlaterAccess`
- Live `GET /api/status`, `GET|PUT /api/config` (refusals for `post_process`, `*_gcode`, printhost secrets)
- Live `GET|POST /api/presets`, `POST /api/model`, `POST|GET /api/slice`, `POST /api/slice/cancel`, `GET /api/gcode`

**Wired (P1):**
- Live `GET /api/plate/render` (PNG plate thumbnail)
- Live `POST /api/project/new` (fresh empty project + `project_id`; not a save)
- Live `POST /api/project/save` (absolute `.3mf` path; also sets live project title from path stem)
- Live `POST /api/export/gcode` (copy current slice gcode to absolute path)
- Live `GET /api/config/diff` (changed keys vs session baseline before first put)
- Live `GET|PUT /api/object/height_ranges` (per-object height-range modifiers; JSON)

Do not change Orca branding. X1E-only. No Elegoo canvas work. No auto-send prints.
