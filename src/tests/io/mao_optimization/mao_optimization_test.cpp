#include <qmmana/io/mao_optimization.h>

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <tuple>

namespace
{

qmmana::MaoDocument dipole_sheet()
{
    qmmana::MaoDocument document;
    auto& model = document.antenna.model;
    model.name = "Optimization dipole";
    model.frequency_mhz = 14.15;
    model.wires = {{0, -5.1, 0, 0, 5.1, 0, 0.001, 20}};
    model.sources = {{"w1c", 0, 1}};
    model.automatic_source_voltage = false;
    model.environment.height_m = 0;
    document.antenna.working_frequency_mhz = 14.125;
    document.variables.push_back({.type = qmmana::MaoVariableType::frequency,
        .step = 0.125, .maximum = 14.25, .minimum = 14.125});
    document.targets.gain_weight = 0.0;
    document.targets.front_to_back_weight = 0.0;
    document.targets.reactance_weight = 50.0;
    document.two_degree_pattern = false;
    return document;
}

TEST(MaoOptimization, ReducesReactanceAndSerializesTheBestModelWithItsHistory)
{
    const auto input = dipole_sheet();
    const auto result = qmmana::optimize_mao(input);

    EXPECT_DOUBLE_EQ(input.antenna.working_frequency_mhz, 14.125);
    EXPECT_TRUE(input.history.empty());
    EXPECT_EQ(result.evaluations, 2U);
    EXPECT_FALSE(result.limit_reached);
    EXPECT_DOUBLE_EQ(result.document.antenna.working_frequency_mhz, 14.25);
    EXPECT_DOUBLE_EQ(result.document.antenna.model.frequency_mhz, 14.15);
    EXPECT_DOUBLE_EQ(result.document.variables.front().current_value, 14.25);
    ASSERT_TRUE(result.original_antenna.has_value());
    EXPECT_EQ(*result.original_antenna, input.antenna);
    // D01 at 14.25 MHz in the captured MMANA-GAL Basic sweep.
    ASSERT_TRUE(result.calculation.reactance_ohm.has_value());
    EXPECT_NEAR(*result.calculation.reactance_ohm, -4.73, 0.01);
    ASSERT_EQ(result.document.history.size(), 2U);
    EXPECT_GT(result.document.history.back().score, result.document.history.front().score);
    EXPECT_DOUBLE_EQ(result.document.targets.best_score, result.document.history.back().score);
    const auto saved = qmmana::parse_mao(qmmana::serialize_mao(result.document), input.antenna.model.environment);
    EXPECT_EQ(saved, result.document);
}

TEST(MaoOptimization, AppliesNegativeLinksAndMovesConnectedWireEnds)
{
    auto input = dipole_sheet();
    auto& wires = input.antenna.model.wires;
    wires.front().y2_m = 4.9;
    wires.push_back({0, 4.9, 0, 0, 6, 0, 0.001, 4});
    input.variables = {
        {.type = qmmana::MaoVariableType::wire, .subposition = 0, .step = 0.05, .maximum = -5.0, .minimum = -5.2},
        {.type = qmmana::MaoVariableType::wire, .link = -2, .subposition = 2}
    };

    const auto result = qmmana::optimize_mao(input, {}, 1);

    EXPECT_DOUBLE_EQ(input.antenna.model.wires[1].y1_m, 4.9);
    EXPECT_DOUBLE_EQ(result.document.variables[1].current_value, 5.1);
    EXPECT_DOUBLE_EQ(result.document.antenna.model.wires[0].y2_m, 5.1);
    EXPECT_DOUBLE_EQ(result.document.antenna.model.wires[1].y1_m, 5.1);
}

TEST(MaoOptimization, ScoresEveryConfiguredBand)
{
    auto input = dipole_sheet();
    for (const double frequency : {14.05, 14.15, 14.25})
    {
        qmmana::MaoBand band;
        band.frequency_mhz = frequency;
        band.sources.front() = input.antenna.model.sources.front();
        input.targets.bands.push_back(band);
    }

    input.variables.front().minimum = 14.0;
    const auto result = qmmana::optimize_mao(input, {}, 1);

    EXPECT_DOUBLE_EQ(result.calculation.frequency_mhz, 14.05);
    EXPECT_EQ(result.evaluations, 1U);
    // Absolute reactances from the Basic D01 sweep. Secondary bands have one-third weight.
    EXPECT_NEAR(result.document.targets.best_score, -25.4 - (15.07 + 4.73) / 3.0, 0.02);
}

TEST(MaoOptimization, SkipsAProbeThatCollapsesTheWire)
{
    auto input = dipole_sheet();
    input.variables = {
        {.type = qmmana::MaoVariableType::wire, .subposition = 0, .step = 5.1, .maximum = 0.0, .minimum = -5.1},
        {.type = qmmana::MaoVariableType::wire, .link = -2, .subposition = 2}
    };

    const auto result = qmmana::optimize_mao(input);

    EXPECT_EQ(result.evaluations, 1U);
    EXPECT_EQ(result.document.antenna, input.antenna);
}

TEST(MaoOptimization, RejectsCyclicLinksBeforeStartingMininec)
{
    auto input = dipole_sheet();
    input.variables.front().link = 0;
    qmmana::CalculationCallbacks callbacks;
    callbacks.progress = [](auto) { ADD_FAILURE() << "Unexpected solver call"; };

    try
    {
        static_cast<void>(qmmana::optimize_mao(input, callbacks));
        FAIL() << "Expected invalid links";
    }
    catch (const qmmana::SolverError& error)
    {
        EXPECT_EQ(error.code(), qmmana::SolverErrorCode::invalid_parameters);
    }
}

TEST(MaoOptimization, SweepsThePrimaryBandWithoutRankingTheCandidates)
{
    auto input = dipole_sheet();
    input.targets.tradeoff_enabled = false;
    input.targets.reactance_weight = 0.0;
    input.variables.front().minimum = 13.875;
    input.variables.front().maximum = 14.375;

    for (const double frequency : {14.125, 14.5})
    {
        qmmana::MaoBand band;
        band.frequency_mhz = frequency;
        band.sources.front() = input.antenna.model.sources.front();
        input.targets.bands.push_back(band);
    }

    std::size_t solves = 0;
    qmmana::CalculationCallbacks callbacks;
    callbacks.progress = [&](qmmana::CalculationStage stage)
    {
        if (stage == qmmana::CalculationStage::solving)
            ++solves;
    };
    const auto result = qmmana::optimize_mao(input, callbacks);

    const std::array frequencies{14.125, 14.25, 14.375, 14.0, 13.875};
    ASSERT_EQ(result.document.history.size(), frequencies.size());

    for (std::size_t i = 0; i < frequencies.size(); ++i)
    {
        EXPECT_DOUBLE_EQ(result.document.history[i].variable_values[0], frequencies[i]);
        EXPECT_DOUBLE_EQ(result.document.history[i].score, -0.1);
    }

    EXPECT_EQ(result.evaluations, frequencies.size());
    EXPECT_EQ(solves, frequencies.size());
    EXPECT_DOUBLE_EQ(result.calculation.frequency_mhz, frequencies.front());
    EXPECT_EQ(result.document.targets.bands, input.targets.bands);
}

TEST(MaoOptimization, ScoresTheLegacyCapacitiveAndHairpinMatchingCriteria)
{
    auto input = dipole_sheet();
    input.antenna.working_frequency_mhz = 14.15;
    input.targets.reactance_weight = 0.0;
    input.targets.matching_weight = 50.0;

    // Basic D01 at 14.15 MHz gives R = 69.54 ohm and X = -15.07 ohm.
    using qmmana::MaoMatching;
    const std::array cases{
        std::tuple{MaoMatching::capacitive, 100.0, 61.0938},
        std::tuple{MaoMatching::hairpin, 100.0, 30.9538},
        std::tuple{MaoMatching::capacitive, 50.0, 133.7682},
        std::tuple{MaoMatching::hairpin, 50.0, 133.7682}
    };

    for (const auto& [mode, reference, expected_error] : cases)
    {
        SCOPED_TRACE(reference);
        SCOPED_TRACE(static_cast<int>(mode));
        input.antenna.model.environment.reference_resistance_ohm = reference;
        input.targets.matching = mode;
        const auto result = qmmana::optimize_mao(input, {}, 1);

        EXPECT_NEAR(result.document.targets.matching_value, expected_error, 0.03);
        EXPECT_NEAR(result.document.targets.best_score, -expected_error, 0.03);
    }
}

TEST(MaoOptimization, UsesTheSelectedPulseCurrentWithTheRequestedSign)
{
    auto input = dipole_sheet();
    input.targets.reactance_weight = 0.0;
    input.targets.current_weight = 2.0;
    input.targets.current_position = "w1c";
    const auto maximum = qmmana::optimize_mao(input, {}, 1);

    input.targets.current_position = "10";
    input.targets.minimize_current = true;
    const auto minimum = qmmana::optimize_mao(input, {}, 1);

    ASSERT_EQ(maximum.calculation.signed_current_magnitudes.size(), 19U);
    const double center_current = std::abs(maximum.calculation.signed_current_magnitudes[9]);
    ASSERT_GT(center_current, 0.0);
    EXPECT_DOUBLE_EQ(maximum.document.targets.current_amperes, center_current);
    EXPECT_DOUBLE_EQ(minimum.document.targets.current_amperes, center_current);
    EXPECT_DOUBLE_EQ(maximum.document.targets.best_score, center_current * 200.0);
    EXPECT_DOUBLE_EQ(minimum.document.targets.best_score, -center_current * 200.0);
}

TEST(MaoOptimization, KeepsSecondaryBandFeedsWhenSavingTheOptimizedPrimaryFeed)
{
    auto input = dipole_sheet();
    input.variables = {{.type = qmmana::MaoVariableType::feed, .subposition = 1,
        .step = 0.5, .maximum = 1.0, .minimum = 0.5}};
    input.targets.reactance_weight = 0.0;
    input.targets.current_weight = 1.0;
    input.targets.minimize_current = true;
    input.targets.current_position = "w1c";
    qmmana::MaoBand primary;
    primary.frequency_mhz = 14.125;
    primary.sources.front() = {"w1c", 0, 1};
    qmmana::MaoBand secondary;
    secondary.frequency_mhz = 14.25;
    secondary.sources.front() = {"w1c", 0, 2};
    input.targets.bands = {primary, secondary};

    const auto result = qmmana::optimize_mao(input);
    const auto saved = qmmana::parse_mao(qmmana::serialize_mao(result.document), input.antenna.model.environment);

    ASSERT_EQ(saved.targets.bands.size(), 2U);
    ASSERT_EQ(saved.antenna.model.sources.size(), 1U);
    EXPECT_DOUBLE_EQ(saved.antenna.model.sources.front().voltage, 0.5);
    EXPECT_EQ(saved.targets.bands.front().sources.front(), saved.antenna.model.sources.front());
    EXPECT_EQ(saved.targets.bands.back(), secondary);
}

TEST(MaoOptimization, RejectsCurrentPulsePastThePreparedGeometry)
{
    auto input = dipole_sheet();
    input.targets.current_weight = 1.0;
    input.targets.current_position = "40";

    try
    {
        static_cast<void>(qmmana::optimize_mao(input, {}, 1));
        FAIL() << "Expected a current pulse outside prepared geometry to fail";
    }
    catch (const qmmana::SolverError& error)
    {
        EXPECT_EQ(error.code(), qmmana::SolverErrorCode::preparation_failed);
    }
}

TEST(MaoOptimization, ReconstructsAnArchivedTrialFromItsRecordedValuesAndEmbeddedFeed)
{
    auto sheet = dipole_sheet();
    sheet.antenna.working_frequency_mhz = 14.375;
    sheet.antenna.model.sources.front().phase_deg = 12.0;
    sheet.variables.front().step = 0.0;
    sheet.variables.front().minimum = 14.25;
    sheet.history.emplace_back().variable_values[0] = 14.125;
    qmmana::MaoBand primary;
    primary.frequency_mhz = 14.5;
    primary.sources.front() = {"w1c", 45.0, 2.0};
    sheet.targets.bands.push_back(primary);
    const auto archived = qmmana::parse_mao(qmmana::serialize_mao(sheet), sheet.antenna.model.environment);

    const auto trial = qmmana::reconstruct_mao_trial(archived, 0);

    EXPECT_DOUBLE_EQ(trial.working_frequency_mhz, 14.125);
    EXPECT_EQ(trial.model, archived.antenna.model);
    EXPECT_DOUBLE_EQ(archived.antenna.working_frequency_mhz, 14.375);
}

TEST(MaoOptimization, ReplaysLiveElementSpacingUsingTheOriginalReferenceAndPrimaryBand)
{
    auto sheet = dipole_sheet();
    const auto original = sheet.antenna;
    sheet.antenna.model.wires.front().x1_m = -1.0;
    sheet.antenna.model.wires.front().x2_m = -1.0;
    sheet.variables = {{.type = qmmana::MaoVariableType::element}};
    sheet.history.emplace_back().variable_values[0] = 0.5;
    qmmana::MaoBand primary;
    primary.frequency_mhz = 14.25;
    primary.sources.front() = {"w1c", 45.0, 2.0};
    sheet.targets.bands.push_back(primary);

    const auto trial = qmmana::reconstruct_mao_trial(sheet, 0, &original);

    EXPECT_DOUBLE_EQ(trial.model.wires.front().x1_m, -0.5);
    EXPECT_DOUBLE_EQ(trial.model.wires.front().x2_m, -0.5);
    EXPECT_DOUBLE_EQ(trial.working_frequency_mhz, 14.25);
    ASSERT_EQ(trial.model.sources.size(), 1U);
    EXPECT_EQ(trial.model.sources.front(), primary.sources.front());
}

TEST(MaoOptimization, RejectsAnInvalidTrialIndexOrRecordedValue)
{
    auto sheet = dipole_sheet();
    sheet.history.emplace_back().variable_values[0] = -1.0;
    const auto before = sheet;

    EXPECT_THROW(static_cast<void>(qmmana::reconstruct_mao_trial(sheet, 1)), qmmana::SolverError);
    EXPECT_THROW(static_cast<void>(qmmana::reconstruct_mao_trial(sheet, 0)), qmmana::SolverError);
    EXPECT_EQ(sheet, before);
}

} // namespace
