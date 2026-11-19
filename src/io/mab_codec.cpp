// Binary layout derived from MMANA Main.cpp and ComLib.cpp/ComLib.h.
// Copyright 1999-2013 Makoto Mori, Nobuyuki Oba.
// MMANA is distributed under the GNU LGPL, version 3 or later.
#include <qmmana/io/mab_codec.h>

#include "legacy_binary_codec_detail.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>

namespace qmmana
{
namespace
{

using legacy_binary::Reader;
using legacy_binary::Writer;

constexpr std::string_view header_115{"MMANA Res1.15\x1a", 15};
constexpr std::string_view header_116{"MMANA Res1.16\x1a", 15};
constexpr std::size_t result_name_size = 128;

void check_range(auto& stream, std::int32_t value, std::int32_t max, std::string_view field)
{
    if (value < 0 || value > max)
        stream.fail(field, "value out of range");
}

bool read_flag(Reader& reader, std::string_view field)
{
    const auto value = reader.i32(field);
    check_range(reader, value, 1, field);
    return value != 0;
}

void read_summary(Reader& reader, MabSummary& summary)
{
    summary.environment_type = reader.i32("summary.environment_type");
    check_range(reader, summary.environment_type, 2, "summary.environment_type");
    summary.height_m = reader.f32("summary.height_m");
    summary.frequency_mhz = reader.f32("summary.frequency_mhz");
    summary.resistance_ohm = reader.f32("summary.resistance_ohm");
    summary.reactance_ohm = reader.f32("summary.reactance_ohm");
    summary.swr = reader.f32("summary.swr");
    summary.gain_dbi = reader.f32("summary.gain_dbi");
    summary.front_to_back_db = reader.f32("summary.front_to_back_db");
    summary.elevation_deg = reader.f32("summary.elevation_deg");
    summary.back_angles = reader.i32("summary.back_angles");
    summary.reference_resistance_ohm = reader.f32("summary.reference_resistance_ohm");
    summary.reference_reactance_ohm = reader.f32("summary.reference_reactance_ohm");
    summary.horizontal_peak_dbi = reader.f32("summary.horizontal_peak_dbi");
    summary.vertical_peak_dbi = reader.f32("summary.vertical_peak_dbi");
    summary.wave = reader.i32("summary.wave");
}

void write_summary(Writer& writer, const MabSummary& summary)
{
    check_range(writer, summary.environment_type, 2, "summary.environment_type");
    writer.i32(summary.environment_type, "summary.environment_type");
    writer.f32(summary.height_m, "summary.height_m");
    writer.f32(summary.frequency_mhz, "summary.frequency_mhz");
    writer.f32(summary.resistance_ohm, "summary.resistance_ohm");
    writer.f32(summary.reactance_ohm, "summary.reactance_ohm");
    writer.f32(summary.swr, "summary.swr");
    writer.f32(summary.gain_dbi, "summary.gain_dbi");
    writer.f32(summary.front_to_back_db, "summary.front_to_back_db");
    writer.f32(summary.elevation_deg, "summary.elevation_deg");
    writer.i32(summary.back_angles, "summary.back_angles");
    writer.f32(summary.reference_resistance_ohm, "summary.reference_resistance_ohm");
    writer.f32(summary.reference_reactance_ohm, "summary.reference_reactance_ohm");
    writer.f32(summary.horizontal_peak_dbi, "summary.horizontal_peak_dbi");
    writer.f32(summary.vertical_peak_dbi, "summary.vertical_peak_dbi");
    writer.i32(summary.wave, "summary.wave");
}

void read_bandwidth_sample(Reader& reader, MabBandwidthSample& sample)
{
    sample.status = reader.i32("bandwidth.sample.status");
    check_range(reader, sample.status, 2, "bandwidth.sample.status");
    sample.frequency_mhz = reader.f64("bandwidth.sample.frequency_mhz");
    sample.resistance_ohm = reader.f64("bandwidth.sample.resistance_ohm");
    sample.reactance_ohm = reader.f64("bandwidth.sample.reactance_ohm");
    sample.gain_dbi = reader.f64("bandwidth.sample.gain_dbi");
    sample.front_to_back_db = reader.f64("bandwidth.sample.front_to_back_db");
}

void write_bandwidth_sample(Writer& writer, const MabBandwidthSample& sample)
{
    check_range(writer, sample.status, 2, "bandwidth.sample.status");
    writer.i32(sample.status, "bandwidth.sample.status");
    writer.f64(sample.frequency_mhz, "bandwidth.sample.frequency_mhz");
    writer.f64(sample.resistance_ohm, "bandwidth.sample.resistance_ohm");
    writer.f64(sample.reactance_ohm, "bandwidth.sample.reactance_ohm");
    writer.f64(sample.gain_dbi, "bandwidth.sample.gain_dbi");
    writer.f64(sample.front_to_back_db, "bandwidth.sample.front_to_back_db");
}

void read_bandwidth(Reader& reader, MabBandwidth& bandwidth)
{
    bandwidth.measured_count = reader.i32("bandwidth.measured_count");
    check_range(reader, bandwidth.measured_count, 5, "bandwidth.measured_count");
    bandwidth.center_index = reader.i32("bandwidth.center_index");
    check_range(reader, bandwidth.center_index, 4, "bandwidth.center_index");
    bandwidth.design_frequency_mhz = reader.f64("bandwidth.design_frequency_mhz");
    bandwidth.span_mhz = reader.f64("bandwidth.span_mhz");
    bandwidth.interval_mhz = reader.f64("bandwidth.interval_mhz");
    for (auto& point : bandwidth.points)
    {
        read_bandwidth_sample(reader, point.sample);
        point.show_pattern = read_flag(reader, "bandwidth.point.show_pattern");
        for (auto& polarization : point.horizontal_pattern)
            for (auto& sample : polarization)
                sample = reader.i16("bandwidth.point.horizontal_pattern");
        for (auto& polarization : point.vertical_pattern)
            for (auto& sample : polarization)
                sample = reader.i16("bandwidth.point.vertical_pattern");
        reader.skip(2, "bandwidth.point.padding"); // Borland -a4 rounds BW from 1674 to 1676 bytes.
    }
    bandwidth.subdivisions = reader.i32("bandwidth.subdivisions");
    check_range(reader, bandwidth.subdivisions, 4, "bandwidth.subdivisions");
    bandwidth.subdivisions_measured = read_flag(reader, "bandwidth.subdivisions_measured");
    for (auto& interval : bandwidth.intermediate_points)
        for (auto& sample : interval)
            read_bandwidth_sample(reader, sample);
    bandwidth.match_center = read_flag(reader, "bandwidth.match_center");
    read_bandwidth_sample(reader, bandwidth.match_sample);
}

void write_bandwidth(Writer& writer, const MabBandwidth& bandwidth)
{
    check_range(writer, bandwidth.measured_count, 5, "bandwidth.measured_count");
    check_range(writer, bandwidth.center_index, 4, "bandwidth.center_index");
    check_range(writer, bandwidth.subdivisions, 4, "bandwidth.subdivisions");
    writer.i32(bandwidth.measured_count, "bandwidth.measured_count");
    writer.i32(bandwidth.center_index, "bandwidth.center_index");
    writer.f64(bandwidth.design_frequency_mhz, "bandwidth.design_frequency_mhz");
    writer.f64(bandwidth.span_mhz, "bandwidth.span_mhz");
    writer.f64(bandwidth.interval_mhz, "bandwidth.interval_mhz");
    for (const auto& point : bandwidth.points)
    {
        write_bandwidth_sample(writer, point.sample);
        writer.i32(point.show_pattern ? 1 : 0, "bandwidth.point.show_pattern");
        for (const auto& polarization : point.horizontal_pattern)
            for (const auto sample : polarization)
                writer.i16(sample, "bandwidth.point.horizontal_pattern");
        for (const auto& polarization : point.vertical_pattern)
            for (const auto sample : polarization)
                writer.i16(sample, "bandwidth.point.vertical_pattern");
        writer.zeros(2, "bandwidth.point.padding");
    }
    writer.i32(bandwidth.subdivisions, "bandwidth.subdivisions");
    writer.i32(bandwidth.subdivisions_measured ? 1 : 0, "bandwidth.subdivisions_measured");
    for (const auto& interval : bandwidth.intermediate_points)
        for (const auto& sample : interval)
            write_bandwidth_sample(writer, sample);
    writer.i32(bandwidth.match_center ? 1 : 0, "bandwidth.match_center");
    write_bandwidth_sample(writer, bandwidth.match_sample);
}

void check_pattern_indices(auto& stream, const MabResult& result)
{
    check_range(stream, result.pattern_step_deg, 2, "pattern_step_deg");
    check_range(stream, result.pattern_mode, 2, "pattern_mode");
    const auto divisor = std::max(result.pattern_step_deg, std::int32_t{1});
    check_range(stream, result.vertical_peak_index, 180 / divisor, "vertical_peak_index");
    check_range(stream, result.horizontal_peak_index, 360 / divisor - 1, "horizontal_peak_index");
}

void read_result(Reader& reader, MabResult& result)
{
    const auto name = reader.bytes(result_name_size, "result.name");
    result.name = name.substr(0, name.find('\0'));
    read_summary(reader, result.summary);
    result.pattern_step_deg = reader.i32("pattern_step_deg");
    result.pattern_offset = reader.i32("pattern_offset");
    result.pattern_mode = reader.i32("pattern_mode");
    result.vertical_peak_index = reader.i32("vertical_peak_index");
    result.horizontal_peak_index = reader.i32("horizontal_peak_index");
    check_pattern_indices(reader, result);
    result.horizontal_max_dbi = reader.f32("horizontal_max_dbi");
    result.vertical_max_dbi = reader.f32("vertical_max_dbi");
    result.max_gain_dbi = reader.f32("max_gain_dbi");
    for (auto& polarization : result.vertical_pattern)
        for (auto& sample : polarization)
            sample = reader.f32("vertical_pattern");
    for (auto& polarization : result.horizontal_pattern)
        for (auto& sample : polarization)
            sample = reader.f32("horizontal_pattern");
    for (auto& magnitude : result.current_magnitudes)
        magnitude = reader.f32("current_magnitudes");
    read_bandwidth(reader, result.bandwidth);
    result.horizontal_elevation_deg = reader.f32("horizontal_elevation_deg");
}

void write_result(Writer& writer, const MabResult& result)
{
    if (result.name.size() > result_name_size || result.name.find('\0') != std::string::npos)
        writer.fail("result.name", "cannot be represented as a fixed-width name");
    check_pattern_indices(writer, result);
    writer.bytes(result.name, "result.name");
    writer.zeros(result_name_size - result.name.size(), "result.name");
    write_summary(writer, result.summary);
    writer.i32(result.pattern_step_deg, "pattern_step_deg");
    writer.i32(result.pattern_offset, "pattern_offset");
    writer.i32(result.pattern_mode, "pattern_mode");
    writer.i32(result.vertical_peak_index, "vertical_peak_index");
    writer.i32(result.horizontal_peak_index, "horizontal_peak_index");
    writer.f32(result.horizontal_max_dbi, "horizontal_max_dbi");
    writer.f32(result.vertical_max_dbi, "vertical_max_dbi");
    writer.f32(result.max_gain_dbi, "max_gain_dbi");
    for (const auto& polarization : result.vertical_pattern)
        for (const auto sample : polarization)
            writer.f32(sample, "vertical_pattern");
    for (const auto& polarization : result.horizontal_pattern)
        for (const auto sample : polarization)
            writer.f32(sample, "horizontal_pattern");
    for (const auto magnitude : result.current_magnitudes)
        writer.f32(magnitude, "current_magnitudes");
    write_bandwidth(writer, result.bandwidth);
    writer.f32(result.horizontal_elevation_deg, "horizontal_elevation_deg");
}

std::optional<float> summary_value(float value)
{
    if (std::isfinite(value) && value != missing_float)
        return value;

    return std::nullopt;
}

float result_float(double value, std::string_view field)
{
    if (!std::isfinite(value) || std::abs(value) > std::numeric_limits<float>::max())
        throw LegacyBinaryError(".mab", 0, field, "value cannot be represented as a finite f32");

    return static_cast<float>(value);
}

std::optional<std::size_t> pattern_peak(const std::vector<float>& values, bool vertical = false)
{
    std::optional<std::size_t> peak;

    for (std::size_t index = 0; index < values.size(); ++index)
    {
        const float value = values[index];
        if (!summary_value(value))
            continue;

        if (!peak || value > values[*peak]
            || (vertical && index > values.size() / 2 && value == values[*peak]))
        {
            peak = index;
        }
    }

    return peak;
}

void copy_pattern(const auto& input, auto& output, std::size_t count, std::string_view field)
{
    for (std::size_t component = 0; component < input.size(); ++component)
    {
        if (input[component].size() != count
            || !std::ranges::all_of(input[component], [](float value) { return std::isfinite(value); }))
        {
            throw LegacyBinaryError(".mab", 0, field, "samples do not match the pattern grid");
        }

        std::ranges::copy(input[component], output[component].begin());
    }
}

} // namespace

MabDocument parse_mab(std::string_view bytes, const Environment& defaults)
{
    Reader reader(bytes, ".mab");
    // MMANA writes 16 bytes, including one byte past the NUL-terminated header.
    const auto header = reader.bytes(16, "header");
    if (!header.starts_with(header_115) && !header.starts_with(header_116))
        reader.fail("header", "expected MMANA Res1.15 or Res1.16");

    MabDocument document;
    document.antenna = legacy_binary::read_antenna(reader, defaults);
    if (header.starts_with(header_115))
    {
        document.version = MabVersion::model_only_1_15;
        document.legacy_payload = reader.bytes(reader.remaining(), "legacy_payload");
    }
    else if (read_flag(reader, "result.present"))
    {
        read_result(reader, document.result.emplace());
    }
    reader.finish();
    return document;
}

std::string serialize_mab(const MabDocument& document)
{
    Writer writer(".mab");
    switch (document.version)
    {
    case MabVersion::model_only_1_15:
        if (document.result)
            writer.fail("result", "version 1.15 supports only the antenna model");
        writer.bytes(header_115, "header");
        writer.zeros(1, "header");
        legacy_binary::write_antenna(writer, document.antenna);
        writer.bytes(document.legacy_payload, "legacy_payload");
        break;
    case MabVersion::results_1_16:
        if (!document.legacy_payload.empty())
            writer.fail("legacy_payload", "obsolete results require version 1.15");
        writer.bytes(header_116, "header");
        writer.zeros(1, "header");
        legacy_binary::write_antenna(writer, document.antenna);
        writer.i32(document.result ? 1 : 0, "result.present");
        if (document.result)
            write_result(writer, *document.result);
        break;
    default:
        writer.fail("header", "unsupported result version");
    }

    return writer.finish();
}

MabResult make_mab_result(const AntennaModel& model, const CalculationResult& result)
{
    const auto& environment = model.environment;
    if (environment.back_azimuth_deg < 0 || environment.back_azimuth_deg > 65535
        || environment.back_elevation_deg < 0 || environment.back_elevation_deg > 65535)
    {
        throw LegacyBinaryError(".mab", 0, "summary.back_angles", "angle cannot be stored in a 16-bit field");
    }

    if (result.pattern_step_deg < 0 || result.pattern_step_deg > 2)
        throw LegacyBinaryError(".mab", 0, "pattern_step_deg", "expected 0, 1 or 2 degrees");

    MabResult record;
    record.name = model.name;
    auto& summary = record.summary;
    summary.environment_type = environment.type;
    summary.height_m = result_float(environment.height_m, "summary.height_m");
    summary.frequency_mhz = result_float(result.frequency_mhz, "summary.frequency_mhz");
    summary.resistance_ohm = result_float(result.resistance_ohm.value_or(missing_float), "summary.resistance_ohm");
    summary.reactance_ohm = result_float(result.reactance_ohm.value_or(missing_float), "summary.reactance_ohm");
    summary.swr = result_float(result.swr.value_or(missing_float), "summary.swr");
    summary.gain_dbi = result_float(result.gain_dbi.value_or(missing_float), "summary.gain_dbi");
    summary.front_to_back_db = result_float(result.front_to_back_db.value_or(missing_float), "summary.front_to_back_db");
    summary.elevation_deg = result_float(result.elevation_deg.value_or(missing_float), "summary.elevation_deg");
    const auto packed = static_cast<std::uint32_t>(environment.back_azimuth_deg)
        | (static_cast<std::uint32_t>(environment.back_elevation_deg) << 16U);
    summary.back_angles = std::bit_cast<std::int32_t>(packed);
    summary.reference_resistance_ohm = result_float(environment.reference_resistance_ohm, "summary.reference_resistance_ohm");
    summary.reference_reactance_ohm = result_float(environment.reference_reactance_ohm, "summary.reference_reactance_ohm");
    record.horizontal_elevation_deg = result_float(result.horizontal_elevation_deg, "horizontal_elevation_deg");
    record.pattern_step_deg = result.pattern_step_deg;
    const auto h_count = result.pattern_step_deg == 0 ? 0 : 360 / result.pattern_step_deg;
    const auto v_count = result.pattern_step_deg == 0 ? 0 : 180 / result.pattern_step_deg + 1;
    copy_pattern(result.horizontal_pattern, record.horizontal_pattern, static_cast<std::size_t>(h_count), "horizontal_pattern");
    copy_pattern(result.vertical_pattern, record.vertical_pattern, static_cast<std::size_t>(v_count), "vertical_pattern");
    record.pattern_offset = h_count;

    const auto h_peak = pattern_peak(result.horizontal_pattern[2]);
    const auto v_peak = pattern_peak(result.vertical_pattern[2], true);
    if (h_peak)
    {
        record.horizontal_peak_index = static_cast<std::int32_t>(*h_peak);
        record.horizontal_max_dbi = result.horizontal_pattern[2][*h_peak];
    }

    if (v_peak)
    {
        record.vertical_peak_index = static_cast<std::int32_t>(*v_peak);
        record.vertical_max_dbi = result.vertical_pattern[2][*v_peak];
    }

    record.max_gain_dbi = summary.gain_dbi;
    if (h_peak && (!summary_value(record.max_gain_dbi) || record.horizontal_max_dbi > record.max_gain_dbi))
        record.max_gain_dbi = record.horizontal_max_dbi;
    if (v_peak && (!summary_value(record.max_gain_dbi) || record.vertical_max_dbi > record.max_gain_dbi))
        record.max_gain_dbi = record.vertical_max_dbi;
    if (const auto peak = pattern_peak(result.horizontal_pattern[0]))
        summary.vertical_peak_dbi = result.horizontal_pattern[0][*peak];
    if (const auto peak = pattern_peak(result.horizontal_pattern[1]))
        summary.horizontal_peak_dbi = result.horizontal_pattern[1][*peak];

    const auto& currents = result.signed_current_magnitudes.empty()
        ? result.current_magnitudes : result.signed_current_magnitudes;
    if (currents.size() > record.current_magnitudes.size()
        || !std::ranges::all_of(currents, [](float value) { return std::isfinite(value); }))
    {
        throw LegacyBinaryError(".mab", 0, "current_magnitudes", "invalid pulse magnitudes");
    }

    record.current_magnitudes.fill(missing_float);
    std::ranges::copy(currents, record.current_magnitudes.begin());
    return record;
}

CalculationResult to_calculation_result(const MabResult& result)
{
    CalculationResult output;
    const auto& summary = result.summary;
    output.frequency_mhz = summary_value(summary.frequency_mhz).value_or(0.0F);
    output.resistance_ohm = summary_value(summary.resistance_ohm);
    output.reactance_ohm = summary_value(summary.reactance_ohm);
    output.swr = summary_value(summary.swr);
    output.gain_dbi = summary_value(summary.gain_dbi);
    output.front_to_back_db = summary_value(summary.front_to_back_db);
    output.elevation_deg = summary_value(summary.elevation_deg);
    output.horizontal_elevation_deg = result.horizontal_elevation_deg;

    if (result.pattern_step_deg == 1 || result.pattern_step_deg == 2)
    {
        output.pattern_step_deg = result.pattern_step_deg;
        const auto horizontal_count = 360 / result.pattern_step_deg;
        const auto vertical_count = 180 / result.pattern_step_deg + 1;
        for (std::size_t i = 0; i < result.horizontal_pattern.size(); ++i)
        {
            const auto& horizontal = result.horizontal_pattern[i];
            output.horizontal_pattern[i].assign(horizontal.begin(), horizontal.begin() + horizontal_count);
            const auto& vertical = result.vertical_pattern[i];
            output.vertical_pattern[i].assign(vertical.begin(), vertical.begin() + vertical_count);
        }
    }

    // Old MMANA clears unused slots to its sentinel up to the configured
    // pulse limit. Slots above that may be zero. Keep indices of saved samples.
    const auto last = std::find_if(result.current_magnitudes.rbegin(), result.current_magnitudes.rend(),
        [](float value) { return std::isfinite(value) && value != 0.0F && value != missing_float; });
    output.current_magnitudes.assign(result.current_magnitudes.begin(), last.base());
    return output;
}

} // namespace qmmana
