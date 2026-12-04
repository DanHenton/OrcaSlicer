#include "PlaterAccess.hpp"

#include "GuiGate.hpp"

#include "slic3r/GUI/BackgroundSlicingProcess.hpp"
#include "slic3r/GUI/Camera.hpp"
#include "slic3r/GUI/GLCanvas3D.hpp"
#include "slic3r/GUI/GUI_App.hpp"
#include "slic3r/GUI/PartPlate.hpp"
#include "slic3r/GUI/Plater.hpp"
#include "slic3r/GUI/Tab.hpp"

#include "libslic3r/Config.hpp"
#include "libslic3r/Format/ProjectStrategy.hpp"
#include "libslic3r/GCode/GCodeProcessor.hpp"
#include "libslic3r/GCode/ThumbnailData.hpp"
#include "libslic3r/GCode/Thumbnails.hpp"
#include "libslic3r/Model.hpp"
#include "libslic3r/PresetBundle.hpp"
#include "libslic3r/PrintConfig.hpp"
#include "libslic3r/Slicing.hpp"
#include "libslic3r/Utils.hpp"

#include "slic3r/GUI/GUI_ObjectList.hpp"

#include <boost/algorithm/string.hpp>
#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>
#include <boost/uuid/uuid.hpp>
#include <boost/uuid/uuid_generators.hpp>
#include <boost/uuid/uuid_io.hpp>

#include <mutex>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace Slic3r { namespace GUI { namespace PrintingAPI {

namespace {

struct SliceTracker
{
    std::mutex  mutex;
    std::string state{"idle"}; // idle | running | done | error | cancelled
    std::string error;
    double      progress{0.0};
};

SliceTracker &tracker()
{
    static SliceTracker t;
    return t;
}

struct SessionProject
{
    std::mutex  mutex;
    std::string project_id;
};

SessionProject &session_project()
{
    static SessionProject s;
    return s;
}

std::string make_project_id()
{
    return to_string(boost::uuids::random_generator()());
}

std::string current_project_id()
{
    std::lock_guard<std::mutex> lock(session_project().mutex);
    return session_project().project_id;
}

void set_session_project_id(const std::string &id)
{
    std::lock_guard<std::mutex> lock(session_project().mutex);
    session_project().project_id = id;
}

void set_tracker(const std::string &state, double progress = 0.0, const std::string &error = {})
{
    std::lock_guard<std::mutex> lock(tracker().mutex);
    tracker().state    = state;
    tracker().progress = progress;
    tracker().error    = error;
}

std::string tracker_state()
{
    std::lock_guard<std::mutex> lock(tracker().mutex);
    return tracker().state;
}

bool ends_with_ci(std::string s, const std::string &suf)
{
    boost::algorithm::to_lower(s);
    return s.size() >= suf.size() && s.compare(s.size() - suf.size(), suf.size(), suf) == 0;
}

std::string query_param(const std::string &qs, const std::string &key)
{
    const std::string needle = key + "=";
    auto              pos    = qs.find(needle);
    if (pos == std::string::npos)
        return {};
    auto val = qs.substr(pos + needle.size());
    auto amp = val.find('&');
    if (amp != std::string::npos)
        val.resize(amp);
    return val;
}

PresetCollection *collection_for_type(PresetBundle *bundle, const std::string &type)
{
    if (type == "machine")
        return &bundle->printers;
    if (type == "filament")
        return &bundle->filaments;
    if (type == "process")
        return &bundle->prints;
    return nullptr;
}

Preset::Type preset_type_for(const std::string &type)
{
    if (type == "machine")
        return Preset::TYPE_PRINTER;
    if (type == "filament")
        return Preset::TYPE_FILAMENT;
    return Preset::TYPE_PRINT;
}

nlohmann::json refresh_slice_from_plater()
{
    Plater *plater = wxGetApp().plater();
    if (plater == nullptr)
        return {{"state", "idle"}, {"mode", "complete"}};

    const bool slicing = plater->is_background_process_slicing();
    PartPlate *plate   = plater->get_partplate_list().get_curr_plate();
    const bool valid   = plate && plate->is_slice_result_valid();

    std::string st = tracker_state();
    if (slicing) {
        set_tracker("running", 50.0);
        st = "running";
    } else if (st == "running") {
        if (valid) {
            set_tracker("done", 100.0);
            st = "done";
        } else {
            set_tracker("error", -1.0, "slice_not_started");
            st = "error";
        }
    } else if (st == "idle" && valid) {
        // Slice completed outside the API (GUI Slice button).
        set_tracker("done", 100.0);
        st = "done";
    }

    nlohmann::json body = {{"state", st}, {"mode", "complete"}};
    {
        std::lock_guard<std::mutex> lock(tracker().mutex);
        if (tracker().progress >= 0)
            body["progress"] = tracker().progress;
        if (!tracker().error.empty())
            body["error"] = tracker().error;
    }
    if (st == "done" && plate) {
        body["stats"] = {{"slice_result_valid", true}};
        if (auto *res = plate->get_slice_result(); res && !res->filename.empty())
            body["stats"]["gcode_path"] = res->filename;
    }
    return body;
}

} // namespace

