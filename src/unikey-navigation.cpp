// SPDX-License-Identifier: GPL-2.0-or-later

#include "unikey-state.h"
#include "unikey-utils.h"
#include "utf8.h"
#include <fcitx-utils/utf8.h>
#include <fcitx/inputcontext.h>
#include <algorithm>
#include <utility>

namespace fcitx {

void UnikeyState::consumeMarkedSnapshot(const MarkedNavigation *move) {
    // After a native edit or preedit transfer the old text can no longer
    // authorize a deletion, even if the client repeats the report.
    if (markedPreeditEnabled()) {
        const auto &st = ic_->surroundingText();
        if (move && move->sourceKnown) {
            consumedMarkedText_ = move->text;
        } else if (surroundingCurrent_ && st.isValid()) {
            consumedMarkedText_ = st.text();
        }
        surroundingCurrent_ = false;
    }
}

void UnikeyState::MarkedNavigation::append(KeySym sym) {
    if (carets.empty() || carets.size() > 64) {
        carets.clear();
        return;
    }
    const auto length = viet::utf8::lengthValidated(text);
    const auto pos = carets.back();
    // Home and End may actually move to a wrapped or indented line.
    // Only allow a rewrite after observing the predicted position.
    if (sym == FcitxKey_Home) {
        carets.push_back(0);
    } else if (sym == FcitxKey_End) {
        carets.push_back(length);
    } else if (sym == FcitxKey_Left && pos > 0) {
        carets.push_back(pos - 1);
    } else if (sym == FcitxKey_Right && pos < length) {
        carets.push_back(pos + 1);
    } else {
        carets.clear();
    }
}

// VS Code sometimes reports several consecutive arrows together. Only
// skip intermediate positions across simple characters and require a
// separate report for the final step. A single arrow can cross an entire
// grapheme or an indentation block.
static size_t reportedSteps(const std::vector<size_t> &path, size_t cursor,
                            std::string_view text) {
    if (path.size() > 1 && path[1] == cursor) {
        return 1;
    }
    const auto from = path.front();
    const auto low = std::min(from, cursor);
    const auto high = std::max(from, cursor);
    const auto steps = high - low;
    if (steps < 2 || steps >= path.size() - 1 || (from > cursor && !cursor)) {
        return 0;
    }
    for (size_t i = 1; i <= steps + 1; ++i) {
        if (path[i] != (from < cursor ? from + i : from - i)) {
            return 0;
        }
    }
    auto it = utf8::nextNChar(text.begin(), low);
    bool space = false;
    for (size_t i = low; i < high; ++i) {
        uint32_t ch = 0;
        it = utf8::getNextChar(it, text.end(), &ch);
        if ((space && ch == ' ') || ((ch < 32 || ch > 126) && !isVnChar(ch))) {
            return 0;
        }
        space = ch == ' ';
    }
    return steps;
}

bool UnikeyState::MarkedNavigation::observe(const viet::Snapshot &st) {
    if (!st.valid) {
        carets.clear();
        return true;
    }
    // KWin may repeat the previous selection or pre-commit report.
    if (prior && prior->text() == st.text && prior->cursor() == st.cursor &&
        prior->anchor() == st.anchor) {
        return true;
    }
    if (st.selected) {
        return false;
    }
    if (!sourceKnown) {
        // The first report may be for an intermediate position. Remember
        // the document only to detect later changes, never to retone it.
        sourceKnown = true;
        text = st.text;
        return true;
    }
    if (text != st.text) {
        // A just-committed word can be followed by a phantom preedit
        // fragment in VS Code. Do not infer a destination from it.
        if (!committedEnd || !st.text.starts_with(std::string_view(text).substr(0, committedEnd))) {
            return false;
        }
        // Only accept *additional* bytes at the end of our own commit
        // during a confirmed Left, with Right still to be verified on
        // the same full text. A disappearing fragment means literal input.
        if (prior && st.text.size() > text.size() &&
            st.text.size() - text.size() <= text.size() - prior->text().size() &&
            st.text.ends_with(std::string_view(text).substr(committedEnd)) &&
            viet::utf8::lengthValidated(st.text) != viet::utf8::INVALID_LENGTH) {
            if (carets.size() < 3 || st.cursor != carets[1] ||
                st.cursor + 1 != carets[0] || carets[2] != carets[0]) {
                carets.clear();
                return true;
            }
            text = st.text;
        } else if (st.text.size() == committedEnd) {
            text = st.text;
            carets.clear();
            return true;
        } else {
            return false;
        }
    }
    if (carets.empty() || st.cursor == carets.front()) {
        return true;
    }
    if (const auto steps = reportedSteps(carets, st.cursor, text)) {
        carets.erase(carets.begin(), carets.begin() + steps);
        prior.reset();
    } else {
        // Unexplained jumps or reordered moves do not authorize deletion.
        // Preserve typed keys and let the timeout deliver them as preedit.
        carets.clear();
    }
    return true;
}

std::optional<UnikeyState::MarkedNavigation> UnikeyState::nextMarkedNavigation(KeySym sym) {
    if (!markedPreeditEnabled()) {
        return std::nullopt;
    }
    MarkedNavigation move;
    if (earlyInput_ && earlyInput_->navigation) {
        move = std::move(*earlyInput_->navigation);
        earlyInput_.reset();
        commitsAllowedAt_ = 0;
    } else {
        const auto st = editSnapshot();
        const auto length = viet::utf8::lengthValidated(st.text);
        const bool endpoint = sym == FcitxKey_Home || sym == FcitxKey_End;
        if (!st.valid || length == viet::utf8::INVALID_LENGTH || st.cursor > length) {
            // No starting position. Do not treat the first echo as final.
            return move;
        }
        move.text = st.text;
        move.sourceKnown = true;
        const auto &word = editor_.preedit();
        if (!word.empty() || st.selected) {
            move.prior = ic_->surroundingText();
        }
        if (st.selected && (!endpoint || editor_.composing())) {
            return move;
        }
        // handleIgnoredKey commits the preedit before forwarding the arrow.
        if (!word.empty()) {
            const auto offset = viet::utf8::byteOffset(st.text, st.cursor);
            move.text.insert(offset, word);
            move.committedEnd = offset + word.size();
        }
        move.carets.push_back(st.cursor + utf8::length(word));
    }
    move.append(sym);
    return move;
}

void UnikeyState::observeMarkedNavigation() {
    auto &move = *earlyInput_->navigation;
    if (!surroundingCurrent_ || !move.observe(editSnapshot())) {
        // Never send queued input to a new selection or document.
        commitsAllowedAt_ = 0;
        earlyInput_.reset();
        surroundingCurrent_ = false;
    } else if (move.confirmed() && !earlyInput_->keys.empty()) {
        // Retain the guard until delivery. A later report may still
        // invalidate the target before the event loop runs the timer.
        earlyInput_->timer->setNextInterval(0);
    }
}

} // namespace fcitx
