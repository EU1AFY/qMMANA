#include "print_report.h"

#include "frequency_sweep_tab/swr_curve.h"
#include "localization/localization.h"
#include "pattern_view/pattern_view.h"

#include <qmmana/core/swr_bandwidth.h>

#include <QFont>
#include <QFontMetrics>
#include <QLocale>
#include <QPagedPaintDevice>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QTextOption>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

namespace qmmana::ui
{
namespace
{

constexpr double logical_dpi = 96.0;
constexpr int inset = 12;
constexpr int heading_height = 74;
constexpr int line_height = 20;
constexpr int footer_height = 23;
constexpr int chart_gap = 8;
constexpr int table_row_height = 21;

QRect page_content(const QPagedPaintDevice& device)
{
    if (device.logicalDpiX() <= 0 || device.logicalDpiY() <= 0)
        throw std::runtime_error("The print device has no usable resolution.");

    const int width = static_cast<int>(device.width() * logical_dpi / device.logicalDpiX());
    const int height = static_cast<int>(device.height() * logical_dpi / device.logicalDpiY());
    const QRect content(inset, inset, width - 2 * inset, height - 2 * inset);

    if (content.width() < 380 || content.height() < 400)
        throw std::runtime_error("The printable area is too small for the report.");

    return content;
}

void use_font(QPainter& painter, int pixels, bool bold = false)
{
    auto font = painter.font();
    font.setPixelSize(pixels);
    font.setBold(bold);
    painter.setFont(font);
}

void draw_line(QPainter& painter, const QRect& area, const QString& line,
               int alignment = Qt::AlignLeft | Qt::AlignVCenter)
{
    const auto visible = painter.fontMetrics().elidedText(line, Qt::ElideRight, area.width());
    painter.drawText(area, alignment, visible);
}

void heading(QPainter& painter, const QRect& content, const QString& title, const QString& model_name)
{
    painter.setPen(Qt::black);
    use_font(painter, 23, true);
    draw_line(painter, QRect(content.left(), content.top(), content.width(), 27), title);

    use_font(painter, 15, true);
    QTextOption wrap;
    wrap.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    painter.drawText(QRectF(content.left(), content.top() + 29, content.width(), 42),
                     model_name.isEmpty() ? localized("Untitled antenna") : model_name, wrap);
}

void footer(QPainter& painter, const QRect& content, int page, int pages)
{
    painter.setPen(QColor(80, 80, 80));
    use_font(painter, 11);
    draw_line(painter, QRect(content.left(), content.bottom() + 1 - footer_height,
                            content.width(), footer_height),
              localized("Page %1 of %2").arg(page).arg(pages), Qt::AlignRight | Qt::AlignVCenter);
}

template<class DrawPage>
void render_pages(QPagedPaintDevice& device, const QRect& content, int page_count, DrawPage draw)
{
    const auto range = device.pageRanges();
    std::vector<int> pages;

    for (int page = 1; page <= page_count; ++page)
    {
        if (range.isEmpty() || range.contains(page))
            pages.push_back(page);
    }

    if (pages.empty())
        throw std::invalid_argument("The selected page range contains no report pages.");

    QPainter painter;

    if (!painter.begin(&device))
        throw std::runtime_error("The print device could not start the document.");

    for (const int page : pages)
    {
        if (page != pages.front() && !device.newPage())
            throw std::runtime_error("The print device could not start a new page.");

        painter.save();
        painter.scale(device.logicalDpiX() / logical_dpi, device.logicalDpiY() / logical_dpi);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setClipRect(content);
        draw(painter, page);
        footer(painter, content, page, page_count);
        painter.restore();
    }

    if (!painter.end())
        throw std::runtime_error("The print device could not finish the document.");
}

QPalette paper_colors()
{
    QPalette colors;
    colors.setColor(QPalette::Base, Qt::white);
    colors.setColor(QPalette::Text, Qt::black);
    colors.setColor(QPalette::Highlight, QColor(28, 95, 151));
    return colors;
}

QString number(double value, int precision = 6)
{
    return std::isfinite(value) ? QString::number(value, 'g', precision) : QStringLiteral("—");
}

template<class Value>
QString number(const std::optional<Value>& value)
{
    return value ? number(*value) : QStringLiteral("—");
}

QString reference_impedance(double resistance, double reactance)
{
    return localized("Reference impedance R %1 Ω, jX %2 Ω")
        .arg(number(resistance), number(reactance));
}

QString frequency(double value)
{
    return QString::number(value, 'f', 3);
}

void summary_line(QPainter& painter, const QRect& content, int row, const QString& text)
{
    painter.setPen(Qt::black);
    use_font(painter, 13);
    draw_line(painter, QRect(content.left(), content.top() + heading_height + row * line_height,
                            content.width(), line_height), text);
}

bool has_pattern(const std::vector<float>& pattern) noexcept
{
    return std::ranges::any_of(pattern, [](float gain)
    {
        return std::isfinite(gain) && gain != missing_float;
    });
}

QString bandwidth_text(std::span<const FrequencySweepPoint> points, double threshold)
{
    const auto band = find_swr_bandwidth(points, threshold);
    const auto label = localized("SWR limit %1").arg(number(threshold));

    if (!band)
        return label + localized("   ·   No points within limit");

    auto range = localized("%1–%2 MHz")
        .arg(frequency(band->lower_frequency_mhz), frequency(band->upper_frequency_mhz));

    if (!band->lower_crossing || !band->upper_crossing)
        range += localized(" (clipped to samples)");

    return localized("%1   ·   Band %2   ·   Minimum %3 at %4 MHz")
        .arg(label, range, number(band->minimum_swr), frequency(band->minimum_frequency_mhz));
}

using SweepValue = std::optional<float> FrequencySweepPoint::*;
using ValueRange = std::pair<double, double>;

std::optional<ValueRange> sweep_range(std::span<const FrequencySweepPoint> points, SweepValue field)
{
    std::optional<ValueRange> range;

    for (const auto& point : points)
    {
        const auto value = point.*field;

        if (!value || !std::isfinite(*value))
            continue;

        const double level = *value;
        const auto [lowest, highest] = range.value_or(ValueRange{level, level});
        range = ValueRange{std::min(lowest, level), std::max(highest, level)};
    }

    return range;
}

ValueRange pad_constant_range(ValueRange range)
{
    if (range.first == range.second)
    {
        const auto padding = std::max(0.5, std::abs(range.first) * 0.05);
        range.first -= padding;
        range.second += padding;
    }

    return range;
}

void draw_sweep_chart(QPainter& painter, const QRect& bounds,
                     std::span<const FrequencySweepPoint> points, const QString& title,
                     SweepValue first, SweepValue second, const QString& first_label, const QString& second_label,
                     bool separate_scales = false)
{
    painter.save();
    painter.setClipRect(bounds, Qt::IntersectClip);
    painter.fillRect(bounds, Qt::white);
    painter.setPen(Qt::black);
    use_font(painter, 14, true);
    draw_line(painter, bounds.adjusted(8, 0, -8, 23 - bounds.height()), title);
    const auto first_range = sweep_range(points, first);
    const auto second_range = sweep_range(points, second);

    use_font(painter, 12);

    if (!first_range && !second_range)
    {
        draw_line(painter, bounds, localized("No values available"), Qt::AlignCenter);
        painter.restore();
        return;
    }

    const bool dual_axis = separate_scales && first_range && second_range;
    auto left_range = first_range ? *first_range : *second_range;

    if (!dual_axis && second_range)
    {
        left_range.first = std::min(left_range.first, second_range->first);
        left_range.second = std::max(left_range.second, second_range->second);
    }

    left_range = pad_constant_range(left_range);
    const auto right_range = dual_axis ? pad_constant_range(*second_range) : left_range;
    const QColor first_color(28, 95, 151);
    const QColor second_color(157, 62, 27);
    const int legend_width = (bounds.width() - 16) / 2;
    painter.setPen(first_color);
    draw_line(painter, QRect(bounds.left() + 8, bounds.top() + 22, legend_width, 18), first_label);
    painter.setPen(second_color);
    draw_line(painter, QRect(bounds.left() + legend_width + 8, bounds.top() + 22, legend_width, 18), second_label);

    const auto axis_margin = [&](ValueRange range)
    {
        return std::max({painter.fontMetrics().horizontalAdvance(number(range.first)),
                         painter.fontMetrics().horizontalAdvance(number(range.second)),
                         painter.fontMetrics().horizontalAdvance(number((range.first + range.second) / 2))}) + 14;
    };
    const auto left_margin = axis_margin(left_range);
    const auto right_margin = dual_axis ? axis_margin(right_range) : 42;
    const auto plot = QRectF(bounds).adjusted(left_margin, 47, -right_margin, -30);

    for (const double fraction : {0.0, 0.5, 1.0})
    {
        const double row = plot.bottom() - fraction * plot.height();
        painter.setPen(QColor(210, 214, 218));
        painter.drawLine(QPointF(plot.left(), row), QPointF(plot.right(), row));
        painter.setPen(dual_axis ? first_color : QColor(Qt::black));
        painter.drawText(QRectF(bounds.left(), row - 8, left_margin - 6, 16),
                         Qt::AlignRight | Qt::AlignVCenter,
                         number(std::lerp(left_range.first, left_range.second, fraction)));

        if (dual_axis)
        {
            painter.setPen(second_color);
            painter.drawText(QRectF(plot.right() + 6, row - 8, right_margin - 6, 16),
                Qt::AlignLeft | Qt::AlignVCenter,
                number(std::lerp(right_range.first, right_range.second, fraction)));
        }
    }

    const double start = points.front().frequency_mhz;
    const double stop = points.back().frequency_mhz;
    const auto at_x = [&](double value)
    {
        const auto fraction = stop == start ? 0.5 : (value - start) / (stop - start);
        return plot.left() + fraction * plot.width();
    };

    if (stop != start)
    {
        draw_line(painter, QRect(bounds.left(), bounds.bottom() - 23, bounds.width() / 2, 20),
                  localized("%1 MHz").arg(frequency(start)));
    }

    draw_line(painter, QRect(bounds.center().x(), bounds.bottom() - 23, bounds.width() / 2, 20),
              localized("%1 MHz").arg(frequency(stop)), Qt::AlignRight | Qt::AlignVCenter);

    const auto draw_trace = [&](SweepValue member, const QColor& color, ValueRange range)
    {
        QPainterPath calculated;
        QPainterPath estimated;
        QPainterPath* previous_path = nullptr;
        std::optional<QPointF> previous;
        bool previous_estimated = false;
        const auto available = [member](const FrequencySweepPoint& point)
        {
            const auto value = point.*member;
            return value && std::isfinite(*value);
        };

        for (std::size_t index = 0; index < points.size(); ++index)
        {
            const auto& point = points[index];

            if (!available(point))
            {
                previous.reset();
                previous_path = nullptr;
                continue;
            }

            const double fraction = (*(point.*member) - range.first) / (range.second - range.first);
            const QPointF position(at_x(point.frequency_mhz), plot.bottom() - fraction * plot.height());
            const bool isolated = !previous && (index + 1 == points.size() || !available(points[index + 1]));

            if (previous)
            {
                auto& path = previous_estimated || point.estimated ? estimated : calculated;

                if (previous_path != &path)
                    path.moveTo(*previous);

                path.lineTo(position);
                previous_path = &path;
            }

            if (points.size() <= 32 || isolated)
            {
                painter.setPen(Qt::NoPen);
                painter.setBrush(color);
                painter.drawEllipse(position, 2, 2);
            }

            previous = position;
            previous_estimated = point.estimated;
        }

        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(color, 1.6));
        painter.drawPath(calculated);
        painter.setPen(QPen(color, 1.6, Qt::DashLine));
        painter.drawPath(estimated);
    };
    draw_trace(first, first_color, left_range);
    draw_trace(second, second_color, right_range);
    painter.restore();
}

void draw_sweep_table(QPainter& painter, const QRect& area, std::span<const FrequencySweepPoint> points)
{
    const std::array headings{localized("MHz"), localized("R (Ω)"), localized("jX (Ω)"),
        localized("SWR"), localized("Gain (dBi)"), localized("F/B (dB)"), localized("Source")};
    const std::array widths{14, 13, 13, 12, 15, 14, 19};
    const auto draw_row = [&](int row, const auto& cells)
    {
        const int top = area.top() + row * table_row_height;
        const QRect row_area(area.left(), top, area.width(), table_row_height);

        if (row == 0 || row % 2 == 0)
            painter.fillRect(row_area, row == 0 ? QColor(224, 232, 241) : QColor(245, 247, 249));

        int offset = 0;
        use_font(painter, 12, row == 0);
        painter.setPen(Qt::black);

        for (std::size_t column = 0; column < cells.size(); ++column)
        {
            const int left = area.left() + area.width() * offset / 100;
            offset += widths[column];
            const int right = area.left() + area.width() * offset / 100;
            draw_line(painter, QRect(left + 4, top, right - left - 8, table_row_height), cells[column],
                      (column == cells.size() - 1 ? Qt::AlignLeft : Qt::AlignRight) | Qt::AlignVCenter);
        }
    };
    draw_row(0, headings);

    for (std::size_t row = 0; row < points.size(); ++row)
    {
        const auto& point = points[row];
        const std::array cells{frequency(point.frequency_mhz), number(point.resistance_ohm),
            number(point.reactance_ohm), number(point.swr), number(point.gain_dbi),
            number(point.front_to_back_db),
            point.estimated ? localized("Estimated") : localized("Calculated")};
        draw_row(static_cast<int>(row) + 1, cells);
    }
}

} // namespace