nlohmann::json status_json()
{
    return GuiGate::run<nlohmann::json>([]() {
        nlohmann::json out;
        Plater        *plater = wxGetApp().plater();
        PresetBundle  *bundle = wxGetApp().preset_bundle;
        const bool     ready  = plater != nullptr && bundle != nullptr && wxGetApp().initialized();
        out["ready"]          = ready;
        {
            const std::string pid = current_project_id();
            if (!pid.empty())
                out["project_id"] = pid;
            else
                out["project_id"] = nullptr;
        }

        nlohmann::json plate = nlohmann::json::object();
        nlohmann::json objects = nlohmann::json::array();
        if (plater) {
            for (const ModelObject *mo : plater->model().objects) {
                auto sz = mo->bounding_box_exact().size();
                objects.push_back({{"name", mo->name}, {"size_mm", {sz.x(), sz.y(), sz.z()}}});
            }
            PartPlateList &plates = plater->get_partplate_list();
            PartPlate     *curr   = plates.get_curr_plate();
            plate["object_count"] = objects.size();
            plate["objects"]      = objects;
            plate["plate_count"]  = plates.get_plate_count();
            plate["current"]      = plates.get_curr_plate_index();
            plate["slice_result_valid"] = curr && curr->is_slice_result_valid();
        }
        out["plate"] = plate;

        nlohmann::json presets = nlohmann::json::object();
        if (bundle) {
            presets["machine"]  = bundle->printers.get_selected_preset_name();
            presets["filament"] = bundle->filaments.get_selected_preset_name();
            presets["process"]  = bundle->prints.get_selected_preset_name();
        }
        out["presets"] = presets;

        // Keep slice summary aligned with GET /api/slice.
        out["slice"] = refresh_slice_from_plater();
        return out;
    });
}

