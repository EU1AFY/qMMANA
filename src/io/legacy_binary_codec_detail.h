#pragma once

#include <qmmana/io/legacy_binary_codec.h>

#include <cstdint>

namespace qmmana::legacy_binary
{

class Reader
{
public:
    Reader(std::string_view data, std::string_view format);

    [[nodiscard]] std::int16_t i16(std::string_view field);
    [[nodiscard]] std::uint16_t u16(std::string_view field);
    [[nodiscard]] std::int32_t i32(std::string_view field);
    [[nodiscard]] float f32(std::string_view field);
    [[nodiscard]] double f64(std::string_view field);
    [[nodiscard]] std::string_view bytes(std::size_t size, std::string_view field);
    void skip(std::size_t size, std::string_view field);
    [[nodiscard]] std::size_t count(std::string_view field, std::size_t maximum,
                                    std::size_t record_size = 0);
    [[nodiscard]] std::size_t remaining() const noexcept { return data_.size() - offset_; }
    void finish() const;
    [[noreturn]] void fail(std::string_view field, std::string_view message) const;

private:
    std::string_view data_;
    std::string_view format_;
    std::size_t offset_ = 0;
};

class Writer
{
public:
    explicit Writer(std::string_view format) : format_(format) {}

    void i16(std::int16_t value, std::string_view field);
    void u16(std::uint16_t value, std::string_view field);
    void i32(std::int32_t value, std::string_view field);
    void f32(float value, std::string_view field);
    void f64(double value, std::string_view field);
    void bytes(std::string_view value, std::string_view field);
    void zeros(std::size_t size, std::string_view field);
    void count(std::size_t size, std::size_t maximum, std::string_view field);
    [[nodiscard]] std::string finish();
    [[noreturn]] void fail(std::string_view field, std::string_view message) const;

private:
    void check_size(std::size_t added, std::string_view field) const;

    std::string data_;
    std::string_view format_;
};

[[nodiscard]] LegacyAntenna read_antenna(Reader& reader, const Environment& defaults = {});
void write_antenna(Writer& writer, const LegacyAntenna& antenna);

} // namespace qmmana::legacy_binary