bool has_printable_patterns(const CalculationResult& result, int component) noexcept
{
    if (component < 0 || component >= 3 || (result.pattern_step_deg != 1 && result.pattern_step_deg != 2))
        return false;

    const auto selected = static_cast<std::size_t>(component);
    return has_pattern(result.horizontal_pattern[selected]) && has_pattern(result.vertical_pattern[selected]);
}

QStringList pattern_report_details(const QString& model_name, const CalculationResult& result,
                                   int component, double reference_resistance, double reference_reactance)
{
    const std::array polarizations{localized("Vertical"), localized("Horizontal"), localized("Total")};
    return {
        model_name.isEmpty() ? localized("Untitled antenna") : model_name,
        localized("%1 MHz   ·   %2 polarization   ·   Step %3°")
            .arg(frequency(result.frequency_mhz), polarizations.at(static_cast<std::size_t>(component)))
            .arg(result.pattern_step_deg),
        localized("R %1 Ω   ·   jX %2 Ω   ·   SWR %3   ·   Gain %4 dBi   ·   F/B %5 dB")
            .arg(number(result.resistance_ohm), number(result.reactance_ohm), number(result.swr),
                 number(result.gain_dbi), number(result.front_to_back_db)),
        reference_impedance(reference_resistance, reference_reactance)
            + localized("   ·   Horizontal elevation %1°").arg(number(result.horizontal_elevation_deg))
    };
}