Response load_model(const std::string &body)
{
    nlohmann::json in;
    try {
        in = nlohmann::json::parse(body.empty() ? "{}" : body);
    } catch (const nlohmann::json::parse_error &) {
        return {400, {{"error", "invalid_json"}}};
    }
    if (!in.is_object() || !in.contains("path") || !in["path"].is_string())
        return {400, {{"error", "missing_path"}}};
    const std::string path = in["path"].get<std::string>();

    if (!(ends_with_ci(path, ".stl") || ends_with_ci(path, ".obj") || ends_with_ci(path, ".3mf") ||
          ends_with_ci(path, ".step") || ends_with_ci(path, ".stp")))
        return {400, {{"error", "unsupported_format"}}};

    nlohmann::json result = GuiGate::run<nlohmann::json>([path]() {
        if (!boost::filesystem::exists(path))
            return nlohmann::json{{"error", "file_not_found"}, {"path", path}};
        Plater *plater = wxGetApp().plater();
        if (plater == nullptr)
            return nlohmann::json{{"error", "plater_unavailable"}};

        Plater::TakeSnapshot snapshot(plater, "PrintingAPI Import Object");
        std::vector<size_t>  idxs =
            plater->load_files(std::vector<boost::filesystem::path>{boost::filesystem::path(path)},
                               LoadStrategy::LoadModel);
        if (idxs.empty())
            return nlohmann::json{{"error", "load_failed"}, {"path", path}};

        set_tracker("idle");
        nlohmann::json objects = nlohmann::json::array();
        for (size_t i : idxs) {
            const ModelObject *mo = plater->model().objects[i];
            auto               sz = mo->bounding_box_exact().size();
            objects.push_back({{"index", i}, {"name", mo->name}, {"size_mm", {sz.x(), sz.y(), sz.z()}}});
        }
        return nlohmann::json{{"loaded", path}, {"objects", objects}};
    },
                                                         /*timeout_s=*/120);

    if (result.contains("error")) {
        const std::string err = result["error"].get<std::string>();
        if (err == "file_not_found")
            return {404, result};
        return {400, result};
    }
    return {200, result};
}

Response list_presets(const std::string &query)
{
    std::string type = query_param(query, "type");
    if (type.empty())
        type = "filament";
    if (type != "machine" && type != "filament" && type != "process")
        return {400, {{"error", "invalid_type"}}};

    nlohmann::json result = GuiGate::run<nlohmann::json>([type]() {
        PresetBundle *bundle = wxGetApp().preset_bundle;
        if (bundle == nullptr)
            return nlohmann::json{{"error", "bundle_unavailable"}};
        PresetCollection *coll = collection_for_type(bundle, type);
        nlohmann::json    names = nlohmann::json::array();
        for (const Preset &p : coll->get_presets()) {
            if (p.is_visible)
                names.push_back(p.name);
        }
        return nlohmann::json{{"type", type}, {"names", names}};
    });
    if (result.contains("error"))
        return {400, result};
    return {200, result};
}

Response select_preset(const std::string &body)
{
    nlohmann::json in;
    try {
        in = nlohmann::json::parse(body.empty() ? "{}" : body);
    } catch (const nlohmann::json::parse_error &) {
        return {400, {{"error", "invalid_json"}}};
    }
    if (!in.is_object() || !in.contains("type") || !in.contains("name") || !in["type"].is_string() ||
        !in["name"].is_string())
        return {400, {{"error", "missing_type_or_name"}}};

    const std::string type = in["type"].get<std::string>();
    const std::string name = in["name"].get<std::string>();
    if (type != "machine" && type != "filament" && type != "process")
        return {400, {{"error", "invalid_type"}}};

    nlohmann::json result = GuiGate::run<nlohmann::json>([type, name]() {
        PresetBundle *bundle = wxGetApp().preset_bundle;
        if (bundle == nullptr)
            return nlohmann::json{{"error", "bundle_unavailable"}};
        PresetCollection *coll = collection_for_type(bundle, type);
        if (coll->find_preset(name) == nullptr)
            return nlohmann::json{{"error", "unknown_preset"}, {"type", type}, {"name", name}};

        Tab *tab = wxGetApp().get_tab(preset_type_for(type));
        if (tab == nullptr)
            return nlohmann::json{{"error", "tab_unavailable"}};
        const bool ok = tab->select_preset(name, false, "", /*force_select=*/true, /*force_no_transfer=*/true);
        if (!ok)
            return nlohmann::json{{"error", "select_failed"}, {"type", type}, {"name", name}};

        set_tracker("idle");
        return nlohmann::json{{"selected",
                               {{"machine", bundle->printers.get_selected_preset_name()},
                                {"filament", bundle->filaments.get_selected_preset_name()},
                                {"process", bundle->prints.get_selected_preset_name()}}}};
    });
    if (result.contains("error"))
        return {400, result};
    return {200, result};
}

