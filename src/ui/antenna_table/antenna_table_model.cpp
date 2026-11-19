#include "antenna_table_model.h"

#include "localization/localization.h"

#include <QLocale>
#include <QStringList>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <utility>

namespace qmmana::ui
{
namespace
{

QString number(double value)
{
    return QString::number(value, 'g', QLocale::FloatingPointShortest);
}

bool read_number(const QVariant& input, double& value)
{
    bool ok = false;
    value = QLocale::c().toDouble(input.toString().trimmed(), &ok);
    return ok && std::isfinite(value);
}

bool read_integer(const QVariant& input, int& value)
{
    bool ok = false;
    value = input.toString().trimmed().toInt(&ok);
    return ok;
}

QString coefficients(const Load& load)
{
    QStringList pairs;

    for (std::size_t i = 0; i < load.coefficient_count && i < max_load_coefficients; ++i)
    {
        pairs.push_back(number(load.a[i]) + QStringLiteral(";") + number(load.b[i]));
    }

    return pairs.join(QStringLiteral(" | "));
}

bool read_coefficients(const QVariant& input, Load& load)
{
    const auto text = input.toString().trimmed();
    const auto pairs = text.split(QLatin1Char('|'), Qt::KeepEmptyParts);

    if (text.isEmpty() || pairs.size() > static_cast<qsizetype>(max_load_coefficients))
        return false;

    Load replacement;
    replacement.type = 2;
    replacement.position = load.position;

    for (const auto& pair : pairs)
    {
        const auto values = pair.split(QLatin1Char(';'), Qt::KeepEmptyParts);

        if (values.size() != 2)
            return false;

        const auto i = replacement.coefficient_count;

        if (!read_number(values[0], replacement.a[i]) || !read_number(values[1], replacement.b[i]))
            return false;

        ++replacement.coefficient_count;
    }

    load = std::move(replacement);
    return true;
}

// Removing a wire must not silently retarget a one-based W reference. Absolute
// pulse numbers also depend on segmentation, so conservatively retain geometry
// while such references exist. The user can remove those references first.
bool depends_on_removed_wire(const std::string& position, int wire_number)
{
    if (position.empty() || (position.front() != 'W' && position.front() != 'w'))
        return true;

    int referenced = 0;
    const auto parsed = std::from_chars(position.data() + 1, position.data() + position.size(), referenced);
    return parsed.ec != std::errc{} || referenced >= wire_number;
}

} // namespace

AntennaTableModel::AntennaTableModel(AntennaModel& model, TableKind kind, QObject* parent)
    : QAbstractTableModel(parent), model_(model), kind_(kind)
{
}

int AntennaTableModel::rowCount(const QModelIndex& parent) const
{
    if (parent.isValid())
        return 0;

    switch (kind_)
    {
    case TableKind::wires: return static_cast<int>(model_.wires.size());
    case TableKind::sources: return static_cast<int>(model_.sources.size());
    case TableKind::loads: return static_cast<int>(model_.loads.size());
    }

    return 0;
}

int AntennaTableModel::columnCount(const QModelIndex& parent) const
{
    if (parent.isValid())
        return 0;

    switch (kind_)
    {
    case TableKind::wires: return 8;
    case TableKind::sources: return 3;
    case TableKind::loads: return 6;
    }

    return 0;
}

QVariant AntennaTableModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (role != Qt::DisplayRole || section < 0)
        return {};

    if (orientation == Qt::Vertical)
        return section + 1;

    if (section >= columnCount())
        return {};

    switch (kind_)
    {
    case TableKind::wires:
    {
        const std::array names{localized("X1, m"), localized("Y1, m"), localized("Z1, m"),
            localized("X2, m"), localized("Y2, m"), localized("Z2, m"),
            localized("Radius, m"), QStringLiteral("SEG")};
        return names[static_cast<std::size_t>(section)];
    }

    case TableKind::sources:
    {
        const std::array names{localized("Position"), localized("Phase, °"), localized("Voltage, V")};
        return names[static_cast<std::size_t>(section)];
    }

    case TableKind::loads:
    {
        const std::array names{localized("Position"), localized("Type (0/1/2)"),
            localized("L, μH / R, Ω"), localized("C, pF / X, Ω"),
            QStringLiteral("Q"), QStringLiteral("S: a0;b0 | a1;b1 | …")};
        return names[static_cast<std::size_t>(section)];
    }
    }

