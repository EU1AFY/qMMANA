#pragma once

#include <qmmana/core/antenna_model.h>

#include <QPointF>
#include <QQuaternion>
#include <QWidget>

#include <functional>
#include <optional>

namespace qmmana::ui
{

class AntennaView final : public QWidget
{
public:
    explicit AntennaView(QWidget* parent = nullptr);

    void set_model(const AntennaModel& model);
    void set_result(const CalculationResult* result);
    void clear_result();
    void set_projection(int projection); // 0 XY, 1 XZ, 2 YZ, 3 free rotation.
    void set_show_currents(bool show);

    std::function<void(int)> projection_changed_by_drag;

protected:
    bool event(QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    static constexpr int projection_3d = 3;

    void rotate_to(QPointF position);
    void end_rotation();

    AntennaModel model_;
    std::vector<PulseCurrent> currents_;
    QQuaternion orientation_;
    std::optional<QPointF> drag_position_;
    int projection_ = 1;
    bool show_currents_ = true;
};

} // namespace qmmana::ui