Response slice_start(const std::string & /*body*/)
{
    nlohmann::json result = GuiGate::run<nlohmann::json>([]() {
        Plater *plater = wxGetApp().plater();
        if (plater == nullptr)
            return nlohmann::json{{"error", "plater_unavailable"}};
        if (tracker_state() == "running" || plater->is_background_process_slicing())
            return nlohmann::json{{"error", "already_slicing"}};
        if (plater->model().objects.empty())
            return nlohmann::json{{"error", "nothing_to_slice"}};

        plater->update(false, /*force_background_processing_update=*/true);
        PartPlate *plate = plater->get_partplate_list().get_curr_plate();
        if (plate && plate->is_slice_result_valid()) {
            set_tracker("done", 100.0);
            return nlohmann::json{{"started", false}, {"already_valid", true}, {"mode", "complete"}, {"state", "done"}};
        }

        set_tracker("running", 0.0);
        plater->reslice();
        if (!plater->is_background_process_slicing()) {
            if (plate && plate->is_slice_result_valid()) {
                set_tracker("done", 100.0);
                return nlohmann::json{
                    {"started", false}, {"already_valid", true}, {"mode", "complete"}, {"state", "done"}};
            }
            set_tracker("error", -1.0, "slice_not_started");
            return nlohmann::json{{"error", "slice_not_started"}};
        }
        return nlohmann::json{{"started", true}, {"mode", "complete"}, {"state", "running"}};
    });

    if (result.contains("error")) {
        if (result["error"] == "already_slicing")
            return {409, result};
        return {400, result};
    }
    if (result.value("already_valid", false))
        return {200, result};
    return {202, result};
}

Response slice_status()
{
    try {
        nlohmann::json body = GuiGate::run<nlohmann::json>([]() { return refresh_slice_from_plater(); });
        return {200, body};
    } catch (const std::exception &e) {
        // Polling must stay light: on UI timeout, return last tracker state.
        std::lock_guard<std::mutex> lock(tracker().mutex);
        return {200,
                {{"state", tracker().state},
                 {"mode", "complete"},
                 {"progress", tracker().progress},
                 {"error", std::string(e.what())}}};
    }
}

Response slice_cancel()
{
    nlohmann::json result = GuiGate::run<nlohmann::json>([]() {
        Plater *plater = wxGetApp().plater();
        const bool was_running =
            tracker_state() == "running" || (plater && plater->is_background_process_slicing());
        if (plater)
            plater->background_process().stop();
        if (was_running)
            set_tracker("cancelled", -1.0, "cancelled");
        return nlohmann::json{{"cancelled", was_running}, {"state", tracker_state()}};
    });
    return {200, result};
}

Response get_gcode()
{
    nlohmann::json meta = GuiGate::run<nlohmann::json>([]() {
        Plater *plater = wxGetApp().plater();
        if (plater == nullptr)
            return nlohmann::json{{"error", "plater_unavailable"}};
        PartPlate *plate = plater->get_partplate_list().get_curr_plate();
        if (!plate || !plate->is_slice_result_valid())
            return nlohmann::json{{"error", "no_slice"}};
        GCodeProcessorResult *res = plate->get_slice_result();
        if (res == nullptr || res->filename.empty())
            return nlohmann::json{{"error", "no_slice"}};
        return nlohmann::json{{"path", res->filename}};
    });
    if (meta.contains("error"))
        return {409, meta};

    const std::string path = meta["path"].get<std::string>();
    boost::nowide::ifstream f(path, std::ios::binary);
    if (!f)
        return {500, {{"error", "gcode_file_missing"}, {"path", path}}};
    std::ostringstream ss;
    ss << f.rdbuf();
    Response r;
    r.status           = 200;
    r.raw_body         = ss.str();
    r.raw_content_type = "text/plain; charset=utf-8";
    return r;
}

