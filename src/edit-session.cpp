// SPDX-License-Identifier: GPL-2.0-or-later
#include "edit-session.h"
#include <fcitx-utils/utf8.h>
#include <algorithm>
#include <utility>

namespace fcitx::editing {

void EditSession::clearWord() {
    word_.clear();
    strokes_.clear();
    history_.clear();
    seed_.clear();
    seedKeyCount_ = 0;
}

void EditSession::seed(Strokes strokes, size_t keyCount) {
    seed_ = std::move(strokes);
    seedKeyCount_ = keyCount;
}

void EditSession::record() {
    if (word_.empty() || strokes_.empty()) {
        return;
    }
    if (!history_.empty() && history_.back().text == word_) {
        history_.back().strokes = strokes_;
    } else {
        history_.push_back({word_, strokes_});
    }
}

void EditSession::update(const std::string &text, const std::vector<KeySym> &keys,
                         int passThroughIndex) {
    if (text.empty() || utf8::lengthValidated(text) == utf8::INVALID_LENGTH) {
        clearWord();
        return;
    }

    word_ = text;
    Strokes next;
    size_t first = 0;
    if (!seed_.empty() && keys.size() >= seedKeyCount_) {
        next = seed_;
        first = seedKeyCount_;
    } else {
        // Rebuilt characters have no entry in the physical key sequence.
        bool matches = true;
        for (const auto &stroke : strokes_) {
            if (stroke.rebuilt) {
                continue;
            }
            if (first == keys.size() || keys[first] != stroke.sym) {
                first = 0;
                matches = false;
                break;
            }
            ++first;
        }
        if (matches) {
            next = strokes_;
        }
    }
    const bool extending = !next.empty();
    for (size_t i = first; i < keys.size(); ++i) {
        const bool literal = static_cast<int>(i) == passThroughIndex ||
            (!extending && i < strokes_.size() && !strokes_[i].rebuilt &&
             strokes_[i].sym == keys[i] && strokes_[i].passThrough);
        next.push_back({keys[i], literal});
    }
    strokes_ = std::move(next);
    record();
}

void EditSession::acceptReplay(const Strokes &strokes) {
    strokes_ = strokes;
    seed(strokes_, std::count_if(strokes_.begin(), strokes_.end(),
                                 [](const Stroke &s) { return !s.rebuilt; }));
}

bool EditSession::restore(const Replay &replay) {
    if (!active()) {
        return false;
    }
    replay(strokes_);
    acceptReplay(strokes_);
    return true;
}

bool EditSession::restorePrefix(const std::string &target, const Replay &replay) {
    for (size_t i = history_.size(); i > 0; --i) {
        const auto &entry = history_[i - 1];
        if (entry.text != target) {
            continue;
        }
        if (replay(entry.strokes) == target) {
            acceptReplay(entry.strokes);
            history_.resize(i);
            word_ = target;
            return true;
        }
        break;
    }

    // A tone can change an earlier vowel. The visible prefix may never
    // have occurred while typing. Accept only an exact replay.
    for (size_t i = strokes_.size(); i > 0; --i) {
        auto candidate = strokes_;
        candidate.erase(candidate.begin() + (i - 1));
        if (replay(candidate) == target) {
            acceptReplay(candidate);
            word_ = target;
            record();
            return true;
        }
    }
    return false;
}

void EditSession::remember(std::string text, bool (*wordBreak)(unsigned char)) {
    const auto separator = [wordBreak](unsigned char c) {
        return c < 0x80 && wordBreak(c);
    };
    while (!text.empty() && separator(text.back())) {
        text.pop_back();
    }
    const auto length = utf8::lengthValidated(text);
    if (length == utf8::INVALID_LENGTH ||
        std::any_of(text.begin(), text.end(), separator)) {
        fallback_.clear();
        fallbackLength_ = 0;
        return;
    }
    fallback_ = std::move(text);
    fallbackLength_ = length;
}

} // namespace fcitx::editing
