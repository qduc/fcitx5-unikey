/*
 * SPDX-FileCopyrightText: 2012-2018 CSSlayer <wengxt@gmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 */
#include "edit-plan.h"
#include <fcitx-utils/utf8.h>

namespace fcitx::editing {

CursorChange classifyCursor(const Snapshot &st, bool tolerateDelay,
                            bool activeSession, std::string_view word,
                            std::string_view preedit) {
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
        const bool shortReport = length < static_cast<size_t>(st.expectedCursor);
        // A one-character retreat looks like lag unless the full word
        // already exists at the expected position.
        if (delta == -1 && !word.empty() && !shortReport) {
            const auto end = utf8::nextNChar(st.text.begin(), st.expectedCursor);
            if (st.text.substr(0, end - st.text.begin()).ends_with(word)) {
                return CursorChange::Moved;
            }
        }
        if (tolerateDelay && (delta == -1 || shortReport)) {
            return CursorChange::Ignore;
        }
        return delta < -1 ? CursorChange::Moved : CursorChange::Anchor;
    }
    if (delta > 0) {
        const auto length = utf8::lengthValidated(preedit);
        if (length == utf8::INVALID_LENGTH || static_cast<size_t>(delta) > length) {
            return CursorChange::Moved;
        }
    }
    return CursorChange::Anchor;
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
    const auto caret = utf8::nextNChar(st.text.begin(), st.cursor);
    const auto prefix = st.text.substr(0, caret - st.text.begin());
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

    // A byte match may end inside a multibyte Vietnamese character.
    size_t bytes = 0;
    while (bytes < before.size() && bytes < after.size() &&
           before[bytes] == after[bytes]) {
        ++bytes;
    }
    while (bytes < before.size() && bytes &&
           (static_cast<unsigned char>(before[bytes]) & 0xc0) == 0x80) {
        --bytes;
    }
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

} // namespace fcitx::editing