Response plate_render()
{
    struct Outcome
    {
        std::string error;
        std::string png;
    };

    Outcome outcome = GuiGate::run<Outcome>(
        []() {
            Outcome out;
            Plater *plater = wxGetApp().plater();
            if (plater == nullptr) {
                out.error = "plater_unavailable";
                return out;
            }
            GLCanvas3D *canvas = plater->get_view3D_canvas3D();
            if (canvas == nullptr) {
                out.error = "canvas_unavailable";
                return out;
            }

            PartPlateList &plates = plater->get_partplate_list();
            const int      idx    = plates.get_curr_plate_index();
            PartPlate     *plate  = plates.get_curr_plate();
            if (plate == nullptr) {
                out.error = "plate_unavailable";
                return out;
            }

            plater->update_plate_thumbnails(idx, /*force_update=*/true);
            if (!plate->thumbnail_data.is_valid()) {
                ThumbnailsParams params{{}, false, true, true, true, idx};
                canvas->render_thumbnail(plate->thumbnail_data, PartPlate::plate_thumbnail_width,
                                         PartPlate::plate_thumbnail_height, params, Camera::EType::Ortho);
            }
            if (!plate->thumbnail_data.is_valid()) {
                out.error = "render_failed";
                return out;
            }

            auto compressed =
                GCodeThumbnails::compress_thumbnail(plate->thumbnail_data, GCodeThumbnailsFormat::PNG);
            if (!compressed || compressed->data == nullptr || compressed->size == 0) {
                out.error = "png_encode_failed";
                return out;
            }
            out.png.assign(static_cast<const char *>(compressed->data), compressed->size);
            return out;
        },
        /*timeout_s=*/120);

    if (!outcome.error.empty())
        return {500, {{"error", outcome.error}}};

    Response r;
    r.status           = 200;
    r.raw_body         = std::move(outcome.png);
    r.raw_content_type = "image/png";
    return r;
}

Response save_project(const std::string &body)
{
    nlohmann::json in;
    try {
        in = nlohmann::json::parse(body.empty() ? "{}" : body);
    } catch (const nlohmann::json::parse_error &) {
        return {400, {{"error", "invalid_json"}}};
    }
    if (!in.is_object() || !in.contains("path") || !in["path"].is_string())
        return {400, {{"error", "missing_path"}}};
    const std::string path = in["path"].get<std::string>();
    if (!ends_with_ci(path, ".3mf"))
        return {400, {{"error", "unsupported_format"}, {"detail", "path must end with .3mf"}}};

    nlohmann::json result = GuiGate::run<nlohmann::json>(
        [path]() {
            Plater *plater = wxGetApp().plater();
            if (plater == nullptr)
                return nlohmann::json{{"error", "plater_unavailable"}};

            boost::filesystem::path out(path);
            boost::system::error_code ec;
            boost::filesystem::create_directories(out.parent_path(), ec);

            // Silence skips export_3mf's own set_project_filename (no dirty prompts).
            // Still bind live project title + plate label to the path stem so API save
            // matches File → Save As (previously left window/plate as Untitled).
            const SaveStrategy strategy =
                SaveStrategy::SplitModel | SaveStrategy::ShareMesh | SaveStrategy::Silence;
            const int rc = plater->export_3mf(out, strategy);
            if (rc < 0)
                return nlohmann::json{{"error", "save_failed"}, {"path", path}, {"code", rc}};
            if (!boost::filesystem::exists(out) || boost::filesystem::file_size(out) == 0)
                return nlohmann::json{{"error", "save_empty"}, {"path", path}};

            const std::string stem = out.stem().string();
            plater->set_project_filename(wxString::FromUTF8(path.c_str()));
            if (PartPlate *plate = plater->get_partplate_list().get_curr_plate()) {
                if (plate->get_plate_name().empty() || plate->get_plate_name() == "Untitled")
                    plate->set_plate_name(stem);
            }
            return nlohmann::json{
                {"path", path},
                {"bytes", boost::filesystem::file_size(out)},
                {"name", stem},
            };
        },
        /*timeout_s=*/180);

    if (result.contains("error"))
        return {400, result};
    return {200, result};
}

