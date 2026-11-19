#include "solver_fixture.h"
#include "equivalent_solver_fixture.h"

#include <qmmana/core/solver.h>
#include <qmmana/io/maa_codec.h>

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>

namespace
{

qmmana::AntennaModel fixture_model(std::string_view relative_path)
{
    const auto path = std::filesystem::path{QMMANA_FIXTURE_DIR} / relative_path;
    std::ifstream input{path, std::ios::binary};

    if (!input)
        throw std::runtime_error("Cannot open fixture: " + path.string());
    const std::string bytes{std::istreambuf_iterator<char>{input}, std::istreambuf_iterator<char>{}};
    qmmana::MaaReadOptions options;
    // Reproduce the baseline environment explicitly; these settings are not .maa fields.
    options.environment.media = {{13, 0.005, qmmana::missing_value, qmmana::missing_value}};
    options.environment.radial_count = 0;
    options.environment.radial_radius_m = 0;
    return qmmana::parse_maa(bytes, options).model;
}

void expect_equivalent_result(
    const qmmana::CalculationResult& actual, const qmmana::CalculationResult& expected)
{
    ASSERT_TRUE(actual.resistance_ohm.has_value());
    ASSERT_TRUE(actual.reactance_ohm.has_value());
    ASSERT_TRUE(expected.resistance_ohm.has_value());
    ASSERT_TRUE(expected.reactance_ohm.has_value());
    EXPECT_NEAR(*actual.resistance_ohm, *expected.resistance_ohm, 0.01);
    EXPECT_NEAR(*actual.reactance_ohm, *expected.reactance_ohm, 0.01);
    ASSERT_EQ(actual.pulses.size(), expected.pulses.size());
    ASSERT_FALSE(actual.pulses.empty());

    for (std::size_t index = 0; index < actual.pulses.size(); ++index)
    {
        SCOPED_TRACE(index);
        const auto expected_current = expected.pulses[index].amperes;
        EXPECT_LE(
            std::abs(actual.pulses[index].amperes - expected_current),
            1.0e-8 + 1.0e-4 * std::abs(expected_current));
    }

    EXPECT_NEAR(actual.accepted_power_w, expected.accepted_power_w, 1.0e-8);
    ASSERT_TRUE(actual.gain_dbi.has_value());
    ASSERT_TRUE(expected.gain_dbi.has_value());
    EXPECT_NEAR(*actual.gain_dbi, *expected.gain_dbi, 0.01);
}

TEST_P(SolverFixture, CalculatesFiniteResultsFromThePreparedAntennaInput)
{
    const auto model = fixture_model(std::string{"antennas/"} + GetParam());

    const auto result = qmmana::calculate_antenna(model);

    EXPECT_DOUBLE_EQ(result.frequency_mhz, model.frequency_mhz);
    ASSERT_TRUE(result.resistance_ohm.has_value());
    ASSERT_TRUE(result.reactance_ohm.has_value());
    ASSERT_TRUE(result.gain_dbi.has_value());
    EXPECT_GT(*result.resistance_ohm, 0);
    EXPECT_TRUE(std::isfinite(*result.reactance_ohm));
    EXPECT_TRUE(std::isfinite(*result.gain_dbi));
    EXPECT_GT(result.accepted_power_w, 0);
    ASSERT_FALSE(result.pulses.empty());

    for (const auto& pulse : result.pulses)
    {
        EXPECT_TRUE(std::isfinite(pulse.amperes.real()));
        EXPECT_TRUE(std::isfinite(pulse.amperes.imag()));
    }
}

INSTANTIATE_TEST_SUITE_P(
    BaselineInputs,
    SolverFixture,
    testing::Values(
        "dipole_auto.maa",
        "dipole_composite.maa",
        "dipole_custom_seg.maa",
        "dipole_disabled_wire.maa",
        "dipole_expressions.maa",
        "dipole_manual.maa",
        "dipole_real.maa",
        "dipole_stack.maa",
        "dipole_taper.maa",
        "loaded_lcq.maa",
        "loaded_rjx.maa",
        "monopole_perfect.maa",
        "monopole_real.maa",
        "square_loop.maa",
        "two_feed_phase.maa",
        "yagi3.maa"));

TEST_P(EquivalentSolverFixture, PreservesTheResultOfEquivalentModelRepresentations)
{
    const auto& sample = GetParam();
    const auto first_model = fixture_model(std::string{"antennas/"} + sample.first);
    const auto second_model = fixture_model(std::string{"antennas/"} + sample.second);

    const auto first = qmmana::calculate_antenna(first_model);
    const auto second = qmmana::calculate_antenna(second_model);

    expect_equivalent_result(second, first);
}

INSTANTIATE_TEST_SUITE_P(
    MetamorphicA02,
    EquivalentSolverFixture,
    testing::Values(
        EquivalentFixturePair{"dipole_manual.maa", "dipole_expressions.maa"},
        EquivalentFixturePair{"dipole_manual.maa", "dipole_disabled_wire.maa"},
        EquivalentFixturePair{"dipole_taper.maa", "dipole_custom_seg.maa"}));

TEST(SolverFixtures, StackMatchesExplicitCopiesOfGeometrySourcesAndLoads)
{
    auto stacked_model = fixture_model("antennas/dipole_stack.maa");
    qmmana::Load load;
    load.position = "w1c";
    load.type = 1;
    load.a[0] = 17;
    load.b[0] = 23;
    stacked_model.loads = {load};
    auto explicit_model = stacked_model;
    explicit_model.stack.horizontal_count = 1;
    explicit_model.stack.vertical_count = 1;
    auto lower_wire = stacked_model.wires.front();
    auto upper_wire = lower_wire;
    lower_wire.y1_m -= 2.5;
    lower_wire.y2_m -= 2.5;
    upper_wire.y1_m += 2.5;
    upper_wire.y2_m += 2.5;
    explicit_model.wires = {lower_wire, upper_wire};
    const double voltage_per_copy = stacked_model.sources.front().voltage / 2.0;
    explicit_model.sources = {{"w1c", 0, voltage_per_copy}, {"w2c", 0, voltage_per_copy}};
    explicit_model.loads.push_back(load);
    explicit_model.loads.back().position = "w2c";

    const auto stacked = qmmana::calculate_antenna(stacked_model);
    const auto expanded = qmmana::calculate_antenna(explicit_model);

    expect_equivalent_result(stacked, expanded);
}

TEST(SolverFixtures, RestoresTheDipoleResultAfterChangingOnlyTheWorkingFrequency)
{
    const auto model = fixture_model("antennas/dipole_manual.maa");
    qmmana::CalculationParameters parameters;
    parameters.frequency_mhz = 14.15;
    const auto first = qmmana::calculate_antenna(model, parameters);

    parameters.frequency_mhz = 14.0;
    const auto shifted = qmmana::calculate_antenna(model, parameters);
    EXPECT_DOUBLE_EQ(shifted.frequency_mhz, 14.0);
    EXPECT_NE(shifted.reactance_ohm, first.reactance_ohm);

    parameters.frequency_mhz = 14.15;
    EXPECT_EQ(qmmana::calculate_antenna(model, parameters), first);
}

TEST(SolverFixtures, MatchesBasicReactanceForAntennasWithConductorLoss)
{
    struct Reference
    {
        std::string_view path;
        std::size_t pulses;
        double reactance;
    };
    // MMANA-GAL Basic 3.5.3.82, at each model's saved frequency.
    constexpr std::array cases{
        Reference{"../../../ANT/HF multibands/Ant+tuner/EU1TTvert160.maa", 107, -0.1334280968},
        Reference{"../../../ANT/Match/GP14omega6,3m.maa", 233, -4.6650967598},
    };
    for (const auto& reference : cases)
    {
        SCOPED_TRACE(reference.path);
        const auto model = fixture_model(reference.path);
        const auto result = qmmana::calculate_antenna(model);
        ASSERT_EQ(result.pulses.size(), reference.pulses);
        ASSERT_TRUE(result.reactance_ohm.has_value());
        EXPECT_NEAR(*result.reactance_ohm, reference.reactance,
                    0.02 + 0.0005 * std::abs(reference.reactance));
    }
}

TEST(SolverFixtures, MatchesBasicAtTheQuadratureBoundaryForTaperedWires)
{
    const auto model = fixture_model("../../../ANT/HF multibands/HF beams/G4ZU 14.maa");
    const auto result = qmmana::calculate_antenna(model);

    ASSERT_EQ(result.pulses.size(), 244U);
    ASSERT_TRUE(result.reactance_ohm.has_value());
    // MMANA-GAL Basic 3.5.3.82 at the model frequency of 14.15 MHz.
    constexpr double basic_x = -9.0310220718;
    EXPECT_NEAR(*result.reactance_ohm, basic_x, 0.02 + 0.0005 * std::abs(basic_x));
}

} // namespace
