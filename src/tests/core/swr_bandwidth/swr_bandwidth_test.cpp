#include <qmmana/core/swr_bandwidth.h>

#include <gtest/gtest.h>

#include <array>
#include <limits>
#include <optional>
#include <stdexcept>

namespace
{

qmmana::FrequencySweepPoint sample(double frequency, std::optional<double> swr)
{
    qmmana::FrequencySweepPoint point{};
    point.frequency_mhz = frequency;
    point.swr = swr;
    return point;
}

TEST(SwrBandwidth, FindsCrossingsAroundTheFirstMinimum)
{
    const std::array points{sample(6.0, 3.0), sample(7.0, 1.0), sample(8.0, 2.0),
                            sample(9.0, 4.0), sample(10.0, 1.0), sample(11.0, 3.0)};
    const auto bandwidth = qmmana::find_swr_bandwidth(points, 2.0);

    ASSERT_TRUE(bandwidth.has_value());
    EXPECT_DOUBLE_EQ(bandwidth->minimum_frequency_mhz, 7.0);
    EXPECT_DOUBLE_EQ(bandwidth->minimum_swr, 1.0);
    EXPECT_DOUBLE_EQ(bandwidth->lower_frequency_mhz, 6.5);
    EXPECT_DOUBLE_EQ(bandwidth->upper_frequency_mhz, 8.0);
    EXPECT_TRUE(bandwidth->lower_crossing);
    EXPECT_TRUE(bandwidth->upper_crossing);
}

TEST(SwrBandwidth, ClipsAtSweepEndpointAndGap)
{
    const std::array points{sample(6.0, 1.5), sample(7.0, 1.1), sample(8.0, std::nullopt),
                            sample(9.0, 1.2), sample(10.0, 3.0)};
    const auto bandwidth = qmmana::find_swr_bandwidth(points, 2.0);

    ASSERT_TRUE(bandwidth.has_value());
    EXPECT_DOUBLE_EQ(bandwidth->lower_frequency_mhz, 6.0);
    EXPECT_DOUBLE_EQ(bandwidth->upper_frequency_mhz, 7.0);
    EXPECT_FALSE(bandwidth->lower_crossing);
    EXPECT_FALSE(bandwidth->upper_crossing);
}

TEST(SwrBandwidth, IncludesAPerfectMatchAtTheMinimumThreshold)
{
    const std::array points{sample(6.0, 1.5), sample(7.0, 1.0), sample(8.0, 1.2)};
    const auto bandwidth = qmmana::find_swr_bandwidth(points, 1.0);

    ASSERT_TRUE(bandwidth.has_value());
    EXPECT_DOUBLE_EQ(bandwidth->lower_frequency_mhz, 7.0);
    EXPECT_DOUBLE_EQ(bandwidth->upper_frequency_mhz, 7.0);
    EXPECT_TRUE(bandwidth->lower_crossing);
    EXPECT_TRUE(bandwidth->upper_crossing);
}

TEST(SwrBandwidth, ReturnsNoIntervalWithoutASampleAtOrBelowTheThreshold)
{
    const std::array points{sample(6.0, 2.1), sample(7.0, std::nullopt),
                            sample(8.0, std::numeric_limits<double>::quiet_NaN()), sample(9.0, 0.0)};

    EXPECT_FALSE(qmmana::find_swr_bandwidth(points, 2.0).has_value());
    EXPECT_FALSE(qmmana::find_swr_bandwidth({}, 2.0).has_value());
}

TEST(SwrBandwidth, RejectsNonIncreasingFrequencyGrid)
{
    const std::array points{sample(6.0, 2.0), sample(7.0, 1.5), sample(7.0, 1.2)};

    EXPECT_THROW(static_cast<void>(qmmana::find_swr_bandwidth(points, 2.0)), std::invalid_argument);
}

TEST(SwrBandwidth, RejectsInvalidThreshold)
{
    const std::array points{sample(6.0, 1.2)};

    EXPECT_THROW(static_cast<void>(qmmana::find_swr_bandwidth(points, 0.99)), std::invalid_argument);
}

} // namespace
