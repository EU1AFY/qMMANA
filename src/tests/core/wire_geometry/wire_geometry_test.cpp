#include <qmmana/core/solver.h>
#include <qmmana/core/wire_geometry.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <stdexcept>
#include <vector>

namespace
{

qmmana::AntennaModel dipole()
{
    qmmana::AntennaModel model;
    model.wires.push_back({0.0, -5.0, 0.0, 0.0, 5.0, 0.0, 0.001, 20});
    model.sources.push_back({"w1c", 0.0, 1.0});
    return model;
}

TEST(WireGeometry, MovingAnEndpointCanKeepOrReleaseItsExactJoint)
{
    auto model = dipole();
    model.wires.push_back({0.0, 5.0, 0.0, 1.0, 5.0, 0.0, 0.001, 4});

    qmmana::move_wire_endpoint(model, 0, true, {0.0, 6.0, 1.0}, true);

    EXPECT_DOUBLE_EQ(model.wires[0].y2_m, 6.0);
    EXPECT_DOUBLE_EQ(model.wires[0].z2_m, 1.0);
    EXPECT_DOUBLE_EQ(model.wires[1].y1_m, 6.0);
    EXPECT_DOUBLE_EQ(model.wires[1].z1_m, 1.0);
    EXPECT_DOUBLE_EQ(model.wires[1].y2_m, 5.0);

    qmmana::move_wire_endpoint(model, 0, true, {0.0, 7.0, 1.0}, false);

    EXPECT_DOUBLE_EQ(model.wires[0].y2_m, 7.0);
    EXPECT_DOUBLE_EQ(model.wires[1].y1_m, 6.0);
    EXPECT_EQ(model.sources[0].position, "w1c");
}

TEST(WireGeometry, TranslatesAGroupWithoutMovingItsSharedEndpointTwice)
{
    qmmana::AntennaModel model;
    model.wires = {{0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.001, 4},
                   {1.0, 0.0, 0.0, 2.0, 0.0, 0.0, 0.001, 4},
                   {2.0, 0.0, 0.0, 2.0, 1.0, 0.0, 0.001, 4},
                   {2.0, 0.0, 1.0, 2.0, 1.0, 1.0, 0.001, 4}};
    const auto projected_only = model.wires[3];
    const std::array selected{std::size_t{0}, std::size_t{1}};

    EXPECT_EQ(qmmana::connected_wires(model, selected), (std::vector<std::size_t>{0, 1, 2}));

    qmmana::translate_wires(model, selected, {1.0, 0.0, 0.0}, true);

    EXPECT_DOUBLE_EQ(model.wires[0].x2_m, 2.0);
    EXPECT_DOUBLE_EQ(model.wires[1].x1_m, 2.0);
    EXPECT_DOUBLE_EQ(model.wires[1].x2_m, 3.0);
    EXPECT_DOUBLE_EQ(model.wires[2].x1_m, 3.0);
    EXPECT_DOUBLE_EQ(model.wires[2].x2_m, 2.0);
    EXPECT_EQ(model.wires[3], projected_only);
}

TEST(WireGeometry, RejectsAMoveThatWouldSendALocalLoadOffsetPastItsWire)
{
    auto model = dipole();
    model.wires.push_back({0.0, 5.0, 0.0, 1.0, 5.0, 0.0, 0.001, 4});
    qmmana::Load load;
    load.position = "w2b+3";
    model.loads.push_back(load);
    const auto original = model;

    EXPECT_THROW(qmmana::move_wire_endpoint(model, 1, false, {0.0, 6.0, 0.0}, false), std::invalid_argument);
    EXPECT_EQ(model, original);
}

TEST(WireGeometry, RotationAndMirroringKeepTheLegacyPlaneConvention)
{
    auto model = dipole();
    model.wires[0] = {1.0, 0.0, 0.0, 2.0, 0.0, 0.0, 0.001, 20};
    const std::array selected{std::size_t{0}};

    qmmana::rotate_wires(model, selected, 1, 90.0, true);
    qmmana::scale_wires(model, selected, {1.0, 1.0, -2.0}, 2.0, true);

    EXPECT_EQ(model.wires[0], (qmmana::Wire{0.0, 0.0, -2.0, 0.0, 0.0, -4.0, 0.002, 20}));
    EXPECT_EQ(model.sources[0].position, "w1c");
}

TEST(WireGeometry, ReversingAUniformWireUsesItsDiameterLimitedPulseGrid)
{
    auto model = dipole();
    model.wires[0].radius_m = 0.8;
    model.sources[0].position = "w1b+1";
    const std::array selected{std::size_t{0}};

    qmmana::reverse_wires(model, selected);

    EXPECT_DOUBLE_EQ(model.wires[0].y1_m, 5.0);
    EXPECT_DOUBLE_EQ(model.wires[0].y2_m, -5.0);
    EXPECT_EQ(model.sources[0].position, "w1b+3");
}

TEST(WireGeometry, ReversingAnElectricallyShortWireKeepsTheLoadOnItsOnlyPulse)
{
    auto model = dipole();
    model.frequency_mhz = 7.05;
    model.wires.push_back({0, 8, 0, 0.028, 8, 0, 0.001, 4});
    qmmana::Load load;
    load.position = "w2c";
    model.loads.push_back(load);
    const std::array selected{std::size_t{1}};

    qmmana::reverse_wires(model, selected);

    EXPECT_DOUBLE_EQ(model.wires[1].x1_m, 0.028);
    EXPECT_DOUBLE_EQ(model.wires[1].x2_m, 0.0);
    EXPECT_EQ(model.loads[0].position, "w2b");
}

TEST(WireGeometry, AppendsAClosedPathAndRejectsADegeneratePathAtomically)
{
    qmmana::AntennaModel model;
    const std::array path{qmmana::WirePoint{0.0, 0.0, 2.0}, qmmana::WirePoint{3.0, 0.0, 2.0},
                          qmmana::WirePoint{3.0, 1.0, 2.0}, qmmana::WirePoint{0.0, 1.0, 2.0},
                          qmmana::WirePoint{0.0, 0.0, 2.0}};

    qmmana::append_wire_path(model, path, 0.002);

    ASSERT_EQ(model.wires.size(), 4U);
    EXPECT_EQ(model.wires.front(), (qmmana::Wire{0.0, 0.0, 2.0, 3.0, 0.0, 2.0, 0.002, 0}));
    EXPECT_EQ(model.wires.back(), (qmmana::Wire{0.0, 1.0, 2.0, 0.0, 0.0, 2.0, 0.002, 0}));

    const auto original = model;
    const std::array invalid{path[0], path[1], path[1]};

    EXPECT_THROW(qmmana::append_wire_path(model, invalid, 0.002), std::invalid_argument);
    EXPECT_EQ(model, original);
}

TEST(WireGeometry, SplitRetainsCenterFeedAndRenumbersLaterWireReferences)
{
    auto model = dipole();
    model.wires[0].segmentation = 23;
    model.wires.push_back({1.0, -5.0, 0.0, 1.0, 5.0, 0.0, 0.001, 20});
    qmmana::Load load;
    load.position = "w2c+1";
    model.loads.push_back(load);
    const auto later_wire = model.wires.back();

    qmmana::split_wire(model, 0, 2);

    ASSERT_EQ(model.wires.size(), 3U);
    EXPECT_EQ(model.wires[0], (qmmana::Wire{0.0, -5.0, 0.0, 0.0, 0.0, 0.0, 0.001, 12}));
    EXPECT_EQ(model.wires[1], (qmmana::Wire{0.0, 0.0, 0.0, 0.0, 5.0, 0.0, 0.001, 11}));
    EXPECT_EQ(model.wires[2], later_wire);
    EXPECT_EQ(model.sources[0].position, "w2b");
    EXPECT_EQ(model.loads[0].position, "w3c+1");
}

TEST(WireGeometry, SplitExcitesTheSamePhysicalPointAtTheNewJoint)
{
    auto model = dipole();
    qmmana::split_wire(model, 0, 2);

    const auto result = qmmana::calculate_antenna(model);

    ASSERT_EQ(result.pulses.size(), 19U);
    const auto center = std::find_if(result.pulses.begin(), result.pulses.end(), [](const auto& pulse)
    {
        return pulse.position_m == qmmana::WirePoint{};
    });

    ASSERT_NE(center, result.pulses.end());
    EXPECT_EQ(center->wire_number, 2);
    EXPECT_GT(result.accepted_power_w, 0.0);
    EXPECT_NEAR(result.accepted_power_w, 0.5 * center->amperes.real(), 1.0e-8);
}

TEST(WireGeometry, RejectsASplitThatCannotPreserveTheFeed)
{
    auto model = dipole();
    model.wires[0].segmentation = 21;
    const auto original = model;

    EXPECT_THROW(qmmana::split_wire(model, 0, 2), std::invalid_argument);
    EXPECT_EQ(model, original);
}

TEST(WireGeometry, RemovalRenumbersSurvivingAttachmentsAndProtectsReferencedWires)
{
    auto model = dipole();
    model.wires.insert(model.wires.begin(), qmmana::Wire{1.0, -5.0, 0.0, 1.0, 5.0, 0.0, 0.001, 20});
    model.sources[0].position = "w2c";
    const std::array first{std::size_t{0}};
    const std::array second{std::size_t{1}};
    const auto original = model;

    EXPECT_THROW(qmmana::remove_wires(model, second), std::invalid_argument);
    EXPECT_EQ(model, original);

    qmmana::remove_wires(model, first);

    EXPECT_EQ(model, dipole());
}

TEST(WireGeometry, AbsolutePulseReferenceBlocksAnAmbiguousEditAtomically)
{
    auto model = dipole();
    model.sources[0].position = "10";
    const auto original = model;

    EXPECT_THROW(qmmana::split_wire(model, 0, 2), std::invalid_argument);
    EXPECT_EQ(model, original);
}

} // namespace
