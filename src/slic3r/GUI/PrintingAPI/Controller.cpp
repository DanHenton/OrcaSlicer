#include "Controller.hpp"

#include "ConfigAccess.hpp"
#include "PlaterAccess.hpp"

#include <cctype>
#include <sstream>
#include <string>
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
    auto                     pos = qs.find("keys=");
    if (pos == std::string::npos)
        return out;
    auto val = qs.substr(pos + 5);
    auto amp = val.find('&');
    if (amp != std::string::npos)
        val.resize(amp);
    // Percent-decode commas so keys=a%2Cb works like MaxEllis.
    std::string decoded;
    decoded.reserve(val.size());
    auto hex = [](char c) {
        return c <= '9' ? c - '0' : (std::tolower(static_cast<unsigned char>(c)) - 'a' + 10);
    };
    for (size_t i = 0; i < val.size(); ++i) {
        if (val[i] == '%' && i + 2 < val.size() &&
            std::isxdigit(static_cast<unsigned char>(val[i + 1])) &&
            std::isxdigit(static_cast<unsigned char>(val[i + 2]))) {
            decoded.push_back(static_cast<char>(hex(val[i + 1]) * 16 + hex(val[i + 2])));
            i += 2;
        } else {
            decoded.push_back(val[i]);
        }
    }
    std::stringstream ss(decoded);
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
        try {
            return {200, status_json()};
        } catch (const std::exception &e) {
            return {503, {{"error", "ui_unavailable"}, {"detail", e.what()}}};
        }
    }

    if (req.method == "GET" && path == "/api/config") {
        auto keys = split_keys(query(req.target));
        try {
            auto body = get_config_json(keys);
            if (body.contains("error"))
                return {400, body};
            return {200, body};
        } catch (const std::exception &e) {
            return {503, {{"error", "ui_unavailable"}, {"detail", e.what()}}};
        }
    }

    if (req.method == "PUT" && path == "/api/config") {
        nlohmann::json body;
        try {
            body = nlohmann::json::parse(req.body.empty() ? "{}" : req.body);
        } catch (const nlohmann::json::parse_error &) {
            return {400, {{"error", "invalid_json"}}};
        }
        try {
            auto result = put_config_json(body);
            if (result.contains("error"))
                return {400, result};
            return {200, result};
        } catch (const std::exception &e) {
            return {503, {{"error", "ui_unavailable"}, {"detail", e.what()}}};
        }
    }

    if (path == "/api/presets") {
        if (req.method == "GET")
            return list_presets(query(req.target));
        if (req.method == "POST")
            return select_preset(req.body);
    }

    if (req.method == "POST" && path == "/api/model")
        return load_model(req.body);

    if (path == "/api/slice") {
        if (req.method == "POST")
            return slice_start(req.body);
        if (req.method == "GET")
            return slice_status();
    }

    if (req.method == "POST" && path == "/api/slice/cancel")
        return slice_cancel();

    if (req.method == "GET" && path == "/api/gcode")
        return get_gcode();

    if (req.method == "GET" && path == "/api/plate/render") {
        try {
            return plate_render();
        } catch (const std::exception &e) {
            return {503, {{"error", "ui_unavailable"}, {"detail", e.what()}}};
        }
    }

    if (req.method == "POST" && path == "/api/project/new") {
        try {
            return new_project(req.body);
        } catch (const std::exception &e) {
            return {503, {{"error", "ui_unavailable"}, {"detail", e.what()}}};
        }
    }

    if (req.method == "POST" && path == "/api/project/save") {
        try {
            return save_project(req.body);
        } catch (const std::exception &e) {
            return {503, {{"error", "ui_unavailable"}, {"detail", e.what()}}};
        }
    }

    if (req.method == "POST" && path == "/api/export/gcode") {
        try {
            return export_gcode_to_path(req.body);
        } catch (const std::exception &e) {
            return {503, {{"error", "ui_unavailable"}, {"detail", e.what()}}};
        }
    }

    if (req.method == "GET" && path == "/api/config/diff") {
        try {
            auto body = config_diff_json();
            if (body.contains("error"))
                return {400, body};
            return {200, body};
        } catch (const std::exception &e) {
            return {503, {{"error", "ui_unavailable"}, {"detail", e.what()}}};
        }
    }

    if (path == "/api/object/height_ranges") {
        if (req.method == "GET") {
            try {
                return get_height_ranges(query(req.target));
            } catch (const std::exception &e) {
                return {503, {{"error", "ui_unavailable"}, {"detail", e.what()}}};
            }
        }
        if (req.method == "PUT") {
            try {
                return put_height_ranges(req.body);
            } catch (const std::exception &e) {
                return {503, {{"error", "ui_unavailable"}, {"detail", e.what()}}};
            }
        }
    }

    return {404, {{"error", "not_found"}, {"path", path}}};
}

}}} // namespace Slic3r::GUI::PrintingAPI
