/*
 * SPDX-FileCopyrightText: 2012-2018 CSSlayer <wengxt@gmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 */
#include "composition.h"
#include "unikey-constants.h"
#include "unikey-utils.h"
#include <fcitx-utils/utf8.h>

namespace fcitx {

static void applyComposition(std::string &word, const UnikeyInputContext &context,
                             bool utf8Output, unsigned int literal) {
    auto end = word.size();
    for (int left = context.backspaces(); left > 0 && end; ) {
        if ((static_cast<unsigned char>(word[--end]) & 0xc0) != 0x80) {
            --left;
        }
    }
    word.resize(end);
    if (context.bufChars() <= 0) {
        if (literal) {
            word.append(utf8::UCS4ToUTF8(literal));
        }
    } else if (utf8Output) {
        word.append(reinterpret_cast<const char *>(context.buf()),
                    context.bufChars());
    } else {
        unsigned char buf[CONVERT_BUF_SIZE + 1];
        int remaining = CONVERT_BUF_SIZE;
        latinToUtf(buf, context.buf(), context.bufChars(), &remaining);
        word.append(reinterpret_cast<const char *>(buf),
                    CONVERT_BUF_SIZE - remaining);
    }
}

std::optional<viet::Stroke> UnikeyComposer::strokeFor(uint32_t codepoint) {
    if (codepoint < 128) {
        if (codepoint < 32 || codepoint == 127 || isWordBreakSym(codepoint)) {
            return std::nullopt;
        }
        return viet::Stroke{codepoint};
    }
    const auto token = charToVnLexi(codepoint);
    if (token == vnl_nonVnChar) {
        return std::nullopt;
    }
    return viet::Stroke{0, false, token};
}

void UnikeyComposer::apply(const viet::Stroke &stroke, std::string &text) {
    if (stroke.rebuilt) {
        context_.rebuildChar(static_cast<VnLexiName>(*stroke.rebuilt));
    } else if (stroke.passThrough) {
        context_.putChar(stroke.sym);
    } else {
        context_.filter(stroke.sym);
    }
    applyComposition(text, context_, unicode_, stroke.sym);
}

bool UnikeyComposer::literal(viet::Key key) const {
    return literalW_ && (key == 'w' || key == 'W') && atBeginning();
}

bool UnikeyComposer::boundary(viet::Key key) const {
    return key < 128 && isWordBreakSym(key);
}

bool UnikeyComposer::restoreRaw(std::string &text) {
    context_.restoreKeyStrokes();
    if (context_.bufChars() <= 0) {
        return false;
    }
    // UniKey returns the replacement width of the current word only.
    applyComposition(text, context_, unicode_, 0);
    return true;
}

void UnikeyComposer::flush(std::string &text) {
    context_.filter(0);
    applyComposition(text, context_, unicode_, 0);
}

} // namespace fcitx
