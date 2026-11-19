#pragma once

#include <QColor>
#include <QPointF>
#include <QQuaternion>
#include <QVector3D>
#include <QWidget>

#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <vector>

namespace qmmana::ui
{

class Pattern3dView final : public QWidget
{
public:
    static constexpr int angular_step_deg = 5;

    explicit Pattern3dView(QWidget* parent = nullptr);

    // Samples follow make_far_field_grid order (azimuth, then zenith).
    void set_samples(std::span<const std::array<double, 3>> samples, bool above_ground_only);
    void set_component(int component); // 0 vertical, 1 horizontal, 2 total.

protected:
    bool event(QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    struct Face
    {
        std::array<std::size_t, 3> vertices;
        QColor color;
        QVector3D normal;
    };

    void rebuild_mesh();
    void rotate_to(QPointF position);
    void end_rotation();

    std::vector<std::array<double, 3>> samples_;
    std::vector<QVector3D> vertices_;
    std::vector<Face> faces_;
    std::optional<double> peak_;
    QQuaternion orientation_;
    std::optional<QPointF> drag_position_;
    int component_ = 2;
    bool above_ground_only_ = false;
};

} // namespace qmmana::ui
