#include <qmmana/core/optimization_search.h>
#include <qmmana/core/solver/solver_error.h>

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <set>
#include <vector>

namespace
{

TEST(OptimizationSearch, ReversesDirectionAndSkipsRepeatedCandidates)
{
    const std::array axes{qmmana::OptimizationAxis{0.0, 1.0}};
    std::set<double> candidates;
    const auto evaluate = [&](std::span<const double> values) -> std::optional<double>
    {
        const double value = values.front();
        EXPECT_TRUE(candidates.insert(value).second);

        if (value < -3.0 || value > 1.0)
            return std::nullopt;

        return -std::abs(value + 2.0);
    };

    const auto result = qmmana::maximize_coordinates(axes, evaluate, 16);

    EXPECT_TRUE(candidates.contains(1.0));
    EXPECT_TRUE(candidates.contains(-2.0));
    EXPECT_EQ(result.evaluations, 5U);
    EXPECT_FALSE(result.limit_reached);
}

TEST(OptimizationSearch, DoesNotMoveFromTheInitialPointOnEqualScores)
{
    const std::array axes{qmmana::OptimizationAxis{0.0, 1.0}};
    const auto result = qmmana::maximize_coordinates(axes, [](std::span<const double> values)
    {
        EXPECT_LE(std::abs(values.front()), 1.0);
        return 1.0;
    }, 16);

    EXPECT_EQ(result.evaluations, 3U);
    EXPECT_FALSE(result.limit_reached);
}

TEST(OptimizationSearch, StopsAtProbeBudget)
{
    const std::array axes{qmmana::OptimizationAxis{2.0, 1.0}};
    const auto result = qmmana::maximize_coordinates(axes, [](std::span<const double> values)
    {
        EXPECT_DOUBLE_EQ(values.front(), 2.0);
        return values.front();
    }, 1);

    EXPECT_EQ(result.evaluations, 1U);
    EXPECT_TRUE(result.limit_reached);
}

TEST(OptimizationSearch, CancelsAfterAMeasurementBeforeTryingAnotherPoint)
{
    const std::array axes{qmmana::OptimizationAxis{0.0, 1.0}};
    std::stop_source cancellation;
    std::size_t calls = 0;
    const auto evaluate = [&](std::span<const double>)
    {
        ++calls;
        cancellation.request_stop();
        return 0.0;
    };

    try
    {
        static_cast<void>(qmmana::maximize_coordinates(axes, evaluate, 16, cancellation.get_token()));
        FAIL() << "Expected cancellation";
    }
    catch (const qmmana::SolverError& error)
    {
        EXPECT_EQ(error.code(), qmmana::SolverErrorCode::cancelled);
    }

    EXPECT_EQ(calls, 1U);
}

TEST(OptimizationSearch, SweepsBothDirectionsAtAFixedStepAroundTheInitialPoint)
{
    const std::array axes{qmmana::OptimizationAxis{0.0, 1.0}, qmmana::OptimizationAxis{5.0, 2.0}};
    std::vector<std::array<double, 2>> accepted;
    const auto result = qmmana::sweep_coordinates(axes, [&](std::span<const double> values) -> std::optional<double>
    {
        const double x = values[0];
        const double y = values[1];

        if (x < -1.0 || x > 2.0 || y < 3.0 || y > 7.0)
            return std::nullopt;

        accepted.push_back({x, y});
        return 100.0 * x - y;
    }, 16);

    const std::vector<std::array<double, 2>> expected{
        {0.0, 5.0}, {1.0, 5.0}, {2.0, 5.0}, {-1.0, 5.0}, {0.0, 7.0}, {0.0, 3.0}
    };
    EXPECT_EQ(accepted, expected);
    EXPECT_EQ(result.evaluations, expected.size());
    EXPECT_FALSE(result.limit_reached);
}

TEST(OptimizationSearch, CountsAnInadmissibleSweepPointAgainstTheBudget)
{
    const std::array axes{qmmana::OptimizationAxis{0.0, 1.0}};
    const auto result = qmmana::sweep_coordinates(axes, [](std::span<const double> values) -> std::optional<double>
    {
        EXPECT_GE(values.front(), 0.0);
        return values.front() == 0.0 ? std::optional{0.0} : std::nullopt;
    }, 2);

    EXPECT_EQ(result.evaluations, 1U);
    EXPECT_TRUE(result.limit_reached);
}

} // namespace
