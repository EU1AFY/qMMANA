#pragma once

#include "position_case.h"
#include <gtest/gtest.h>

namespace
{

class AntennaPosition : public testing::TestWithParam<PositionCase>
{
};

} // namespace
