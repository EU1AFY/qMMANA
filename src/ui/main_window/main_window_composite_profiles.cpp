#include "main_window.h"

#include "antenna_table/antenna_table_model.h"
#include "composite_profiles/composite_profiles_dialog.h"

#include <exception>
#include <utility>

namespace qmmana::ui
{

void MainWindow::edit_composite_profiles(std::optional<std::size_t> selected_wire)
{
    if (closing_)
        return;

    const auto revision = revision_;
    const double frequency = parameters_.frequency_mhz == 0
        ? document_.model.frequency_mhz : parameters_.frequency_mhz;

    try
    {
        CompositeProfilesDialog dialog(document_, selected_wire, frequency, this);

        if (dialog.exec() != QDialog::Accepted || closing_)
            return;

        if (revision != revision_)
        {
            show_error(localized("The antenna changed while the composite editor was open."));
            return;
        }

        auto edited = dialog.take_document();

        if (edited == document_)
            return;

        document_.model = std::move(edited.model);
        document_.expressions.swap(edited.expressions);
        tables_.front()->refresh();
        inputs_changed();
    }
    catch (const std::exception& error)
    {
        show_error(QString::fromUtf8(error.what()));
    }
}

} // namespace qmmana::ui
