#include "legacy_binary_codec_detail.h"

#include <array>
#include <bit>
#include <limits>
#include <utility>

namespace qmmana
{

LegacyBinaryError::LegacyBinaryError(std::string_view format, std::size_t offset,
                                     std::string_view field, std::string_view message)
    : std::runtime_error(std::string(format) + " byte " + std::to_string(offset) + " ("
                         + std::string(field) + "): " + std::string(message)),
      offset_(offset), field_(field)
{
}

namespace legacy_binary
{
namespace
{

static_assert(std::numeric_limits<float>::is_iec559 && sizeof(float) == 4);
static_assert(std::numeric_limits<double>::is_iec559 && sizeof(double) == 8);

std::uint64_t read_little_endian(std::string_view bytes)
{
    std::uint64_t value = 0;

    for (auto it = bytes.rbegin(); it != bytes.rend(); ++it)
        value = (value << 8U) | static_cast<unsigned char>(*it);

    return value;
}

template<std::size_t Size>
void write_little_endian(Writer& writer, std::uint64_t value, std::string_view field)
{
    std::array<char, Size> bytes{};

    for (auto& byte : bytes)
    {
        byte = std::bit_cast<char>(static_cast<unsigned char>(value & 0xffU));
        value >>= 8U;
    }

    writer.bytes(std::string_view(bytes.data(), bytes.size()), field);
}

} // namespace

Reader::Reader(std::string_view data, std::string_view format) : data_(data), format_(format)
{
    if (data.size() > legacy_binary_max_size)
        fail("file", "file exceeds 16 MiB");
}

std::string_view Reader::bytes(std::size_t size, std::string_view field)
{
    if (size > remaining())
        fail(field, "truncated data");

    const auto result = data_.substr(offset_, size);
    offset_ += size;
    return result;
}

void Reader::skip(std::size_t size, std::string_view field)
{
    static_cast<void>(bytes(size, field));
}

std::int16_t Reader::i16(std::string_view field)
{
    return std::bit_cast<std::int16_t>(u16(field));
}

std::uint16_t Reader::u16(std::string_view field)
{
    return static_cast<std::uint16_t>(read_little_endian(bytes(2, field)));
}

std::int32_t Reader::i32(std::string_view field)
{
    return std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(read_little_endian(bytes(4, field))));
}

float Reader::f32(std::string_view field)
{
    return std::bit_cast<float>(i32(field));
}

double Reader::f64(std::string_view field)
{
    return std::bit_cast<double>(read_little_endian(bytes(8, field)));
}

std::size_t Reader::count(std::string_view field, std::size_t maximum, std::size_t record_size)
{
    const auto value = i32(field);

    if (value < 0 || static_cast<std::size_t>(value) > maximum)
        fail(field, "count exceeds the format limit");

    const auto count = static_cast<std::size_t>(value);
    if (record_size != 0 && count > remaining() / record_size)
        fail(field, "truncated records");

    return count;
}

void Reader::finish() const
{
    if (remaining() != 0)
        fail("file", "unexpected trailing data");
}

void Reader::fail(std::string_view field, std::string_view message) const
{
    throw LegacyBinaryError(format_, offset_, field, message);
}

void Writer::check_size(std::size_t added, std::string_view field) const
{
    if (added > legacy_binary_max_size - data_.size())
        fail(field, "file exceeds 16 MiB");
}

void Writer::bytes(std::string_view value, std::string_view field)
{
    check_size(value.size(), field);
    data_.append(value);
}

void Writer::zeros(std::size_t size, std::string_view field)
{
    check_size(size, field);
    data_.append(size, '\0');
}

void Writer::i16(std::int16_t value, std::string_view field)
{
    u16(std::bit_cast<std::uint16_t>(value), field);
}

void Writer::u16(std::uint16_t value, std::string_view field)
{
    write_little_endian<2>(*this, value, field);
}

void Writer::i32(std::int32_t value, std::string_view field)
{
    write_little_endian<4>(*this, std::bit_cast<std::uint32_t>(value), field);
}

void Writer::f32(float value, std::string_view field)
{
    i32(std::bit_cast<std::int32_t>(value), field);
}

void Writer::f64(double value, std::string_view field)
{
    write_little_endian<8>(*this, std::bit_cast<std::uint64_t>(value), field);
}

void Writer::count(std::size_t size, std::size_t maximum, std::string_view field)
{
    if (size > maximum || size > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()))
        fail(field, "count exceeds the format limit");

    i32(static_cast<std::int32_t>(size), field);
}

std::string Writer::finish()
{
    return std::move(data_);
}

void Writer::fail(std::string_view field, std::string_view message) const
{
    throw LegacyBinaryError(format_, data_.size(), field, message);
}

} // namespace legacy_binary
} // namespace qmmana
