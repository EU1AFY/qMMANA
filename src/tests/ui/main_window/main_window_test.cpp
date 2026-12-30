#include "controlled_ui_calculation.h"
#include "hide_observer.h"
#include "table_paint_probe.h"

#include "antenna_view/antenna_view.h"
#include "main_window/main_window.h"
#include "pattern_view/pattern_view.h"
#include "result_comparison_tab/result_comparison_tab.h"

#include <qmmana/io/maa_codec.h>
#include <qmmana/io/mab_codec.h>
#include <qmmana/io/mao_codec.h>
#include <qmmana/version.h>

#include <gtest/gtest.h>

#include <QAbstractItemDelegate>
#include <QAbstractSpinBox>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QEventLoop>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHeaderView>
#include <QImage>
#include <QItemSelectionModel>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMouseEvent>
#include <QMessageBox>
#include <QObject>
#include <QPainter>
#include <QPalette>
#include <QProxyStyle>
#include <QPushButton>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSettings>
#include <QSpinBox>
#include <QString>
#include <QStyleOptionViewItem>
#include <QTabWidget>
#include <QTableView>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolButton>
#include <QVariant>
#include <QWheelEvent>

#include <algorithm>
#include <array>
#include <chrono>
#include <complex>
#include <condition_variable>
#include <cstdlib>
#include <future>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{

using namespace std::chrono_literals;

void expect_visible_dashes(QWidget& view, const QRect& sample)
{
    view.resize(320, 320);

    for (const bool dark : {true, false})
    {
        SCOPED_TRACE(dark ? "Dark palette" : "Light palette");
        const QColor background = dark ? QColor(24, 24, 24) : QColor(240, 240, 240);
        const QColor text = dark ? QColor(240, 240, 240) : QColor(24, 24, 24);
        auto palette = view.palette();
        palette.setColor(QPalette::Base, background);
        palette.setColor(QPalette::Text, text);
        palette.setColor(QPalette::Mid, background);
        view.setPalette(palette);

        QImage image(view.size(), QImage::Format_RGB32);
        image.fill(background);
        view.render(&image);

        const int background_gray = qGray(background.rgb());
        int strongest_difference = 0;
        int weakest_difference = 255;

        for (int x = sample.left(); x <= sample.right(); ++x)
        {
            int column_difference = 0;

            for (int y = sample.top(); y <= sample.bottom(); ++y)
            {
                const int difference = qGray(image.pixel(x, y)) - background_gray;
                column_difference = std::max(column_difference, std::abs(difference));
            }

            strongest_difference = std::max(strongest_difference, column_difference);
            weakest_difference = std::min(weakest_difference, column_difference);
        }

        EXPECT_GE(strongest_difference, 32);
        EXPECT_GE(strongest_difference - weakest_difference, 24);
    }
}

TEST(AntennaView, AxesAreVisibleInLightAndDarkPalettes)
{
    qmmana::AntennaModel model;
    model.wires.push_back({-1, 0, -1, 1, 0, 1, 0.001, 20});
    qmmana::ui::AntennaView view;
    view.set_model(model);

    // Sample the horizontal axis to the left of the wire crossing.
    expect_visible_dashes(view, QRect(80, 151, 40, 5));
}

TEST(PatternView, GridIsDashedInLightAndDarkPalettes)
{
    qmmana::CalculationResult result;
    result.pattern_step_deg = 90;
    result.horizontal_pattern[2] = {0, 0, 0, 0};
    qmmana::ui::PatternView view;
    view.set_result(&result);

    // Sample the horizontal axis between two rings.
    expect_visible_dashes(view, QRect(85, 152, 14, 5));
}

void expect_upper_vertical_grid(qmmana::ui::PatternView& horizontal_cut, qmmana::ui::PatternView& vertical_cut)
{
    QPalette colors;
    colors.setColor(QPalette::Base, Qt::white);
    colors.setColor(QPalette::Text, Qt::black);
    const auto render_cut = [&](qmmana::ui::PatternView& cut)
    {
        QImage image(320, 320, QImage::Format_RGB32);
        QPainter painter(&image);
        cut.paint_to(painter, image.rect(), colors);
        painter.end();
        return image;
    };

    const auto horizontal = render_cut(horizontal_cut);
    const auto vertical = render_cut(vertical_cut);
    const QRect upper_area(187, 58, 66, 83);
    const QRect lower_area(53, 166, 214, 99);
    QImage background(vertical.size(), vertical.format());
    background.fill(Qt::white);
    EXPECT_NE(vertical.copy(upper_area), background.copy(upper_area));
    EXPECT_EQ(vertical.copy(lower_area), background.copy(lower_area));
    EXPECT_NE(horizontal.copy(lower_area), background.copy(lower_area));
}

TEST(MainWindow, RadiationTabShowsOnlyTheUpperHalfOfTheVerticalGrid)
{
    qmmana::ui::MainWindow window;
    auto* const component = window.findChild<QComboBox*>(QStringLiteral("patternComponent"));
    ASSERT_NE(component, nullptr);
    std::vector<qmmana::ui::PatternView*> cuts;
    for (auto* child : component->parentWidget()->findChildren<QWidget*>(QString(), Qt::FindDirectChildrenOnly))
    {
        if (auto* cut = dynamic_cast<qmmana::ui::PatternView*>(child))
            cuts.push_back(cut);
    }
    ASSERT_EQ(cuts.size(), 2U);

    qmmana::CalculationResult result;
    result.pattern_step_deg = 90;
    result.gain_dbi = 0.0F;
    result.horizontal_pattern[2] = {-999.0F, -999.0F, -999.0F, -999.0F};
    result.vertical_pattern[2] = {-999.0F, -999.0F, -999.0F};
    for (auto* cut : cuts)
        cut->set_result(&result);
    expect_upper_vertical_grid(*cuts[0], *cuts[1]);
}

TEST(ResultComparisonTab, ShowsOnlyTheUpperHalfOfTheVerticalGrid)
{
    QAction add;
    qmmana::ui::ResultComparisonTab tab(add, nullptr);
    auto* const horizontal = dynamic_cast<qmmana::ui::PatternView*>(
        tab.findChild<QWidget*>(QStringLiteral("comparisonHorizontalPattern")));
    auto* const vertical = dynamic_cast<qmmana::ui::PatternView*>(
        tab.findChild<QWidget*>(QStringLiteral("comparisonVerticalPattern")));
    ASSERT_NE(horizontal, nullptr);
    ASSERT_NE(vertical, nullptr);

    qmmana::CalculationResult current;
    current.pattern_step_deg = 2;
    current.horizontal_pattern[2].assign(180, 0.0F);
    current.vertical_pattern[2].assign(91, 0.0F);
    tab.set_current({}, &current);

    qmmana::MabResult saved;
    saved.pattern_step_deg = 1;
    saved.horizontal_pattern[2].fill(-10.0F);
    saved.vertical_pattern[2].fill(-10.0F);
    ASSERT_TRUE(tab.add_saved(QStringLiteral("comparison.mab"), saved));
    expect_upper_vertical_grid(*horizontal, *vertical);
}

TEST(PatternView, NullPolarizationStaysEmptyAndBothCutsUseTotalGain)
{
    qmmana::CalculationResult result;
    result.pattern_step_deg = 2;
    result.gain_dbi = 5.0F;
    result.horizontal_pattern[0].assign(180, -999.0F);
    result.vertical_pattern[0].assign(91, -999.0F);
    result.horizontal_pattern[1].assign(180, 5.0F);
    result.vertical_pattern[1].assign(91, -5.0F);
    result.horizontal_pattern[2] = result.horizontal_pattern[1];
    result.vertical_pattern[2] = result.vertical_pattern[1];

    qmmana::ui::PatternView view;
    view.set_result(&result);
    view.resize(320, 320);
    const QColor trace_color(28, 117, 184);
    const auto trace_end_on_x_axis = [&](int component)
    {
        view.set_component(component);
        QImage rendered(view.size(), QImage::Format_RGB32);
        view.render(&rendered);
        for (int x = 275; x >= 160; --x)
        {
            if (rendered.pixelColor(x, 154) == trace_color)
                return x;
        }

        return -1;
    };

    EXPECT_EQ(trace_end_on_x_axis(0), -1);
    EXPECT_NEAR(trace_end_on_x_axis(1), 260, 3);

    view.set_vertical(true);
    EXPECT_EQ(trace_end_on_x_axis(0), -1);
    EXPECT_NEAR(trace_end_on_x_axis(1), 216, 3);
}

TEST(PatternView, OverlayUsesOneDbScaleForDifferentAngularGrids)
{
    qmmana::CalculationResult inner;
    inner.pattern_step_deg = 2;
    inner.horizontal_pattern[2].assign(180, -10.0F);
    qmmana::CalculationResult outer;
    outer.pattern_step_deg = 1;
    outer.horizontal_pattern[2].assign(360, 0.0F);
    const std::array series{qmmana::ui::PatternSeries{&inner, QColor(230, 20, 20)},
                            qmmana::ui::PatternSeries{&outer, QColor(20, 20, 230)}};
    qmmana::ui::PatternView view;
    view.set_comparison(series, 0.0);
    view.resize(320, 320);
    QImage rendered(view.size(), QImage::Format_RGB32);
    rendered.fill(Qt::white);
    view.render(&rendered);

    int last_red = -1;
    int last_blue = -1;
    for (int x = 175; x < 275; ++x)
    {
        const QColor pixel = rendered.pixelColor(x, 154);
        if (pixel.red() > 180 && pixel.green() < 90 && pixel.blue() < 90)
            last_red = x;
        if (pixel.blue() > 180 && pixel.green() < 90 && pixel.red() < 90)
            last_blue = x;
    }

    ASSERT_GT(last_red, 0);
    ASSERT_GT(last_blue, 0);
    EXPECT_NEAR(last_blue - last_red, 44, 3);
}

bool wait_until_enabled(QAction& action)
{
    if (action.isEnabled())
        return true;

    QEventLoop loop;
    QTimer watchdog;
    watchdog.setSingleShot(true);

    QObject::connect(&watchdog, &QTimer::timeout, &loop, &QEventLoop::quit);

    // MainWindow reenables the action while consuming completion. Queue this
    // check so its summary/result update has finished before the test resumes.
    QObject::connect(&action, &QAction::changed, &loop, [&action, &loop]
    {
        if (action.isEnabled())
            loop.quit();
    }, Qt::QueuedConnection);

    watchdog.start(2000);
    loop.exec();
    return action.isEnabled();
}

QAction* file_action(const QWidget& window, QKeySequence::StandardKey key)
{
    for (auto* action : window.findChildren<QAction*>())
    {
        if (action->shortcut() == QKeySequence(key))
            return action;
    }

    return nullptr;
}

bool select_file(QAction& action, const QString& path)
{
    const auto native_dialogs_disabled = QCoreApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    const auto restore_dialogs = qScopeGuard([native_dialogs_disabled]
    {
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs, native_dialogs_disabled);
    });

    bool selected = false;
    bool timed_out = false;
    QTimer selection;
    selection.setSingleShot(true);
    QObject::connect(&selection, &QTimer::timeout, [&]
    {
        auto* const dialog = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());

        if (dialog)
        {
            // A visible Qt file dialog may keep the prefilled name while its
            // editor has focus. Save As must replace that name before accepting.
            if (auto* const focus = dialog->focusWidget())
                focus->clearFocus();
            dialog->selectFile(path);
            static_cast<QDialog*>(dialog)->accept();
            selected = true;
        }
    });

    QTimer watchdog;
    QObject::connect(&watchdog, &QTimer::timeout, [&]
    {
        timed_out = true;

        if (auto* const dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget()))
            dialog->reject();
    });

    watchdog.start(2000);
    selection.start(0);
    action.trigger();
    return selected && !timed_out;
}

int dismiss_print_preview(QAction& action)
{
    int pages = 0;
    QTimer watchdog;
    watchdog.setSingleShot(true);
    QObject::connect(&watchdog, &QTimer::timeout, []
    {
        ADD_FAILURE() << "Timed out waiting for the report preview";
        if (auto* const dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget()))
            dialog->reject();
    });
    QTimer::singleShot(0, &watchdog, [&]
    {
        if (auto* const dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget()))
        {
            if (const auto* const page = dialog->findChild<QSpinBox*>(QStringLiteral("printPreviewPage")))
                pages = page->maximum();

            dialog->reject();
        }
    });

    watchdog.start(2000);
    action.trigger();
    return pages;
}

std::size_t pdf_page_count(const QByteArray& document)
{
    const QRegularExpression page_type(QStringLiteral(R"(/Type\s*/Page\b)"));
    const auto content = QString::fromLatin1(document);
    auto pages = page_type.globalMatch(content);
    std::size_t count = 0;

    while (pages.hasNext())
    {
        pages.next();
        ++count;
    }

    return count;
}

void send_mouse(QWidget& widget, QEvent::Type type, QPoint position, Qt::MouseButton button, Qt::MouseButtons buttons)
{
    QMouseEvent event(type, QPointF(position), QPointF(widget.mapToGlobal(position)),
                      button, buttons, Qt::NoModifier);
    QCoreApplication::sendEvent(&widget, &event);
}

void drag_mouse(QWidget& widget, QPoint start, QPoint target, Qt::MouseButton button = Qt::LeftButton)
{
    send_mouse(widget, QEvent::MouseButtonPress, start, button, button);
    send_mouse(widget, QEvent::MouseMove, target, Qt::NoButton, button);
    send_mouse(widget, QEvent::MouseButtonRelease, target, button, Qt::NoButton);
}

