#include "command_line.h"

#include <qmmana/core/frequency_sweep.h>
#include <qmmana/core/solver.h>
#include <qmmana/core/swr.h>
#include <qmmana/core/swr_bandwidth.h>
#include <qmmana/io/frequency_sweep_csv.h>
#include <qmmana/io/maa_codec.h>
#include <qmmana/io/mao_optimization.h>
#include <qmmana/version.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <locale>
#include <new>
#include <numeric>
#include <optional>
#include <ostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>

namespace qmmana::cli
{
namespace
{

constexpr std::string_view usage =
    "Usage:\n"
    "  qmmana_cli --swr <R> <X> [<R0> <X0>]\n"
    "  qmmana_cli --solve <model.maa> [--frequency MHz] [--pattern-step 1|2]\n"
    "      [--currents] [--pattern] [--elevation degrees] [--ground-medium epsilon sigma]\n"
    "      [--pulse-limit N] [--far zenith azimuth] [--near-e|--near-h x y z watts]\n"
    "  qmmana_cli --sweep <model.maa> <start_MHz> <stop_MHz> <step_kHz>\n"
    "      [--match-center | --match-frequency MHz] [--ground-medium epsilon sigma]\n"
    "      [--pulse-limit N] [--approximate] [--bandwidth max_swr]\n"
    "  qmmana_cli --optimize <optimization.mao> [--model] [--ground-medium epsilon sigma]\n"
    "      [--pulse-limit N]\n"
    "  qmmana_cli --optimize <model.maa> --frequency <min_MHz> <max_MHz> <step_kHz>\n"
    "      [--model] [--ground-medium epsilon sigma] [--pulse-limit N]\n"
    "  qmmana_cli --help\n"
    "  qmmana_cli --version\n"
    "\n"
    "Impedances are in ohms; default reference is 50 + j0.\n"
    "Use a decimal point; R >= 0, R0 > 0; all values must be finite.\n"
    "--solve runs MININEC and writes JSON. Angles are in degrees and positions in metres.\n"
    "--sweep writes CSV. With --bandwidth, it writes the SWR interval as JSON.\n"
    "--optimize writes JSON. With --model, it writes the best model as .maa text.\n"
    "--pulse-limit sets the maximum number of MININEC pulses.\n";

bool parse_number(std::string_view text, double& value)
{
    if (text.empty())
    {
        return false;
    }

    if (text.front() == '+')
    {
        text.remove_prefix(1);

        if (text.empty() || text.front() == '+' || text.front() == '-')
        {
            return false;
        }
    }

    const auto* const end = text.data() + text.size();
    const auto parsed =
        std::from_chars(text.data(), end, value, std::chars_format::general);
    return parsed.ec == std::errc{} && parsed.ptr == end && std::isfinite(value);
}

double read_number(std::span<const std::string_view>& arguments)
{
    double value = 0;

    if (arguments.empty() || !parse_number(arguments.front(), value))
    {
        throw std::invalid_argument("Expected a finite decimal number after a solver option");
    }

    arguments = arguments.subspan(1);
    return value;
}

void read_ground_medium(std::span<const std::string_view>& arguments, MaaReadOptions& options)
{
    auto& medium = options.environment.media.front();
    medium.relative_permittivity = read_number(arguments);
    medium.conductivity_s_per_m = read_number(arguments);
}

void read_pulse_limit(std::span<const std::string_view>& arguments, MaaReadOptions& options)
{
    if (!arguments.empty() && !arguments.front().empty())
    {
        const auto text = arguments.front();
        const auto* const end = text.data() + text.size();
        int limit = 0;
        const auto parsed = std::from_chars(text.data(), end, limit);

        if (parsed.ec == std::errc{} && parsed.ptr == end &&
            limit >= 1 && limit <= static_cast<int>(max_pulses))
        {
            options.environment.pulse_limit = limit;
            arguments = arguments.subspan(1);
            return;
        }
    }

    throw std::invalid_argument("--pulse-limit requires an integer from 1 to " + std::to_string(max_pulses));
}

int solver_error_status(SolverErrorCode code)
{
    return code == SolverErrorCode::numerical_failure || code == SolverErrorCode::insufficient_memory ? 3 : 2;
}

std::string read_model_file(std::string_view path, std::streamoff limit, std::string_view format)
{
    std::ifstream input(std::filesystem::path(path), std::ios::binary | std::ios::ate);

    if (!input)
        throw std::invalid_argument("Could not open model: " + std::string(path));
    const auto size = input.tellg();

    if (size < 0 || size > limit)
        throw std::invalid_argument("Invalid " + std::string(format) + " file size");
    std::string bytes(static_cast<std::size_t>(size), '\0');
    input.seekg(0);

    if (!input.read(bytes.data(), static_cast<std::streamsize>(bytes.size())))
    {
        throw std::invalid_argument("Could not read model: " + std::string(path));
    }

    return bytes;
}

std::string read_maa(std::string_view path)
{
    return read_model_file(path, 8 * 1024 * 1024, ".maa");
}

template<class Range, class WriteValue>
void json_array(std::ostream& output, const Range& range, WriteValue write_value)
{
    output << '[';
    bool first = true;

    for (const auto& value : range)
    {
        if (!first)
            output << ',';
        first = false;
        write_value(value);
    }

    output << ']';
}

std::string solver_json(const CalculationResult& result, bool currents, bool pattern)
{
    std::ostringstream json;
    json.imbue(std::locale::classic());
    json << std::setprecision(std::numeric_limits<double>::max_digits10)
         << "{\"frequency_mhz\":" << result.frequency_mhz
         << ",\"resistance_ohm\":" << *result.resistance_ohm
         << ",\"reactance_ohm\":" << *result.reactance_ohm
         << ",\"swr\":" << *result.swr << ",\"gain_dbi\":" << *result.gain_dbi
         << ",\"front_to_back_db\":" << *result.front_to_back_db
         << ",\"elevation_deg\":" << *result.elevation_deg
         << ",\"horizontal_elevation_deg\":" << result.horizontal_elevation_deg
         << ",\"accepted_power_w\":" << result.accepted_power_w
         << ",\"pulse_count\":" << result.pulses.size()
         << ",\"pattern_step_deg\":" << result.pattern_step_deg;
    const auto write_number = [&](auto value)
    {
        json << value;
    };

    const auto write_numbers = [&](const auto& array)
    {
        json_array(json, array, write_number);
    };

    const auto write_complex = [&](std::complex<double> value)
    {
        json << '[' << value.real() << ',' << value.imag() << ']';
    };

    if (currents)
    {
        json << ",\"currents\":";
        json_array(json, result.pulses, [&](const PulseCurrent& pulse)
        {
            json << "{\"wire\":" << pulse.wire_number << ",\"position_m\":";
            write_numbers(pulse.position_m);
            json << ",\"amperes\":";
            write_complex(pulse.amperes);
            json << '}';
        });
    }

    if (pattern)
    {
        json << ",\"horizontal_pattern_dbi\":";
        json_array(json, result.horizontal_pattern, write_numbers);
        json << ",\"vertical_pattern_dbi\":";
        json_array(json, result.vertical_pattern, write_numbers);
    }

    if (!result.far_field_dbi.empty())
    {
        json << ",\"far_field_dbi\":";
        json_array(json, result.far_field_dbi, write_numbers);
    }

    if (!result.near_field.empty())
    {
        json << ",\"near_field\":";
        json_array(json, result.near_field, [&](const auto& components)
        {
            json_array(json, components, write_complex);
        });
    }

    json << "}\n";
    return std::move(json).str();
}

int run_solver(std::span<const std::string_view> arguments, std::ostream& output, std::ostream& errors)
{
    try
    {
        if (arguments.empty())
            throw std::invalid_argument("--solve requires a .maa file");
        const auto path = arguments.front();
        arguments = arguments.subspan(1);
        CalculationParameters parameters;
        MaaReadOptions options;
        bool currents = false;
        bool pattern = false;

        while (!arguments.empty())
        {
            const auto option = arguments.front();
            arguments = arguments.subspan(1);

            if (option == "--frequency")
            {
                parameters.frequency_mhz = read_number(arguments);
            }
            else if (option == "--pattern-step")
            {
                const auto step = read_number(arguments);

                if (step != 1 && step != 2)
                    throw std::invalid_argument("Pattern step must be 1 or 2 degrees");
                parameters.pattern_step_deg = static_cast<int>(step);
            }
            else if (option == "--currents")
            {
                currents = true;
            }
            else if (option == "--pattern")
            {
                pattern = true;
            }
            else if (option == "--elevation")
            {
                parameters.horizontal_elevation_deg = read_number(arguments);
            }
            else if (option == "--ground-medium")
            {
                read_ground_medium(arguments, options);
            }
            else if (option == "--pulse-limit")
            {
                read_pulse_limit(arguments, options);
            }
            else if (option == "--far")
            {
                parameters.far_field.push_back({read_number(arguments), read_number(arguments)});
            }
            else if (option == "--near-e" || option == "--near-h")
            {
                NearFieldPoint point;

                for (auto& coordinate : point.position_m)
                    coordinate = read_number(arguments);

                point.power_w = read_number(arguments);
                point.magnetic = option == "--near-h";
                parameters.near_field.push_back(point);
            }
            else
            {
                throw std::invalid_argument("Unknown solver option: " + std::string(option));
            }
        }

        const auto model = parse_maa(read_maa(path), options).model;
        output << solver_json(calculate_antenna(model, parameters), currents, pattern);
        return 0;
    }
    catch (const SolverError& error)
    {
        errors << error.what() << '\n';
        return solver_error_status(error.code());
    }
    catch (const MaaError& error)
    {
        errors << error.what() << '\n';
        return 2;
    }
    catch (const std::invalid_argument& error)
    {
        errors << error.what() << '\n';
        return 2;
    }
    catch (const std::bad_alloc&)
    {
        errors << "Insufficient memory for MININEC calculation\n";
        return 3;
    }
}

std::string bandwidth_json(std::span<const FrequencySweepPoint> points, double max_swr)
{
    const auto bandwidth = find_swr_bandwidth(points, max_swr);
    if (!bandwidth)
        return "null\n";

    std::ostringstream json;
    json.imbue(std::locale::classic());
    json << std::setprecision(std::numeric_limits<double>::max_digits10) << std::boolalpha
         << "{\"minimum_frequency_mhz\":" << bandwidth->minimum_frequency_mhz
         << ",\"minimum_swr\":" << bandwidth->minimum_swr
         << ",\"lower_frequency_mhz\":" << bandwidth->lower_frequency_mhz
         << ",\"upper_frequency_mhz\":" << bandwidth->upper_frequency_mhz
         << ",\"lower_crossing\":" << bandwidth->lower_crossing
         << ",\"upper_crossing\":" << bandwidth->upper_crossing;
    if (std::ranges::any_of(points, &FrequencySweepPoint::estimated))
        json << ",\"includes_estimated_points\":true";
    json << "}\n";
    return std::move(json).str();
}

int run_sweep(std::span<const std::string_view> arguments, std::ostream& output, std::ostream& errors)
{
    try
    {
        if (arguments.size() < 4)
            throw std::invalid_argument("--sweep requires a .maa file, start/stop in MHz and step in kHz");

        const auto path = arguments.front();
        arguments = arguments.subspan(1);
        FrequencySweepParameters sweep;
        sweep.start_mhz = read_number(arguments);
        sweep.stop_mhz = read_number(arguments);
        sweep.step_mhz = read_number(arguments) / 1000.0;
        MaaReadOptions options;
        std::optional<double> max_swr;

        while (!arguments.empty())
        {
            const auto option = arguments.front();
            arguments = arguments.subspan(1);

            if (option == "--match-center" || option == "--match-frequency")
            {
                if (sweep.matching_frequency_mhz)
                    throw std::invalid_argument("Specify only one matching frequency option");

                sweep.matching_frequency_mhz = option == "--match-center"
                    ? std::round(std::midpoint(sweep.start_mhz, sweep.stop_mhz) * 1000.0) / 1000.0
                    : read_number(arguments);
            }
            else if (option == "--ground-medium")
            {
                read_ground_medium(arguments, options);
            }
            else if (option == "--pulse-limit")
            {
                read_pulse_limit(arguments, options);
            }
            else if (option == "--bandwidth")
            {
                max_swr = read_number(arguments);
                if (*max_swr < 1.0)
                    throw std::invalid_argument("Bandwidth SWR limit must be at least 1");
            }
            else if (option == "--approximate")
            {
                sweep.approximate = true;
            }
            else
            {
                throw std::invalid_argument("Unknown sweep option: " + std::string(option));
            }
        }

        const auto model = parse_maa(read_maa(path), options).model;
        CalculationParameters parameters;
        parameters.pattern_step_deg = 1; // MMANA's frequency export uses CalCurrent.
        const auto points = calculate_frequency_sweep(model, sweep, parameters);
        output << (max_swr ? bandwidth_json(points, *max_swr)
                           : serialize_frequency_sweep_csv(points));
        return 0;
    }
    catch (const SolverError& error)
    {
        errors << error.what() << '\n';
        return solver_error_status(error.code());
    }
    catch (const MaaError& error)
    {
        errors << error.what() << '\n';
        return 2;
    }
    catch (const std::invalid_argument& error)
    {
        errors << error.what() << '\n';
        return 2;
    }
    catch (const std::bad_alloc&)
    {
        errors << "Insufficient memory for frequency sweep\n";
        return 3;
    }
}

int run_optimization(std::span<const std::string_view> arguments, std::ostream& output, std::ostream& errors)
{
    try
    {
        if (arguments.empty())
            throw std::invalid_argument("--optimize requires an Opt1.13 .mao file or a .maa file with --frequency");

        const auto path = arguments.front();
        arguments = arguments.subspan(1);
        MaaReadOptions options;
        bool write_model = false;
        std::optional<MaoVariable> frequency;

        while (!arguments.empty())
        {
            const auto option = arguments.front();
            arguments = arguments.subspan(1);

            if (option == "--ground-medium")
                read_ground_medium(arguments, options);
            else if (option == "--pulse-limit")
                read_pulse_limit(arguments, options);
            else if (option == "--model")
                write_model = true;
            else if (option == "--frequency")
            {
                if (frequency)
                    throw std::invalid_argument("Specify only one optimization frequency range");

                const double minimum = read_number(arguments);
                const double maximum = read_number(arguments);
                const double step = read_number(arguments) / 1000.0;
                if (minimum <= 0.0 || maximum <= minimum || step <= 0.0)
                    throw std::invalid_argument("Frequency optimization requires positive increasing bounds and a positive step");

                frequency = MaoVariable{.type = MaoVariableType::frequency,
                    .step = step, .maximum = maximum, .minimum = minimum};
            }
            else
                throw std::invalid_argument("Unknown optimization option: " + std::string(option));
        }

        MaoDocument document;
        if (frequency)
        {
            document.antenna.model = parse_maa(read_maa(path), options).model;
            document.variables.push_back(*frequency);
            document.targets.gain_weight = 0.0;
            document.targets.front_to_back_weight = 0.0;
            document.targets.reactance_weight = 50.0;
            document.two_degree_pattern = false;
        }
        else
        {
            const auto bytes = read_model_file(path, static_cast<std::streamoff>(legacy_binary_max_size), ".mao");
            document = parse_mao(bytes, options.environment);
        }

        auto result = optimize_mao(document);
        const auto& targets = result.document.targets;
        if (write_model)
        {
            auto& antenna = result.document.antenna;
            antenna.model.frequency_mhz = antenna.working_frequency_mhz;
            auto& stack = antenna.model.stack;
            if (stack.horizontal_count == 1 && stack.vertical_count == 1)
            {
                const double spacing = 299.8 / antenna.model.frequency_mhz;
                stack.horizontal_spacing_m = spacing;
                stack.vertical_spacing_m = spacing;
            }

            const MaaWriteOptions write_options{.line_ending = MaaLineEnding::lf};
            output << serialize_maa({.model = std::move(antenna.model), .expressions = {}}, write_options);
        }
        else
        {
            std::ostringstream json;
            json.imbue(std::locale::classic());
            json << std::setprecision(std::numeric_limits<double>::max_digits10) << std::boolalpha
                 << "{\"score\":" << targets.best_score << ",\"evaluations\":" << result.evaluations
                 << ",\"limit_reached\":" << result.limit_reached << ",\"variable_values\":";
            const auto write_values = [&](std::span<const double> values)
            {
                json_array(json, values.first(result.document.variables.size()), [&](double value) { json << value; });
            };
            write_values(targets.best_variable_values);
            json << ",\"history\":";
            json_array(json, result.document.history, [&](const MaoHistoryEntry& entry)
            {
                json << "{\"score\":" << entry.score << ",\"variable_values\":";
                write_values(entry.variable_values);
                json << '}';
            });
            const auto calculation = solver_json(result.calculation, false, false);
            json << ",\"calculation\":" << std::string_view(calculation).substr(0, calculation.size() - 1) << "}\n";
            output << json.str();
        }

        return 0;
    }
    catch (const SolverError& error)
    {
        errors << error.what() << '\n';
        return solver_error_status(error.code());
    }
    catch (const LegacyBinaryError& error)
    {
        errors << error.what() << '\n';
        return 2;
    }
    catch (const MaaError& error)
    {
        errors << error.what() << '\n';
        return 2;
    }
    catch (const std::invalid_argument& error)
    {
        errors << error.what() << '\n';
        return 2;
    }
    catch (const std::bad_alloc&)
    {
        errors << "Insufficient memory for antenna optimization\n";
        return 3;
    }
}

} // namespace

int run(
    std::span<const std::string_view> arguments,
    std::ostream& output,
    std::ostream& errors)
{
    if (arguments.empty() ||
        (arguments.size() == 1 &&
         (arguments.front() == "--help" || arguments.front() == "-h")))
    {
        output << usage;
        return 0;
    }

    if (arguments.size() == 1 && arguments.front() == "--version")
    {
        output << "qMMANA " << qmmana::version << '\n';
        return 0;
    }

    if (arguments.front() == "--solve")
        return run_solver(arguments.subspan(1), output, errors);

    if (arguments.front() == "--sweep")
        return run_sweep(arguments.subspan(1), output, errors);

    if (arguments.front() == "--optimize")
        return run_optimization(arguments.subspan(1), output, errors);

    if (arguments.front() != "--swr" ||
        (arguments.size() != 3 && arguments.size() != 5))
    {
        errors << "Invalid arguments.\n" << usage;
        return 2;
    }

    std::array<double, 4> values{0.0, 0.0, 50.0, 0.0};

    for (std::size_t index = 1; index < arguments.size(); ++index)
    {
        if (!parse_number(arguments[index], values[index - 1]))
        {
            errors << "Invalid number: " << arguments[index] << '\n';
            return 2;
        }
    }

    if (values[0] < 0.0 || values[2] <= 0.0)
    {
        errors << "Require R >= 0 and R0 > 0.\n";
        return 2;
    }

    const double ratio = calculate_swr(values[0], values[1], values[2], values[3]);

    if (ratio == missing_value)
    {
        errors << "SWR is unavailable for the reserved missing-data marker.\n";
        return 2;
    }

    if (!std::isfinite(ratio))
    {
        errors << "SWR cannot be calculated at this numeric range.\n";
        return 3;
    }

    std::ostringstream number;
    number.imbue(std::locale::classic());
    number << std::setprecision(std::numeric_limits<double>::max_digits10) << ratio;
    output << number.str() << '\n';
    return 0;
}

} // namespace qmmana::cli
