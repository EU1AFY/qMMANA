#pragma once

#include <qmmana/io/legacy_binary_codec.h>

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace qmmana
{

enum class MabVersion
{
    model_only_1_15,
    results_1_16
};

struct MabSummary
{
    std::int32_t environment_type = 0;
    float height_m = missing_float;
    float frequency_mhz = missing_float;
    float resistance_ohm = missing_float;
    float reactance_ohm = missing_float;
    float swr = missing_float;
    float gain_dbi = missing_float;
    float front_to_back_db = missing_float;
    float elevation_deg = missing_float;
    std::int32_t back_angles = 0; // Packed azimuth (low word) and elevation (high word).
    float reference_resistance_ohm = 50.0F;
    float reference_reactance_ohm = 0.0F;
    float horizontal_peak_dbi = missing_float;
    float vertical_peak_dbi = missing_float;
    std::int32_t wave = 0;

    bool operator==(const MabSummary&) const = default;
};

struct MabBandwidthSample
{
    std::int32_t status = 0;
    double frequency_mhz = 0.0;
    double resistance_ohm = 0.0;
    double reactance_ohm = 0.0;
    double gain_dbi = 0.0;
    double front_to_back_db = 0.0;

    bool operator==(const MabBandwidthSample&) const = default;
};

struct MabBandwidthPoint
{
    MabBandwidthSample sample;
    bool show_pattern = false;
    // 2-degree samples, with dBi scaled by 256. Polarization order is vertical,
    // horizontal, total, as in the full-resolution patterns below.
    std::array<std::array<std::int16_t, 180>, 3> horizontal_pattern{};
    std::array<std::array<std::int16_t, 91>, 3> vertical_pattern{};

    bool operator==(const MabBandwidthPoint&) const = default;
};

struct MabBandwidth
{
    std::int32_t measured_count = 0;
    std::int32_t center_index = 0;
    double design_frequency_mhz = 0.0;
    double span_mhz = 0.0;
    double interval_mhz = 0.0;
    std::array<MabBandwidthPoint, 5> points{};
    std::int32_t subdivisions = 0;
    bool subdivisions_measured = false;
    std::array<std::array<MabBandwidthSample, 4>, 4> intermediate_points{};
    bool match_center = false;
    MabBandwidthSample match_sample;

    bool operator==(const MabBandwidth&) const = default;
};

struct MabResult
{
    std::string name;
    MabSummary summary;
    std::int32_t pattern_step_deg = 0;
    std::int32_t pattern_offset = 0;
    std::int32_t pattern_mode = 0;
    std::int32_t vertical_peak_index = 0;
    std::int32_t horizontal_peak_index = 0;
    float horizontal_max_dbi = 0.0F;
    float vertical_max_dbi = 0.0F;
    float max_gain_dbi = 0.0F;
    // MMANA writes the full arrays, including slots unused at 2-degree resolution.
    std::array<std::array<float, 181>, 3> vertical_pattern{};
    std::array<std::array<float, 360>, 3> horizontal_pattern{};
    std::array<float, max_pulses> current_magnitudes{};
    MabBandwidth bandwidth;
    float horizontal_elevation_deg = 0.0F;

    bool operator==(const MabResult&) const = default;
};

struct MabDocument
{
    LegacyAntenna antenna;
    MabVersion version = MabVersion::results_1_16;
    std::optional<MabResult> result;
    // MMANA 1.77 reads only the model from 1.15. Preserve any older data as bytes.
    std::string legacy_payload;

    bool operator==(const MabDocument&) const = default;
};

[[nodiscard]] MabDocument parse_mab(std::string_view bytes, const Environment& defaults = {});
[[nodiscard]] std::string serialize_mab(const MabDocument& document);

// Build the Res1.16 record for one calculation of model. Patterns must match
// their declared grid. Unrepresentable fields throw LegacyBinaryError.
[[nodiscard]] MabResult make_mab_result(const AntennaModel& model, const CalculationResult& result);

// Import the available summary, patterns and current magnitudes. 1.16 stores
// no pulse coordinates, complex currents, accepted power or exact pulse count.
[[nodiscard]] CalculationResult to_calculation_result(const MabResult& result);

} // namespace qmmana
