#include <qmmana/io/field_csv.h>

#include <cmath>
#include <limits>
#include <locale>
#include <numbers>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace qmmana
{
namespace
{

std::ostringstream csv_stream()
{
    std::ostringstream csv;
    csv.imbue(std::locale::classic());
    csv.precision(std::numeric_limits<double>::max_digits10);
    return csv;
}

void write_numbers(std::ostream& output, std::span<const double> values)
{
    for (std::size_t column = 0; column < values.size(); ++column)
    {
        const double value = values[column];

        if (!std::isfinite(value))
            throw std::invalid_argument("Field CSV requires finite values");

        if (column > 0)
            output << ',';

        output << value;
    }
}

void write_complex(std::ostream& output, std::complex<double> value)
{
    const double phase_deg = value == std::complex<double>{}
        ? 0.0 : std::arg(value) * (180.0 / std::numbers::pi);
    const std::array values{value.real(), value.imag(), std::abs(value), phase_deg};
    write_numbers(output, values);
}

} // namespace

std::string serialize_current_csv(std::span<const PulseCurrent> pulses)
{
    if (pulses.empty())
        throw std::invalid_argument("Current CSV requires complex pulse currents");

    auto csv = csv_stream();
    csv << "WIRE,PULSE,X(m),Y(m),Z(m),REAL(A),IMAGINARY(A),MAGNITUDE(A),PHASE(DEG)\n";

    for (std::size_t index = 0; index < pulses.size(); ++index)
    {
        const auto& pulse = pulses[index];

        if (pulse.wire_number < 1)
            throw std::invalid_argument("Current CSV requires one-based wire numbers");

        csv << pulse.wire_number << ',' << index + 1 << ',';
        write_numbers(csv, pulse.position_m);
        csv << ',';
        write_complex(csv, pulse.amperes);
        csv << '\n';
    }

    return std::move(csv).str();
}

std::string serialize_near_field_csv(
    std::span<const NearFieldPoint> points,
    std::span<const std::array<std::complex<double>, 3>> samples)
{
    if (points.empty() || points.size() != samples.size())
        throw std::invalid_argument("Near-field CSV requires a result for each requested point");

    const auto& first = points.front();

    if (!std::isfinite(first.power_w) || first.power_w <= 0)
        throw std::invalid_argument("Near-field CSV requires positive finite power");

    const auto units = first.magnetic ? "AT/m" : "V/m";
    constexpr std::string_view components = "XYZ";
    auto csv = csv_stream();
    csv << "X(m),Y(m),Z(m),VECTOR,REAL(" << units << "),IMAGINARY(" << units
        << "),MAGNITUDE(" << units << "),PHASE(DEG)\n";

    for (std::size_t row = 0; row < points.size(); ++row)
    {
        const auto& point = points[row];

        if (point.magnetic != first.magnetic || point.power_w != first.power_w)
            throw std::invalid_argument("Near-field CSV requires the same field type and power for all points");

        for (std::size_t component = 0; component < components.size(); ++component)
        {
            write_numbers(csv, point.position_m);
            csv << ',' << components[component] << ',';
            write_complex(csv, samples[row][component]);
            csv << '\n';
        }
    }

    return std::move(csv).str();
}

std::string serialize_far_field_csv(
    std::span<const FarFieldDirection> directions,
    std::span<const std::array<double, 3>> samples)
{
    if (directions.empty() || directions.size() != samples.size())
        throw std::invalid_argument("Far-field CSV requires a result for each requested direction");

    auto csv = csv_stream();
    csv << "ZENITH(DEG),AZIMUTH(DEG),VERT(dBi),HORI(dBi),TOTAL(dBi)\n";

    for (std::size_t row = 0; row < directions.size(); ++row)
    {
        const auto& direction = directions[row];
        const auto& sample = samples[row];
        const std::array cells{direction.zenith_deg, direction.azimuth_deg, sample[0], sample[1], sample[2]};
        write_numbers(csv, cells);
        csv << '\n';
    }

    return std::move(csv).str();
}

} // namespace qmmana