Response export_gcode_to_path(const std::string &body)
{
    nlohmann::json in;
    try {
        in = nlohmann::json::parse(body.empty() ? "{}" : body);
    } catch (const nlohmann::json::parse_error &) {
        return {400, {{"error", "invalid_json"}}};
    }
    if (!in.is_object() || !in.contains("path") || !in["path"].is_string())
        return {400, {{"error", "missing_path"}}};
    const std::string dest = in["path"].get<std::string>();

    nlohmann::json meta = GuiGate::run<nlohmann::json>([]() {
        Plater *plater = wxGetApp().plater();
        if (plater == nullptr)
            return nlohmann::json{{"error", "plater_unavailable"}};
        PartPlate *plate = plater->get_partplate_list().get_curr_plate();
        if (!plate || !plate->is_slice_result_valid())
            return nlohmann::json{{"error", "no_slice"}};
        GCodeProcessorResult *res = plate->get_slice_result();
        if (res == nullptr || res->filename.empty())
            return nlohmann::json{{"error", "no_slice"}};
        return nlohmann::json{{"src", res->filename}};
    });
    if (meta.contains("error"))
        return {409, meta};

    const std::string src = meta["src"].get<std::string>();
    boost::system::error_code ec;
    boost::filesystem::path   out(dest);
    boost::filesystem::create_directories(out.parent_path(), ec);
    std::string       copy_err;
    CopyFileResult    cfr = copy_file(src, dest, copy_err, false);
    if (cfr != SUCCESS)
        return {500, {{"error", "export_failed"}, {"detail", copy_err}, {"path", dest}}};
    if (!boost::filesystem::exists(out) || boost::filesystem::file_size(out) == 0)
        return {500, {{"error", "export_empty"}, {"path", dest}}};
    return {200, {{"path", dest}, {"bytes", boost::filesystem::file_size(out)}, {"src", src}}};
}

Response new_project(const std::string &body)
{
    nlohmann::json in;
    try {
        in = nlohmann::json::parse(body.empty() ? "{}" : body);
    } catch (const nlohmann::json::parse_error &) {
        return {400, {{"error", "invalid_json"}}};
    }
    if (!in.is_object())
        return {400, {{"error", "invalid_body"}}};

    std::string name;
    if (in.contains("name") && in["name"].is_string())
        name = in["name"].get<std::string>();
    if (name.empty())
        name = "Untitled";

    const std::string project_id = make_project_id();

    nlohmann::json result = GuiGate::run<nlohmann::json>(
        [name, project_id]() {
            Plater *plater = wxGetApp().plater();
            if (plater == nullptr)
                return nlohmann::json{{"error", "plater_unavailable"}};

            // skip_confirm + silent: no dialogs / tab switches for agent callers.
            const int rc = plater->new_project(/*skip_confirm=*/true, /*silent=*/true,
                                               wxString::FromUTF8(name), /*reload_presets=*/true);
            if (rc == wxID_CANCEL)
                return nlohmann::json{{"error", "cancelled"}};

            set_tracker("idle");
            set_session_project_id(project_id);

            PartPlate *plate = plater->get_partplate_list().get_curr_plate();
            const std::size_t object_count = plater->model().objects.size();
            return nlohmann::json{
                {"project_id", project_id},
                {"name", name},
                {"empty", object_count == 0},
                {"plate",
                 {{"object_count", object_count},
                  {"slice_result_valid", plate && plate->is_slice_result_valid()}}},
                {"slice", {{"state", "idle"}, {"mode", "complete"}}},
            };
        },
        /*timeout_s=*/120);

    if (result.contains("error")) {
        if (result["error"] == "cancelled")
            return {409, result};
        return {400, result};
    }
    return {200, result};
}

