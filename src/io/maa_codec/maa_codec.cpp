// Copyright 1999-2013 Makoto Mori, Nobuyuki Oba
// Derived from MMANA, orig/Main.cpp: SaveAntStrings/LoadAntStrings and
// orig/ComLib.cpp: AdjPdef, Seg2Str.
//
// MMANA is free software: you can redistribute it and/or modify it under the
// terms of the GNU Lesser General Public License as published by the Free
// Software Foundation, either version 3 of the License, or (at your option)
// any later version. Distributed WITHOUT ANY WARRANTY; without even the
// implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
// See <https://www.gnu.org/licenses/> for the license terms.

#include "maa_codec_detail.h"

#include <cstdint>
#include <type_traits>
#include <utility>

namespace qmmana::maa_codec_detail
{
namespace
{

bool valid_utf8(std::string_view text)
{
    std::uint32_t value = 0;
    std::uint32_t minimum = 0;
    int remaining = 0;

    for (const char ch : text)
    {
        const auto byte = static_cast<unsigned char>(ch);

        if (remaining == 0)
        {
            if (byte < 0x80)
                continue;

            if (byte >= 0xc2 && byte <= 0xdf)
            {
                remaining = 1; value = byte & 0x1fU; minimum = 0x80;
            }
            else if (byte >= 0xe0 && byte <= 0xef)
            {
                remaining = 2; value = byte & 0x0fU; minimum = 0x800;
            }
            else if (byte >= 0xf0 && byte <= 0xf4)
            {
                remaining = 3; value = byte & 0x07U; minimum = 0x10000;
            }
            else
            {
                return false;
            }
        }
        else
        {
            if ((byte & 0xc0U) != 0x80U)
                return false;

            value = (value << 6) | (byte & 0x3fU);

            if (--remaining == 0 &&
                (value < minimum || value > 0x10ffff || (value >= 0xd800 && value <= 0xdfff)))
            {
                return false;
            }
        }
    }

    return remaining == 0;
}

} // namespace

void check_text(std::string_view text, MaaTextEncoding encoding)
{
    if (text.find('\0') != std::string_view::npos ||
        text.starts_with("\xff\xfe") || text.starts_with("\xfe\xff"))
    {
        throw MaaError(MaaErrorCode::invalid_text, 0, "encoding", "NUL/UTF-16 is unsupported");
    }

    if (encoding == MaaTextEncoding::utf8 && !valid_utf8(text))
    {
        throw MaaError(MaaErrorCode::invalid_text, 0, "encoding", "invalid UTF-8");
    }
}

std::string key(std::string_view section, std::size_t row, std::size_t column)
{
    return std::string(section) + "/" + std::to_string(row) + "/" + std::to_string(column);
}

void check_model(const AntennaModel& model)
{
    const auto issues = validate_antenna_model(model);

    if (!issues.empty())
        throw MaaError(MaaErrorCode::invalid_model, 0, issues.front().field, issues.front().message);
}

} // namespace qmmana::maa_codec_detail

namespace qmmana
{

void load_maa_document(MaaDocument& target, std::string_view bytes, const MaaReadOptions& options)
{
    auto temporary = parse_maa(bytes, options);
    maa_codec_detail::check_model(temporary.model);
    static_assert(std::is_nothrow_swappable_v<AntennaModel>);
    static_assert(noexcept(target.expressions.swap(temporary.expressions)));
    using std::swap;
    swap(target.model, temporary.model);
    target.expressions.swap(temporary.expressions);
}

} // namespace qmmana
