#include <qmmana/core/optimization.h>

#include <gtest/gtest.h>

namespace
{

constexpr double frequency_mhz = 14.25;

qmmana::MaoDocument dipole_sheet()
{
    qmmana::MaoDocument sheet;
    auto& model = sheet.antenna.model;
    model.wires = {{0, -4, 0, 0, 4, 0, 0.001, 20}};
    model.sources = {{"w1c", 0, 1}};
    model.automatic_source_voltage = false;
    sheet.antenna.working_frequency_mhz = frequency_mhz;
    sheet.targets.gain_weight = 0.0;
    sheet.targets.front_to_back_weight = 0.0;
    sheet.variables.push_back({.type = qmmana::MaoVariableType::frequency,
        .step = 0.125, .maximum = frequency_mhz, .minimum = frequency_mhz});
    return sheet;
}

void add_linked_variable(qmmana::MaoDocument& sheet, qmmana::MaoVariableType type,
    int position, int subposition, double value)
{
    // The sole independent value is fixed. A link to it applies a known trial
    // value even when the antenna's score would not favor that geometry.
    constexpr int add_to_first_variable = 1 << 16;
    sheet.variables.push_back({.type = type, .link = add_to_first_variable,
        .position = position, .subposition = subposition, .step = value - frequency_mhz});
}

TEST(MaoOptimizationVariables, ResizesWireAboutItsCenterAndKeepsItsJunctions)
{
    auto sheet = dipole_sheet();
    sheet.antenna.model.wires.push_back({0, 4, 0, 2, 4, 0, 0.001, 4});
    add_linked_variable(sheet, qmmana::MaoVariableType::wire_endpoint, 0, 2, 10.0);

    const auto result = qmmana::optimize_mao(sheet, {}, 1);
    const auto& wires = result.document.antenna.model.wires;

    ASSERT_EQ(result.evaluations, 1U);
    EXPECT_DOUBLE_EQ(wires[0].y1_m, -5.0);
    EXPECT_DOUBLE_EQ(wires[0].y2_m, 5.0);
    EXPECT_DOUBLE_EQ(wires[1].y1_m, 5.0);
    EXPECT_DOUBLE_EQ(wires[1].y2_m, 4.0);
}

TEST(MaoOptimizationVariables, RotatesWireAzimuthWithItsFirstEndFixed)
{
    auto sheet = dipole_sheet();
    add_linked_variable(sheet, qmmana::MaoVariableType::wire_endpoint, 0, 3, 180.0);

    const auto result = qmmana::optimize_mao(sheet, {}, 1);
    const auto& wire = result.document.antenna.model.wires.front();

    EXPECT_DOUBLE_EQ(wire.x1_m, 0.0);
    EXPECT_DOUBLE_EQ(wire.y1_m, -4.0);
    EXPECT_NEAR(wire.x2_m, -8.0, 1e-12);
    EXPECT_NEAR(wire.y2_m, -4.0, 1e-12);
    EXPECT_DOUBLE_EQ(wire.z2_m, 0.0);
}

TEST(MaoOptimizationVariables, FindsElementsByXAndPreservesTheirWireConnections)
{
    auto sheet = dipole_sheet();
    sheet.antenna.model.wires = {{3, -3, 0, 3, 3, 0, 0.001, 12},
        {0, -4, 0, 0, 0, 0, 0.001, 8}, {0, 0, 0, 0, 4, 0, 0.001, 8}};
    sheet.antenna.model.sources = {{"w2c", 0, 1}};
    add_linked_variable(sheet, qmmana::MaoVariableType::element, 0, 1, 10.0);
    add_linked_variable(sheet, qmmana::MaoVariableType::element, 1, 0, 4.0);

    const auto result = qmmana::optimize_mao(sheet, {}, 1);
    const auto& wires = result.document.antenna.model.wires;

    EXPECT_DOUBLE_EQ(wires[0].x1_m, 4.0);
    EXPECT_DOUBLE_EQ(wires[0].x2_m, 4.0);
    EXPECT_DOUBLE_EQ(wires[1].y1_m, -5.0);
    EXPECT_DOUBLE_EQ(wires[1].y2_m, 0.0);
    EXPECT_DOUBLE_EQ(wires[2].y1_m, 0.0);
    EXPECT_DOUBLE_EQ(wires[2].y2_m, 5.0);
}

TEST(MaoOptimizationVariables, ScalesBothDimensionsOfARectangularLoopByPerimeter)
{
    auto sheet = dipole_sheet();
    sheet.antenna.model.wires = {{0, -2, 0, 0, 2, 0, 0.001, 8}, {0, 2, 0, 0, 2, 3, 0.001, 6},
        {0, 2, 3, 0, -2, 3, 0.001, 8}, {0, -2, 3, 0, -2, 0, 0.001, 6}};
    add_linked_variable(sheet, qmmana::MaoVariableType::element, 0, 3, 28.0);

    const auto result = qmmana::optimize_mao(sheet, {}, 1);
    const auto& wires = result.document.antenna.model.wires;

    EXPECT_DOUBLE_EQ(wires[0].y1_m, -4.0);
    EXPECT_DOUBLE_EQ(wires[0].y2_m, 4.0);
    EXPECT_DOUBLE_EQ(wires[1].y1_m, 4.0);
    EXPECT_DOUBLE_EQ(wires[1].z1_m, 0.0);
    EXPECT_DOUBLE_EQ(wires[1].z2_m, 6.0);
    EXPECT_DOUBLE_EQ(wires[2].z1_m, 6.0);
}

TEST(MaoOptimizationVariables, PreservesResonantFrequencyWhenChangingParallelLoadInductance)
{
    auto sheet = dipole_sheet();
    qmmana::Load load;
    load.position = "w1c+2";
    load.a[0] = 2.0;
    load.a[1] = 100.0;
    load.b[0] = 4.0;
    sheet.antenna.model.loads.push_back(load);
    add_linked_variable(sheet, qmmana::MaoVariableType::load, 0, 0, 4.0);

    const auto result = qmmana::optimize_mao(sheet, {}, 1);
    const auto& adjusted = result.document.antenna.model.loads.front();

    EXPECT_DOUBLE_EQ(adjusted.a[0], 4.0);
    EXPECT_DOUBLE_EQ(adjusted.b[0], 2.0);
    EXPECT_DOUBLE_EQ(adjusted.a[1], 100.0);
}

TEST(MaoOptimizationVariables, AppliesPhaseAndVoltageToTheSelectedFeed)
{
    auto sheet = dipole_sheet();
    sheet.antenna.model.wires.push_back({3, -4, 0, 3, 4, 0, 0.001, 20});
    sheet.antenna.model.sources.push_back({"w2c", 0, 1});
    add_linked_variable(sheet, qmmana::MaoVariableType::feed, 1, 0, 90.0);
    add_linked_variable(sheet, qmmana::MaoVariableType::feed, 1, 1, 0.5);

    const auto result = qmmana::optimize_mao(sheet, {}, 1);
    const auto& sources = result.document.antenna.model.sources;

    EXPECT_EQ(sources[0], sheet.antenna.model.sources[0]);
    EXPECT_DOUBLE_EQ(sources[1].phase_deg, 90.0);
    EXPECT_DOUBLE_EQ(sources[1].voltage, 0.5);
}

TEST(MaoOptimizationVariables, SetsBothStackSpacingsWithTheCombinedSelector)
{
    auto sheet = dipole_sheet();
    auto& stack = sheet.antenna.model.stack;
    stack.horizontal_count = 2;
    stack.vertical_count = 2;
    stack.horizontal_spacing_m = 9.0;
    stack.vertical_spacing_m = 5.0;
    add_linked_variable(sheet, qmmana::MaoVariableType::stack, 0, 0, 12.0);

    const auto result = qmmana::optimize_mao(sheet, {}, 1);
    const auto& adjusted = result.document.antenna.model.stack;

    EXPECT_DOUBLE_EQ(adjusted.horizontal_spacing_m, 12.0);
    EXPECT_DOUBLE_EQ(adjusted.vertical_spacing_m, 12.0);
}

TEST(MaoOptimizationVariables, ChangesTheSelectedSDomainCoefficient)
{
    auto sheet = dipole_sheet();
    qmmana::Load load;
    load.position = "w1c";
    load.type = 2;
    load.coefficient_count = 1;
    load.a[0] = 8.0;
    load.b[0] = 1.0;
    sheet.antenna.model.loads.push_back(load);
    add_linked_variable(sheet, qmmana::MaoVariableType::load, 0, 1, 2.0);

    const auto result = qmmana::optimize_mao(sheet, {}, 1);
    const auto& adjusted = result.document.antenna.model.loads.front();

    EXPECT_EQ(adjusted.coefficient_count, 1U);
    EXPECT_DOUBLE_EQ(adjusted.a[0], 8.0);
    EXPECT_DOUBLE_EQ(adjusted.b[0], 2.0);
}

} // namespace
