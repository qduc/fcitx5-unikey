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

void applyComposition(std::string &word, const UnikeyInputContext &context,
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

} // namespace fcitx
