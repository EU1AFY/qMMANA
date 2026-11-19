#pragma once

#include <qmmana/core/antenna_model.h>

#include <QPointF>
#include <QWidget>

#include <array>
#include <cstddef>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

namespace qmmana::ui
{

class WireCanvas final : public QWidget
{
public:
    explicit WireCanvas(QWidget* parent = nullptr);

    void set_wires(const std::vector<Wire>& wires);
    void set_projection(int projection);
    void set_selection(const std::vector<std::size_t>& selection);
    void set_mode(int mode);
    void set_plane(double hidden_coordinate);

    std::function<void(std::optional<std::size_t>, bool)> selected;
    std::function<void(std::size_t, bool, std::array<double, 3>)> endpoint_moved;
    std::function<void(std::vector<std::array<double, 3>>)> drawn;

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    using Point = std::array<double, 3>;
    using View = std::pair<QPointF, double>;

    std::array<std::size_t, 3> axes() const noexcept;
    std::optional<View> view() const;
    QPointF project(const Point& point, const View& view) const;
    Point unproject(const QPointF& position, double hidden, const View& view) const;
    Point snap(Point point, const View& view) const;
    std::vector<Point> drawing(const QPointF& position, const View& view) const;
    Point moved_endpoint(const QPointF& position, const View& view) const;
    void hit_test(const QPointF& position, const View& view);
    void cancel_gesture();

    std::vector<Wire> wires_;
    std::vector<std::size_t> selection_;
    int projection_ = 0;
    int mode_ = 0;
    double plane_ = 0;

    std::optional<View> gesture_view_;
    std::optional<std::size_t> pressed_wire_;
    std::optional<bool> pressed_end_;
    QPointF press_;
    QPointF cursor_;
    bool additive_ = false;
    bool dragging_ = false;
};

} // namespace qmmana::ui
