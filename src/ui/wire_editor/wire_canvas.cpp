#include "wire_canvas.h"

#include "localization/localization.h"

#include <QApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPolygonF>

#include <algorithm>
#include <cmath>
#include <numeric>

namespace qmmana::ui
{
namespace
{

constexpr double hit_radius = 8.0;

std::array<double, 3> endpoint(const Wire& wire, bool end)
{
    return end ? std::array{wire.x2_m, wire.y2_m, wire.z2_m} : std::array{wire.x1_m, wire.y1_m, wire.z1_m};
}

bool finite_point(const std::array<double, 3>& point)
{
    return std::ranges::all_of(point, [](double value) { return std::isfinite(value); });
}

double distance(const QPointF& left, const QPointF& right)
{
    return std::hypot(left.x() - right.x(), left.y() - right.y());
}

double segment_distance(const QPointF& position, const QPointF& first, const QPointF& last)
{
    const auto span = last - first;
    const double squared = QPointF::dotProduct(span, span);

    if (squared == 0.0)
        return distance(position, first);

    const double fraction = std::clamp(QPointF::dotProduct(position - first, span) / squared, 0.0, 1.0);
    return distance(position, first + span * fraction);
}

} // namespace

WireCanvas::WireCanvas(QWidget* parent) : QWidget(parent)
{
    setMinimumSize(280, 250);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setFocusPolicy(Qt::StrongFocus);
    setAccessibleName(localized("Wire editor canvas"));
}

void WireCanvas::set_wires(const std::vector<Wire>& wires)
{
    if (wires_ == wires)
        return;

    wires_ = wires;
    cancel_gesture();
    update();
}

void WireCanvas::set_projection(int projection)
{
    if (projection < 0 || projection > 2 || projection_ == projection)
        return;

    projection_ = projection;
    cancel_gesture();
    update();
}

void WireCanvas::set_selection(const std::vector<std::size_t>& selection)
{
    if (selection_ == selection)
        return;

    selection_ = selection;
    cancel_gesture();
    update();
}

void WireCanvas::set_mode(int mode)
{
    if (mode < 0 || mode > 2 || mode_ == mode)
        return;

    mode_ = mode;
    setCursor(mode_ == 0 ? Qt::ArrowCursor : Qt::CrossCursor);
    cancel_gesture();
}

void WireCanvas::set_plane(double hidden_coordinate)
{
    if (!std::isfinite(hidden_coordinate) || plane_ == hidden_coordinate)
        return;

    plane_ = hidden_coordinate;
    cancel_gesture();
}

std::array<std::size_t, 3> WireCanvas::axes() const noexcept
{
    static constexpr std::array<std::array<std::size_t, 3>, 3> projection_axes{{
        {0, 1, 2}, {0, 2, 1}, {1, 2, 0}
    }};
    return projection_axes[static_cast<std::size_t>(projection_)];
}

std::optional<WireCanvas::View> WireCanvas::view() const
{
    const auto dimensions = axes();
    const auto horizontal = dimensions[0];
    const auto vertical = dimensions[1];
    double left = 0.0;
    double right = 0.0;
    double bottom = 0.0;
    double top = 0.0;
    bool have_point = false;

    for (const auto& wire : wires_)
    {
        for (const auto& point : {endpoint(wire, false), endpoint(wire, true)})
        {
            if (!finite_point(point))
                continue;

            if (!have_point)
            {
                left = right = point[horizontal];
                bottom = top = point[vertical];
                have_point = true;
            }
            else
            {
                left = std::min(left, point[horizontal]);
                right = std::max(right, point[horizontal]);
                bottom = std::min(bottom, point[vertical]);
                top = std::max(top, point[vertical]);
            }
        }
    }

    const double span_x = right - left;
    const double span_y = top - bottom;

    if (!std::isfinite(span_x) || !std::isfinite(span_y) || width() <= 60 || height() <= 60)
        return std::nullopt;

    const double minimum_span = span_x == 0.0 && span_y == 0.0 ? 2.0 : 0.001;
    const double scale = std::min((width() - 60.0) / std::max(span_x, minimum_span),
        (height() - 60.0) / std::max(span_y, minimum_span));

    return View{QPointF(std::midpoint(left, right), std::midpoint(bottom, top)), scale};
}

QPointF WireCanvas::project(const Point& point, const View& view) const
{
    const auto dimensions = axes();
    const auto& [middle, scale] = view;
    return {width() / 2.0 + (point[dimensions[0]] - middle.x()) * scale,
        height() / 2.0 - (point[dimensions[1]] - middle.y()) * scale};
}

WireCanvas::Point WireCanvas::unproject(const QPointF& position, double hidden_value, const View& view) const
{
    const auto [horizontal, vertical, hidden] = axes();
    const auto& [middle, scale] = view;
    Point point{};
    point[horizontal] = middle.x() + (position.x() - width() / 2.0) / scale;
    point[vertical] = middle.y() - (position.y() - height() / 2.0) / scale;
    point[hidden] = hidden_value;
    return point;
}

WireCanvas::Point WireCanvas::snap(Point point, const View& view) const
{
    const auto hidden = axes()[2];
    const auto pixel = project(point, view);
    double best = hit_radius;

    for (std::size_t i = 0; i < wires_.size(); ++i)
    {
        if (pressed_wire_ == i)
            continue;

        for (const auto& candidate : {endpoint(wires_[i], false), endpoint(wires_[i], true)})
        {
            if (candidate[hidden] != point[hidden] || !finite_point(candidate))
                continue;

            const double separation = distance(pixel, project(candidate, view));

            if (separation < best)
            {
                best = separation;
                point = candidate;
            }
        }
    }

    return point;
}

std::vector<WireCanvas::Point> WireCanvas::drawing(const QPointF& position, const View& view) const
{
    const auto first = snap(unproject(press_, plane_, view), view);
    const auto last = snap(unproject(position, plane_, view), view);

    if (!finite_point(first) || !finite_point(last) || first == last)
        return {};

    if (mode_ == 1)
        return {first, last};

    const auto dimensions = axes();
    const auto horizontal = dimensions[0];
    const auto vertical = dimensions[1];

    if (first[horizontal] == last[horizontal] || first[vertical] == last[vertical])
        return {};

    auto lower = first;
    lower[horizontal] = last[horizontal];
    auto upper = first;
    upper[vertical] = last[vertical];
    return {first, lower, last, upper, first};
}

WireCanvas::Point WireCanvas::moved_endpoint(const QPointF& position, const View& view) const
{
    auto next = endpoint(wires_[*pressed_wire_], *pressed_end_);
    const auto dimensions = axes();
    next[dimensions[0]] += (position.x() - press_.x()) / view.second;
    next[dimensions[1]] -= (position.y() - press_.y()) / view.second;
    return snap(next, view);
}

void WireCanvas::hit_test(const QPointF& position, const View& view)
{
    double best_end = hit_radius;
    double best_line = hit_radius;
    std::optional<std::size_t> closest_line;

    for (std::size_t i = 0; i < wires_.size(); ++i)
    {
        const auto first = endpoint(wires_[i], false);
        const auto last = endpoint(wires_[i], true);

        if (!finite_point(first) || !finite_point(last))
            continue;

        const auto a = project(first, view);
        const auto b = project(last, view);
        const double from_start = distance(position, a);
        const double from_end = distance(position, b);
        const double nearest = std::min(from_start, from_end);
        const bool tie = nearest == best_end && pressed_wire_
            && std::ranges::find(selection_, i) != selection_.end()
            && std::ranges::find(selection_, *pressed_wire_) == selection_.end();

        if (nearest < best_end || tie)
        {
            best_end = nearest;
            pressed_wire_ = i;
            pressed_end_ = from_end < from_start;
        }

        if (const double separation = segment_distance(position, a, b); separation < best_line)
        {
            best_line = separation;
            closest_line = i;
        }
    }

    if (!pressed_wire_)
        pressed_wire_ = closest_line;
}

void WireCanvas::cancel_gesture()
{
    if (!gesture_view_)
        return;

    gesture_view_.reset();
    pressed_wire_.reset();
    pressed_end_.reset();
    dragging_ = false;
    update();
}

void WireCanvas::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.fillRect(rect(), palette().base());
    const auto projection = gesture_view_ ? gesture_view_ : view();
    const auto text = palette().text().color();

