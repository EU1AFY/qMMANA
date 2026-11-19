#include "main_window.h"

#include "antenna_table/antenna_table_model.h"
#include "wire_editor/wire_editor.h"

#include <exception>
#include <utility>

namespace qmmana::ui
{
namespace
{

std::array<double, 8> fields(const Wire& wire)
{
    return {wire.x1_m, wire.y1_m, wire.z1_m, wire.x2_m, wire.y2_m, wire.z2_m,
            wire.radius_m, static_cast<double>(wire.segmentation)};
}

auto wire_expressions(const MaaDocument& old_document, const AntennaModel& edited,
                      std::span<const std::size_t> original_rows)
{
    auto expressions = old_document.expressions;
    const auto& previous = old_document.model.wires;
    std::erase_if(expressions, [&](const auto& entry)
    {
        if (entry.first == "wires/count")
            return previous.size() != edited.wires.size();

        return entry.first.starts_with("wires/");
    });

    for (std::size_t row = 0; row < edited.wires.size(); ++row)
    {
        const auto old_row = original_rows.empty() ? row : original_rows[row];

        if (old_row >= previous.size())
            continue;

        const auto before = fields(previous[old_row]);
        const auto after = fields(edited.wires[row]);
        const auto old_prefix = "wires/" + std::to_string(old_row) + '/';
        const auto new_prefix = "wires/" + std::to_string(row) + '/';
        // A packed SEG uses the last field for both stored densities.
        const std::size_t columns = before.back() < -10000 ? 9 : 8;

        for (std::size_t column = 0; column < columns; ++column)
        {
            const auto field = column == 8 ? 7 : column;

            if (before[field] != after[field])
                continue;

            const auto suffix = std::to_string(column);
            const auto found = old_document.expressions.find(old_prefix + suffix);

            if (found != old_document.expressions.end())
                expressions.emplace(new_prefix + suffix, found->second);
        }
    }

    return expressions;
}

} // namespace

QWidget* MainWindow::make_wire_editor_tab()
{
    wire_editor_ = new WireEditor(this);
    wire_editor_->submit = [this](WireEditor::Edit edit, std::span<const std::size_t> original_rows)
    {
        if (closing_)
            return false;

        try
        {
            auto candidate = document_.model;
            edit(candidate);

            if (candidate == document_.model)
                return false;

            auto expressions = wire_expressions(document_, candidate, original_rows);
            document_.model = std::move(candidate);
            document_.expressions.swap(expressions);
        }
        catch (const std::exception& error)
        {
            show_error(QString::fromUtf8(error.what()));
            return false;
        }

        for (std::size_t index = 0; index < tables_.size(); ++index)
        {
            tables_[index]->refresh();
            table_sizes_[index] = tables_[index]->rowCount();
        }

        inputs_changed();
        return true;
    };
    return wire_editor_;
}

} // namespace qmmana::ui