void render_pattern_report(QPagedPaintDevice& device, const QString& model_name,
                           const CalculationResult& result, int component,
                           double reference_resistance, double reference_reactance)
{
    if (!has_printable_patterns(result, component))
        throw std::invalid_argument("The selected radiation patterns are unavailable.");

    const auto details = pattern_report_details(model_name, result, component, reference_resistance, reference_reactance);
    const auto content = page_content(device);
    const int plot_top = content.top() + heading_height + 3 * line_height + chart_gap;
    const int plot_height = content.bottom() + 1 - footer_height - plot_top;
    const bool side_by_side = content.width() >= 620 && content.width() > content.height();

    if ((side_by_side ? plot_height : (plot_height - chart_gap) / 2) < 220)
        throw std::runtime_error("The printable area is too small for both radiation cuts.");

    PatternView view;
    view.set_result(&result);
    view.set_component(component);
    const auto colors = paper_colors();
    render_pages(device, content, 1, [&](QPainter& painter, int)
    {
        heading(painter, content, localized("Radiation patterns"), details.front());
        for (int row = 0; row < 3; ++row)
            summary_line(painter, content, row, details[row + 1]);

        const int width = side_by_side ? (content.width() - chart_gap) / 2 : content.width();
        const int height = side_by_side ? plot_height : (plot_height - chart_gap) / 2;
        const QRect horizontal(content.left(), plot_top, width, height);
        const QRect vertical = side_by_side ? horizontal.translated(width + chart_gap, 0)
                                            : horizontal.translated(0, height + chart_gap);
        view.paint_to(painter, horizontal, colors);
        view.set_vertical(true);
        view.paint_to(painter, vertical, colors);
    });
}

