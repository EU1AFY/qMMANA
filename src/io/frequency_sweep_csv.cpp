#include <qmmana/io/frequency_sweep_csv.h>

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <limits>
#include <locale>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace qmmana
{
namespace
{

template<class Number>
void write_cell(std::ostream& output, const std::optional<Number>& value)
{
    output << ',';
    if (!value)
        return;

    if (!std::isfinite(*value))
        throw std::invalid_argument("Frequency sweep CSV requires finite values");

    output << std::setprecision(std::numeric_limits<Number>::max_digits10) << *value;
}

} // namespace

std::string serialize_frequency_sweep_csv(std::span<const FrequencySweepPoint> points)
{
    std::ostringstream csv;
    csv.imbue(std::locale::classic());
    const bool includes_estimates = std::ranges::any_of(points, &FrequencySweepPoint::estimated);
    csv << "frequency_mhz,resistance_ohm,reactance_ohm,swr,gain_dbi,front_to_back_db";
    if (includes_estimates)
        csv << ",source";
    csv << '\n';

    for (const auto& point : points)
    {
        if (!std::isfinite(point.frequency_mhz) || point.frequency_mhz <= 0.0)
            throw std::invalid_argument("Frequency sweep CSV requires positive finite frequencies");

        csv << std::fixed << std::setprecision(3) << point.frequency_mhz << std::defaultfloat;
        write_cell(csv, point.resistance_ohm);
        write_cell(csv, point.reactance_ohm);
        write_cell(csv, point.swr);
        write_cell(csv, point.gain_dbi);
        write_cell(csv, point.front_to_back_db);
        if (includes_estimates)
            csv << (point.estimated ? ",estimated" : ",measured");
        csv << '\n';
    }

    return std::move(csv).str();
}

} // namespace qmmana
