#ifndef slic3r_PrintingAPI_PlaterAccess_hpp_
#define slic3r_PrintingAPI_PlaterAccess_hpp_

#include "Controller.hpp"

#include <nlohmann/json.hpp>
#include <string>

namespace Slic3r { namespace GUI { namespace PrintingAPI {

// Live Plater / preset helpers for P0 routes (UI thread via GuiGate).
nlohmann::json status_json();

Response load_model(const std::string &body);
Response list_presets(const std::string &query);
Response select_preset(const std::string &body);

Response slice_start(const std::string &body);
Response slice_status();
Response slice_cancel();

Response get_gcode();

// P1 HITL: plate PNG, project 3MF save, gcode file export, fresh empty project.
Response plate_render();
Response save_project(const std::string &body);
Response export_gcode_to_path(const std::string &body);
Response new_project(const std::string &body);

// Per-object height ranges (print Z from bed); GET query object_index=, PUT JSON body.
Response get_height_ranges(const std::string &query);
Response put_height_ranges(const std::string &body);

}}} // namespace Slic3r::GUI::PrintingAPI

#endif
