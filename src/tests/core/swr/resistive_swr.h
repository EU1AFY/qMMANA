#pragma once

#include "resistive_case.h"
#include <gtest/gtest.h>

namespace
{

class ResistiveSwr : public testing::TestWithParam<ResistiveCase>
{
};

} // namespace
