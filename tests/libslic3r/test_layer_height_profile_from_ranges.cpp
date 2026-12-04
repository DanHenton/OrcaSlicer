#include <cmath>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "libslic3r/Config.hpp"
#include "libslic3r/PrintConfig.hpp"
#include "libslic3r/Slicing.hpp"

using namespace Slic3r;
using Catch::Matchers::WithinAbs;

namespace {

SlicingParameters params_for_object_height(coordf_t object_height, coordf_t layer_height)
{
    DynamicPrintConfig config = DynamicPrintConfig::full_print_config();
    config.set_deserialize_strict({
        { "nozzle_diameter", "0.4" },
        { "min_layer_height", "0.08" },
        { "max_layer_height", "0.32" },
        { "layer_height", layer_height },
        { "enable_support", 0 },
        { "raft_layers", 0 },
    });
    PrintConfig       print_config;
    PrintObjectConfig object_config;
    print_config.apply(config, true);
    object_config.apply(config, true);
    return SlicingParameters::create_from_config(print_config, object_config, object_height, { 0 },
                                                 Vec3d(1., 1., 1.));
}

} // namespace

TEST_CASE("layer_height_profile_from_ranges keeps going when range omits layer_height",
          "[Slicing][HeightRange]")
{
    // Arrange — wall_loops override only (the crash case from hand-edited 3MF / PrintingAPI)
    const coordf_t        layer_height = 0.2;
    SlicingParameters     params       = params_for_object_height(30., layer_height);
    t_layer_config_ranges ranges;
    DynamicPrintConfig    range_cfg;
    range_cfg.set_key_value("wall_loops", new ConfigOptionInt(6));
    ranges[{ 5., 22. }].assign_config(std::move(range_cfg));

    // Act
    const std::vector<coordf_t> profile = layer_height_profile_from_ranges(params, ranges);

    // Assert — usable even/odd profile; missing layer_height falls back to process default
    REQUIRE(profile.size() >= 4);
    REQUIRE((profile.size() % 2) == 0);
    REQUIRE_THAT(profile.back(), WithinAbs(layer_height, 1e-6));
    REQUIRE_THAT(profile[profile.size() - 2],
                 WithinAbs(params.object_print_z_uncompensated_height(), 1e-6));
}

TEST_CASE("layer_height_profile_from_ranges honors explicit layer_height in range",
          "[Slicing][HeightRange]")
{
    // Arrange
    SlicingParameters     params = params_for_object_height(20., 0.2);
    t_layer_config_ranges ranges;
    DynamicPrintConfig    range_cfg;
    range_cfg.set_key_value("layer_height", new ConfigOptionFloat(0.1));
    range_cfg.set_key_value("wall_loops", new ConfigOptionInt(6));
    ranges[{ 0., 10. }].assign_config(std::move(range_cfg));

    // Act
    const std::vector<coordf_t> profile = layer_height_profile_from_ranges(params, ranges);

    // Assert — overridden band uses 0.1; profile remains well-formed
    REQUIRE(profile.size() >= 4);
    REQUIRE((profile.size() % 2) == 0);
    bool saw_override = false;
    for (size_t i = 1; i < profile.size(); i += 2) {
        if (std::abs(profile[i] - 0.1) < 1e-6)
            saw_override = true;
    }
    REQUIRE(saw_override);
}

TEST_CASE("layer_height_profile_from_ranges with empty ranges still covers object height",
          "[Slicing][HeightRange]")
{
    // Arrange
    SlicingParameters     params = params_for_object_height(12., 0.2);
    t_layer_config_ranges ranges;

    // Act
    const std::vector<coordf_t> profile = layer_height_profile_from_ranges(params, ranges);

    // Assert
    REQUIRE(profile.size() >= 2);
    REQUIRE((profile.size() % 2) == 0);
    REQUIRE_THAT(profile[profile.size() - 2],
                 WithinAbs(params.object_print_z_uncompensated_height(), 1e-6));
    REQUIRE_THAT(profile.back(), WithinAbs(0.2, 1e-6));
}