    return {};
}

QVariant AntennaTableModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= rowCount() ||
        index.column() < 0 || index.column() >= columnCount())
        return {};

    if (role == Qt::ToolTipRole)
    {
        if (kind_ == TableKind::wires)
            return localized(
                "Coordinates and radius are in meters. R=0 disables the wire. R<0 references a composite wire. "
                "SEG=0 uses automatic segmentation.");

        if (kind_ == TableKind::sources)
            return localized(
                "Enter a wire position such as w1c, w1b, w1e, or w1c+1, or a pulse number. Use a decimal point for numbers.");

        return localized(
            "Type 0 is L/C/Q. Type 1 is R+jX. For type 2, enter S-domain coefficient pairs a;b separated by |. "
            "Leave a numeric field blank to keep it unspecified.");
    }

    if (role != Qt::DisplayRole && role != Qt::EditRole)
        return {};

    const auto row = static_cast<std::size_t>(index.row());
    const int column = index.column();
    switch (kind_)
    {
    case TableKind::wires:
    {
        const auto& wire = model_.wires[row];

        if (column == 7)
            return wire.segmentation;

        const std::array values{wire.x1_m, wire.y1_m, wire.z1_m, wire.x2_m, wire.y2_m, wire.z2_m, wire.radius_m};
        return number(values[static_cast<std::size_t>(column)]);
    }

    case TableKind::sources:
    {
        const auto& source = model_.sources[row];

        if (column == 0)
            return QString::fromStdString(source.position);

        return number(column == 1 ? source.phase_deg : source.voltage);
    }

    case TableKind::loads:
    {
        const auto& load = model_.loads[row];

        if (column == 0)
            return QString::fromStdString(load.position);

        if (column == 1)
            return load.type;

        if (column == 5)
            return load.type == 2 ? coefficients(load) : QString{};

        if (load.type == 2 || (column == 4 && load.type != 0))
            return {};

        const double value = column == 2 ? load.a[0] : column == 3 ? load.b[0] : load.a[1];
        return value == missing_value ? QString{} : number(value);
    }
    }

    return {};
}

Qt::ItemFlags AntennaTableModel::flags(const QModelIndex& index) const
{
    auto result = QAbstractTableModel::flags(index);

    if (!index.isValid() || index.row() < 0 || index.row() >= rowCount() ||
        index.column() < 0 || index.column() >= columnCount())
        return result;

    if (kind_ == TableKind::loads)
    {
        const int type = model_.loads[static_cast<std::size_t>(index.row())].type;
        const int column = index.column();

        if ((type == 2 && column >= 1 && column <= 4) ||
            (type != 2 && column == 5) || (type == 1 && column == 4))
            return result;
    }

    return result | Qt::ItemIsEditable;
}

