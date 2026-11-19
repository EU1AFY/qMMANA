#include <qmmana/io/maa_codec/maa_error.h>

#include <utility>

namespace qmmana
{

MaaError::MaaError(MaaErrorCode code, std::size_t line, std::string field, std::string message)
    : std::runtime_error(".maa line " + std::to_string(line) + " (" + field + "): " + message),
      code_(code), line_(line), field_(std::move(field))
{
}

} // namespace qmmana
