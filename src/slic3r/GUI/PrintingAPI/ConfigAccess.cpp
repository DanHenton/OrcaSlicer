#include "ConfigAccess.hpp"

#include "GuiGate.hpp"

#include <set>

namespace Slic3r { namespace GUI { namespace PrintingAPI {

namespace {

const std::set<std::string> k_refused_exact = {
    "post_process",
    "printer_model",
    "printer_technology",
    "filename_format",
    "print_host",
    "printhost_apikey",
    "printhost_user",
    "printhost_password",
    "host_type",
    "printer_agent",
};

bool ends_with(const std::string &s, const std::string &suf)
{
    return s.size() >= suf.size() && s.compare(s.size() - suf.size(), suf.size(), suf) == 0;
}

bool starts_with(const std::string &s, const std::string &pre)
{
    return s.size() >= pre.size() && s.compare(0, pre.size(), pre) == 0;
}

} // namespace

bool is_refused_key(const std::string &key)
{
    if (k_refused_exact.count(key))
        return true;
    if (ends_with(key, "_gcode"))
        return true;
    if (starts_with(key, "printhost_"))
        return true;
    return false;
}

nlohmann::json get_config_json(const std::vector<std::string> &keys)
{
    // Skeleton: full DynamicPrintConfig bridge lands with Plater wiring.
    return GuiGate::run<nlohmann::json>([&keys]() {
        nlohmann::json out = nlohmann::json::object();
        for (const auto &k : keys)
            out[k] = nullptr;
        out["_note"] = "PrintingAPI ConfigAccess skeleton — wire to Plater config";
        return out;
    });
}

nlohmann::json put_config_json(const nlohmann::json &body)
{
    return GuiGate::run<nlohmann::json>([body]() {
        nlohmann::json previous = nlohmann::json::object();
        nlohmann::json applied  = nlohmann::json::object();
        nlohmann::json refused  = nlohmann::json::array();
        if (!body.is_object())
            return nlohmann::json{{"error", "invalid_body"}};
        for (auto it = body.begin(); it != body.end(); ++it) {
            const std::string key = it.key();
            if (is_refused_key(key)) {
                refused.push_back(key);
                continue;
            }
            previous[key] = nullptr;
            applied[key]  = it.value();
        }
        if (!refused.empty() && applied.empty())
            return nlohmann::json{{"error", "refused"}, {"refused", refused}};
        return nlohmann::json{{"previous", previous}, {"applied", applied}, {"refused", refused}};
    });
}

}}} // namespace Slic3r::GUI::PrintingAPI
