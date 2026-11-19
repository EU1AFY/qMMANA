#pragma once

#include "rounding_case.h"
#include <gtest/gtest.h>

namespace
{

class ExpressionRounding : public testing::TestWithParam<RoundingCase>
{
};

} // namespace