void dismiss_unexpected_warning(QTimer& timer)
{
    QObject::connect(&timer, &QTimer::timeout, &timer, []
    {
        if (auto* const warning = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
        {
            ADD_FAILURE() << warning->text().toStdString();
            warning->accept();
        }
    });
    timer.start(0);
}

TEST(MainWindow, AntennaViewStartsRotationFromAnyFixedProjection)
{
    constexpr std::array fixed_projections{"XY", "XZ", "YZ"};
    std::array<QImage, fixed_projections.size()> first_rotated_views;

    for (std::size_t index = 0; index < fixed_projections.size(); ++index)
    {
        SCOPED_TRACE(fixed_projections[index]);
        qmmana::ui::MainWindow window;
        auto* const tabs = qobject_cast<QTabWidget*>(window.centralWidget());
        auto* const view = window.findChild<QWidget*>(QStringLiteral("antennaView"));
        auto* const projection = window.findChild<QComboBox*>(QStringLiteral("antennaViewProjection"));
        ASSERT_NE(tabs, nullptr);
        ASSERT_NE(view, nullptr);
        ASSERT_NE(projection, nullptr);

        tabs->setCurrentWidget(view->parentWidget());
        window.show();
        ASSERT_TRUE(view->isVisible());
        const auto fixed_projection = QString::fromLatin1(fixed_projections[index]);
        projection->setCurrentText(fixed_projection);
        ASSERT_EQ(projection->currentText(), fixed_projection);

        const auto render_antenna = [view]
        {
            QImage image(view->size(), QImage::Format_RGB32);
            image.fill(Qt::black);
            view->render(&image);
            const int horizontal_margin = view->width() / 4;
            const int vertical_margin = view->height() / 4;
            return image.copy(view->rect().adjusted(horizontal_margin, vertical_margin,
                                                   -horizontal_margin, -vertical_margin));
        };
        const QPoint start = view->rect().center();
        const int distance = std::min(view->width(), view->height()) / 8;
        const QPoint first_move = start + QPoint(distance, 0);
        const QPoint last_move = first_move + QPoint(distance, -distance);
        const auto planar = render_antenna();

        send_mouse(*view, QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
        send_mouse(*view, QEvent::MouseButtonRelease, start, Qt::LeftButton, Qt::NoButton);
        EXPECT_EQ(projection->currentText(), fixed_projection);
        drag_mouse(*view, start, last_move, Qt::RightButton);
        EXPECT_EQ(projection->currentText(), fixed_projection);
        EXPECT_EQ(render_antenna(), planar);

        send_mouse(*view, QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
        EXPECT_EQ(projection->currentText(), fixed_projection);
        send_mouse(*view, QEvent::MouseMove, first_move, Qt::NoButton, Qt::LeftButton);
        ASSERT_EQ(projection->currentText(), QStringLiteral("3D"));
        first_rotated_views[index] = render_antenna();
        send_mouse(*view, QEvent::MouseMove, last_move, Qt::NoButton, Qt::LeftButton);
        const auto rotated = render_antenna();
        EXPECT_NE(rotated, first_rotated_views[index]);
        send_mouse(*view, QEvent::MouseButtonRelease, last_move, Qt::LeftButton, Qt::NoButton);

        projection->setCurrentText(fixed_projection);
        EXPECT_EQ(render_antenna(), planar);
        projection->setCurrentText(QStringLiteral("3D"));
        EXPECT_EQ(render_antenna(), rotated);
    }

    // Each gesture begins from its own plane, even with the same initial 3D camera.
    EXPECT_NE(first_rotated_views[0], first_rotated_views[1]);
    EXPECT_NE(first_rotated_views[0], first_rotated_views[2]);
    EXPECT_NE(first_rotated_views[1], first_rotated_views[2]);
}

TEST(MainWindow, BuildsAndRotatesThe3dRadiationPattern)
{
    std::vector<std::vector<qmmana::FarFieldDirection>> grids;
    std::vector<bool> reused_solution;
    qmmana::ui::MainWindow window([&](const qmmana::AntennaModel& model,
                                      const qmmana::CalculationParameters& parameters,
                                      const qmmana::CalculationCallbacks& callbacks)
    {
        grids.push_back(parameters.far_field);
        auto result = qmmana::calculate_antenna(model, parameters, callbacks);
        reused_solution.push_back(parameters.far_field_solution &&
                                  parameters.far_field_solution == result.far_field_solution);
        return result;
    });
    auto* const tabs = qobject_cast<QTabWidget*>(window.centralWidget());
    auto* const view = window.findChild<QWidget*>(QStringLiteral("radiationPattern3d"));
    auto* const mode = window.findChild<QComboBox*>(QStringLiteral("patternMode"));
    auto* const component = window.findChild<QComboBox*>(QStringLiteral("patternComponent"));
    auto* const calculate = window.findChild<QAction*>(QStringLiteral("calculateAction"));
    auto* const summary = window.findChild<QLabel*>(QStringLiteral("calculationSummary"));
    ASSERT_TRUE(tabs && view && mode && component && calculate && summary);
    tabs->setCurrentWidget(view->parentWidget());
    // Keep the plot geometry identical when Qt lays out the 2D and 3D pages.
    view->setFixedSize(640, 480);
    window.show();
    ASSERT_EQ(mode->currentText(), QStringLiteral("2D"));
    EXPECT_FALSE(view->isVisible());

    const auto render = [view]
    {
        QImage image(view->size(), QImage::Format_RGB32);
        view->render(&image);
        return image.copy(view->rect().adjusted(100, 100, -100, -100));
    };
    // Platform text rendering can produce saturated pixels in the empty-state label.
    const auto empty_plot = render();

    QTimer warning;
    dismiss_unexpected_warning(warning);
    calculate->trigger();
    ASSERT_TRUE(wait_until_enabled(*calculate));
    ASSERT_EQ(grids.size(), 1U);
    EXPECT_TRUE(grids.front().empty());
    const auto summary_2d = summary->text();

    mode->setCurrentText(QStringLiteral("3D"));
    ASSERT_TRUE(view->isVisible());
    for (auto* button : view->parentWidget()->findChildren<QToolButton*>())
        EXPECT_NE(button->defaultAction(), calculate);
    ASSERT_TRUE(wait_until_enabled(*calculate));
    ASSERT_EQ(grids.size(), 2U);
    EXPECT_EQ(reused_solution, (std::vector<bool>{false, true}));
    ASSERT_EQ(grids[1].size(), 2664U);
    EXPECT_EQ(grids[1].back(), (qmmana::FarFieldDirection{180, 355}));
    EXPECT_EQ(summary->text(), summary_2d);

    const auto has_surface = [&empty_plot](const QImage& image)
    {
        if (image.size() != empty_plot.size())
            return false;
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x)
                if (image.pixel(x, y) != empty_plot.pixel(x, y) && image.pixelColor(x, y).saturation() > 120)
                    return true;
        return false;
    };
    const auto initial = render();
    ASSERT_TRUE(has_surface(initial));
    const auto center = view->rect().center();
    drag_mouse(*view, center, center + QPoint(100, -70));
    const auto rotated = render();
    EXPECT_NE(initial, rotated);
    EXPECT_EQ(view->cursor().shape(), Qt::OpenHandCursor);

    component->setCurrentIndex(0);
    EXPECT_NE(render(), rotated);
    component->setCurrentIndex(2);
    EXPECT_EQ(render(), rotated);
    mode->setCurrentText(QStringLiteral("2D"));
    EXPECT_FALSE(view->isVisible());
    mode->setCurrentText(QStringLiteral("3D"));
    EXPECT_EQ(render(), rotated);
    ASSERT_EQ(grids.size(), 2U);

    QComboBox* ground = nullptr;
    for (auto* combo : window.findChildren<QComboBox*>())
        if (combo->findText(QStringLiteral("Perfect ground")) >= 0)
            ground = combo;
    ASSERT_NE(ground, nullptr);
    auto* const form = qobject_cast<QFormLayout*>(ground->parentWidget()->layout());
    ASSERT_NE(form, nullptr);
    QDoubleSpinBox* height = nullptr;
    for (int row = 0; row < form->rowCount(); ++row)
    {
        const auto* label_item = form->itemAt(row, QFormLayout::LabelRole);
        auto* const label = label_item ? qobject_cast<QLabel*>(label_item->widget()) : nullptr;
        if (label && label->text() == QStringLiteral("Height above ground, m"))
            height = qobject_cast<QDoubleSpinBox*>(form->itemAt(row, QFormLayout::FieldRole)->widget());
    }
    ASSERT_NE(height, nullptr);
    height->setValue(5);
    ground->setCurrentText(QStringLiteral("Perfect ground"));
    EXPECT_EQ(render(), empty_plot);
    calculate->trigger();
    ASSERT_TRUE(wait_until_enabled(*calculate));
    ASSERT_EQ(grids.size(), 3U);
    EXPECT_EQ(reused_solution, (std::vector<bool>{false, true, false}));
    ASSERT_EQ(grids.back().size(), 1368U);
    EXPECT_EQ(grids.back().back(), (qmmana::FarFieldDirection{90, 355}));
    EXPECT_TRUE(has_surface(render()));
}

TEST(MainWindow, WireHighlightFollowsTheCurrentCell)
{
    qmmana::ui::MainWindow window;
    auto* const wires = window.findChild<QTableView*>(QStringLiteral("antennaTable0"));
    ASSERT_NE(wires, nullptr);
    const auto first = wires->model()->index(0, 0);
    const auto next = wires->model()->index(0, 1);
    ASSERT_TRUE(first.isValid());
    ASSERT_TRUE(next.isValid());

    auto* const selection = wires->selectionModel();
    wires->setCurrentIndex(first);
    ASSERT_TRUE(selection->isSelected(first));

    selection->setCurrentIndex(next, QItemSelectionModel::NoUpdate);

    const auto selected = selection->selectedIndexes();
    ASSERT_EQ(selected.size(), 1);
    EXPECT_EQ(selected.front(), next);
}

TEST(MainWindow, WireEditorSplitsAndMovesTheDipoleWithItsFeed)
{
    qmmana::ui::MainWindow window;
    auto* const selection = window.findChild<QListWidget*>(QStringLiteral("wireEditorSelection"));
    auto* const move_x = window.findChild<QDoubleSpinBox*>(QStringLiteral("wireEditorMoveX"));
    auto* const apply = window.findChild<QPushButton*>(QStringLiteral("wireEditorApply"));
    auto* const split = window.findChild<QPushButton*>(QStringLiteral("wireEditorSplit"));
    auto* const wires = window.findChild<QTableView*>(QStringLiteral("antennaTable0"));
    auto* const sources = window.findChild<QTableView*>(QStringLiteral("antennaTable1"));
    ASSERT_NE(selection, nullptr);
    ASSERT_NE(move_x, nullptr);
    ASSERT_NE(apply, nullptr);
    ASSERT_NE(split, nullptr);
    ASSERT_NE(wires, nullptr);
    ASSERT_NE(sources, nullptr);
    ASSERT_EQ(selection->count(), 1);
    selection->item(0)->setSelected(true);
    ASSERT_TRUE(split->isEnabled());

    QTimer dismiss_warning;
    dismiss_unexpected_warning(dismiss_warning);
    split->click();

    const auto* const wire_model = wires->model();
    const auto* const source_model = sources->model();
    const auto feed = [&]
    {
        return source_model->index(0, 0).data(Qt::EditRole).toString();
    };
    ASSERT_EQ(wire_model->rowCount(), 2);
    EXPECT_DOUBLE_EQ(wire_model->index(0, 4).data(Qt::EditRole).toDouble(), 0.0);
    EXPECT_DOUBLE_EQ(wire_model->index(1, 1).data(Qt::EditRole).toDouble(), 0.0);
    EXPECT_EQ(feed(), QStringLiteral("w2b"));
    ASSERT_EQ(selection->selectedItems().size(), 2);
    ASSERT_TRUE(apply->isEnabled());

    move_x->setValue(1.25);
    apply->click();

    EXPECT_DOUBLE_EQ(wire_model->index(0, 0).data(Qt::EditRole).toDouble(), 1.25);
    EXPECT_DOUBLE_EQ(wire_model->index(1, 3).data(Qt::EditRole).toDouble(), 1.25);
    EXPECT_EQ(feed(), QStringLiteral("w2b"));
}

TEST(MainWindow, DrawsAClosedRectangleInTheXZPlane)
{
    qmmana::ui::MainWindow window;
    auto* const tabs = qobject_cast<QTabWidget*>(window.centralWidget());
    auto* const editor = window.findChild<QWidget*>(QStringLiteral("wireEditor"));
    auto* const canvas = window.findChild<QWidget*>(QStringLiteral("wireCanvas"));
    auto* const projection = window.findChild<QComboBox*>(QStringLiteral("wireEditorProjection"));
    auto* const tool = window.findChild<QComboBox*>(QStringLiteral("wireEditorTool"));
    auto* const wires = window.findChild<QTableView*>(QStringLiteral("antennaTable0"));
    ASSERT_NE(tabs, nullptr);
    ASSERT_NE(editor, nullptr);
    ASSERT_NE(canvas, nullptr);
    ASSERT_NE(projection, nullptr);
    ASSERT_NE(tool, nullptr);
    ASSERT_NE(wires, nullptr);

    tabs->setCurrentWidget(editor);
    window.show();
    projection->setCurrentText(QStringLiteral("XZ"));
    tool->setCurrentText(QStringLiteral("Draw rectangle"));
    ASSERT_TRUE(canvas->isVisible());

    QTimer dismiss_warning;
    dismiss_unexpected_warning(dismiss_warning);
    drag_mouse(*canvas, QPoint(canvas->width() / 4, canvas->height() / 4),
               QPoint(canvas->width() * 3 / 4, canvas->height() * 3 / 4));

    const auto* const model = wires->model();
    ASSERT_EQ(model->rowCount(), 5);
    const auto endpoint = [model](int row, int column)
    {
        return std::array{model->index(row, column).data(Qt::EditRole).toDouble(),
                          model->index(row, column + 1).data(Qt::EditRole).toDouble(),
                          model->index(row, column + 2).data(Qt::EditRole).toDouble()};
    };
    const auto first_corner = endpoint(1, 0);
    const auto opposite_corner = endpoint(3, 0);
    EXPECT_NE(first_corner[0], opposite_corner[0]);
    EXPECT_NE(first_corner[2], opposite_corner[2]);

    for (int row = 1; row <= 4; ++row)
    {
        SCOPED_TRACE(row);
        const auto start = endpoint(row, 0);
        const auto end = endpoint(row, 3);
        EXPECT_DOUBLE_EQ(start[1], 0.0);
        EXPECT_NE(start, end);
        EXPECT_EQ(end, endpoint(row == 4 ? 1 : row + 1, 0));
        EXPECT_NE(start[0] == end[0], start[2] == end[2]);
    }
}

TEST(MainWindow, PreviewsACompositeProfileAndAppliesItOnlyOnConfirmation)
{
    qmmana::ui::MainWindow window;
    auto* const edit = window.findChild<QPushButton*>(QStringLiteral("compositeProfilesButton"));
    auto* const wires = window.findChild<QTableView*>(QStringLiteral("antennaTable0"));
    ASSERT_NE(edit, nullptr);
    ASSERT_NE(wires, nullptr);
    const auto* const wire_model = wires->model();
    ASSERT_NE(wire_model, nullptr);
    ASSERT_EQ(wire_model->rowCount(), 1);
    const auto wire_radius = [wire_model]
    {
        return wire_model->index(0, 6).data(Qt::EditRole).toDouble();
    };
    const double original_radius = wire_radius();
    constexpr double profile_reference = -0.0025;

    for (const auto decision : {QDialogButtonBox::Cancel, QDialogButtonBox::Ok})
    {
        SCOPED_TRACE(decision == QDialogButtonBox::Cancel ? "Cancel" : "Confirm");
        bool edited = false;
        QTimer watchdog;
        watchdog.setSingleShot(true);

        QObject::connect(&watchdog, &QTimer::timeout, &watchdog, []
        {
            ADD_FAILURE() << "The composite-profile editor did not close.";

            if (auto* const dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget()))
                dialog->reject();
        });

        QTimer::singleShot(0, &watchdog, [&]
        {
            auto* const dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            ASSERT_NE(dialog, nullptr);
            const auto close_on_failure = qScopeGuard([dialog]
            {
                if (dialog->isVisible())
                    dialog->reject();
            });
            ASSERT_EQ(dialog->objectName(), QStringLiteral("compositeProfilesDialog"));
            auto* const profiles = dialog->findChild<QListWidget*>(QStringLiteral("compositeProfileList"));
            auto* const add = dialog->findChild<QPushButton*>(QStringLiteral("compositeAddProfile"));
            auto* const reference = dialog->findChild<QLineEdit*>(QStringLiteral("compositeProfileReference"));
            auto* const type = dialog->findChild<QComboBox*>(QStringLiteral("compositeProfileType"));
            auto* const add_section = dialog->findChild<QPushButton*>(QStringLiteral("compositeAddSection"));
            auto* const sections = dialog->findChild<QTableWidget*>(QStringLiteral("compositeSectionsTable"));
            auto* const assign = dialog->findChild<QPushButton*>(QStringLiteral("compositeAssignProfile"));
            auto* const preview = dialog->findChild<QPushButton*>(QStringLiteral("compositePreviewButton"));
            auto* const breakdown = dialog->findChild<QTableWidget*>(QStringLiteral("compositePreviewTable"));
            auto* const buttons = dialog->findChild<QDialogButtonBox*>(QStringLiteral("compositeProfileButtons"));
            ASSERT_NE(profiles, nullptr);
            ASSERT_NE(add, nullptr);
            ASSERT_NE(reference, nullptr);
            ASSERT_NE(type, nullptr);
            ASSERT_NE(add_section, nullptr);
            ASSERT_NE(sections, nullptr);
            ASSERT_NE(assign, nullptr);
            ASSERT_NE(preview, nullptr);
            ASSERT_NE(breakdown, nullptr);
            ASSERT_NE(buttons, nullptr);
            ASSERT_EQ(profiles->count(), 0);
            ASSERT_TRUE(add->isEnabled());
            add->click();

            ASSERT_EQ(profiles->count(), 1);
            reference->setText(QStringLiteral("-0.0025"));
            type->setCurrentIndex(3);
            ASSERT_TRUE(add_section->isEnabled());
            add_section->click();

            ASSERT_EQ(sections->rowCount(), 2);
            ASSERT_NE(sections->item(0, 0), nullptr);
            ASSERT_NE(sections->item(0, 1), nullptr);
            sections->item(0, 0)->setText(QStringLiteral("2"));
            sections->item(0, 1)->setText(QStringLiteral("0.002"));
            ASSERT_TRUE(assign->isEnabled());
            assign->click();

            ASSERT_TRUE(preview->isEnabled());
            preview->click();
            ASSERT_EQ(breakdown->rowCount(), 2);
            ASSERT_NE(breakdown->item(0, 6), nullptr);
            ASSERT_NE(breakdown->item(0, 7), nullptr);
            EXPECT_DOUBLE_EQ(breakdown->item(0, 6)->text().toDouble(), 0.002);
            EXPECT_NEAR(breakdown->item(0, 7)->text().toDouble(), 2.0, 1.0e-12);
            EXPECT_DOUBLE_EQ(wire_radius(), original_radius);

            auto* const close = buttons->button(decision);
            ASSERT_NE(close, nullptr);
            close->click();
            edited = !dialog->isVisible() && dialog->result() ==
                (decision == QDialogButtonBox::Cancel ? QDialog::Rejected : QDialog::Accepted);
        });

        watchdog.start(2000);
        edit->click();

        ASSERT_TRUE(edited);
        EXPECT_DOUBLE_EQ(wire_radius(), decision == QDialogButtonBox::Cancel ? original_radius : profile_reference);
        EXPECT_EQ(window.isWindowModified(), decision == QDialogButtonBox::Ok);
    }

    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("composite-profile.maa"));
    auto* const save = file_action(window, QKeySequence::Save);
    ASSERT_NE(save, nullptr);
    ASSERT_TRUE(select_file(*save, path));
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    const auto bytes = file.readAll();
    const auto saved = qmmana::parse_maa({bytes.constData(), static_cast<std::size_t>(bytes.size())});
    ASSERT_EQ(saved.model.composite_wires.size(), 1U);
    EXPECT_DOUBLE_EQ(saved.model.composite_wires.front().reference_radius_m, profile_reference);
    EXPECT_EQ(saved.model.composite_wires.front().type, 3);
    const auto& sections = saved.model.composite_wires.front().sections;
    ASSERT_EQ(sections.size(), 2U);
    EXPECT_EQ(sections.front(), (qmmana::CompositeSection{2.0, 0.002}));
    EXPECT_DOUBLE_EQ(sections.back().length_m, qmmana::composite_remainder_length_m);
    ASSERT_EQ(saved.model.wires.size(), 1U);
    EXPECT_DOUBLE_EQ(saved.model.wires.front().radius_m, profile_reference);
}

