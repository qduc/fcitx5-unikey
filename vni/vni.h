// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "editor.h"

namespace viet {

class VniComposer final : public Composer {
public:
    static std::optional<Stroke> strokeFor(uint32_t codepoint);

    void reset() override;
    void apply(const Stroke &stroke, std::string &text) override;
    bool boundary(Key key) const override;
    bool restoreRaw(std::string &text) override;

private:
    void render(std::string &text) const;

    std::u32string word_;
    std::u32string raw_;
    std::size_t prefixBytes_ = 0;
};

} // namespace viet
