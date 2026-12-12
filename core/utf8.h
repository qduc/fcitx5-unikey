// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <cstddef>
#include <string_view>

namespace viet::utf8 {

constexpr auto INVALID_LENGTH = static_cast<std::size_t>(-1);

constexpr bool isContinuation(unsigned char byte) {
    return (byte & 0xc0) == 0x80;
}

// A browser may change an ordinary space to NBSP at the end of an
// editable line and change it back on the next insertion. Compare only
// surrounding context this way. A rewrite still needs an exact source.
constexpr bool sameTextWithNormalizedSpaces(std::string_view left, std::string_view right) {
    const auto next = [](std::string_view &text) {
        if (text.starts_with("\u00a0")) {
            text.remove_prefix(2);
            return ' ';
        }
        const char byte = text.front();
        text.remove_prefix(1);
        return byte;
    };
    while (!left.empty() && !right.empty()) {
        if (next(left) != next(right)) {
            return false;
        }
    }
    return left.empty() && right.empty();
}

constexpr std::size_t lengthValidated(std::string_view text) {
    std::size_t length = 0;
    while (!text.empty()) {
        const auto lead = static_cast<unsigned char>(text.front());
        if (lead < 0x80) {
            text.remove_prefix(1);
            ++length;
            continue;
        }
        if (lead < 0xc2 || lead > 0xf4) {
            return INVALID_LENGTH;
        }
        const std::size_t width = lead < 0xe0 ? 2 : lead < 0xf0 ? 3 : 4;
        if (text.size() < width) {
            return INVALID_LENGTH;
        }
        const auto second = static_cast<unsigned char>(text[1]);
        // Reject overlong encodings, surrogates, and values above U+10FFFF.
        if ((lead == 0xe0 && second < 0xa0) ||
            (lead == 0xed && second > 0x9f) ||
            (lead == 0xf0 && second < 0x90) ||
            (lead == 0xf4 && second > 0x8f)) {
            return INVALID_LENGTH;
        }
        for (std::size_t i = 1; i < width; ++i) {
            if (!isContinuation(text[i])) {
                return INVALID_LENGTH;
            }
        }
        text.remove_prefix(width);
        ++length;
    }
    return length;
}

// The caller supplies validated text and a character index within its length.
constexpr std::size_t byteOffset(std::string_view text, std::size_t characters) {
    std::size_t offset = 0;
    while (characters > 0) {
        ++offset;
        while (offset < text.size() && isContinuation(text[offset])) {
            ++offset;
        }
        --characters;
    }
    return offset;
}

} // namespace viet::utf8
