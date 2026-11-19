#include <qmmana/io/mab_codec.h>
#include <qmmana/io/mao_codec.h>

#include <gtest/gtest.h>

#include <bit>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace
{

constexpr std::string_view mab_115{"MMANA Res1.15\x1a\0\xa5", 16};
constexpr std::string_view mab_116{"MMANA Res1.16\x1a\0\xa5", 16};
constexpr std::string_view mao_113{"MMANA Opt1.13\x1a\0\xa5", 16};
constexpr std::size_t tail = 2313;

template<typename Unsigned>
void put_bits(std::string& bytes, std::size_t offset, Unsigned value)
{
    for (std::size_t index = 0; index < sizeof(value); ++index)
    {
        bytes.at(offset + index) = std::bit_cast<char>(static_cast<unsigned char>(value & 0xffU));
        value = static_cast<Unsigned>(value >> 8U);
    }
}

void put_int(std::string& bytes, std::size_t offset, std::int32_t value)
{
    put_bits(bytes, offset, std::bit_cast<std::uint32_t>(value));
}

void put_float(std::string& bytes, std::size_t offset, float value)
{
    put_bits(bytes, offset, std::bit_cast<std::uint32_t>(value));
}

void put_double(std::string& bytes, std::size_t offset, double value)
{
    put_bits(bytes, offset, std::bit_cast<std::uint64_t>(value));
}

// Offsets derived from the original Win32 records, independent of the codecs.
std::string antenna_bytes(std::string_view header)
{
    std::string bytes(tail, '\0');
    bytes.replace(0, 16, header);
    bytes.replace(16, 6, "Dipole");
    put_double(bytes, 145, 14.0);
    put_int(bytes, 153, 1);
    put_double(bytes, 165, -5.0);
    put_double(bytes, 189, 5.0);
    put_double(bytes, 205, -0.001);
    put_int(bytes, 213, 20);
    put_int(bytes, 217, 123);
    put_double(bytes, 225, 14.25);
    put_int(bytes, 233, 1);
    put_int(bytes, 237, 1);
    bytes.replace(241, 3, "w1c");
    bytes.at(250) = '\x7f'; // CDEF padding is unspecified.
    put_double(bytes, 257, 2.0);
    put_double(bytes, 265, 45.0);
    put_int(bytes, 273, 1);
    put_int(bytes, 277, 1);
    put_int(bytes, 281, 2);
    bytes.replace(285, 3, "w1b");
    put_int(bytes, 301, 1);
    put_double(bytes, 305, 12.5);
    put_double(bytes, 401, 25.0);
    put_int(bytes, 497, 400);
    put_int(bytes, 501, 40);
    put_double(bytes, 505, 2.0);
    put_int(bytes, 513, 1);
    put_int(bytes, 521, 1);
    put_int(bytes, 525, 1);
    put_double(bytes, 529, 20.0);
    put_double(bytes, 537, 21.0);
    put_double(bytes, 549, 20.0);
    put_double(bytes, 561, 50.0);
    put_int(bytes, 577, (60 << 16) | 120);
    put_int(bytes, 581, 1);
    put_double(bytes, 585, -0.001);
    put_double(bytes, 593, 99999.9);
    put_double(bytes, 673, 0.001);
    put_int(bytes, 2305, 4);
    bytes.replace(2309, 4, "A\r\nB");
    return bytes;
}

TEST(LegacyBinaryCodec, OpensMab115ModelAndPreservesObsoleteSuffix)
{
    auto bytes = antenna_bytes(mab_115);
    bytes.append("\x01\0\x02", 3);
    qmmana::Environment defaults;
    defaults.pulse_limit = 4096;
    const auto document = qmmana::parse_mab(bytes, defaults);

    EXPECT_EQ(document.version, qmmana::MabVersion::model_only_1_15);
    EXPECT_FALSE(document.result.has_value());
    EXPECT_EQ(document.legacy_payload, bytes.substr(tail));
    EXPECT_DOUBLE_EQ(document.antenna.working_frequency_mhz, 14.25);
    const auto& model = document.antenna.model;
    EXPECT_EQ(model.name, "Dipole");
    EXPECT_EQ(model.comments, "A\nB");
    EXPECT_EQ(model.environment.pulse_limit, 4096);
    EXPECT_EQ(model.environment.back_elevation_deg, 60);
    ASSERT_EQ(model.wires.size(), 1U);
    EXPECT_DOUBLE_EQ(model.wires[0].y1_m, -5.0);
    ASSERT_EQ(model.sources.size(), 1U);
    EXPECT_DOUBLE_EQ(model.sources[0].phase_deg, 45.0);
    ASSERT_EQ(model.loads.size(), 1U);
    EXPECT_EQ(model.loads[0].coefficient_count, 1U);
    EXPECT_DOUBLE_EQ(model.loads[0].b[0], 25.0);
    EXPECT_DOUBLE_EQ(model.loads[0].b[1], qmmana::missing_value);
    ASSERT_EQ(model.composite_wires.size(), 1U);
    ASSERT_EQ(model.composite_wires[0].sections.size(), 1U);
    EXPECT_DOUBLE_EQ(model.composite_wires[0].sections[0].radius_m, 0.001);
    EXPECT_EQ(qmmana::parse_mab(qmmana::serialize_mab(document), defaults), document);
}

TEST(LegacyBinaryCodec, ImportsMab116ResultAndUsesItsPatternResolution)
{
    auto bytes = antenna_bytes(mab_116);
    bytes.resize(tail + 48660, '\0');
    put_int(bytes, tail, 1);
    bytes.replace(tail + 4, 6, "Result");
    put_float(bytes, tail + 140, 14.25F);
    put_float(bytes, tail + 144, 72.5F);
    put_float(bytes, tail + 148, qmmana::missing_float);
    put_int(bytes, tail + 192, 2);
    put_float(bytes, tail + 224, -3.5F);
    put_float(bytes, tail + 6716, 0.5F);
    put_float(bytes, tail + 48656, 12.0F);
    const auto document = qmmana::parse_mab(bytes);

    ASSERT_TRUE(document.result.has_value());
    EXPECT_EQ(document.result->name, "Result");
    const auto result = qmmana::to_calculation_result(*document.result);
    EXPECT_EQ(result.resistance_ohm, 72.5F);
    EXPECT_FALSE(result.reactance_ohm.has_value());
    EXPECT_FLOAT_EQ(result.horizontal_elevation_deg, 12.0F);
    ASSERT_EQ(result.vertical_pattern[0].size(), 91U);
    EXPECT_FLOAT_EQ(result.vertical_pattern[0][0], -3.5F);
    EXPECT_EQ(result.horizontal_pattern[0].size(), 180U);
    ASSERT_EQ(result.current_magnitudes.size(), 1U);
    EXPECT_FLOAT_EQ(result.current_magnitudes[0], 0.5F);
    EXPECT_EQ(qmmana::parse_mab(qmmana::serialize_mab(document)), document);
}

TEST(LegacyBinaryCodec, OpensMab116WithoutCalculation)
{
    auto bytes = antenna_bytes(mab_116);
    bytes.resize(tail + 4, '\0');
    const auto document = qmmana::parse_mab(bytes);
    EXPECT_EQ(document.version, qmmana::MabVersion::results_1_16);
    EXPECT_FALSE(document.result.has_value());
    EXPECT_EQ(qmmana::parse_mab(qmmana::serialize_mab(document)), document);
}

TEST(LegacyBinaryCodec, WritesLiveMab116WithBothCutsAndSignedDisplayCurrents)
{
    qmmana::MabDocument file;
    auto& model = file.antenna.model;
    model.name = "Calculated antenna";
    model.environment.type = 1;
    model.environment.height_m = 12.5;
    model.environment.reference_resistance_ohm = 75;
    model.environment.reference_reactance_ohm = 10;
    file.antenna.working_frequency_mhz = 14.125;
    qmmana::CalculationResult calculated;
    calculated.frequency_mhz = 14.125;
    calculated.resistance_ohm = 73.0F;
    calculated.gain_dbi = 9.0F;
    calculated.horizontal_elevation_deg = 15.0F;
    calculated.pattern_step_deg = 2;
    calculated.current_magnitudes = {0.125F, 0.25F};
    calculated.signed_current_magnitudes = {-0.125F, 0.25F};
    calculated.horizontal_pattern = {std::vector<float>(180, -9.0F),
        std::vector<float>(180, -7.0F), std::vector<float>(180, -3.0F)};
    calculated.vertical_pattern = {std::vector<float>(91, -8.0F),
        std::vector<float>(91, -6.0F), std::vector<float>(91, -2.0F)};
    calculated.horizontal_pattern[2][5] = 8.0F;
    calculated.vertical_pattern[2][70] = calculated.vertical_pattern[2][80] = 7.0F;
    file.result = qmmana::make_mab_result(model, calculated);
    const auto saved = qmmana::parse_mab(qmmana::serialize_mab(file));

    ASSERT_TRUE(saved.result.has_value());
    const auto& record = *saved.result;
    EXPECT_EQ(record.name, "Calculated antenna");
    EXPECT_EQ(record.summary.environment_type, 1);
    EXPECT_FLOAT_EQ(record.summary.height_m, 12.5F);
    EXPECT_FLOAT_EQ(record.summary.reference_resistance_ohm, 75.0F);
    EXPECT_FLOAT_EQ(record.summary.reference_reactance_ohm, 10.0F);
    EXPECT_EQ(record.summary.back_angles, (60 << 16) | 120);
    EXPECT_FLOAT_EQ(record.summary.horizontal_peak_dbi, -7.0F);
    EXPECT_FLOAT_EQ(record.summary.vertical_peak_dbi, -9.0F);
    EXPECT_EQ(record.horizontal_peak_index, 5);
    EXPECT_EQ(record.vertical_peak_index, 80);
    EXPECT_FLOAT_EQ(record.max_gain_dbi, 9.0F);
    const auto restored = qmmana::to_calculation_result(record);
    EXPECT_DOUBLE_EQ(restored.frequency_mhz, 14.125);
    EXPECT_EQ(restored.resistance_ohm, 73.0F);
    EXPECT_FALSE(restored.reactance_ohm.has_value());
    EXPECT_FLOAT_EQ(restored.horizontal_elevation_deg, 15.0F);
    EXPECT_EQ(restored.horizontal_pattern, calculated.horizontal_pattern);
    EXPECT_EQ(restored.vertical_pattern, calculated.vertical_pattern);
    EXPECT_EQ(restored.current_magnitudes, calculated.signed_current_magnitudes);
}

TEST(LegacyBinaryCodec, RejectsLiveResultWithAnIncompletePatternGrid)
{
    qmmana::CalculationResult calculated;
    calculated.frequency_mhz = 14.125;
    calculated.pattern_step_deg = 1;
    calculated.horizontal_pattern[2].assign(180, 0.0F);

    EXPECT_THROW(static_cast<void>(qmmana::make_mab_result({}, calculated)), qmmana::LegacyBinaryError);
}

TEST(LegacyBinaryCodec, OpensMao113WithWrappedOptimizationHistory)
{
    constexpr std::size_t targets = tail + 4 + 128 * 76;
    constexpr std::size_t history = targets + 2608 + 16;
    auto bytes = antenna_bytes(mao_113);
    bytes.resize(history + 128 * 1600, '\0');
    put_int(bytes, tail, 1);
    put_int(bytes, tail + 4, 4); // Frequency variable.
    put_int(bytes, tail + 8, -1);
    put_double(bytes, tail + 32, 0.125);
    put_double(bytes, targets + 4, 35.5);
    put_int(bytes, targets + 1164, 1);
    put_double(bytes, targets + 1172, 14.25);
    put_int(bytes, targets + 2564, 2);
    bytes.replace(targets + 2588, 3, "w1c");
    put_int(bytes, targets + 2608, 1);
    put_int(bytes, targets + 2616, 128);
    put_int(bytes, targets + 2620, 1); // Slot 1 is oldest, slot 0 is newest.
    put_double(bytes, history + 1024, 42.0);
    put_double(bytes, history + 1600, 14.25);
    put_bits(bytes, history + 1600 + 1056, std::uint16_t{0xff00});

    const auto document = qmmana::parse_mao(bytes);
    ASSERT_EQ(document.variables.size(), 1U);
    EXPECT_EQ(document.variables[0].type, qmmana::MaoVariableType::frequency);
    EXPECT_DOUBLE_EQ(document.variables[0].step, 0.125);
    EXPECT_DOUBLE_EQ(document.targets.gain_weight, 35.5);
    EXPECT_EQ(document.targets.matching, qmmana::MaoMatching::target_impedance);
    ASSERT_EQ(document.targets.bands.size(), 1U);
    EXPECT_DOUBLE_EQ(document.targets.bands[0].frequency_mhz, 14.25);
    ASSERT_EQ(document.history.size(), 128U);
    EXPECT_DOUBLE_EQ(document.history.front().variable_values[0], 14.25);
    EXPECT_EQ(document.history.front().horizontal_pattern[0], -256);
    EXPECT_DOUBLE_EQ(document.history.back().score, 42.0);
    EXPECT_EQ(qmmana::parse_mao(qmmana::serialize_mao(document)), document);
}

TEST(LegacyBinaryCodec, RejectsUnknownVersionAndOutOfBoundsRecords)
{
    auto bytes = antenna_bytes(mab_115);
    bytes[12] = '4';
    EXPECT_THROW(static_cast<void>(qmmana::parse_mab(bytes)), qmmana::LegacyBinaryError);

    bytes = antenna_bytes(mab_115);
    put_int(bytes, 153, 513);
    EXPECT_THROW(static_cast<void>(qmmana::parse_mab(bytes)), qmmana::LegacyBinaryError);

    bytes = antenna_bytes(mab_115);
    put_int(bytes, 2305, -1);
    EXPECT_THROW(static_cast<void>(qmmana::parse_mab(bytes)), qmmana::LegacyBinaryError);

    bytes = antenna_bytes(mab_116);
    bytes.resize(tail + 4, '\0');
    put_int(bytes, tail, 1);
    EXPECT_THROW(static_cast<void>(qmmana::parse_mab(bytes)), qmmana::LegacyBinaryError);

    bytes = antenna_bytes(mao_113);
    bytes.resize(tail + 4, '\0');
    put_int(bytes, tail, 129);
    EXPECT_THROW(static_cast<void>(qmmana::parse_mao(bytes)), qmmana::LegacyBinaryError);
}

} // namespace