TEST(MainWindow, ExpandsTheStackIntoASeparateEditableDocument)
{
    qmmana::ui::MainWindow window;
    auto* const expand = window.findChild<QPushButton*>(QStringLiteral("expandStackButton"));
    auto* const original_wires = window.findChild<QTableView*>(QStringLiteral("antennaTable0"));
    ASSERT_NE(expand, nullptr);
    ASSERT_NE(original_wires, nullptr);
    EXPECT_FALSE(expand->isEnabled());

    const auto labels = window.findChildren<QLabel*>();
    const auto label = std::ranges::find_if(labels, [](const QLabel* item)
    {
        return item->text() == QStringLiteral("Horizontal stack count");
    });
    ASSERT_NE(label, labels.end());
    auto* const count = qobject_cast<QSpinBox*>((*label)->buddy());
    ASSERT_NE(count, nullptr);
    count->setValue(2);
    ASSERT_TRUE(expand->isEnabled());

    const auto previous_windows = QApplication::topLevelWidgets();
    QTimer dismiss_warning;
    dismiss_unexpected_warning(dismiss_warning);
    expand->click();

    std::vector<std::unique_ptr<qmmana::ui::MainWindow>> opened;

    for (auto* candidate : QApplication::topLevelWidgets())
    {
        if (previous_windows.contains(candidate))
            continue;

        if (auto* antenna = dynamic_cast<qmmana::ui::MainWindow*>(candidate))
            opened.emplace_back(antenna);
    }

    ASSERT_EQ(opened.size(), 1U);
    const auto& expanded = *opened.front();
    EXPECT_EQ(expanded.parentWidget(), nullptr);
    EXPECT_TRUE(expanded.isWindowModified());
    EXPECT_EQ(original_wires->model()->rowCount(), 1);
    EXPECT_EQ(count->value(), 2);

    const auto* const wires = expanded.findChild<QTableView*>(QStringLiteral("antennaTable0"));
    const auto* const sources = expanded.findChild<QTableView*>(QStringLiteral("antennaTable1"));
    const auto* const expand_again = expanded.findChild<QPushButton*>(QStringLiteral("expandStackButton"));
    ASSERT_NE(wires, nullptr);
    ASSERT_NE(sources, nullptr);
    ASSERT_NE(expand_again, nullptr);
    EXPECT_FALSE(expand_again->isEnabled());
    ASSERT_EQ(wires->model()->rowCount(), 2);
    ASSERT_EQ(sources->model()->rowCount(), 2);
    EXPECT_EQ(sources->model()->index(1, 0).data(Qt::EditRole).toString(), QStringLiteral("w2c"));
    EXPECT_DOUBLE_EQ(sources->model()->index(1, 2).data(Qt::EditRole).toDouble(), 5.0);
}

TEST(MainWindow, WireHeadersLeaveSpaceInsideTheTableFrame)
{
    qmmana::ui::MainWindow window;
    auto* const wires = window.findChild<QTableView*>(QStringLiteral("antennaTable0"));
    ASSERT_NE(wires, nullptr);
    wires->setLayoutDirection(Qt::LeftToRight);
    window.show();

    const auto* const columns = wires->horizontalHeader();
    const auto* const rows = wires->verticalHeader();
    ASSERT_TRUE(columns->isVisible());
    ASSERT_TRUE(rows->isVisible());

    EXPECT_NE(wires->frameShape(), QFrame::NoFrame);
    const auto frame = wires->frameRect();
    EXPECT_GE(columns->geometry().top() - frame.top(), 3);
    EXPECT_GE(rows->geometry().left() - frame.left(), 3);
    EXPECT_GE(frame.right() - columns->geometry().right(), 3);
}

TEST(MainWindow, DragsTheFirstAndLastWireColumnBordersToResizeThem)
{
    qmmana::ui::MainWindow window;
    auto* const wires = window.findChild<QTableView*>(QStringLiteral("antennaTable0"));
    ASSERT_NE(wires, nullptr);
    wires->setLayoutDirection(Qt::LeftToRight);
    window.show();
    auto* const header = wires->horizontalHeader();
    auto* const viewport = header->viewport();
    ASSERT_GT(header->count(), 1);

    for (const int column : std::array{0, header->count() - 1})
    {
        SCOPED_TRACE(column);
        const int width = header->sectionSize(column);
        const QPoint border(header->sectionViewportPosition(column) + width - 1,
                            viewport->height() / 2);
        ASSERT_TRUE(viewport->rect().contains(border));
        drag_mouse(*viewport, border, border + QPoint(24, 0));

        EXPECT_GT(header->sectionSize(column), width);
    }
}

TEST(MainWindow, KeepsWireRowHeightWhenDraggingItsBorder)
{
    qmmana::ui::MainWindow window;
    auto* const wires = window.findChild<QTableView*>(QStringLiteral("antennaTable0"));
    ASSERT_NE(wires, nullptr);
    window.show();
    auto* const header = wires->verticalHeader();
    auto* const viewport = header->viewport();
    ASSERT_GT(header->count(), 0);

    const int height = wires->rowHeight(0);
    const QPoint border(viewport->width() / 2, header->sectionViewportPosition(0) + height - 1);
    ASSERT_TRUE(viewport->rect().contains(border));
    drag_mouse(*viewport, border, border + QPoint(0, 24));

    EXPECT_EQ(wires->rowHeight(0), height);
}

TEST(MainWindow, WireCellUnderThePointerDoesNotStayHighlightedAfterKeyboardNavigation)
{
    TablePaintProbe style;
    qmmana::ui::MainWindow window;
    auto* const wires = window.findChild<QTableView*>(QStringLiteral("antennaTable0"));
    ASSERT_NE(wires, nullptr);
    wires->setStyle(&style);
    window.show();

    const auto first = wires->model()->index(0, 0);
    const auto next = wires->model()->index(0, 1);
    wires->setCurrentIndex(first);
    auto* const viewport = wires->viewport();
    const auto position = wires->visualRect(first).center();
    ASSERT_EQ(wires->indexAt(position), first);
    viewport->setMouseTracking(true);
    QMouseEvent hover(QEvent::MouseMove, QPointF(position), QPointF(viewport->mapToGlobal(position)),
                      Qt::NoButton, Qt::NoButton, Qt::NoModifier);
    QCoreApplication::sendEvent(viewport, &hover);
    QKeyEvent move(QEvent::KeyPress, Qt::Key_Right, Qt::NoModifier);
    QCoreApplication::sendEvent(wires, &move);
    ASSERT_EQ(wires->currentIndex(), next);

    QImage frame(viewport->size(), QImage::Format_ARGB32_Premultiplied);
    style.recording = true;
    viewport->render(&frame);

    EXPECT_TRUE(style.hovered_background_seen);
    EXPECT_FALSE(style.hovered_background_highlighted);
    EXPECT_FALSE(style.hovered_item_seen);
    ASSERT_EQ(style.highlighted_cells.size(), 1);
    EXPECT_EQ(style.highlighted_cells.front(), next);
}

TEST(MainWindow, EnterEditsTheCurrentWireCellAndThenCommitsIt)
{
    qmmana::ui::MainWindow window;
    auto* const wires = window.findChild<QTableView*>(QStringLiteral("antennaTable0"));
    ASSERT_NE(wires, nullptr);
    const auto cell = wires->model()->index(0, 6);
    ASSERT_TRUE(cell.isValid());
    wires->setCurrentIndex(cell);

    for (const auto key : std::array{Qt::Key_Return, Qt::Key_Enter})
    {
        SCOPED_TRACE(key);
        const auto modifiers = key == Qt::Key_Enter ? Qt::KeypadModifier : Qt::NoModifier;
        QKeyEvent start(QEvent::KeyPress, key, modifiers);
        QCoreApplication::sendEvent(wires, &start);
        auto* const editor = qobject_cast<QLineEdit*>(wires->indexWidget(cell));
        ASSERT_NE(editor, nullptr);

        const auto value = key == Qt::Key_Enter ? QStringLiteral("0.003") : QStringLiteral("0.002");
        editor->setText(value);
        QKeyEvent commit(QEvent::KeyPress, key, modifiers);
        QCoreApplication::sendEvent(editor, &commit);
        QCoreApplication::sendPostedEvents(wires->itemDelegateForIndex(cell), QEvent::MetaCall);

        EXPECT_DOUBLE_EQ(wires->model()->data(cell, Qt::EditRole).toDouble(), value.toDouble());
        EXPECT_EQ(wires->currentIndex(), cell);
        ASSERT_EQ(wires->indexWidget(cell), nullptr);
    }
}

TEST(MainWindow, MouseWheelPreservesInputValuesAndRemainsAvailableForScrolling)
{
    qmmana::ui::MainWindow window;
    const auto check_wheel = [](QWidget& input, const char* value_property)
    {
        SCOPED_TRACE(input.metaObject()->className());
        const auto value = input.property(value_property);
        ASSERT_TRUE(value.isValid());

        for (const int delta : std::array{120, -120})
        {
            SCOPED_TRACE(delta);
            QWheelEvent wheel(QPointF{}, QPointF{}, QPoint{}, QPoint(0, delta),
                              Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
            QCoreApplication::sendEvent(&input, &wheel);

            EXPECT_EQ(input.property(value_property), value);
            EXPECT_FALSE(wheel.isAccepted());
        }
    };

    const auto spin_boxes = window.findChildren<QAbstractSpinBox*>();
    ASSERT_FALSE(spin_boxes.isEmpty());

    for (auto* input : spin_boxes)
    {
        if (input->isEnabled())
            check_wheel(*input, "value");
    }

    const auto combo_boxes = window.findChildren<QComboBox*>();
    ASSERT_FALSE(combo_boxes.isEmpty());

    for (auto* input : combo_boxes)
        check_wheel(*input, "currentIndex");
}

TEST(MainWindow, OpensSavedMabResultsAndSavesTheModelSeparately)
{
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const auto legacy_path = directory.filePath(QStringLiteral("saved.mab"));
    const auto model_path = directory.filePath(QStringLiteral("antenna.maa"));
    qmmana::MabDocument saved;
    saved.antenna.model.name = "Binary antenna";
    saved.antenna.model.frequency_mhz = 17.0;
    saved.antenna.model.wires = {{0, -5, 0, 0, 5, 0, 0.001, 20}};
    saved.antenna.model.sources = {{"w1c", 0, 1}};
    saved.antenna.working_frequency_mhz = 17.25;
    auto& result = saved.result.emplace();
    result.name = saved.antenna.model.name;
    result.summary.environment_type = 1;
    result.summary.height_m = 5.0F;
    result.summary.frequency_mhz = 17.125F;
    result.summary.resistance_ohm = 73.5F;
    result.pattern_step_deg = 2;
    const auto original_bytes = qmmana::serialize_mab(saved);

    QFile legacy_file(legacy_path);
    ASSERT_TRUE(legacy_file.open(QIODevice::WriteOnly));
    ASSERT_EQ(legacy_file.write(original_bytes.data(), static_cast<qint64>(original_bytes.size())),
              static_cast<qint64>(original_bytes.size()));
    legacy_file.close();

    ControlledUiCalculation in_progress;
    std::vector<std::pair<qmmana::Environment, qmmana::CalculationParameters>> requests;
    qmmana::ui::MainWindow window([&](const qmmana::AntennaModel& model,
                                      const qmmana::CalculationParameters& parameters,
                                      const qmmana::CalculationCallbacks& callbacks)
    {
        requests.emplace_back(model.environment, parameters);
        if (requests.size() == 3)
            return in_progress.executor()(model, parameters, callbacks);
        return qmmana::calculate_antenna(model, parameters, callbacks);
    });
    auto* const open = file_action(window, QKeySequence::Open);
    auto* const save = file_action(window, QKeySequence::Save);
    auto* const save_result = window.findChild<QAction*>(QStringLiteral("saveResultAction"));
    auto* const calculate = window.findChild<QAction*>(QStringLiteral("calculateAction"));
    auto* const summary = window.findChild<QLabel*>(QStringLiteral("calculationSummary"));
    auto* const mode = window.findChild<QComboBox*>(QStringLiteral("patternMode"));
    ASSERT_NE(open, nullptr);
    ASSERT_NE(save, nullptr);
    ASSERT_NE(save_result, nullptr);
    ASSERT_NE(calculate, nullptr);
    ASSERT_NE(summary, nullptr);
    ASSERT_NE(mode, nullptr);

    QTimer warning;
    dismiss_unexpected_warning(warning);
    ASSERT_TRUE(select_file(*open, legacy_path));
    EXPECT_TRUE(summary->text().contains(QStringLiteral("Saved calculation result")));
    EXPECT_TRUE(summary->text().contains(QStringLiteral("73.500")));
    const auto saved_summary = summary->text();
    ASSERT_TRUE(calculate->isEnabled());
    mode->setCurrentText(QStringLiteral("3D"));
    ASSERT_FALSE(calculate->isEnabled());
    ASSERT_TRUE(wait_until_enabled(*calculate));
    ASSERT_EQ(requests.size(), 1U);
    EXPECT_EQ(requests[0].first.type, 1);
    EXPECT_DOUBLE_EQ(requests[0].first.height_m, 5.0);
    EXPECT_DOUBLE_EQ(requests[0].second.frequency_mhz, 17.125);
    EXPECT_EQ(requests[0].second.far_field.size(), 1368U);
    EXPECT_EQ(summary->text(), saved_summary);

    mode->setCurrentText(QStringLiteral("2D"));
    mode->setCurrentText(QStringLiteral("3D"));
    EXPECT_TRUE(calculate->isEnabled());
    ASSERT_TRUE(save_result->isEnabled());
    const auto copy_path = directory.filePath(QStringLiteral("copy.mab"));
    ASSERT_TRUE(select_file(*save_result, copy_path));
    QFile result_copy(copy_path);
    ASSERT_TRUE(result_copy.open(QIODevice::ReadOnly));
    const auto copy_bytes = result_copy.readAll();
    const auto copied = qmmana::parse_mab({copy_bytes.constData(), static_cast<std::size_t>(copy_bytes.size())});
    EXPECT_EQ(copied.result, saved.result);
    ASSERT_TRUE(select_file(*save, model_path));

    ASSERT_TRUE(legacy_file.open(QIODevice::ReadOnly));
    const auto actual_legacy = legacy_file.readAll();
    EXPECT_EQ(std::string_view(original_bytes),
              std::string_view(actual_legacy.constData(), static_cast<std::size_t>(actual_legacy.size())));
    QFile model_file(model_path);
    ASSERT_TRUE(model_file.open(QIODevice::ReadOnly));
    const auto actual_model = model_file.readAll();
    model_file.close();
    const auto opened_model = qmmana::parse_maa({actual_model.constData(), static_cast<std::size_t>(actual_model.size())}).model;
    EXPECT_EQ(opened_model.name, saved.antenna.model.name);
    EXPECT_EQ(opened_model.environment.type, saved.antenna.model.environment.type);

    ASSERT_TRUE(select_file(*open, model_path));
    EXPECT_FALSE(save_result->isEnabled());
    ASSERT_TRUE(select_file(*open, copy_path));
    ASSERT_FALSE(calculate->isEnabled());
    ASSERT_TRUE(wait_until_enabled(*calculate));
    ASSERT_EQ(requests.size(), 2U);
    EXPECT_TRUE(save_result->isEnabled());
    EXPECT_EQ(summary->text(), saved_summary);

    calculate->trigger();
    ASSERT_TRUE(in_progress.wait_entered());
    ASSERT_TRUE(select_file(*open, legacy_path));
    EXPECT_EQ(summary->text(), saved_summary);
    in_progress.release();
    ASSERT_TRUE(wait_until_enabled(*calculate));
    ASSERT_EQ(requests.size(), 4U);
    EXPECT_EQ(requests.back().second.far_field.size(), 1368U);
    EXPECT_EQ(summary->text(), saved_summary);
}

TEST(MainWindow, SavesAnActualCalculationAndAddsItWithoutReplacingTheModel)
{
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("dipole.mab"));
    qmmana::ui::MainWindow window;
    auto* const calculate = window.findChild<QAction*>(QStringLiteral("calculateAction"));
    auto* const save = window.findChild<QAction*>(QStringLiteral("saveResultAction"));
    auto* const add = window.findChild<QAction*>(QStringLiteral("addComparisonAction"));
    auto* const remove = window.findChild<QPushButton*>(QStringLiteral("removeComparisonButton"));
    auto* const results = window.findChild<QTableWidget*>(QStringLiteral("comparisonResults"));
    auto* const wires = window.findChild<QTableView*>(QStringLiteral("antennaTable0"));
    ASSERT_NE(calculate, nullptr);
    ASSERT_NE(save, nullptr);
    ASSERT_NE(add, nullptr);
    ASSERT_NE(remove, nullptr);
    ASSERT_NE(results, nullptr);
    ASSERT_NE(wires, nullptr);

    EXPECT_FALSE(save->isEnabled());
    calculate->trigger();
    ASSERT_TRUE(wait_until_enabled(*save));
    ASSERT_EQ(results->rowCount(), 1);
    EXPECT_EQ(results->item(0, 0)->text(), QStringLiteral("Current result"));
    ASSERT_TRUE(select_file(*save, path));
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    const auto bytes = file.readAll();
    const auto exported = qmmana::parse_mab({bytes.constData(), static_cast<std::size_t>(bytes.size())});
    ASSERT_TRUE(exported.result.has_value());
    EXPECT_DOUBLE_EQ(exported.antenna.working_frequency_mhz, 14.15);
    EXPECT_EQ(exported.result->pattern_step_deg, 2);
    EXPECT_NEAR(exported.result->summary.resistance_ohm, 69.53834, 0.1);
    file.close();

    const auto title = window.windowTitle();
    ASSERT_TRUE(select_file(*add, path));
    EXPECT_EQ(window.windowTitle(), title);
    EXPECT_FALSE(window.isWindowModified());
    ASSERT_EQ(results->rowCount(), 2);
    EXPECT_EQ(results->item(1, 0)->text(), QStringLiteral("dipole.mab"));
    EXPECT_EQ(results->item(1, 3)->text(), results->item(0, 3)->text());
    ASSERT_TRUE(select_file(*add, path));
    EXPECT_EQ(results->rowCount(), 2);

    ASSERT_TRUE(wires->model()->setData(wires->model()->index(0, 6), QStringLiteral("0.002")));
    EXPECT_FALSE(save->isEnabled());
    ASSERT_EQ(results->rowCount(), 1);
    EXPECT_EQ(results->item(0, 0)->text(), QStringLiteral("dipole.mab"));
    results->selectRow(0);
    ASSERT_TRUE(remove->isEnabled());
    remove->click();
    EXPECT_EQ(results->rowCount(), 0);
}

