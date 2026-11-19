#include "antenna_view.h"

#include "localization/localization.h"
#include "view_rotation.h"

#include <QApplication>
#include <QEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPen>
#include <QVector3D>

#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>

namespace qmmana::ui
{
namespace
{

struct ViewWire
{
    std::array<double, 3> beginning;
    std::array<double, 3> end;
    bool disabled = false;
};

bool finite_point(const std::array<double, 3>& point)
{
    return std::all_of(point.begin(), point.end(), [](double value)
    {
        return std::isfinite(value);
    });
}

std::vector<ViewWire> display_wires(const AntennaModel& model)
{
    std::vector<ViewWire> result;
    const auto& stack = model.stack;

    if (stack.horizontal_count < 1 || stack.vertical_count < 1 || model.wires.empty() ||
        static_cast<std::size_t>(stack.horizontal_count) > max_wires / model.wires.size() ||
        static_cast<std::size_t>(stack.vertical_count) >
            max_wires / (model.wires.size() * static_cast<std::size_t>(stack.horizontal_count)))
        return result;

    double z = 0;

    if (stack.vertical_count > 1 && stack.vertical_direction != 1)
    {
        z = -static_cast<double>(stack.vertical_count - 1) * stack.vertical_spacing_m;

        if (stack.vertical_direction == 0)
            z /= 2;
    }

    // PulsePosition exposes physical aZ, including MININEC's HeightOff.
    // Apply that same offset to input-wire endpoints before overlaying pulses.
    if (model.environment.type != 0)
        z += model.environment.height_m;

    for (int v = 0; v < stack.vertical_count; ++v, z += stack.vertical_spacing_m)
    {
        double y = -static_cast<double>(stack.horizontal_count - 1) * stack.horizontal_spacing_m / 2;

        for (int h = 0; h < stack.horizontal_count; ++h, y += stack.horizontal_spacing_m)
        {
            for (const auto& wire : model.wires)
            {
                ViewWire item{{wire.x1_m, wire.y1_m + y, wire.z1_m + z},
                              {wire.x2_m, wire.y2_m + y, wire.z2_m + z}, wire.radius_m == 0};

                if (finite_point(item.beginning) && finite_point(item.end))
                    result.push_back(item);
            }
        }
    }

    return result;
}

QQuaternion planar_orientation(int projection)
{
    // Match the fixed view's horizontal and vertical axes in screen space.
    if (projection == 1) // XZ
        return QQuaternion::fromAxes({1, 0, 0}, {0, 0, -1}, {0, 1, 0});
    if (projection == 2) // YZ
        return QQuaternion::fromAxes({0, 0, 1}, {1, 0, 0}, {0, 1, 0});

    return {}; // XY
}

} // namespace

AntennaView::AntennaView(QWidget* parent)
    : QWidget(parent), orientation_(detail::initial_view_orientation())
{
    setMinimumSize(280, 280);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setCursor(Qt::OpenHandCursor);
}

void AntennaView::set_model(const AntennaModel& model)
{
    model_ = model;
    update();
}

void AntennaView::set_result(const CalculationResult* result)
{
    if (result)
        currents_ = result->pulses;
    else
        currents_.clear();
    update();
}

void AntennaView::clear_result()
{
    currents_.clear();
    update();
}

void AntennaView::set_projection(int projection)
{
    if (projection < 0 || projection > projection_3d || projection == projection_)
        return;

    end_rotation();
    projection_ = projection;
    update();
}

void AntennaView::set_show_currents(bool show)
{
    show_currents_ = show;
    update();
}

bool AntennaView::event(QEvent* event)
{
    if (event->type() == QEvent::UngrabMouse || event->type() == QEvent::Hide)
        end_rotation();

    return QWidget::event(event);
}

void AntennaView::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton)
    {
        drag_position_ = event->position();
        setCursor(Qt::ClosedHandCursor);
        event->accept();
    }
    else
        QWidget::mousePressEvent(event);
}

void AntennaView::mouseMoveEvent(QMouseEvent* event)
{
    if (drag_position_ && event->buttons().testFlag(Qt::LeftButton))
    {
        rotate_to(event->position());
        event->accept();
    }
    else
    {
        end_rotation();
        QWidget::mouseMoveEvent(event);
    }
}

