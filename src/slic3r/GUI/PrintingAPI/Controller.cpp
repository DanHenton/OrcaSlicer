#include "Controller.hpp"

#include "ConfigAccess.hpp"

#include <sstream>
#include <vector>

namespace Slic3r { namespace GUI { namespace PrintingAPI {

namespace {

std::string path_only(const std::string &target)
{
    auto q = target.find('?');
    return q == std::string::npos ? target : target.substr(0, q);
}

std::string query(const std::string &target)
{
    auto q = target.find('?');
    return q == std::string::npos ? std::string() : target.substr(q + 1);
}

std::vector<std::string> split_keys(const std::string &qs)
{
    std::vector<std::string> out;
    // keys=a,b
    auto pos = qs.find("keys=");
    if (pos == std::string::npos)
        return out;
    auto val = qs.substr(pos + 5);
    auto amp = val.find('&');
    if (amp != std::string::npos)
        val.resize(amp);
    std::stringstream ss(val);
    std::string       item;
    while (std::getline(ss, item, ',')) {
        if (!item.empty())
            out.push_back(item);
    }
    return out;
}

} // namespace

Response Controller::handle(const Request &req)
{
    const std::string path = path_only(req.target);

    if (req.method == "GET" && path == "/api/status") {
        return {200, {{"ready", true},
                      {"plate", nlohmann::json::object()},
                      {"slice", {{"state", "idle"}}},
                      {"presets", nlohmann::json::object()},
                      {"_note", "PrintingAPI skeleton"}}};
    }

    if (req.method == "GET" && path == "/api/config") {
        auto keys = split_keys(query(req.target));
        return {200, get_config_json(keys)};
    }

    if (req.method == "PUT" && path == "/api/config") {
        nlohmann::json body;
        try {
            body = nlohmann::json::parse(req.body.empty() ? "{}" : req.body);
        } catch (const nlohmann::json::parse_error &) {
            return {400, {{"error", "invalid_json"}}};
        }
        auto result = put_config_json(body);
        if (result.contains("error"))
            return {400, result};
        return {200, result};
    }

    // P0/P1 route stubs — full Plater wiring in later commits.
    if (path == "/api/model" || path == "/api/slice" || path == "/api/slice/cancel" || path == "/api/gcode" ||
        path == "/api/presets" || path == "/api/plate/render" || path == "/api/project/save" ||
        path == "/api/export/gcode" || path == "/api/config/diff") {
        return {501, {{"error", "not_implemented"}, {"path", path}}};
    }

    return {404, {{"error", "not_found"}, {"path", path}}};
}

}}} // namespace Slic3r::GUI::PrintingAPI