TEST(ResultComparisonTab, HoldsTenResultsAndUsesTheActiveReferenceImpedance)
{
    QAction add;
    QWidget parent;
    qmmana::ui::ResultComparisonTab tab(add, &parent);
    auto* const table = tab.findChild<QTableWidget*>(QStringLiteral("comparisonResults"));
    auto* const remove = tab.findChild<QPushButton*>(QStringLiteral("removeComparisonButton"));
    ASSERT_NE(table, nullptr);
    ASSERT_NE(remove, nullptr);

    qmmana::MabResult record;
    record.summary.resistance_ohm = 100.0F;
    record.summary.reactance_ohm = 0.0F;
    record.summary.reference_resistance_ohm = 100.0F;
    record.summary.swr = 1.0F;
    for (int index = 0; index < 10; ++index)
        ASSERT_TRUE(tab.add_saved(QStringLiteral("result-%1.mab").arg(index), record));

    EXPECT_FALSE(add.isEnabled());
    EXPECT_FALSE(tab.add_saved(QStringLiteral("result-extra.mab"), record));
    ASSERT_EQ(table->rowCount(), 10);
    EXPECT_EQ(table->item(0, 5)->text(), QStringLiteral("2.000"));
    qmmana::CalculationResult current;
    tab.set_current({}, &current);
    EXPECT_EQ(table->rowCount(), 10);
    table->selectRow(0);
    ASSERT_TRUE(remove->isEnabled());
    table->clearSelection();
    EXPECT_FALSE(remove->isEnabled());
    table->selectRow(0);
    remove->click();
    ASSERT_EQ(table->rowCount(), 10);
    EXPECT_EQ(table->item(0, 0)->text(), QStringLiteral("Current result"));
}

TEST(MainWindow, RejectsModelOnlyMabForComparisonWithoutChangingTheCurrentResult)
{
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("model-only.mab"));
    qmmana::MabDocument model;
    model.version = qmmana::MabVersion::model_only_1_15;
    const auto bytes = qmmana::serialize_mab(model);
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    ASSERT_EQ(file.write(bytes.data(), static_cast<qint64>(bytes.size())), static_cast<qint64>(bytes.size()));
    file.close();

    qmmana::ui::MainWindow window;
    auto* const calculate = window.findChild<QAction*>(QStringLiteral("calculateAction"));
    auto* const add = window.findChild<QAction*>(QStringLiteral("addComparisonAction"));
    auto* const table = window.findChild<QTableWidget*>(QStringLiteral("comparisonResults"));
    ASSERT_NE(calculate, nullptr);
    ASSERT_NE(add, nullptr);
    ASSERT_NE(table, nullptr);
    calculate->trigger();
    ASSERT_TRUE(wait_until_enabled(*calculate));
    ASSERT_EQ(table->rowCount(), 1);

    QString message;
    QTimer dismiss_warning;
    QObject::connect(&dismiss_warning, &QTimer::timeout, [&]
    {
        if (auto* const warning = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
        {
            message = warning->text();
            warning->accept();
            dismiss_warning.stop();
        }
    });
    dismiss_warning.start(0);
    ASSERT_TRUE(select_file(*add, path));
    EXPECT_TRUE(message.contains(QStringLiteral("Res1.16")));
    ASSERT_EQ(table->rowCount(), 1);
    EXPECT_EQ(table->item(0, 0)->text(), QStringLiteral("Current result"));
}

TEST(MainWindow, ReopensRecentFilesAndPersistsTheirOrder)
{
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const auto first = directory.filePath(QStringLiteral("first & antenna.maa"));
    const auto second = directory.filePath(QStringLiteral("second.maa"));

    const auto refresh_menu = [](QMenu& menu)
    {
        menu.popup(QPoint(0, 0));
        menu.hide();
        return menu.actions();
    };

    {
        qmmana::ui::MainWindow window;
        auto* const open = file_action(window, QKeySequence::Open);
        auto* const save = file_action(window, QKeySequence::Save);
        auto* const save_as = window.findChild<QAction*>(QStringLiteral("saveAsAction"));
        auto* const menu = window.findChild<QMenu*>(QStringLiteral("recentFilesMenu"));
        auto* const name = window.findChild<QLineEdit*>(QStringLiteral("antennaName"));
        ASSERT_TRUE(open && save && save_as && menu && name);
        ASSERT_TRUE(select_file(*save, first));
        ASSERT_TRUE(QFile::exists(first)) << first.toStdString();
        ASSERT_TRUE(select_file(*save_as, second));
        ASSERT_TRUE(QFile::exists(second)) << second.toStdString();
        ASSERT_TRUE(select_file(*open, first));

        auto entries = refresh_menu(*menu);
        ASSERT_GE(entries.size(), 2);
        EXPECT_EQ(entries[0]->data().toString(), first);
        EXPECT_TRUE(entries[0]->text().endsWith(QStringLiteral("first && antenna.maa")));
        EXPECT_EQ(entries[1]->data().toString(), second);
        EXPECT_EQ(std::count_if(entries.begin(), entries.end(), [&first](const QAction* entry)
        {
            return entry->data().toString() == first;
        }), 1);

        entries[1]->trigger();
        const auto expected_title = QStringLiteral("second.maa[*] — qMMANA %1").arg(QString::fromLatin1(qmmana::version));
        EXPECT_EQ(window.windowTitle(), expected_title);

        name->insert(QStringLiteral(" edited"));
        ASSERT_TRUE(window.isWindowModified());
        EXPECT_EQ(window.windowTitle(), expected_title);
        entries = refresh_menu(*menu);
        ASSERT_GE(entries.size(), 2);
        ASSERT_EQ(entries[1]->data().toString(), first);
        bool confirmed = false;
        QTimer::singleShot(0, &window, [&confirmed]
        {
            if (auto* const prompt = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
            {
                confirmed = true;
                prompt->button(QMessageBox::Cancel)->click();
            }
        });
        entries[1]->trigger();
        EXPECT_TRUE(confirmed);
        EXPECT_TRUE(window.isWindowModified());
        EXPECT_TRUE(window.windowTitle().startsWith(QStringLiteral("second.maa")));
    }

    qmmana::ui::MainWindow reopened;
    auto* const menu = reopened.findChild<QMenu*>(QStringLiteral("recentFilesMenu"));
    ASSERT_NE(menu, nullptr);
    const auto entries = refresh_menu(*menu);
    ASSERT_GE(entries.size(), 2);
    EXPECT_EQ(entries[0]->data().toString(), second);
    EXPECT_EQ(entries[1]->data().toString(), first);
}

TEST(MainWindow, PreservesTheDocumentAndCalculationWhenOpeningMalformedMaa)
{
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("malformed.maa"));
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    constexpr std::string_view bytes = "Malformed replacement\n*\ninvalid frequency\n";
    ASSERT_EQ(file.write(bytes.data(), static_cast<qint64>(bytes.size())), static_cast<qint64>(bytes.size()));
    file.close();

    ControlledUiCalculation calculation;
    qmmana::ui::MainWindow window(calculation.executor());
    auto* const open = file_action(window, QKeySequence::Open);
    auto* const calculate = window.findChild<QAction*>(QStringLiteral("calculateAction"));
    auto* const save_result = window.findChild<QAction*>(QStringLiteral("saveResultAction"));
    auto* const summary = window.findChild<QLabel*>(QStringLiteral("calculationSummary"));
    auto* const wires = window.findChild<QTableView*>(QStringLiteral("antennaTable0"));
    ASSERT_NE(open, nullptr);
    ASSERT_NE(calculate, nullptr);
    ASSERT_NE(save_result, nullptr);
    ASSERT_NE(summary, nullptr);
    ASSERT_NE(wires, nullptr);
    calculation.release();
    calculate->trigger();
    ASSERT_TRUE(wait_until_enabled(*save_result));
    const auto title = window.windowTitle();
    const auto calculation_summary = summary->text();
    const auto wire_end = wires->model()->index(0, 4);
    ASSERT_TRUE(wire_end.isValid());
    const auto end_y = wires->model()->data(wire_end, Qt::EditRole);

    bool warned = false;
    QTimer dismiss_warning;
    QObject::connect(&dismiss_warning, &QTimer::timeout, [&]
    {
        if (auto* const warning = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
        {
            warned = true;
            warning->accept();
            dismiss_warning.stop();
        }
    });

    dismiss_warning.start(0);
    ASSERT_TRUE(select_file(*open, path));

    EXPECT_TRUE(warned);
    EXPECT_EQ(window.windowTitle(), title);
    EXPECT_EQ(wires->model()->data(wires->model()->index(0, 4), Qt::EditRole), end_y);
    EXPECT_EQ(summary->text(), calculation_summary);
    EXPECT_TRUE(save_result->isEnabled());
}

std::string optimization_sheet_bytes()
{
    qmmana::MaoDocument sheet;
    auto& model = sheet.antenna.model;
    model.name = "Optimization dipole";
    model.frequency_mhz = 14.15;
    model.wires = {{0, -5.1, 0, 0, 4.9, 0, 0.001, 20}};
    model.sources = {{"w1c", 0, 1}};
    model.automatic_source_voltage = false;
    model.environment.height_m = 0;
    sheet.antenna.working_frequency_mhz = 14.125;
    sheet.variables.push_back({.type = qmmana::MaoVariableType::frequency,
        .step = 0.125, .maximum = 14.25, .minimum = 14.125});
    sheet.variables.push_back({.type = qmmana::MaoVariableType::wire, .subposition = 0,
        .step = 0.1, .maximum = -5.1, .minimum = -5.1});
    sheet.variables.push_back({.type = qmmana::MaoVariableType::wire, .link = -3, .subposition = 2});
    sheet.targets.gain_weight = 0.0;
    sheet.targets.front_to_back_weight = 0.0;
    sheet.targets.reactance_weight = 50.0;
    sheet.two_degree_pattern = false;
    sheet.history.emplace_back().score = -17.0;
    return qmmana::serialize_mao(sheet);
}

bool write_optimization_sheet(const QString& path, std::string_view bytes)
{
    QFile file(path);
    const auto length = static_cast<qint64>(bytes.size());
    return file.open(QIODevice::WriteOnly) && file.write(bytes.data(), length) == length && file.flush();
}

template<typename Edit>
bool use_optimization_settings(QAction& action, Edit edit)
{
    bool opened = false;
    bool timed_out = false;
    QTimer watchdog;
    QObject::connect(&watchdog, &QTimer::timeout, [&]
    {
        timed_out = true;

        if (auto* const dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget()))
            dialog->reject();
    });

    QTimer::singleShot(0, &watchdog, [&]
    {
        auto* const dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());

        if (dialog && dialog->objectName() == QStringLiteral("optimizationSettingsDialog"))
        {
            opened = true;
            edit(*dialog);
        }
    });

    watchdog.start(2000);
    action.trigger();
    return opened && !timed_out;
}

