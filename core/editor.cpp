// SPDX-License-Identifier: GPL-2.0-or-later
#include "editor.h"
#include "utf8.h"

#include <algorithm>
#include <utility>

namespace viet {
namespace {

std::string withoutLast(std::string_view word) {
    const auto n = utf8::lengthValidated(word);
    if (!n || n == utf8::INVALID_LENGTH) {
        return {};
    }
    return std::string(word.substr(0, utf8::byteOffset(word, n - 1)));
}

// A host can replace the word without changing the caret or focus.
// A known delayed report may still describe the preceding keystroke.
bool canRestore(const Context &context, std::string_view word) {
    const auto &s = context.snapshot;
    if (s.selected) {
        return false;
    }
    // Some hosts leave the initial empty placeholder unchanged throughout typing.
    if (!s.valid || (s.text.empty() && !s.cursor)) {
        return true;
    }
    if (context.policy.delayedSurrounding && s.expectedCursor >= 0 &&
        s.cursor < static_cast<size_t>(s.expectedCursor)) {
        return true;
    }
    const auto length = utf8::lengthValidated(s.text);
    return length != utf8::INVALID_LENGTH && s.cursor <= length &&
           s.text.substr(0, utf8::byteOffset(s.text, s.cursor)).ends_with(word);
}

} // namespace

void Editor::setComposer(Composer &composer) {
    clearHistory();
    composer_ = &composer;
    resetComposition();
}

void Editor::resetComposition() {
    composer_->reset();
    text_.clear();
    keys_.clear();
}

std::string_view Editor::replay(const EditSession::Strokes &strokes) {
    resetComposition();
    for (const auto &stroke : strokes) {
        composer_->apply(stroke, text_);
        if (!stroke.rebuilt) {
            keys_.push_back(stroke.sym);
        }
    }
    return text_;
}

void Editor::rebuild(EditSession::Strokes strokes) {
    replay(strokes);
    session_.seed(std::move(strokes), keys_.size());
}

bool Editor::adoptSurrounding(std::string_view spelling, EditSession::Strokes strokes) {
    // Replaying literal input such as ca1 may produce cá. The replay then
    // describes a different source, possibly with a different deletion width.
    rebuild(std::move(strokes));
    if (spelling.empty() || text_ != spelling) {
        clearHistory();
        resetComposition();
        return false;
    }
    adoptWord();
    return true;
}

void Editor::adoptWord() {
    session_.update(text_, keys_);
}

void Editor::erasePreedit() {
    const auto target = withoutLast(text_);
    const auto length = utf8::lengthValidated(target);
    auto simulate = [&](size_t skip) {
        composer_->reset();
        std::string word;
        for (size_t i = 0; i < keys_.size(); ++i) {
            if (i != skip) {
                composer_->apply({keys_[i]}, word);
            }
        }
        return word;
    };

    // A tone digit can follow the consonant being erased (can1 → cán → cá).
    // Prefer exact visible deletion. A shorter approximation must preserve
    // a complete leading character and shrink more than the target.
    size_t best = keys_.size(), bestLength = 0, bestPrefix = 0;
    for (size_t i = keys_.size(); i-- > 0;) {
        const auto candidate = simulate(i);
        if (candidate == target) {
            best = i;
            break;
        }
        const auto n = utf8::lengthValidated(candidate);
        if (n >= length) {
            continue;
        }
        auto bytes = std::mismatch(candidate.begin(), candidate.end(),
                                   target.begin(), target.end()).first - candidate.begin();
        while (bytes && static_cast<size_t>(bytes) < candidate.size() &&
               utf8::isContinuation(candidate[bytes])) {
            --bytes;
        }
        const auto prefix = static_cast<size_t>(bytes);
        if (prefix && (n > bestLength || (n == bestLength && prefix > bestPrefix))) {
            best = i;
            bestLength = n;
            bestPrefix = prefix;
        }
    }
    if (best < keys_.size()) {
        keys_.erase(keys_.begin() + best);
        text_ = simulate(keys_.size());
    } else {
        // Multiple strokes can yield a single letter (aas → ấ).
        do {
            keys_.pop_back();
            text_ = simulate(keys_.size());
        } while (!keys_.empty() && utf8::lengthValidated(text_) > length);
    }
}

std::optional<Edit> Editor::finishRewrite(const Context &context,
                                          std::string_view source, const Edit &held,
                                          std::string_view following, bool modifier) {
    const bool confirmed = confirmsWord(context.snapshot, source);
    if (!context.immediate() || !context.requireConfirmedSource ||
        (!confirmed && !confirmsWord(context.snapshot, context.previousSource))) {
        return std::nullopt;
    }

    // Until delivery, only the source word and our new insertions are
    // editable. Keep any earlier text out of the temporary document.
    std::string target(source);
    auto apply = [&target](const Edit &edit) {
        const auto length = utf8::lengthValidated(target);
        if (edit.action != Action::Commit || length == utf8::INVALID_LENGTH ||
            edit.remove > length || utf8::lengthValidated(edit.insert) == utf8::INVALID_LENGTH) {
            return false;
        }
        target.resize(utf8::byteOffset(target, length - edit.remove));
        target += edit.insert;
        return true;
    };
    if (!apply(held) ||
        (!confirmed && !reconcileRewrite(context.snapshot, context.previousSource,
                                         source, target, modifier))) {
        return std::nullopt;
    }
    // A buffered space commits the active word. If Backspace removes that
    // boundary, restore its strokes just as a fresh surrounding report would.
    std::vector<std::pair<size_t, EditSession>> boundaries;
    for (unsigned char key : following) {
        if (key == ' ' && session_.active()) {
            boundaries.emplace_back(target.size(), session_);
        }
        const auto n = utf8::lengthValidated(target);
        const Snapshot local{target, n, n, static_cast<int>(n), true, false, true, false};
        const Event event = key == '\b' ? Event{EventType::Backspace}
                                        : Event{EventType::Text, key};
        const auto result = handle(event, {context.policy, local, true, true});
        // Never reach behind the confirmed source. Extra Backspaces at
        // its start must not cancel valid edits already made to the word.
        if (!result.consumed && key == '\b') {
            target = withoutLast(target);
            if (!boundaries.empty() && boundaries.back().first == target.size()) {
                session_ = std::move(boundaries.back().second);
                boundaries.pop_back();
            }
            continue;
        }
        bool valid = result.consumed;
        for (const auto &edit : result.edits) {
            valid = valid && apply(edit);
        }
        if (!valid) {
            clearHistory();
            resetComposition();
            return std::nullopt;
        }
    }
    if (!confirmed) {
        // The client may already display either spelling. Both have the
        // same width, but a suffix common to just one is unsafe to keep.
        return Edit{Action::Commit, utf8::lengthValidated(source), std::move(target)};
    }
    return planEdit(context.policy, context.snapshot, std::string(source), target);
}

Result Editor::handle(Event event, const Context &context) {
    Result result;
    // Finish existing preedit in its original mode. A later capability
    // upgrade must never apply old committed history over a new composition.
    const bool immediate = context.immediate() && (!composing() || session_.active());
    if (!immediate && session_.active()) {
        clearHistory();
    }
    const bool backspace = event.type == EventType::Backspace;
    const bool rawSpace = event.type == EventType::Text && event.key == ' ' && event.rawSpace;
    if (immediate && context.requireConfirmedSource && (backspace || rawSpace) &&
        session_.active() && !confirmsWord(context.snapshot, session_.word())) {
        clearHistory();
        resetComposition();
        event.rawSpace = false;
    } else if (immediate && (event.type == EventType::Restore || rawSpace) &&
               !canRestore(context, session_.word()) &&
               !(event.type == EventType::Restore && context.requireConfirmedSource &&
                 confirmsWord(context.snapshot, context.previousSource))) {
        session_.clearWord();
        resetComposition();
        event.rawSpace = false;
    }
    auto replayWord = [this](const auto &strokes) { return replay(strokes); };
    auto commit = [&](const std::string &text) {
        if (!text.empty()) {
            result.edits.push_back({Action::Commit, 0, text});
        }
    };
    auto replace = [&](const std::string &before, const std::string &after) {
        result.edits.push_back(planEdit(context.policy, context.snapshot, before, after));
    };

    switch (event.type) {
    case EventType::Reset:
        clearHistory();
        resetComposition();
        return result;
    case EventType::Flush:
        composer_->flush(text_);
        commit(text_);
        clearHistory();
        resetComposition();
        result.consumed = false;
        return result;
    case EventType::Backspace:
        if (immediate) {
            if (!session_.active() || context.snapshot.selected) {
                session_.clearWord();
                result.consumed = false;
            } else {
                const auto before = session_.word();
                const auto target = withoutLast(before);
                if (!session_.restorePrefix(target, replayWord)) {
                    session_.clearWord();
                }
                replace(before, target);
            }
            resetComposition();
        } else if (keys_.empty()) {
            commit(text_);
            resetComposition();
            result.consumed = false;
        } else {
            erasePreedit();
        }
        return result;
    case EventType::Restore:
        if (immediate) {
            if (context.snapshot.selected || !session_.restore(replayWord)) {
                result.refreshPreedit = false;
                return result;
            }
            if (composer_->restoreRaw(text_)) {
                if (!context.requireConfirmedSource ||
                    confirmsWord(context.snapshot, session_.word())) {
                    replace(session_.word(), text_);
                } else if (auto edit = reconcileRewrite(
                               context.snapshot, context.previousSource, session_.word(), text_)) {
                    result.edits.push_back(std::move(*edit));
                }
                session_.clearWord();
            }
            resetComposition();
        } else {
            result.refreshPreedit = composer_->restoreRaw(text_);
        }
        return result;
    case EventType::Text:
        break;
    }

    if (event.key < ' ' || event.key > '~') {
        return {false, false, {}};
    }
    if (immediate) {
        session_.restore(replayWord);
    }
    if (event.key == ' ' && (immediate || event.rawSpace)) {
        if (event.rawSpace) {
            composer_->restoreRaw(text_);
        }
        if (immediate) {
            if (event.rawSpace) {
                replace(session_.word(), text_);
            }
            commit(" ");
            session_.clearWord();
        } else {
            text_ += ' ';
            commit(text_);
        }
        resetComposition();
        return result;
    }

    const bool literal = composer_->literal(event.key);
    composer_->apply({event.key, literal}, text_);
    keys_.push_back(event.key);
    if (immediate) {
        replace(session_.word(), text_);
        if (result.edits.back().action == Action::Decline) {
            session_.clearWord();
            result.consumed = false;
        } else {
            session_.update(text_, keys_, literal ? static_cast<int>(keys_.size()) - 1 : -1);
        }
        resetComposition();
    } else if (!text_.empty() && static_cast<unsigned char>(text_.back()) == event.key &&
               composer_->boundary(event.key)) {
        commit(text_);
        resetComposition();
    }
    return result;
}

} // namespace viet
