#include "ConfigAccess.hpp"

#include "GuiGate.hpp"

#include "slic3r/GUI/GUI_App.hpp"
#include "slic3r/GUI/Plater.hpp"
#include "slic3r/GUI/Tab.hpp"

#include "libslic3r/Config.hpp"
#include "libslic3r/PresetBundle.hpp"
#include "libslic3r/PrintConfig.hpp"

#include <array>
#include <mutex>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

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
    "slicing_pipeline_plugin",
    "plugins",
};

const std::vector<std::string> k_curated_keys = {
    "layer_height",
    "initial_layer_print_height",
    "wall_loops",
    "sparse_infill_density",
    "outer_wall_speed",
    "inner_wall_speed",
    "nozzle_temperature",
    "bed_temperature",
};

struct DiffBaseline
{
    std::mutex            mutex;
    nlohmann::json        values{nlohmann::json::object()};
    bool                  captured{false};
    std::set<std::string> watched; // curated + any keys successfully put this session
};

DiffBaseline &diff_baseline()
{
    static DiffBaseline b;
    return b;
}

void capture_baseline_unlocked(const nlohmann::json &snapshot)
{
    DiffBaseline &b = diff_baseline();
    if (b.captured)
        return;
    b.values   = snapshot;
    b.captured = true;
    for (auto it = snapshot.begin(); it != snapshot.end(); ++it)
        b.watched.insert(it.key());
}

bool ensure_baseline_captured()
{
    {
        std::lock_guard<std::mutex> lock(diff_baseline().mutex);
        if (diff_baseline().captured)
            return true;
    }
    nlohmann::json snap = get_config_json({});
    if (snap.contains("error"))
        return false;
    std::lock_guard<std::mutex> lock(diff_baseline().mutex);
    capture_baseline_unlocked(snap);
    return true;
}

bool ends_with(const std::string &s, const std::string &suf)
{
    return s.size() >= suf.size() && s.compare(s.size() - suf.size(), suf.size(), suf) == 0;
}

bool starts_with(const std::string &s, const std::string &pre)
{
    return s.size() >= pre.size() && s.compare(0, pre.size(), pre) == 0;
}

nlohmann::json option_to_json(const ConfigOption *opt)
{
    if (opt == nullptr)
        return nullptr;
    // Most-derived first: FloatOrPercent / Percent inherit ConfigOptionFloat.
    if (auto *v = dynamic_cast<const ConfigOptionFloatOrPercent *>(opt)) {
        if (v->percent)
            return nlohmann::json{{"value", v->value}, {"percent", true}};
        return v->value;
    }
    if (auto *v = dynamic_cast<const ConfigOptionPercent *>(opt))
        return v->value;
    if (auto *v = dynamic_cast<const ConfigOptionFloat *>(opt))
        return v->value;
    if (auto *v = dynamic_cast<const ConfigOptionInt *>(opt))
        return v->value;
    if (auto *v = dynamic_cast<const ConfigOptionBool *>(opt))
        return v->value;
    return opt->serialize();
}

std::string json_to_config_string(const nlohmann::json &v)
{
    if (v.is_string())
        return v.get<std::string>();
    if (v.is_boolean())
        return v.get<bool>() ? "1" : "0";
    if (v.is_number_integer())
        return std::to_string(v.get<long long>());
    if (v.is_number_float()) {
        std::ostringstream ss;
        ss << v.get<double>();
        return ss.str();
    }
    if (v.is_object() && v.contains("value") && v.contains("percent") && v["percent"].get<bool>()) {
        std::ostringstream ss;
        ss << v["value"].get<double>() << "%";
        return ss.str();
    }
    throw std::runtime_error("unsupported_value_type");
}

nlohmann::json read_keys(const DynamicPrintConfig &cfg, const std::vector<std::string> &keys)
{
    nlohmann::json out = nlohmann::json::object();
    for (const auto &k : keys) {
        if (cfg.option(k) == nullptr)
            out[k] = nullptr;
        else
            out[k] = option_to_json(cfg.option(k));
    }
    return out;
}

} // namespace

bool is_refused_key(const std::string &key)
{
    if (k_refused_exact.count(key))
        return true;
    // Template G-code keys; keep boolean toggles writable.
    if (ends_with(key, "_gcode") || ends_with(key, "_gcodes")) {
        if (key == "emit_machine_limits_to_gcode" || key == "high_precision_gcode" ||
            key == "skip_modified_gcodes")
            return false;
        return true;
    }
    if (starts_with(key, "printhost_"))
        return true;
    return false;
}

