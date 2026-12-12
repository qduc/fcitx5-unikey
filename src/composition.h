/*
 * SPDX-FileCopyrightText: 2012-2018 CSSlayer <wengxt@gmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 */
#pragma once

#include <string>
#include "unikeyinputcontext.h"

namespace fcitx {

// Apply one UniKey result to a visible word, for both live input and replay.
void applyComposition(std::string &word, const UnikeyInputContext &context,
                      bool utf8Output, unsigned int literal);

} // namespace fcitx
