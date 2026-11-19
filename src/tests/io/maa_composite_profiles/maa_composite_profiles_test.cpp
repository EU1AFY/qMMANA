#include <qmmana/core/composite_profile.h>
#include <qmmana/io/maa_composite_profiles.h>
#include <qmmana/io/mab_codec.h>

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <optional>
#include <stdexcept>
#include <string_view>

namespace
{

qmmana::MaaDocument document_with_profiles()
{
    constexpr std::string_view input =
        "Composite profile editing\n"
        "*\n"
        "14.15\n"
        "*** Wires ***\n"
        "3\n"
        "0,0,0,2*5,0,0,0-0.001,10*2\n"
        "0,1,0,10,1,0,0-0.001,-1\n"
        "0,2,0,10,2,0,0.001,0\n"
        "*** Sources ***\n"
        "1,0\n"
        "w1c,0,1\n"
        "*** Loads ***\n"
        "1,1\n"
        "w2c,1,50,0\n"
        "*** Segmentation ***\n"
        "400,40,2,1\n"
        "*** Environment ***\n"
        "0,0,0,50,120,60,0\n"
        "$$$ Composite wires $$$\n"
        "2*1\n"
        "0-0.001,0,1*2,0.001*2,99999.9,0.0005*2\n"
        "0-0.002,1,2+2,0.003+0,99999.9,0.002\n";
    return qmmana::parse_maa(input);
}

TEST(MaaCompositeProfiles, RenamingAProfileRebindsOnlyWiresWithThatExactReference)
{
    auto document = document_with_profiles();
    auto neighboring_profile = document.model.composite_wires[1];
    neighboring_profile.reference_radius_m =
        std::nextafter(document.model.composite_wires[0].reference_radius_m, -1.0);
    qmmana::set_composite_profile(document, 1, neighboring_profile);
    qmmana::set_wire_profile(document, 2, 1);
    auto replacement = document.model.composite_wires[0];
    replacement.reference_radius_m = -0.004;
    auto expected = document.model;
    expected.composite_wires[0] = replacement;
    expected.wires[0].radius_m = replacement.reference_radius_m;
    expected.wires[1].radius_m = replacement.reference_radius_m;

    qmmana::set_composite_profile(document, 0, replacement);

    EXPECT_EQ(document.model, expected);
    EXPECT_FALSE(document.expressions.contains("wires/0/6"));
    EXPECT_FALSE(document.expressions.contains("wires/1/6"));
    EXPECT_FALSE(document.expressions.contains("composite/0/0"));
    EXPECT_EQ(document.expressions.at("wires/0/3").expression, "2*5");
    EXPECT_EQ(document.expressions.at("wires/0/7").expression, "10*2");
    EXPECT_EQ(document.expressions.at("composite/0/3").expression, "0.001*2");
    EXPECT_EQ(qmmana::parse_maa(qmmana::serialize_maa(document)).model, expected);
}

TEST(MaaCompositeProfiles, DeletingAUsedProfileLeavesTheDocumentUnchanged)
{
    auto document = document_with_profiles();
    const auto original = document;

    EXPECT_THROW(qmmana::remove_composite_profile(document, 0), std::invalid_argument);

    EXPECT_EQ(document, original);
}

TEST(MaaCompositeProfiles, RemovingAnUnusedProfileKeepsTheRemainingProfileAndItsExpressions)
{
    auto document = document_with_profiles();
    const auto remaining = document.model.composite_wires[1];
    qmmana::set_wire_profile(document, 0, 1);
    qmmana::set_wire_profile(document, 1, std::nullopt, 0.004);

    qmmana::remove_composite_profile(document, 0);

    ASSERT_EQ(document.model.composite_wires.size(), 1U);
    EXPECT_EQ(document.model.composite_wires.front(), remaining);
    EXPECT_DOUBLE_EQ(document.model.wires[0].radius_m, remaining.reference_radius_m);
    EXPECT_DOUBLE_EQ(document.model.wires[1].radius_m, 0.004);
    EXPECT_FALSE(document.expressions.contains("wires/0/6"));
    EXPECT_FALSE(document.expressions.contains("wires/1/6"));
    EXPECT_FALSE(document.expressions.contains("composite/count"));
    EXPECT_EQ(document.expressions.at("composite/0/2").expression, "2+2");
    EXPECT_EQ(document.expressions.at("composite/0/3").expression, "0.003+0");
    EXPECT_EQ(qmmana::parse_maa(qmmana::serialize_maa(document)).model, document.model);
}

TEST(MaaCompositeProfiles, InsertingASectionMovesExpressionsBySectionIdentity)
{
    auto document = document_with_profiles();
    auto profile = document.model.composite_wires.front();
    const auto new_section = profile.sections.front();
    profile.sections.insert(profile.sections.begin(), new_section);
    profile.sections[1].radius_m = 0.0023;
    const std::array original_sections{
        qmmana::max_composite_sections, std::size_t{0}, std::size_t{1}};

    qmmana::set_composite_profile(document, 0, profile, original_sections);

    EXPECT_EQ(document.model.composite_wires.front(), profile);
    EXPECT_FALSE(document.expressions.contains("composite/0/2"));
    EXPECT_FALSE(document.expressions.contains("composite/0/3"));
    EXPECT_EQ(document.expressions.at("composite/0/4").expression, "1*2");
    EXPECT_FALSE(document.expressions.contains("composite/0/5"));
    EXPECT_EQ(document.expressions.at("composite/0/7").expression, "0.0005*2");
    EXPECT_EQ(qmmana::parse_maa(qmmana::serialize_maa(document)).model, document.model);
}

TEST(MaaCompositeProfiles, RejectsAConflictingReferenceWithoutRebindingWires)
{
    auto document = document_with_profiles();
    const auto original = document;
    auto replacement = document.model.composite_wires.front();
    replacement.reference_radius_m = document.model.composite_wires.back().reference_radius_m;

    EXPECT_THROW(qmmana::set_composite_profile(document, 0, replacement), std::invalid_argument);

    EXPECT_EQ(document, original);
}

TEST(MaaCompositeProfiles, GeneratesFreeReferencesUntilTheProfileLimit)
{
    auto document = document_with_profiles();
    auto profile = document.model.composite_wires.front();

    for (auto count = document.model.composite_wires.size(); count < qmmana::max_composite_wires; ++count)
    {
        profile.reference_radius_m = qmmana::next_composite_reference(document.model);
        ASSERT_LT(profile.reference_radius_m, 0.0);
        ASSERT_NO_THROW(qmmana::set_composite_profile(document, std::nullopt, profile));
    }

    ASSERT_EQ(document.model.composite_wires.size(), qmmana::max_composite_wires);
    const auto original = document;
    profile.reference_radius_m = -1.0;

    EXPECT_THROW(qmmana::set_composite_profile(document, std::nullopt, profile), std::invalid_argument);
    EXPECT_EQ(document, original);
}

TEST(MaaCompositeProfiles, EditingABinaryProfileKeepsItsExistingFiniteTail)
{
    qmmana::MabDocument saved;
    saved.antenna.model = document_with_profiles().model;
    saved.antenna.model.composite_wires.front().sections.back().length_m = 6.5;
    qmmana::MaaDocument imported;
    imported.model = qmmana::parse_mab(qmmana::serialize_mab(saved)).antenna.model;
    auto profile = imported.model.composite_wires.front();
    profile.sections.front().radius_m = 0.003;

    qmmana::set_composite_profile(imported, 0, profile);

    const auto& edited = imported.model.composite_wires.front();
    EXPECT_DOUBLE_EQ(edited.sections.front().radius_m, 0.003);
    EXPECT_DOUBLE_EQ(edited.sections.back().length_m, 6.5);
}

TEST(CompositeProfilePreview, ExpandsSymmetricAndFromBeginningProfilesOnTheSameWire)
{
    const qmmana::Wire wire{0.0, 3.0, 4.0, 10.0, 3.0, 4.0, 0.0005, 20};
    qmmana::CompositeWire profile{-0.003, 0, {{2.0, 0.002}, {qmmana::composite_remainder_length_m, 0.001}}};

    const auto symmetric = qmmana::preview_composite_wire(wire, profile, {}, 14.15);
    profile.type = 1;
    const auto from_beginning = qmmana::preview_composite_wire(wire, profile, {}, 14.15);

    ASSERT_EQ(symmetric.size(), 3U);
    EXPECT_EQ(symmetric[0], (qmmana::Wire{0.0, 3.0, 4.0, 4.0, 3.0, 4.0, 0.001, 20}));
    EXPECT_EQ(symmetric[1], (qmmana::Wire{4.0, 3.0, 4.0, 6.0, 3.0, 4.0, 0.002, 20}));
    EXPECT_EQ(symmetric[2], (qmmana::Wire{6.0, 3.0, 4.0, 10.0, 3.0, 4.0, 0.001, 20}));
    ASSERT_EQ(from_beginning.size(), 2U);
    EXPECT_EQ(from_beginning[0], (qmmana::Wire{0.0, 3.0, 4.0, 2.0, 3.0, 4.0, 0.002, 20}));
    EXPECT_EQ(from_beginning[1], (qmmana::Wire{2.0, 3.0, 4.0, 10.0, 3.0, 4.0, 0.001, 20}));
}

} // namespace
