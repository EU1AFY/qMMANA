#pragma once

#include <qmmana/core/antenna_model.h>
#include <qmmana/core/expression.h>
#include <qmmana/io/maa_codec/maa_error.h>

#include <cstddef>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>

namespace qmmana
{

// Legacy ANSI/Shift-JIS files are passed through byte for byte in text fields.
// UTF-8 mode checks encoding; neither mode performs an implicit conversion.
enum class MaaTextEncoding
{
    preserve_bytes,
    utf8
};
enum class MaaLineEnding
{
    crlf,
    lf
};
struct PreservedMaaNumber
{
    std::string expression;
    double value = 0.0;
    bool operator==(const PreservedMaaNumber&) const = default;
};

struct MaaDocument
{
    AntennaModel model;
    // Codec-owned field paths. Editing the numeric model invalidates stale
    // spellings automatically on write; parsing never depends on this cache.
    std::map<std::string, PreservedMaaNumber> expressions;
    bool operator==(const MaaDocument&) const = default;
};

struct MaaReadOptions
{
    Environment environment{}; // Defaults for environment fields absent in .maa.
    // InitAntDef establishes this R before LoadAntStrings reads the file.
    ExpressionContext expressions{299.8 / 14.05};
    MaaTextEncoding encoding = MaaTextEncoding::preserve_bytes;
};

struct MaaWriteOptions
{
    MaaLineEnding line_ending = MaaLineEnding::crlf;
    bool preserve_expressions = true;
    MaaTextEncoding encoding = MaaTextEncoding::preserve_bytes;
};

// Pure codecs; the caller reads/writes file bytes in binary mode. parse_maa
// checks syntax and storage limits, leaving semantic validation to the caller.
// Comments use LF internally. Input UTF-8 BOM is accepted; output has no BOM.
[[nodiscard]] MaaDocument parse_maa(std::string_view bytes, const MaaReadOptions& options = {});
// Source and load wire references are written in lowercase.
[[nodiscard]] std::string serialize_maa(
    const MaaDocument& document, const MaaWriteOptions& options = {});

// Parse and validate a temporary document, then atomically replace the target.
// Any exception leaves target unchanged. No GUI or global state is accessed.
void load_maa_document(
    MaaDocument& target, std::string_view bytes, const MaaReadOptions& options = {});

} // namespace qmmana