void AntennaView::mouseReleaseEvent(QMouseEvent* event)
{
    if (drag_position_ && event->button() == Qt::LeftButton)
    {
        rotate_to(event->position());
        end_rotation();
        event->accept();
    }
    else
        QWidget::mouseReleaseEvent(event);
}

void AntennaView::rotate_to(QPointF position)
{
    const QPointF delta = position - *drag_position_;
    const bool from_plane = projection_ != projection_3d;

    if ((delta.x() == 0 && delta.y() == 0) || (from_plane && delta.manhattanLength() < QApplication::startDragDistance()))
        return;

    drag_position_ = position;

    if (from_plane)
    {
        orientation_ = planar_orientation(projection_);
        projection_ = projection_3d;
    }

    orientation_ = detail::rotate_view(orientation_, delta, std::min(width(), height()));
    update();

    if (from_plane && projection_changed_by_drag)
        projection_changed_by_drag(projection_);
}

void AntennaView::end_rotation()
{
    if (drag_position_)
    {
        drag_position_.reset();
        setCursor(Qt::OpenHandCursor);
    }
}

void AntennaView::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.fillRect(rect(), palette().base());
    const auto wires = display_wires(model_);
    const auto text_color = palette().text().color();
    painter.setPen(text_color);

    if (wires.empty())
    {
        painter.drawText(rect().adjusted(16, 16, -16, -16), Qt::AlignCenter | Qt::TextWordWrap,
            localized("Add wires or correct the stack dimensions to view the antenna."));
        return;
    }

    const bool free_rotation = projection_ == projection_3d;
    const std::size_t horizontal_axis = projection_ == 2 ? 1 : 0;
    const std::size_t vertical_axis = projection_ == 0 ? 1 : 2;
    auto low = wires.front().beginning;
    auto high = low;
    const auto bound = [&](const std::array<double, 3>& point)
    {
        for (std::size_t axis = 0; axis < point.size(); ++axis)
        {
            low[axis] = std::min(low[axis], point[axis]);
            high[axis] = std::max(high[axis], point[axis]);
        }
    };

    for (const auto& wire : wires)
    {
        bound(wire.beginning);
        bound(wire.end);
    }

    if (show_currents_)
    {
        for (const auto& pulse : currents_)
            if (finite_point(pulse.position_m))
                bound(pulse.position_m);
    }

    const QRectF area = QRectF(rect()).adjusted(48, 44, -48, -58);

    if (area.width() <= 0 || area.height() <= 0)
        return;

    std::array<double, 3> center{};

    for (std::size_t axis = 0; axis < center.size(); ++axis)
        center[axis] = std::midpoint(low[axis], high[axis]);

    double width_m = high[horizontal_axis] - low[horizontal_axis];
    double height_m = high[vertical_axis] - low[vertical_axis];
    std::array<QPointF, 3> projected_axes{};

    if (free_rotation)
    {
        std::array<double, 3> half_extents{};
        const std::array axes{QVector3D(1, 0, 0), QVector3D(0, 1, 0), QVector3D(0, 0, 1)};

        for (std::size_t axis = 0; axis < axes.size(); ++axis)
        {
            half_extents[axis] = std::max(high[axis] - center[axis], center[axis] - low[axis]);
            const auto direction = orientation_.rotatedVector(axes[axis]);
            projected_axes[axis] = QPointF(direction.x(), direction.y());
        }

        // A sphere around the model keeps the fit constant as the view rotates.
        width_m = height_m = 2.0 * std::hypot(half_extents[0], half_extents[1], half_extents[2]);
    }

    if (!std::isfinite(width_m) || !std::isfinite(height_m))
    {
        painter.drawText(rect().adjusted(8, 8, -8, -8), Qt::AlignCenter | Qt::TextWordWrap,
            localized("Coordinate range is too large to display."));
        return;
    }

    const double extent = std::max({width_m, height_m, 0.01});
    const double dx = std::max(width_m, extent * 0.1);
    const double dy = std::max(height_m, extent * 0.1);
    const double scale = std::min(area.width() / dx, area.height() / dy) * 0.88;
    const auto project = [&](const std::array<double, 3>& point)
    {
        if (!free_rotation)
            return QPointF(point[horizontal_axis] - center[horizontal_axis],
                           point[vertical_axis] - center[vertical_axis]);

        QPointF projected;

        for (std::size_t axis = 0; axis < point.size(); ++axis)
            projected += projected_axes[axis] * (point[axis] - center[axis]);

        return projected;
    };
    const auto screen = [&](const std::array<double, 3>& point)
    {
        const auto projected = project(point);
        return QPointF(area.center().x() + projected.x() * scale,
                       area.center().y() - projected.y() * scale);
    };

    if (!free_rotation)
    {
        const auto origin = screen({0, 0, 0});
        auto guide_color = text_color;
        guide_color.setAlphaF(0.65F);
        painter.save();
        painter.setClipRect(area);
        painter.setPen(QPen(guide_color, 1, Qt::DashLine));
        painter.drawLine(QPointF(area.left(), origin.y()), QPointF(area.right(), origin.y()));
        painter.drawLine(QPointF(origin.x(), area.top()), QPointF(origin.x(), area.bottom()));

        if (model_.environment.type != 0 && vertical_axis == 2)
        {
            painter.setPen(QPen(QColor(111, 129, 70), 2));
            painter.drawLine(QPointF(area.left(), origin.y()), QPointF(area.right(), origin.y()));
        }

        painter.restore();
    }

    int number = 0;

    for (const auto& wire : wires)
    {
        ++number;
        const auto first = screen(wire.beginning);
        const auto last = screen(wire.end);
        painter.setPen(QPen(wire.disabled ? palette().mid().color() : QColor(34, 115, 176),
                            wire.disabled ? 1.5 : 2.5, wire.disabled ? Qt::DashLine : Qt::SolidLine));
        painter.drawLine(first, last);
        painter.drawEllipse(first, 2.5, 2.5);
        painter.drawEllipse(last, 2.5, 2.5);
        painter.setPen(text_color);
        painter.drawText((first + last) / 2 + QPointF(5, -5), QString::number(number));
    }

    double maximum_current = 0;

    if (show_currents_)
    {
        for (const auto& pulse : currents_)
        {
            const auto magnitude = std::abs(pulse.amperes);

            if (std::isfinite(magnitude))
                maximum_current = std::max(maximum_current, magnitude);
        }

        for (const auto& pulse : currents_)
        {
            const auto magnitude = std::abs(pulse.amperes);

            if (!finite_point(pulse.position_m) || !std::isfinite(magnitude) || maximum_current <= 0)
                continue;
            const double ratio = magnitude / maximum_current;
            const auto hue = static_cast<float>((1.0 - ratio) * 0.65);
            const QColor color = QColor::fromHsvF(hue, 0.9F, 0.9F);
            painter.setPen(QPen(color, 1));
            painter.setBrush(color);
            painter.drawEllipse(screen(pulse.position_m), 2.0 + ratio * 4.0, 2.0 + ratio * 4.0);
        }

        painter.setBrush(Qt::NoBrush);
    }

    const std::array axes{QStringLiteral("X"), QStringLiteral("Y"), QStringLiteral("Z")};
    painter.setPen(text_color);
    const QRectF heading(10, 6, width() - 20, 28);

    if (free_rotation)
    {
        painter.drawText(heading, Qt::AlignCenter, localized("3D view · Drag with the left mouse button"));
        const QPointF origin(area.left() - 14, area.top() + 31);

        for (std::size_t axis = 0; axis < axes.size(); ++axis)
        {
            const auto direction = projected_axes[axis];
            const auto tip = origin + 22.0 * QPointF(direction.x(), -direction.y());
            painter.drawLine(origin, tip);
            painter.drawText(tip + QPointF(3, -3), axes[axis]);
        }
    }
    else
    {
        painter.drawText(heading, Qt::AlignCenter,
            localized("%1%2 projection · m · stacked wire numbers").arg(axes[horizontal_axis], axes[vertical_axis]));
        painter.drawText(QPointF(area.right(), area.bottom() + 20), axes[horizontal_axis] + QStringLiteral(" →"));
        painter.drawText(QPointF(area.left() - 28, area.top()), axes[vertical_axis] + QStringLiteral(" ↑"));
    }

    painter.drawText(QRectF(10, height() - 40, width() - 20, 32), Qt::AlignCenter | Qt::TextWordWrap,
        maximum_current > 0 ? localized("Current |I|: blue → red · max %1 A").arg(maximum_current, 0, 'g', 5)
                            : localized("Disabled wires are dashed · Auto scale"));
}

} // namespace qmmana::ui