TEST(MainWindow, CreatesSavesAndRunsOptimizationSettingsWithoutImportingASheet)
{
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("setup.mao"));
    ControlledUiCalculation calculation;
    qmmana::ui::MainWindow window(qmmana::calculate_antenna, qmmana::calculate_frequency_sweep,
        [work = calculation.executor()](const qmmana::MaoDocument& sheet, bool,
                                       const qmmana::CalculationCallbacks& callbacks)
    {
        qmmana::MaoOptimizationResult result;
        result.calculation = work(sheet.antenna.model, {}, callbacks);
        result.document = sheet;
        return result;
    });
    auto* const settings = window.findChild<QAction*>(QStringLiteral("optimizationSettingsAction"));
    auto* const optimize = window.findChild<QAction*>(QStringLiteral("optimizationStartAction"));
    auto* const save = window.findChild<QAction*>(QStringLiteral("optimizationSaveAction"));
    auto* const apply = window.findChild<QAction*>(QStringLiteral("optimizationApplyAction"));
    ASSERT_NE(settings, nullptr);
    ASSERT_NE(optimize, nullptr);
    ASSERT_NE(save, nullptr);
    ASSERT_NE(apply, nullptr);
    ASSERT_TRUE(settings->isEnabled());
    EXPECT_FALSE(optimize->isEnabled());

    ASSERT_TRUE(use_optimization_settings(*settings, [](QDialog& dialog)
    {
        auto* const variables = dialog.findChild<QTableWidget*>(QStringLiteral("optimizationVariables"));
        auto* const bands = dialog.findChild<QTableWidget*>(QStringLiteral("optimizationBands"));
        auto* const add_variable = dialog.findChild<QPushButton*>(QStringLiteral("addOptimizationVariable"));
        auto* const remove_variable = dialog.findChild<QPushButton*>(QStringLiteral("removeOptimizationVariable"));
        auto* const add_band = dialog.findChild<QPushButton*>(QStringLiteral("addOptimizationBand"));
        auto* const gain = dialog.findChild<QLineEdit*>(QStringLiteral("optimizationCriterion0"));
        auto* const buttons = dialog.findChild<QDialogButtonBox*>(QStringLiteral("optimizationSettingsButtons"));
        ASSERT_NE(variables, nullptr);
        ASSERT_NE(bands, nullptr);
        ASSERT_NE(add_variable, nullptr);
        ASSERT_NE(remove_variable, nullptr);
        ASSERT_NE(add_band, nullptr);
        ASSERT_NE(gain, nullptr);
        ASSERT_NE(buttons, nullptr);
        ASSERT_EQ(variables->rowCount(), 1);
        add_variable->click();
        add_variable->click();
        ASSERT_EQ(variables->rowCount(), 3);
        auto* const relation = qobject_cast<QComboBox*>(variables->cellWidget(2, 2));
        ASSERT_NE(relation, nullptr);
        relation->setCurrentText(QStringLiteral("Negate"));
        variables->item(2, 3)->setText(QStringLiteral("1"));
        variables->item(0, 5)->setText(QStringLiteral("V3"));
        variables->setCurrentCell(0, 4);
        remove_variable->click();
        ASSERT_EQ(variables->rowCount(), 3);
        variables->setCurrentCell(1, 4);
        remove_variable->click();
        ASSERT_EQ(variables->rowCount(), 2);
        gain->setText(QStringLiteral("25"));
        add_band->click();
        add_band->click();
        ASSERT_EQ(bands->rowCount(), 2);
        bands->item(0, 0)->setText(QStringLiteral("14.2"));
        bands->item(1, 0)->setText(QStringLiteral("14.3"));
        bands->item(1, 1)->setText(QStringLiteral("w1c, 0.5, 45"));
        buttons->button(QDialogButtonBox::Ok)->click();
    }));

    EXPECT_FALSE(window.isWindowModified());
    ASSERT_TRUE(optimize->isEnabled());
    ASSERT_TRUE(save->isEnabled());
    ASSERT_TRUE(select_file(*save, path));
    QFile output(path);
    ASSERT_TRUE(output.open(QIODevice::ReadOnly));
    const auto bytes = output.readAll();
    const auto sheet = qmmana::parse_mao({bytes.constData(), static_cast<std::size_t>(bytes.size())});
    EXPECT_DOUBLE_EQ(sheet.antenna.model.frequency_mhz, 14.15);
    ASSERT_EQ(sheet.variables.size(), 2U);
    EXPECT_EQ(sheet.variables[0].type, qmmana::MaoVariableType::frequency);
    EXPECT_EQ(sheet.variables[0].minimum_mode, 0x8001);
    EXPECT_EQ(sheet.variables[1].link, -2);
    EXPECT_DOUBLE_EQ(sheet.targets.gain_weight, 25);
    ASSERT_EQ(sheet.targets.bands.size(), 2U);
    EXPECT_DOUBLE_EQ(sheet.targets.bands[0].frequency_mhz, 14.2);
    EXPECT_EQ(sheet.targets.bands[1].sources[0], (qmmana::Source{"w1c", 45, 0.5}));
    EXPECT_TRUE(sheet.history.empty());

    optimize->trigger();
    ASSERT_TRUE(calculation.wait_entered());
    EXPECT_FALSE(settings->isEnabled());
    calculation.release();
    ASSERT_TRUE(wait_until_enabled(*apply));
    EXPECT_TRUE(settings->isEnabled());
}

TEST(MainWindow, ChangingOptimizationSettingsInvalidatesHistoryButRejectingEditsPreservesIt)
{
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("initial.mao"));
    ASSERT_TRUE(write_optimization_sheet(path, optimization_sheet_bytes()));

    qmmana::ui::MainWindow window;
    auto* const open = file_action(window, QKeySequence::Open);
    auto* const settings = window.findChild<QAction*>(QStringLiteral("optimizationSettingsAction"));
    auto* const history = window.findChild<QTableWidget*>(QStringLiteral("optimizationHistory"));
    ASSERT_NE(open, nullptr);
    ASSERT_NE(settings, nullptr);
    ASSERT_NE(history, nullptr);
    ASSERT_TRUE(select_file(*open, path));
    ASSERT_EQ(history->rowCount(), 1);

    ASSERT_TRUE(use_optimization_settings(*settings, [](QDialog& dialog)
    {
        auto* const buttons = dialog.findChild<QDialogButtonBox*>(QStringLiteral("optimizationSettingsButtons"));
        ASSERT_NE(buttons, nullptr);
        buttons->button(QDialogButtonBox::Ok)->click();
    }));
    EXPECT_EQ(history->rowCount(), 1);

    for (const bool confirm : {false, true})
    {
        SCOPED_TRACE(confirm ? "Confirm repaired settings" : "Cancel invalid settings");
        ASSERT_TRUE(use_optimization_settings(*settings, [confirm](QDialog& dialog)
        {
            auto* const variables = dialog.findChild<QTableWidget*>(QStringLiteral("optimizationVariables"));
            auto* const buttons = dialog.findChild<QDialogButtonBox*>(QStringLiteral("optimizationSettingsButtons"));
            auto* const error = dialog.findChild<QLabel*>(QStringLiteral("optimizationSettingsError"));
            ASSERT_NE(variables, nullptr);
            ASSERT_NE(buttons, nullptr);
            ASSERT_NE(error, nullptr);
            ASSERT_EQ(variables->rowCount(), 3);
            variables->item(0, 4)->setText(QStringLiteral("0"));
            buttons->button(QDialogButtonBox::Ok)->click();
            EXPECT_TRUE(dialog.isVisible());
            EXPECT_FALSE(error->isHidden());

            if (confirm)
            {
                variables->item(0, 4)->setText(QStringLiteral("0.05"));
                buttons->button(QDialogButtonBox::Ok)->click();
                EXPECT_EQ(dialog.result(), QDialog::Accepted);
            }
            else
                buttons->button(QDialogButtonBox::Cancel)->click();
        }));
        EXPECT_EQ(history->rowCount(), confirm ? 0 : 1);
        EXPECT_FALSE(window.isWindowModified());
    }
}

TEST(MainWindow, SavesAParameterSweepWithPolarGeometryAndCurrentSettings)
{
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("sweep.mao"));
    qmmana::ui::MainWindow window;
    auto* const settings = window.findChild<QAction*>(QStringLiteral("optimizationSettingsAction"));
    auto* const save = window.findChild<QAction*>(QStringLiteral("optimizationSaveAction"));
    ASSERT_NE(settings, nullptr);
    ASSERT_NE(save, nullptr);

    ASSERT_TRUE(use_optimization_settings(*settings, [](QDialog& dialog)
    {
        auto* const variables = dialog.findChild<QTableWidget*>(QStringLiteral("optimizationVariables"));
        auto* const tradeoff = dialog.findChild<QCheckBox*>(QStringLiteral("optimizationTradeoff"));
        auto* const matching = dialog.findChild<QComboBox*>(QStringLiteral("optimizationMatching"));
        auto* const current_position = dialog.findChild<QLineEdit*>(QStringLiteral("optimizationCurrentPosition"));
        auto* const minimize = dialog.findChild<QCheckBox*>(QStringLiteral("optimizationMinimizeCurrent"));
        auto* const weight = dialog.findChild<QLineEdit*>(QStringLiteral("optimizationCriterion12"));
        auto* const buttons = dialog.findChild<QDialogButtonBox*>(QStringLiteral("optimizationSettingsButtons"));
        ASSERT_NE(variables, nullptr);
        ASSERT_NE(tradeoff, nullptr);
        ASSERT_NE(matching, nullptr);
        ASSERT_NE(current_position, nullptr);
        ASSERT_NE(minimize, nullptr);
        ASSERT_NE(weight, nullptr);
        ASSERT_NE(buttons, nullptr);
        auto* const parameter = qobject_cast<QComboBox*>(variables->cellWidget(0, 0));
        ASSERT_NE(parameter, nullptr);
        parameter->setCurrentText(QStringLiteral("Length (m), fixed midpoint"));
        variables->item(0, 4)->setText(QStringLiteral("0.1"));
        variables->item(0, 5)->setText(QStringLiteral("10"));
        variables->item(0, 6)->setText(QStringLiteral("10.5"));
        tradeoff->setChecked(false);
        matching->setCurrentText(QStringLiteral("Hairpin"));
        current_position->setText(QStringLiteral("10"));
        minimize->setChecked(true);
        weight->setText(QStringLiteral("2"));
        buttons->button(QDialogButtonBox::Ok)->click();
        EXPECT_EQ(dialog.result(), QDialog::Accepted);
    }));

    ASSERT_TRUE(save->isEnabled());
    ASSERT_TRUE(select_file(*save, path));
    QFile output(path);
    ASSERT_TRUE(output.open(QIODevice::ReadOnly));
    const auto bytes = output.readAll();
    const auto sheet = qmmana::parse_mao({bytes.constData(), static_cast<std::size_t>(bytes.size())});
    ASSERT_EQ(sheet.variables.size(), 1U);
    EXPECT_EQ(sheet.variables.front().type, qmmana::MaoVariableType::wire_endpoint);
    EXPECT_EQ(sheet.variables.front().subposition, 2);
    EXPECT_FALSE(sheet.targets.tradeoff_enabled);
    EXPECT_EQ(sheet.targets.matching, qmmana::MaoMatching::hairpin);
    EXPECT_EQ(sheet.targets.current_position, "10");
    EXPECT_TRUE(sheet.targets.minimize_current);
    EXPECT_DOUBLE_EQ(sheet.targets.current_weight, 2.0);
}

std::string optimization_trial_sheet_bytes()
{
    auto sheet = qmmana::parse_mao(optimization_sheet_bytes());
    sheet.history.resize(2);
    auto& first = sheet.history.front();
    first.score = -2.0;
    first.variable_values[0] = 14.25;
    first.variable_values[1] = -5.1;
    first.variable_values[2] = 5.1;
    first.horizontal_pattern.fill(4096);
    first.vertical_pattern.fill(4096);
    auto& second = sheet.history.back();
    second.score = -10.0;
    second.variable_values[0] = 14.125;
    second.variable_values[1] = -5.2;
    second.variable_values[2] = 5.2;
    return qmmana::serialize_mao(sheet);
}

bool contains_pattern_color(const qmmana::ui::PatternView& pattern, const QColor& color)
{
    QImage image(360, 360, QImage::Format_ARGB32_Premultiplied);
    QPainter painter(&image);
    pattern.paint_to(painter, image.rect(), pattern.palette());
    painter.end();

    for (int y = 0; y < image.height(); ++y)
    {
        for (int x = 0; x < image.width(); ++x)
        {
            if (image.pixel(x, y) == color.rgb())
                return true;
        }
    }

    return false;
}

TEST(MainWindow, ComparesTrialsAndAppliesTheSelectedRowAfterSorting)
{
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("trials.mao"));
    ASSERT_TRUE(write_optimization_sheet(path, optimization_trial_sheet_bytes()));

    ControlledUiCalculation calculation;
    qmmana::ui::MainWindow window([work = calculation.executor()](const qmmana::AntennaModel& model,
        const qmmana::CalculationParameters& parameters, const qmmana::CalculationCallbacks& callbacks)
    {
        auto result = work(model, parameters, callbacks);
        result.frequency_mhz = parameters.frequency_mhz;
        return result;
    });
    auto* const open = file_action(window, QKeySequence::Open);
    auto* const apply = window.findChild<QAction*>(QStringLiteral("optimizationApplyTrialAction"));
    auto* const restore = window.findChild<QAction*>(QStringLiteral("optimizationRestoreAction"));
    auto* const history = window.findChild<QTableWidget*>(QStringLiteral("optimizationHistory"));
    auto* const horizontal = window.findChild<QWidget*>(QStringLiteral("optimizationHorizontalPattern"));
    auto* const vertical = window.findChild<QWidget*>(QStringLiteral("optimizationVerticalPattern"));
    auto* const wires = window.findChild<QTableView*>(QStringLiteral("antennaTable0"));
    auto* const summary = window.findChild<QLabel*>(QStringLiteral("calculationSummary"));
    ASSERT_NE(open, nullptr);
    ASSERT_NE(apply, nullptr);
    ASSERT_NE(restore, nullptr);
    ASSERT_NE(history, nullptr);
    ASSERT_NE(horizontal, nullptr);
    ASSERT_NE(vertical, nullptr);
    ASSERT_NE(wires, nullptr);
    ASSERT_NE(summary, nullptr);
    ASSERT_TRUE(select_file(*open, path));
    ASSERT_EQ(history->rowCount(), 2);
    ASSERT_NE(wires->model(), nullptr);
    history->sortItems(1, Qt::AscendingOrder);
    ASSERT_EQ(history->item(0, 0)->data(Qt::DisplayRole).toInt(), 2);
    ASSERT_EQ(history->item(1, 0)->data(Qt::DisplayRole).toInt(), 1);
    history->selectionModel()->select(history->model()->index(0, 0),
        QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    history->selectionModel()->select(history->model()->index(1, 0),
        QItemSelectionModel::Select | QItemSelectionModel::Rows);

    EXPECT_FALSE(apply->isEnabled());

    for (int row = 0; row < history->rowCount(); ++row)
    {
        const auto color = history->item(row, 0)->data(Qt::DecorationRole).value<QColor>();
        EXPECT_TRUE(contains_pattern_color(*static_cast<qmmana::ui::PatternView*>(horizontal), color));
        EXPECT_TRUE(contains_pattern_color(*static_cast<qmmana::ui::PatternView*>(vertical), color));
    }

    history->selectionModel()->select(history->model()->index(0, 0),
        QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    ASSERT_TRUE(apply->isEnabled());
    const auto end_y = [&]
    {
        return wires->model()->data(wires->model()->index(0, 4), Qt::EditRole).toDouble();
    };
    apply->trigger();
    ASSERT_TRUE(calculation.wait_entered());
    EXPECT_FALSE(apply->isEnabled());
    EXPECT_DOUBLE_EQ(end_y(), 4.9);
    calculation.release();
    ASSERT_TRUE(wait_until_enabled(*restore));
    EXPECT_DOUBLE_EQ(end_y(), 5.2);
    EXPECT_TRUE(summary->text().contains(QStringLiteral("14.125 MHz")));
    EXPECT_TRUE(window.isWindowModified());
    EXPECT_EQ(history->rowCount(), 2);
    restore->trigger();
    EXPECT_DOUBLE_EQ(end_y(), 4.9);
}

TEST(MainWindow, DiscardsTheSelectedTrialWhenInputsChangeDuringItsCalculation)
{
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("trials.mao"));
    ASSERT_TRUE(write_optimization_sheet(path, optimization_trial_sheet_bytes()));

    ControlledUiCalculation calculation;
    qmmana::ui::MainWindow window(calculation.executor());
    auto* const open = file_action(window, QKeySequence::Open);
    auto* const apply = window.findChild<QAction*>(QStringLiteral("optimizationApplyTrialAction"));
    auto* const restore = window.findChild<QAction*>(QStringLiteral("optimizationRestoreAction"));
    auto* const wires = window.findChild<QTableView*>(QStringLiteral("antennaTable0"));
    ASSERT_NE(open, nullptr);
    ASSERT_NE(apply, nullptr);
    ASSERT_NE(restore, nullptr);
    ASSERT_NE(wires, nullptr);
    ASSERT_TRUE(select_file(*open, path));
    ASSERT_NE(wires->model(), nullptr);
    ASSERT_TRUE(apply->isEnabled());
    apply->trigger();
    ASSERT_TRUE(calculation.wait_entered());
    const auto radius = wires->model()->index(0, 6);
    EXPECT_TRUE(wires->model()->setData(radius, QStringLiteral("0.002")));
    calculation.release();

    ASSERT_TRUE(wait_until_enabled(*apply));
    EXPECT_FALSE(restore->isEnabled());
    EXPECT_DOUBLE_EQ(wires->model()->data(radius, Qt::EditRole).toDouble(), 0.002);
    EXPECT_DOUBLE_EQ(wires->model()->data(wires->model()->index(0, 4), Qt::EditRole).toDouble(), 4.9);
}

