#include "lcq_feed_load.h"
#include "invalid_solver_pattern_step.h"
#include "observer_failure.h"
#include "published_mininec_dipole.h"

#include "legacy/calculation_tasks.h"
#include "legacy/far_field_tasks.h"

#include <qmmana/core/field_grid.h>
#include <qmmana/core/solver.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstddef>
#include <memory>
#include <numbers>
#include <optional>
#include <span>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace
{

qmmana::AntennaModel dipole(int segments = 20)
{
    qmmana::AntennaModel model;
    model.name = "Solver contract dipole";
    model.frequency_mhz = 14.15;
    model.wires = {{0, -5.1, 0, 0, 5.1, 0, 0.001, segments}};
    model.sources = {{"w1c", 0, 1}};
    model.automatic_source_voltage = false;
    model.environment.type = 0;
    model.environment.height_m = 0;
    model.environment.wire_loss = 0;
    model.stack.horizontal_spacing_m = model.stack.vertical_spacing_m = 299.8 / model.frequency_mhz;
    return model;
}

std::complex<double> impedance(const qmmana::CalculationResult& result)
{
    return {result.resistance_ohm.value(), result.reactance_ohm.value()};
}

void expect_impedance_close(
    const qmmana::CalculationResult& actual, const qmmana::CalculationResult& expected,
    double tolerance_ohm = 0.01)
{
    ASSERT_TRUE(actual.resistance_ohm.has_value());
    ASSERT_TRUE(actual.reactance_ohm.has_value());
    ASSERT_TRUE(expected.resistance_ohm.has_value());
    ASSERT_TRUE(expected.reactance_ohm.has_value());
    EXPECT_NEAR(*actual.resistance_ohm, *expected.resistance_ohm, tolerance_ohm);
    EXPECT_NEAR(*actual.reactance_ohm, *expected.reactance_ohm, tolerance_ohm);
}

void expect_currents_close(
    const qmmana::CalculationResult& actual, const qmmana::CalculationResult& expected,
    double scale = 1.0)
{
    ASSERT_EQ(actual.pulses.size(), expected.pulses.size());
    ASSERT_FALSE(actual.pulses.empty());

    for (std::size_t index = 0; index < actual.pulses.size(); ++index)
    {
        SCOPED_TRACE(index);
        const auto wanted = scale * expected.pulses[index].amperes;
        const auto error = actual.pulses[index].amperes - wanted;
        // The matrix remains float; transformed models need not be bit-identical.
        EXPECT_LE(std::abs(error), 1.0e-8 + 1.0e-4 * std::abs(wanted));
    }
}

void expect_pattern_close(const std::vector<float>& actual, const std::vector<float>& expected)
{
    ASSERT_EQ(actual.size(), expected.size());
    ASSERT_FALSE(actual.empty());
    std::size_t compared = 0;

    for (std::size_t index = 0; index < actual.size(); ++index)
    {
        SCOPED_TRACE(index);
        ASSERT_TRUE(std::isfinite(actual[index]));
        ASSERT_TRUE(std::isfinite(expected[index]));

        // Absolute dB errors in deep radiation nulls are not a stable contract.
        if (std::max(actual[index], expected[index]) > -60.0F)
        {
            EXPECT_NEAR(actual[index], expected[index], 0.01);
            ++compared;
        }
    }

    EXPECT_GT(compared, 0U);
}

void expect_total_patterns_close(
    const qmmana::CalculationResult& actual, const qmmana::CalculationResult& expected)
{
    expect_pattern_close(actual.horizontal_pattern[2], expected.horizontal_pattern[2]);
    expect_pattern_close(actual.vertical_pattern[2], expected.vertical_pattern[2]);
}

qmmana::Load complex_load(double resistance_ohm, double reactance_ohm)
{
    qmmana::Load load;
    load.position = "w1c";
    load.type = 1;
    load.a[0] = resistance_ohm;
    load.b[0] = reactance_ohm;
    return load;
}

void expect_wire_pulse_positions(const qmmana::CalculationResult& result, int wire_number,
                                 std::span<const double> expected_x_m, double tolerance_m)
{
    SCOPED_TRACE(wire_number);
    std::vector<double> actual_x_m;
    for (const auto& pulse : result.pulses)
    {
        if (pulse.wire_number == wire_number)
            actual_x_m.push_back(pulse.position_m[0]);
    }

    ASSERT_EQ(actual_x_m.size(), expected_x_m.size());
    for (std::size_t index = 0; index < actual_x_m.size(); ++index)
    {
        SCOPED_TRACE(index);
        EXPECT_NEAR(actual_x_m[index], expected_x_m[index], tolerance_m);
    }
}

TEST(Solver, PublishesPhysicalUnitsForAnIsolatedTwentySegmentDipole)
{
    const auto model = dipole();

    const auto result = qmmana::calculate_antenna(model);

    EXPECT_DOUBLE_EQ(result.frequency_mhz, model.frequency_mhz);
    ASSERT_TRUE(result.resistance_ohm.has_value());
    ASSERT_TRUE(result.reactance_ohm.has_value());
    ASSERT_TRUE(result.swr.has_value());
    ASSERT_TRUE(result.gain_dbi.has_value());
    EXPECT_GT(*result.resistance_ohm, 0);
    EXPECT_TRUE(std::isfinite(*result.reactance_ohm));
    EXPECT_GE(*result.swr, 1);
    EXPECT_TRUE(std::isfinite(*result.gain_dbi));
    EXPECT_GT(result.accepted_power_w, 0);
    ASSERT_EQ(result.pulses.size(), 19U);
    ASSERT_EQ(result.current_magnitudes.size(), result.pulses.size());

    for (std::size_t index = 0; index < result.pulses.size(); ++index)
    {
        const auto& pulse = result.pulses[index];
        EXPECT_EQ(pulse.wire_number, 1U);
        EXPECT_DOUBLE_EQ(pulse.position_m[0], 0);
        EXPECT_DOUBLE_EQ(pulse.position_m[2], 0);
        EXPECT_GT(pulse.position_m[1], -5.1);
        EXPECT_LT(pulse.position_m[1], 5.1);
        EXPECT_NEAR(result.current_magnitudes[index], std::abs(pulse.amperes), 1.0e-8);
    }

    const auto feed = std::find_if(result.pulses.begin(), result.pulses.end(), [](const auto& pulse)
    {
        return std::abs(pulse.position_m[1]) < 1.0e-6;
    });

    ASSERT_NE(feed, result.pulses.end());
    EXPECT_NEAR(result.accepted_power_w, 0.5 * feed->amperes.real(), 1.0e-8);
}

TEST(Solver, ManualSegmentationRoundsToEvenAndLimitsShortThickWires)
{
    auto model = dipole();
    model.wires.push_back({0, 20, 0, 1, 20, 0, 0.05, 3});
    model.wires.push_back({0, 27, 0, 0.26, 27, 0, 0.05, 4});
    model.wires.push_back({0, 76, 0, 0.09, 76, 0, 0.05, 1});
    model.wires.push_back({0, 79, 0, 0.03, 79, 0, 0.005, 5});
    model.wires.push_back({0, 82, 0, 0.030001, 82, 0, 0.005, 5});
    model.wires.push_back({0, 85, 0, 0.05, 85, 0, 0.005, 5});

    const auto result = qmmana::calculate_antenna(model);

    expect_wire_pulse_positions(result, 2, std::array{0.25, 0.50, 0.75}, 1.0e-10);
    expect_wire_pulse_positions(result, 3, std::array{0.13}, 1.0e-10);
    expect_wire_pulse_positions(result, 4, std::array{0.045}, 1.0e-10);
    expect_wire_pulse_positions(result, 5, std::array{0.015}, 1.0e-10);
    expect_wire_pulse_positions(result, 6, std::array{0.00750025, 0.0150005, 0.02250075}, 1.0e-10);
    expect_wire_pulse_positions(result, 7, std::array{0.05 / 6, 0.05 / 3, 0.025, 0.05 * 2 / 3, 0.05 * 5 / 6},
                                1.0e-10);
}

TEST(Solver, ManualSegmentationUsesTwoSegmentsBelowTheBasicWavelengthThreshold)
{
    auto model = dipole();
    model.frequency_mhz = 7.05;
    constexpr double short_length_m = 0.0282842712475;
    constexpr double long_length_m = 0.0299;
    model.wires.push_back({0, 8, 0, short_length_m, 8, 0, 0.001, 4});
    model.wires.push_back({0, 9, 0, long_length_m, 9, 0, 0.001, 4});

    const auto lower_frequency = qmmana::calculate_antenna(model);
    expect_wire_pulse_positions(lower_frequency, 2, std::array{short_length_m / 2}, 1.0e-10);
    expect_wire_pulse_positions(lower_frequency, 3,
                                std::array{long_length_m / 4, long_length_m / 2, long_length_m * 3 / 4}, 1.0e-10);

    qmmana::CalculationParameters parameters;
    parameters.frequency_mhz = 27.5;
    expect_wire_pulse_positions(qmmana::calculate_antenna(model, parameters), 2,
                                std::array{short_length_m / 4, short_length_m / 2, short_length_m * 3 / 4}, 1.0e-10);
}

TEST(Solver, AutomaticTaperMatchesBasicPulseLocationsForAThickWire)
{
    auto model = dipole();
    model.frequency_mhz = 14.99;
    model.wires.front() = {-4.95, 0, 0, 4.95, 0, 0, 0.001, 20};
    model.wires.push_back({0, 55, 0, 4.74, 55, 0, 0.05, -1});

    const auto result = qmmana::calculate_antenna(model);

    // MMANA-GAL Basic 3.5.3.82 exports coordinates rounded to one millimetre.
    constexpr std::array expected_x_m{0.100, 0.201, 0.402, 0.804, 1.326, 1.848, 2.370,
                                      2.892, 3.414, 3.936, 4.338, 4.539, 4.640};
    expect_wire_pulse_positions(result, 2, expected_x_m, 0.000501);
}

TEST(Solver, OneSidedTaperAddsAMiddleSegmentAtTheBasicPitchThreshold)
{
    auto model = dipole();
    model.frequency_mhz = 14.05;
    model.segmentation = {400, 40, 2.0, 1};
    model.wires.push_back({0, 6, 0, 1.050, 6, 0, 0.01, -2});
    model.wires.push_back({0, 7, 0, 1.050, 7, 0, 0.01, -3});
    model.wires.push_back({0, 8, 0, 1.060, 8, 0, 0.01, -2});
    model.wires.push_back({0, 9, 0, 1.060, 9, 0, 0.01, -3});
    model.wires.push_back({0, 10, 0, 1.060, 10, 0, 0.01, -1});

    const auto result = qmmana::calculate_antenna(model);

    ASSERT_EQ(result.pulses.size(), 46U);
    // Basic's current export rounds the pulse coordinates to one millimetre.
    constexpr double tolerance_m = 0.000501;
    expect_wire_pulse_positions(result, 2, std::array{0.053, 0.107, 0.213, 0.427}, tolerance_m);
    expect_wire_pulse_positions(result, 3, std::array{0.623, 0.837, 0.943, 0.997}, tolerance_m);
    expect_wire_pulse_positions(result, 4, std::array{0.053, 0.107, 0.213, 0.427, 0.743}, tolerance_m);
    expect_wire_pulse_positions(result, 5, std::array{0.317, 0.633, 0.847, 0.953, 1.007}, tolerance_m);
    expect_wire_pulse_positions(result, 6, std::array{0.053, 0.107, 0.213, 0.372, 0.530, 0.688,
                                                     0.847, 0.953, 1.007}, tolerance_m);
}

TEST(Solver, OneSidedTaperUsesConfiguredPitchAfterIncreasingTheMiddleDensity)
{
    auto model = dipole();
    model.frequency_mhz = 21.05;
    model.segmentation = {400, 50, 2.0, 1};
    model.wires.push_back({0, 8, 0, 0.352, 8, 0, 0.008, -3});

    const auto result = qmmana::calculate_antenna(model);

    ASSERT_EQ(result.pulses.size(), 22U);
    expect_wire_pulse_positions(result, 2, std::array{0.210, 0.281, 0.316}, 0.000501);
}

TEST(Solver, ConnectedEndSourceUsesTheLastPulseOfTheNamedWire)
{
    auto model = dipole();
    model.wires = {
        {-5.1, 0, 0, 0, 0, 0, 0.001, 10},
        {5.1, 0, 0, 0, 0, 0, 0.001, 10}
    };

    // The second wire owns the shared end pulse at the junction.
    for (const auto [anchor, pulse] : std::array{
             std::pair{"w1e", "9"}, std::pair{"w1e1", "8"}, std::pair{"w2e", "19"}})
    {
        SCOPED_TRACE(anchor);
        model.sources.front().position = pulse;
        const auto expected = qmmana::calculate_antenna(model);
        model.sources.front().position = anchor;
        EXPECT_EQ(qmmana::calculate_antenna(model), expected);
    }
}

TEST(Solver, EndLoadOnTheLastBranchResolvesToItsJunctionPulse)
{
    auto model = dipole();
    model.wires = {
        {-5.1, 0, 0, 0, 0, 0, 0.001, 10},
        {5.1, 0, 0, 0, 0, 0, 0.001, 10},
        {0, 3, 0, 0, 0, 0, 0.001, 6}
    };
    model.sources.front().position = "w1e";
    model.loads = {complex_load(50, 20)};
    model.loads.front().position = "25";
    const auto expected = qmmana::calculate_antenna(model);
    ASSERT_EQ(expected.pulses.size(), 25U);
    EXPECT_EQ(expected.pulses.back().position_m, (std::array{0.0, 0.0, 0.0}));

    model.loads.front().position = "w3e";
    EXPECT_EQ(qmmana::calculate_antenna(model), expected);
}

TEST_P(LcqFeedLoad, AddsTheIndependentCircuitImpedanceAtTheFeed)
{
    const auto& sample = GetParam();
    auto model = dipole();
    const auto unloaded = qmmana::calculate_antenna(model);
    qmmana::Load load;
    load.position = "w1c";
    load.type = 0;
    load.a[0] = sample.inductance_uh;
    load.b[0] = sample.capacitance_pf;
    load.a[1] = sample.quality_factor;
    model.loads = {load};

    const auto loaded = qmmana::calculate_antenna(model);

    const double omega = 2 * std::numbers::pi * model.frequency_mhz * 1.0e6;
    const double inductive_x = omega * sample.inductance_uh * 1.0e-6;
    const double capacitive_x = sample.capacitance_pf == 0
        ? 0 : -1.0 / (omega * sample.capacitance_pf * 1.0e-12);
    const double loss_x = sample.inductance_uh != 0 ? inductive_x : -capacitive_x;
    const double resistance = sample.quality_factor == 0 ? 0 : loss_x / sample.quality_factor;
    std::complex<double> expected{resistance, sample.inductance_uh != 0 ? inductive_x : capacitive_x};

    if (sample.inductance_uh != 0 && sample.capacitance_pf != 0)
    {
        expected = 1.0 / (1.0 / expected + 1.0 / std::complex<double>{0, capacitive_x});
    }

    const auto added = impedance(loaded) - impedance(unloaded);
    EXPECT_NEAR(added.real(), expected.real(), 0.02);
    EXPECT_NEAR(added.imag(), expected.imag(), 0.02);
}

INSTANTIATE_TEST_SUITE_P(
    AnalyticalA01,
    LcqFeedLoad,
    testing::Values(LcqCase{5, 0, 200}, LcqCase{0, 100, 200}, LcqCase{5, 10, 200}, LcqCase{5, 0, 0}));

TEST(Solver, MatchesBasicAcrossTheResonanceOfAParallelLcqLoad)
{
    auto model = dipole();
    model.segmentation = {800, 80, 2.0, 1};
    model.wires = {{0.13, 0, 0, -0.13, 0, 0, 0.0008, -1},
                   {0.13, 0, 0, 19.65, 0, 0, 0.0008, -1},
                   {-0.13, 0, 0, -19.65, 0, 0, 0.0008, -1},
                   {0, 0, -0.13, -0.13, 0, 0, 0.0008, -1},
                   {0, 0, -0.13, 0.13, 0, 0, 0.0008, -1}};
    model.sources = {{"w4b", 0, 1}};
    model.environment.type = 2;
    model.environment.height_m = 18;
    model.environment.reference_resistance_ohm = 75;
    qmmana::Load load;
    load.position = "w1c";
    load.a[0] = 0.475329;
    load.b[0] = 4000;
    load.a[1] = 300;
    model.loads = {load};

    // MMANA-GAL Basic 3.5.3.82, ANT/HF simple/Dipole/dipole-wide2.maa with varied frequency.
    for (const auto& [frequency, expected_x] : std::array{
             std::pair{3.648, -0.095521457}, std::pair{3.65, 0.383831054},
             std::pair{3.652, 0.873071074}, std::pair{3.675, 5.704405785}})
    {
        SCOPED_TRACE(frequency);
        model.frequency_mhz = frequency;
        const auto result = qmmana::calculate_antenna(model);
        ASSERT_EQ(result.pulses.size(), 54U);
        ASSERT_TRUE(result.reactance_ohm.has_value());
        EXPECT_NEAR(*result.reactance_ohm, expected_x, 0.02);
    }
}

TEST(Solver, DisabledLoadsHaveTheUnloadedObservableResult)
{
    auto model = dipole();
    const auto unloaded = qmmana::calculate_antenna(model);
    model.loads = {complex_load(17, -23)};
    model.loads_enabled = false;

    const auto disabled = qmmana::calculate_antenna(model);

    EXPECT_EQ(disabled, unloaded);
}

TEST(Solver, ConstantSDomainLoadDoesNotInheritEarlierReactiveCoefficients)
{
    auto model = dipole();
    model.loads = {complex_load(17, 0)};
    const auto expected = qmmana::calculate_antenna(model);
    model.loads = {complex_load(9, 150)};
    static_cast<void>(qmmana::calculate_antenna(model));
    qmmana::Load laplace;
    laplace.position = "w1c";
    laplace.type = 2;
    laplace.coefficient_count = 1;
    laplace.a[0] = 17;
    laplace.b[0] = 1;
    model.loads = {laplace};

    const auto actual = qmmana::calculate_antenna(model);

    expect_impedance_close(actual, expected);
    expect_currents_close(actual, expected);
}

TEST(Solver, RepeatingAModelAfterDifferentGroundAndLoadsRestoresTheWholeResult)
{
    const auto first_model = dipole();
    const auto first = qmmana::calculate_antenna(first_model);
    auto second_model = dipole(40);
    second_model.frequency_mhz = 7.1;
    second_model.environment.type = 2;
    second_model.environment.height_m = 12;
    second_model.environment.media = {{13, 0.005, qmmana::missing_value, qmmana::missing_value}};
    second_model.loads = {complex_load(5, 100)};
    static_cast<void>(qmmana::calculate_antenna(second_model));

    const auto repeated = qmmana::calculate_antenna(first_model);

    EXPECT_EQ(repeated, first);
}

TEST(Solver, PreparationFailureDoesNotChangeTheNextValidResult)
{
    const auto model = dipole();
    const auto first = qmmana::calculate_antenna(model);
    auto too_many_pulses = model;
    too_many_pulses.environment.pulse_limit = 5;

    try
    {
        static_cast<void>(qmmana::calculate_antenna(too_many_pulses));
        FAIL() << "Preparation exceeded the explicitly configured pulse storage";
    }
    catch (const qmmana::SolverError& error)
    {
        EXPECT_EQ(error.code(), qmmana::SolverErrorCode::preparation_failed);
    }

    EXPECT_EQ(qmmana::calculate_antenna(model), first);
}

TEST(Solver, PreservesTheLastPulseCurrentAtExactAndMaximumMatrixCapacity)
{
    // Reference currents from the SSE2 solver at 1 V. The nine-pulse LU
    // updates rows of lengths 8 down to 1, covering all four-column tails.
    for (const auto& [pulses, expected] : std::array{
             std::pair{1, std::complex{0.0035593794, -0.0078903446}},
             std::pair{5, std::complex{0.0075910101, 0.0005388528}},
             std::pair{9, std::complex{0.0045972234, 0.0006735919}}})
    {
        SCOPED_TRACE(pulses);
        auto model = dipole(pulses + 1);
        model.environment.pulse_limit = pulses;

        const auto result = qmmana::calculate_antenna(model);

        ASSERT_EQ(result.pulses.size(), static_cast<std::size_t>(pulses));
        EXPECT_LE(std::abs(result.pulses.back().amperes - expected), 1.0e-7);

        model.environment.pulse_limit = static_cast<int>(qmmana::max_pulses);
        EXPECT_EQ(qmmana::calculate_antenna(model), result);
    }
}

TEST(Solver, TwentyOneRequestedSegmentsRequireTwentyOnePulseSlots)
{
    auto model = dipole(21);
    model.environment.pulse_limit = 21;

    const auto exact_capacity = qmmana::calculate_antenna(model);

    EXPECT_EQ(exact_capacity.pulses.size(), 21U);
    EXPECT_GT(exact_capacity.accepted_power_w, 0);
    model.environment.pulse_limit = 20;
    try
    {
        static_cast<void>(qmmana::calculate_antenna(model));
        FAIL() << "Twenty-one prepared pulses cannot fit into twenty slots";
    }
    catch (const qmmana::SolverError& error)
    {
        EXPECT_EQ(error.code(), qmmana::SolverErrorCode::preparation_failed);
    }
}

TEST(Solver, RejectsAnOutOfRangeResolvedFeedPulseBeforeSolving)
{
    auto model = dipole();
    model.sources.front().position = "w1c+99";

    try
    {
        static_cast<void>(qmmana::calculate_antenna(model));
        FAIL() << "The source refers beyond the prepared pulse array";
    }
    catch (const qmmana::SolverError& error)
    {
        EXPECT_EQ(error.code(), qmmana::SolverErrorCode::preparation_failed);
    }
}

TEST(Solver, RejectsAnActiveZeroLengthWireAsAnInvalidModel)
{
    auto model = dipole();
    model.wires.front().y2_m = model.wires.front().y1_m;

    try
    {
        static_cast<void>(qmmana::calculate_antenna(model));
        FAIL() << "An active wire must have nonzero length";
    }
    catch (const qmmana::SolverError& error)
    {
        EXPECT_EQ(error.code(), qmmana::SolverErrorCode::invalid_model);
    }
}

TEST(Solver, RejectsNegativeCalculationFrequency)
{
    qmmana::CalculationParameters parameters;
    parameters.frequency_mhz = -1;

    try
    {
        static_cast<void>(qmmana::calculate_antenna(dipole(), parameters));
        FAIL() << "Negative working frequency was accepted";
    }
    catch (const qmmana::SolverError& error)
    {
        EXPECT_EQ(error.code(), qmmana::SolverErrorCode::invalid_parameters);
    }
}

TEST_P(InvalidSolverPatternStep, RejectsUnsupportedPatternModes)
{
    qmmana::CalculationParameters parameters;
    parameters.pattern_step_deg = GetParam();

    try
    {
        static_cast<void>(qmmana::calculate_antenna(dipole(), parameters));
        FAIL() << "Only the original one- and two-degree pattern modes are supported";
    }
    catch (const qmmana::SolverError& error)
    {
        EXPECT_EQ(error.code(), qmmana::SolverErrorCode::invalid_parameters);
    }
}

INSTANTIATE_TEST_SUITE_P(UnsupportedModes, InvalidSolverPatternStep, testing::Values(0, 3));

TEST(Solver, OneAndTwoDegreePatternModesUseTheSameCurrentSolution)
{
    qmmana::CalculationParameters fine_parameters;
    fine_parameters.pattern_step_deg = 1;
    qmmana::CalculationParameters coarse_parameters;
    coarse_parameters.pattern_step_deg = 2;

    const auto fine = qmmana::calculate_antenna(dipole(), fine_parameters);
    const auto coarse = qmmana::calculate_antenna(dipole(), coarse_parameters);

    EXPECT_EQ(fine.pattern_step_deg, 1);
    EXPECT_EQ(coarse.pattern_step_deg, 2);
    EXPECT_GT(fine.horizontal_pattern[2].size(), coarse.horizontal_pattern[2].size());
    expect_impedance_close(coarse, fine);
    expect_currents_close(coarse, fine);
}

TEST(Solver, ExplicitWorkingFrequencyOverridesTheDesignFrequency)
{
    const auto model = dipole();
    qmmana::CalculationParameters parameters;
    parameters.frequency_mhz = 7.1;
    auto matching_design = model;
    matching_design.frequency_mhz = parameters.frequency_mhz;

    const auto overridden = qmmana::calculate_antenna(model, parameters);
    const auto matching = qmmana::calculate_antenna(matching_design);

    EXPECT_DOUBLE_EQ(overridden.frequency_mhz, 7.1);
    EXPECT_EQ(overridden, matching);
}

TEST(Solver, ZeroDesignAndWorkingFrequencyUseTheLegacyOneMetreWavelengthFallback)
{
    auto model = dipole();
    model.frequency_mhz = 0;
    model.wires = {{-0.25, 0, 0, 0.25, 0, 0, 0.001, 20}};
    const auto fallback = qmmana::calculate_antenna(model);
    model.frequency_mhz = 299.8;

    const auto explicit_frequency = qmmana::calculate_antenna(model);

    EXPECT_DOUBLE_EQ(fallback.frequency_mhz, 299.8);
    EXPECT_EQ(fallback, explicit_frequency);
}

TEST(Solver, ReportsPreparationSolvingAndCompletionToTheCallingObserver)
{
    std::vector<qmmana::CalculationStage> stages;
    std::vector<std::string> messages;
    qmmana::CalculationCallbacks callbacks;
    callbacks.progress = [&stages](qmmana::CalculationStage stage)
    {
        stages.push_back(stage);
    };

    callbacks.log = [&messages](std::string_view message)
    {
        messages.emplace_back(message);
    };

    const auto result = qmmana::calculate_antenna(dipole(), {}, callbacks);

    EXPECT_GT(result.accepted_power_w, 0);
    EXPECT_EQ(stages, (std::vector{
        qmmana::CalculationStage::preparing,
        qmmana::CalculationStage::solving,
        qmmana::CalculationStage::complete}));
    EXPECT_FALSE(messages.empty());
}

TEST(Solver, RejectsAReentrantCalculationFromAnObserverWithoutDeadlocking)
{
    std::optional<qmmana::SolverErrorCode> nested_error;
    qmmana::CalculationCallbacks callbacks;
    callbacks.progress = [&nested_error](qmmana::CalculationStage stage)
    {
        if (stage != qmmana::CalculationStage::preparing)
            return;

        try
        {
            static_cast<void>(qmmana::calculate_antenna(dipole()));
        }
        catch (const qmmana::SolverError& error)
        {
            nested_error = error.code();
        }
    };

    const auto result = qmmana::calculate_antenna(dipole(), {}, callbacks);

    ASSERT_TRUE(nested_error.has_value());
    EXPECT_EQ(*nested_error, qmmana::SolverErrorCode::reentrant_call);
    EXPECT_GT(result.accepted_power_w, 0);
}

TEST(Solver, PropagatesObserverExceptionsAndRestoresTheNextCalculation)
{
    const auto model = dipole();
    const auto first = qmmana::calculate_antenna(model);
    qmmana::CalculationCallbacks callbacks;
    callbacks.progress = [](qmmana::CalculationStage)
    {
        throw ObserverFailure{};
    };

    EXPECT_THROW(static_cast<void>(qmmana::calculate_antenna(model, {}, callbacks)), ObserverFailure);

    EXPECT_EQ(qmmana::calculate_antenna(model), first);
}

TEST(Solver, UsesTheValidatedPatternStepWhenAnObserverEditsTheParameters)
{
    const auto model = dipole();
    qmmana::CalculationParameters parameters;
    parameters.pattern_step_deg = 1;
    const auto expected = qmmana::calculate_antenna(model, parameters);
    qmmana::CalculationCallbacks callbacks;
    callbacks.progress = [&](qmmana::CalculationStage stage)
    {
        if (stage == qmmana::CalculationStage::solving)
            parameters.pattern_step_deg = 0;
    };

    const auto actual = qmmana::calculate_antenna(model, parameters, callbacks);

    EXPECT_EQ(parameters.pattern_step_deg, 0);
    EXPECT_EQ(actual, expected);
}

TEST(Solver, DoublingAllExcitationsDoublesCurrentsAndQuadruplesAcceptedPower)
{
    auto model = dipole();
    const auto original = qmmana::calculate_antenna(model);
    model.sources.front().voltage *= 2;

    const auto doubled = qmmana::calculate_antenna(model);

    expect_currents_close(doubled, original, 2);
    EXPECT_NEAR(doubled.accepted_power_w, 4 * original.accepted_power_w, 1.0e-8);
    expect_impedance_close(doubled, original);
    ASSERT_TRUE(doubled.swr.has_value());
    ASSERT_TRUE(original.swr.has_value());
    EXPECT_NEAR(*doubled.swr, *original.swr, 1.0e-4);
    expect_total_patterns_close(doubled, original);
}

TEST(Solver, NormalizesGainLikeBasicWhenOneSourceAbsorbsPower)
{
    // Switch 4-dir at 3.75 MHz in MMANA-GAL Basic 3.5.3.82.
    qmmana::AntennaModel model;
    model.frequency_mhz = 3.75;
    model.wires = {
        {-0.01, 1.225e-18, 15, -12, 12, 3, 0.0008, -1},
        {-0.01, 1.225e-18, 15, -12, -12, 3, 0.0008, -1},
        {0.01, -2.450e-18, 15, 12, -12, 3, 0.0008, -1},
        {0.01, -2.450e-18, 15, 12, 12, 3, 0.0008, -1}
    };
    model.sources = {{"w2b", 0, 0.31}, {"w4b", 115, 0.51}};
    model.environment.type = 2;
    model.environment.height_m = 15;
    model.environment.reference_resistance_ohm = 22;
    model.environment.back_azimuth_deg = 20;
    model.environment.back_elevation_deg = 20;
    model.environment.media = {{13, 0.005}};
    qmmana::CalculationParameters parameters;
    parameters.pattern_step_deg = 1;

    const auto result = qmmana::calculate_antenna(model, parameters);

    ASSERT_TRUE(result.gain_dbi.has_value());
    EXPECT_NEAR(*result.gain_dbi, 6.72537, 0.01);
    // Net power captured for these inputs in qMMANA.
    EXPECT_NEAR(result.accepted_power_w, 0.00101348, 1.0e-6);
}

TEST(Solver, MatchesBasicForAResonantHairpinMonopole)
{
    auto model = dipole();
    model.frequency_mhz = 28.5;
    model.segmentation = {800, 80, 1.1, 16};
    model.wires = {{0, 0, 0, 0, 0, 0.7, 0.005, -1},
                   {0, 0, 0.7, 0.03, 0, 0.7, 0.005, -1},
                   {0.03, 0, 0.7, 0.03, 0, 0.03, 0.005, -1},
                   {0, 0, 0, 0.03, 0, 0.03, 0.005, -1},
                   {0.03, 0, 0, 0.03, 0, 0.03, 0.005, -1}};
    model.sources = {{"w5c", 0, 1}};
    model.environment.type = 1;
    model.environment.wire_loss = 4;
    for (const auto& [position, capacitance] : std::array{std::pair{"w5c", 2.85}, std::pair{"w4c", 50.2}})
    {
        qmmana::Load load;
        load.position = position;
        load.a[0] = load.a[1] = 0;
        load.b[0] = capacitance;
        model.loads.push_back(load);
    }

    const auto result = qmmana::calculate_antenna(model);

    ASSERT_EQ(result.pulses.size(), 104U);
    ASSERT_TRUE(result.resistance_ohm.has_value());
    ASSERT_TRUE(result.reactance_ohm.has_value());
    // MMANA-GAL Basic 3.5.3.82, ANT/Short/Magnetic loops/hairpin monopol.maa.
    EXPECT_NEAR(*result.resistance_ohm, 39.28401184, 0.02);
    EXPECT_NEAR(*result.reactance_ohm, -231.81410217, 0.02);
}

TEST(SolverTasks, UsesAvailableLogicalProcessorsWhenThereIsEnoughWork)
{
    using qmmana::legacy::calculation_task_count;

    EXPECT_EQ(calculation_task_count(256, 24), 24U);
    EXPECT_EQ(calculation_task_count(256, 64), 64U);
    EXPECT_EQ(calculation_task_count(3, 64), 3U);
    EXPECT_EQ(calculation_task_count(0, 64), 1U);
    EXPECT_EQ(calculation_task_count(256, 0), 1U);
}

TEST(Solver, PreservesTheLoadedGroundedArraySolutionAcrossMatrixBlocks)
{
    auto model = dipole();
    model.wires = {{0, 0, 0, 0, 0, 5.1, 0.001, 128},
                   {3, 0, 0, 3, 0, 4.7, 0.001, 100}};
    model.sources = {{"w1b", 0, 1}};
    model.environment.type = 1;
    model.loads = {complex_load(2, 15)};
    model.loads.front().position = "w1b";

    const auto result = qmmana::calculate_antenna(model);

    // Sequential MININEC, with reflected contributions and a load at ground.
    ASSERT_EQ(result.pulses.size(), 228U);
    ASSERT_TRUE(result.resistance_ohm.has_value());
    ASSERT_TRUE(result.reactance_ohm.has_value());
    EXPECT_NEAR(*result.resistance_ohm, 30.065958, 0.01);
    EXPECT_NEAR(*result.reactance_ohm, -0.422263, 0.01);
    EXPECT_NEAR(result.pulses[128].amperes.real(), -0.006731012, 1.0e-6);
    EXPECT_NEAR(result.pulses[128].amperes.imag(), -0.010638450, 1.0e-6);
    EXPECT_EQ(qmmana::calculate_antenna(model), result);
}

TEST(Solver, PreservesImpedanceForExcitationBelowTheFloatRange)
{
    auto model = dipole();
    const auto nominal = qmmana::calculate_antenna(model);

    constexpr double voltage = 1e-55;
    model.sources.front().voltage = voltage;
    const auto weak = qmmana::calculate_antenna(model);

    expect_impedance_close(weak, nominal);
    EXPECT_NEAR(weak.accepted_power_w / (voltage * voltage), nominal.accepted_power_w, 1e-8);
}

TEST(Solver, NearFieldsAtFixedPowerDoNotScaleWithExcitationVoltage)
{
    auto model = dipole();
    qmmana::CalculationParameters parameters;
    parameters.near_field = {{{2, 3, 4}, 10, false}, {{2, 3, 4}, 10, true}};
    const auto original = qmmana::calculate_antenna(model, parameters);
    model.sources.front().voltage *= 2;

    const auto doubled_excitation = qmmana::calculate_antenna(model, parameters);

    ASSERT_EQ(original.near_field.size(), 2U);
    ASSERT_EQ(doubled_excitation.near_field.size(), original.near_field.size());

    for (std::size_t sample = 0; sample < original.near_field.size(); ++sample)
    {
        for (std::size_t component = 0; component < 3; ++component)
        {
            const auto wanted = original.near_field[sample][component];
            EXPECT_LE(
                std::abs(doubled_excitation.near_field[sample][component] - wanted),
                1.0e-8 + 1.0e-4 * std::abs(wanted));
        }
    }
}

TEST(Solver, FourTimesNearFieldPowerDoublesBothElectricAndMagneticFieldAmplitudes)
{
    qmmana::CalculationParameters parameters;
    parameters.near_field = {
        {{2, 3, 4}, 1, false}, {{2, 3, 4}, 4, false},
        {{2, 3, 4}, 1, true}, {{2, 3, 4}, 4, true}};

    const auto result = qmmana::calculate_antenna(dipole(), parameters);

    ASSERT_EQ(result.near_field.size(), 4U);

    for (const std::size_t first : {0U, 2U})
    {
        for (std::size_t component = 0; component < 3; ++component)
        {
            const auto wanted = 2.0 * result.near_field[first][component];
            EXPECT_LE(
                std::abs(result.near_field[first + 1][component] - wanted),
                1.0e-8 + 1.0e-4 * std::abs(wanted));
        }
    }
}

TEST(Solver, FarFieldSamplesPreserveDirectionOrderAndSumPolarizedPower)
{
    qmmana::CalculationParameters parameters;
    parameters.far_field = {{60, 0}, {60, 45}, {60, 180}};

    const auto result = qmmana::calculate_antenna(dipole(), parameters);

    ASSERT_EQ(result.far_field_dbi.size(), 3U);
    EXPECT_NEAR(result.far_field_dbi[0][2], result.far_field_dbi[2][2], 0.01);
    EXPECT_GT(result.far_field_dbi[0][2], result.far_field_dbi[1][2]);

    for (const auto& sample : result.far_field_dbi)
    {
        const double polarized_power = std::pow(10.0, sample[0] / 10) + std::pow(10.0, sample[1] / 10);
        EXPECT_NEAR(sample[2], 10 * std::log10(polarized_power), 1.0e-4);
    }
}

TEST(Solver, ReusesSolvedCurrentsForTheGridAndRejectsStaleSolutions)
{
    auto model = dipole();
    model.environment.type = 2;
    model.environment.height_m = 10;
    model.environment.media = {{13, 0.005, qmmana::missing_value, qmmana::missing_value}};
    qmmana::CalculationParameters cuts;
    cuts.retain_far_field_solution = true;
    const auto solved = qmmana::calculate_antenna(model, cuts);
    ASSERT_TRUE(solved.far_field_solution);

    qmmana::CalculationParameters grid;
    for (int azimuth = 0; azimuth < 360; azimuth += 5)
    {
        for (int zenith = 0; zenith <= 90; zenith += 5)
            grid.far_field.push_back({static_cast<double>(zenith), static_cast<double>(azimuth)});
    }

    const auto direct = qmmana::calculate_antenna(model, grid);
    grid.far_field_solution = solved.far_field_solution;
    const auto sampled = qmmana::calculate_antenna(model, grid);
    EXPECT_EQ(sampled.far_field_solution, solved.far_field_solution);
    EXPECT_EQ(sampled.far_field_dbi, direct.far_field_dbi);
    EXPECT_EQ(sampled.horizontal_pattern, solved.horizontal_pattern);
    EXPECT_EQ(sampled.vertical_pattern, solved.vertical_pattern);

    // Check an uneven subdivision against single-direction calls.
    for (const std::size_t i : {0U, 17U, 633U, 1367U})
    {
        auto single = grid;
        single.far_field = {grid.far_field[i]};
        const auto point = qmmana::calculate_antenna(model, single);
        ASSERT_EQ(point.far_field_dbi.size(), 1U);
        EXPECT_EQ(point.far_field_dbi.front(), direct.far_field_dbi.at(i));
    }

    grid.frequency_mhz = 14.3;
    auto fresh = grid;
    fresh.far_field_solution.reset();
    EXPECT_EQ(qmmana::calculate_antenna(model, grid), qmmana::calculate_antenna(model, fresh));

    grid.frequency_mhz = 0;
    fresh.frequency_mhz = 0;
    model.environment.height_m += 1;
    EXPECT_EQ(qmmana::calculate_antenna(model, grid), qmmana::calculate_antenna(model, fresh));
}

TEST(Solver, RetainsCurrentsFromASampledGridWithoutRetainingItsSamples)
{
    const auto model = dipole();
    qmmana::CalculationParameters first;
    first.retain_far_field_solution = true;
    first.far_field = {{90, 0}, {45, 90}};
    const auto solved = qmmana::calculate_antenna(model, first);
    ASSERT_TRUE(solved.far_field_solution);

    qmmana::CalculationParameters next;
    next.far_field = {{60, 180}, {20, 45}, {90, 0}};
    const auto direct = qmmana::calculate_antenna(model, next);
    next.far_field_solution = solved.far_field_solution;
    auto sampled = qmmana::calculate_antenna(model, next);

    EXPECT_EQ(sampled.far_field_solution, solved.far_field_solution);
    sampled.far_field_solution.reset();
    EXPECT_EQ(sampled, direct);

    // A changed frequency needs new currents, which can seed the next grid.
    next.frequency_mhz = 14.3;
    next.retain_far_field_solution = true;
    const auto changed = qmmana::calculate_antenna(model, next);
    ASSERT_TRUE(changed.far_field_solution);
    EXPECT_NE(changed.far_field_solution, solved.far_field_solution);
    EXPECT_DOUBLE_EQ(changed.frequency_mhz, next.frequency_mhz);
}

TEST(Solver, RetainsTheModelUsedToSolveWhenAnObserverChangesTheHeight)
{
    auto model = dipole();
    model.environment.type = 2;
    model.environment.height_m = 10;
    const auto original = model;
    qmmana::CalculationParameters cuts;
    cuts.retain_far_field_solution = true;
    qmmana::CalculationCallbacks callbacks;
    callbacks.progress = [&](qmmana::CalculationStage stage)
    {
        if (stage == qmmana::CalculationStage::solving)
            model.environment.height_m = 11;
    };

    const auto solved = qmmana::calculate_antenna(model, cuts, callbacks);
    ASSERT_TRUE(solved.far_field_solution);
    ASSERT_EQ(model.environment.height_m, 11);

    qmmana::CalculationParameters grid;
    grid.far_field = {{60, 45}};
    const auto expected = qmmana::calculate_antenna(model, grid);
    grid.far_field_solution = solved.far_field_solution;

    EXPECT_EQ(qmmana::calculate_antenna(original, grid).far_field_solution, solved.far_field_solution);
    EXPECT_EQ(qmmana::calculate_antenna(model, grid), expected);
}

TEST(Solver, KeepsTheSavedSolutionAndDirectionsAliveAcrossCallbacks)
{
    const auto model = dipole();
    qmmana::CalculationParameters cuts;
    cuts.retain_far_field_solution = true;
    qmmana::CalculationParameters grid;
    grid.far_field = {{60, 45}, {90, 0}};
    const auto expected = qmmana::calculate_antenna(model, grid);
    grid.far_field_solution = qmmana::calculate_antenna(model, cuts).far_field_solution;
    ASSERT_TRUE(grid.far_field_solution);
    const std::weak_ptr<const qmmana::FarFieldSolution> saved = grid.far_field_solution;
    qmmana::CalculationCallbacks callbacks;
    callbacks.progress = [&](qmmana::CalculationStage stage)
    {
        if (stage == qmmana::CalculationStage::preparing)
            grid.far_field.front() = {15, 60};

        if (stage == qmmana::CalculationStage::solving)
            grid.far_field_solution.reset();
    };

    const auto sampled = qmmana::calculate_antenna(model, grid, callbacks);

    EXPECT_FALSE(grid.far_field_solution);
    ASSERT_TRUE(sampled.far_field_solution);
    EXPECT_EQ(sampled.far_field_solution, saved.lock());
    EXPECT_EQ(sampled.far_field_dbi, expected.far_field_dbi);
}

TEST(SolverCancellation, StopsAtMatrixCheckpointsAndAllowsAnotherSolve)
{
    const auto model = dipole(240);
    const auto caller = std::this_thread::get_id();
    const auto expected = qmmana::calculate_antenna(model);

    for (const auto checkpoint : {"FILL MATRIX", "FACTOR MATRIX"})
    {
        SCOPED_TRACE(checkpoint);
        std::stop_source cancellation;
        qmmana::CalculationCallbacks callbacks;
        callbacks.stop_token = cancellation.get_token();
        callbacks.log = [&](std::string_view message)
        {
            EXPECT_EQ(std::this_thread::get_id(), caller);
            EXPECT_FALSE(cancellation.stop_requested());

            if (message.starts_with(checkpoint))
                cancellation.request_stop();
        };
        callbacks.progress = [&](qmmana::CalculationStage stage)
        {
            EXPECT_EQ(std::this_thread::get_id(), caller);
            EXPECT_NE(stage, qmmana::CalculationStage::complete);
        };

        try
        {
            static_cast<void>(qmmana::calculate_antenna(model, {}, callbacks));
            FAIL() << "Expected cancellation during matrix calculation";
        }
        catch (const qmmana::SolverError& error)
        {
            EXPECT_EQ(error.code(), qmmana::SolverErrorCode::cancelled);
        }

        EXPECT_TRUE(cancellation.stop_requested());
        EXPECT_EQ(qmmana::calculate_antenna(model), expected);
    }
}

TEST(SolverCancellation, StopsProcessingDirectionsDuringGridSampling)
{
    constexpr std::size_t directions = 2664;
    constexpr std::size_t cancel_after = 32;
    std::atomic_size_t visited{0};
    std::stop_source cancellation;

    try
    {
        qmmana::legacy::for_each_far_field_direction(directions, 19, cancellation.get_token(), [&](std::size_t)
        {
            if (++visited >= cancel_after)
                cancellation.request_stop();
        });
        FAIL() << "Cancelled grid completed successfully";
    }
    catch (const qmmana::SolverError& error)
    {
        EXPECT_EQ(error.code(), qmmana::SolverErrorCode::cancelled);
    }

    EXPECT_GE(visited.load(), cancel_after);
    EXPECT_LT(visited.load(), directions);
}

TEST(SolverCancellation, CancellingBeforeGridSamplingLeavesTheSavedSolutionUsable)
{
    const auto model = dipole();
    qmmana::CalculationParameters parameters;
    parameters.retain_far_field_solution = true;
    const auto solved = qmmana::calculate_antenna(model, parameters);
    ASSERT_TRUE(solved.far_field_solution);
    parameters.far_field = qmmana::make_far_field_grid({0, 5, 37}, {0, 5, 72});
    const auto expected = qmmana::calculate_antenna(model, parameters);
    parameters.far_field_solution = solved.far_field_solution;
    std::stop_source cancellation;
    qmmana::CalculationCallbacks callbacks;
    callbacks.stop_token = cancellation.get_token();
    callbacks.progress = [&](qmmana::CalculationStage stage)
    {
        if (stage == qmmana::CalculationStage::solving)
            cancellation.request_stop();
    };

    try
    {
        static_cast<void>(qmmana::calculate_antenna(model, parameters, callbacks));
        FAIL() << "Cancelled sampling returned a result";
    }
    catch (const qmmana::SolverError& error)
    {
        EXPECT_EQ(error.code(), qmmana::SolverErrorCode::cancelled);
    }

    const auto retry = qmmana::calculate_antenna(model, parameters);
    EXPECT_EQ(retry.far_field_solution, solved.far_field_solution);
    EXPECT_EQ(retry.far_field_dbi, expected.far_field_dbi);
}

TEST(Solver, NearFieldExportsPreserveLaterRealGroundFarFieldCalculations)
{
    auto model = dipole();
    model.environment.type = 2;
    model.environment.height_m = 10;
    model.environment.media = {{13, 0.005, qmmana::missing_value, qmmana::missing_value}};
    qmmana::CalculationParameters far_only;
    far_only.far_field = {{30, 0}, {60, 45}};
    const auto initial = qmmana::calculate_antenna(model, far_only);
    auto with_near = far_only;
    with_near.near_field = {
        {{2, 3, 12}, 1, false}, {{2, 3, 12}, 1, true}, {{2, 3, 12}, 1, false}};

    const auto exported = qmmana::calculate_antenna(model, with_near);
    const auto repeated = qmmana::calculate_antenna(model, far_only);

    ASSERT_EQ(exported.near_field.size(), 3U);
    EXPECT_EQ(exported.near_field.front(), exported.near_field.back());
    EXPECT_EQ(exported.far_field_dbi, initial.far_field_dbi);
    EXPECT_EQ(repeated, initial);
}

TEST(Solver, FreeSpaceTranslationPreservesImpedanceCurrentsAndPatternMagnitudes)
{
    auto model = dipole();
    const auto original = qmmana::calculate_antenna(model);

    for (auto& wire : model.wires)
    {
        wire.x1_m += 2; wire.x2_m += 2;
        wire.y1_m -= 3; wire.y2_m -= 3;
        wire.z1_m += 4; wire.z2_m += 4;
    }

    const auto translated = qmmana::calculate_antenna(model);

    expect_impedance_close(translated, original);
    expect_currents_close(translated, original);
    expect_total_patterns_close(translated, original);
}

TEST(Solver, QuarterTurnAboutZRotatesTheHorizontalTotalPattern)
{
    auto model = dipole();
    const auto original = qmmana::calculate_antenna(model);

    for (auto& wire : model.wires)
    {
        const double x1 = wire.x1_m;
        const double x2 = wire.x2_m;
        wire.x1_m = -wire.y1_m;
        wire.y1_m = x1;
        wire.x2_m = -wire.y2_m;
        wire.y2_m = x2;
    }

    const auto rotated = qmmana::calculate_antenna(model);

    expect_impedance_close(rotated, original);
    expect_currents_close(rotated, original);
    ASSERT_GT(original.pattern_step_deg, 0);
    ASSERT_EQ(90 % original.pattern_step_deg, 0);
    ASSERT_EQ(rotated.pattern_step_deg, original.pattern_step_deg);
    const auto count = static_cast<std::size_t>(360 / original.pattern_step_deg);
    const auto quarter_turn = static_cast<std::size_t>(90 / original.pattern_step_deg);
    const auto& before = original.horizontal_pattern[2];
    const auto& after = rotated.horizontal_pattern[2];
    ASSERT_GE(before.size(), count);
    ASSERT_GE(after.size(), count);
    std::size_t compared = 0;

    for (std::size_t index = 0; index < count; ++index)
    {
        const auto transformed_index = (index + quarter_turn) % count;

        if (std::max(before[index], after[transformed_index]) > -60.0F)
        {
            EXPECT_NEAR(before[index], after[transformed_index], 0.01) << index;
            ++compared;
        }
    }

    EXPECT_GT(compared, count / 2);
}

TEST(Solver, ScalingLengthsAndInverseFrequencyPreservesElectricalBehaviour)
{
    auto model = dipole();
    qmmana::CalculationParameters parameters;
    parameters.frequency_mhz = model.frequency_mhz;
    const auto original = qmmana::calculate_antenna(model, parameters);

    for (auto& wire : model.wires)
    {
        wire.x1_m *= 2; wire.x2_m *= 2;
        wire.y1_m *= 2; wire.y2_m *= 2;
        wire.z1_m *= 2; wire.z2_m *= 2;
        wire.radius_m *= 2;
    }

    model.frequency_mhz /= 2;
    parameters.frequency_mhz /= 2;

    const auto scaled = qmmana::calculate_antenna(model, parameters);

    expect_impedance_close(scaled, original);
    expect_currents_close(scaled, original);
    expect_total_patterns_close(scaled, original);
}

TEST(Solver, PerfectGroundMonopoleHasHalfTheImpedanceOfItsMirroredDipole)
{
    auto mirrored = dipole(40);
    mirrored.wires = {{0, 0, -5.1, 0, 0, 5.1, 0.001, 40}};
    const auto full = qmmana::calculate_antenna(mirrored);
    auto monopole = dipole(20);
    monopole.wires = {{0, 0, 0, 0, 0, 5.1, 0.001, 20}};
    monopole.sources = {{"w1b", 0, 1}};
    monopole.environment.type = 1;

    const auto half = qmmana::calculate_antenna(monopole);

    EXPECT_NEAR(2 * impedance(half).real(), impedance(full).real(), 0.2);
    EXPECT_NEAR(2 * impedance(half).imag(), impedance(full).imag(), 0.2);
    ASSERT_TRUE(half.gain_dbi.has_value());
    ASSERT_TRUE(full.gain_dbi.has_value());
    EXPECT_NEAR(*half.gain_dbi - *full.gain_dbi, 10 * std::log10(2.0), 0.1);
}

TEST(Solver, MatchesBasicForAGroundedWireWithOppositeHorizontalComponents)
{
    auto model = dipole();
    model.frequency_mhz = 1.17;
    model.segmentation = {200, 40, 2.0, 1};
    model.wires = {{0, 0, 0, 0.57, -0.57, 9.17, 0.05, -1}};
    model.sources.front().position = "w1b";
    model.environment.type = 1;

    const auto result = qmmana::calculate_antenna(model);

    ASSERT_EQ(result.pulses.size(), 6U);
    ASSERT_TRUE(result.resistance_ohm.has_value());
    ASSERT_TRUE(result.reactance_ohm.has_value());
    // MMANA-GAL Basic 3.5.3.82, one tilted leg of MW-Broadcasting.maa.
    EXPECT_NEAR(*result.resistance_ohm, 0.4596744478, 0.0001);
    EXPECT_NEAR(*result.reactance_ohm, -1094.1572265625, 0.01);
}

TEST(Solver, RealGroundMediaAffectTheFieldAndPreserveTheLegacyCurrentApproximation)
{
    auto model = dipole();
    model.environment.type = 1;
    model.environment.height_m = 10;
    const auto perfect_ground = qmmana::calculate_antenna(model);
    model.environment.type = 2;
    model.environment.media = {{13, 0.005, qmmana::missing_value, qmmana::missing_value}};

    const auto real_ground = qmmana::calculate_antenna(model);

    EXPECT_EQ(real_ground.resistance_ohm, perfect_ground.resistance_ohm);
    EXPECT_EQ(real_ground.reactance_ohm, perfect_ground.reactance_ohm);
    EXPECT_EQ(real_ground.pulses, perfect_ground.pulses);
    ASSERT_TRUE(real_ground.gain_dbi.has_value());
    ASSERT_TRUE(perfect_ground.gain_dbi.has_value());
    EXPECT_GT(std::abs(*real_ground.gain_dbi - *perfect_ground.gain_dbi), 0.01);
}

TEST(Solver, TwentyFortyAndEightySegmentsStayWithinAStableImpedanceAndGainBand)
{
    std::array<qmmana::CalculationResult, 3> results;
    constexpr std::array segment_counts{20, 40, 80};

    for (std::size_t index = 0; index < segment_counts.size(); ++index)
    {
        results[index] = qmmana::calculate_antenna(dipole(segment_counts[index]));
        EXPECT_EQ(results[index].pulses.size(), static_cast<std::size_t>(segment_counts[index] - 1));
        ASSERT_TRUE(results[index].resistance_ohm.has_value());
        ASSERT_TRUE(results[index].gain_dbi.has_value());
        EXPECT_GT(*results[index].resistance_ohm, 0);
    }

    // A08 is a stability check, not a proof of accuracy or monotonic convergence.
    // Segment/radius remains above 100 even at the finest discretisation.
    for (std::size_t index = 1; index < results.size(); ++index)
    {
        EXPECT_LT(std::abs(impedance(results[index]) - impedance(results[index - 1])), 10.0);
        EXPECT_NEAR(*results[index].gain_dbi, *results[index - 1].gain_dbi, 0.15);
    }
}

TEST_P(PublishedMininecDipole, MatchesLewallenTableOneOverPerfectGround)
{
    // Roy Lewallen, QST February 1991, pp.18-22, Table 1:
    // https://www.arrl.org/files/file/Technology/tis/info/pdf/9102018.pdf
    // Length=.5 lambda, radius=.001 lambda, height=.5 lambda, PEC ground.
    // 299.792458 MHz makes lambda=1 m.
    const auto& sample = GetParam();
    auto model = dipole(sample.segments);
    model.frequency_mhz = 299.792458;
    model.wires = {{-0.25, 0, 0.5, 0.25, 0, 0.5, 0.001, sample.segments}};
    model.environment.type = 1;
    model.environment.height_m = 0;

    const auto result = qmmana::calculate_antenna(model);

    // Published values have 3 decimals. 0.1 ohm also allows the documented
    // float/Basic-versus-double implementation differences (not new geometry).
    EXPECT_NEAR(impedance(result).real(), sample.resistance_ohm, 0.1);
    EXPECT_NEAR(impedance(result).imag(), sample.reactance_ohm, 0.1);
}

INSTANTIATE_TEST_SUITE_P(
    PublishedExternalEvidence,
    PublishedMininecDipole,
    testing::Values(
        PublishedDipoleCase{10, 74.073, 20.292},
        PublishedDipoleCase{20, 75.870, 21.877},
        PublishedDipoleCase{40, 76.972, 24.053}));

} // namespace
