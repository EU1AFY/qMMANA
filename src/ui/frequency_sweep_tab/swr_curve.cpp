#include "swr_curve.h"

#include "localization/localization.h"

#include <QFontMetrics>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <QScopeGuard>
#include <QString>

#include <algorithm>
#include <array>
#include <cmath>

namespace qmmana::ui
{
namespace
{

bool has_swr(const FrequencySweepPoint& point)
{
    return point.swr && std::isfinite(*point.swr) && *point.swr >= 1.0;
}

} // namespace

SwrCurve::SwrCurve(QWidget* parent) : QWidget(parent)
{
    setMinimumHeight(166);
    setAccessibleName(localized("SWR by frequency"));
}

void SwrCurve::set_points(std::span<const FrequencySweepPoint> points)
{
    points_.assign(points.begin(), points.end());
    update();
}

void SwrCurve::set_threshold(double threshold)
{
    if (!std::isfinite(threshold) || threshold < 1.0)
        return;

    threshold_ = threshold;
    update();
}

void SwrCurve::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    paint_to(painter, rect(), palette(), locale());
}

void SwrCurve::paint_to(QPainter& painter, const QRect& bounds, const QPalette& colors, const QLocale& numbers) const
{
    if (bounds.isEmpty())
        return;

    painter.save();
    const auto restore = qScopeGuard([&painter] { painter.restore(); });
    painter.translate(bounds.topLeft());
    const QRect canvas(QPoint{}, bounds.size());
    painter.setClipRect(canvas, Qt::IntersectClip);
    painter.fillRect(canvas, colors.base());
    painter.setPen(colors.text().color());
    painter.setBrush(Qt::NoBrush);

    if (std::ranges::none_of(points_, has_swr))
    {
        painter.drawText(canvas, Qt::AlignCenter, localized("SWR is unavailable for this sweep."));
        return;
    }

    double upper_swr = std::max(1.2, threshold_);
    for (const auto& point : points_)
        if (has_swr(point))
            upper_swr = std::max(upper_swr, *point.swr);

    const double start = points_.front().frequency_mhz;
    const double stop = points_.back().frequency_mhz;
    const auto frequency_label = [&](double frequency)
    {
        return numbers.toString(frequency, 'f', 3);
    };
    const auto swr_label = [&](double swr)
    {
        return numbers.toString(swr, 'g', 5);
    };

    const QFontMetrics metrics(painter.font(), painter.device());
    const int row_height = metrics.height();
    const int right_margin = metrics.horizontalAdvance(frequency_label(stop)) / 2 + 8;
    const int left_margin = std::max(metrics.horizontalAdvance(swr_label(upper_swr)) + 12,
                                    metrics.horizontalAdvance(frequency_label(start)) / 2 + 8);
    const QRectF plot = QRectF(canvas).adjusted(left_margin, row_height + 8,
        -right_margin, -2 * row_height - 5);
    if (plot.width() <= 0.0 || plot.height() <= 0.0)
        return;

    painter.setRenderHint(QPainter::Antialiasing);
    const auto x = [&](double frequency)
    {
        const double fraction = stop > start ? (frequency - start) / (stop - start) : 0.5;
        return plot.left() + plot.width() * fraction;
    };
    const auto y = [&](double swr)
    {
        return plot.bottom() - plot.height() * ((swr - 1.0) / (upper_swr - 1.0));
    };

    const auto foreground = colors.text().color();
    auto grid_color = foreground;
    grid_color.setAlphaF(0.2F);
    for (const double fraction : std::array{0.0, 0.5, 1.0})
    {
        const double swr = std::lerp(1.0, upper_swr, fraction);
        const double row = y(swr);
        painter.setPen(grid_color);
        painter.drawLine(QPointF(plot.left(), row), QPointF(plot.right(), row));
        painter.setPen(foreground);
        painter.drawText(QRectF(0, row - row_height / 2.0, plot.left() - 6, row_height),
                         Qt::AlignRight | Qt::AlignVCenter, swr_label(swr));
    }

    const double threshold_row = y(threshold_);
    painter.setPen(QPen(foreground, 1, Qt::DotLine));
    painter.drawLine(QPointF(plot.left(), threshold_row), QPointF(plot.right(), threshold_row));
    painter.setPen(foreground);
    painter.drawText(QPointF(plot.left(), row_height), localized("SWR"));
    painter.drawText(QRectF(plot.left(), plot.bottom() + row_height, plot.width(), row_height),
                     Qt::AlignCenter, localized("Frequency (MHz)"));

    const auto draw_frequency = [&](double frequency)
    {
        const auto label = frequency_label(frequency);
        const int label_width = metrics.horizontalAdvance(label);
        painter.drawText(QRectF(x(frequency) - label_width / 2.0, plot.bottom(), label_width, row_height),
                         Qt::AlignCenter, label);
    };
    if (stop > start)
        draw_frequency(start);
    draw_frequency(stop);

    const auto line_color = colors.highlight().color();
    QPainterPath measured_path;
    QPainterPath estimated_path;
    QPainterPath* previous_path = nullptr;
    const FrequencySweepPoint* previous = nullptr;
    for (const auto& point : points_)
    {
        if (!has_swr(point))
        {
            previous = nullptr;
            previous_path = nullptr;
            continue;
        }

        const QPointF current(x(point.frequency_mhz), y(*point.swr));
        if (previous)
        {
            auto& path = point.estimated || previous->estimated ? estimated_path : measured_path;
            if (previous_path != &path)
                path.moveTo(QPointF(x(previous->frequency_mhz), y(*previous->swr)));
            path.lineTo(current);
            previous_path = &path;
        }
        previous = &point;
    }

    painter.setPen(QPen(line_color, 2));
    painter.drawPath(measured_path);
    painter.setPen(QPen(line_color, 2, Qt::DashLine));
    painter.drawPath(estimated_path);

    if (points_.size() <= 32 || std::ranges::any_of(points_, &FrequencySweepPoint::estimated))
    {
        painter.setPen(Qt::NoPen);
        painter.setBrush(line_color);
        for (const auto& point : points_)
            if (!point.estimated && has_swr(point))
                painter.drawEllipse(QPointF(x(point.frequency_mhz), y(*point.swr)), 2.8, 2.8);
    }
}

} // namespace qmmana::ui
