#pragma once

#include <stdexcept>

namespace
{

class ObserverFailure : public std::runtime_error
{
public:
    ObserverFailure() : std::runtime_error("observer stopped the calculation")
    {
    }
};

} // namespace
