// Copyright 1999-2013 Makoto Mori, Nobuyuki Oba
// Derived from MMANA, orig/Main.cpp: SaveACalFile/LoadACalFile and
// orig/ComLib.cpp: CACal::WriteToFp/ReadFromFp.
// MMANA is distributed under the GNU LGPL, version 3 or later.

#include <qmmana/io/mao_codec.h>

#include "legacy_binary_codec_detail.h"

#include <algorithm>

namespace qmmana
{
namespace
{

using legacy_binary::Reader;
using legacy_binary::Writer;

constexpr std::string_view mao_signature{"MMANA Opt1.13\x1a\0", 15};
// Record sizes in the original Win32 Borland -a4 layout.
constexpr std::size_t variable_size = 76;
constexpr std::size_t band_size = 136;
constexpr std::size_t history_entry_size = 1600;
constexpr std::size_t position_size = 9;

bool read_flag(Reader& reader, std::string_view field)
{
    const auto value = reader.i32(field);
    if (value != 0 && value != 1)
        reader.fail(field, "expected a Boolean flag");

    return value != 0;
}

std::string read_position(Reader& reader, std::string_view field)
{
    const auto bytes = reader.bytes(position_size, field);
    const auto end = bytes.find('\0');
    if (end == std::string_view::npos)
        reader.fail(field, "missing string terminator");

    return std::string(bytes.substr(0, end));
}

void write_position(Writer& writer, std::string_view value, std::string_view field)
{
    if (value.size() >= position_size || value.find('\0') != std::string_view::npos)
        writer.fail(field, "expected at most eight bytes without NUL");
    writer.bytes(value, field);
    writer.zeros(position_size - value.size(), field);
}

template<class Codec>
void check_variable_type(Codec& codec, std::int32_t type)
{
    if (type < 0 || type > static_cast<std::int32_t>(MaoVariableType::stack))
        codec.fail("variable type", "unsupported variable type");
}

MaoVariable read_variable(Reader& reader)
{
    MaoVariable variable;
    const auto type = reader.i32("variable type");
    check_variable_type(reader, type);
    variable.type = static_cast<MaoVariableType>(type);
    variable.link = reader.i32("variable link");
    variable.position = reader.i32("variable position");
    variable.subposition = reader.i32("variable subposition");
    variable.minimum_mode = reader.u16("variable minimum mode");
    variable.maximum_mode = reader.u16("variable maximum mode");
    reader.skip(8, "reserved variable fields");
    variable.step = reader.f64("variable step");
    variable.maximum = reader.f64("variable maximum");
    variable.minimum = reader.f64("variable minimum");
    variable.initial_interval = reader.f64("initial variable interval");
    variable.interval = reader.f64("variable interval");
    variable.current_value = reader.f64("current variable value");
    return variable;
}

void write_variable(Writer& writer, const MaoVariable& variable)
{
    const auto type = static_cast<std::int32_t>(variable.type);
    check_variable_type(writer, type);
    writer.i32(type, "variable type");
    writer.i32(variable.link, "variable link");
    writer.i32(variable.position, "variable position");
    writer.i32(variable.subposition, "variable subposition");
    writer.u16(variable.minimum_mode, "variable minimum mode");
    writer.u16(variable.maximum_mode, "variable maximum mode");
    writer.zeros(8, "reserved variable fields");
    writer.f64(variable.step, "variable step");
    writer.f64(variable.maximum, "variable maximum");
    writer.f64(variable.minimum, "variable minimum");
    writer.f64(variable.initial_interval, "initial variable interval");
    writer.f64(variable.interval, "variable interval");
    writer.f64(variable.current_value, "current variable value");
}

MaoBand read_band(Reader& reader)
{
    MaoBand band;
    band.frequency_mhz = reader.f64("band frequency");
    for (auto& source : band.sources)
    {
        source.position = read_position(reader, "band source position");
        reader.skip(7, "band source padding and cached pulse index");
        source.voltage = reader.f64("band source voltage");
        source.phase_deg = reader.f64("band source phase");
    }

    return band;
}

void write_band(Writer& writer, const MaoBand& band)
{
    writer.f64(band.frequency_mhz, "band frequency");
    for (const auto& source : band.sources)
    {
        write_position(writer, source.position, "band source position");
        writer.zeros(7, "band source padding and cached pulse index");
        writer.f64(source.voltage, "band source voltage");
        writer.f64(source.phase_deg, "band source phase");
    }
}

template<class Codec>
void check_matching(Codec& codec, std::int32_t value)
{
    if (value < 0 || value > static_cast<std::int32_t>(MaoMatching::target_impedance))
        codec.fail("matching mode", "unsupported matching mode");
}

MaoTargets read_targets(Reader& reader)
{
    MaoTargets targets;
    targets.tradeoff_enabled = read_flag(reader, "trade-off enabled");
    targets.gain_weight = reader.f64("gain weight");
    targets.front_to_back_weight = reader.f64("front-to-back weight");
    targets.reactance_weight = reader.f64("reactance weight");
    targets.swr_weight = reader.f64("SWR weight");
    targets.elevation_weight = reader.f64("elevation weight");
    targets.matching_weight = reader.f64("matching weight");
    targets.current_weight = reader.f64("current weight");
    targets.gain_dbi = reader.f64("gain");
    targets.front_to_back_db = reader.f64("front-to-back ratio");
    targets.resistance_ohm = reader.f64("resistance");
    targets.reactance_ohm = reader.f64("reactance");
    targets.swr = reader.f64("SWR");
    targets.elevation_deg = reader.f64("elevation");
    targets.matching_value = reader.f64("matching value");
    targets.score = reader.f64("score");
    targets.previous_score = reader.f64("previous score");
    targets.best_score = reader.f64("best score");
    for (auto& value : targets.best_variable_values)
        value = reader.f64("best variable value");
    const auto band_count = reader.count("band count", max_mao_bands, band_size);
    targets.weighted_bands = read_flag(reader, "weighted bands");
    targets.bands.reserve(band_count);
    for (std::size_t index = 0; index < band_count; ++index)
        targets.bands.push_back(read_band(reader));
    reader.skip((max_mao_bands - band_count) * band_size, "unused bands");
    targets.maximum_gain_dbi = reader.f64("maximum gain");
    targets.maximum_front_to_back_db = reader.f64("maximum front-to-back ratio");
    targets.minimum_reactance_ohm = reader.f64("minimum reactance");
    targets.minimum_swr = reader.f64("minimum SWR");
    const auto matching = reader.i32("matching mode");
    check_matching(reader, matching);
    targets.matching = static_cast<MaoMatching>(matching);
    targets.target_resistance_ohm = reader.f64("target resistance");
    targets.target_reactance_ohm = reader.f64("target reactance");
    targets.minimize_current = read_flag(reader, "minimize current");
    targets.current_position = read_position(reader, "current position");
    reader.skip(3, "target padding");
    targets.current_amperes = reader.f64("current");
    return targets;
}

void write_targets(Writer& writer, const MaoTargets& targets)
{
    writer.i32(targets.tradeoff_enabled, "trade-off enabled");
    writer.f64(targets.gain_weight, "gain weight");
    writer.f64(targets.front_to_back_weight, "front-to-back weight");
    writer.f64(targets.reactance_weight, "reactance weight");
    writer.f64(targets.swr_weight, "SWR weight");
    writer.f64(targets.elevation_weight, "elevation weight");
    writer.f64(targets.matching_weight, "matching weight");
    writer.f64(targets.current_weight, "current weight");
    writer.f64(targets.gain_dbi, "gain");
    writer.f64(targets.front_to_back_db, "front-to-back ratio");
    writer.f64(targets.resistance_ohm, "resistance");
    writer.f64(targets.reactance_ohm, "reactance");
    writer.f64(targets.swr, "SWR");
    writer.f64(targets.elevation_deg, "elevation");
    writer.f64(targets.matching_value, "matching value");
    writer.f64(targets.score, "score");
    writer.f64(targets.previous_score, "previous score");
    writer.f64(targets.best_score, "best score");
    for (const auto value : targets.best_variable_values)
        writer.f64(value, "best variable value");
    writer.count(targets.bands.size(), max_mao_bands, "band count");
    writer.i32(targets.weighted_bands, "weighted bands");
    for (const auto& band : targets.bands)
        write_band(writer, band);
    writer.zeros((max_mao_bands - targets.bands.size()) * band_size, "unused bands");
    writer.f64(targets.maximum_gain_dbi, "maximum gain");
    writer.f64(targets.maximum_front_to_back_db, "maximum front-to-back ratio");
    writer.f64(targets.minimum_reactance_ohm, "minimum reactance");
    writer.f64(targets.minimum_swr, "minimum SWR");
    const auto matching = static_cast<std::int32_t>(targets.matching);
    check_matching(writer, matching);
    writer.i32(matching, "matching mode");
    writer.f64(targets.target_resistance_ohm, "target resistance");
    writer.f64(targets.target_reactance_ohm, "target reactance");
    writer.i32(targets.minimize_current, "minimize current");
    write_position(writer, targets.current_position, "current position");
    writer.zeros(3, "target padding");
    writer.f64(targets.current_amperes, "current");
}

MaoHistoryEntry read_history_entry(Reader& reader, std::size_t variable_count)
{
    MaoHistoryEntry entry;
    for (std::size_t index = 0; index < variable_count; ++index)
        entry.variable_values[index] = reader.f64("history variable value");
    reader.skip((max_mao_variables - variable_count) * 8, "unused history variable values");
    entry.score = reader.f64("history score");
    entry.gain_dbi = reader.f32("history gain");
    entry.front_to_back_db = reader.f32("history front-to-back ratio");
    entry.resistance_ohm = reader.f32("history resistance");
    entry.reactance_ohm = reader.f32("history reactance");
    entry.swr = reader.f32("history SWR");
    entry.elevation_deg = reader.f32("history elevation");
    for (auto& value : entry.horizontal_pattern)
        value = reader.i16("history horizontal pattern");
    for (auto& value : entry.vertical_pattern)
        value = reader.i16("history vertical pattern");
    reader.skip(2, "history padding");
    return entry;
}

void write_history_entry(Writer& writer, const MaoHistoryEntry& entry, std::size_t variable_count)
{
    for (std::size_t index = 0; index < variable_count; ++index)
        writer.f64(entry.variable_values[index], "history variable value");
    writer.zeros((max_mao_variables - variable_count) * 8, "unused history variable values");
    writer.f64(entry.score, "history score");
    writer.f32(entry.gain_dbi, "history gain");
    writer.f32(entry.front_to_back_db, "history front-to-back ratio");
    writer.f32(entry.resistance_ohm, "history resistance");
    writer.f32(entry.reactance_ohm, "history reactance");
    writer.f32(entry.swr, "history SWR");
    writer.f32(entry.elevation_deg, "history elevation");
    for (const auto value : entry.horizontal_pattern)
        writer.i16(value, "history horizontal pattern");
    for (const auto value : entry.vertical_pattern)
        writer.i16(value, "history vertical pattern");
    writer.zeros(2, "history padding");
}

} // namespace

MaoDocument parse_mao(std::string_view bytes, const Environment& defaults)
{
    Reader reader(bytes, ".mao");
    if (reader.bytes(mao_signature.size(), "signature") != mao_signature)
        reader.fail("signature", "expected MMANA Opt1.13");
    reader.skip(1, "signature padding");

    MaoDocument document;
    document.antenna = legacy_binary::read_antenna(reader, defaults);
    const auto variable_count = reader.count("variable count", max_mao_variables, variable_size);
    if (variable_count != 0)
    {
        document.variables.reserve(variable_count);
        for (std::size_t index = 0; index < variable_count; ++index)
            document.variables.push_back(read_variable(reader));
        reader.skip((max_mao_variables - variable_count) * variable_size, "unused variables");
    }
    document.targets = read_targets(reader);
    document.absolute_pitch = read_flag(reader, "absolute pitch");
    document.two_degree_pattern = read_flag(reader, "two-degree pattern");

    const auto history_count = reader.count("history count", max_mao_history);
    if (history_count != 0)
    {
        const auto cursor = reader.count("history cursor", max_mao_history - 1);
        if (history_count < max_mao_history && cursor != history_count)
            reader.fail("history cursor", "cursor does not follow active history");
        if (reader.remaining() < max_mao_history * history_entry_size)
            reader.fail("history", "truncated history storage");
        document.history.reserve(history_count);
        for (std::size_t index = 0; index < history_count; ++index)
            document.history.push_back(read_history_entry(reader, variable_count));
        reader.skip((max_mao_history - history_count) * history_entry_size, "unused history");
        if (history_count == max_mao_history)
        {
            const auto shift = static_cast<std::ptrdiff_t>(cursor);
            std::rotate(document.history.begin(), document.history.begin() + shift,
                        document.history.end());
        }
    }
    reader.finish();
    return document;
}

std::string serialize_mao(const MaoDocument& document)
{
    Writer writer(".mao");
    writer.bytes(mao_signature, "signature");
    writer.zeros(1, "signature padding");
    legacy_binary::write_antenna(writer, document.antenna);

    const auto variable_count = document.variables.size();
    writer.count(variable_count, max_mao_variables, "variable count");
    if (variable_count != 0)
    {
        for (const auto& variable : document.variables)
            write_variable(writer, variable);
        writer.zeros((max_mao_variables - variable_count) * variable_size, "unused variables");
    }
    write_targets(writer, document.targets);
    writer.i32(document.absolute_pitch, "absolute pitch");
    writer.i32(document.two_degree_pattern, "two-degree pattern");

    const auto history_count = document.history.size();
    writer.count(history_count, max_mao_history, "history count");
    if (history_count != 0)
    {
        writer.count(history_count % max_mao_history, max_mao_history - 1, "history cursor");
        for (const auto& entry : document.history)
            write_history_entry(writer, entry, variable_count);
        writer.zeros((max_mao_history - history_count) * history_entry_size, "unused history");
    }

    return writer.finish();
}

} // namespace qmmana
