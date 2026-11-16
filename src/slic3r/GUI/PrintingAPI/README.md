# PrintingAPI

Localhost HTTP API for the Printing fork (`/api/…`, Boost.Beast + nlohmann/json).

**Wired (P0):**
- Prefs + `GUI_App` start/stop lifecycle
- `Server` / `Controller` / `GuiGate` / `ConfigAccess` / `PlaterAccess`
- Live `GET /api/status`, `GET|PUT /api/config` (refusals for `post_process`, `*_gcode`, printhost secrets)
- Live `GET|POST /api/presets`, `POST /api/model`, `POST|GET /api/slice`, `POST /api/slice/cancel`, `GET /api/gcode`

**Still 501 (P1):** `/api/plate/render`, `/api/project/save`, `/api/export/gcode`, `/api/config/diff`

Do not change Orca branding. X1E-only. No Elegoo canvas work. No auto-send prints.
