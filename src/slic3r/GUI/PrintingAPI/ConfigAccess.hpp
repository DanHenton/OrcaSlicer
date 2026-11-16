#ifndef slic3r_PrintingAPI_ConfigAccess_hpp_
#define slic3r_PrintingAPI_ConfigAccess_hpp_

#include <nlohmann/json.hpp>
#include <string>
#include <vector>

namespace Slic3r { namespace GUI { namespace PrintingAPI {

bool is_refused_key(const std::string &key);

// Get/put merged print config on the UI thread. Refused keys never applied.
nlohmann::json get_config_json(const std::vector<std::string> &keys);
nlohmann::json put_config_json(const nlohmann::json &body);

}}} // namespace Slic3r::GUI::PrintingAPI

#endif
