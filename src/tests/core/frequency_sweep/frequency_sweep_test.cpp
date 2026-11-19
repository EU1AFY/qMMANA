#include <qmmana/core/frequency_sweep.h>
#include <qmmana/core/swr.h>

#include <gtest/gtest.h>

#include <cstddef>
#include <limits>
#include <stop_token>
#include <vector>

namespace
{

qmmana::AntennaModel dipole()
{
    qmmana::AntennaModel model;
    model.frequency_mhz = 14.15;
    model.wires = {{0, -5.1, 0, 0, 5.1, 0, 0.001, 20}};
    model.sources = {{"w1c", 0, 1}};
    model.automatic_source_voltage = false;
    model.environment.height_m = 0;
    return model;
}

TEST(FrequencySweep, RoundsPointsToOneKilohertzAndStopsBeforeAnUnalignedEnd)
{
    const auto model = dipole();
    const auto points = qmmana::calculate_frequency_sweep(model, {13.9504, 14.155, 0.1});

    ASSERT_EQ(points.size(), 3U);
    EXPECT_DOUBLE_EQ(points[0].frequency_mhz, 13.95);
    EXPECT_DOUBLE_EQ(points[1].frequency_mhz, 14.05);
    EXPECT_DOUBLE_EQ(points[2].frequency_mhz, 14.15);
    ASSERT_TRUE(points[2].resistance_ohm.has_value());
    ASSERT_TRUE(points[2].reactance_ohm.has_value());
    // D01 from the MMANA-GAL Basic 3.5.3.82 frequency sweep.
    EXPECT_NEAR(*points[2].resistance_ohm, 69.54, 0.01);
    EXPECT_NEAR(*points[2].reactance_ohm, -15.07, 0.01);
    ASSERT_TRUE(points[2].swr.has_value());
    EXPECT_DOUBLE_EQ(*points[2].swr,
        qmmana::calculate_swr(*points[2].resistance_ohm, *points[2].reactance_ohm));
    EXPECT_DOUBLE_EQ(model.frequency_mhz, 14.15);
}

TEST(FrequencySweep, ReusesAMatchingPointAndKeepsUnmatchedImpedance)
{
    const auto model = dipole();
    qmmana::CalculationCallbacks callbacks;
    std::size_t measurements = 0;
    callbacks.progress = [&](qmmana::CalculationStage stage)
    {
        if (stage == qmmana::CalculationStage::complete)
            ++measurements;
    };

    const auto points = qmmana::calculate_frequency_sweep(model, {14.05, 14.15, 0.1, 14.15}, {}, callbacks);

    ASSERT_EQ(points.size(), 2U);
    EXPECT_EQ(measurements, points.size());
    ASSERT_TRUE(points.back().swr.has_value());
    ASSERT_TRUE(points.back().resistance_ohm.has_value());
    EXPECT_NEAR(*points.back().swr, 1.0, 1.0e-8);
    EXPECT_NEAR(*points.back().resistance_ohm, 69.54, 0.01);
}

TEST(FrequencySweep, FitsReactanceFromTheTwoMeasuredPointsClosestToResonance)
{
    const std::vector<qmmana::FrequencySweepPoint> measurements{
        {.frequency_mhz = 1.0, .resistance_ohm = 15.0F, .reactance_ohm = 100.0F},
        {.frequency_mhz = 2.0, .resistance_ohm = 20.0F, .reactance_ohm = -1.0F,
            .swr = 2.5, .gain_dbi = 2.0F, .front_to_back_db = 6.0F},
        {.frequency_mhz = 2.5, .swr = 5.0, .estimated = true},
        {.frequency_mhz = 3.0, .resistance_ohm = 40.0F, .reactance_ohm = 4.0F,
            .swr = 1.25, .gain_dbi = 4.0F, .front_to_back_db = 10.0F}
    };

    const auto points = qmmana::estimate_frequency_sweep(measurements);

    ASSERT_EQ(points.size(), 4U);
    EXPECT_EQ(points[0], measurements[0]);
    EXPECT_EQ(points[1], measurements[1]);
    EXPECT_EQ(points[3], measurements[3]);
    const auto& estimated = points[2];
    EXPECT_TRUE(estimated.estimated);
    EXPECT_FALSE(estimated.swr.has_value());
    EXPECT_EQ(estimated.resistance_ohm, 30.0F);
    ASSERT_TRUE(estimated.reactance_ohm.has_value());
    // The two near-resonance impedances follow X = 2.8*f - 13.2/f.
    EXPECT_NEAR(*estimated.reactance_ohm, 1.72, 1.0e-6);
    EXPECT_EQ(estimated.gain_dbi, 3.0F);
    EXPECT_EQ(estimated.front_to_back_db, 8.0F);
}

TEST(FrequencySweep, HandlesAPurelyInductiveFitAndClampsExtrapolatedResistance)
{
    const auto points = qmmana::estimate_frequency_sweep({
        {.frequency_mhz = 1.0, .estimated = true},
        {.frequency_mhz = 2.0, .resistance_ohm = 1.0F, .reactance_ohm = 4.0F},
        {.frequency_mhz = 3.0, .resistance_ohm = 3.0F, .reactance_ohm = 6.0F, .gain_dbi = 3.0F}
    });

    ASSERT_EQ(points.size(), 3U);
    EXPECT_EQ(points.front().resistance_ohm, 1.0e-30F);
    EXPECT_EQ(points.front().reactance_ohm, 2.0F);
    EXPECT_FALSE(points.front().gain_dbi.has_value());
}

TEST(FrequencySweep, RejectsAnEstimateWithoutTwoMeasuredImpedances)
{
    const std::vector<qmmana::FrequencySweepPoint> measurements{
        {.frequency_mhz = 1.0, .resistance_ohm = 50.0F, .reactance_ohm = -10.0F},
        {.frequency_mhz = 2.0, .estimated = true}
    };

    EXPECT_THROW(static_cast<void>(qmmana::estimate_frequency_sweep(measurements)), qmmana::SolverError);
}

TEST(FrequencySweep, RejectsEstimatedImpedanceOutsideTheResultRange)
{
    const std::vector<qmmana::FrequencySweepPoint> measurements{
        {.frequency_mhz = 1.0, .estimated = true},
        {.frequency_mhz = 10.0, .resistance_ohm = std::numeric_limits<float>::max(), .reactance_ohm = 0.0F},
        {.frequency_mhz = 11.0, .resistance_ohm = 50.0F, .reactance_ohm = 0.0F}
    };

    EXPECT_THROW(static_cast<void>(qmmana::estimate_frequency_sweep(measurements)), qmmana::SolverError);
}

TEST(FrequencySweep, EstimatesInteriorPointsAndKeepsTheMeasuredMatchingPoint)
{
    qmmana::CalculationCallbacks callbacks;
    std::size_t measurements = 0;
    callbacks.progress = [&](qmmana::CalculationStage stage)
    {
        if (stage == qmmana::CalculationStage::complete)
            ++measurements;
    };

    const auto points = qmmana::calculate_frequency_sweep(dipole(),
        {.start_mhz = 13.95, .stop_mhz = 14.35, .step_mhz = 0.1,
            .matching_frequency_mhz = 14.15, .approximate = true}, {}, callbacks);

    ASSERT_EQ(points.size(), 5U);
    EXPECT_EQ(measurements, 3U);
    EXPECT_FALSE(points[0].estimated);
    EXPECT_TRUE(points[1].estimated);
    EXPECT_FALSE(points[2].estimated);
    EXPECT_TRUE(points[3].estimated);
    EXPECT_FALSE(points[4].estimated);
    ASSERT_TRUE(points[2].swr.has_value());
    EXPECT_NEAR(*points[2].swr, 1.0, 1.0e-8);
    EXPECT_TRUE(points[3].swr.has_value());
}

TEST(FrequencySweep, RejectsOverlargeGridBeforeStartingAnyMeasurement)
{
    qmmana::CalculationCallbacks callbacks;
    callbacks.progress = [](qmmana::CalculationStage)
    {
        ADD_FAILURE() << "An invalid sweep began a measurement";
    };

    try
    {
        static_cast<void>(qmmana::calculate_frequency_sweep(dipole(), {10.0, 15.0, 0.001}, {}, callbacks));
        FAIL() << "Expected an invalid-parameter error";
    }
    catch (const qmmana::SolverError& error)
    {
        EXPECT_EQ(error.code(), qmmana::SolverErrorCode::invalid_parameters);
    }
}

TEST(FrequencySweep, CancelsWithoutStartingTheNextFrequency)
{
    std::stop_source cancellation;
    qmmana::CalculationCallbacks callbacks;
    callbacks.stop_token = cancellation.get_token();
    std::size_t started = 0;
    callbacks.progress = [&](qmmana::CalculationStage stage)
    {
        if (stage == qmmana::CalculationStage::preparing)
            ++started;
        if (stage == qmmana::CalculationStage::complete)
            cancellation.request_stop();
    };

    try
    {
        static_cast<void>(qmmana::calculate_frequency_sweep(dipole(), {14.05, 14.15, 0.1}, {}, callbacks));
        FAIL() << "Expected cancellation";
    }
    catch (const qmmana::SolverError& error)
    {
        EXPECT_EQ(error.code(), qmmana::SolverErrorCode::cancelled);
    }

    EXPECT_EQ(started, 1U);
}

} // namespace
