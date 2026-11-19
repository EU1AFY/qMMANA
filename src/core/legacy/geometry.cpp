// Copyright 1999-2013 Makoto Mori, Nobuyuki Oba.
// Calculation-only port of MMANA ComLib.cpp, GNU LGPL version 3 or later.
// Mesh generation follows the observed MMANA-GAL Basic segmentation rules.
#include "legacy.h"
#include "rounding.h"
#include <qmmana/core/swr.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <span>
#include <string_view>
#include <vector>

namespace qmmana::legacy
{
namespace
{
int checked_int(double value)
{
    if (!std::isfinite(value) || value < static_cast<double>(std::numeric_limits<int>::min())
        || value > static_cast<double>(std::numeric_limits<int>::max()))
    {
        throw GeometryError("Geometry integer exceeds its representable range.");
    }

    return static_cast<int>(value);
}

int checked_segments(double value)
{
    // Safety fix: do not let the legacy 16-bit mask wrap a huge segment count.
    if (value > PMAX + 2)
        throw GeometryError("Segment count exceeds the solver capacity.");

    return checked_int(value);
}

void require_geometry(bool condition, const char* message)
{
    if (!condition)
        throw GeometryError(message);
}

void validate_segmentation(const ANTDEF* ap)
{
    require_geometry(ap != nullptr, "Missing antenna geometry.");
    require_geometry(std::isfinite(ap->RMD) && ap->RMD > 0,
                     "Segmentation requires a positive finite wavelength.");
    require_geometry(ap->DM1 > 0 && ap->DM2 > 0 && ap->EC > 0
                     && std::isfinite(ap->SC) && ap->SC > 1.0 && ap->SC <= 3.0,
                     "Invalid automatic segmentation parameters.");
}

void validate_wire(const WDEF& wire)
{
    const std::array values{wire.X1, wire.Y1, wire.Z1, wire.X2,
                             wire.Y2, wire.Z2, wire.R};

    for (const double value : values)
    {
        require_geometry(std::isfinite(value), "Wire geometry must be finite.");
    }

    const double xx = wire.X2 - wire.X1;
    const double yy = wire.Y2 - wire.Y1;
    const double zz = wire.Z2 - wire.Z1;
    const double squared = xx*xx + yy*yy + zz*zz;
    require_geometry(std::isfinite(squared) && squared > 0,
                     "Active wire length must be positive and representable.");
}

} // namespace

void AddWZ(ANTDEF *ap, double x1, double y1, double z1, double x2, double y2, double z2, double R, int SEG, int wno)
{
    WZDEF    *wp;
    // Safety fix: capacity exhaustion used to silently discard generated wires.
    require_geometry(ap != nullptr && ap->wzmax >= 0 && ap->wzmax < WZMAX,
                     "Expanded wire count exceeds the geometry capacity.");
    require_geometry(wno >= 0 && wno < ap->wmax && SEG > 0 && SEG <= PMAX + 2,
                     "Invalid expanded wire reference or segment count.");
    WDEF input{x1, y1, z1, x2, y2, z2, R, SEG};
    validate_wire(input);
    require_geometry(R > 0, "Expanded wire radius must be positive.");
    {
        wp = &ap->wzdef[static_cast<std::size_t>(ap->wzmax)];
        ap->wzmax++;
        wp->X1 = x1;
        wp->Y1 = y1;
        wp->Z1 = z1;
        wp->X2 = x2;
        wp->Y2 = y2;
        wp->Z2 = z2;
        wp->R = R;
        wp->SEG = SEG;
        wp->Wno = wno;
        wp->SNo = 0;
        wp->PNo = 0;
        wp->SMax = 0;
    }
}

inline constexpr double DM2DEF = 0.85;

namespace
{
int even_segment_count(int count)
{
    return std::max(2, (count + 1) & ~1);
}

int uniform_segment_count(double requested, double length, double diameter)
{
    return even_segment_count(checked_segments(std::min(requested, length / diameter)));
}
} // namespace

int manual_segment_count(int requested, double length, double diameter, double frequency_mhz)
{
    const double wavelength = light_speed_m_mhz / (frequency_mhz == 0.0 ? 299.8 : frequency_mhz);
    // Basic uses two segments below one fifteenth of one percent of a wavelength.
    if (length < wavelength / 1500.0)
        return 2;

    int count = checked_segments(std::min(static_cast<double>(requested), length / diameter));
    // An odd quotient rounded up to an integer must not move the even segment count past Basic's cap.
    if ((count & 1) != 0 && std::fma(-static_cast<double>(count), diameter, length) < 0.0)
        --count;

    return even_segment_count(count);
}

namespace
{
double segmentation_wavelength(const ANTDEF& antenna)
{
    // RMD also serves the legacy composite-wire split and has already been rounded.
    const double frequency = antenna.cfq == 0.0 ? 299.8 : antenna.cfq;
    return light_speed_m_mhz / frequency;
}

void add_wire_span(ANTDEF& antenna, int index, const WDEF& wire,
                   double first, double last, int segments)
{
    AddWZ(&antenna,
          std::lerp(wire.X1, wire.X2, first), std::lerp(wire.Y1, wire.Y2, first), std::lerp(wire.Z1, wire.Z2, first),
          std::lerp(wire.X1, wire.X2, last), std::lerp(wire.Y1, wire.Y2, last), std::lerp(wire.Z1, wire.Z2, last),
          wire.R, segments, index);
}

double taper_fraction(double wavelength, int count, double density, double length)
{
    const double divisor = density * length;
    const double numerator = wavelength * count;
    const double ratio = numerator / divisor;
    const double error = std::fma(-ratio, divisor, numerator) + std::fma(wavelength, count, -numerator)
                       - ratio * std::fma(density, length, -divisor);
    return ratio + error / divisor;
}

void add_symmetric_spans(ANTDEF& antenna, int index, const WDEF& wire, double length, double wavelength,
                         double density, std::size_t edge_groups, int end_count,
                         double middle_length, int middle_count)
{
    using Point = std::array<double, 3>;
    Point current{wire.X1, wire.Y1, wire.Z1};
    const Point end{wire.X2, wire.Y2, wire.Z2};
    const Point delta{wire.X2 - wire.X1, wire.Y2 - wire.Y1, wire.Z2 - wire.Z1};
    const auto add_span = [&](const Point& next, int count)
    {
        AddWZ(&antenna, current[0], current[1], current[2], next[0], next[1], next[2], wire.R, count, index);
        current = next;
    };
    const auto add_taper_group = [&](double group_density, int count)
    {
        const double fraction = taper_fraction(wavelength, count, group_density, length);
        add_span({std::fma(delta[0], fraction, current[0]), std::fma(delta[1], fraction, current[1]),
                  std::fma(delta[2], fraction, current[2])}, count);
    };

    // Basic advances each boundary from the previous one, including across the middle span.
    for (std::size_t group = 0; group < edge_groups; ++group, density /= antenna.SC)
        add_taper_group(density, group == 0 ? end_count : 1);

    const double step = middle_length / middle_count;
    add_span({advance_coordinate(current[0], delta[0], step, middle_count, length),
              advance_coordinate(current[1], delta[1], step, middle_count, length),
              advance_coordinate(current[2], delta[2], step, middle_count, length)}, middle_count);

    for (std::size_t group = edge_groups; group > 1; --group)
    {
        density *= antenna.SC;
        add_taper_group(density, 1);
    }
    add_span(end, end_count);
}

void add_tapered_wire(ANTDEF& antenna, int index, const WDEF& wire, double length,
                      double wavelength, int requested_end_density, int requested_middle_density)
{
    const auto diameter = 2 * wire.R;
    const auto end_density = std::clamp(std::floor(wavelength / diameter), 1.0,
                                        static_cast<double>(requested_end_density));
    const auto pitch = wavelength / end_density;
    const int end_count = std::max(2, antenna.EC);
    const bool taper_start = wire.SEG != -3;
    const bool taper_end = wire.SEG != -2;
    const bool symmetric = taper_start && taper_end;
    const int tapered_ends = symmetric ? 2 : 1;
    const double density_growth = symmetric ? 2.0 : 1.25;
    const double first_group = taper_fraction(wavelength, end_count, end_density, 1.0);
    std::vector<double> edge;

    for (double middle_density = requested_middle_density;
         middle_density < end_density && first_group * tapered_ends < length;
         middle_density *= density_growth)
    {
        edge.assign({0.0, first_group});
        double edge_length = first_group;

        for (double density = end_density / antenna.SC; density > middle_density; density /= antenna.SC)
        {
            edge_length = advance_coordinate(edge_length, wavelength, 1.0, 1.0, density);
            if (edge_length * tapered_ends >= length)
                break;
            require_geometry(edge.size() < static_cast<std::size_t>(WZMAX),
                             "Taper subdivision exceeds the geometry capacity.");
            edge.push_back(edge_length);
        }

        const double middle_length = length - tapered_ends * edge_length;
        if (middle_length <= 0)
            continue;

        int middle_count = checked_segments(middle_length / (wavelength / middle_density));
        if (symmetric)
            middle_count &= ~1;
        if (middle_count == 0)
            continue;

        if (symmetric)
        {
            add_symmetric_spans(antenna, index, wire, length, wavelength, end_density,
                                edge.size() - 1, end_count, middle_length, middle_count);
            return;
        }

        // The one-sided spacing limit still uses the configured middle density after a retry.
        if ((middle_length / middle_count) * DM2DEF > wavelength / requested_middle_density)
            ++middle_count;

        if (taper_start)
        {
            for (std::size_t part = 1; part < edge.size(); ++part)
                add_wire_span(antenna, index, wire, edge[part - 1] / length, edge[part] / length,
                              part == 1 ? end_count : 1);
        }

        const double edge_fraction = edge_length / length;
        add_wire_span(antenna, index, wire, taper_start ? edge_fraction : 0.0,
                      taper_end ? 1.0 - edge_fraction : 1.0, middle_count);

        if (taper_end)
        {
            for (std::size_t part = edge.size() - 1; part > 0; --part)
                add_wire_span(antenna, index, wire, 1.0 - edge[part] / length,
                              1.0 - edge[part - 1] / length, part == 1 ? end_count : 1);
        }

        return;
    }

    add_wire_span(antenna, index, wire, 0.0, 1.0, uniform_segment_count(length / pitch, length, diameter));
}
} // namespace

void SetWZ(ANTDEF& ap, int index, const WDEF& wire)
{
    validate_segmentation(&ap);
    validate_wire(wire);
    require_geometry(wire.R > 0, "Expanded wire radius must be positive.");
    const double length = GetWireLen(wire);
    const double wavelength = segmentation_wavelength(ap);

    if (wire.SEG >= 0)
    {
        const double diameter = 2 * wire.R;
        const int segments = wire.SEG == 0
            ? uniform_segment_count(length / (wavelength / ap.DM2), length, diameter)
            : manual_segment_count(wire.SEG, length, diameter, ap.cfq);
        add_wire_span(ap, index, wire, 0.0, 1.0, segments);
        return;
    }

    int end_density = ap.DM1;
    int middle_density = ap.DM2;

    if (wire.SEG < -10000)
    {
        const auto packed = static_cast<std::uint32_t>(wire.SEG);
        require_geometry((packed & 0x8000U) == 0 && (packed & 0x7fffU) != 0
                         && ((packed >> 16U) & 0x7fffU) != 0,
                         "Invalid packed segmentation densities.");
        end_density = static_cast<int>(packed & 0x7fffU);
        middle_density = static_cast<int>((packed >> 16U) & 0x7fffU);
        if (end_density == 1)
            end_density = ap.DM1;
    }
    else if (wire.SEG < -3)
    {
        end_density = -wire.SEG;
    }

    add_tapered_wire(ap, index, wire, length, wavelength, end_density, middle_density);
}

PDEF *FindPP(ANTDEF *ap, double r)
{
    require_geometry(ap != nullptr && ap->pmax >= 0 && ap->pmax <= PTMAX,
                     "Invalid composite definition count.");
    for (auto& profile : std::span{ap->pdef}.first(static_cast<std::size_t>(ap->pmax)))
    {
        if (r == profile.RR)
            return &profile;
    }

    return nullptr;
}

static double GetLen(const PDEF& profile, std::size_t section)
{
    require_geometry(section < profile.L.size(),
                     "Composite section reference exceeds its capacity.");
    double d = profile.L[0];

    for (std::size_t i = 1; i <= section; ++i)
    {
        if( profile.L[i] )
        {
            d += profile.L[i] * 2;
        }
        else
        {
            d = 1.0e20;
            break;
        }
    }

    require_geometry(std::isfinite(d), "Composite section extent exceeds numeric range.");
    return d;
}

double GetWireLen(const WDEF& wire)
{
    double xx = wire.X2 - wire.X1;
    double yy = wire.Y2 - wire.Y1;
    double zz = wire.Z2 - wire.Z1;
    // Basic stores the sum of squares once before taking the square root.
    return std::sqrt(squared_length(xx, yy, zz));
}

std::size_t CombWire(std::span<WDEF, composite_wire_capacity> tbl,
                     const ANTDEF& antenna, const PDEF& profile, const WDEF& wire)
{
    validate_segmentation(&antenna);
    validate_wire(wire);
    require_geometry(profile.Type >= 0 && profile.Type <= 3, "Invalid composite expansion flags.");

    for (std::size_t section = 0; section < profile.L.size(); ++section)
    {
        require_geometry(std::isfinite(profile.L[section]) && profile.L[section] >= 0
                         && std::isfinite(profile.R[section]), "Invalid composite section data.");

        if (profile.L[section] == 0)
            break;
        require_geometry(profile.R[section] > 0, "Composite section radius must be positive.");
    }

    double xx = wire.X2 - wire.X1;
    double yy = wire.Y2 - wire.Y1;
    double zz = wire.Z2 - wire.Z1;
    double d = sqrt(xx*xx + yy*yy + zz*zz);
    double dd = d;
    double    l;
    std::size_t i;

    tbl[0].X1 = wire.X1;
    tbl[0].Y1 = wire.Y1;
    tbl[0].Z1 = wire.Z1;
    std::size_t n = 0;
    switch(profile.Type&1)
    {
        case 0:
            for( i = 0; (i < PPMAX); i++ )
            {
                if( d <= GetLen(profile, i) )
                    break;
            }

            // Safety fix: j+1 below used to read past the final PDEF slot.
            require_geometry(i < PPMAX, "Composite sections do not cover this wire.");

            if( !i )
                break;
            l = (dd - GetLen(profile, i - 1))/2;

            for (std::size_t next = i; next > 0; --next)
            {
                const auto j = next - 1;
                tbl[n+1].X1 = tbl[n].X2 = tbl[n].X1 + (xx * l) / dd;
                tbl[n+1].Y1 = tbl[n].Y2 = tbl[n].Y1 + (yy * l) / dd;
                tbl[n+1].Z1 = tbl[n].Z2 = tbl[n].Z1 + (zz * l) / dd;
                tbl[n].R = profile.L[j+1] ? profile.R[j+1] : profile.R[j];

                if( profile.Type & 2 )
                {
                    tbl[n].SEG = (wire.SEG >= 0) ? wire.SEG : 0;
                }
                else
                {
                    tbl[n].SEG = (wire.SEG == -2)||(wire.SEG == -3) ? 0 : wire.SEG;
                }

                d -= l;
                l = profile.L[j];
                n++;
            }

            for (std::size_t j = 0; j <= i && d; ++j)
            {
                l = profile.L[j];

                if( (!l) || (l > d) )
                    l = d;
                tbl[n+1].X1 = tbl[n].X2 = tbl[n].X1 + (xx * l) / dd;
                tbl[n+1].Y1 = tbl[n].Y2 = tbl[n].Y1 + (yy * l) / dd;
                tbl[n+1].Z1 = tbl[n].Z2 = tbl[n].Z1 + (zz * l) / dd;
                tbl[n].R = profile.L[j] ? profile.R[j] : (j ? profile.R[j-1] : 0.008);

                if( profile.Type & 2 )
                {
                    tbl[n].SEG = (wire.SEG >= 0) ? wire.SEG : 0;
                }
                else
                {
                    tbl[n].SEG = (wire.SEG == -2)||(wire.SEG == -3) ? 0 : wire.SEG;
                }

                d -= l;
                n++;
            }

            break;
        case 1:
            for( i = 0; (i < PPMAX) && d; i++ )
            {
                l = profile.L[i];

                if( (!l) || (l > d) )
                    l = d;
                tbl[n+1].X1 = tbl[n].X2 = tbl[n].X1 + (xx * l) / dd;
                tbl[n+1].Y1 = tbl[n].Y2 = tbl[n].Y1 + (yy * l) / dd;
                tbl[n+1].Z1 = tbl[n].Z2 = tbl[n].Z1 + (zz * l) / dd;
                tbl[n].R = profile.L[i] ? profile.R[i] : (i ? profile.R[i-1] : 0.008);

                if( profile.Type & 2 )
                {
                    tbl[n].SEG = (wire.SEG >= 0) ? wire.SEG : 0;
                }
                else
                {
                    tbl[n].SEG = (wire.SEG == -2)||(wire.SEG == -3) ? 0 : wire.SEG;
                }

                d -= l;
                n++;
            }

            break;
    }

    if( n )
    {
        const auto last = n - 1;
        tbl[last].X2 = wire.X2;
        tbl[last].Y2 = wire.Y2;
        tbl[last].Z2 = wire.Z2;
        double DMLen = (antenna.RMD/antenna.DM2);

        if (wire.SEG == -2)
        {
            if (GetWireLen(tbl[0]) < DMLen)
            {
                tbl[0].SEG = -1;
                tbl[1].SEG = -2;
            }
            else
            {
                tbl[0].SEG = -2;
            }
        }
        else if (wire.SEG == -3)
        {
            if (last && (GetWireLen(tbl[0]) < DMLen))
            {
                tbl[last - 1].SEG = -3;
                tbl[last].SEG = -1;
            }
            else
            {
                tbl[last].SEG = -3;
            }
        }
        else if (wire.SEG < 0)
        {
            if (!last)
            {
                tbl[0].SEG = wire.SEG;
            }
            else if (profile.Type & 2)
            {
                if (GetWireLen(tbl[0]) < DMLen)
                {
                    tbl[0].SEG = -1;
                    tbl[1].SEG = (n > 3) ? -2 : -1;
                }
                else
                {
                    tbl[0].SEG = -2;
                }

                if (last && (GetWireLen(tbl[0]) < DMLen))
                {
                    tbl[last - 1].SEG = (n > 3) ? -3 : -1;
                    tbl[last].SEG = -1;
                }
                else
                {
                    tbl[last].SEG = -3;
                }
            }
        }

        if( !(profile.Type & 1) && (n >= 3) )
        {
            for (std::size_t section = 0; section < n; ++section)
            {
                if ((!tbl[section].SEG) && (section != n / 2))
                {
                    d = GetWireLen(tbl[section]);
                    int N = checked_segments(d/DMLen);

                    if( !N )
                        N++;

                    if( (N <= 4) && (((d/N)*DM2DEF) > DMLen) )
                        N++;
                    tbl[section].SEG = N;
                }
            }
        }
    }
    else
    {
        tbl[0] = wire;
        tbl[0].R = profile.R[0];
        n = 1;
    }

    for (std::size_t section = 0; section < n; ++section)
    {
        validate_wire(tbl[section]);
        require_geometry(tbl[section].R > 0, "Composite section radius must be positive.");
    }

    return n;
}

void SetWPZ(ANTDEF& ap, const PDEF& pp, int ref, const WDEF& wp)
{
    std::array<WDEF, composite_wire_capacity> temp{};

    const auto count = CombWire(temp, ap, pp, wp);

    for (const auto& part : std::span{temp}.first(count))
    {
        SetWZ(ap, ref, part);
    }
}

bool SetWZ(ANTDEF* ap, const std::function<void(std::string_view)>& log)
{
    if (ap == nullptr)
        return false;

    ap->wzmax = 0;
    ap->MinZ = MAXDOUBLE;
    try
    {
        validate_segmentation(ap);
        require_geometry(ap->wmax >= 0 && ap->wmax <= WMAX,
                         "Wire count exceeds the input geometry capacity.");
        require_geometry(ap->pmax >= 0 && ap->pmax <= PTMAX,
                         "Composite definition count exceeds the input capacity.");

        for (int index = 0; index < ap->wmax; ++index)
        {
            auto& wire = ap->wdef[static_cast<std::size_t>(index)];
            wire.PNo = 0;
            wire.PMax = 0;

            if (wire.R == 0.0)
                continue;
            validate_wire(wire);

            if (ap->MinZ > wire.Z1)
                ap->MinZ = wire.Z1;

            if (ap->MinZ > wire.Z2)
                ap->MinZ = wire.Z2;

            if (wire.R < 0.0)
            {
                auto* composite = FindPP(ap, wire.R);
                require_geometry(composite != nullptr, "Composite radius reference does not exist.");
                SetWPZ(*ap, *composite, index, wire);
            }
            else
            {
                SetWZ(*ap, index, wire);
            }
        }

        return true;
    }
    catch (const GeometryError& error)
    {
        // Safety fix: callers must never observe a successful partial expansion.
        ap->wzmax = 0;
        ap->MinZ = MAXDOUBLE;

        for (auto& wire : ap->wdef)
        {
            wire.PNo = 0;
            wire.PMax = 0;
        }

        if (log)
            log(error.what());

        return false;
    }
}

int Str2PlusNo(const ANTDEF* ap, std::string_view text)
{
    if (ap == nullptr || ap->wmax < 0 || ap->wmax > WMAX
        || text.empty() || text.size() > 8)
        return 0;

    const auto positive_number = [](std::string_view value, int& result)
    {
        if (value.empty())
            return false;

        const auto parsed = std::from_chars(value.data(), value.data() + value.size(), result);
        return parsed.ec == std::errc{} && parsed.ptr == value.data() + value.size() && result >= 1;
    };

    int number = 0;

    if (text.front() >= '0' && text.front() <= '9')
    {
        return positive_number(text, number) && number <= PMAX ? number : 0;
    }

    if (text.front() != 'W' && text.front() != 'w')
        return 0;

    std::size_t end = 1;

    while (end < text.size() && text[end] >= '0' && text[end] <= '9')
        ++end;

    if (!positive_number(text.substr(1, end - 1), number) || number > ap->wmax)
        return 0;

    const auto& wire = ap->wdef[static_cast<std::size_t>(number - 1)];

    if (wire.PNo < 1 || wire.PMax < 1)
        return 0;

    char anchor = 'C';
    int offset = 0;

    if (end < text.size())
    {
        anchor = text[end++];

        if (anchor >= 'a' && anchor <= 'z')
            anchor = static_cast<char>(anchor - 'a' + 'A');

        if (end < text.size())
        {
            auto offset_text = text.substr(end);

            if (offset_text.front() == '+')
                offset_text.remove_prefix(1);

            if (offset_text.empty())
                return 0;

            const auto parsed = std::from_chars(offset_text.data(), offset_text.data() + offset_text.size(), offset);

            if (parsed.ec != std::errc{} || parsed.ptr != offset_text.data() + offset_text.size())
                return 0;
        }
    }

    std::int64_t pulse = wire.PNo;

    if (anchor == 'C')
    {
        pulse += wire.PMax / 2;
        pulse += offset;
    }
    else if (anchor == 'B')
    {
        pulse += offset;
    }
    else if (anchor == 'E')
    {
        // PMax counts this wire's pulses, including any terminal pulse it owns.
        pulse += wire.PMax - 1;
        pulse -= offset;
    }
    else
    {
        return 0;
    }

    return pulse >= 1 && pulse <= PMAX ? static_cast<int>(pulse) : 0;
}

void AdjPlusNo(ANTDEF* ap)
{
    require_geometry(ap != nullptr && ap->wmax >= 0 && ap->wmax <= WMAX
                     && ap->wzmax >= 0 && ap->wzmax <= WZMAX
                     && ap->cmax >= 0 && ap->cmax <= CMAX
                     && ap->lmax >= 0 && ap->lmax <= LMAX,
                     "Invalid counts while binding pulse references.");

    const auto wires = std::span{ap->wdef}.first(static_cast<std::size_t>(ap->wmax));

    for (auto& wire : wires)
    {
        wire.PNo = 0;
        wire.PMax = 0;
    }

    for (const auto& expanded : std::span{ap->wzdef}.first(static_cast<std::size_t>(ap->wzmax)))
    {
        if (expanded.PNo == 0)
            continue;
        require_geometry(expanded.Wno >= 0 && expanded.Wno < ap->wmax
                         && expanded.SNo >= 1 && expanded.SMax >= expanded.SNo,
                         "Invalid expanded wire pulse range.");
        auto& wire = wires[static_cast<std::size_t>(expanded.Wno)];

        if (wire.PNo == 0)
            wire.PNo = expanded.PNo;
        const auto count = static_cast<std::int64_t>(expanded.SMax) - expanded.SNo + 1;
        require_geometry(count <= PMAX && wire.PMax <= PMAX - count,
                         "Wire pulse range exceeds the solver capacity.");
        wire.PMax += static_cast<int>(count);
    }

    for (auto& source : std::span{ap->cdef}.first(static_cast<std::size_t>(ap->cmax)))
    {
        source.PLUSNo = Str2PlusNo(ap, source.PLUS);
        require_geometry(source.PLUSNo > 0, "Source position cannot be resolved to a pulse.");
    }

    for (auto& load : std::span{ap->ldef}.first(static_cast<std::size_t>(ap->lmax)))
    {
        load.PLUSNo = Str2PlusNo(ap, load.PLUS);

        if (ap->lenb)
            require_geometry(load.PLUSNo > 0, "Load position cannot be resolved to a pulse.");
    }
}

void CalcParaZ(double &R, double &X, double f, double L, double C, double Q)
{
    // Basic rounds the circuit inputs and stored intermediate values to single precision.
    // Keep double precision outside the normal float range to preserve small and large loads.
    const double omega_mhz = PAI2 * round_to_normal_float(f);
    const double omega_l = round_to_normal_float(omega_mhz * round_to_normal_float(L));
    const double omega_c = round_to_normal_float(omega_mhz * round_to_normal_float(C) * 1.0e-6);
    const double series_resistance = Q != 0.0 ? round_to_normal_float(omega_l / round_to_normal_float(Q)) : 0.0;
    const double series_norm = series_resistance * series_resistance + omega_l * omega_l;
    const double conductance = round_to_normal_float(series_resistance / series_norm);
    const double susceptance = round_to_normal_float(omega_c - omega_l / series_norm);
    const double admittance_norm = round_to_normal_float(conductance * conductance + susceptance * susceptance);
    if (admittance_norm == 0.0)
    {
        R = MAXDOUBLE;
        X = -MAXDOUBLE;
    }
    else
    {
        R = round_to_normal_float(conductance / admittance_norm);
        X = round_to_normal_float(-susceptance / admittance_norm);
    }
}

double GetDeg(double x, double y)
{
    double    deg;

    if( x > 0.0 )
    {
        deg = atan(y/x)*180.0/PAI;
    }
    else if( x < 0.0 )
    {
        x = -x;
        deg = atan(y/x)*180.0/PAI;
        deg = 180.0 - deg;
    }
    else if( y > 0.0 )
    {
        deg = 90.0;
    }
    else if( y < 0.0 )
    {
        deg = -90.0;
    }
    else
    {
        deg = 0.0;
    }

    if( deg > 180.0 )
        deg -= 360.0;

    if( deg < -180.0 )
        deg += 360.0;

    return deg;
}

static double Teira(double x, std::span<const double> coefficients)
{
    double y = coefficients.front();

    for (std::size_t i = 1; i < coefficients.size(); ++i)
    {
        y += pow(x, static_cast<int>(i)) * coefficients[i];
    }

    return y;
}

static double GetWireRoss(double frequency, WDEF* wire, int material);

double GetWireRoss(ANTDEF *ap, WDEF *wp, int material)
{
    require_geometry(ap != nullptr && wp != nullptr, "Missing wire loss input.");

    if (wp->R == 0.0 || material == 0)
        return 0.0;

    if( wp->R < 0.0 )
    {
        PDEF *pp = FindPP(ap, wp->R);
        require_geometry(pp != nullptr, "Composite radius reference does not exist.");
        {
            std::array<WDEF, composite_wire_capacity> temp{};
            const auto count = CombWire(temp, *ap, *pp, *wp);
            double d = 0.0;

            for (auto& part : std::span{temp}.first(count))
            {
                d += GetWireRoss(ap->cfq, &part, material);
            }

            return d;
        }
    }

    return GetWireRoss(ap->cfq, wp, material);
}

static double GetWireRoss(double f, WDEF *wp, int material)
{
    require_geometry(wp != nullptr, "Missing wire loss input.");

    // Safety fix: lossless/disabled input previously reached uninitialized LO/US
    // or division by a zero cross section when called directly.
    if (material == 0 || wp->R == 0.0)
        return 0.0;

    require_geometry(material >= 1 && material <= 6,
                     "Unknown conductor loss selection.");
    require_geometry(std::isfinite(f) && f >= 0 && wp->R > 0,
                     "Wire loss requires nonnegative frequency and positive radius.");
    validate_wire(*wp);
    double xx = wp->X2 - wp->X1;
    double yy = wp->Y2 - wp->Y1;
    double zz = wp->Z2 - wp->Z1;
    double l = sqrt(xx*xx + yy*yy + zz*zz);
    double s = wp->R * wp->R * PAI;
    double LO = 0.0;
    // Basic uses unit relative permeability for copper and aluminum.
    double US = 1.0;

    switch(material)
    {
        case 1:
        case 2:
            LO = 1.8e-8;
            break;
        case 3:
        case 4:
            LO = 2.8e-8;
            break;
        case 5:
        case 6:
            LO = 9.4e-8;
            US = 150;
            break;
    }

    double    r, x, t;

    if( (material - 1) & 1 )
    {
        t = wp->R * 0.9;
        s -= (t * t * PAI);
        r = l * LO/s;
        x = 0.1985 * wp->R * 10 * sqrt(US*f*1e6/(LO*1e8));

        if( x >= 4.0 )
        {
            r *= x;
        }
        else if( x >= 1.0 )
        {
            constexpr std::array coefficients{
                -4.772531e-01,
                5.851077e+00,
                -9.276207e+00,
                7.476381e+00,
                -3.116668e+00,
                7.079749e-01,
                -8.326961e-02,
                3.965883e-03,
            };
            r *= Teira(x, coefficients);
        }
        else if( x >= 0.3 )
        {
            constexpr std::array coefficients{
                3.760000e-01,
                8.423095e+00,
                -4.696111e+01,
                1.402500e+02,
                -2.425694e+02,
                2.437500e+02,
                -1.319444e+02,
                2.976190e+01,
            };
            r *= Teira(x, coefficients);
        }
    }
    else
    {
        r = l * LO/s;
        x = 28.1 * wp->R * sqrt(US*f*1e6/(LO*1e8));

        if( x >= 100.0 )
        {
            r *= x * 0.3561;
        }
        else if( x >= 10.0 )
        {
            constexpr std::array coefficients{
                -2.120000e+00,
                1.004767e+00,
                -7.089785e-02,
                4.119507e-03,
                -1.430243e-04,
                3.112024e-06,
                -4.280139e-08,
                3.612087e-10,
                -1.706349e-12,
                3.452932e-15,
            };
            r *= Teira(x, coefficients);
        }
        else if( x >= 1.0 )
        {
            constexpr std::array coefficients{
                1.384010e+00,
                -1.388426e+00,
                2.087645e+00,
                -1.712435e+00,
                8.488221e-01,
                -2.589923e-01,
                5.010682e-02,
                -6.182203e-03,
                4.721516e-04,
                -2.036364e-05,
                3.794671e-07,
            };
            r *= Teira(x, coefficients);
        }
    }

    return r;
}

double CalcSWR(double resistance, double reactance, double reference_resistance,
               double reference_reactance)
{
    return qmmana::calculate_swr(resistance, reactance, reference_resistance, reference_reactance);
}

double GetNormal(double value)
{
    require_geometry(std::isfinite(value), "Normalization requires a finite value.");

    if (value == 0.0)
        return value;

    int exponent = 0;

    for (; ABS(value) < 1.0; value *= 10.0, ++exponent)
    {
    }

    value = checked_int(value);

    if (value > 5)
        value = 10.0;

    for (; exponent != 0; --exponent, value /= 10.0)
    {
    }

    return value;
}

} // namespace qmmana::legacy
