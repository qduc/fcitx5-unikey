// SPDX-License-Identifier: GPL-2.0-or-later
#include "vni.h"

#include <array>

namespace viet {
namespace {

// Each row holds the untoned letter, then sắc, huyền, hỏi, ngã, nặng.
constexpr std::array<std::u32string_view, 24> vowels{
    U"aáàảãạ", U"ăắằẳẵặ", U"âấầẩẫậ", U"eéèẻẽẹ", U"êếềểễệ", U"iíìỉĩị",
    U"oóòỏõọ", U"ôốồổỗộ", U"ơớờởỡợ", U"uúùủũụ", U"ưứừửữự", U"yýỳỷỹỵ",
    U"AÁÀẢÃẠ", U"ĂẮẰẲẴẶ", U"ÂẤẦẨẪẬ", U"EÉÈẺẼẸ", U"ÊẾỀỂỄỆ", U"IÍÌỈĨỊ",
    U"OÓÒỎÕỌ", U"ÔỐỒỔỖỘ", U"ƠỚỜỞỠỢ", U"UÚÙỦŨỤ", U"ƯỨỪỬỮỰ", U"YÝỲỶỸỴ",
};

struct Vowel {
    std::size_t row;
    std::size_t tone;
};

std::optional<Vowel> vowel(char32_t ch) {
    for (std::size_t row = 0; row < vowels.size(); ++row) {
        const auto tone = vowels[row].find(ch);
        if (tone != std::u32string_view::npos) {
            return Vowel{row, tone};
        }
    }
    return std::nullopt;
}

char32_t lower(char32_t ch) {
    return ch >= U'A' && ch <= U'Z' ? ch + (U'a' - U'A') : ch;
}

bool asciiLetter(char32_t ch) {
    return lower(ch) >= U'a' && lower(ch) <= U'z';
}

void appendUtf8(std::string &out, std::u32string_view word) {
    for (auto ch : word) {
        // All supported letters are in the Basic Multilingual Plane.
        if (ch >= 0x800) {
            out += static_cast<char>(0xe0 | (ch >> 12));
            out += static_cast<char>(0x80 | ((ch >> 6) & 0x3f));
        } else if (ch >= 0x80) {
            out += static_cast<char>(0xc0 | (ch >> 6));
        }
        out += static_cast<char>(ch < 0x80 ? ch : 0x80 | (ch & 0x3f));
    }
}

struct Nucleus {
    std::size_t begin;
    std::size_t end;
    bool closed;
};

std::optional<Nucleus> nucleus(std::u32string_view word) {
    std::size_t begin = 0;
    // The vowel in qu/gi is part of the onset when another vowel follows.
    if (word.size() >= 3 && vowel(word[2])) {
        const auto medial = vowel(word[1]);
        if (medial && ((lower(word[0]) == U'q' && medial->row % 12 == 9) ||
                       (lower(word[0]) == U'g' && medial->row % 12 == 5))) {
            begin = 2;
        }
    }
    while (begin < word.size() && !vowel(word[begin])) {
        if (!asciiLetter(word[begin]) && word[begin] != U'đ' && word[begin] != U'Đ') {
            return std::nullopt;
        }
        ++begin;
    }
    auto end = begin;
    while (end < word.size() && vowel(word[end])) {
        ++end;
    }
    if (begin == end || end - begin > 3 || word.size() - end > 2) {
        return std::nullopt;
    }

    std::u32string coda;
    for (auto ch : word.substr(end)) {
        coda += lower(ch);
    }
    if (!coda.empty() && coda != U"c" && coda != U"ch" && coda != U"m" &&
        coda != U"n" && coda != U"ng" && coda != U"nh" && coda != U"p" && coda != U"t") {
        return std::nullopt;
    }
    return Nucleus{begin, end, !coda.empty()};
}

std::size_t tonePosition(std::u32string_view word, Nucleus span) {
    for (auto i = span.end; i > span.begin; --i) {
        const auto row = vowel(word[i - 1])->row % 12;
        // A ê, ô, or ơ carries the tone of a compound nucleus.
        if (row == 4 || row == 7 || row == 8) {
            return i - 1;
        }
    }
    const auto size = span.end - span.begin;
    if (size == 3 || (size == 2 && span.closed)) {
        return span.begin + 1;
    }
    return span.begin;
}

std::size_t clearTone(std::u32string &word) {
    std::size_t tone = 0;
    for (auto &ch : word) {
        if (auto letter = vowel(ch); letter && letter->tone) {
            tone = letter->tone;
            ch = vowels[letter->row][0];
        }
    }
    return tone;
}

void completeHornPair(std::u32string &word, Nucleus span) {
    if (span.begin + 2 >= word.size() || span.end - span.begin < 2) {
        return;
    }
    const auto u = *vowel(word[span.begin]);
    const auto o = *vowel(word[span.begin + 1]);
    if (u.row % 12 == 9 && o.row % 12 == 8) {
        word[span.begin] = vowels[u.row + 1][u.tone];
    }
}

void placeTone(std::u32string &word, Nucleus span, std::size_t tone) {
    const auto index = tonePosition(word, span);
    word[index] = vowels[vowel(word[index])->row][tone];
}

bool shape(std::u32string &word, Nucleus span, char32_t digit, bool &undo) {
    for (auto i = span.end; i > span.begin; --i) {
        const auto letter = *vowel(word[i - 1]);
        const auto row = letter.row % 12;
        const auto caseOffset = letter.row - row;
        std::size_t plain = row, marked = row;
        if (digit == U'6' && row <= 2) {
            plain = 0;
            marked = 2;
        } else if (digit == U'6' && (row == 3 || row == 4)) {
            plain = 3;
            marked = 4;
        } else if (digit == U'6' && row >= 6 && row <= 8) {
            plain = 6;
            marked = 7;
        } else if (digit == U'7' && row >= 6 && row <= 8) {
            plain = 6;
            marked = 8;
        } else if (digit == U'7' && (row == 9 || row == 10)) {
            plain = 9;
            marked = 10;
        } else if (digit == U'8' && row <= 2) {
            plain = 0;
            marked = 1;
        } else {
            continue;
        }

        undo = row == marked;
        word[i - 1] = vowels[caseOffset + (undo ? plain : marked)][letter.tone];

        // The uo nucleus takes two horns. In "quơ", u belongs to the onset.
        if (digit == U'7' && marked == 8 && i - 1 > span.begin) {
            const auto previous = *vowel(word[i - 2]);
            const auto previousRow = previous.row % 12;
            if (previousRow == 10 || (previousRow == 9 && i < word.size())) {
                const auto next = previous.row - previousRow + (undo ? 9 : 10);
                word[i - 2] = vowels[next][previous.tone];
            }
        }
        return true;
    }
    return false;
}

bool crossD(std::u32string &word, bool &undo) {
    if (word.empty()) {
        return false;
    }
    auto &initial = word.front();
    switch (initial) {
    case U'd':
        initial = U'đ';
        return true;
    case U'D':
        initial = U'Đ';
        return true;
    case U'đ':
        initial = U'd';
        break;
    case U'Đ':
        initial = U'D';
        break;
    default:
        return false;
    }
    undo = true;
    return true;
}

// A repeated modifier undoes the mark and inserts the literal digit.
void modify(std::u32string &word, char32_t digit) {
    bool applied = false;
    bool undo = false;
    if (digit == U'9') {
        applied = crossD(word, undo);
    } else if (auto span = nucleus(word)) {
        if (digit <= U'5') {
            const auto previous = clearTone(word);
            const auto tone = static_cast<std::size_t>(digit - U'0');
            undo = tone != 0 && tone == previous;
            applied = tone != 0 || previous != 0;
            if (!undo) {
                placeTone(word, *span, tone);
            }
        } else {
            applied = shape(word, *span, digit, undo);
            if (applied) {
                placeTone(word, *span, clearTone(word));
            }
        }
    }
    if (!applied || undo) {
        word += digit;
    }
}

} // namespace

std::optional<Stroke> VniComposer::strokeFor(uint32_t codepoint) {
    if (asciiLetter(codepoint) || (codepoint >= '0' && codepoint <= '9') ||
        codepoint == U'đ' || codepoint == U'Đ' || vowel(codepoint)) {
        return Stroke{0, false, static_cast<int>(codepoint)};
    }
    return std::nullopt;
}

void VniComposer::reset() {
    word_.clear();
    raw_.clear();
    prefixBytes_ = 0;
}

void VniComposer::render(std::string &text) const {
    text.resize(prefixBytes_);
    appendUtf8(text, word_);
}

void VniComposer::apply(const Stroke &stroke, std::string &text) {
    if (stroke.rebuilt) {
        const auto ch = static_cast<char32_t>(*stroke.rebuilt);
        word_ += ch;
        raw_ += ch;
    } else if (boundary(stroke.sym)) {
        text += static_cast<char>(stroke.sym);
        reset();
        prefixBytes_ = text.size();
        return;
    } else {
        const auto ch = static_cast<char32_t>(stroke.sym);
        raw_ += ch;
        if (!stroke.passThrough && ch >= U'0' && ch <= U'9') {
            modify(word_, ch);
        } else {
            word_ += ch;
            if (auto span = nucleus(word_)) {
                completeHornPair(word_, *span);
                placeTone(word_, *span, clearTone(word_));
            }
        }
    }
    render(text);
}

bool VniComposer::boundary(Key key) const {
    return !asciiLetter(key) && (key < '0' || key > '9');
}

bool VniComposer::restoreRaw(std::string &text) {
    if (raw_ == word_) {
        return false;
    }
    word_ = raw_;
    render(text);
    return true;
}

} // namespace viet
