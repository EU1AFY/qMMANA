#pragma once

#include "published_dipole_case.h"
#include <gtest/gtest.h>

namespace
{

class PublishedMininecDipole : public testing::TestWithParam<PublishedDipoleCase>
{
};

} // namespace
