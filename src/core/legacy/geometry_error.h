// Derived from MMANA ComLib.h/ComLib.cpp.
// Copyright 1999-2013 Makoto Mori, Nobuyuki Oba. LGPL-3.0-or-later.
#pragma once

#include <stdexcept>

namespace qmmana::legacy
{

class GeometryError : public std::runtime_error
{
public:
    using std::runtime_error::runtime_error;
};

} // namespace qmmana::legacy
