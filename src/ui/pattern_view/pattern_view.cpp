#include "pattern_view.h"

#include "localization/localization.h"

#include <QFontMetrics>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QScopeGuard>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace qmmana::ui
{
namespace
{

constexpr float zero_field_dbi = -999.0F; // MININEC's logarithm floor.
constexpr int minimum_view_size = 300;
constexpr int scale_caption_space = 50;
constexpr int report_margin = 12;
constexpr int report_gap = 10;

QRectF plot_area(const QRect& canvas)
{
    return QRectF(canvas).adjusted(52, 54, -52, -65);
}

bool is_pattern_sample(double value)
{
    return std::isfinite(value) && value != missing_float;
}

std::optional<double> reference_peak(const CalculationResult& result)
{
    std::optional<double> peak;
    const auto include = [&peak](float value)
    {
        if (is_pattern_sample(value) && value != zero_field_dbi && (!peak || value > *peak))
            peak = value;
    };
    const auto include_component = [&](std::size_t component)
    {
        for (const auto* cut : {&result.horizontal_pattern, &result.vertical_pattern})
        {
            for (const float value : (*cut)[component])
                include(value);
        }
    };

    if (result.gain_dbi)
        include(*result.gain_dbi);

    include_component(2);
    if (!peak)
    {
        include_component(0);
        include_component(1);
    }

    return peak;
}

} // namespace

PatternView::PatternView(QWidget* parent) : QWidget(parent)
{
    setMinimumSize(minimum_view_size, minimum_view_size);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

void PatternView::set_result(const CalculationResult* result)
{
    comparison_ = false;
    shared_peak_.reset();
    traces_.clear();

    if (result)
    {
        shared_peak_ = reference_peak(*result);
        traces_.push_back({result->horizontal_pattern, result->vertical_pattern,
                           result->pattern_step_deg, result->horizontal_elevation_deg, QColor(28, 117, 184)});
    }

    if (component_ == 3)
        component_ = 2;

    update();
}

void PatternView::set_comparison(std::span<const PatternSeries> series, std::optional<double> shared_peak)
{
    comparison_ = true;
    if (shared_peak && (!is_pattern_sample(*shared_peak) || *shared_peak == zero_field_dbi))
        shared_peak.reset();
    shared_peak_ = shared_peak;
    traces_.clear();
    traces_.reserve(series.size());

    for (const auto& entry : series)
    {
        if (entry.result && entry.result->pattern_step_deg > 0)
        {
            const auto& result = *entry.result;
            traces_.push_back({result.horizontal_pattern, result.vertical_pattern,
                               result.pattern_step_deg, result.horizontal_elevation_deg, entry.color});
        }
    }

    update();
}

void PatternView::clear_result()
{
    set_result(nullptr);
}

void PatternView::set_vertical(bool vertical)
{
    show_vertical_ = vertical;
    update();
}

void PatternView::set_upper_semicircle_grid(bool enabled)
{
    upper_semicircle_grid_ = enabled;
    update();
}

void PatternView::set_report_details(const QString& details)
{
    if (!report_details_)
    {
        report_details_ = new QLabel(this);
        report_details_->setObjectName(QStringLiteral("patternReportDetails"));
        report_details_->setTextFormat(Qt::PlainText);
        report_details_->setWordWrap(true);
        report_details_->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    }

    report_details_->setText(details);
    report_details_->setVisible(!details.isEmpty());
    position_report_details();
}

void PatternView::position_report_details()
{
    if (!report_details_)
        return;

    if (report_details_->isHidden())
    {
        setMinimumHeight(minimum_view_size);
        return;
    }

    const int text_width = width() - 2 * report_margin;
    const int text_height = report_details_->heightForWidth(text_width);
    // Reserve room for the wrapped text and scale caption below the horizon.
    setMinimumHeight(std::max(minimum_view_size, 2 * (report_gap + text_height + scale_caption_space)));
    const int horizon = static_cast<int>(std::ceil(plot_area(rect()).center().y()));
    report_details_->setGeometry(report_margin, horizon + report_gap, text_width, text_height);
}

void PatternView::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    position_report_details();
}

void PatternView::set_component(int component)
{
    if (component < 0 || component > (comparison_ ? 3 : 2))
        return;

    component_ = component;
    update();
}

void PatternView::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    paint_to(painter, rect(), palette());
}

