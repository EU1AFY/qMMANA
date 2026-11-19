#include "pattern_3d_view.h"

#include "antenna_view/view_rotation.h"
#include "localization/localization.h"

#include <qmmana/core/antenna_model.h>

#include <QEvent>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace qmmana::ui
{
namespace
{

constexpr std::size_t azimuth_count = 360 / Pattern3dView::angular_step_deg;
constexpr double zero_field_dbi = -999.0; // MININEC's logarithm floor.
constexpr double legend_min_db = -40.0;

std::size_t zenith_count(bool above_ground_only)
{
    return (above_ground_only ? 90 : 180) / Pattern3dView::angular_step_deg + 1;
}

bool valid_gain(double gain)
{
    return std::isfinite(gain) && gain != missing_float;
}

QColor gain_color(double relative_db)
{
    const double ratio = std::clamp(relative_db / legend_min_db, 0.0, 1.0);
    return QColor::fromHsvF(static_cast<float>(ratio * 0.64), 0.83F, 0.92F);
}

void draw_axes(QPainter& painter, const QQuaternion& orientation, const QColor& text_color)
{
    const QPointF origin(48, 77);
    const std::array<QVector3D, 3> axes{{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
    const std::array names{QStringLiteral("X"), QStringLiteral("Y"), QStringLiteral("Z")};

    painter.setPen(text_color);
    for (std::size_t axis = 0; axis < axes.size(); ++axis)
    {
        const auto direction = orientation.rotatedVector(axes[axis]);
        const auto tip = origin + QPointF(direction.x(), -direction.y()) * 28;
        painter.drawLine(origin, tip);
        painter.drawText(tip + QPointF(3, -3), names[axis]);
    }
}

void draw_scale(QPainter& painter, const QRectF& area, double peak, bool above_ground_only)
{
    const double width = std::min(area.width() - 112, 220.0);
    const QRectF bar(area.center().x() - width / 2, area.top() + 10, width, 10);
    QLinearGradient colors(bar.topLeft(), bar.topRight());
    for (int step = 0; step <= 8; ++step)
    {
        const auto position = step / 8.0;
        colors.setColorAt(position, gain_color(legend_min_db * (1.0 - position)));
    }
    painter.fillRect(bar, colors);

    painter.drawText(QRectF(area.left(), area.top(), bar.left() - area.left() - 5, 30),
        Qt::AlignVCenter | Qt::AlignRight, localized("%1 dB").arg(legend_min_db));
    painter.drawText(QRectF(bar.right() + 5, area.top(), area.right() - bar.right() - 5, 30),
        Qt::AlignVCenter, localized("%1 dB").arg(0));
    const auto caption = localized("0 dB = %1 dBi").arg(peak, 0, 'f', 2)
        + (above_ground_only ? localized(" · upper hemisphere") : QString{});
    painter.drawText(area.adjusted(0, 30, 0, 0), Qt::AlignCenter, caption);
}

} // namespace

Pattern3dView::Pattern3dView(QWidget* parent)
    : QWidget(parent),
      orientation_(detail::initial_view_orientation())
{
    setMinimumSize(300, 300);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setCursor(Qt::OpenHandCursor);
    setAccessibleName(localized("3D radiation pattern"));
    setAccessibleDescription(localized("3D view · Drag with the left mouse button"));
}

void Pattern3dView::set_samples(std::span<const std::array<double, 3>> samples, bool above_ground_only)
{
    above_ground_only_ = above_ground_only;
    if (samples.size() == azimuth_count * zenith_count(above_ground_only_))
        samples_.assign(samples.begin(), samples.end());
    else
        samples_.clear();

    peak_.reset();
    const auto include_peak = [this](double gain)
    {
        if (valid_gain(gain) && gain != zero_field_dbi && (!peak_ || gain > *peak_))
            peak_ = gain;
    };
    for (const auto& gain : samples_)
        include_peak(gain[2]);

    if (!peak_)
    {
        for (const auto& gain : samples_)
        {
            include_peak(gain[0]);
            include_peak(gain[1]);
        }
    }

    rebuild_mesh();
    update();
}

void Pattern3dView::set_component(int component)
{
    if (component < 0 || component > 2 || component == component_)
        return;

    component_ = component;
    rebuild_mesh();
    update();
}

void Pattern3dView::rebuild_mesh()
{
    vertices_.clear();
    faces_.clear();
    if (!peak_)
        return;

    const auto zeniths = zenith_count(above_ground_only_);
    const auto component = static_cast<std::size_t>(component_);
    constexpr double angle_step = angular_step_deg * std::numbers::pi / 180.0;
    std::vector<std::optional<double>> relative_db(samples_.size());
    vertices_.resize(samples_.size());
    faces_.reserve(2 * azimuth_count * (zeniths - 1));

    for (std::size_t azimuth = 0; azimuth < azimuth_count; ++azimuth)
    {
        const auto phi = static_cast<double>(azimuth) * angle_step;
        const auto x = std::cos(phi);
        const auto y = std::sin(phi);

        for (std::size_t zenith = 0; zenith < zeniths; ++zenith)
        {
            const auto index = azimuth * zeniths + zenith;
            const auto gain = samples_[index][component];
            if (!valid_gain(gain))
                continue;

            const auto db = std::min(0.0, gain - *peak_);
            relative_db[index] = std::max(db, legend_min_db);
            // Same radial scale as the polar cuts, with the zero-field sample at the origin.
            const auto radius = gain == zero_field_dbi ? 0.0 : std::pow(10.0, db / 40.0);
            const auto zenith_deg = zenith * angular_step_deg;
            const auto theta = static_cast<double>(zenith) * angle_step;
            const auto horizontal = zenith_deg == 0 || zenith_deg == 180 ? 0.0 : std::sin(theta);
            const auto z = zenith_deg == 90 ? 0.0 : std::cos(theta);
            vertices_[index] = QVector3D(static_cast<float>(radius * horizontal * x),
                static_cast<float>(radius * horizontal * y), static_cast<float>(radius * z));
        }
    }

    const auto add_face = [&](std::size_t a, std::size_t b, std::size_t c)
    {
        if (!relative_db[a] || !relative_db[b] || !relative_db[c])
            return;

        const auto cross = QVector3D::crossProduct(vertices_[b] - vertices_[a], vertices_[c] - vertices_[a]);
        if (!cross.isNull())
        {
            const auto db = (*relative_db[a] + *relative_db[b] + *relative_db[c]) / 3.0;
            faces_.push_back({{a, b, c}, gain_color(db), cross.normalized()});
        }
    };
    for (std::size_t azimuth = 0; azimuth < azimuth_count; ++azimuth)
    {
        const auto first = azimuth * zeniths;
        const auto next = ((azimuth + 1) % azimuth_count) * zeniths;
        for (std::size_t zenith = 0; zenith + 1 < zeniths; ++zenith)
        {
            add_face(first + zenith, first + zenith + 1, next + zenith + 1);
            add_face(first + zenith, next + zenith + 1, next + zenith);
        }
    }
}

bool Pattern3dView::event(QEvent* event)
{
    if (event->type() == QEvent::UngrabMouse || event->type() == QEvent::Hide)
        end_rotation();

    return QWidget::event(event);
}

void Pattern3dView::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.fillRect(rect(), palette().base());
    const auto text_color = palette().text().color();
    painter.setPen(text_color);
    const QRectF area = QRectF(rect()).adjusted(12, 8, -12, -8);
    const auto plot = area.adjusted(38, 34, -38, -57);

    painter.drawText(QRectF(area.left(), area.top(), area.width(), 32),
        Qt::AlignCenter | Qt::TextWordWrap, localized("3D view · Drag with the left mouse button"));

    if (faces_.empty())
    {
        painter.drawText(plot, Qt::AlignCenter | Qt::TextWordWrap, samples_.empty()
            ? localized("Run a calculation to show the pattern.")
            : localized("No values available"));
        return;
    }

    const auto center = plot.center();
    const double radius = std::min(plot.width(), plot.height()) / 2;
    struct ScreenVertex
    {
        QPointF point;
        float depth;
    };
    std::vector<ScreenVertex> projected;
    projected.reserve(vertices_.size());
    for (const auto& vertex : vertices_)
    {
        const auto view = orientation_.rotatedVector(vertex);
        projected.push_back({center + QPointF(view.x(), -view.y()) * radius, view.z()});
    }

    struct DrawFace
    {
        const Face* face;
        float depth;
    };
    std::vector<DrawFace> sorted;
    sorted.reserve(faces_.size());
    for (const auto& face : faces_)
    {
        const auto [a, b, c] = face.vertices;
        sorted.push_back({&face, projected[a].depth + projected[b].depth + projected[c].depth});
    }
    std::ranges::sort(sorted, {}, &DrawFace::depth);

    const auto light = QVector3D(-0.25F, 0.4F, 1).normalized();
    for (const auto& item : sorted)
    {
        const auto& face = *item.face;
        const auto [a, b, c] = face.vertices;
        const std::array points{projected[a].point, projected[b].point, projected[c].point};
        const auto normal = orientation_.rotatedVector(face.normal);
        const auto brightness = 0.69F + 0.31F * std::max(0.0F, QVector3D::dotProduct(normal, light));
        const auto color = face.color.darker(static_cast<int>(100.0F / brightness));
        painter.setBrush(color);
        painter.setPen(QPen(color, 0.5));
        painter.drawPolygon(points.data(), static_cast<int>(points.size()));
    }

    draw_axes(painter, orientation_, text_color);
    draw_scale(painter, area.adjusted(0, area.height() - 52, 0, 0), *peak_, above_ground_only_);
}

void Pattern3dView::mousePressEvent(QMouseEvent* event)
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

void Pattern3dView::mouseMoveEvent(QMouseEvent* event)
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

void Pattern3dView::mouseReleaseEvent(QMouseEvent* event)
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

void Pattern3dView::rotate_to(QPointF position)
{
    const auto delta = position - *drag_position_;
    if (delta.isNull())
        return;

    drag_position_ = position;
    orientation_ = detail::rotate_view(orientation_, delta, std::min(width(), height()));
    update();
}

void Pattern3dView::end_rotation()
{
    if (drag_position_)
    {
        drag_position_.reset();
        setCursor(Qt::OpenHandCursor);
    }
}

} // namespace qmmana::ui
