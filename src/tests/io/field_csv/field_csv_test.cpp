#include <qmmana/io/field_csv.h>

#include <gtest/gtest.h>

#include <array>
#include <complex>
#include <limits>
#include <stdexcept>

namespace
{

using qmmana::FarFieldDirection;
using qmmana::NearFieldPoint;
using qmmana::PulseCurrent;
using ComplexVector = std::array<std::complex<double>, 3>;

TEST(FieldCsv, WritesOneBasedPulsesWithComplexCurrentMagnitudeAndPhase)
{
    const std::array pulses{
        PulseCurrent{2, {1.25, -2.5, 3}, {0, 2}},
        PulseCurrent{3, {4, 5, 6}, {3, 0}}};

    EXPECT_EQ(qmmana::serialize_current_csv(pulses),
        "WIRE,PULSE,X(m),Y(m),Z(m),REAL(A),IMAGINARY(A),MAGNITUDE(A),PHASE(DEG)\n"
        "2,1,1.25,-2.5,3,0,2,2,90\n"
        "3,2,4,5,6,3,0,3,0\n");
}

TEST(FieldCsv, WritesNearFieldComponentsInPointAndAxisOrderWithRmsUnits)
{
    std::array points{NearFieldPoint{{2, 3, 4}, 10, false}, NearFieldPoint{{5, 6, 7}, 10, false}};
    const std::array samples{
        ComplexVector{{{1, 0}, {0, -2}, {0, 0}}},
        ComplexVector{{{3, 0}, {4, 0}, {5, 0}}}};

    EXPECT_EQ(qmmana::serialize_near_field_csv(points, samples),
        "X(m),Y(m),Z(m),VECTOR,REAL(V/m),IMAGINARY(V/m),MAGNITUDE(V/m),PHASE(DEG)\n"
        "2,3,4,X,1,0,1,0\n"
        "2,3,4,Y,0,-2,2,-90\n"
        "2,3,4,Z,0,0,0,0\n"
        "5,6,7,X,3,0,3,0\n"
        "5,6,7,Y,4,0,4,0\n"
        "5,6,7,Z,5,0,5,0\n");

    for (auto& point : points)
        point.magnetic = true;

    EXPECT_TRUE(qmmana::serialize_near_field_csv(points, samples).starts_with(
        "X(m),Y(m),Z(m),VECTOR,REAL(AT/m),IMAGINARY(AT/m),MAGNITUDE(AT/m),PHASE(DEG)\n"));
}

TEST(FieldCsv, WritesFarFieldAnglesAndPolarizationsInRequestOrder)
{
    const std::array directions{FarFieldDirection{0, 25}, FarFieldDirection{90, 25}};
    const std::array samples{std::array{-12.5, -8.0, -6.5}, std::array{1.0, -3.0, 2.5}};

    EXPECT_EQ(qmmana::serialize_far_field_csv(directions, samples),
        "ZENITH(DEG),AZIMUTH(DEG),VERT(dBi),HORI(dBi),TOTAL(dBi)\n"
        "0,25,-12.5,-8,-6.5\n"
        "90,25,1,-3,2.5\n");
}

TEST(FieldCsv, RejectsNearFieldFilesThatWouldMixTypeOrPower)
{
    std::array points{NearFieldPoint{{1, 2, 3}, 5, false}, NearFieldPoint{{4, 5, 6}, 5, true}};
    const std::array<ComplexVector, 2> samples{};

    EXPECT_THROW(static_cast<void>(qmmana::serialize_near_field_csv(points, samples)), std::invalid_argument);

    points[1].magnetic = false;
    points[1].power_w = 10;
    EXPECT_THROW(static_cast<void>(qmmana::serialize_near_field_csv(points, samples)), std::invalid_argument);
}

TEST(FieldCsv, RejectsMissingResultsAndNonfiniteValues)
{
    const std::array near_points{NearFieldPoint{{1, 2, 3}, 5, false}};
    const std::array far_directions{FarFieldDirection{90, 25}};
    constexpr double infinity = std::numeric_limits<double>::infinity();
    const std::array<std::array<double, 3>, 1> invalid_far{{{1.0, infinity, 3.0}}};

    EXPECT_THROW(static_cast<void>(qmmana::serialize_current_csv({})), std::invalid_argument);
    EXPECT_THROW(static_cast<void>(qmmana::serialize_near_field_csv(near_points, {})), std::invalid_argument);
    EXPECT_THROW(static_cast<void>(qmmana::serialize_far_field_csv(far_directions, {})), std::invalid_argument);
    EXPECT_THROW(static_cast<void>(qmmana::serialize_far_field_csv(far_directions, invalid_far)), std::invalid_argument);
}

} // namespace
