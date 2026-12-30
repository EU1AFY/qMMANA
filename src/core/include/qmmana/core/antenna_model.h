// Model contracts derived from MMANA ComLib.h/Main.cpp.
// Copyright 1999-2013 Makoto Mori, Nobuyuki Oba.
// MMANA is distributed under the GNU LGPL, version 3 or later.
#pragma once

#include <qmmana/core/swr.h>

#include <array>
#include <complex>
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace qmmana
{

// Limits of the original ANTDEF/ENVDEF and MININEC storage.
inline constexpr std::size_t max_wires = 512;
inline constexpr std::size_t max_expanded_wires = 4096;
inline constexpr std::size_t max_sources = 64;
inline constexpr std::size_t max_loads = 100;
inline constexpr std::size_t max_media = 15;
inline constexpr std::size_t max_pulses = 8192;
inline constexpr std::size_t max_load_coefficients = 12;
inline constexpr std::size_t max_composite_wires = 10;
inline constexpr std::size_t max_composite_sections = 10;
inline constexpr float missing_float = 1.2345e-37F;
inline constexpr double composite_remainder_length_m = 99999.9;

// Coordinates and radii are metres. R=0 disables a wire; R<0 identifies a
// composite definition by exact equality. SEG=0 is automatic uniform division,
// positive SEG is manual division, -1/-2/-3 are taper modes. Other negative
// values select a taper density; values below -10000 encode two 15-bit DMs.
struct Wire
{
    double x1_m = 0.0;
    double y1_m = 0.0;
    double z1_m = 0.0;
    double x2_m = 0.0;
    double y2_m = 0.0;
    double z2_m = 0.0;
    double radius_m = 0.0;
    int segmentation = 0;

    bool operator==(const Wire&) const = default;
};

// Positions are one-based pulse numbers or W<wire>[C|B|E][signed offset].
// An omitted anchor means C. Actual pulse resolution follows segmentation and
// belongs to calculation preparation, not document parsing.
struct Source
{
    std::string position;
    double phase_deg = 0.0;
    double voltage = 0.0;

    bool operator==(const Source&) const = default;
};

// type 0: a[0]=L (uH), b[0]=C (pF), a[1]=Q;
// type 1: a[0]=R (ohm), b[0]=X (ohm);
// type 2: coefficient_count pairs of S-domain numerator/denominator values.
// Unused coefficients retain the original NULLV marker.
struct Load
{
    std::string position;
    int type = 0;
    std::array<double, max_load_coefficients> a = []
    {
        std::array<double, max_load_coefficients> values{};
        values.fill(missing_value);
        return values;
    }();
    std::array<double, max_load_coefficients> b = a;
    std::size_t coefficient_count = 0;

    bool operator==(const Load&) const = default;
};

struct Segmentation
{
    int dm1 = 400;
    int dm2 = 40;
    double growth = 2.0;
    int end_count = 1;

    bool operator==(const Segmentation&) const = default;
};

struct Stack
{
    int horizontal_count = 1;
    int vertical_count = 1;
    double horizontal_spacing_m = 299.8 / 14.05;
    double vertical_spacing_m = 299.8 / 14.05;
    int vertical_direction = 0; // 0 symmetric, 1 upward, 2 downward.

    bool operator==(const Stack&) const = default;
};

struct GroundMedium
{
    double relative_permittivity = 5.0;
    double conductivity_s_per_m = 0.001;
    double boundary_m = missing_value;
    double height_m = missing_value;

    bool operator==(const GroundMedium&) const = default;
};

struct Environment
{
    int type = 0; // 0 free space, 1 perfect ground, 2 real ground.
    double height_m = 20.0;
    int wire_loss = 0; // 0 lossless, 1..6 original conductor selections.
    double reference_resistance_ohm = 50.0;
    double reference_reactance_ohm = 0.0;
    int back_azimuth_deg = 120;
    int back_elevation_deg = 60;

    // The following settings come from the external environment, not .maa.
    std::vector<GroundMedium> media{GroundMedium{}};
    int medium_type = 0; // 0 linear media, 1 ground screen.
    int radial_count = 100;
    double radial_radius_m = 5.0;
    int pulse_limit = 1280;

    bool operator==(const Environment&) const = default;
};

struct CompositeSection
{
    double length_m = composite_remainder_length_m;
    double radius_m = 0.0008;

    bool operator==(const CompositeSection&) const = default;
};

struct CompositeWire
{
    double reference_radius_m = -0.001;
    int type = 0; // Bit 0: from beginning (otherwise symmetric); bit 1: alternate taper handling.
    std::vector<CompositeSection> sections;

    bool operator==(const CompositeWire&) const = default;
};

// Numeric input model. The codec owns expression spellings and text encoding.
// Names/comments keep the byte encoding selected by the codec.
struct AntennaModel
{
    std::string name;
    double frequency_mhz = 14.05;
    std::vector<Wire> wires;
    std::vector<Source> sources;
    bool automatic_source_voltage = true;
    bool loads_enabled = true;
    std::vector<Load> loads;
    Segmentation segmentation;
    Stack stack;
    Environment environment;
    std::vector<CompositeWire> composite_wires;
    std::string comments;

    bool operator==(const AntennaModel&) const = default;
};

struct LegacyAntenna
{
    AntennaModel model;
    double working_frequency_mhz = 0.0;

    bool operator==(const LegacyAntenna&) const = default;
};

struct FarFieldDirection
{
    double zenith_deg = 0.0;
    double azimuth_deg = 0.0;
    bool operator==(const FarFieldDirection&) const = default;
};

struct NearFieldPoint
{
    std::array<double, 3> position_m{};
    double power_w = 1.0;
    bool magnetic = false; // H (A/m) if true, E (V/m) otherwise.
    bool operator==(const NearFieldPoint&) const = default;
};

struct FarFieldSolution;

// Calculation settings/results are intentionally independent of file input and
// UI state. A zero calculation frequency selects the model design frequency;
// when both are zero, the solver retains the legacy fallback of 299.8 MHz.

struct CalculationParameters
{
    double frequency_mhz = 0.0;
    int pattern_step_deg = 2;
    bool fix_free_space_elevation = true;
    std::optional<double> horizontal_elevation_deg;
    std::vector<FarFieldDirection> far_field;
    std::vector<NearFieldPoint> near_field;
    // Keep the solution independently of the requested samples. A later
    // far-field grid can reuse it if the model and calculation settings match.
    bool retain_far_field_solution = false;
    std::shared_ptr<const FarFieldSolution> far_field_solution;

    bool operator==(const CalculationParameters&) const = default;
};

struct PulseCurrent
{
    int wire_number = 0; // One-based, after stack expansion.
    std::array<double, 3> position_m{};
    std::complex<double> amperes{};

    bool operator==(const PulseCurrent&) const = default;
};

struct CalculationResult
{
    double frequency_mhz = 0.0;
    std::optional<float> resistance_ohm;
    std::optional<float> reactance_ohm;
    std::optional<float> swr;
    std::optional<float> gain_dbi; // Normalized to the sum of positive source powers.
    std::optional<float> front_to_back_db;
    std::optional<float> elevation_deg;
    double accepted_power_w = 0.0; // Net active power at the feeds.
    int pattern_step_deg = 0;
    float horizontal_elevation_deg = 0.0F;
    std::vector<PulseCurrent> pulses; // Ordered by one-based MININEC pulse number.
    std::vector<float> current_magnitudes;
    std::array<std::vector<float>, 3> horizontal_pattern;
    std::array<std::vector<float>, 3> vertical_pattern;
    // Same order as the requested directions and points.
    std::vector<std::array<double, 3>> far_field_dbi; // Vertical, horizontal, total.
    std::vector<std::array<std::complex<double>, 3>> near_field;
    // Signed display magnitudes in the original result's pulse slots. Missing
    // slots use missing_float. Complex currents above are the solver values.
    std::vector<float> signed_current_magnitudes;
    std::shared_ptr<const FarFieldSolution> far_field_solution;

    bool operator==(const CalculationResult&) const = default;
};

struct ModelIssue
{
    std::string field;
    std::string message;

    bool operator==(const ModelIssue&) const = default;
};

enum class ValidationMode
{
    document,
    calculation
};

// Structural validation accepts empty/editable documents and disabled wires.
// Calculation validation additionally checks active geometry and prerequisites;
// expanded wire/pulse counts can only be checked by the later geometry stage.
[[nodiscard]] std::vector<ModelIssue> validate_antenna_model(
    const AntennaModel& model, ValidationMode mode = ValidationMode::document);

[[nodiscard]] bool is_valid_position(std::string_view position, std::size_t wire_count) noexcept;

} // namespace qmmana
