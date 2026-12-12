/*
 * SPDX-FileCopyrightText: 2012-2018 CSSlayer <wengxt@gmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 */
#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace viet {

struct ClientPolicy {
    bool preeditOnly = false;
    bool appendSuffix = false;
    bool delayedSurrounding = false;
    bool refreshAfterPause = false;
    bool dismissUrlCompletion = false;
};

ClientPolicy policyFor(std::string_view program);

// Cursor, anchor and deletion counts are Unicode characters, never bytes.
// The text is borrowed only for the duration of each call.
struct Snapshot {
    std::string_view text;
    std::size_t cursor;
    std::size_t anchor;
    int expectedCursor;
    bool valid;
    bool selected;
    bool surrounding;
    bool url;
};

// Validate the source of a pending rewrite against newly observed text.
bool confirmsWord(const Snapshot &snapshot, std::string_view word);

enum class CursorChange { Ignore, Anchor, Moved };

CursorChange classifyCursor(const Snapshot &st, bool tolerateDelay,
                            bool activeSession, std::string_view word,
                            std::string_view preedit);

enum class Action { Commit, DismissCompletion, Decline };

struct Edit {
    Action action;
    std::size_t remove;
    std::string insert;
};

// Produce the same raw spelling from either side of a same-width rewrite.
std::optional<Edit> reconcileRaw(const Snapshot &snapshot, std::string_view previous,
                                 std::string_view current, std::string_view raw);

Edit planEdit(const ClientPolicy &policy, const Snapshot &snapshot,
              const std::string &before, const std::string &after);

} // namespace viet
