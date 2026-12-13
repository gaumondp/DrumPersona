// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// Numbers in files, read on the classic locale and written with
// std::to_chars: independent of the C locale (a host that set a French locale
// would make std::stof read "0.5" as 0), no exception, and the shortest text
// that reads back as the same float (std::ostream prints 6 digits and drifts).

#include <cctype>
#include <charconv>
#include <cmath>
#include <locale>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>

namespace dp
{
/**
 * A decimal number written with a '.', whole text only.
 * @param s the text.
 * @return the value, or nullopt when s is not exactly a finite number.
 */
inline std::optional<float> parseNumber (std::string_view s)
{
    // Not std::from_chars: Apple's libc++ has it for floats only from the
    // macOS 26 SDK. A stream on the classic locale ignores setlocale too.
    if (s.empty() || std::isspace ((unsigned char) s.front())) return std::nullopt;
    std::istringstream in{ std::string (s) };
    in.imbue (std::locale::classic());
    float v{};
    in >> v;
    if (in.fail() || in.peek() != std::char_traits<char>::eof() || ! std::isfinite (v)) return std::nullopt;
    return v;
}

/**
 * A whole number, whole text only.
 * @param s the text.
 * @return the value, or nullopt.
 */
inline std::optional<int> parseInt (std::string_view s)
{
    int v{};
    const auto [end, ec] = std::from_chars (s.data(), s.data() + s.size(), v);
    if (ec != std::errc{} || end != s.data() + s.size()) return std::nullopt;
    return v;
}

/**
 * A float as the shortest text that reads back as the same value ("0.35", "2").
 * @param v the value.
 * @return its text, with a '.'.
 */
inline std::string formatNumber (float v)
{
    char buf[32];
    const auto [end, ec] = std::to_chars (buf, buf + sizeof (buf), v);
    return ec == std::errc{} ? std::string (buf, end) : std::string ("0");
}
} // namespace dp
