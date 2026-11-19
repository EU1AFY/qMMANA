#pragma once

#include <qmmana/core/antenna_model.h>

#include <cstddef>
#include <stdexcept>
#include <string>
#include <string_view>

namespace qmmana
{

inline constexpr std::size_t legacy_binary_max_size = 16U * 1024U * 1024U;

class LegacyBinaryError : public std::runtime_error
{
public:
    LegacyBinaryError(std::string_view format, std::size_t offset, std::string_view field,
                      std::string_view message);

    [[nodiscard]] std::size_t offset() const noexcept { return offset_; }
    [[nodiscard]] const std::string& field() const noexcept { return field_; }

private:
    std::size_t offset_;
    std::string field_;
};

} // namespace qmmana
