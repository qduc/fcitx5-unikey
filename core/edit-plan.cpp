/*
 * SPDX-FileCopyrightText: 2012-2018 CSSlayer <wengxt@gmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 */
#include "edit-plan.h"
#include "utf8.h"

namespace viet {

bool confirmsWord(const Snapshot &st, std::string_view word) {
    if (!st.valid || !st.surrounding || st.selected || st.cursor != st.anchor ||
        st.expectedCursor < 0 || st.cursor != static_cast<size_t>(st.expectedCursor) ||
        word.empty()) {
        return false;
    }
    const auto n = utf8::lengthValidated(st.text);
    return n != utf8::INVALID_LENGTH && st.cursor <= n &&
           st.text.substr(0, utf8::byteOffset(st.text, st.cursor)).ends_with(word);
}

bool confirmsReplacement(const Snapshot &st, std::string_view commit) {
    if (commit.empty() || !st.valid || !st.surrounding || st.selected || st.cursor != st.anchor) {
        return false;
    }
    const auto size = utf8::lengthValidated(st.text);
    const auto count = utf8::lengthValidated(commit);
    if (size == utf8::INVALID_LENGTH || count > st.cursor || st.cursor > size) {
        return false;
    }
    const auto start = utf8::byteOffset(st.text, st.cursor - count);
    const auto end = utf8::byteOffset(st.text, st.cursor);
    return utf8::sameTextWithNormalizedSpaces(st.text.substr(start, end - start), commit);
}

CursorChange classifyCursor(const Snapshot &st, bool tolerateDelay,
                            bool activeSession, std::string_view word,
                            std::string_view preedit, bool provisionalAnchor) {
    if (!st.valid || st.selected) {
        return CursorChange::Ignore;
    }
    if (st.text.empty() && !st.cursor) {
        // Empty reports can be placeholders during ongoing edits.
        return tolerateDelay && st.expectedCursor < 0 && !activeSession
                   ? CursorChange::Anchor
                   : CursorChange::Ignore;
    }
    if (st.expectedCursor < 0) {
        return CursorChange::Anchor;
    }

    const int delta = static_cast<int>(st.cursor) - st.expectedCursor;
    if (delta < 0) {
        const auto length = utf8::lengthValidated(st.text);
        if (length == utf8::INVALID_LENGTH) {
            return CursorChange::Ignore;
        }
        const bool shortReport = length < static_cast<std::size_t>(st.expectedCursor);
        // A committed space can still be in flight at the next key.
        // Anchoring to the old end would make the next two-character
        // update look like a user move and discard the new word.
        if (delta == -1 && st.cursor == length && !activeSession && preedit.empty()) {
            return CursorChange::Ignore;
        }
        // Replacing a long field may leave the old offset as the first
        // anchor. A shorter document ending in our complete active word
        // supplies a new anchor. After synchronization, even a matching
        // suffix can belong to an earlier word (e.g. "ca" before "cà a").
        if (provisionalAnchor && tolerateDelay && shortReport && delta < -1 && activeSession &&
            !word.empty() && st.cursor == length && st.text.ends_with(word)) {
            return CursorChange::Anchor;
        }
        // Right-hand text can make an old report long enough to contain
        // the expected position. Distinguish a caret inside the complete
        // word from a report that only contains its first few characters.
        if (!word.empty() && !shortReport) {
            const auto end = utf8::byteOffset(st.text, st.expectedCursor);
            if (st.text.substr(0, end).ends_with(word)) {
                return CursorChange::Moved;
            }
            if (tolerateDelay && activeSession && delta < -1) {
                const auto missing = static_cast<size_t>(-delta);
                const auto n = utf8::lengthValidated(word);
                if (n != utf8::INVALID_LENGTH && missing <= n &&
                    st.text.substr(0, utf8::byteOffset(st.text, st.cursor))
                        .ends_with(word.substr(0, utf8::byteOffset(word, n - missing)))) {
                    return CursorChange::Ignore;
                }
            }
        }
        if (tolerateDelay && (delta == -1 || shortReport)) {
            return CursorChange::Ignore;
        }
        return delta < -1 ? CursorChange::Moved : CursorChange::Anchor;
    }
    if (delta > 0) {
        const auto length = utf8::lengthValidated(preedit);
        if (length == utf8::INVALID_LENGTH || static_cast<std::size_t>(delta) > length) {
            return CursorChange::Moved;
        }
    }
    return CursorChange::Anchor;
}

// A byte match may end inside a multibyte Vietnamese character.
static size_t commonPrefixBytes(std::string_view before, std::string_view after) {
    size_t bytes = 0;
    while (bytes < before.size() && bytes < after.size() &&
           before[bytes] == after[bytes]) {
        ++bytes;
    }
    while (bytes < before.size() && bytes && utf8::isContinuation(before[bytes])) {
        --bytes;
    }
    return bytes;
}

bool canAppendLiteral(const Snapshot &snapshot, std::string_view previous,
                      std::string_view current, std::string_view target,
                      bool modifier) {
    const auto n = utf8::lengthValidated(previous);
    const auto targetLength = utf8::lengthValidated(target);
    if (!confirmsWord(snapshot, previous) || n != utf8::lengthValidated(current) ||
        current == previous || targetLength == utf8::INVALID_LENGTH) {
        return false;
    }
    const auto bytes = commonPrefixBytes(previous, current);
    const bool raw = target.starts_with(previous) && target.size() > previous.size();
    const bool retone = modifier && targetLength == n &&
                        target.starts_with(previous.substr(0, bytes));
    return raw || retone;
}

Edit planEdit(const ClientPolicy &policy, const Snapshot &st,
              const std::string &before, const std::string &after) {
    const bool writable = st.surrounding && !policy.preeditOnly;
    if (before.empty() || ((policy.appendSuffix || !writable || st.selected) &&
                           after.starts_with(before))) {
        return {Action::Commit, 0, after.substr(before.size())};
    }

    const auto count = utf8::lengthValidated(before);
    if (!writable || count == utf8::INVALID_LENGTH) {
        return {Action::Decline, 0, {}};
    }
    if (!st.selected && (!policy.delayedSurrounding || after.empty())) {
        return {Action::Commit, count, after};
    }

    const auto length = st.valid ? utf8::lengthValidated(st.text)
                                 : utf8::INVALID_LENGTH;
    if (length == utf8::INVALID_LENGTH || st.cursor > length) {
        return st.selected ? Edit{Action::Decline, 0, {}}
                           : Edit{Action::Commit, count, after};
    }
    const auto caret = utf8::byteOffset(st.text, st.cursor);
    const auto prefix = st.text.substr(0, caret);
    if (st.selected) {
        // Only a forward completion directly following our typed prefix
        // may be rewritten. Ordinary selections belong to the user.
        if (st.cursor >= st.anchor || st.anchor > length ||
            !prefix.ends_with(before)) {
            return {Action::Decline, 0, {}};
        }
        if (!policy.dismissUrlCompletion || !st.url || st.anchor != length) {
            return {Action::Commit, count, after};
        }
    }

    const auto bytes = commonPrefixBytes(before, after);
    const auto common = std::string_view(before).substr(0, bytes);
    const auto remove = count - utf8::lengthValidated(common);
    if (st.selected) {
        return {Action::DismissCompletion, remove, after.substr(bytes)};
    }

    // A delayed report can contain an intermediate form (vie for viêt).
    const bool delayed = !st.text.empty() &&
                         st.expectedCursor > static_cast<int>(st.cursor);
    if (!common.empty() && remove &&
        (delayed || prefix.ends_with(before) || prefix.ends_with(common))) {
        return {Action::Commit, remove, after.substr(bytes)};
    }
    return {Action::Commit, count, after};
}

} // namespace viet
