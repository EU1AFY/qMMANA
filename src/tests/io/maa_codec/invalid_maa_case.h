#pragma once

#include <qmmana/io/maa_codec/maa_error.h>
#include <string>

namespace
{

struct InvalidMaaCase
{
    std::string text;
    qmmana::MaaErrorCode expected_code;
};

} // namespace