    if (!projection)
    {
        painter.setPen(text);
        painter.drawText(rect().adjusted(8, 8, -8, -8), Qt::AlignCenter | Qt::TextWordWrap,
            localized("Coordinate range is too large to display."));
        return;
    }

    const auto origin = project({}, *projection);
    painter.setPen(QPen(palette().mid().color(), 1, Qt::DotLine));

    if (origin.x() >= 0.0 && origin.x() <= width())
        painter.drawLine(QPointF(origin.x(), 0.0), QPointF(origin.x(), height()));

    if (origin.y() >= 0.0 && origin.y() <= height())
        painter.drawLine(QPointF(0.0, origin.y()), QPointF(width(), origin.y()));

    const auto normal = palette().link().color();
    const auto highlight = palette().highlight().color();

    for (std::size_t i = 0; i < wires_.size(); ++i)
    {
        const auto& wire = wires_[i];
        const auto first = endpoint(wire, false);
        const auto last = endpoint(wire, true);

        if (!finite_point(first) || !finite_point(last))
            continue;

        const bool is_selected = std::ranges::find(selection_, i) != selection_.end();
        const bool disabled = wire.radius_m == 0.0;
        const auto wire_color = disabled ? palette().mid().color() : normal;
        const auto color = is_selected ? highlight : wire_color;
        const auto a = project(first, *projection);
        const auto b = project(last, *projection);
        painter.setPen(QPen(color, is_selected ? 3.0 : 1.5, disabled ? Qt::DashLine : Qt::SolidLine));
        painter.drawLine(a, b);
        painter.setPen(QPen(color, 1.5));
        const double marker = is_selected ? 4.0 : 2.5;
        painter.drawEllipse(a, marker, marker);
        painter.drawEllipse(b, marker, marker);
        painter.setPen(text);
        painter.drawText((a + b) / 2.0 + QPointF(6.0, -6.0), QString::number(static_cast<qulonglong>(i + 1)));
    }

