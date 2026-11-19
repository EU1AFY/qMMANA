#include <qmmana/core/field_grid.h>

#include <gtest/gtest.h>

#include <array>
#include <limits>
#include <stdexcept>
#include <vector>

namespace
{

TEST(FieldGrid, NearFieldUsesCartesianOrderAndCopiesPowerAndKind)
{
    const std::array axes{qmmana::FieldGridAxis{2, -0.5, 2},
                          qmmana::FieldGridAxis{3, 2, 2},
                          qmmana::FieldGridAxis{1, 4, 2}};

    const auto samples = qmmana::make_near_field_grid(axes, true, 2.5);

    const std::vector<qmmana::NearFieldPoint> expected{
        {{2, 3, 1}, 2.5, true}, {{1.5, 3, 1}, 2.5, true},
        {{2, 5, 1}, 2.5, true}, {{1.5, 5, 1}, 2.5, true},
        {{2, 3, 5}, 2.5, true}, {{1.5, 3, 5}, 2.5, true},
        {{2, 5, 5}, 2.5, true}, {{1.5, 5, 5}, 2.5, true}};
    EXPECT_EQ(samples, expected);
}

TEST(FieldGrid, FarFieldUsesZenithWithinAzimuthAndIncludesTheAngularBounds)
{
    const auto samples = qmmana::make_far_field_grid({180, -90, 3}, {0, 360, 2});

    const std::vector<qmmana::FarFieldDirection> expected{
        {180, 0}, {90, 0}, {0, 0}, {180, 360}, {90, 360}, {0, 360}};
    EXPECT_EQ(samples, expected);
}

TEST(FieldGrid, EnforcesTheSampleLimitForTheWholeGrid)
{
    const std::array axes{qmmana::FieldGridAxis{1, 0, 256},
                          qmmana::FieldGridAxis{0, 0, 256},
                          qmmana::FieldGridAxis{0, 0, 1}};

    EXPECT_EQ(qmmana::make_near_field_grid(axes, false, 1).size(), qmmana::max_field_samples);

    auto over_limit = axes;
    ++over_limit[2].count;
    EXPECT_THROW(static_cast<void>(qmmana::make_near_field_grid(over_limit, false, 1)), std::invalid_argument);
    EXPECT_THROW(static_cast<void>(qmmana::make_far_field_grid({90, 0, 257}, {0, 0, 256})), std::invalid_argument);
}

TEST(FieldGrid, RejectsNonfiniteCoordinatesAndAnEmptyAxis)
{
    const auto largest = std::numeric_limits<double>::max();
    const std::array<qmmana::FieldGridAxis, 3> axes{};
    auto invalid = axes;
    invalid[0] = {largest, largest, 2};
    EXPECT_THROW(static_cast<void>(qmmana::make_near_field_grid(invalid, false, 1)), std::invalid_argument);

    invalid = axes;
    invalid[1].count = 0;
    EXPECT_THROW(static_cast<void>(qmmana::make_near_field_grid(invalid, false, 1)), std::invalid_argument);

    invalid = axes;
    invalid[2].step = std::numeric_limits<double>::quiet_NaN();
    EXPECT_THROW(static_cast<void>(qmmana::make_near_field_grid(invalid, false, 1)), std::invalid_argument);
}

TEST(FieldGrid, RejectsOutOfRangeAnglesAndNonpositivePower)
{
    const std::array<qmmana::FieldGridAxis, 3> axes{};

    EXPECT_THROW(static_cast<void>(qmmana::make_near_field_grid(axes, true, 0)), std::invalid_argument);
    EXPECT_THROW(static_cast<void>(qmmana::make_far_field_grid({0, -1, 2}, {0, 0, 1})), std::invalid_argument);
    EXPECT_THROW(static_cast<void>(qmmana::make_far_field_grid({90, 0, 1}, {360, 1, 2})), std::invalid_argument);
}

} // namespace
