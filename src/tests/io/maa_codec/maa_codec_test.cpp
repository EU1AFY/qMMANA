#include "maa_fixture.h"
#include "s_domain_maa_terminator.h"
#include "composite_maa_terminator.h"
#include "composite_maa_flags.h"
#include "invalid_maa.h"
#include "nonrepresentable_maa.h"

#include <qmmana/io/maa_codec.h>

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>

namespace
{

constexpr std::string_view standalone_maa =
    "Standalone codec contract\n"
    "*\n"
    "14.15\n"
    "*** Wires ***\n"
    "1\n"
    "0,-5.1,0,0,5.1,0,0.001,20\n"
    "*** Sources ***\n"
    "1,0\n"
    "w1c,0,1\n"
    "*** Loads ***\n"
    "0,1\n"
    "*** Segmentation ***\n"
    "400,40,2,1\n"
    "*** Environment ***\n"
    "0,0,0,50,120,60,0\n";

std::string replace_once(std::string text, std::string_view old_text, std::string_view new_text)
{
    const auto position = text.find(old_text);

    if (position == std::string::npos)
    {
        throw std::logic_error("Test input does not contain the requested replacement");
    }

    text.replace(position, old_text.size(), new_text);
    return text;
}

std::string fixture_bytes(std::string_view name)
{
    const auto path = std::filesystem::path{QMMANA_FIXTURE_DIR} / "antennas" / name;
    std::ifstream input{path, std::ios::binary};

    if (!input)
    {
        throw std::runtime_error("Cannot open fixture: " + path.string());
    }

    return {std::istreambuf_iterator<char>{input}, std::istreambuf_iterator<char>{}};
}

TEST_P(MaaFixture, PreservesModelThroughSemanticRoundTrip)
{
    const auto document = qmmana::parse_maa(fixture_bytes(GetParam()));

    EXPECT_EQ(qmmana::parse_maa(qmmana::serialize_maa(document)).model, document.model);

    qmmana::MaaWriteOptions numeric_output;
    numeric_output.preserve_expressions = false;
    numeric_output.line_ending = qmmana::MaaLineEnding::lf;
    EXPECT_EQ(
        qmmana::parse_maa(qmmana::serialize_maa(document, numeric_output)).model,
        document.model);
}

INSTANTIATE_TEST_SUITE_P(
    AntennaContracts,
    MaaFixture,
    testing::Values(
        "dipole_auto.maa",
        "dipole_composite.maa",
        "dipole_custom_seg.maa",
        "dipole_disabled_wire.maa",
        "dipole_expressions.maa",
        "dipole_manual.maa",
        "dipole_real.maa",
        "dipole_stack.maa",
        "dipole_taper.maa",
        "loaded_lcq.maa",
        "loaded_rjx.maa",
        "monopole_perfect.maa",
        "monopole_real.maa",
        "square_loop.maa",
        "two_feed_phase.maa",
        "yagi3.maa"));

TEST(MaaCodec, ReadsIndependentWireSourceAndEnvironmentValues)
{
    auto input = replace_once(std::string{standalone_maa}, "14.15", "21.5");
    input = replace_once(input, "0,-5.1,0,0,5.1,0,0.001,20", "1,2,3,4,5,6,0.002,12");
    input = replace_once(input, "w1c,0,1", "w1e-1,45,2.5");
    input = replace_once(input, "0,0,0,50,120,60,0", "2,12,3,75,90,40,-15");

    const auto model = qmmana::parse_maa(input).model;

    EXPECT_DOUBLE_EQ(model.frequency_mhz, 21.5);
    ASSERT_EQ(model.wires.size(), 1U);
    EXPECT_EQ(model.wires.front(), (qmmana::Wire{1, 2, 3, 4, 5, 6, 0.002, 12}));
    ASSERT_EQ(model.sources.size(), 1U);
    EXPECT_EQ(model.sources.front(), (qmmana::Source{"w1e-1", 45, 2.5}));
    EXPECT_FALSE(model.automatic_source_voltage);
    EXPECT_EQ(model.environment.type, 2);
    EXPECT_DOUBLE_EQ(model.environment.height_m, 12.0);
    EXPECT_EQ(model.environment.wire_loss, 3);
    EXPECT_DOUBLE_EQ(model.environment.reference_resistance_ohm, 75.0);
    EXPECT_DOUBLE_EQ(model.environment.reference_reactance_ohm, -15.0);
    EXPECT_EQ(model.environment.back_azimuth_deg, 90);
    EXPECT_EQ(model.environment.back_elevation_deg, 40);
}

TEST(MaaCodec, SavesLegacyWireReferencesInLowercase)
{
    auto input = replace_once(std::string{standalone_maa}, "1,0\nw1c,0,1\n", "2,0\nW1C+1,0,1\n3,0,1\n");
    input = replace_once(input, "*** Loads ***\n0,1\n", "*** Loads ***\n1,1\nw1E-1,1,25,0\n");

    qmmana::MaaDocument document;
    qmmana::load_maa_document(document, input);
    const auto output = qmmana::serialize_maa(document, {.line_ending = qmmana::MaaLineEnding::lf});

    EXPECT_NE(output.find("\nw1c+1,0,1\n3,0,1\n"), std::string::npos);
    EXPECT_NE(output.find("\nw1e-1,1,25,0\n"), std::string::npos);
}

TEST(MaaCodec, ReadsAllLoadRepresentationsWithTheirUnitsAndCoefficientCount)
{
    const auto input = replace_once(
        std::string{standalone_maa},
        "*** Loads ***\n0,1\n",
        "*** Loads ***\n3,1\nw1b,0,5,30,200\nw1c,1,2,-150\nw1e1,2,1,2,3,4\n");

    const auto model = qmmana::parse_maa(input).model;

    ASSERT_EQ(model.loads.size(), 3U);
    EXPECT_EQ(model.loads[0].type, 0);
    EXPECT_DOUBLE_EQ(model.loads[0].a[0], 5.0);
    EXPECT_DOUBLE_EQ(model.loads[0].b[0], 30.0);
    EXPECT_DOUBLE_EQ(model.loads[0].a[1], 200.0);
    EXPECT_EQ(model.loads[1].type, 1);
    EXPECT_DOUBLE_EQ(model.loads[1].a[0], 2.0);
    EXPECT_DOUBLE_EQ(model.loads[1].b[0], -150.0);
    EXPECT_EQ(model.loads[2].type, 2);
    EXPECT_EQ(model.loads[2].coefficient_count, 2U);
    EXPECT_DOUBLE_EQ(model.loads[2].a[0], 1.0);
    EXPECT_DOUBLE_EQ(model.loads[2].b[0], 2.0);
    EXPECT_DOUBLE_EQ(model.loads[2].a[1], 3.0);
    EXPECT_DOUBLE_EQ(model.loads[2].b[1], 4.0);
    EXPECT_EQ(model.loads[2].a[2], qmmana::missing_value);
    EXPECT_EQ(model.loads[2].b[2], qmmana::missing_value);
    EXPECT_EQ(qmmana::parse_maa(qmmana::serialize_maa(qmmana::parse_maa(input))).model, model);
}

TEST_P(SDomainMaaTerminator, StopsAtAnEmptyNumeratorWithoutCreatingAZeroCoefficient)
{
    const auto& sample = GetParam();
    const auto input = replace_once(
        std::string{standalone_maa}, "*** Loads ***\n0,1\n",
        "*** Loads ***\n1,1\n" + std::string{sample.definition} + '\n');

    const auto document = qmmana::parse_maa(input);

    ASSERT_EQ(document.model.loads.size(), 1U);
    const auto& load = document.model.loads.front();
    EXPECT_EQ(load.coefficient_count, sample.coefficient_count);
    EXPECT_EQ(load.a[sample.coefficient_count], qmmana::missing_value);
    EXPECT_EQ(load.b[sample.coefficient_count], qmmana::missing_value);
    EXPECT_EQ(qmmana::parse_maa(qmmana::serialize_maa(document)).model, document.model);
}

INSTANTIATE_TEST_SUITE_P(
    EmptyAndTrailing,
    SDomainMaaTerminator,
    testing::Values(SDomainTerminatorCase{"w1c,2,", 0}, SDomainTerminatorCase{"w1c,2,1,2,,", 1}));

TEST(MaaCodec, PreservesSpecialSegmentationModesAndDisabledRadius)
{
    const auto input = replace_once(
        std::string{standalone_maa},
        "1\n0,-5.1,0,0,5.1,0,0.001,20\n",
        "4\n0,-5.1,0,0,5.1,0,0.001,0\n"
        "1,-5,0,1,5,0,0.001,-1\n"
        "2,-5,0,2,5,0,0.001,400,40\n"
        "0,0,0,0,0,0,0,-2\n");

    const auto model = qmmana::parse_maa(input).model;

    ASSERT_EQ(model.wires.size(), 4U);
    EXPECT_EQ(model.wires[0].segmentation, 0);
    EXPECT_EQ(model.wires[1].segmentation, -1);
    EXPECT_EQ(model.wires[2].segmentation, -2144861808);
    EXPECT_EQ(model.wires[3].segmentation, -2);
    EXPECT_DOUBLE_EQ(model.wires[3].radius_m, 0.0);
    EXPECT_TRUE(qmmana::validate_antenna_model(model, qmmana::ValidationMode::calculation).empty());
}

TEST(MaaCodec, ReadsStackCountsAndOffsetsWithoutExpandingGeometry)
{
    const auto input = replace_once(
        std::string{standalone_maa}, "1\n0,-5.1", "1,2,3,4.5,6.5,2\n0,-5.1");

    const auto model = qmmana::parse_maa(input).model;

    ASSERT_EQ(model.wires.size(), 1U);
    EXPECT_EQ(model.stack.horizontal_count, 2);
    EXPECT_EQ(model.stack.vertical_count, 3);
    EXPECT_DOUBLE_EQ(model.stack.horizontal_spacing_m, 4.5);
    EXPECT_DOUBLE_EQ(model.stack.vertical_spacing_m, 6.5);
    EXPECT_EQ(model.stack.vertical_direction, 2);
}

TEST(MaaCodec, AcceptsTheMaximumWireCountAndOneBasedReferenceToTheLastWire)
{
    std::string wires = "512\n";

    for (std::size_t index = 0; index < 512; ++index)
    {
        wires += "0,-5.1,0,0,5.1,0,0.001,20\n";
    }

    auto input = replace_once(
        std::string{standalone_maa}, "1\n0,-5.1,0,0,5.1,0,0.001,20\n", wires);
    input = replace_once(input, "w1c,0,1", "w512c,0,1");
    qmmana::MaaDocument target;

    qmmana::load_maa_document(target, input);

    EXPECT_EQ(target.model.wires.size(), 512U);
    ASSERT_EQ(target.model.sources.size(), 1U);
    EXPECT_EQ(target.model.sources.front().position, "w512c");
}

TEST(MaaCodec, NormalizesCompositeRemainderAndInheritedRadii)
{
    auto input = replace_once(std::string{standalone_maa}, "0.001,20", "-0.001,-1");
    input += "$$$ Composite wires $$$\n1\n-0.001,0,2,0,3,0.002,4,0\n";

    const auto document = qmmana::parse_maa(input);

    ASSERT_EQ(document.model.composite_wires.size(), 1U);
    const auto& composite = document.model.composite_wires.front();
    EXPECT_DOUBLE_EQ(composite.reference_radius_m, -0.001);
    ASSERT_EQ(composite.sections.size(), 3U);
    EXPECT_EQ(composite.sections[0], (qmmana::CompositeSection{2, 0.0008}));
    EXPECT_EQ(composite.sections[1], (qmmana::CompositeSection{3, 0.002}));
    EXPECT_EQ(composite.sections[2], (qmmana::CompositeSection{99999.9, 0.002}));
    EXPECT_EQ(qmmana::parse_maa(qmmana::serialize_maa(document)).model, document.model);
}

TEST_P(CompositeMaaTerminator, DistinguishesAnEmptyLengthFromALiteralZero)
{
    const auto& sample = GetParam();
    auto input = replace_once(std::string{standalone_maa}, "0.001,20", "-0.001,-1");
    input += "$$$ Composite wires $$$\n1\n" + std::string{sample.definition} + '\n';

    const auto document = qmmana::parse_maa(input);

    ASSERT_EQ(document.model.composite_wires.size(), 1U);
    const auto& sections = document.model.composite_wires.front().sections;
    ASSERT_EQ(sections.size(), 1U);
    EXPECT_DOUBLE_EQ(sections.front().length_m, 99999.9);
    EXPECT_DOUBLE_EQ(sections.front().radius_m, sample.expected_radius_m);
    EXPECT_EQ(qmmana::parse_maa(qmmana::serialize_maa(document)).model, document.model);
}

INSTANTIATE_TEST_SUITE_P(
    LegacyLengthDefaults,
    CompositeMaaTerminator,
    testing::Values(CompositeTerminatorCase{"-0.001,0,,", 0.007}, CompositeTerminatorCase{"-0.001,0,0,0", 0.0008}));

TEST_P(CompositeMaaFlags, PreservesExpansionAndTaperFlags)
{
    auto input = replace_once(std::string{standalone_maa}, "0.001,20", "-0.001,-1");
    input += "$$$ Composite wires $$$\n1\n-0.001," + std::to_string(GetParam()) + ",2,0.002,4,0.001\n";

    const auto document = qmmana::parse_maa(input);

    ASSERT_EQ(document.model.composite_wires.size(), 1U);
    EXPECT_EQ(document.model.composite_wires.front().type, GetParam());
    EXPECT_EQ(qmmana::parse_maa(qmmana::serialize_maa(document)).model, document.model);
}

INSTANTIATE_TEST_SUITE_P(AllDocumentedFlags, CompositeMaaFlags, testing::Values(0, 1, 2, 3));

TEST(MaaCodec, PreservesArithmeticSpellingsUntilTheNumericValueChanges)
{
    const auto input = replace_once(
        std::string{standalone_maa}, "0,-5.1,0,0,5.1,0,0.001,20", "0,0-5.1,0,0,5+0.1,0,1e-3,10*2");
    auto document = qmmana::parse_maa(input);

    const auto preserved = qmmana::serialize_maa(document);
    EXPECT_NE(preserved.find("0-5.1"), std::string::npos);
    EXPECT_NE(preserved.find("5+0.1"), std::string::npos);
    EXPECT_NE(preserved.find("10*2"), std::string::npos);

    document.model.wires.front().y2_m = 6.25;
    const auto changed = qmmana::serialize_maa(document);
    EXPECT_EQ(changed.find("5+0.1"), std::string::npos);
    EXPECT_EQ(qmmana::parse_maa(changed).model, document.model);
}

TEST(MaaCodec, PreservesTheColumnOfAnEmptyNumericFieldThatMeansZero)
{
    const auto input = replace_once(std::string{standalone_maa}, "0,-5.1,0,0,5.1", ",-5.1,0,0,5.1");

    const auto document = qmmana::parse_maa(input);

    ASSERT_EQ(document.model.wires.size(), 1U);
    EXPECT_DOUBLE_EQ(document.model.wires.front().x1_m, 0.0);
    EXPECT_EQ(qmmana::parse_maa(qmmana::serialize_maa(document)).model, document.model);
}

TEST(MaaCodec, PreservesAnEmptyCountFieldThatMeansZero)
{
    const auto input = replace_once(std::string{standalone_maa}, "*** Loads ***\n0,1\n", "*** Loads ***\n,1\n");

    const auto document = qmmana::parse_maa(input);

    EXPECT_TRUE(document.model.loads.empty());
    EXPECT_TRUE(document.model.loads_enabled);
    EXPECT_EQ(qmmana::parse_maa(qmmana::serialize_maa(document)).model, document.model);
}

TEST(MaaCodec, UsesExplicitWavelengthContextForRExpressions)
{
    const auto input = replace_once(std::string{standalone_maa}, "0,-5.1,0,0,5.1,0", "0,0-R/4,0,0,R/4,0");
    qmmana::MaaReadOptions options;
    options.expressions.wavelength_m = 20.0;

    const auto document = qmmana::parse_maa(input, options);

    ASSERT_EQ(document.model.wires.size(), 1U);
    EXPECT_DOUBLE_EQ(document.model.wires.front().y1_m, -5.0);
    EXPECT_DOUBLE_EQ(document.model.wires.front().y2_m, 5.0);
    EXPECT_EQ(qmmana::parse_maa(qmmana::serialize_maa(document), options).model, document.model);
}

TEST(MaaCodec, AppliesLegacyRoundingAndOptionalSegmentationDefaults)
{
    const auto input = replace_once(std::string{standalone_maa}, "400,40,2,1", "-399.5,-39.5,4");

    const auto model = qmmana::parse_maa(input).model;

    EXPECT_EQ(model.segmentation.dm1, 400);
    EXPECT_EQ(model.segmentation.dm2, 40);
    EXPECT_DOUBLE_EQ(model.segmentation.growth, 2.0);
    EXPECT_EQ(model.segmentation.end_count, 1);
}

TEST(MaaCodec, KeepsExternalGroundSettingsAndDefaultsForMissingEnvironmentTail)
{
    const auto input = replace_once(std::string{standalone_maa}, "0,0,0,50,120,60,0", "2,12");
    qmmana::MaaReadOptions options;
    options.environment.media = {qmmana::GroundMedium{13, 0.005, 100, 2}};
    options.environment.radial_count = 0;
    options.environment.radial_radius_m = 0;
    options.environment.pulse_limit = 2048;

    const auto document = qmmana::parse_maa(input, options);

    const auto& environment = document.model.environment;
    EXPECT_EQ(environment.media, options.environment.media);
    EXPECT_EQ(environment.radial_count, 0);
    EXPECT_DOUBLE_EQ(environment.radial_radius_m, 0.0);
    EXPECT_EQ(environment.pulse_limit, 2048);
    EXPECT_DOUBLE_EQ(environment.reference_resistance_ohm, 50.0);
    EXPECT_DOUBLE_EQ(environment.reference_reactance_ohm, 0.0);
    EXPECT_EQ(environment.back_azimuth_deg, 120);
    EXPECT_EQ(environment.back_elevation_deg, 60);
    EXPECT_EQ(qmmana::parse_maa(qmmana::serialize_maa(document), options).model, document.model);
}

TEST(MaaCodec, AnEmptyWireLossFieldIgnoresTheRemainingLegacyEnvironmentTail)
{
    const auto input = replace_once(std::string{standalone_maa}, "0,0,0,50,120,60,0", "2,12,,75,90,40,-15");

    const auto environment = qmmana::parse_maa(input).model.environment;

    EXPECT_EQ(environment.type, 2);
    EXPECT_DOUBLE_EQ(environment.height_m, 12.0);
    EXPECT_EQ(environment.wire_loss, 0);
    EXPECT_DOUBLE_EQ(environment.reference_resistance_ohm, 50.0);
    EXPECT_DOUBLE_EQ(environment.reference_reactance_ohm, 0.0);
    EXPECT_EQ(environment.back_azimuth_deg, 120);
    EXPECT_EQ(environment.back_elevation_deg, 60);
}

TEST(MaaCodec, WritesAnEditedEnvironmentTailAfterReadingAnEmptyWireLossField)
{
    const auto input = replace_once(std::string{standalone_maa}, "0,0,0,50,120,60,0", "2,12,,75,90,40,-15");
    auto document = qmmana::parse_maa(input);
    document.model.environment.reference_resistance_ohm = 75;
    document.model.environment.reference_reactance_ohm = -15;
    document.model.environment.back_azimuth_deg = 90;
    document.model.environment.back_elevation_deg = 40;

    EXPECT_EQ(qmmana::parse_maa(qmmana::serialize_maa(document)).model, document.model);
}

TEST(MaaCodec, TreatsEverythingAfterCommentMarkerAsCommentText)
{
    const std::string comment = "first\n* literal marker\n$$$ not a composite section\n### literal marker\n\n";
    const auto document = qmmana::parse_maa(std::string{standalone_maa} + "### Comments ###\n" + comment);

    EXPECT_EQ(document.model.comments, comment);
    EXPECT_EQ(qmmana::parse_maa(qmmana::serialize_maa(document)).model.comments, comment);
}

TEST(MaaCodec, ReadsCrLfAndLfAndWritesTheSelectedLineEnding)
{
    std::string crlf_input;

    for (const char character : standalone_maa)
    {
        if (character == '\n')
        {
            crlf_input += '\r';
        }

        crlf_input += character;
    }

    const auto document = qmmana::parse_maa(standalone_maa);

    EXPECT_EQ(qmmana::parse_maa(crlf_input).model, document.model);
    const auto crlf_output = qmmana::serialize_maa(document);
    EXPECT_NE(crlf_output.find("\r\n"), std::string::npos);
    qmmana::MaaWriteOptions options;
    options.line_ending = qmmana::MaaLineEnding::lf;
    const auto lf_output = qmmana::serialize_maa(document, options);
    EXPECT_EQ(lf_output.find('\r'), std::string::npos);
    EXPECT_EQ(qmmana::parse_maa(lf_output).model, document.model);
}

TEST(MaaCodec, AcceptsUtf8BomAndPreservesUnicodeWithoutWritingABom)
{
    auto input = replace_once(std::string{standalone_maa}, "Standalone codec contract", "Антенна");
    input += "### Comments ###\nКомментарий\n";
    qmmana::MaaReadOptions read_options;
    read_options.encoding = qmmana::MaaTextEncoding::utf8;

    const auto document = qmmana::parse_maa(std::string{"\xEF\xBB\xBF"} + input, read_options);

    EXPECT_EQ(document.model.name, "Антенна");
    EXPECT_EQ(document.model.comments, "Комментарий\n");
    qmmana::MaaWriteOptions write_options;
    write_options.encoding = qmmana::MaaTextEncoding::utf8;
    const auto output = qmmana::serialize_maa(document, write_options);
    EXPECT_FALSE(output.starts_with("\xEF\xBB\xBF"));
    EXPECT_EQ(qmmana::parse_maa(output, read_options).model, document.model);
}

TEST(MaaCodec, PreservesLegacyTextBytesWhenEncodingIsExplicitlyOpaque)
{
    const std::string legacy_name{"\xC0\xED\xF2\xE5\xED\xED\xE0"};
    const auto input = replace_once(std::string{standalone_maa}, "Standalone codec contract", legacy_name);

    const auto document = qmmana::parse_maa(input);

    EXPECT_EQ(document.model.name, legacy_name);
    EXPECT_EQ(qmmana::parse_maa(qmmana::serialize_maa(document)).model.name, legacy_name);
    qmmana::MaaReadOptions strict_utf8;
    strict_utf8.encoding = qmmana::MaaTextEncoding::utf8;
    try
    {
        static_cast<void>(qmmana::parse_maa(input, strict_utf8));
        FAIL() << "Legacy single-byte text is not UTF-8";
    }
    catch (const qmmana::MaaError& error)
    {
        EXPECT_EQ(error.code(), qmmana::MaaErrorCode::invalid_text);
    }
}

TEST_P(InvalidMaa, RejectsInputWithADiagnosticInsteadOfReturningPartialData)
{
    const auto& sample = GetParam();

    try
    {
        static_cast<void>(qmmana::parse_maa(sample.text));
        FAIL() << "Malformed input was accepted";
    }
    catch (const qmmana::MaaError& error)
    {
        EXPECT_EQ(error.code(), sample.expected_code);
        EXPECT_GT(error.line(), 0U);
        EXPECT_FALSE(error.field().empty());
    }
}

INSTANTIATE_TEST_SUITE_P(
    MalformedDocuments,
    InvalidMaa,
    testing::Values(
        InvalidMaaCase{"", qmmana::MaaErrorCode::invalid_syntax},
        InvalidMaaCase{"name\n*\n14.15\n", qmmana::MaaErrorCode::invalid_syntax},
        InvalidMaaCase{
            replace_once(std::string{standalone_maa}, "14.15", "14.15oops"),
            qmmana::MaaErrorCode::invalid_syntax},
        InvalidMaaCase{
            replace_once(std::string{standalone_maa}, "0,-5.1,0,0,5.1,0,0.001,20", "0,-5.1,0"),
            qmmana::MaaErrorCode::invalid_syntax},
        InvalidMaaCase{
            replace_once(std::string{standalone_maa}, "1\n0,-5.1", "513\n0,-5.1"),
            qmmana::MaaErrorCode::limit_exceeded},
        InvalidMaaCase{
            replace_once(std::string{standalone_maa}, "*** Sources ***\n1,0", "*** Sources ***\n65,0"),
            qmmana::MaaErrorCode::limit_exceeded},
        InvalidMaaCase{
            replace_once(std::string{standalone_maa}, "*** Loads ***\n0,1", "*** Loads ***\n101,1"),
            qmmana::MaaErrorCode::limit_exceeded},
        InvalidMaaCase{
            replace_once(std::string{standalone_maa}, "*** Loads ***\n0,1\n", "*** Loads ***\n1,1\nw1c,3,1,2\n"),
            qmmana::MaaErrorCode::invalid_syntax},
        InvalidMaaCase{
            replace_once(std::string{standalone_maa}, "*** Loads ***\n0,1\n", "*** Loads ***\n1,1\nw1c,2,1,2,3\n"),
            qmmana::MaaErrorCode::invalid_syntax},
        InvalidMaaCase{
            std::string{standalone_maa} + "$$$ Composite wires $$$\n11\n",
            qmmana::MaaErrorCode::limit_exceeded}));

TEST(MaaCodec, RejectsEmbeddedNulAndUtf16RatherThanTruncatingText)
{
    auto embedded_nul = std::string{standalone_maa};
    embedded_nul[3] = '\0';

    for (const auto& input : {embedded_nul, std::string{"\xFF\xFE"} + std::string{standalone_maa}})
    {
        try
        {
            static_cast<void>(qmmana::parse_maa(input));
            FAIL() << "Unsupported text encoding was accepted";
        }
        catch (const qmmana::MaaError& error)
        {
            EXPECT_EQ(error.code(), qmmana::MaaErrorCode::invalid_text);
        }
    }
}

TEST(MaaCodec, FailedSyntaxOrModelValidationLeavesTheWholeDocumentUnchanged)
{
    auto target = qmmana::parse_maa(std::string{standalone_maa} + "### Comments ###\nKeep this document\n");
    const auto previous = target;

    EXPECT_THROW(qmmana::load_maa_document(target, "truncated\n"), qmmana::MaaError);
    EXPECT_EQ(target, previous);

    const auto bad_reference = replace_once(std::string{standalone_maa}, "w1c,0,1", "w2c,0,1");
    try
    {
        qmmana::load_maa_document(target, bad_reference);
        FAIL() << "An out-of-range wire reference was applied";
    }
    catch (const qmmana::MaaError& error)
    {
        EXPECT_EQ(error.code(), qmmana::MaaErrorCode::invalid_model);
    }

    EXPECT_EQ(target, previous);

    const auto replacement = replace_once(std::string{standalone_maa}, "14.15", "28.5");
    qmmana::load_maa_document(target, replacement);
    EXPECT_EQ(target, qmmana::parse_maa(replacement));
}

TEST(MaaCodec, SeparatesFileParsingFromCalculationGeometryValidation)
{
    const auto input = replace_once(
        std::string{standalone_maa}, "0,-5.1,0,0,5.1,0,0.001,20", "0,0,0,0,0,0,0.001,20");

    const auto document = qmmana::parse_maa(input);

    EXPECT_TRUE(qmmana::validate_antenna_model(document.model, qmmana::ValidationMode::document).empty());
    EXPECT_FALSE(qmmana::validate_antenna_model(document.model, qmmana::ValidationMode::calculation).empty());
}

TEST(MaaCodec, RejectsSerializationOfAnInvalidModel)
{
    auto document = qmmana::parse_maa(standalone_maa);
    document.model.sources.front().position = "w2c";

    try
    {
        static_cast<void>(qmmana::serialize_maa(document));
        FAIL() << "Invalid model was serialized";
    }
    catch (const qmmana::MaaError& error)
    {
        EXPECT_EQ(error.code(), qmmana::MaaErrorCode::invalid_model);
        EXPECT_EQ(error.line(), 0U);
        EXPECT_FALSE(error.field().empty());
    }
}

TEST_P(NonrepresentableMaa, RejectsSerializationInsteadOfSilentlyLosingEditedValues)
{
    auto document = qmmana::parse_maa(standalone_maa);
    switch (GetParam())
    {
    case NonrepresentableEdit::inactive_stack_spacing:
        document.model.stack.horizontal_spacing_m += 1;
        break;
    case NonrepresentableEdit::design_frequency_with_stale_spacing:
        document.model.frequency_mhz *= 2;
        break;
    case NonrepresentableEdit::composite_remainder:
        document.model.composite_wires.push_back({-0.001, 0, {{1, 0.001}}});
        break;
    case NonrepresentableEdit::unused_load_coefficient:
    {
        qmmana::Load load;
        load.position = "w1c";
        load.type = 1;
        load.a[0] = 2;
        load.b[0] = 3;
        load.a[1] = 17;
        document.model.loads.push_back(load);
        break;
    }

    case NonrepresentableEdit::carriage_return_in_comments:
        document.model.comments = "first\r\nsecond\n";
        break;
    }

    try
    {
        static_cast<void>(qmmana::serialize_maa(document));
        FAIL() << "Serialization would discard an edited model value";
    }
    catch (const qmmana::MaaError& error)
    {
        EXPECT_EQ(error.code(), qmmana::MaaErrorCode::invalid_model);
        EXPECT_EQ(error.line(), 0U);
        EXPECT_FALSE(error.field().empty());
    }
}

INSTANTIATE_TEST_SUITE_P(
    FormatLimits,
    NonrepresentableMaa,
    testing::Values(
        NonrepresentableEdit::inactive_stack_spacing,
        NonrepresentableEdit::design_frequency_with_stale_spacing,
        NonrepresentableEdit::composite_remainder,
        NonrepresentableEdit::unused_load_coefficient,
        NonrepresentableEdit::carriage_return_in_comments));

} // namespace
