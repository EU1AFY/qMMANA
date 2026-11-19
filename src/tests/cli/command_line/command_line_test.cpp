#include "invalid_command_line.h"
#include "comma_decimal_point.h"

#include "command_line.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <initializer_list>
#include <locale>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace
{

struct CommandResult
{
    int exit_code;
    std::string output;
    std::string errors;
};

CommandResult invoke(std::initializer_list<std::string_view> arguments)
{
    std::ostringstream output;
    std::ostringstream errors;
    const int code = qmmana::cli::run(
        {arguments.begin(), arguments.size()}, output, errors);
    return {code, output.str(), errors.str()};
}

std::optional<double> numeric_output(const std::string& text)
{
    std::istringstream input{text};
    input.imbue(std::locale::classic());
    double number = 0.0;

    if (!(input >> number))
    {
        return std::nullopt;
    }

    input >> std::ws;

    if (!input.eof())
    {
        return std::nullopt;
    }

    return number;
}

void expect_successful_ratio(const CommandResult& result, double expected)
{
    ASSERT_EQ(result.exit_code, 0) << result.errors;
    EXPECT_TRUE(result.errors.empty()) << result.errors;
    const auto value = numeric_output(result.output);
    ASSERT_TRUE(value.has_value()) << result.output;
    EXPECT_NEAR(*value, expected, 1.0e-12);
}

TEST(CommandLine, CalculatesWithDefaultFiftyOhmReference)
{
    expect_successful_ratio(invoke({"--swr", "100", "0"}), 2.0);
}

TEST(CommandLine, UsesBothComponentsOfExplicitReference)
{
    expect_successful_ratio(invoke({"--swr", "75", "-30", "75", "-30"}), 1.0);
}

TEST(CommandLine, AcceptsLeadingPlusAndScientificNotation)
{
    expect_successful_ratio(invoke({"--swr", "+1e2", "-0"}), 2.0);
}

TEST(CommandLine, ReportsShortCircuitAsLegacySaturationValue)
{
    expect_successful_ratio(invoke({"--swr", "0", "0"}), 99999.9);
}

TEST(CommandLine, EmptyArgumentsShowUsageWithoutError)
{
    const auto result = invoke({});

    EXPECT_EQ(result.exit_code, 0);
    EXPECT_TRUE(result.errors.empty());
    EXPECT_NE(result.output.find("--swr"), std::string::npos);
}

TEST(CommandLine, SolvesAnAntennaAndWritesRequestedFieldsAsJson)
{
    const auto result = invoke({"--solve", QMMANA_FIXTURE_DIR "/antennas/dipole_manual.maa",
                                "--far", "90", "0", "--currents", "--elevation", "10"});

    ASSERT_EQ(result.exit_code, 0) << result.errors;
    EXPECT_TRUE(result.errors.empty());
    EXPECT_TRUE(result.output.starts_with("{\"frequency_mhz\":"));
    EXPECT_NE(result.output.find("\"pulse_count\":19"), std::string::npos);
    EXPECT_NE(result.output.find("\"horizontal_elevation_deg\":10,"), std::string::npos);
    EXPECT_NE(result.output.find("\"currents\":[{"), std::string::npos);
    EXPECT_NE(result.output.find("\"far_field_dbi\":[["), std::string::npos);
}

TEST(CommandLine, EnforcesTheRequestedPulseLimit)
{
    constexpr std::string_view path = QMMANA_FIXTURE_DIR "/antennas/dipole_manual.maa";
    const auto too_small = invoke({"--solve", path, "--pulse-limit", "18"});
    const auto sufficient = invoke({"--solve", path, "--pulse-limit", "19"});

    EXPECT_EQ(too_small.exit_code, 2);
    EXPECT_TRUE(too_small.output.empty());
    EXPECT_NE(too_small.errors.find("MAX=18"), std::string::npos);
    ASSERT_EQ(sufficient.exit_code, 0) << sufficient.errors;
    EXPECT_NE(sufficient.output.find("\"pulse_count\":19,"), std::string::npos);
}

TEST(CommandLine, DoesNotPublishAnAntennaResultAfterAnInvalidFieldRequest)
{
    const auto result = invoke({"--solve", QMMANA_FIXTURE_DIR "/antennas/dipole_manual.maa",
                                "--far", "181", "0"});

    EXPECT_EQ(result.exit_code, 2);
    EXPECT_TRUE(result.output.empty());
    EXPECT_FALSE(result.errors.empty());
}

TEST(CommandLine, RejectsAnInvalidOptimizationSheetWithoutWritingOutput)
{
    const auto result = invoke({"--optimize", QMMANA_FIXTURE_DIR "/antennas/dipole_manual.maa"});

    EXPECT_EQ(result.exit_code, 2);
    EXPECT_TRUE(result.output.empty());
    EXPECT_NE(result.errors.find("Opt1.13"), std::string::npos);
}

TEST(CommandLine, OptimizesFrequencyAndCanExportTheBestMaaModel)
{
    constexpr std::string_view path = QMMANA_FIXTURE_DIR "/antennas/dipole_manual.maa";
    const auto result = invoke({"--optimize", path, "--frequency", "14.10", "14.30", "125",
                                "--pulse-limit", "64"});

    ASSERT_EQ(result.exit_code, 0) << result.errors;
    EXPECT_NE(result.output.find("\"evaluations\":2"), std::string::npos);
    EXPECT_NE(result.output.find("\"limit_reached\":false"), std::string::npos);
    EXPECT_NE(result.output.find("\"variable_values\":[14.275"), std::string::npos);
    EXPECT_NE(result.output.find("\"history\":[{"), std::string::npos);

    const auto model = invoke({"--optimize", path, "--frequency", "14.10", "14.30", "125", "--model"});

    ASSERT_EQ(model.exit_code, 0) << model.errors;
    EXPECT_TRUE(model.output.starts_with("D01 dipole manual uniform\n*\n14.275"));
}

TEST(CommandLine, ExportsMeasuredFrequenciesAndMatchedSwrAsCsv)
{
    const auto result = invoke({"--sweep", QMMANA_FIXTURE_DIR "/antennas/dipole_manual.maa",
                                "14.05", "14.15", "100", "--match-frequency", "14.15",
                                "--pulse-limit", "64"});

    ASSERT_EQ(result.exit_code, 0) << result.errors;
    std::istringstream csv(result.output);
    std::string row;
    ASSERT_TRUE(static_cast<bool>(std::getline(csv, row)));
    EXPECT_EQ(row, "frequency_mhz,resistance_ohm,reactance_ohm,swr,gain_dbi,front_to_back_db");
    ASSERT_TRUE(static_cast<bool>(std::getline(csv, row)));
    EXPECT_TRUE(row.starts_with("14.050,"));
    ASSERT_TRUE(static_cast<bool>(std::getline(csv, row)));
    std::replace(row.begin(), row.end(), ',', ' ');
    std::istringstream matched(row);
    matched.imbue(std::locale::classic());
    double frequency = 0.0;
    double resistance = 0.0;
    double reactance = 0.0;
    double swr = 0.0;
    ASSERT_TRUE(static_cast<bool>(matched >> frequency >> resistance >> reactance >> swr));
    EXPECT_DOUBLE_EQ(frequency, 14.15);
    EXPECT_NEAR(resistance, 69.54, 0.01);
    EXPECT_NEAR(reactance, -15.07, 0.01);
    EXPECT_NEAR(swr, 1.0, 1.0e-8);
    EXPECT_FALSE(static_cast<bool>(std::getline(csv, row)));
}

TEST(CommandLine, ReportsAnSwrIntervalClippedByTheMeasuredRange)
{
    const auto result = invoke({"--sweep", QMMANA_FIXTURE_DIR "/antennas/dipole_manual.maa",
                                "14.15", "14.16", "10", "--bandwidth", "100"});

    ASSERT_EQ(result.exit_code, 0) << result.errors;
    EXPECT_TRUE(result.output.starts_with("{\"minimum_frequency_mhz\":"));
    EXPECT_TRUE(result.output.ends_with("\"lower_crossing\":false,\"upper_crossing\":false}\n"));
}

TEST(CommandLine, MarksEstimatedSweepRowsAndMeasuredAnchorsInCsv)
{
    const auto result = invoke({"--sweep", QMMANA_FIXTURE_DIR "/antennas/dipole_manual.maa",
                                "13.95", "14.35", "200", "--approximate"});

    ASSERT_EQ(result.exit_code, 0) << result.errors;
    std::istringstream csv(result.output);
    std::string row;
    ASSERT_TRUE(static_cast<bool>(std::getline(csv, row)));
    EXPECT_TRUE(row.ends_with(",source"));
    ASSERT_TRUE(static_cast<bool>(std::getline(csv, row)));
    EXPECT_TRUE(row.starts_with("13.950,"));
    EXPECT_TRUE(row.ends_with(",measured"));
    ASSERT_TRUE(static_cast<bool>(std::getline(csv, row)));
    EXPECT_TRUE(row.starts_with("14.150,"));
    EXPECT_TRUE(row.ends_with(",estimated"));
    ASSERT_TRUE(static_cast<bool>(std::getline(csv, row)));
    EXPECT_TRUE(row.starts_with("14.350,"));
    EXPECT_TRUE(row.ends_with(",measured"));
    EXPECT_FALSE(static_cast<bool>(std::getline(csv, row)));
}

TEST_P(InvalidCommandLine, RejectsInputWithoutPublishingAResult)
{
    std::ostringstream output;
    std::ostringstream errors;

    const int code = qmmana::cli::run(GetParam(), output, errors);

    EXPECT_EQ(code, 2);
    EXPECT_TRUE(output.str().empty()) << output.str();
    EXPECT_FALSE(errors.str().empty());
}

INSTANTIATE_TEST_SUITE_P(
    InputContracts,
    InvalidCommandLine,
    testing::Values(
        Arguments{"--swr", "abc", "0"},
        Arguments{"--swr", "50ohm", "0"},
        Arguments{"--swr", "50,5", "0"},
        Arguments{"--swr", "", "0"},
        Arguments{"--swr", "+-50", "0"},
        Arguments{"--swr", "nan", "0"},
        Arguments{"--swr", "50", "inf"},
        Arguments{"--swr", "50", "0", "50", "trailing"},
        Arguments{"--swr", "1e309", "0"},
        Arguments{"--swr", "-1", "0"},
        Arguments{"--swr", "50", "0", "0", "0"},
        Arguments{"--swr", "50", "0", "-50", "0"},
        Arguments{"--swr", "1e-99", "0"},
        Arguments{"--swr", "50", "1e-99"},
        Arguments{"--swr", "50"},
        Arguments{"--swr", "50", "0", "75"},
        Arguments{"--swr", "50", "0", "75", "0", "extra"},
        Arguments{"--solve", QMMANA_FIXTURE_DIR "/antennas/dipole_manual.maa", "--pulse-limit"},
        Arguments{"--solve", QMMANA_FIXTURE_DIR "/antennas/dipole_manual.maa", "--pulse-limit", "0"},
        Arguments{"--solve", QMMANA_FIXTURE_DIR "/antennas/dipole_manual.maa", "--pulse-limit", "8193"},
        Arguments{"--solve", QMMANA_FIXTURE_DIR "/antennas/dipole_manual.maa", "--pulse-limit", "19.5"},
        Arguments{"--sweep", QMMANA_FIXTURE_DIR "/antennas/dipole_manual.maa", "14.15", "14.05", "100"},
        Arguments{"--sweep", QMMANA_FIXTURE_DIR "/antennas/dipole_manual.maa", "14.05", "14.15", "0"},
        Arguments{"--sweep", QMMANA_FIXTURE_DIR "/antennas/dipole_manual.maa", "14.05", "14.15", "100",
                  "--match-center", "--match-frequency", "14.15"},
        Arguments{"--unknown", "50", "0"}));

TEST(CommandLine, ReportsArithmeticOverflowSeparatelyFromInvalidInput)
{
    const auto result = invoke({"--swr", "1e308", "0"});

    EXPECT_EQ(result.exit_code, 3);
    EXPECT_TRUE(result.output.empty());
    EXPECT_FALSE(result.errors.empty());
}

TEST(CommandLine, WritesDecimalPointIndependentlyOfOutputStreamLocale)
{
    // std::locale owns the facet; the global locale remains unchanged.
    const std::locale comma_locale{std::locale::classic(), new CommaDecimalPoint};
    std::ostringstream output;
    output.imbue(comma_locale);
    std::ostringstream errors;
    const std::vector<std::string_view> arguments{"--swr", "75", "0"};

    const int code = qmmana::cli::run(arguments, output, errors);

    expect_successful_ratio({code, output.str(), errors.str()}, 1.5);
    EXPECT_NE(output.str().find('.'), std::string::npos);
    EXPECT_EQ(output.str().find(','), std::string::npos);
}

} // namespace
