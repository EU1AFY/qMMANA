#pragma once

#include "invalid_maa_case.h"
#include <gtest/gtest.h>

namespace
{

class InvalidMaa : public testing::TestWithParam<InvalidMaaCase>
{
};

} // namespace