bool AntennaTableModel::setData(const QModelIndex& index, const QVariant& value, int role)
{
    last_error_ = localized(
        "Invalid value. Enter a finite number with a decimal point, an integer for SEG or type, "
        "or a valid position such as w1c. Enter up to 12 S-domain pairs as a0;b0 | a1;b1. "
        "The type of an existing S-domain load cannot be changed.");

    if (role != Qt::EditRole || !(flags(index) & Qt::ItemIsEditable))
        return false;

    const auto row = static_cast<std::size_t>(index.row());
    const int column = index.column();
    double numeric = 0;
    switch (kind_)
    {
    case TableKind::wires:
    {
        auto& wire = model_.wires[row];

        if (column == 7)
        {
            int segmentation = 0;

            if (!read_integer(value, segmentation))
                return false;

            wire.segmentation = segmentation;
        }
        else
        {
            if (!read_number(value, numeric))
                return false;

            const std::array fields{&wire.x1_m, &wire.y1_m, &wire.z1_m, &wire.x2_m,
                &wire.y2_m, &wire.z2_m, &wire.radius_m};
            *fields[static_cast<std::size_t>(column)] = numeric;
        }

        break;
    }

    case TableKind::sources:
    {
        auto& source = model_.sources[row];

        if (column == 0)
        {
            const auto position = value.toString().trimmed().toLower().toStdString();

            if (!is_valid_position(position, model_.wires.size()))
                return false;

            source.position = position;
        }
        else
        {
            if (!read_number(value, numeric))
                return false;

            (column == 1 ? source.phase_deg : source.voltage) = numeric;
        }

        break;
    }

    case TableKind::loads:
    {
        auto& load = model_.loads[row];

        if (column == 0)
        {
            const auto position = value.toString().trimmed().toLower().toStdString();

            if (!is_valid_position(position, model_.wires.size()))
                return false;

            load.position = position;
        }
        else if (column == 1)
        {
            int type = 0;

            if (!read_integer(value, type) || type < 0 || type > 2)
                return false;

            if (type == load.type)
            {
                last_error_.clear();
                return true;
            }

            Load replacement;
            replacement.position = load.position;
            replacement.type = type;
            replacement.a[0] = 0;
            replacement.b[0] = type == 2 ? 1 : 0;

            if (type == 0)
                replacement.a[1] = 0;

            if (type == 2)
                replacement.coefficient_count = 1;
            load = std::move(replacement);
        }
        else if (column == 5)
        {
            if (!read_coefficients(value, load))
                return false;
        }
        else
        {
            if (value.toString().trimmed().isEmpty())
                numeric = missing_value;
            else if (!read_number(value, numeric))
                return false;

            if (column == 2)
                load.a[0] = numeric;
            else if (column == 3)
                load.b[0] = numeric;
            else
                load.a[1] = numeric;
        }

        break;
    }
    }

    last_error_.clear();
    emit dataChanged(this->index(index.row(), 0), this->index(index.row(), columnCount() - 1));

    if (changed)
        changed();

    return true;
}

bool AntennaTableModel::append_row()
{
    last_error_ = localized("The table has reached its row limit.");
    const int row = rowCount();
    const auto limit = kind_ == TableKind::wires ? max_wires : kind_ == TableKind::sources ? max_sources : max_loads;

    if (static_cast<std::size_t>(row) >= limit)
        return false;

    // Allocate before announcing insertion so allocation failure cannot leave a
    // beginInsertRows/endInsertRows pair unfinished.
    if (kind_ == TableKind::wires)
        model_.wires.reserve(model_.wires.size() + 1);
    else if (kind_ == TableKind::sources)
        model_.sources.reserve(model_.sources.size() + 1);
    else
        model_.loads.reserve(model_.loads.size() + 1);
    Source source{"w1c", 0, 1};
    Load load;
    load.position = "w1c";
    load.type = 1;
    load.a[0] = 0;
    load.b[0] = 0;
    beginInsertRows({}, row, row);

    if (kind_ == TableKind::wires)
        model_.wires.push_back(Wire{0, 0, 0, 1, 0, 0, 0.001, 0});
    else if (kind_ == TableKind::sources)
        model_.sources.push_back(std::move(source));
    else
        model_.loads.push_back(std::move(load));
    endInsertRows();
    last_error_.clear();

    if (changed)
        changed();

    return true;
}

bool AntennaTableModel::remove_row(int row)
{
    last_error_ = localized("Select a row to delete.");

    if (row < 0 || row >= rowCount())
        return false;

    if (kind_ == TableKind::wires)
    {
        const auto depends = [row](const auto& item)
        {
            return depends_on_removed_wire(item.position, row + 1);
        };

        if (std::any_of(model_.sources.begin(), model_.sources.end(), depends) ||
            std::any_of(model_.loads.begin(), model_.loads.end(), depends))
        {
            last_error_ = localized(
                "Deleting this wire would change the wire or pulse numbers used by sources or loads. "
                "Remove or update those references first.");
            return false;
        }
    }

    beginRemoveRows({}, row, row);
    switch (kind_)
    {
    case TableKind::wires: model_.wires.erase(model_.wires.begin() + row); break;
    case TableKind::sources: model_.sources.erase(model_.sources.begin() + row); break;
    case TableKind::loads: model_.loads.erase(model_.loads.begin() + row); break;
    }

    endRemoveRows();
    last_error_.clear();

    if (changed)
        changed();

    return true;
}

void AntennaTableModel::refresh()
{
    beginResetModel();
    endResetModel();
}

void AntennaTableModel::refresh_language()
{
    emit headerDataChanged(Qt::Horizontal, 0, columnCount() - 1);
}

} // namespace qmmana::ui
