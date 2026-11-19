#include <qmmana/core/antenna_stack.h>

#include <gtest/gtest.h>

#include <limits>
#include <stdexcept>
#include <vector>

namespace
{

qmmana::AntennaModel dipole()
{
    qmmana::AntennaModel model;
    model.wires.push_back({-5, 0, 0, 5, 0, 0, 0.001, 20});
    model.sources.push_back({"w1c", 0, 1});
    return model;
}

TEST(AntennaStack, ExpandsVerticalRowsInHorizontalOrderWithLegacyAttachments)
{
    auto model = dipole();
    model.stack = {2, 2, 4, 6, 0};
    model.wires.push_back({0, 1, 1, 0, 2, 1, 0, -1});
    model.sources = {{"w1b+2", 30, 12}, {"15", -45, 8}};
    model.loads_enabled = false;
    qmmana::Load load;
    load.position = "w1e-1";
    load.type = 1;
    load.a[0] = 17;
    load.b[0] = 23;
    model.loads.push_back(load);
    const auto original = model;

    const auto expanded = qmmana::expand_antenna_stack(model);

    const std::vector<qmmana::Wire> expected_wires{
        {-5, -2, -3, 5, -2, -3, 0.001, 20}, {0, -1, -2, 0, 0, -2, 0, -1},
        {-5, 2, -3, 5, 2, -3, 0.001, 20}, {0, 3, -2, 0, 4, -2, 0, -1},
        {-5, -2, 3, 5, -2, 3, 0.001, 20}, {0, -1, 4, 0, 0, 4, 0, -1},
        {-5, 2, 3, 5, 2, 3, 0.001, 20}, {0, 3, 4, 0, 4, 4, 0, -1}};
    const std::vector<qmmana::Source> expected_sources{
        {"w1b+2", 30, 3}, {"15", -45, 2},
        {"w3b+2", 30, 3}, {"17", -45, 2},
        {"w5b+2", 30, 3}, {"19", -45, 2},
        {"w7b+2", 30, 3}, {"21", -45, 2}};
    std::vector<qmmana::Load> expected_loads(4, load);
    expected_loads[1].position = "w3e-1";
    expected_loads[2].position = "w5e-1";
    expected_loads[3].position = "w7e-1";
    EXPECT_EQ(expanded.wires, expected_wires);
    EXPECT_EQ(expanded.sources, expected_sources);
    EXPECT_EQ(expanded.loads, expected_loads);
    EXPECT_FALSE(expanded.loads_enabled);
    EXPECT_EQ(expanded.stack, (qmmana::Stack{}));
    EXPECT_EQ(model, original);
}

TEST(AntennaStack, PlacesVerticalCopiesOnTheChosenSideOfTheBaseModel)
{
    auto model = dipole();
    model.frequency_mhz = 0;
    model.stack = {1, 2, 4, 6, 1};

    const auto upward = qmmana::expand_antenna_stack(model);
    model.stack.vertical_direction = 2;
    const auto downward = qmmana::expand_antenna_stack(model);

    ASSERT_EQ(upward.wires.size(), 2U);
    ASSERT_EQ(downward.wires.size(), 2U);
    EXPECT_DOUBLE_EQ(upward.wires[0].z1_m, 0);
    EXPECT_DOUBLE_EQ(upward.wires[1].z1_m, 6);
    EXPECT_DOUBLE_EQ(downward.wires[0].z1_m, -6);
    EXPECT_DOUBLE_EQ(downward.wires[1].z1_m, 0);
    EXPECT_EQ(downward.stack, (qmmana::Stack{1, 1, 299.8, 299.8, 0}));
}

TEST(AntennaStack, LeavesAnAlreadyExplicitModelUnchanged)
{
    auto model = dipole();
    model.stack = {1, 1, 9, 7, 2};

    EXPECT_EQ(qmmana::expand_antenna_stack(model), model);
}

TEST(AntennaStack, RejectsAnExpansionPastTheSourceCapacity)
{
    auto model = dipole();
    model.stack.horizontal_count = 2;
    model.sources.resize(qmmana::max_sources / 2, qmmana::Source{"w1c", 0, 1});

    EXPECT_EQ(qmmana::expand_antenna_stack(model).sources.size(), qmmana::max_sources);

    model.sources.push_back({"w1c", 0, 1});

    EXPECT_THROW(static_cast<void>(qmmana::expand_antenna_stack(model)), std::invalid_argument);
}

TEST(AntennaStack, RejectsAReferenceThatOverflowsAfterRenumbering)
{
    auto model = dipole();
    model.stack.horizontal_count = 2;
    model.sources.front().position = "8192";

    EXPECT_THROW(static_cast<void>(qmmana::expand_antenna_stack(model)), std::invalid_argument);
}

TEST(AntennaStack, RejectsAnEmptyParameterizedStackBeforeMultiplyingCounts)
{
    qmmana::AntennaModel model;
    model.stack.horizontal_count = std::numeric_limits<int>::max();
    model.stack.vertical_count = std::numeric_limits<int>::max();

    EXPECT_THROW(static_cast<void>(qmmana::expand_antenna_stack(model)), std::invalid_argument);
}

} // namespace
