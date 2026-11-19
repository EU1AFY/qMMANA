#include "antenna_table_limit.h"

#include "antenna_table/antenna_table_model.h"

#include <gtest/gtest.h>

#include <QString>
#include <QVariant>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

namespace
{

using qmmana::ui::AntennaTableModel;
using qmmana::ui::TableKind;

qmmana::AntennaModel dipole()
{
    qmmana::AntennaModel model;
    model.wires = {{0, -5.1, 0, 0, 5.1, 0, 0.001, 20}};
    model.sources = {{"w1c", 0, 1}};
    return model;
}

qmmana::Load polynomial_load()
{
    qmmana::Load load;
    load.position = "w1c";
    load.type = 2;
    load.coefficient_count = 3;
    load.a[0] = 10;
    load.b[0] = 1;
    load.a[1] = 2;
    load.b[1] = 3;
    load.a[2] = 4;
    load.b[2] = 5;
    return load;
}

TEST(AntennaTableModel, EditsCoordinatesInMetresAndReportsDocumentChange)
{
    auto model = dipole();
    AntennaTableModel table(model, TableKind::wires);
    int changes = 0;
    table.changed = [&changes]
    {
        ++changes;
    };

    ASSERT_TRUE(table.setData(table.index(0, 6), QStringLiteral("2.5e-3")));

    EXPECT_DOUBLE_EQ(model.wires[0].radius_m, 0.0025);
    EXPECT_EQ(changes, 1);
}

TEST(AntennaTableModel, FormatsCoordinatesCompactlyAndPreservesTheirPrecisionWhenEdited)
{
    auto model = dipole();
    // Rounding to 15 significant digits would turn this coordinate into 1.
    const double precise = std::nextafter(1.0, 2.0);
    model.wires[0].x2_m = precise;
    AntennaTableModel table(model, TableKind::wires);

    EXPECT_EQ(table.data(table.index(0, 1)).toString(), QStringLiteral("-5.1"));
    EXPECT_EQ(table.data(table.index(0, 4)).toString(), QStringLiteral("5.1"));
    const auto cell = table.index(0, 3);
    const auto edit_text = table.data(cell, Qt::EditRole);
    ASSERT_TRUE(table.setData(cell, edit_text));
    EXPECT_EQ(model.wires[0].x2_m, precise);
}

TEST(AntennaTableModel, InvalidNumbersDoNotChangeTheDocumentOrItsRevision)
{
    auto model = dipole();
    const auto before = model;
    AntennaTableModel table(model, TableKind::wires);
    int changes = 0;
    table.changed = [&changes]
    {
        ++changes;
    };

    for (const auto& invalid : {QStringLiteral(""), QStringLiteral("invalid"),
             QStringLiteral("nan"), QStringLiteral("inf"), QStringLiteral("1e999")})
    {
        SCOPED_TRACE(invalid.toStdString());
        EXPECT_FALSE(table.setData(table.index(0, 0), invalid));
    }

    EXPECT_FALSE(table.setData(table.index(0, 7), QStringLiteral("2.5")));
    EXPECT_FALSE(table.setData(table.index(0, 7), QStringLiteral("2147483648")));
    EXPECT_FALSE(table.setData(table.index(0, 0), QStringLiteral("1"), Qt::DisplayRole));

    EXPECT_EQ(model, before);
    EXPECT_EQ(changes, 0);
}

TEST(AntennaTableModel, AcceptsSpecialDisabledWireAndSegmentationValues)
{
    auto model = dipole();
    AntennaTableModel table(model, TableKind::wires);

    ASSERT_TRUE(table.setData(table.index(0, 6), QStringLiteral("0")));
    ASSERT_TRUE(table.setData(table.index(0, 7), QStringLiteral("-3")));

    EXPECT_DOUBLE_EQ(model.wires[0].radius_m, 0);
    EXPECT_EQ(model.wires[0].segmentation, -3);
}

TEST(AntennaTableModel, ValidatesSourcePositionsBeforeReplacingThem)
{
    auto model = dipole();
    AntennaTableModel table(model, TableKind::sources);
    int changes = 0;
    table.changed = [&changes]
    {
        ++changes;
    };

    EXPECT_FALSE(table.setData(table.index(0, 0), QStringLiteral("w2c")));
    EXPECT_FALSE(table.setData(table.index(0, 0), QStringLiteral("0")));
    EXPECT_EQ(model.sources[0].position, "w1c");
    EXPECT_EQ(changes, 0);

    ASSERT_TRUE(table.setData(table.index(0, 0), QStringLiteral(" W1E-1 ")));
    EXPECT_EQ(model.sources[0].position, "w1e-1");
    EXPECT_EQ(table.index(0, 0).data().toString(), QStringLiteral("w1e-1"));
    EXPECT_EQ(changes, 1);
}

TEST_P(AntennaTableLimit, RejectsInsertionAtItsStorageLimitAndAllowsInsertionAfterRemoval)
{
    qmmana::AntennaModel model;
    const auto kind = GetParam();
    const std::size_t limit = kind == TableKind::wires ? qmmana::max_wires
        : kind == TableKind::sources ? qmmana::max_sources : qmmana::max_loads;

    // Wire deletion has no references in this case. Source/load rows can be
    // edited independently while the document is under construction.
    if (kind == TableKind::wires)
        model.wires.resize(limit);
    else if (kind == TableKind::sources)
        model.sources.resize(limit);
    else
        model.loads.resize(limit);
    AntennaTableModel table(model, kind);
    int changes = 0;
    table.changed = [&changes]
    {
        ++changes;
    };

    EXPECT_FALSE(table.append_row());
    EXPECT_EQ(table.rowCount(), static_cast<int>(limit));
    EXPECT_EQ(changes, 0);

    ASSERT_TRUE(table.remove_row(table.rowCount() - 1));
    ASSERT_TRUE(table.append_row());
    EXPECT_EQ(table.rowCount(), static_cast<int>(limit));
    EXPECT_EQ(changes, 2);
}

INSTANTIATE_TEST_SUITE_P(
    OriginalLimits, AntennaTableLimit,
    testing::Values(TableKind::wires, TableKind::sources, TableKind::loads));

TEST(AntennaTableModel, RejectsWireDeletionThatWouldRetargetRelativeReferences)
{
    auto model = dipole();
    model.wires.push_back({1, -5.1, 0, 1, 5.1, 0, 0.001, 20});
    model.sources[0].position = "w2c";
    const auto before = model;
    AntennaTableModel table(model, TableKind::wires);
    int changes = 0;
    table.changed = [&changes]
    {
        ++changes;
    };

    EXPECT_FALSE(table.remove_row(0));
    EXPECT_FALSE(table.remove_row(1));

    EXPECT_EQ(model, before);
    EXPECT_EQ(changes, 0);
}

TEST(AntennaTableModel, RejectsWireDeletionWhenAbsolutePulseReferencesCannotBeRemapped)
{
    auto model = dipole();
    model.sources[0].position = "10";
    const auto before = model;
    AntennaTableModel table(model, TableKind::wires);

    EXPECT_FALSE(table.remove_row(0));
    EXPECT_EQ(model, before);
}

TEST(AntennaTableModel, CanDeleteATrailingWireWithoutChangingEarlierLoadReferences)
{
    auto model = dipole();
    model.wires.push_back({1, -5.1, 0, 1, 5.1, 0, 0.001, 20});
    model.loads = {polynomial_load()};
    const auto source = model.sources[0];
    const auto load = model.loads[0];
    AntennaTableModel table(model, TableKind::wires);

    ASSERT_TRUE(table.remove_row(1));

    EXPECT_EQ(model.wires.size(), 1U);
    EXPECT_EQ(model.sources[0], source);
    EXPECT_EQ(model.loads[0], load);
}

TEST(AntennaTableModel, PositionEditsPreserveAllPolynomialCoefficients)
{
    auto model = dipole();
    model.loads = {polynomial_load()};
    auto expected = model.loads[0];
    expected.position = "w1e-1";
    AntennaTableModel table(model, TableKind::loads);

    ASSERT_TRUE(table.setData(table.index(0, 0), QStringLiteral(" w1E-1 ")));
    EXPECT_EQ(table.index(0, 0).data().toString(), QStringLiteral("w1e-1"));

    EXPECT_EQ(model.loads[0], expected);
    EXPECT_FALSE(table.setData(table.index(0, 1), QStringLiteral("1")));
    EXPECT_FALSE(table.setData(table.index(0, 2), QStringLiteral("500")));
    EXPECT_EQ(model.loads[0], expected);
}

TEST(AntennaTableModel, ReplacesPolynomialPairsAtomicallyAndClearsUnusedCoefficients)
{
    auto model = dipole();
    model.loads = {polynomial_load()};
    const auto before = model.loads[0];
    AntennaTableModel table(model, TableKind::loads);
    int changes = 0;
    table.changed = [&changes]
    {
        ++changes;
    };

    EXPECT_FALSE(table.setData(table.index(0, 5), QStringLiteral("8;9 | invalid;2")));
    EXPECT_EQ(model.loads[0], before);
    EXPECT_EQ(changes, 0);
    ASSERT_TRUE(table.setData(table.index(0, 5), QStringLiteral("8;9 | 1e-6;2")));

    const auto& load = model.loads[0];
    EXPECT_EQ(load.coefficient_count, 2U);
    EXPECT_DOUBLE_EQ(load.a[0], 8);
    EXPECT_DOUBLE_EQ(load.b[0], 9);
    EXPECT_DOUBLE_EQ(load.a[1], 1e-6);
    EXPECT_DOUBLE_EQ(load.b[1], 2);
    EXPECT_TRUE(std::all_of(load.a.begin() + 2, load.a.end(), [](double value)
    {
        return value == qmmana::missing_value;
    }));

    EXPECT_TRUE(std::all_of(load.b.begin() + 2, load.b.end(), [](double value)
    {
        return value == qmmana::missing_value;
    }));

    EXPECT_EQ(changes, 1);
}

TEST(AntennaTableModel, SwitchingFromLcqToImpedanceRemovesCoefficientsThatCannotBeSaved)
{
    auto model = dipole();
    qmmana::Load load;
    load.position = "w1c";
    load.type = 0;
    load.a[0] = 5;
    load.b[0] = 10;
    load.a[1] = 200;
    model.loads = {load};
    AntennaTableModel table(model, TableKind::loads);

    ASSERT_TRUE(table.setData(table.index(0, 1), QStringLiteral("1")));

    const auto& impedance = model.loads[0];
    EXPECT_EQ(impedance.type, 1);
    EXPECT_EQ(impedance.position, "w1c");
    EXPECT_EQ(impedance.coefficient_count, 0U);
    EXPECT_TRUE(std::all_of(impedance.a.begin() + 1, impedance.a.end(), [](double value)
    {
        return value == qmmana::missing_value;
    }));

    EXPECT_TRUE(std::all_of(impedance.b.begin() + 1, impedance.b.end(), [](double value)
    {
        return value == qmmana::missing_value;
    }));

    EXPECT_FALSE(table.flags(table.index(0, 4)).testFlag(Qt::ItemIsEditable));
}

} // namespace
