#include "antenna_position.h"

#include <qmmana/core/antenna_model.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <string_view>
#include <vector>

namespace
{

bool has_issue(const std::vector<qmmana::ModelIssue>& issues, std::string_view field)
{
    return std::any_of(issues.begin(), issues.end(), [field](const auto& issue)
    {
        return issue.field == field;
    });
}

qmmana::AntennaModel dipole()
{
    qmmana::AntennaModel model;
    model.wires.push_back({0.0, -5.0, 0.0, 0.0, 5.0, 0.0, 0.001, 21});
    model.sources.push_back({"w1c", 0.0, 1.0});
    return model;
}

TEST(AntennaModel, UsesOriginalNewDocumentDefaults)
{
    const qmmana::AntennaModel model;

    EXPECT_DOUBLE_EQ(model.frequency_mhz, 14.05);
    EXPECT_TRUE(model.automatic_source_voltage);
    EXPECT_TRUE(model.loads_enabled);
    EXPECT_EQ(model.segmentation, (qmmana::Segmentation{400, 40, 2.0, 1}));
    EXPECT_EQ(model.stack.horizontal_count, 1);
    EXPECT_EQ(model.stack.vertical_count, 1);
    EXPECT_DOUBLE_EQ(model.stack.horizontal_spacing_m, 299.8 / 14.05);
    EXPECT_EQ(model.stack.horizontal_spacing_m, model.stack.vertical_spacing_m);
    EXPECT_TRUE(qmmana::validate_antenna_model(model).empty());
}

TEST(AntennaModel, DefaultsExternalGroundAndMissingCoefficientsIndependentlyOfMaa)
{
    const qmmana::Environment environment;
    const qmmana::Load load;

    ASSERT_EQ(environment.media.size(), 1U);
    EXPECT_DOUBLE_EQ(environment.height_m, 20.0);
    EXPECT_DOUBLE_EQ(environment.media[0].relative_permittivity, 5.0);
    EXPECT_DOUBLE_EQ(environment.media[0].conductivity_s_per_m, 0.001);
    EXPECT_DOUBLE_EQ(environment.media[0].boundary_m, 1.0e-99);
    EXPECT_DOUBLE_EQ(environment.media[0].height_m, 1.0e-99);
    EXPECT_EQ(environment.pulse_limit, 1280);
    EXPECT_EQ(environment.radial_count, 100);
    EXPECT_DOUBLE_EQ(environment.radial_radius_m, 5.0);
    EXPECT_EQ(load.coefficient_count, 0U);
    EXPECT_TRUE(std::all_of(load.a.begin(), load.a.end(), [](double value)
    {
        return value == 1.0e-99;
    }));

    EXPECT_EQ(load.a, load.b);
}

TEST(AntennaModel, RequiresActiveGeometryAndExcitationOnlyForCalculation)
{
    const qmmana::AntennaModel model;
    const auto issues = qmmana::validate_antenna_model(model, qmmana::ValidationMode::calculation);

    EXPECT_TRUE(has_issue(issues, "wires"));
    EXPECT_TRUE(has_issue(issues, "sources"));
}

TEST(AntennaModel, KeepsIncompleteZeroLengthGeometryEditable)
{
    auto model = dipole();
    model.wires[0].y2_m = model.wires[0].y1_m;

    EXPECT_TRUE(qmmana::validate_antenna_model(model).empty());
    EXPECT_TRUE(has_issue(qmmana::validate_antenna_model(model, qmmana::ValidationMode::calculation), "wires[0]"));
}

TEST(AntennaModel, IgnoresDisabledZeroLengthWireDuringCalculation)
{
    auto model = dipole();
    model.wires.push_back(qmmana::Wire{});

    EXPECT_TRUE(qmmana::validate_antenna_model(model, qmmana::ValidationMode::calculation).empty());
}

TEST(AntennaModel, RejectsCalculationSourceOnDisabledWire)
{
    auto model = dipole();
    model.wires.push_back(qmmana::Wire{});
    model.sources[0].position = "w2c";

    EXPECT_TRUE(qmmana::validate_antenna_model(model).empty());
    EXPECT_TRUE(has_issue(qmmana::validate_antenna_model(model, qmmana::ValidationMode::calculation), "sources[0].position"));
}

TEST(AntennaModel, ResolvesNegativeRadiusByExactCompositeReference)
{
    auto model = dipole();
    model.wires[0].radius_m = -0.001;
    model.composite_wires.push_back({-0.001, 0, {{99999.9, 0.001}}});

    EXPECT_TRUE(qmmana::validate_antenna_model(model).empty());

    model.wires[0].radius_m = -0.002;
    EXPECT_TRUE(has_issue(qmmana::validate_antenna_model(model), "wires[0].radius_m"));
}

TEST(AntennaModel, RejectsAmbiguousCompositeReferences)
{
    auto model = dipole();
    model.composite_wires.push_back({-0.001, 0, {{99999.9, 0.001}}});
    model.composite_wires.push_back({-0.001, 1, {{99999.9, 0.002}}});

    EXPECT_TRUE(has_issue(qmmana::validate_antenna_model(model), "composite_wires[1].reference_radius_m"));
}

TEST(AntennaModel, AcceptsAllCompositeOriginAndTaperCombinations)
{
    auto model = dipole();
    model.wires[0].radius_m = -0.001;
    model.composite_wires.push_back({-0.001, 0, {{99999.9, 0.001}}});

    for (const int type : {0, 1, 2, 3})
    {
        SCOPED_TRACE(type);
        model.composite_wires[0].type = type;
        EXPECT_TRUE(qmmana::validate_antenna_model(model).empty());
    }

    model.composite_wires[0].type = 4;
    EXPECT_TRUE(has_issue(qmmana::validate_antenna_model(model), "composite_wires[0].type"));
}

TEST_P(AntennaPosition, ValidatesReferencesWithoutResolvingGeometry)
{
    const auto& sample = GetParam();

    EXPECT_EQ(qmmana::is_valid_position(sample.text, sample.wire_count), sample.valid)
        << sample.text;
}

INSTANTIATE_TEST_SUITE_P(
    LegacyNames,
    AntennaPosition,
    testing::Values(
        PositionCase{"1", 0, true},
        PositionCase{"8192", 0, true},
        PositionCase{"w1", 1, true},
        PositionCase{"w1c", 1, true},
        PositionCase{"w1c1", 1, true},
        PositionCase{"w1c-1", 1, true},
        PositionCase{"w1b+2", 1, true},
        PositionCase{"w2e1", 2, true},
        PositionCase{"w512e-12", 512, true},
        PositionCase{"", 1, false},
        PositionCase{"0", 1, false},
        PositionCase{"8193", 1, false},
        PositionCase{"w0c", 1, false},
        PositionCase{"w2c", 1, false},
        PositionCase{"w1x", 1, false},
        PositionCase{"w1c+", 1, false},
        PositionCase{"w1c1x", 1, false},
        PositionCase{"w1c+99999", 1, false}));

TEST(AntennaModel, ReportsInvalidSourceReferenceWithoutChangingModel)
{
    auto model = dipole();
    model.sources[0].position = "w2c";
    const auto original = model;

    const auto issues = qmmana::validate_antenna_model(model);

    EXPECT_TRUE(has_issue(issues, "sources[0].position"));
    EXPECT_EQ(model, original);
}

TEST(AntennaModel, Accepts512WiresAndRejectsOneMore)
{
    qmmana::AntennaModel model;
    model.wires.resize(512);
    EXPECT_TRUE(qmmana::validate_antenna_model(model).empty());

    model.wires.emplace_back();
    EXPECT_TRUE(has_issue(qmmana::validate_antenna_model(model), "wires"));
}

TEST(AntennaModel, Accepts64SourcesAndRejectsOneMore)
{
    auto model = dipole();
    model.sources.resize(64, model.sources.front());
    EXPECT_TRUE(qmmana::validate_antenna_model(model).empty());

    model.sources.push_back(model.sources.front());
    EXPECT_TRUE(has_issue(qmmana::validate_antenna_model(model), "sources"));
}

TEST(AntennaModel, EnforcesWireCapacityAfterStackExpansion)
{
    qmmana::AntennaModel model;
    model.wires.resize(1);
    model.stack.horizontal_count = 256;
    model.stack.vertical_count = 2;
    EXPECT_TRUE(qmmana::validate_antenna_model(model).empty());

    model.stack.horizontal_count = 257;
    EXPECT_TRUE(has_issue(qmmana::validate_antenna_model(model), "stack"));
}

TEST(AntennaModel, EnforcesSourceCapacityAfterStackExpansion)
{
    auto model = dipole();
    model.sources.resize(32, model.sources.front());
    model.stack.horizontal_count = 2;
    EXPECT_TRUE(qmmana::validate_antenna_model(model).empty());

    model.sources.push_back(model.sources.front());
    EXPECT_TRUE(has_issue(qmmana::validate_antenna_model(model), "stack"));
}

TEST(AntennaModel, RejectsHugeStackCountsWithoutMultiplyingThem)
{
    auto model = dipole();
    model.stack.horizontal_count = std::numeric_limits<int>::max();
    model.stack.vertical_count = std::numeric_limits<int>::max();

    EXPECT_TRUE(has_issue(qmmana::validate_antenna_model(model), "stack"));
}

TEST(AntennaModel, AcceptsAutomaticManualAndTaperSegmentationModes)
{
    auto model = dipole();
    constexpr auto packed = std::bit_cast<std::int32_t>(std::uint32_t{0x80280190U}); // DM1=400, DM2=40.

    for (const int segmentation : {0, 21, -1, -2, -3, -400, static_cast<int>(packed)})
    {
        SCOPED_TRACE(segmentation);
        model.wires[0].segmentation = segmentation;
        EXPECT_TRUE(qmmana::validate_antenna_model(model, qmmana::ValidationMode::calculation).empty());
    }
}

TEST(AntennaModel, RejectsPackedSegmentationWithMissingDensity)
{
    auto model = dipole();
    model.wires[0].segmentation = std::bit_cast<std::int32_t>(std::uint32_t{0x80280000U});

    EXPECT_TRUE(has_issue(qmmana::validate_antenna_model(model), "wires[0].segmentation"));
}

TEST(AntennaModel, RejectsNonFiniteCoordinatesWithoutMutatingInput)
{
    auto model = dipole();
    model.wires[0].x1_m = std::numeric_limits<double>::infinity();

    const auto issues = qmmana::validate_antenna_model(model);

    EXPECT_TRUE(has_issue(issues, "wires[0].x1_m"));
    EXPECT_EQ(model.wires[0].x1_m, std::numeric_limits<double>::infinity());
}

TEST(AntennaModel, RetainsZeroFrequencyAsTheOriginalCalculationFallback)
{
    auto model = dipole();
    model.frequency_mhz = 0.0;

    EXPECT_TRUE(qmmana::validate_antenna_model(model, qmmana::ValidationMode::calculation).empty());
}

} // namespace
