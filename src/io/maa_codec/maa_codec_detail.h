#pragma once

#include <qmmana/io/maa_codec.h>

namespace qmmana::maa_codec_detail
{

inline constexpr std::size_t max_file_bytes = 8 * 1024 * 1024;

void check_text(std::string_view text, MaaTextEncoding encoding);
std::string key(std::string_view section, std::size_t row, std::size_t column);
void check_model(const AntennaModel& model);

} // namespace qmmana::maa_codec_detail