    if (!dragging_)
        return;

    painter.setPen(QPen(highlight, 2, Qt::DashLine));

    if (mode_ == 0 && pressed_end_)
    {
        const auto fixed = endpoint(wires_[*pressed_wire_], !*pressed_end_);
        const auto moved = moved_endpoint(cursor_, *projection);

        if (finite_point(moved))
        {
            const auto position = project(moved, *projection);
            painter.drawLine(project(fixed, *projection), position);
            painter.drawEllipse(position, 4.0, 4.0);
        }
    }
    else if (mode_ != 0)
    {
        QPolygonF outline;

        for (const auto& point : drawing(cursor_, *projection))
            outline.append(project(point, *projection));

        if (!outline.isEmpty())
            painter.drawPolyline(outline);
    }
}

void WireCanvas::mousePressEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton)
    {
        QWidget::mousePressEvent(event);
        return;
    }

    setFocus(Qt::MouseFocusReason);
    cancel_gesture();
    gesture_view_ = view();

    if (!gesture_view_)
        return;

    press_ = cursor_ = event->position();
    additive_ = event->modifiers().testFlag(Qt::ControlModifier);

    if (mode_ == 0)
        hit_test(press_, *gesture_view_);

    event->accept();
}

void WireCanvas::mouseMoveEvent(QMouseEvent* event)
{
    if (!gesture_view_)
    {
        QWidget::mouseMoveEvent(event);
        return;
    }

    cursor_ = event->position();
    dragging_ = dragging_ || (cursor_ - press_).manhattanLength() >= QApplication::startDragDistance();

    if (dragging_)
        update();

    event->accept();
}

void WireCanvas::mouseReleaseEvent(QMouseEvent* event)
{
    if (!gesture_view_ || event->button() != Qt::LeftButton)
    {
        QWidget::mouseReleaseEvent(event);
        return;
    }

    const auto release = event->position();
    const bool drag = dragging_ || (release - press_).manhattanLength() >= QApplication::startDragDistance();
    const auto wire = pressed_wire_;
    const auto end = pressed_end_;
    event->accept();

    if (mode_ == 0)
    {
        if (drag && end)
        {
            const auto moved = moved_endpoint(release, *gesture_view_);
            const bool changed = finite_point(moved) && moved != endpoint(wires_[*wire], *end);
            cancel_gesture();

            if (changed && endpoint_moved)
                endpoint_moved(*wire, *end, moved);
        }
        else
        {
            cancel_gesture();

            if (!drag && selected)
                selected(wire, additive_);
        }
    }
    else
    {
        auto points = drag ? drawing(release, *gesture_view_) : std::vector<Point>{};
        cancel_gesture();

        if (!points.empty() && drawn)
            drawn(std::move(points));
    }
}

void WireCanvas::focusOutEvent(QFocusEvent* event)
{
    cancel_gesture();
    QWidget::focusOutEvent(event);
}

void WireCanvas::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Escape && gesture_view_)
    {
        cancel_gesture();
        event->accept();
        return;
    }

    QWidget::keyPressEvent(event);
}

void WireCanvas::resizeEvent(QResizeEvent* event)
{
    cancel_gesture();
    QWidget::resizeEvent(event);
}

} // namespace qmmana::ui
