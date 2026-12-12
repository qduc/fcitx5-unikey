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

ClientPolicy policyFor(std::string_view program, bool directFcitx = false,
                       bool trustedLibreOffice = false);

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
                            std::string_view preedit, bool provisionalAnchor = false);

enum class Action { Commit, DismissCompletion, Decline };

struct Edit {
    Action action;
    std::size_t remove;
    std::string insert;
};

// One instance per focused field. Inspect the next press only, so delayed
// reports from an earlier edit cannot disable rewriting in another word.
class ClientFeedback {
public:
    void sent(const Snapshot &snapshot, std::string_view before, const Edit &edit);
    bool observe(const Snapshot &snapshot);
    bool preeditOnly() const { return ignoredDelete_; }
    void reset() { *this = {}; }

private:
    std::string appended_;
    std::size_t cursor_ = 0;
    bool ignoredDelete_ = false;
};

// Require one suffix edit that produces the target from either side of
// a verified same-width replacement. Require a recognized composer modifier.
std::optional<Edit> reconcileRewrite(const Snapshot &snapshot, std::string_view previous,
                                     std::string_view current, std::string_view target,
                                     bool modifier = false);

Edit planEdit(const ClientPolicy &policy, const Snapshot &snapshot,
              const std::string &before, const std::string &after);

} // namespace viet
