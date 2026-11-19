#pragma once

#include <qmmana/core/antenna_model.h>

#include <QAbstractTableModel>
#include <QString>

#include <functional>

namespace qmmana::ui
{

enum class TableKind
{
    wires,
    sources,
    loads
};

// The document object and its model must outlive this model. Replacing the
// contents of that document is supported; call refresh() afterwards.
class AntennaTableModel final : public QAbstractTableModel
{
public:
    AntennaTableModel(AntennaModel& model, TableKind kind, QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = {}) const override;
    int columnCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation,
                        int role = Qt::DisplayRole) const override;
    Qt::ItemFlags flags(const QModelIndex& index) const override;
    bool setData(const QModelIndex& index, const QVariant& value,
                 int role = Qt::EditRole) override;

    bool append_row();
    bool remove_row(int row);
    void refresh();
    void refresh_language();
    const QString& last_error() const noexcept
    {
        return last_error_;
    }

    std::function<void()> changed;

private:
    AntennaModel& model_;
    TableKind kind_;
    QString last_error_;
};

} // namespace qmmana::ui
