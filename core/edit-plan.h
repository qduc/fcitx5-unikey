/*
 * SPDX-FileCopyrightText: 2012-2018 CSSlayer <wengxt@gmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 */
#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace viet {

struct ClientPolicy {
    bool preeditOnly = false;
    bool appendSuffix = false;
    bool delayedSurrounding = false;
    bool verifyRewrites = false;
    bool guardAfterReset = false;
    bool guardAfterBackspace = false;
    bool refreshAfterPause = false;
    bool dismissUrlCompletion = false;
    bool preeditNewWords = false;
};

// WaylandText covers ordinary text fields. URL bars have their own
// selection and completion protocol, independent of the input frontend.
enum class ClientRoute { Other, DirectFcitx, DirectFcitxWithoutSurrounding, IBusBridge, WaylandText };

ClientPolicy policyFor(std::string_view program, ClientRoute route = ClientRoute::Other,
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

// After a selection is replaced the original cursor is no longer an
// anchor. Resume direct input only at the end of a reported commit.
bool confirmsReplacement(const Snapshot &snapshot, std::string_view commit);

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

// A previous spelling is only evidence for appending a literal key.
// Never authorize a deletion before the client reports the new spelling.
bool canAppendLiteral(const Snapshot &snapshot, std::string_view previous,
                      std::string_view current, std::string_view target,
                      bool modifier = false);

Edit planEdit(const ClientPolicy &policy, const Snapshot &snapshot,
              const std::string &before, const std::string &after);

} // namespace viet
