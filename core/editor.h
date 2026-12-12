// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "edit-plan.h"
#include "edit-session.h"

#include <optional>

namespace viet {

// One composer per editor. A stroke is a printable key, a literal, or
// an opaque token supplied by this same composer for an existing letter.
class Composer {
public:
    virtual ~Composer() = default;
    virtual void reset() = 0;
    virtual void apply(const Stroke &stroke, std::string &text) = 0;
    virtual bool literal(Key) const { return false; }
    virtual bool boundary(Key key) const { return key == ' '; }
    virtual bool restoreRaw(std::string &) { return false; }
    virtual void flush(std::string &) {}
};

enum class EventType { Text, Backspace, Restore, Flush, Reset };

struct Event {
    EventType type;
    Key key = 0; // normalized printable ASCII for Text
    bool rawSpace = false;
};

struct Context {
    ClientPolicy policy;
    Snapshot snapshot;
    bool immediateRequested;
    // The host can defer a printable rewrite for feedback. For native
    // Backspace and raw-space gestures a stale source must pass through.
    bool requireConfirmedSource = false;

    bool immediate() const {
        return immediateRequested && snapshot.surrounding && !policy.preeditOnly;
    }
};

// Apply in order, then publish preedit() if requested. Edits describe
// requests to the host. Only a fresh observation can confirm their effect.
struct Result {
    bool consumed = true;
    bool refreshPreedit = true;
    std::vector<Edit> edits;
};

class Editor {
public:
    explicit Editor(Composer &composer) : composer_(&composer) {}
    Editor(const Editor &) = delete;
    Editor &operator=(const Editor &) = delete;

    // Finish any visible preedit first. Opaque replay tokens cannot cross engines.
    void setComposer(Composer &composer);
    Result handle(Event event, const Context &context);
    // End the active immediate session and retrieve its raw keystrokes.
    // The host must still verify the source before replacing a committed word.
    std::optional<std::string> takeRawWord();
    // Replay a short burst only after the host confirms the held edit's
    // source. The final replacement cannot delete beyond that source.
    std::optional<Edit> finishRewrite(const Context &context, std::string_view source,
                                      const Edit &held, std::string_view following);
    const std::string &preedit() const { return text_; }
    bool composing() const { return !keys_.empty() || !text_.empty(); }
    const EditSession &history() const { return session_; }

    // Hosts may rebuild a word for preedit or adopt it for immediate editing.
    void rebuild(EditSession::Strokes strokes);
    bool adoptSurrounding(std::string_view spelling, EditSession::Strokes strokes);
    void adoptWord();
    void resetComposition();
    void clearHistory() { session_ = {}; }
    void remember(bool (*wordBreak)(unsigned char)) {
        session_.remember(text_, wordBreak);
    }

private:
    std::string_view replay(const EditSession::Strokes &strokes);
    void erasePreedit();
    Composer *composer_;
    EditSession session_;
    std::string text_;
    std::vector<Key> keys_;
};

} // namespace viet