TEST(MainWindow, AppliesAndRestoresOptimizationAndSavesTheSheetSeparately)
{
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const auto imported_path = directory.filePath(QStringLiteral("initial.mao"));
    const auto result_path = directory.filePath(QStringLiteral("optimized.mao"));
    const auto input = optimization_sheet_bytes();
    ASSERT_TRUE(write_optimization_sheet(imported_path, input));

    qmmana::ui::MainWindow window;
    auto* const open = file_action(window, QKeySequence::Open);
    auto* const optimize = window.findChild<QAction*>(QStringLiteral("optimizationStartAction"));
    auto* const apply = window.findChild<QAction*>(QStringLiteral("optimizationApplyAction"));
    auto* const restore = window.findChild<QAction*>(QStringLiteral("optimizationRestoreAction"));
    auto* const save_sheet = window.findChild<QAction*>(QStringLiteral("optimizationSaveAction"));
    auto* const calculate = window.findChild<QAction*>(QStringLiteral("calculateAction"));
    auto* const summary = window.findChild<QLabel*>(QStringLiteral("calculationSummary"));
    auto* const history = window.findChild<QTableWidget*>(QStringLiteral("optimizationHistory"));
    auto* const fixed = window.findChild<QCheckBox*>(QStringLiteral("fixedFreeSpaceElevation"));
    auto* const automatic = window.findChild<QCheckBox*>(QStringLiteral("automaticHorizontalCut"));
    auto* const cut = window.findChild<QDoubleSpinBox*>(QStringLiteral("horizontalCutAngle"));
    ASSERT_NE(open, nullptr);
    ASSERT_NE(optimize, nullptr);
    ASSERT_NE(apply, nullptr);
    ASSERT_NE(restore, nullptr);
    ASSERT_NE(save_sheet, nullptr);
    ASSERT_NE(calculate, nullptr);
    ASSERT_NE(summary, nullptr);
    ASSERT_NE(history, nullptr);
    ASSERT_NE(fixed, nullptr);
    ASSERT_NE(automatic, nullptr);
    ASSERT_NE(cut, nullptr);

    EXPECT_FALSE(optimize->isEnabled());
    ASSERT_TRUE(select_file(*open, imported_path));
    ASSERT_TRUE(optimize->isEnabled());
    EXPECT_FALSE(apply->isEnabled());
    ASSERT_EQ(history->rowCount(), 1);
    EXPECT_DOUBLE_EQ(history->item(0, 1)->data(Qt::DisplayRole).toDouble(), -17.0);
    fixed->setChecked(false);
    automatic->setChecked(false);
    cut->setValue(7.0);
    optimize->trigger();
    ASSERT_TRUE(wait_until_enabled(*apply));
    EXPECT_FALSE(window.isWindowModified());
    ASSERT_EQ(history->rowCount(), 2);
    EXPECT_FALSE(summary->text().contains(QStringLiteral("14.25 MHz")));

    apply->trigger();
    EXPECT_TRUE(summary->text().contains(QStringLiteral("14.25 MHz")));
    EXPECT_TRUE(window.isWindowModified());
    ASSERT_TRUE(restore->isEnabled());
    ASSERT_TRUE(save_sheet->isEnabled());
    ASSERT_TRUE(select_file(*save_sheet, result_path));
    QFile output(result_path);
    ASSERT_TRUE(output.open(QIODevice::ReadOnly));
    const auto bytes = output.readAll();
    const auto saved = qmmana::parse_mao({bytes.constData(), static_cast<std::size_t>(bytes.size())});
    EXPECT_DOUBLE_EQ(saved.antenna.model.frequency_mhz, 14.15);
    EXPECT_DOUBLE_EQ(saved.antenna.working_frequency_mhz, 14.25);
    ASSERT_EQ(saved.antenna.model.wires.size(), 1U);
    EXPECT_DOUBLE_EQ(saved.antenna.model.wires.front().y2_m, 5.1);
    EXPECT_EQ(saved.history.size(), 2U);

    fixed->setChecked(true);
    cut->setValue(13.0);
    automatic->setChecked(true);
    restore->trigger();
    EXPECT_TRUE(window.isWindowModified());
    EXPECT_FALSE(restore->isEnabled());
    EXPECT_FALSE(apply->isEnabled());
    auto* const wires = window.findChild<QTableView*>(QStringLiteral("antennaTable0"));
    ASSERT_NE(wires, nullptr);
    ASSERT_NE(wires->model(), nullptr);
    EXPECT_DOUBLE_EQ(wires->model()->data(wires->model()->index(0, 4), Qt::EditRole).toDouble(), 4.9);
    EXPECT_FALSE(fixed->isChecked());
    EXPECT_FALSE(automatic->isChecked());
    EXPECT_TRUE(cut->isEnabled());
    EXPECT_DOUBLE_EQ(cut->value(), 7.0);
    calculate->trigger();
    ASSERT_TRUE(wait_until_enabled(*calculate));
    EXPECT_TRUE(summary->text().contains(QStringLiteral("14.125 MHz")));

    QFile original(imported_path);
    ASSERT_TRUE(original.open(QIODevice::ReadOnly));
    const auto original_bytes = original.readAll();
    EXPECT_EQ(std::string_view(original_bytes.constData(), static_cast<std::size_t>(original_bytes.size())),
              std::string_view(input));
}

TEST(MainWindow, DiscardsOptimizationAfterAnEditAndKeepsTheImportedHistory)
{
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("initial.mao"));
    ASSERT_TRUE(write_optimization_sheet(path, optimization_sheet_bytes()));

    ControlledUiCalculation calculation;
    qmmana::ui::MainWindow window(qmmana::calculate_antenna, qmmana::calculate_frequency_sweep,
        [work = calculation.executor()](const qmmana::MaoDocument& sheet, bool,
                                       const qmmana::CalculationCallbacks& callbacks)
    {
        qmmana::MaoOptimizationResult result;
        result.calculation = work(sheet.antenna.model, {}, callbacks);
        result.document = sheet;
        result.document.history.clear();
        return result;
    });
    auto* const open = file_action(window, QKeySequence::Open);
    auto* const optimize = window.findChild<QAction*>(QStringLiteral("optimizationStartAction"));
    auto* const apply = window.findChild<QAction*>(QStringLiteral("optimizationApplyAction"));
    auto* const calculate = window.findChild<QAction*>(QStringLiteral("calculateAction"));
    auto* const sweep = window.findChild<QAction*>(QStringLiteral("sweepStartAction"));
    auto* const cancel = window.findChild<QAction*>(QStringLiteral("cancelAction"));
    auto* const history = window.findChild<QTableWidget*>(QStringLiteral("optimizationHistory"));
    auto* const wires = window.findChild<QTableView*>(QStringLiteral("antennaTable0"));
    ASSERT_NE(open, nullptr);
    ASSERT_NE(optimize, nullptr);
    ASSERT_NE(apply, nullptr);
    ASSERT_NE(calculate, nullptr);
    ASSERT_NE(sweep, nullptr);
    ASSERT_NE(cancel, nullptr);
    ASSERT_NE(history, nullptr);
    ASSERT_NE(wires, nullptr);
    ASSERT_NE(wires->model(), nullptr);

    ASSERT_TRUE(select_file(*open, path));
    optimize->trigger();
    ASSERT_TRUE(calculation.wait_entered());
    EXPECT_FALSE(optimize->isEnabled());
    EXPECT_FALSE(calculate->isEnabled());
    EXPECT_FALSE(sweep->isEnabled());
    EXPECT_TRUE(cancel->isEnabled());
    ASSERT_TRUE(wires->model()->setData(wires->model()->index(0, 6), QStringLiteral("0.002")));
    calculation.release();

    ASSERT_TRUE(wait_until_enabled(*optimize));
    EXPECT_FALSE(apply->isEnabled());
    EXPECT_TRUE(sweep->isEnabled());
    EXPECT_EQ(history->rowCount(), 1);
}

TEST(MainWindow, PublishesACompletedResult)
{
    ControlledUiCalculation calculation;
    qmmana::ui::MainWindow window(calculation.executor());
    auto* const action = window.findChild<QAction*>(QStringLiteral("calculateAction"));
    auto* const summary = window.findChild<QLabel*>(QStringLiteral("calculationSummary"));
    ASSERT_NE(action, nullptr);
    ASSERT_NE(summary, nullptr);

    action->trigger();
    ASSERT_TRUE(calculation.wait_entered());
    EXPECT_FALSE(action->isEnabled());
    calculation.release();

    ASSERT_TRUE(wait_until_enabled(*action));
    EXPECT_TRUE(summary->text().contains(QStringLiteral("R = 73.000 Ω")));
}

TEST(MainWindow, ChangesLanguageAndKeepsTheOpenCalculation)
{
    using qmmana::ui::InterfaceLanguage;
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const QSettings original(QSettings::IniFormat, QSettings::UserScope,
                             QStringLiteral("qMMANA"), QStringLiteral("qMMANA"));
    const auto original_settings_root = QFileInfo(QFileInfo(original.fileName()).absolutePath()).absolutePath();
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, directory.path());
    const auto restore = qScopeGuard([&]
    {
        qmmana::ui::set_interface_language(InterfaceLanguage::english);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, original_settings_root);
    });

    qmmana::ui::load_interface_language();
    qmmana::ui::MainWindow window;
    window.show();
    auto* const tabs = qobject_cast<QTabWidget*>(window.centralWidget());
    auto* const calculate = window.findChild<QAction*>(QStringLiteral("calculateAction"));
    auto* const summary = window.findChild<QLabel*>(QStringLiteral("calculationSummary"));
    auto* const component = window.findChild<QComboBox*>(QStringLiteral("patternComponent"));
    auto* const details = window.findChild<QLabel*>(QStringLiteral("patternReportDetails"));
    auto* const name = window.findChild<QLineEdit*>(QStringLiteral("antennaName"));
    auto* const wires = window.findChild<QTableView*>(QStringLiteral("antennaTable0"));
    auto* const recent = window.findChild<QMenu*>(QStringLiteral("recentFilesMenu"));
    ASSERT_TRUE(tabs && calculate && summary && component && details && name && wires && recent);
    const auto menus = window.menuBar()->actions();
    ASSERT_GE(menus.size(), 2);
    EXPECT_EQ(menus[0]->text(), QStringLiteral("File"));
    EXPECT_EQ(recent->title(), QStringLiteral("Recent Files"));
    EXPECT_EQ(menus[1]->text(), QStringLiteral("Settings"));
    auto* const language = menus[1]->menu()->actions().front();
    EXPECT_EQ(language->text(), QStringLiteral("Language"));
    const auto choices = language->menu()->actions();
    ASSERT_EQ(choices.size(), 2);
    auto* const english = choices[0];
    auto* const russian = choices[1];
    EXPECT_EQ(english->text(), QStringLiteral("English"));
    EXPECT_EQ(russian->text(), QStringLiteral("Русский"));
    EXPECT_TRUE(english->isChecked());

    name->selectAll();
    name->insert(QStringLiteral("Save"));
    tabs->setCurrentIndex(4);
    component->setCurrentIndex(0);
    QTimer warning;
    dismiss_unexpected_warning(warning);
    calculate->trigger();
    ASSERT_TRUE(wait_until_enabled(*calculate));
    const auto english_summary = summary->text();
    const auto english_details = details->text();
    const auto english_wire_header = wires->model()->headerData(0, Qt::Horizontal);
    EXPECT_TRUE(english_summary.contains(QStringLiteral("SWR")));
    EXPECT_TRUE(english_details.startsWith(QStringLiteral("Save\n")));
    EXPECT_TRUE(english_details.contains(QStringLiteral("Vertical polarization")));

    russian->trigger();
    QCoreApplication::processEvents();
    EXPECT_TRUE(russian->isChecked());
    EXPECT_FALSE(english->isChecked());
    EXPECT_EQ(menus[0]->text(), QStringLiteral("Файл"));
    EXPECT_EQ(recent->title(), QStringLiteral("Недавние файлы"));
    EXPECT_EQ(menus[1]->text(), QStringLiteral("Настройки"));
    EXPECT_EQ(language->text(), QStringLiteral("Язык"));
    EXPECT_EQ(tabs->tabText(4), QStringLiteral("Диаграммы направленности"));
    EXPECT_EQ(calculate->text(), QStringLiteral("Рассчитать"));
    EXPECT_EQ(component->currentText(), QStringLiteral("Вертикальная поляризация"));
    EXPECT_EQ(tabs->currentIndex(), 4);
    EXPECT_EQ(name->text(), QStringLiteral("Save"));
    EXPECT_TRUE(summary->text().contains(QStringLiteral("КСВ")));
    EXPECT_TRUE(details->text().contains(QStringLiteral("Поляризация: Вертикальная")));
    EXPECT_TRUE(details->text().startsWith(QStringLiteral("Save\n")));
    const QMessageBox question(QMessageBox::Question, QStringLiteral("qMMANA"), QStringLiteral("?"),
                               QMessageBox::Save | QMessageBox::Cancel);
    EXPECT_EQ(question.button(QMessageBox::Cancel)->text(), QStringLiteral("Отмена"));
    EXPECT_EQ(qmmana::ui::localized_diagnostic(QStringLiteral(".maa line 5 (wires): invalid UTF-8")),
              QStringLiteral(".maa, строка 5 (wires): недопустимая последовательность UTF-8"));
    EXPECT_EQ(qmmana::ui::localized_diagnostic(QStringLiteral("TOTAL PULSE = 42")),
              QStringLiteral("ВСЕГО ИМПУЛЬСОВ = 42"));

    qmmana::ui::set_interface_language(InterfaceLanguage::english);
    qmmana::ui::load_interface_language();
    qmmana::ui::MainWindow reopened;
    EXPECT_EQ(reopened.menuBar()->actions().front()->text(), QStringLiteral("Файл"));

    english->trigger();
    QCoreApplication::processEvents();
    EXPECT_TRUE(english->isChecked());
    EXPECT_EQ(menus[0]->text(), QStringLiteral("File"));
    EXPECT_EQ(tabs->tabText(4), QStringLiteral("Radiation patterns"));
    EXPECT_EQ(wires->model()->headerData(0, Qt::Horizontal), english_wire_header);
    EXPECT_EQ(summary->text(), english_summary);
    EXPECT_EQ(details->text(), english_details);
    EXPECT_EQ(name->text(), QStringLiteral("Save"));
    EXPECT_EQ(component->currentIndex(), 0);
}