void render_sweep_report(QPagedPaintDevice& device, const QString& model_name,
                         std::span<const FrequencySweepPoint> points, double swr_threshold,
                         double reference_resistance, double reference_reactance,
                         std::optional<double> matching_frequency_mhz)
{
    if (points.empty())
        throw std::invalid_argument("Run a frequency sweep before printing.");

    if (points.size() > max_frequency_sweep_points)
        throw std::invalid_argument("The frequency sweep has too many points to print.");

    const auto bandwidth = bandwidth_text(points, swr_threshold);
    const auto content = page_content(device);
    const int table_top = content.top() + heading_height + line_height;
    const int table_rows = (content.bottom() + 1 - footer_height - table_top) / table_row_height - 1;
    const int chart_top = content.top() + heading_height + 4 * line_height;
    const int chart_space = content.bottom() + 1 - footer_height - chart_top;
    const bool wide = content.width() >= 640 && content.width() > content.height();
    const int chart_height = wide ? (chart_space - chart_gap) / 2 : (chart_space - 2 * chart_gap) / 3;

    if (table_rows < 1 || chart_height < 130)
        throw std::runtime_error("The printable area is too small for the sweep report.");

    const auto rows_per_page = static_cast<std::size_t>(table_rows);
    const auto table_pages = (points.size() + rows_per_page - 1) / rows_per_page;
    const bool estimated = std::ranges::any_of(points, &FrequencySweepPoint::estimated);
    const auto range = localized("%1–%2 MHz   ·   %3 points   ·   %4")
        .arg(frequency(points.front().frequency_mhz), frequency(points.back().frequency_mhz))
        .arg(static_cast<qulonglong>(points.size()))
        .arg(estimated ? localized("Includes estimated points") : localized("Calculated points"));
    const auto matching = matching_frequency_mhz
        ? localized("   ·   L matching at %1 MHz").arg(frequency(*matching_frequency_mhz))
        : localized("   ·   Unmatched SWR");
    SwrCurve swr;
    swr.set_points(points);
    swr.set_threshold(swr_threshold);
    const auto colors = paper_colors();

    render_pages(device, content, static_cast<int>(table_pages) + 1, [&](QPainter& painter, int page)
    {
        heading(painter, content, localized("Frequency sweep"), model_name);
        summary_line(painter, content, 0, range);

        if (page > 1)
        {
            const auto offset = static_cast<std::size_t>(page - 2) * rows_per_page;
            const auto visible = points.subspan(offset, std::min(rows_per_page, points.size() - offset));
            draw_sweep_table(painter, QRect(content.left(), table_top, content.width(),
                                             (static_cast<int>(visible.size()) + 1) * table_row_height), visible);
            return;
        }

        summary_line(painter, content, 1, reference_impedance(reference_resistance, reference_reactance) + matching);
        summary_line(painter, content, 2, bandwidth);
        summary_line(painter, content, 3, localized("R and jX describe antenna impedance. Dashed segments contain estimates."));
        use_font(painter, 12);
        const QRect swr_bounds(content.left(), chart_top, content.width(), chart_height);
        swr.paint_to(painter, swr_bounds, colors, QLocale::c());

        const auto chart_width = wide ? (content.width() - chart_gap) / 2 : content.width();
        const QRect impedance(content.left(), chart_top + chart_height + chart_gap, chart_width, chart_height);
        const QRect gain = wide ? impedance.translated(chart_width + chart_gap, 0)
                                : impedance.translated(0, chart_height + chart_gap);
        draw_sweep_chart(painter, impedance, points, localized("Antenna impedance"),
                         &FrequencySweepPoint::resistance_ohm, &FrequencySweepPoint::reactance_ohm,
                         localized("R (Ω)"), localized("jX (Ω)"));
        draw_sweep_chart(painter, gain, points, localized("Gain and front-to-back"),
                         &FrequencySweepPoint::gain_dbi, &FrequencySweepPoint::front_to_back_db,
                         localized("Gain (dBi)"), localized("F/B (dB)"), true);
    });
}

} // namespace qmmana::ui
