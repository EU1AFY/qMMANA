#pragma once

#include "antenna_table/antenna_table_model.h"
#include <gtest/gtest.h>

namespace
{

class AntennaTableLimit : public testing::TestWithParam<qmmana::ui::TableKind>
{
};

} // namespace
