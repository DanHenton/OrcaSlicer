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

}}} // namespace Slic3r::GUI::PrintingAPI

#endif