namespace {

int parse_object_index_query(const std::string &qs, bool &ok)
{
    ok = true;
    auto pos = qs.find("object_index=");
    if (pos == std::string::npos)
        return 0;
    auto val = qs.substr(pos + 13);
    auto amp = val.find('&');
    if (amp != std::string::npos)
        val.resize(amp);
    try {
        return std::stoi(val);
    } catch (...) {
        ok = false;
        return -1;
    }
}

nlohmann::json range_settings_json(const ModelConfig &cfg)
{
    nlohmann::json out = nlohmann::json::object();
    for (const std::string &key : cfg.keys()) {
        const ConfigOption *opt = cfg.option(key);
        if (opt == nullptr)
            continue;
        if (auto *v = dynamic_cast<const ConfigOptionInt *>(opt))
            out[key] = v->value;
        else if (auto *v = dynamic_cast<const ConfigOptionFloat *>(opt))
            out[key] = v->value;
        else if (auto *v = dynamic_cast<const ConfigOptionBool *>(opt))
            out[key] = v->value;
        else
            out[key] = opt->serialize();
    }
    return out;
}

DynamicPrintConfig default_height_range_config(const ModelObject &mo)
{
    DynamicPrintConfig config;
    PresetBundle      *bundle = wxGetApp().preset_bundle;
    coordf_t           layer_height =
        mo.config.has("layer_height") ? mo.config.opt_float("layer_height") :
        (bundle ? bundle->prints.get_edited_preset().config.opt_float("layer_height") : 0.2);
    config.set_key_value("layer_height", new ConfigOptionFloat(layer_height));
    config.set_key_value("extruder", new ConfigOptionInt(0));
    return config;
}

} // namespace

Response get_height_ranges(const std::string &query)
{
    bool ok_idx = true;
    const int object_index = parse_object_index_query(query, ok_idx);
    if (!ok_idx || object_index < 0)
        return {400, {{"error", "invalid_object_index"}}};

    nlohmann::json result = GuiGate::run<nlohmann::json>([object_index]() {
        Plater *plater = wxGetApp().plater();
        if (plater == nullptr)
            return nlohmann::json{{"error", "plater_unavailable"}};
        const Model &model = plater->model();
        if (static_cast<size_t>(object_index) >= model.objects.size())
            return nlohmann::json{{"error", "object_index_out_of_range"},
                                  {"object_count", model.objects.size()}};

        const ModelObject              *mo     = model.objects[object_index];
        const t_layer_config_ranges    &ranges = mo->layer_config_ranges;
        nlohmann::json                  arr    = nlohmann::json::array();
        for (const auto &entry : ranges) {
            arr.push_back({{"min_z", entry.first.first},
                           {"max_z", entry.first.second},
                           {"settings", range_settings_json(entry.second)}});
        }
        return nlohmann::json{{"object_index", object_index},
                             {"name", mo->name},
                             {"ranges", arr}};
    });

    if (result.contains("error"))
        return {400, result};
    return {200, result};
}

