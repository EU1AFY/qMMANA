#include <qmmana/core/impedance_matching.h>
#include <qmmana/core/swr.h>

#include <gtest/gtest.h>

#include <initializer_list>
#include <limits>
#include <stdexcept>

namespace
{

TEST(ImpedanceMatching, MatchesReactiveLoadsAboveAndBelowTheReferenceResistance)
{
    for (const double resistance : {25.0, 100.0})
    {
        SCOPED_TRACE(resistance);
        for (const double reactance : {-15.0, 15.0})
        {
            SCOPED_TRACE(reactance);
            const qmmana::LNetworkMatch match(10.0, resistance, reactance, 50.0);
            const auto impedance = match.impedance_at(10.0, resistance, reactance);

            EXPECT_NEAR(impedance.real(), 50.0, 1.0e-12);
            EXPECT_NEAR(impedance.imag(), 0.0, 1.0e-12);
            EXPECT_NEAR(match.swr_at(10.0, resistance, reactance), 1.0, 1.0e-12);
        }
    }
}

TEST(ImpedanceMatching, AppliesFrequencyScalingInLegacyCircuitOrder)
{
    const qmmana::LNetworkMatch low(10.0, 25.0, 0.0, 50.0);
    const qmmana::LNetworkMatch high(10.0, 100.0, 0.0, 50.0);

    // At twice the design frequency, the low-resistance circuit has a
    // series -j12.5 ohm and a shunt +j125 ohm. The high-resistance circuit
    // has a shunt -j50 ohm and a series +j80 ohm.
    const auto low_impedance = low.impedance_at(20.0, 25.0, 0.0);
    const auto high_impedance = high.impedance_at(20.0, 100.0, 0.0);
    EXPECT_NEAR(low_impedance.real(), 500.0 / 17.0, 1.0e-12);
    EXPECT_NEAR(low_impedance.imag(), -125.0 / 17.0, 1.0e-12);
    EXPECT_NEAR(high_impedance.real(), 20.0, 1.0e-12);
    EXPECT_NEAR(high_impedance.imag(), 40.0, 1.0e-12);
}

TEST(ImpedanceMatching, OpensTheShuntBranchAtEqualDesignAndReferenceResistance)
{
    const qmmana::LNetworkMatch match(10.0, 50.0, -10.0, 50.0);
    const auto impedance = match.impedance_at(10.0, 25.0, 5.0);

    EXPECT_DOUBLE_EQ(impedance.real(), 25.0);
    EXPECT_DOUBLE_EQ(impedance.imag(), 15.0);
}

TEST(ImpedanceMatching, ReportsTheSwrLimitForALosslessReactiveLoad)
{
    const qmmana::LNetworkMatch match(10.0, 25.0, 0.0, 50.0);

    // The evaluation load resonates with the matching elements and causes
    // an open circuit at the source side.
    EXPECT_DOUBLE_EQ(match.swr_at(10.0, 0.0, -25.0), qmmana::swr_limit);
}

TEST(ImpedanceMatching, RejectsInvalidDesignAndEvaluationInputs)
{
    EXPECT_THROW((qmmana::LNetworkMatch{0.0, 25.0, 0.0, 50.0}), std::invalid_argument);
    EXPECT_THROW((qmmana::LNetworkMatch{10.0, 0.0, 0.0, 50.0}), std::invalid_argument);
    EXPECT_THROW((qmmana::LNetworkMatch{10.0, 25.0, 0.0, -50.0}), std::invalid_argument);

    const qmmana::LNetworkMatch match(10.0, 25.0, 0.0, 50.0);
    EXPECT_THROW(static_cast<void>(match.swr_at(10.0, -1.0, 0.0)), std::invalid_argument);
    EXPECT_THROW(static_cast<void>(match.impedance_at(10.0, 25.0, std::numeric_limits<double>::quiet_NaN())),
                 std::invalid_argument);
}

TEST(ImpedanceMatching, ReportsArithmeticOverflowSeparatelyFromInvalidInput)
{
    const double extreme = std::numeric_limits<double>::max();
    EXPECT_THROW((qmmana::LNetworkMatch{10.0, extreme, extreme, 50.0}), std::overflow_error);
}

} // namespace
