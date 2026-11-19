#pragma once

#include "arithmetic_case.h"
#include <gtest/gtest.h>

namespace
{

class ExpressionArithmetic : public testing::TestWithParam<ArithmeticCase>
{
};

} // namespace
