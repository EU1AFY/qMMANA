#pragma once

#include <QPointF>
#include <QQuaternion>

#include <algorithm>
#include <cmath>

namespace qmmana::ui::detail
{

inline QQuaternion initial_view_orientation()
{
    return QQuaternion::fromAxisAndAngle(1.0F, 0.0F, 0.0F, -60.0F) *
           QQuaternion::fromAxisAndAngle(0.0F, 0.0F, 1.0F, -135.0F);
}

inline QQuaternion rotate_view(const QQuaternion& orientation, QPointF delta, int view_size)
{
    const double distance = std::hypot(delta.x(), delta.y());
    if (distance == 0)
        return orientation;

    const auto rotation = QQuaternion::fromAxisAndAngle(static_cast<float>(delta.y() / distance),
        static_cast<float>(delta.x() / distance), 0.0F,
        static_cast<float>(180.0 * distance / std::max(1, view_size)));
    return (rotation * orientation).normalized();
}

} // namespace qmmana::ui::detail
