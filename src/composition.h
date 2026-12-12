/*
 * SPDX-FileCopyrightText: 2012-2018 CSSlayer <wengxt@gmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 */
#pragma once

#include "editor.h"
#include "unikeyinputcontext.h"

namespace fcitx {

class UnikeyComposer final : public viet::Composer {
public:
    explicit UnikeyComposer(UnikeyInputMethod *im) : context_(im) {}
    static std::optional<viet::Stroke> strokeFor(uint32_t codepoint);
    static bool isTelexToneKey(viet::Key key) {
        return key < 128 && std::string_view("sfrxjzSFRXJZ").find(
                                static_cast<char>(key)) != std::string_view::npos;
    }
    // These tone keys can also start a Vietnamese syllable.
    static bool isTelexToneInitial(viet::Key key) {
        return key < 128 && std::string_view("rsxRSX").find(
                                static_cast<char>(key)) != std::string_view::npos;
    }
    void reset() override { context_.resetBuf(); }
    void apply(const viet::Stroke &stroke, std::string &text) override;
    bool literal(viet::Key key) const override;
    bool boundary(viet::Key key) const override;
    bool restoreRaw(std::string &text) override;
    void flush(std::string &text) override;

    void configure(bool unicode, bool literalW) {
        unicode_ = unicode;
        literalW_ = literalW;
    }
    bool atBeginning() const { return context_.isAtWordBeginning(); }
    void setCapsState(bool shift, bool caps) { context_.setCapsState(shift, caps); }
    void prime(unsigned char key) { context_.putChar(key); }

private:
    UnikeyInputContext context_;
    bool unicode_ = true;
    bool literalW_ = false;
};

} // namespace fcitx
