#pragma once

#include <qmmana/core/optimization.h>
#include <qmmana/io/legacy_binary_codec.h>

namespace qmmana
{

// Pure MMANA Opt1.13 codec. The caller reads and writes the file in binary mode.
[[nodiscard]] MaoDocument parse_mao(std::string_view bytes, const Environment& defaults = {});
[[nodiscard]] std::string serialize_mao(const MaoDocument& document);

} // namespace qmmana