void PatternView::paint_to(QPainter& painter, const QRect& bounds, const QPalette& colors) const
{
    if (bounds.isEmpty())
        return;

    painter.save();
    const auto restore = qScopeGuard([&painter] { painter.restore(); });
    painter.translate(bounds.topLeft());
    const QRect canvas(QPoint{}, bounds.size());
    painter.setClipRect(canvas, Qt::IntersectClip);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.fillRect(canvas, colors.base());
    painter.setPen(colors.text().color());
    painter.setBrush(Qt::NoBrush);
    const auto index = static_cast<std::size_t>(component_);
    const bool missing_single = !comparison_ && !traces_.empty()
        && (traces_.front().step_deg <= 0
            || (show_vertical_ ? traces_.front().vertical : traces_.front().horizontal)[index].empty());
    if (traces_.empty() || missing_single)
    {
        painter.drawText(canvas.adjusted(8, 8, -8, -8), Qt::AlignCenter | Qt::TextWordWrap, comparison_
            ? localized("Load or calculate a result with radiation patterns.")
            : localized("Run a calculation to show the pattern."));
        return;
    }

    if (!shared_peak_)
    {
        if (comparison_)
            painter.drawText(canvas.adjusted(8, 8, -8, -8), Qt::AlignCenter | Qt::TextWordWrap,
                localized("Load or calculate a result with radiation patterns."));

        return;
    }

    const auto area = plot_area(canvas);

    if (area.width() <= 0 || area.height() <= 0)
        return;

    const double radius = std::min(area.width(), area.height()) / 2;
    const auto center = area.center();
    const auto radius_for_db = [](double relative_db)
    {
        return std::pow(10.0, std::min(relative_db, 0.0) / 40.0);
    };
    const auto polar = [center, radius](double angle_deg, double relative_radius)
    {
        const double angle = angle_deg * std::numbers::pi / 180.0;
        return center + QPointF(std::cos(angle), -std::sin(angle)) * (radius * relative_radius);
    };

    auto grid_color = colors.text().color();
    grid_color.setAlphaF(0.65F);
    painter.setPen(QPen(grid_color, 1, Qt::DashLine));
    const bool upper_semicircle = show_vertical_ && upper_semicircle_grid_;

    for (const int attenuation : {0, 3, 10, 20, 30, 40})
    {
        const double r = radius * radius_for_db(-attenuation);
        if (upper_semicircle)
            painter.drawArc(QRectF(center.x() - r, center.y() - r, 2 * r, 2 * r), 0, 180 * 16);
        else
            painter.drawEllipse(center, r, r);

        const auto label = localized("%1 dB").arg(-attenuation);
        const bool label_on_left = attenuation == 20 || attenuation == 40;
        const int label_x = label_on_left ? -4 - painter.fontMetrics().horizontalAdvance(label) : 4;
        const double label_y = upper_semicircle ? std::min(-r + 14, -3.0) : -r + 14;
        painter.drawText(center + QPointF(label_x, label_y), label);
    }

    painter.drawLine(polar(0, 1), polar(180, 1));
    painter.drawLine(polar(90, 1), upper_semicircle ? center : polar(270, 1));
    painter.setPen(colors.text().color());
    painter.drawText(polar(0, 1) + QPointF(6, 4), show_vertical_ ? QStringLiteral("+X, 0°") : QStringLiteral("0° +X"));
    painter.drawText(polar(90, 1) + QPointF(-20, -10), show_vertical_ ? QStringLiteral("+Z, 90°") : QStringLiteral("90° +Y"));
    painter.drawText(polar(180, 1) + QPointF(-45, 4), show_vertical_ ? QStringLiteral("−X, 0°") : QStringLiteral("180°"));

    if (!show_vertical_)
        painter.drawText(polar(270, 1) + QPointF(-18, 20), QStringLiteral("270°"));

    const auto draw_trace = [&](const std::vector<float>& values, int step, const QColor& color, Qt::PenStyle style)
    {
        QPainterPath path;
        bool started = false;
        bool uninterrupted = true;
        bool has_signal = false;

        for (std::size_t i = 0; i < values.size(); ++i)
        {
            const double value = values[i];
            if (!is_pattern_sample(value))
            {
                started = false;
                uninterrupted = false;
                continue;
            }

            const double angle = static_cast<double>(i) * step;
            const double relative_radius = value == zero_field_dbi ? 0.0 : radius_for_db(value - *shared_peak_);
            has_signal = has_signal || relative_radius > 0.0;
            // Vertical samples run from -X through +Z to +X, with no lower hemisphere.
            const auto point = polar(show_vertical_ ? 180.0 - angle : angle, relative_radius);

            if (!started)
                path.moveTo(point);
            else
                path.lineTo(point);
            started = true;
        }

        if (!has_signal)
            return;

        if (!show_vertical_ && uninterrupted && values.size() > 2)
            path.closeSubpath();

        painter.setPen(QPen(color, 2.5, style));
        painter.drawPath(path);
    };

    for (const auto& trace : traces_)
    {
        const auto& cut = show_vertical_ ? trace.vertical : trace.horizontal;
        if (component_ == 3)
        {
            draw_trace(cut[0], trace.step_deg, trace.color, Qt::SolidLine);
            draw_trace(cut[1], trace.step_deg, trace.color, Qt::DashLine);
        }
        else
            draw_trace(cut[index], trace.step_deg, trace.color, Qt::SolidLine);
    }

    painter.setPen(colors.text().color());
    const std::array names{localized("vertical pol."), localized("horizontal pol."),
        localized("total field"), localized("vertical solid · horizontal dashed")};
    const auto& first = traces_.front();
    const auto heading = show_vertical_ ? localized("Vertical XZ cut · φ = 0°/180° · ")
        : (comparison_ ? localized("Azimuth φ · ")
                       : localized("Azimuth φ · elevation %1° · ").arg(first.horizontal_elevation_deg, 0, 'f', 1));
    painter.drawText(QRectF(8, 6, canvas.width() - 16, 40), Qt::AlignCenter | Qt::TextWordWrap,
        heading + names[index]);
    const auto scale = comparison_
        ? localized("0 dB = %1 dBi").arg(*shared_peak_, 0, 'f', 2)
        : localized("0 dB = %1 dBi · %2° step%3")
            .arg(*shared_peak_, 0, 'f', 2).arg(first.step_deg).arg(show_vertical_ ? localized(" · upper hemisphere") : QString{});
    painter.drawText(QRectF(8, canvas.height() - scale_caption_space, canvas.width() - 16, 44), Qt::AlignCenter | Qt::TextWordWrap,
        scale);
}

} // namespace qmmana::ui
