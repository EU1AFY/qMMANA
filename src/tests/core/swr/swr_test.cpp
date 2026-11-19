#include "resistive_swr.h"

#include <qmmana/core/swr.h>

#include <gtest/gtest.h>

namespace
{

TEST_P(ResistiveSwr, MatchesKnownResistanceRatio)
{
    const auto& sample = GetParam();

    EXPECT_NEAR(
        qmmana::calculate_swr(sample.resistance, 0.0),
        sample.expected_ratio,
        1.0e-12);
}

INSTANTIATE_TEST_SUITE_P(
    FiftyOhmReference,
    ResistiveSwr,
    testing::Values(
        ResistiveCase{50.0, 1.0},
        ResistiveCase{100.0, 2.0},
        ResistiveCase{25.0, 2.0}));

TEST(Swr, MatchesComplexReferenceWhenLoadHasTheSameImpedance)
{
    EXPECT_DOUBLE_EQ(qmmana::calculate_swr(75.0, -30.0, 75.0, -30.0), 1.0);
}

TEST(Swr, CalculatesReactiveMismatchFromKnownReflectionMagnitude)
{
    // For Z=50+j50 and Z0=50, |Gamma|=1/sqrt(5), so SWR=(3+sqrt(5))/2.
    EXPECT_NEAR(qmmana::calculate_swr(50.0, 50.0), 2.618033988749895, 1.0e-12);
}

TEST(Swr, PreservesRatioWhenBothReactancesReceiveTheSameOffset)
{
    const double original = qmmana::calculate_swr(75.0, 25.0, 50.0, -5.0);

    EXPECT_NEAR(qmmana::calculate_swr(75.0, 125.0, 50.0, 95.0), original, 1.0e-12);
}

TEST(Swr, PreservesRatioWhenAllImpedancesAreScaledTogether)
{
    const double original = qmmana::calculate_swr(75.0, 25.0, 50.0, -5.0);

    EXPECT_NEAR(qmmana::calculate_swr(600.0, 200.0, 400.0, -40.0), original, 1.0e-12);
}

TEST(Swr, PreservesMissingDataInEitherLoadComponent)
{
    EXPECT_EQ(qmmana::calculate_swr(qmmana::missing_value, 10.0), 1.0e-99);
    EXPECT_EQ(qmmana::calculate_swr(50.0, qmmana::missing_value), 1.0e-99);
}

TEST(Swr, UsesLegacyLimitForShortCircuit)
{
    EXPECT_EQ(qmmana::calculate_swr(0.0, 0.0), 99999.9);
}

} // namespace