Response put_height_ranges(const std::string &body)
{
    nlohmann::json in;
    try {
        in = nlohmann::json::parse(body.empty() ? "{}" : body);
    } catch (const nlohmann::json::parse_error &) {
        return {400, {{"error", "invalid_json"}}};
    }
    if (!in.is_object())
        return {400, {{"error", "invalid_body"}}};

    int object_index = 0;
    if (in.contains("object_index")) {
        if (!in["object_index"].is_number_integer())
            return {400, {{"error", "invalid_object_index"}}};
        object_index = in["object_index"].get<int>();
        if (object_index < 0)
            return {400, {{"error", "invalid_object_index"}}};
    }
    if (!in.contains("ranges") || !in["ranges"].is_array())
        return {400, {{"error", "ranges_required"}}};

    nlohmann::json result = GuiGate::run<nlohmann::json>([in, object_index]() {
        Plater *plater = wxGetApp().plater();
        if (plater == nullptr)
            return nlohmann::json{{"error", "plater_unavailable"}};
        Model &model = plater->model();
        if (static_cast<size_t>(object_index) >= model.objects.size())
            return nlohmann::json{{"error", "object_index_out_of_range"},
                                  {"object_count", model.objects.size()}};

        ModelObject *mo = model.objects[object_index];

        // Validate then replace.
        t_layer_config_ranges next;
        for (const auto &item : in["ranges"]) {
            if (!item.is_object() || !item.contains("min_z") || !item.contains("max_z") ||
                !item["min_z"].is_number() || !item["max_z"].is_number())
                return nlohmann::json{{"error", "invalid_range"}};
            const double min_z = item["min_z"].get<double>();
            const double max_z = item["max_z"].get<double>();
            if (!(min_z + EPSILON < max_z))
                return nlohmann::json{{"error", "invalid_range_bounds"},
                                      {"min_z", min_z},
                                      {"max_z", max_z}};

            DynamicPrintConfig cfg = default_height_range_config(*mo);
            if (item.contains("settings")) {
                if (!item["settings"].is_object())
                    return nlohmann::json{{"error", "invalid_settings"}};
                for (auto it = item["settings"].begin(); it != item["settings"].end(); ++it) {
                    const std::string key = it.key();
                    try {
                        if (it.value().is_number_integer())
                            cfg.set_deserialize_strict(key, std::to_string(it.value().get<long long>()));
                        else if (it.value().is_number_float()) {
                            std::ostringstream ss;
                            ss << it.value().get<double>();
                            cfg.set_deserialize_strict(key, ss.str());
                        } else if (it.value().is_boolean())
                            cfg.set_deserialize_strict(key, it.value().get<bool>() ? "1" : "0");
                        else if (it.value().is_string())
                            cfg.set_deserialize_strict(key, it.value().get<std::string>());
                        else
                            return nlohmann::json{{"error", "unsupported_setting_type"}, {"key", key}};
                    } catch (const std::exception &e) {
                        return nlohmann::json{{"error", "setting_apply_failed"},
                                              {"key", key},
                                              {"detail", e.what()}};
                    }
                }
            }
            // Belt-and-suspenders: always keep a layer_height for profile generation / UI.
            if (!cfg.has("layer_height")) {
                DynamicPrintConfig def = default_height_range_config(*mo);
                cfg.set_key_value("layer_height",
                                  new ConfigOptionFloat(def.opt_float("layer_height")));
            }
            if (!cfg.has("extruder"))
                cfg.set_key_value("extruder", new ConfigOptionInt(0));

            next[{min_z, max_z}].assign_config(std::move(cfg));
        }

        ObjectList *olist = wxGetApp().obj_list();
        if (olist != nullptr)
            olist->del_layers_from_object(object_index);

        mo->layer_config_ranges = std::move(next);

        if (olist != nullptr && !mo->layer_config_ranges.empty()) {
            wxDataViewItem obj_item = olist->GetModel()->GetItemById(object_index);
            if (obj_item.IsOk())
                olist->add_layer_root_item(obj_item);
        }

        plater->changed_object(object_index);
        plater->schedule_background_process();

        nlohmann::json arr = nlohmann::json::array();
        for (const auto &entry : mo->layer_config_ranges) {
            arr.push_back({{"min_z", entry.first.first},
                           {"max_z", entry.first.second},
                           {"settings", range_settings_json(entry.second)}});
        }
        return nlohmann::json{{"object_index", object_index},
                             {"name", mo->name},
                             {"ranges", arr}};
    });

    if (result.contains("error"))
        return {400, result};
    return {200, result};
}

}}} // namespace Slic3r::GUI::PrintingAPI