TEST(MainWindow, DisplaysSweepProvenanceAndExportsThePoints)
{
    std::promise<std::pair<qmmana::FrequencySweepParameters, qmmana::CalculationParameters>> requested;
    auto snapshot = requested.get_future();
    qmmana::ui::MainWindow window(qmmana::calculate_antenna,
        [&requested](const qmmana::AntennaModel&, const qmmana::FrequencySweepParameters& sweep,
                     const qmmana::CalculationParameters& calculation, const qmmana::CalculationCallbacks&)
    {
        requested.set_value({sweep, calculation});
        return std::vector<qmmana::FrequencySweepPoint>{{14.05, 60.0F, -5.0F, 1.7, 2.1F, 0.0F},
            {14.15, 50.0F, 0.0F, 1.1, 2.2F, 0.0F, true}, {14.25, 60.0F, 5.0F, 1.7, 2.1F, 0.0F}};
    });
    auto* const start = window.findChild<QAction*>(QStringLiteral("sweepStartAction"));
    auto* const export_csv = window.findChild<QAction*>(QStringLiteral("sweepExportAction"));
    auto* const start_frequency = window.findChild<QDoubleSpinBox*>(QStringLiteral("sweepStartFrequency"));
    auto* const stop_frequency = window.findChild<QDoubleSpinBox*>(QStringLiteral("sweepStopFrequency"));
    auto* const step = window.findChild<QDoubleSpinBox*>(QStringLiteral("sweepFrequencyStep"));
    auto* const method = window.findChild<QComboBox*>(QStringLiteral("sweepMethod"));
    auto* const matching = window.findChild<QComboBox*>(QStringLiteral("sweepMatching"));
    auto* const match_frequency = window.findChild<QDoubleSpinBox*>(QStringLiteral("sweepMatchingFrequency"));
    auto* const points = window.findChild<QTableWidget*>(QStringLiteral("sweepPoints"));
    auto* const bandwidth = window.findChild<QLabel*>(QStringLiteral("sweepBandwidth"));
    auto* const threshold = window.findChild<QDoubleSpinBox*>(QStringLiteral("sweepSwrLimit"));
    ASSERT_NE(start, nullptr);
    ASSERT_NE(export_csv, nullptr);
    ASSERT_NE(start_frequency, nullptr);
    ASSERT_NE(stop_frequency, nullptr);
    ASSERT_NE(step, nullptr);
    ASSERT_NE(method, nullptr);
    ASSERT_NE(matching, nullptr);
    ASSERT_NE(match_frequency, nullptr);
    ASSERT_NE(points, nullptr);
    ASSERT_NE(bandwidth, nullptr);
    ASSERT_NE(threshold, nullptr);

    start_frequency->setValue(14.05);
    stop_frequency->setValue(14.25);
    step->setValue(100.0);
    method->setCurrentIndex(1);
    matching->setCurrentIndex(2);
    match_frequency->setValue(14.12);
    start->trigger();

    ASSERT_TRUE(wait_until_enabled(*start));
    ASSERT_EQ(snapshot.wait_for(0s), std::future_status::ready);
    const auto [sweep, calculation] = snapshot.get();
    EXPECT_TRUE(sweep.approximate);
    EXPECT_DOUBLE_EQ(sweep.step_mhz, 0.1);
    ASSERT_TRUE(sweep.matching_frequency_mhz);
    EXPECT_DOUBLE_EQ(*sweep.matching_frequency_mhz, 14.12);
    EXPECT_EQ(calculation.pattern_step_deg, 1);
    ASSERT_EQ(points->rowCount(), 3);
    ASSERT_NE(points->item(1, 6), nullptr);
    EXPECT_EQ(points->item(1, 6)->text(), QStringLiteral("Estimated"));
    EXPECT_TRUE(bandwidth->text().contains(QStringLiteral("14.083 MHz")));
    EXPECT_TRUE(bandwidth->text().contains(QStringLiteral("estimated points")));

    threshold->setValue(1.0);
    EXPECT_EQ(points->rowCount(), 3);
    EXPECT_EQ(bandwidth->text(), QStringLiteral("No points meet the SWR limit."));

    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    ASSERT_TRUE(export_csv->isEnabled());
    const auto path = directory.filePath(QStringLiteral("sweep.csv"));
    ASSERT_TRUE(select_file(*export_csv, path));
    QFile exported(path);
    ASSERT_TRUE(exported.open(QIODevice::ReadOnly));
    const auto csv = exported.readAll();
    EXPECT_TRUE(csv.contains("front_to_back_db,source"));
    EXPECT_TRUE(csv.contains("estimated"));
}

TEST(MainWindow, PreviewsAndSavesTheCalculatedRadiationPatternsAsOnePage)
{
    qmmana::ui::MainWindow window;
    auto* const calculate = window.findChild<QAction*>(QStringLiteral("calculateAction"));
    auto* const print = window.findChild<QAction*>(QStringLiteral("printPatternsAction"));
    auto* const save_pdf = window.findChild<QAction*>(QStringLiteral("savePatternsPdfAction"));
    auto* const component = window.findChild<QComboBox*>(QStringLiteral("patternComponent"));
    auto* const details = window.findChild<QLabel*>(QStringLiteral("patternReportDetails"));
    auto* const automatic_cut = window.findChild<QCheckBox*>(QStringLiteral("automaticHorizontalCut"));
    ASSERT_NE(calculate, nullptr);
    ASSERT_NE(print, nullptr);
    ASSERT_NE(save_pdf, nullptr);
    ASSERT_NE(component, nullptr);
    ASSERT_NE(details, nullptr);
    ASSERT_NE(automatic_cut, nullptr);
    EXPECT_FALSE(print->isEnabled());
    EXPECT_FALSE(save_pdf->isEnabled());
    EXPECT_TRUE(details->isHidden());

    QTimer warning;
    dismiss_unexpected_warning(warning);
    calculate->trigger();
    ASSERT_TRUE(wait_until_enabled(*save_pdf));
    ASSERT_TRUE(print->isEnabled());
    EXPECT_FALSE(details->isHidden());
    EXPECT_TRUE(details->text().startsWith(QStringLiteral("Dipole\n14.150 MHz   ·   Total polarization   ·   Step 2°")));
    EXPECT_TRUE(details->text().contains(QStringLiteral("SWR ")));
    EXPECT_TRUE(details->text().contains(QStringLiteral("Gain ")));
    EXPECT_TRUE(details->text().contains(QStringLiteral("F/B ")));
    EXPECT_TRUE(details->text().contains(QStringLiteral("Reference impedance R 50 Ω, jX 0 Ω   ·   Horizontal elevation ")));
    EXPECT_EQ(dismiss_print_preview(*print), 1);

    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("patterns.pdf"));
    ASSERT_TRUE(select_file(*save_pdf, path));
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    const auto pdf = file.readAll();
    ASSERT_TRUE(pdf.startsWith("%PDF-"));
    EXPECT_EQ(pdf_page_count(pdf), 1U);

    auto* const vertical = dynamic_cast<qmmana::ui::PatternView*>(details->parentWidget());
    auto* const tabs = qobject_cast<QTabWidget*>(window.centralWidget());
    ASSERT_NE(vertical, nullptr);
    ASSERT_NE(tabs, nullptr);
    tabs->setCurrentWidget(vertical->parentWidget());
    window.show();
    for (const QSize size : {QSize(950, 700), QSize(1200, 880)})
    {
        window.resize(size);
        QCoreApplication::processEvents();
        ASSERT_TRUE(details->isVisible());
        const int horizon = vertical->height() / 2 - 5;
        EXPECT_GE(details->y() - horizon, 8);
        EXPECT_LE(details->y() - horizon, 14);
        EXPECT_EQ(details->height(), details->heightForWidth(details->width()));
        EXPECT_LT(details->geometry().bottom(), vertical->height() - 50);
    }

    component->setCurrentIndex(0);
    EXPECT_TRUE(details->text().contains(QStringLiteral("Vertical polarization")));
    automatic_cut->setChecked(false);
    EXPECT_TRUE(details->isHidden());
    EXPECT_TRUE(details->text().isEmpty());
}

TEST(MainWindow, PreviewsAndSavesAPaginatedSweepAndInvalidatesPrintingAfterAnEdit)
{
    qmmana::ui::MainWindow window(qmmana::calculate_antenna,
        [](const qmmana::AntennaModel&, const qmmana::FrequencySweepParameters&,
           const qmmana::CalculationParameters&, const qmmana::CalculationCallbacks&)
    {
        std::vector<qmmana::FrequencySweepPoint> points;
        constexpr int point_count = 120;
        points.reserve(point_count);

        for (int index = 0; index < point_count; ++index)
        {
            points.push_back({14.05 + index * 0.001, 50.0F, static_cast<float>(index - 60), 1.1, 2.1F, 0.0F});
        }

        return points;
    });
    auto* const start = window.findChild<QAction*>(QStringLiteral("sweepStartAction"));
    auto* const print = window.findChild<QAction*>(QStringLiteral("printSweepAction"));
    auto* const save_pdf = window.findChild<QAction*>(QStringLiteral("saveSweepPdfAction"));
    auto* const start_frequency = window.findChild<QDoubleSpinBox*>(QStringLiteral("sweepStartFrequency"));
    ASSERT_NE(start, nullptr);
    ASSERT_NE(print, nullptr);
    ASSERT_NE(save_pdf, nullptr);
    ASSERT_NE(start_frequency, nullptr);
    EXPECT_FALSE(print->isEnabled());
    EXPECT_FALSE(save_pdf->isEnabled());

    QTimer warning;
    dismiss_unexpected_warning(warning);
    start->trigger();
    ASSERT_TRUE(wait_until_enabled(*save_pdf));
    ASSERT_TRUE(print->isEnabled());
    EXPECT_GT(dismiss_print_preview(*print), 1);

    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("sweep.pdf"));
    ASSERT_TRUE(select_file(*save_pdf, path));
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    const auto pdf = file.readAll();
    ASSERT_TRUE(pdf.startsWith("%PDF-"));
    EXPECT_GT(pdf_page_count(pdf), 2U);

    start_frequency->setValue(start_frequency->value() + 0.001);
    EXPECT_FALSE(print->isEnabled());
    EXPECT_FALSE(save_pdf->isEnabled());
}

TEST(MainWindow, ReusesCurrentsForFarFieldExportBeforeAndAfterBuildingThe3dPattern)
{
    std::vector<bool> reused;
    qmmana::ui::MainWindow window([&](const qmmana::AntennaModel& model,
                                      const qmmana::CalculationParameters& parameters,
                                      const qmmana::CalculationCallbacks& callbacks)
    {
        auto result = qmmana::calculate_antenna(model, parameters, callbacks);
        reused.push_back(parameters.far_field_solution && parameters.far_field_solution == result.far_field_solution);
        return result;
    });
    auto* const calculate = window.findChild<QAction*>(QStringLiteral("calculateAction"));
    auto* const mode = window.findChild<QComboBox*>(QStringLiteral("patternMode"));
    auto* const kind = window.findChild<QComboBox*>(QStringLiteral("fieldExportKind"));
    auto* const run = window.findChild<QAction*>(QStringLiteral("fieldExportRunAction"));
    auto* const save = window.findChild<QAction*>(QStringLiteral("fieldExportSaveAction"));
    auto* const summary = window.findChild<QLabel*>(QStringLiteral("calculationSummary"));
    ASSERT_TRUE(calculate && mode && kind && run && save && summary);

    QTimer warning;
    dismiss_unexpected_warning(warning);
    calculate->trigger();
    ASSERT_TRUE(wait_until_enabled(*calculate));
    const auto original = summary->text();
    kind->setCurrentIndex(2);
    run->trigger();
    ASSERT_TRUE(wait_until_enabled(*run));
    ASSERT_TRUE(save->isEnabled());
    EXPECT_EQ(summary->text(), original);

    mode->setCurrentText(QStringLiteral("3D"));
    ASSERT_TRUE(wait_until_enabled(*calculate));
    run->trigger();
    ASSERT_TRUE(wait_until_enabled(*run));
    EXPECT_TRUE(save->isEnabled());
    EXPECT_EQ(summary->text(), original);
    EXPECT_EQ(reused, (std::vector<bool>{false, true, true, true}));
}

TEST(MainWindow, KeepsFarFieldCurrentsAcrossGridEditsAndDropsThemOnGeometryChanges)
{
    std::vector<bool> supplied;
    std::vector<std::size_t> points;
    qmmana::ui::MainWindow window([&](const qmmana::AntennaModel& model,
                                      const qmmana::CalculationParameters& parameters,
                                      const qmmana::CalculationCallbacks& callbacks)
    {
        supplied.push_back(static_cast<bool>(parameters.far_field_solution));
        auto result = qmmana::calculate_antenna(model, parameters, callbacks);
        points.push_back(result.far_field_dbi.size());
        return result;
    });
    auto* const kind = window.findChild<QComboBox*>(QStringLiteral("fieldExportKind"));
    auto* const count = window.findChild<QSpinBox*>(QStringLiteral("fieldFarAzimuthCount"));
    auto* const calculate = window.findChild<QAction*>(QStringLiteral("calculateAction"));
    auto* const mode = window.findChild<QComboBox*>(QStringLiteral("patternMode"));
    auto* const run = window.findChild<QAction*>(QStringLiteral("fieldExportRunAction"));
    auto* const save = window.findChild<QAction*>(QStringLiteral("fieldExportSaveAction"));
    auto* const currents = window.findChild<QAction*>(QStringLiteral("currentExportAction"));
    auto* const wires = window.findChild<QTableView*>(QStringLiteral("antennaTable0"));
    ASSERT_TRUE(kind && count && calculate && mode && run && save && currents && wires && wires->model());

    QTimer warning;
    dismiss_unexpected_warning(warning);
    kind->setCurrentIndex(2);
    run->trigger();
    ASSERT_TRUE(wait_until_enabled(*run));
    ASSERT_TRUE(save->isEnabled());

    count->setValue(2);
    EXPECT_FALSE(save->isEnabled());
    run->trigger();
    ASSERT_TRUE(wait_until_enabled(*run));
    ASSERT_TRUE(save->isEnabled());
    EXPECT_FALSE(currents->isEnabled());

    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const auto path = directory.filePath(QStringLiteral("far.csv"));
    ASSERT_TRUE(select_file(*save, path));
    QFile exported(path);
    ASSERT_TRUE(exported.open(QIODevice::ReadOnly));
    const auto lines = exported.readAll().trimmed().split('\n');
    ASSERT_EQ(lines.size(), 15);
    EXPECT_TRUE(lines.back().startsWith("180,30,"));

    ASSERT_TRUE(wires->model()->setData(wires->model()->index(0, 6), QStringLiteral("0.002")));
    EXPECT_FALSE(save->isEnabled());
    mode->setCurrentText(QStringLiteral("3D"));
    calculate->trigger();
    ASSERT_TRUE(wait_until_enabled(*calculate));
    run->trigger();
    ASSERT_TRUE(wait_until_enabled(*run));
    EXPECT_EQ(supplied, (std::vector<bool>{false, true, false, true}));
    EXPECT_EQ(points, (std::vector<std::size_t>{91, 14, 2664, 14}));
}