nlohmann::json get_config_json(const std::vector<std::string> &keys)
{
    // Capture by value: GuiGate may time out and unwind while CallAfter still runs.
    return GuiGate::run<nlohmann::json>([keys]() {
        PresetBundle *bundle = wxGetApp().preset_bundle;
        if (bundle == nullptr)
            return nlohmann::json{{"error", "bundle_unavailable"}};
        DynamicPrintConfig cfg = bundle->full_config_secure();
        if (keys.empty())
            return read_keys(cfg, k_curated_keys);
        return read_keys(cfg, keys);
    });
}

nlohmann::json put_config_json(const nlohmann::json &body)
{
    // Freeze session baseline before the first agent mutation so /api/config/diff
    // reports before/after vs the pre-HITL state (OpenAPI: last baseline).
    ensure_baseline_captured();

    nlohmann::json result = GuiGate::run<nlohmann::json>([body]() {
        if (!body.is_object())
            return nlohmann::json{{"error", "invalid_body"}};

        PresetBundle *bundle = wxGetApp().preset_bundle;
        Plater       *plater = wxGetApp().plater();
        if (bundle == nullptr)
            return nlohmann::json{{"error", "bundle_unavailable"}};

        struct Target
        {
            Preset::Type       type;
            DynamicPrintConfig cfg;
            bool               touched{false};
        };
        std::array<Target, 3> targets{{
            {Preset::TYPE_PRINT, bundle->prints.get_edited_preset().config, false},
            {Preset::TYPE_FILAMENT, bundle->filaments.get_edited_preset().config, false},
            {Preset::TYPE_PRINTER, bundle->printers.get_edited_preset().config, false},
        }};

        nlohmann::json previous = nlohmann::json::object();
        nlohmann::json applied  = nlohmann::json::object();
        nlohmann::json refused  = nlohmann::json::array();
        nlohmann::json errors   = nlohmann::json::object();

        for (auto it = body.begin(); it != body.end(); ++it) {
            const std::string key = it.key();
            if (is_refused_key(key)) {
                refused.push_back(key);
                continue;
            }
            Target *tgt = nullptr;
            for (auto &t : targets) {
                if (t.cfg.option(key) != nullptr) {
                    tgt = &t;
                    break;
                }
            }
            if (tgt == nullptr) {
                errors[key] = "unknown_key";
                continue;
            }
            try {
                previous[key] = option_to_json(tgt->cfg.option(key));
                const std::string sval = json_to_config_string(it.value());
                tgt->cfg.set_deserialize_strict(key, sval);
                applied[key] = option_to_json(tgt->cfg.option(key));
                tgt->touched  = true;
            } catch (const std::exception &e) {
                errors[key] = e.what();
            }
        }

        if (!refused.empty() && applied.empty() && errors.empty())
            return nlohmann::json{{"error", "refused"}, {"refused", refused}};
        if (!errors.empty() && applied.empty())
            return nlohmann::json{{"error", "invalid_values"}, {"errors", errors}, {"refused", refused}};

        // Apply only successfully staged keys (refused/unknown skipped).
        for (auto &t : targets) {
            if (!t.touched)
                continue;
            Tab *tab = wxGetApp().get_tab(t.type);
            if (tab == nullptr)
                return nlohmann::json{{"error", "tab_unavailable"}};
            tab->load_config(t.cfg);
            if (plater)
                plater->on_config_change(t.cfg);
        }

        nlohmann::json out = {{"previous", previous}, {"applied", applied}, {"refused", refused}};
        if (!errors.empty())
            out["errors"] = errors;
        return out;
    });

    if (result.contains("applied") && result["applied"].is_object()) {
        std::lock_guard<std::mutex> lock(diff_baseline().mutex);
        for (auto it = result["applied"].begin(); it != result["applied"].end(); ++it)
            diff_baseline().watched.insert(it.key());
    }
    return result;
}

nlohmann::json config_diff_json()
{
    if (!ensure_baseline_captured())
        return get_config_json({}); // surfaces bundle_unavailable etc.

    nlohmann::json        baseline;
    std::vector<std::string> keys;
    {
        std::lock_guard<std::mutex> lock(diff_baseline().mutex);
        baseline = diff_baseline().values;
        keys.assign(diff_baseline().watched.begin(), diff_baseline().watched.end());
    }
    if (keys.empty())
        keys = k_curated_keys;

    nlohmann::json current = get_config_json(keys);
    if (current.contains("error"))
        return current;

    nlohmann::json changed = nlohmann::json::object();
    for (auto it = current.begin(); it != current.end(); ++it) {
        const auto &key = it.key();
        if (!baseline.contains(key) || baseline[key] != it.value())
            changed[key] = it.value();
    }
    return {{"changed", changed}, {"baseline", baseline}};
}

}}} // namespace Slic3r::GUI::PrintingAPI