TEST(MainWindow, ExportsSampledNearFieldWithoutReplacingTheCurrentResult)
{
    std::promise<qmmana::CalculationParameters> requested;
    auto snapshot = requested.get_future();
    qmmana::ui::MainWindow window([&requested](const qmmana::AntennaModel& model,
        const qmmana::CalculationParameters& parameters, const qmmana::CalculationCallbacks&)
    {
        qmmana::CalculationResult result;
        result.frequency_mhz = model.frequency_mhz;
        result.pattern_step_deg = parameters.pattern_step_deg;
        result.resistance_ohm = 73.0F;
        result.pulses = {{1, {0, 0, 0}, {1, 0}}};

        if (!parameters.near_field.empty())
        {
            requested.set_value(parameters);
            result.resistance_ohm = 31.0F;
            const std::array components{std::complex<double>{1, 0}, std::complex<double>{0, 2},
                                        std::complex<double>{0, 0}};
            result.near_field.assign(parameters.near_field.size(), components);
        }

        return result;
    });
    auto* const calculate = window.findChild<QAction*>(QStringLiteral("calculateAction"));
    auto* const run = window.findChild<QAction*>(QStringLiteral("fieldExportRunAction"));
    auto* const save_field = window.findChild<QAction*>(QStringLiteral("fieldExportSaveAction"));
    auto* const save_currents = window.findChild<QAction*>(QStringLiteral("currentExportAction"));
    auto* const x_count = window.findChild<QSpinBox*>(QStringLiteral("fieldNearXCount"));
    auto* const x_step = window.findChild<QDoubleSpinBox*>(QStringLiteral("fieldNearXStep"));
    auto* const summary = window.findChild<QLabel*>(QStringLiteral("calculationSummary"));
    ASSERT_NE(calculate, nullptr);
    ASSERT_NE(run, nullptr);
    ASSERT_NE(save_field, nullptr);
    ASSERT_NE(save_currents, nullptr);
    ASSERT_NE(x_count, nullptr);
    ASSERT_NE(x_step, nullptr);
    ASSERT_NE(summary, nullptr);
    EXPECT_FALSE(save_field->isEnabled());
    EXPECT_FALSE(save_currents->isEnabled());

    QTimer dismiss_warning;
    dismiss_unexpected_warning(dismiss_warning);
    calculate->trigger();
    ASSERT_TRUE(wait_until_enabled(*calculate));
    ASSERT_TRUE(save_currents->isEnabled());
    const auto original_summary = summary->text();

    x_count->setValue(2);
    x_step->setValue(0.5);
    run->trigger();
    EXPECT_FALSE(calculate->isEnabled());
    EXPECT_FALSE(save_field->isEnabled());
    ASSERT_TRUE(wait_until_enabled(*run));

    ASSERT_EQ(snapshot.wait_for(0s), std::future_status::ready);
    const auto parameters = snapshot.get();
    EXPECT_TRUE(parameters.far_field.empty());
    const std::vector<qmmana::NearFieldPoint> expected{
        {{2, 0, 1}, 1, false}, {{2.5, 0, 1}, 1, false}};
    EXPECT_EQ(parameters.near_field, expected);
    EXPECT_EQ(summary->text(), original_summary);
    EXPECT_TRUE(save_currents->isEnabled());

    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    ASSERT_TRUE(save_field->isEnabled());
    const auto path = directory.filePath(QStringLiteral("near.csv"));
    ASSERT_TRUE(select_file(*save_field, path));

    QFile exported(path);
    ASSERT_TRUE(exported.open(QIODevice::ReadOnly));
    const auto csv = exported.readAll();
    EXPECT_TRUE(csv.startsWith("X(m),Y(m),Z(m),VECTOR,"));
    const auto lines = csv.trimmed().split('\n');
    ASSERT_EQ(lines.size(), 7);
    const auto x_component = lines[4].trimmed().split(',');
    ASSERT_EQ(x_component.size(), 8);
    EXPECT_DOUBLE_EQ(x_component[0].toDouble(), 2.5);
    EXPECT_DOUBLE_EQ(x_component[2].toDouble(), 1);
    EXPECT_EQ(x_component[3], QByteArray("X"));
    EXPECT_DOUBLE_EQ(x_component[4].toDouble(), 1);

    x_step->setValue(1);
    EXPECT_FALSE(save_field->isEnabled());
    EXPECT_TRUE(save_currents->isEnabled());
}

TEST(MainWindow, DiscardsFieldSamplesAfterAnEditDuringCalculation)
{
    ControlledUiCalculation calculation;
    qmmana::ui::MainWindow window([work = calculation.executor()](const qmmana::AntennaModel& model,
        const qmmana::CalculationParameters& parameters, const qmmana::CalculationCallbacks& callbacks)
    {
        auto result = work(model, parameters, callbacks);
        result.near_field.resize(parameters.near_field.size());
        return result;
    });
    auto* const run = window.findChild<QAction*>(QStringLiteral("fieldExportRunAction"));
    auto* const save_field = window.findChild<QAction*>(QStringLiteral("fieldExportSaveAction"));
    auto* const wires = window.findChild<QTableView*>(QStringLiteral("antennaTable0"));
    ASSERT_NE(run, nullptr);
    ASSERT_NE(save_field, nullptr);
    ASSERT_NE(wires, nullptr);
    ASSERT_NE(wires->model(), nullptr);

    QTimer dismiss_warning;
    dismiss_unexpected_warning(dismiss_warning);
    run->trigger();
    ASSERT_TRUE(calculation.wait_entered());
    ASSERT_TRUE(wires->model()->setData(wires->model()->index(0, 6), QStringLiteral("0.002")));
    calculation.release();

    ASSERT_TRUE(wait_until_enabled(*run));
    EXPECT_FALSE(save_field->isEnabled());
}

TEST(MainWindow, DisablesOtherCalculationsAndDiscardsAnOutdatedSweep)
{
    ControlledUiCalculation calculation;
    qmmana::ui::MainWindow window(qmmana::calculate_antenna,
        [work = calculation.executor()](const qmmana::AntennaModel& model, const qmmana::FrequencySweepParameters&,
                                       const qmmana::CalculationParameters& parameters,
                                       const qmmana::CalculationCallbacks& callbacks)
    {
        static_cast<void>(work(model, parameters, callbacks));
        return std::vector<qmmana::FrequencySweepPoint>{{14.15, 50.0F, 0.0F, 1.0}};
    });
    auto* const sweep = window.findChild<QAction*>(QStringLiteral("sweepStartAction"));
    auto* const calculate = window.findChild<QAction*>(QStringLiteral("calculateAction"));
    auto* const cancel = window.findChild<QAction*>(QStringLiteral("cancelAction"));
    auto* const export_csv = window.findChild<QAction*>(QStringLiteral("sweepExportAction"));
    auto* const points = window.findChild<QTableWidget*>(QStringLiteral("sweepPoints"));
    auto* const wires = window.findChild<QTableView*>(QStringLiteral("antennaTable0"));
    ASSERT_NE(sweep, nullptr);
    ASSERT_NE(calculate, nullptr);
    ASSERT_NE(cancel, nullptr);
    ASSERT_NE(export_csv, nullptr);
    ASSERT_NE(points, nullptr);
    ASSERT_NE(wires, nullptr);
    ASSERT_NE(wires->model(), nullptr);

    sweep->trigger();
    ASSERT_TRUE(calculation.wait_entered());
    EXPECT_FALSE(sweep->isEnabled());
    EXPECT_FALSE(calculate->isEnabled());
    EXPECT_TRUE(cancel->isEnabled());
    ASSERT_TRUE(wires->model()->setData(wires->model()->index(0, 6), QStringLiteral("0.002")));
    calculation.release();

    ASSERT_TRUE(wait_until_enabled(*sweep));
    EXPECT_TRUE(calculate->isEnabled());
    EXPECT_FALSE(export_csv->isEnabled());
    EXPECT_EQ(points->rowCount(), 0);
}

TEST(MainWindow, DiscardsAResultAfterTheGeometryWasEditedDuringCalculation)
{
    ControlledUiCalculation calculation;
    qmmana::ui::MainWindow window(calculation.executor());
    auto* const action = window.findChild<QAction*>(QStringLiteral("calculateAction"));
    auto* const summary = window.findChild<QLabel*>(QStringLiteral("calculationSummary"));
    auto* const wires = window.findChild<QTableView*>(QStringLiteral("antennaTable0"));
    ASSERT_NE(action, nullptr);
    ASSERT_NE(summary, nullptr);
    ASSERT_NE(wires, nullptr);
    ASSERT_NE(wires->model(), nullptr);

    action->trigger();
    ASSERT_TRUE(calculation.wait_entered());
    ASSERT_TRUE(wires->model()->setData(wires->model()->index(0, 6), QStringLiteral("0.002")));
    const auto pending_summary = summary->text();
    calculation.release();

    ASSERT_TRUE(wait_until_enabled(*action));
    EXPECT_EQ(summary->text(), pending_summary);
    EXPECT_FALSE(summary->text().contains(QStringLiteral("R = 73.000 Ω")));
}

TEST(MainWindow, CancelsACalculationWithoutPublishingItAndCanCalculateAgain)
{
    ControlledUiCalculation calculation;
    qmmana::ui::MainWindow window(calculation.executor());
    auto* const calculate = window.findChild<QAction*>(QStringLiteral("calculateAction"));
    auto* const cancel = window.findChild<QAction*>(QStringLiteral("cancelAction"));
    auto* const save_result = window.findChild<QAction*>(QStringLiteral("saveResultAction"));
    auto* const summary = window.findChild<QLabel*>(QStringLiteral("calculationSummary"));
    ASSERT_NE(calculate, nullptr);
    ASSERT_NE(cancel, nullptr);
    ASSERT_NE(save_result, nullptr);
    ASSERT_NE(summary, nullptr);
    const auto initial_summary = summary->text();

    calculate->trigger();
    ASSERT_TRUE(calculation.wait_entered());
    ASSERT_TRUE(cancel->isEnabled());
    cancel->trigger();

    ASSERT_TRUE(wait_until_enabled(*calculate));
    EXPECT_TRUE(calculation.stopped());
    EXPECT_FALSE(cancel->isEnabled());
    EXPECT_FALSE(save_result->isEnabled());
    EXPECT_EQ(summary->text(), initial_summary);

    calculation.release();
    calculate->trigger();

    ASSERT_TRUE(wait_until_enabled(*save_result));
    EXPECT_FALSE(calculation.stopped());
    EXPECT_NE(summary->text(), initial_summary);
}

TEST(MainWindow, ClosingAnActiveCalculationRequestsStopAndWaitsForCompletion)
{
    ControlledUiCalculation calculation;
    qmmana::ui::MainWindow window(calculation.executor());
    auto* const action = window.findChild<QAction*>(QStringLiteral("calculateAction"));
    ASSERT_NE(action, nullptr);
    window.show();
    ASSERT_TRUE(window.isVisible());
    action->trigger();
    ASSERT_TRUE(calculation.wait_entered());

    QEventLoop loop;
    HideObserver observer(loop);
    window.installEventFilter(&observer);
    QTimer watchdog;
    watchdog.setSingleShot(true);

    QObject::connect(&watchdog, &QTimer::timeout, &loop, &QEventLoop::quit);

    EXPECT_FALSE(window.close());
    EXPECT_TRUE(window.isVisible());
    watchdog.start(2000);
    loop.exec();

    EXPECT_FALSE(window.isVisible());
    EXPECT_TRUE(calculation.stopped());
}

TEST(MainWindow, RestoresTheStoredModelAndSettingsAfterOpeningANewDocument)
{
    QTemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const auto source_path = directory.filePath(QStringLiteral("source.maa"));
    const auto restored_path = directory.filePath(QStringLiteral("restored.maa"));
    constexpr std::string_view source = "Stored dipole\n*\n14+0.15\n"
        "*** Wires ***\n1\n0,-5,0,0,2+3,0,1e-3,10*2\n"
        "*** Sources ***\n1,0\nw1c,0,1\n*** Loads ***\n1,1\nw1e-1,1,50,0\n"
        "*** Segmentation ***\n400,40,2,1\n*** Environment ***\n0,0,0,50,120,60,0\n";
    QFile input(source_path);
    ASSERT_TRUE(input.open(QIODevice::WriteOnly));
    ASSERT_EQ(input.write(source.data(), static_cast<qint64>(source.size())), static_cast<qint64>(source.size()));
    input.close();

    qmmana::ui::MainWindow window;
    auto* const open = file_action(window, QKeySequence::Open);
    auto* const make_new = file_action(window, QKeySequence::New);
    auto* const save = file_action(window, QKeySequence::Save);
    auto* const store = window.findChild<QAction*>(QStringLiteral("storeModelSnapshotAction"));
    auto* const restore = window.findChild<QAction*>(QStringLiteral("restoreModelSnapshotAction"));
    auto* const calculate = window.findChild<QAction*>(QStringLiteral("calculateAction"));
    auto* const save_result = window.findChild<QAction*>(QStringLiteral("saveResultAction"));
    auto* const wires = window.findChild<QTableView*>(QStringLiteral("antennaTable0"));
    auto* const sources = window.findChild<QTableView*>(QStringLiteral("antennaTable1"));
    auto* const loads = window.findChild<QTableView*>(QStringLiteral("antennaTable2"));
    auto* const automatic = window.findChild<QCheckBox*>(QStringLiteral("automaticHorizontalCut"));
    auto* const cut = window.findChild<QDoubleSpinBox*>(QStringLiteral("horizontalCutAngle"));
    ASSERT_NE(open, nullptr);
    ASSERT_NE(make_new, nullptr);
    ASSERT_NE(save, nullptr);
    ASSERT_NE(store, nullptr);
    ASSERT_NE(restore, nullptr);
    ASSERT_NE(calculate, nullptr);
    ASSERT_NE(save_result, nullptr);
    ASSERT_NE(wires, nullptr);
    ASSERT_NE(sources, nullptr);
    ASSERT_NE(loads, nullptr);
    ASSERT_NE(automatic, nullptr);
    ASSERT_NE(cut, nullptr);

    const auto wire_end = [&]
    {
        return wires->model()->data(wires->model()->index(0, 4), Qt::EditRole).toDouble();
    };
    const auto source_voltage = [&]
    {
        return sources->model()->index(0, 2).data(Qt::EditRole).toDouble();
    };
    const auto answer_restore = [&](QMessageBox::StandardButton answer)
    {
        bool answered = false;
        QTimer selection;
        QTimer watchdog;
        selection.setSingleShot(true);
        watchdog.setSingleShot(true);

        QObject::connect(&selection, &QTimer::timeout, &selection, [&]
        {
            if (auto* const dialog = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
            {
                if (auto* const button = dialog->button(answer))
                {
                    answered = true;
                    button->click();
                }
            }
        });
        QObject::connect(&watchdog, &QTimer::timeout, &watchdog, []
        {
            if (auto* const dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget()))
                dialog->reject();
        });

        selection.start(0);
        watchdog.start(2000);
        restore->trigger();
        return answered;
    };

    EXPECT_FALSE(restore->isEnabled());
    EXPECT_DOUBLE_EQ(source_voltage(), 10.0);
    EXPECT_EQ(sources->model()->index(0, 0).data().toString(), QStringLiteral("w1c"));
    ASSERT_TRUE(select_file(*open, source_path));
    EXPECT_DOUBLE_EQ(source_voltage(), 1.0);
    EXPECT_EQ(sources->model()->index(0, 0).data().toString(), QStringLiteral("w1c"));
    EXPECT_EQ(loads->model()->index(0, 0).data().toString(), QStringLiteral("w1e-1"));
    automatic->setChecked(false);
    cut->setValue(7.0);
    ASSERT_DOUBLE_EQ(wire_end(), 5.0);
    store->trigger();
    EXPECT_FALSE(window.isWindowModified());

    make_new->trigger();
    automatic->setChecked(true);
    ASSERT_TRUE(restore->isEnabled());
    ASSERT_DOUBLE_EQ(wire_end(), 5.1);
    EXPECT_DOUBLE_EQ(source_voltage(), 10.0);
    calculate->trigger();
    ASSERT_TRUE(wait_until_enabled(*calculate));
    ASSERT_TRUE(save_result->isEnabled());

    ASSERT_TRUE(answer_restore(QMessageBox::Cancel));
    EXPECT_DOUBLE_EQ(wire_end(), 5.1);
    EXPECT_TRUE(save_result->isEnabled());
    EXPECT_FALSE(window.isWindowModified());

    ASSERT_TRUE(answer_restore(QMessageBox::Yes));
    EXPECT_DOUBLE_EQ(wire_end(), 5.0);
    EXPECT_DOUBLE_EQ(source_voltage(), 1.0);
    EXPECT_FALSE(automatic->isChecked());
    EXPECT_DOUBLE_EQ(cut->value(), 7.0);
    EXPECT_TRUE(window.isWindowModified());
    EXPECT_FALSE(save_result->isEnabled());
    EXPECT_TRUE(restore->isEnabled());

    ASSERT_TRUE(select_file(*save, restored_path));
    QFile output(restored_path);
    ASSERT_TRUE(output.open(QIODevice::ReadOnly));
    const auto bytes = output.readAll();
    const auto restored = qmmana::parse_maa({bytes.constData(), static_cast<std::size_t>(bytes.size())});
    const auto original = qmmana::parse_maa(source);
    ASSERT_EQ(restored.model.sources.size(), 1U);
    ASSERT_EQ(restored.model.loads.size(), 1U);
    EXPECT_EQ(restored.model.sources.front().position, "w1c");
    EXPECT_EQ(restored.model.loads.front().position, "w1e-1");

    for (const auto* field : {"frequency", "wires/0/4", "wires/0/7"})
    {
        SCOPED_TRACE(field);
        const auto entry = restored.expressions.find(field);
        ASSERT_NE(entry, restored.expressions.end());
        EXPECT_EQ(entry->second, original.expressions.at(field));
    }
}

} // namespace
