// SPDX-License-Identifier: GPL-2.0-or-later
#include "composition.h"
#include "utf8.h"
#include "vni.h"

#include <ibus.h>

#include <algorithm>
#include <deque>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

constexpr char componentName[] = "org.freedesktop.IBus.Fcitx5Unikey";
constexpr char telexName[] = "fcitx5-unikey-telex";
constexpr char vniName[] = "fcitx5-unikey-vni";
constexpr char independentName[] = "viet-vni";
constexpr char telexImmediateName[] = "fcitx5-unikey-telex-immediate";
constexpr char vniImmediateName[] = "fcitx5-unikey-vni-immediate";
constexpr char independentImmediateName[] = "viet-vni-immediate";
constexpr auto feedbackWaitMs = 60;
constexpr auto maxDeferredKeys = 512;
constexpr viet::Context preeditOnly{
    {true}, {{}, 0, 0, -1, false, false, false, false}, false};

bool isImmediateEngine(std::string_view name) {
    return name == telexImmediateName || name == vniImmediateName || name == independentImmediateName;
}

enum class Offsets { Unidentified, Characters, Utf16 };
enum class HorizontalMove { None, Left, Right };

std::optional<guint> fromUtf16(const char *text, guint position) {
    guint characters = 0;
    for (; position && *text; ++characters, text = g_utf8_next_char(text)) {
        const auto width = g_utf8_get_char(text) > 0xffff ? 2u : 1u;
        if (position < width) {
            return std::nullopt;
        }
        position -= width;
    }
    return position ? std::nullopt : std::optional{characters};
}

void trace(const char *status) {
    if (g_strcmp0(g_getenv("UNIKEY_IBUS_TRACE"), "1") == 0) {
        g_printerr("unikey-ibus %s\n", status);
    }
}

bool selectionGesture(guint keyval, guint state) {
    if ((state & IBUS_CONTROL_MASK) && (keyval == IBUS_KEY_a || keyval == IBUS_KEY_A)) {
        return true;
    }
    return (state & IBUS_SHIFT_MASK) &&
           ((keyval >= IBUS_KEY_Home && keyval <= IBUS_KEY_End) ||
            (keyval >= IBUS_KEY_KP_Home && keyval <= IBUS_KEY_KP_End));
}

struct SurroundingText {
    std::string text;
    std::size_t cursor;
    std::size_t anchor;

    bool operator==(const SurroundingText &) const = default;
    bool selected() const { return cursor != anchor; }
    bool samePositions(const SurroundingText &other) const {
        return cursor == other.cursor && anchor == other.anchor;
    }
    // A GTK preedit may contain an earlier spelling or just part of a
    // word. Its start and the text on both sides of the edit stay fixed.
    bool couldBePreedit(const SurroundingText &report) const {
        const auto start = std::min(cursor, anchor);
        if (report.selected() || report.cursor < start) {
            return false;
        }
        const auto prefix = [start](std::string_view value) {
            return value.substr(0, viet::utf8::byteOffset(value, start));
        };
        const auto suffix = [](const SurroundingText &value) {
            const auto end = std::max(value.cursor, value.anchor);
            return std::string_view(value.text).substr(viet::utf8::byteOffset(value.text, end));
        };
        return viet::utf8::sameTextWithNormalizedSpaces(prefix(text), prefix(report.text)) &&
               viet::utf8::sameTextWithNormalizedSpaces(suffix(*this), suffix(report));
    }
    viet::Snapshot snapshot() const {
        return {text, cursor, anchor, static_cast<int>(cursor), true, selected(), true, false};
    }
};

struct ExpectedChange {
    SurroundingText applied;
    std::optional<SurroundingText> ignoredDeletion;
    std::optional<SurroundingText> intermediate;
    bool preeditCommit;

    bool matchesAppliedText(const SurroundingText &report) const {
        // Firefox contenteditable can substitute nonbreaking spaces in a
        // preedit commit. Surrounding edits still use the reported bytes.
        return applied.text == report.text ||
               (preeditCommit && viet::utf8::sameTextWithNormalizedSpaces(applied.text, report.text));
    }

    bool matches(const SurroundingText &report) const {
        return (applied.samePositions(report) && matchesAppliedText(report)) ||
               ignoredDeletion == report || intermediate == report;
    }
};

SurroundingText afterEdit(const SurroundingText &source, std::size_t remove,
                          std::string_view insert, std::size_t insertLength) {
    const auto start = source.selected() ? std::min(source.cursor, source.anchor)
                                        : source.cursor - remove;
    const auto end = std::max(source.cursor, source.anchor);
    const auto startByte = viet::utf8::byteOffset(source.text, start);
    const auto endByte = viet::utf8::byteOffset(source.text, end);
    SurroundingText result = source;
    result.text.replace(startByte, endByte - startByte, insert);
    result.cursor = result.anchor = start + insertLength;
    return result;
}

class Session;
Session &session(IBusEngine *engine);

class Session {
public:
    explicit Session(std::string_view engineName)
        : independent_(engineName == independentName || engineName == independentImmediateName),
          telex_(engineName == telexName || engineName == telexImmediateName),
          immediateRequested_(isImmediateEngine(engineName)),
          composer_(makeComposer()), editor_(*composer_) {}
    ~Session() { cancelFeedbackTimeout(); }

    bool dispatch(IBusEngine *engine, viet::Event event, guint state = 0,
                  HorizontalMove move = HorizontalMove::None) {
        // Backspace can undo a plain space still waiting behind an
        // immediate edit. Interrupting the wait would send the preceding
        // tone key through preedit as a new, literal word.
        if (event.type == viet::EventType::Backspace && pending_ &&
            !pending_->preeditCommit && !deferred_.empty()) {
            const auto &last = deferred_.back().event;
            if (last.type == viet::EventType::Text && last.key == ' ' && !last.rawSpace) {
                deferred_.pop_back();
                if (deferred_.empty()) {
                    cancelFeedbackTimeout();
                }
                return true;
            }
        }
        // A modifier can still be queued behind the last visible consonant.
        // Apply that modifier first so Backspace erases the visible letter.
        // With no queued word, the client owns native Backspace as usual.
        const bool queuedWord = !deferred_.empty() &&
            (deferred_.back().event.type == viet::EventType::Backspace ||
             (deferred_.back().event.type == viet::EventType::Text &&
              !composer_->boundary(deferred_.back().event.key)));
        const bool canDefer = event.type == viet::EventType::Text ||
                              event.type == viet::EventType::Restore ||
                              (event.type == viet::EventType::Backspace && queuedWord);
        if (!canDefer) {
            horizontalMove_ = HorizontalMove::None;
        }
        if (deferred_.empty() && beginIndependentPreedit(event)) {
            return apply(engine, event, state);
        }
        if (event.type == viet::EventType::Text && !observed_ && !waitingForInitial_ &&
            !replacementCommit_ &&
            !editor_.composing() && !afterPreeditBoundary_ && canObserve(engine) &&
            (!preeditWordStarts_ || reeditKey(event.key))) {
            // Some clients only sample the current widget on request after
            // a field changes or an IM reset. Let the first key wait for it.
            waitingForInitial_ = true;
            requestSurrounding(engine);
        }
        if (pending_ || waitingForInitial_) {
            // A text key can overtake its predecessor's feedback. Wait for
            // evidence briefly; the timer only chooses when to use preedit.
            if (canDefer && deferred_.size() < maxDeferredKeys) {
                deferred_.push_back({event, state});
                if (!feedbackTimeout_) {
                    feedbackTimeout_ = g_timeout_add(feedbackWaitMs, [](gpointer data) -> gboolean {
                        auto *engine = IBUS_ENGINE(data);
                        auto &self = session(engine);
                        self.feedbackTimeout_ = 0;
                        if (std::exchange(self.waitingForInitial_, false)) {
                            trace("fallback=no-initial-feedback");
                        } else {
                            self.usePreedit("fallback=missing-feedback");
                        }
                        self.drainDeferred(engine);
                        return G_SOURCE_REMOVE;
                    }, engine);
                }
                return true;
            }
            if (std::exchange(waitingForInitial_, false)) {
                trace("fallback=initial-wait-interrupted");
            } else {
                usePreedit(deferred_.size() == maxDeferredKeys ? "fallback=too-many-held-keys"
                                                              : "fallback=unconfirmed-before-passthrough");
            }
            drainDeferred(engine);
        }
        return apply(engine, event, state, move);
    }

    void drainDeferred(IBusEngine *engine) {
        const auto queued = deferred_.size();
        while (!waitingForInitial_ && !deferred_.empty()) {
            if (pending_ && !beginIndependentPreedit(deferred_.front().event)) {
                break;
            }
            if (applyDeferredWord(engine)) {
                continue;
            }
            const auto input = deferred_.front();
            deferred_.pop_front();
            apply(engine, input.event, input.state);
        }
        if (deferred_.empty()) {
            cancelFeedbackTimeout();
        } else if (deferred_.size() < queued && feedbackTimeout_) {
            // Acknowledging an edit lets us issue the next one. Give this
            // edit its own feedback interval. More keys and repeated stale
            // reports must never keep an unacknowledged edit alive.
            auto *timer = g_main_context_find_source_by_id(nullptr, feedbackTimeout_);
            g_source_set_ready_time(timer, g_get_monotonic_time() + feedbackWaitMs * G_TIME_SPAN_MILLISECOND);
        }
    }

    bool apply(IBusEngine *engine, viet::Event event, guint state,
               HorizontalMove move = HorizontalMove::None) {
        if (event.type == viet::EventType::Text) {
            if (auto *unikey = dynamic_cast<fcitx::UnikeyComposer *>(composer_.get())) {
                unikey->setCapsState(state & IBUS_SHIFT_MASK, state & IBUS_LOCK_MASK);
            }
        }
        const bool canUseSurrounding = observed_ && !editor_.composing() &&
                                       event.type != viet::EventType::Flush;
        if (canUseSurrounding && !afterPreeditBoundary_ &&
            event.type == viet::EventType::Text && reeditKey(event.key) &&
            !editor_.history().active()) {
            rebuildWord();
        }
        const bool immediate = canUseSurrounding &&
                               (!preeditWordStarts_ || editor_.history().active());
        if (immediateRequested_ || event.type == viet::EventType::Text) {
            trace(immediate ? "mode=immediate" : "mode=preedit");
        }
        std::string before;
        if (immediate) {
            before = editor_.history().word();
        } else if (preeditWordStarts_ && observed_) {
            before = editor_.preedit();
        }
        auto result = editor_.handle(event, immediate
            ? viet::Context{{.appendSuffix = true, .delayedSurrounding = true},
                            observed_->snapshot(), true, true}
            : preeditOnly);
        const bool appliedImmediate = immediate && deliverTrackedEdits(engine, before, result.edits);
        if (immediate && !appliedImmediate) {
            usePreedit("fallback=unconfirmed-source");
            result = editor_.handle(event, preeditOnly);
        } else if (immediate && event.type == viet::EventType::Text &&
                   composer_->boundary(event.key)) {
            editor_.clearHistory();
        }
        // A boundary can be committed without an observed caret.
        // A delayed report of an earlier word must never turn
        // the next x (as in "xin") into a Telex tone key for that word.
        afterPreeditBoundary_ = preeditWordStarts_ && !appliedImmediate && result.consumed &&
                                event.type == viet::EventType::Text && composer_->boundary(event.key);
        if (!appliedImmediate && !result.edits.empty()) {
            if (replacementCommit_) {
                // A native arrow can immediately move away from a flushed
                // preedit. Its pre-arrow caret cannot authorize a rewrite.
                *replacementCommit_ = result.consumed ? result.edits.back().insert : std::string{};
            }
            // A standalone boundary after punctuation has no live preedit.
            // Firefox resets its IM after a bare commit and that reset can
            // cancel the beginning of the following word. Deliver this
            // character through the same composition path as other words.
            if (preeditWordStarts_ && !visible_ && event.type == viet::EventType::Text &&
                result.edits.size() == 1 && result.edits.front().insert.size() == 1 &&
                static_cast<unsigned char>(result.edits.front().insert.front()) == event.key) {
                visible_ = true;
                ibus_engine_update_preedit_text_with_mode(
                    engine, ibus_text_new_from_string(result.edits.front().insert.c_str()),
                    1, true, IBUS_ENGINE_PREEDIT_CLEAR);
            }
            // A consumed preedit commit also changes the widget. Do not
            // let the next modifier re-edit text at the old caret.
            const bool trackCommit = preeditWordStarts_ && observed_ && result.consumed;
            if (trackCommit && deliverTrackedEdits(engine, before, result.edits, true)) {
                trace("delivery=preedit-commit");
            } else {
                if (trackCommit) {
                    clearSurrounding(true);
                }
                for (const auto &edit : result.edits) {
                    if (edit.action == viet::Action::Commit && !edit.remove) {
                        if (preeditWordStarts_ && observed_ && !result.consumed) {
                            // A native arrow follows this commit. A report of
                            // either the original document or the just-flushed
                            // preedit still describes the pre-arrow caret.
                            previous_ = std::move(observed_);
                            observed_ = afterEdit(*previous_, 0, edit.insert,
                                                  viet::utf8::lengthValidated(edit.insert));
                        }
                        trace("delivery=preedit-commit");
                        ibus_engine_commit_text(engine, ibus_text_new_from_string(edit.insert.c_str()));
                    }
                }
            }
        }
        if (result.refreshPreedit && (visible_ || !editor_.preedit().empty())) {
            const auto &text = editor_.preedit();
            visible_ = !text.empty();
            trace(visible_ ? "delivery=preedit-show" : "delivery=preedit-clear");
            ibus_engine_update_preedit_text_with_mode(
                engine, ibus_text_new_from_string(text.c_str()),
                static_cast<guint>(g_utf8_strlen(text.c_str(), -1)), visible_,
                IBUS_ENGINE_PREEDIT_CLEAR);
        }
        if (!result.consumed && observed_) {
            // Passthrough may move the caret or edit the field. Wait for the
            // application to report a different state before using it again.
            beforePassthrough_ = std::exchange(observed_, std::nullopt);
            horizontalMove_ = move;
        }
        return result.consumed;
    }

    void reset(IBusEngine *engine, bool rejectLateFeedback = false) {
        trace("lifecycle=reset");
        replacementCommit_.reset();
        lastShift_ = 0;
        // GTK can send Reset between two native key deliveries. Keep
        // only the one-key routing hint through that signal. Focus and
        // content-type changes still discard it.
        nativeBackspace_ = rejectLateFeedback && nativeBackspace_;
        discardDeferred();
        clearSurrounding(rejectLateFeedback && canObserve(engine));
        dispatch(engine, {viet::EventType::Reset});
    }

    void focusIn(IBusEngine *engine, const char *client = nullptr) {
        offsets_ = client && *client ? Offsets::Characters : Offsets::Unidentified;
        // Firefox resets its GTK input context on direct commits, before
        // acknowledging the new text. Start fresh words in preedit so their
        // keys stay together, and use observed text for explicit re-edits.
        preeditWordStarts_ = client && viet::policyFor(client).preeditNewWords;
        afterPreeditBoundary_ = false;
        if (immediateRequested_ && preeditWordStarts_) {
            trace("policy=preedit-retone");
        }
        if (g_strcmp0(client, "QIBusInputContext") == 0) {
            offsets_ = Offsets::Utf16;
            trace("coordinates=utf16");
        }
        focused_ = true;
        trace("focus=in");
        requestSurrounding(engine);
    }

    void focusOut(IBusEngine *engine) {
        trace("focus=out");
        focused_ = false;
        preeditForFocus_ = false;
        selectionGesture_ = false;
        reset(engine);
    }

    void requestSurrounding(IBusEngine *engine) const {
        if (immediateRequested_ && !surroundingBlocked_) {
            ibus_engine_get_surrounding_text(engine, nullptr, nullptr, nullptr);
        }
    }

    void setCapabilities(IBusEngine *engine, guint capabilities) {
        if (immediateRequested_) {
            trace(capabilities & IBUS_CAP_SURROUNDING_TEXT ? "capability=surrounding" : "capability=preedit");
        }
        if (!(capabilities & IBUS_CAP_SURROUNDING_TEXT)) {
            clearSurrounding();
            editor_.clearHistory();
            drainDeferred(engine);
        }
    }

    void setContentType(IBusEngine *engine, guint purpose, guint hints) {
        const bool addressField = purpose == IBUS_INPUT_PURPOSE_URL || purpose == IBUS_INPUT_PURPOSE_EMAIL;
        bool terminal = false;
#if IBUS_CHECK_VERSION(1, 5, 24)
        terminal = purpose == IBUS_INPUT_PURPOSE_TERMINAL;
#endif
        bool hidden = purpose == IBUS_INPUT_PURPOSE_PASSWORD || purpose == IBUS_INPUT_PURPOSE_PIN;
        bool sensitive = false;
#if IBUS_CHECK_VERSION(1, 5, 34)
        hidden |= (hints & IBUS_INPUT_HINT_HIDDEN_TEXT) != 0;
#endif
#if IBUS_CHECK_VERSION(1, 5, 26)
        sensitive = (hints & IBUS_INPUT_HINT_PRIVATE) != 0;
#else
        (void)hints;
#endif
        const bool blockSurrounding = hidden || sensitive || terminal;
        const bool surroundingEnabled = surroundingBlocked_ && !blockSurrounding;
        const bool changed = hidden != privateInput_ || blockSurrounding != surroundingBlocked_ ||
                             terminal != terminalInput_ ||
                             (immediateRequested_ && telex_ && addressField != addressField_);
        privateInput_ = hidden;
        surroundingBlocked_ = blockSurrounding;
        terminalInput_ = terminal;
        addressField_ = addressField;
        if (changed) {
            selectionGesture_ = false;
            reset(engine);
        }
        if (surroundingEnabled && focused_) {
            requestSurrounding(engine);
        }
    }

    void observe(IBusEngine *engine, IBusText *text, guint cursor, guint anchor) {
        if (!canObserve(engine)) {
            if (immediateRequested_) {
                trace("surrounding=unavailable");
            }
            return;
        }
        const auto *bytes = text ? ibus_text_get_text(text) : nullptr;
        const auto length = bytes ? viet::utf8::lengthValidated(bytes) : viet::utf8::INVALID_LENGTH;
        if (length > G_MAXINT || !normalizePositions(bytes, cursor, anchor) ||
            cursor > length || anchor > length) {
            usePreedit("fallback=invalid-feedback");
            return;
        }
        SurroundingText incoming{bytes, cursor, anchor};
        if (replacementCommit_) {
            if (editor_.composing() ||
                !viet::confirmsReplacement(incoming.snapshot(), *replacementCommit_)) {
                return;
            }
            replacementCommit_.reset();
        }
        if (preeditWordStarts_ && editor_.composing()) {
            // This may include only part of the visible preedit. It is
            // not a source for committed-word editing.
            return;
        }
        const bool repeatsPrevious = previous_ == incoming && observed_ != incoming &&
                                     !confirmsHorizontalMove(incoming);
        if (pending_) {
            if (pending_->ignoredDeletion == incoming) {
                usePreedit("fallback=client-ignored-deletion");
                return;
            }
            const bool appliedText = pending_->matchesAppliedText(incoming);
            if (!appliedText || !pending_->applied.samePositions(incoming)) {
                if (!appliedText && (observed_ == incoming || previous_ == incoming ||
                                     pending_->intermediate == incoming ||
                                     (retiredChange_ && retiredChange_->matches(incoming)))) {
                    // The client can report the old text or the state between
                    // DeleteSurroundingText and CommitText. Wait for both effects.
                    return;
                }
                // An unexpected document can be a replacement widget in the
                // same input context, even when the caret didn't move. Never
                // drain the previous field's keys into it on a later shortcut.
                discardDeferred();
                retiredChange_ = std::move(pending_);
                editor_.clearHistory();
                lastShift_ = 0;
                trace("delivery=cancelled-on-caret-change");
            }
            previous_ = std::move(observed_);
            pending_.reset();
        } else if (retiredChange_ && retiredChange_->matches(incoming)) {
            // This may be a late acknowledgment, or the user may have
            // returned to that position. Neither confirms the current caret.
            if (observed_ && observed_ != incoming) {
                beforePassthrough_ = std::exchange(observed_, std::nullopt);
                horizontalMove_ = HorizontalMove::None;
                editor_.clearHistory();
                lastShift_ = 0;
            }
            return;
        } else if (beforePassthrough_ &&
                   (beforePassthrough_ == incoming || repeatsPrevious)) {
            // Native Backspace can legitimately undo the last insertion.
            // This also looks like stale feedback, so wait for different text.
            return;
        } else if (repeatsPrevious ||
                   (observed_ && editor_.history().active() && observed_->text != incoming.text)) {
            // An unsolicited replacement at the same position could be an
            // earlier report. Either way, the active history is invalid.
            usePreedit("fallback=reordered-or-unexpected-feedback");
            return;
        } else if (observed_ != incoming) {
            // Firefox can send earlier fragments even after acknowledging
            // the committed word. A move within the committed document or
            // a different field can still supply a fresh caret.
            if (afterPreeditBoundary_ && observed_) {
                if (observed_->text != incoming.text && previous_ &&
                    previous_->couldBePreedit(incoming)) {
                    return;
                }
                afterPreeditBoundary_ = false;
            }
            editor_.clearHistory();
            lastShift_ = 0;
        }
        beforePassthrough_.reset();
        horizontalMove_ = HorizontalMove::None;
        observed_ = std::move(incoming);
        waitingForInitial_ = false;
        trace("surrounding=observed");
    }

    bool key(IBusEngine *engine, guint keyval, guint state) {
        if (privateInput_ || (state & (IBUS_RELEASE_MASK | IBUS_FORWARD_MASK))) {
            return false;
        }
        const bool afterNativeBackspace = std::exchange(nativeBackspace_, false);
        constexpr guint shortcutMask = IBUS_CONTROL_MASK | IBUS_MOD1_MASK |
                                       IBUS_MOD4_MASK | IBUS_SUPER_MASK |
                                       IBUS_HYPER_MASK | IBUS_META_MASK;
        if (!(state & shortcutMask) &&
            (keyval == IBUS_KEY_Shift_L || keyval == IBUS_KEY_Shift_R)) {
            const bool composing = editor_.composing() || editor_.history().active();
            if (composing && lastShift_) {
                lastShift_ = 0;
                return dispatch(engine, {viet::EventType::Restore});
            }
            lastShift_ = composing ? keyval : 0;
            return false;
        }

        lastShift_ = 0;
        if (keyval == IBUS_KEY_Escape && !(state & shortcutMask) &&
            (editor_.composing() || !deferred_.empty())) {
            selectionGesture_ = false;
            reset(engine);
            return true;
        }
        if (state & shortcutMask) {
            selectionGesture_ = immediateRequested_ && selectionGesture(keyval, state);
            return dispatch(engine, {viet::EventType::Flush});
        }
        if (keyval >= IBUS_KEY_Shift_L && keyval <= IBUS_KEY_Hyper_R) {
            return false;
        }
        if (keyval == IBUS_KEY_BackSpace) {
            selectionGesture_ = false;
            const bool handled = dispatch(engine, {viet::EventType::Backspace});
            nativeBackspace_ = !handled;
            return handled;
        }
        if (keyval >= IBUS_KEY_KP_0 && keyval <= IBUS_KEY_KP_9) {
            keyval = IBUS_KEY_0 + keyval - IBUS_KEY_KP_0;
        } else if (keyval == IBUS_KEY_KP_Space) {
            keyval = IBUS_KEY_space;
        }
        if (keyval >= IBUS_KEY_space && keyval <= IBUS_KEY_asciitilde) {
            if (std::exchange(selectionGesture_, false)) {
                // Keep the first letter with the rest of its composition.
                // A native key can trigger an IM reset while the next
                // tone or shape key is already being processed.
                // Firefox can process a later IM commit before delivering
                // an unhandled digit. Start its literal replacement in
                // preedit so the following boundary stays in typing order.
                if ((!reeditKey(keyval) || preeditWordStarts_ ||
                     fcitx::UnikeyComposer::isTelexToneInitial(keyval)) &&
                    !composer_->boundary(keyval)) {
                    clearSurrounding(true);
                    replacementCommit_.emplace();
                    return apply(engine, {viet::EventType::Text,
                                          static_cast<viet::Key>(keyval)}, state);
                }
                // A client may report an empty selection even after Select
                // All. Let the widget perform the first literal replacement.
                return dispatch(engine, {viet::EventType::Flush});
            }
            // Asynchronous GTK clients can requeue unhandled keys after
            // processing a later commit. Keep a plain space in the same
            // native event stream as the preceding Backspace.
            if (afterNativeBackspace && keyval == IBUS_KEY_space && !(state & IBUS_SHIFT_MASK) &&
                !editor_.composing() && !editor_.history().active() && deferred_.empty()) {
                return dispatch(engine, {viet::EventType::Flush});
            }
            return dispatch(engine, {viet::EventType::Text,
                                     static_cast<viet::Key>(keyval),
                                     (state & IBUS_SHIFT_MASK) != 0}, state);
        }
        selectionGesture_ = immediateRequested_ && selectionGesture(keyval, state);
        auto move = HorizontalMove::None;
        if (!(state & (IBUS_MODIFIER_MASK & ~(IBUS_LOCK_MASK | IBUS_MOD2_MASK)))) {
            if (keyval == IBUS_KEY_Left || keyval == IBUS_KEY_KP_Left) {
                move = HorizontalMove::Left;
            } else if (keyval == IBUS_KEY_Right || keyval == IBUS_KEY_KP_Right) {
                move = HorizontalMove::Right;
            }
        }
        return dispatch(engine, {viet::EventType::Flush}, state, move);
    }

private:
    // A new preedit needs no surrounding text. Firefox can report
    // fragments of the previous preedit after committing it. New words
    // and punctuation must not wait behind that acknowledgment, including
    // when they were queued while waiting for an initial caret report.
    bool beginIndependentPreedit(viet::Event event) {
        if (!pending_ || !pending_->preeditCommit || event.type != viet::EventType::Text ||
            (!afterPreeditBoundary_ && reeditKey(event.key))) {
            return false;
        }
        clearSurrounding(true);
        return true;
    }

    // During a burst, each extra D-Bus round trip can enqueue more keys.
    // Replay plain keys from the same word against a confirmed source and
    // send one edit. Modified keys and word boundaries retain normal routing.
    bool applyDeferredWord(IBusEngine *engine) {
        if (deferred_.size() < 2 || !observed_ || editor_.composing() ||
            !editor_.history().active() || preeditWordStarts_) {
            return false;
        }
        const auto source = editor_.history().word();
        const auto snapshot = observed_->snapshot();
        if (!viet::confirmsWord(snapshot, source)) {
            return false;
        }
        std::string keys;
        for (const auto &[event, state] : deferred_) {
            if (event.type == viet::EventType::Backspace) {
                // Erasing the word may expose an earlier one. Only the
                // client can confirm the new context for the next key.
                keys += '\b';
                break;
            } else if (event.type == viet::EventType::Text &&
                       !(state & (IBUS_SHIFT_MASK | IBUS_LOCK_MASK)) &&
                       !composer_->boundary(event.key)) {
                keys += static_cast<char>(event.key);
            } else {
                break;
            }
        }
        if (keys.size() < 2) {
            return false;
        }
        if (auto *unikey = dynamic_cast<fcitx::UnikeyComposer *>(composer_.get())) {
            unikey->setCapsState(false, false);
        }
        const viet::Context context{{.appendSuffix = true, .delayedSurrounding = true},
                                    snapshot, true, true};
        auto edit = editor_.finishRewrite(context, source, {viet::Action::Commit, 0, {}}, keys);
        if (!edit || !deliverTrackedEdits(engine, source, {*edit})) {
            usePreedit("fallback=invalid-batch");
            return false;
        }
        deferred_.erase(deferred_.begin(), deferred_.begin() + keys.size());
        trace("delivery=word-burst");
        return true;
    }

    bool confirmsHorizontalMove(const SurroundingText &incoming) const {
        // A plain arrow can return to a prior source snapshot. The client
        // still has to report the same text and the expected caret movement.
        if (horizontalMove_ == HorizontalMove::None || !beforePassthrough_ ||
            beforePassthrough_->selected() || incoming.selected() ||
            beforePassthrough_->text != incoming.text) {
            return false;
        }
        return horizontalMove_ == HorizontalMove::Left
            ? incoming.cursor + 1 == beforePassthrough_->cursor
            : incoming.cursor == beforePassthrough_->cursor + 1;
    }

    bool normalizePositions(const char *text, guint &cursor, guint &anchor) const {
        if (offsets_ == Offsets::Characters) {
            return true;
        }
        const auto characterCursor = fromUtf16(text, cursor);
        const auto characterAnchor = anchor == cursor ? characterCursor : fromUtf16(text, anchor);
        if (!characterCursor || !characterAnchor) {
            return false;
        }
        if (offsets_ == Offsets::Unidentified) {
            // Older daemons provide no client ID. Accept only positions
            // that identify the same characters under either convention.
            return *characterCursor == cursor && *characterAnchor == anchor;
        }
        cursor = *characterCursor;
        anchor = *characterAnchor;
        return true;
    }

    bool canObserve(IBusEngine *engine) const {
        return immediateRequested_ && !surroundingBlocked_ && focused_ && !preeditForFocus_ &&
               (engine->client_capabilities & IBUS_CAP_SURROUNDING_TEXT);
    }

    void cancelFeedbackTimeout() {
        if (feedbackTimeout_) {
            g_source_remove(std::exchange(feedbackTimeout_, 0));
        }
    }

    void discardDeferred() {
        cancelFeedbackTimeout();
        deferred_.clear();
    }

    void clearSurrounding(bool rejectLateFeedback = false) {
        horizontalMove_ = HorizontalMove::None;
        if (rejectLateFeedback) {
            // An IM reset does not cancel surrounding reports already in
            // flight. Keep these values only to reject them after the reset.
            if (observed_) {
                beforePassthrough_ = std::move(observed_);
            }
            if (pending_) {
                retiredChange_ = std::move(pending_);
            }
        } else {
            previous_.reset();
            beforePassthrough_.reset();
            retiredChange_.reset();
        }
        observed_.reset();
        pending_.reset();
        waitingForInitial_ = false;
    }

    void usePreedit(const char *reason) {
        trace(reason);
        preeditForFocus_ = true;
        clearSurrounding();
        editor_.clearHistory();
    }

    bool reeditKey(viet::Key key) const {
        return telex_ ? !addressField_ && fcitx::UnikeyComposer::isTelexToneKey(key)
                      : key >= '0' && key <= '9';
    }

    void rebuildWord() {
        if (observed_->selected()) {
            return;
        }
        const auto *begin = observed_->text.c_str();
        const auto *caret = begin + viet::utf8::byteOffset(observed_->text, observed_->cursor);
        const auto inWord = [](gunichar ch) { return g_unichar_isalnum(ch) || g_unichar_ismark(ch); };
        if (telex_ && inWord(g_utf8_get_char(caret))) {
            // Inside a word a Telex letter should remain literal. VNI
            // digits can edit the left prefix and leave the suffix alone.
            return;
        }
        auto *start = caret;
        viet::EditSession::Strokes strokes;
        bool hasVietnameseLetter = false;
        while (auto *prior = g_utf8_find_prev_char(begin, start)) {
            const auto ch = g_utf8_get_char(prior);
            if (!inWord(ch)) {
                break;
            }
            const auto stroke = independent_ ? viet::VniComposer::strokeFor(ch)
                                             : fcitx::UnikeyComposer::strokeFor(ch);
            if (!stroke || strokes.size() == 64) {
                return;
            }
            strokes.push_back(*stroke);
            hasVietnameseLetter |= stroke->rebuilt.has_value();
            start = prior;
        }
        if (strokes.empty() || (telex_ && !hasVietnameseLetter)) {
            return;
        }
        std::reverse(strokes.begin(), strokes.end());
        editor_.adoptSurrounding(std::string_view(start, caret - start), std::move(strokes));
    }

    bool deliverTrackedEdits(IBusEngine *engine, std::string_view before,
                             const std::vector<viet::Edit> &edits, bool preeditCommit = false) {
        if (edits.empty()) {
            return true;
        }
        const auto &snapshot = *observed_;
        const auto remove = edits.front().remove;
        if (remove && (remove > snapshot.cursor ||
                       !viet::confirmsWord(snapshot.snapshot(), before) ||
                       viet::utf8::lengthValidated(before) < remove)) {
            return false;
        }
        // IBus caches character offsets even when Qt uses UTF-16. The
        // Vietnamese replacement must use the same width in both units.
        if (remove && offsets_ != Offsets::Characters) {
            const auto end = viet::utf8::byteOffset(snapshot.text, snapshot.cursor);
            const auto begin = viet::utf8::byteOffset(snapshot.text, snapshot.cursor - remove);
            const std::string_view removed(snapshot.text.data() + begin, end - begin);
            if (std::any_of(removed.begin(), removed.end(),
                            [](unsigned char byte) { return byte >= 0xf0; })) {
                return false;
            }
        }
        // Shift+Space can produce a rewrite and a following space. Send the
        // insertion together so the client observes only one final commit.
        std::string insert;
        for (const auto &edit : edits) {
            if (edit.action != viet::Action::Commit || (&edit != &edits.front() && edit.remove)) {
                return false;
            }
            insert += edit.insert;
        }
        if (!remove && insert.empty()) {
            return true;
        }
        const auto length = viet::utf8::lengthValidated(insert);
        if (length > G_MAXINT) {
            return false;
        }
        pending_ = ExpectedChange{afterEdit(snapshot, remove, insert, length), {}, {}, preeditCommit};
        if (remove) {
            if (length) {
                pending_->ignoredDeletion = afterEdit(snapshot, 0, insert, length);
                pending_->intermediate = afterEdit(snapshot, remove, {}, 0);
            }
            ibus_engine_delete_surrounding_text(engine, -static_cast<gint>(remove),
                                                static_cast<guint>(remove));
        } else if (preeditCommit && !before.empty() && before != insert) {
            // GTK may report the visible preedit just before a word boundary.
            pending_->intermediate = afterEdit(snapshot, 0, before, viet::utf8::lengthValidated(before));
        }
        if (length) {
            ibus_engine_commit_text(engine, ibus_text_new_from_string(insert.c_str()));
        }
        return true;
    }

    std::unique_ptr<viet::Composer> makeComposer() {
        if (independent_) {
            return std::make_unique<viet::VniComposer>();
        }
        method_.setInputMethod(telex_ ? UkTelex : UkVni);
        return std::make_unique<fcitx::UnikeyComposer>(&method_);
    }

    const bool independent_;
    const bool telex_;
    const bool immediateRequested_;
    UnikeyInputMethod method_;
    std::unique_ptr<viet::Composer> composer_;
    viet::Editor editor_;
    std::optional<SurroundingText> observed_;
    std::optional<SurroundingText> previous_;
    std::optional<SurroundingText> beforePassthrough_;
    HorizontalMove horizontalMove_ = HorizontalMove::None;
    std::optional<ExpectedChange> pending_;
    std::optional<ExpectedChange> retiredChange_;
    struct DeferredInput {
        viet::Event event;
        guint state;
    };
    std::deque<DeferredInput> deferred_;
    Offsets offsets_ = Offsets::Unidentified;
    guint feedbackTimeout_ = 0;
    guint lastShift_ = 0;
    bool visible_ = false;
    bool focused_ = false;
    bool preeditForFocus_ = false;
    bool waitingForInitial_ = false;
    bool selectionGesture_ = false;
    // Empty during a replacement preedit or after native navigation.
    // A committed delimiter and its word can establish a fresh caret.
    std::optional<std::string> replacementCommit_;
    bool nativeBackspace_ = false;
    bool preeditWordStarts_ = false;
    bool afterPreeditBoundary_ = false;
    bool privateInput_ = false;
    bool surroundingBlocked_ = false;
    bool terminalInput_ = false;
    bool addressField_ = false;
};

struct VietEngine {
    IBusEngine parent;
    Session *session;
};

struct VietEngineClass {
    IBusEngineClass parent;
};

G_DEFINE_TYPE(VietEngine, viet_engine, IBUS_TYPE_ENGINE)

Session &session(IBusEngine *engine) {
    return *reinterpret_cast<VietEngine *>(engine)->session;
}

void viet_engine_init(VietEngine *) {}

void viet_engine_class_init(VietEngineClass *klass) {
    auto *objectClass = G_OBJECT_CLASS(klass);
    objectClass->constructed = [](GObject *object) {
        G_OBJECT_CLASS(viet_engine_parent_class)->constructed(object);
        auto *engine = reinterpret_cast<VietEngine *>(object);
        engine->session = new Session(ibus_engine_get_name(IBUS_ENGINE(engine)));
    };
    objectClass->finalize = [](GObject *object) {
        delete reinterpret_cast<VietEngine *>(object)->session;
        G_OBJECT_CLASS(viet_engine_parent_class)->finalize(object);
    };

    auto *engineClass = IBUS_ENGINE_CLASS(klass);
    engineClass->process_key_event = [](IBusEngine *engine, guint keyval, guint,
                                       guint state) -> gboolean {
        return session(engine).key(engine, keyval, state);
    };
    engineClass->reset = [](IBusEngine *engine) { session(engine).reset(engine, true); };
    engineClass->enable = [](IBusEngine *engine) { session(engine).requestSurrounding(engine); };
    engineClass->focus_in = [](IBusEngine *engine) { session(engine).focusIn(engine); };
    engineClass->focus_out = [](IBusEngine *engine) { session(engine).focusOut(engine); };
#if IBUS_CHECK_VERSION(1, 5, 27)
    engineClass->focus_in_id = [](IBusEngine *engine, const gchar *, const gchar *client) {
        session(engine).focusIn(engine, client);
    };
    engineClass->focus_out_id = [](IBusEngine *engine, const gchar *) { session(engine).focusOut(engine); };
#endif
    engineClass->disable = [](IBusEngine *engine) { session(engine).focusOut(engine); };
    engineClass->set_capabilities = [](IBusEngine *engine, guint capabilities) {
        session(engine).setCapabilities(engine, capabilities);
    };
    engineClass->set_content_type = [](IBusEngine *engine, guint purpose, guint hints) {
        session(engine).setContentType(engine, purpose, hints);
    };
    engineClass->set_surrounding_text = [](IBusEngine *engine, IBusText *text, guint cursor,
                                           guint anchor) {
        // Session owns the surrounding snapshot. Caching the signal's text
        // in the parent would let a deferred deletion release that text
        // before the IBus dispatcher finishes with it.
        session(engine).observe(engine, text, cursor, anchor);
        session(engine).drainDeferred(engine);
    };
}

} // namespace

int main() {
    ibus_init();
    auto *bus = ibus_bus_new();
    if (!ibus_bus_is_connected(bus)) {
        g_printerr("Could not connect to the IBus daemon.\n");
        g_object_unref(bus);
        return 1;
    }

    g_signal_connect(bus, "disconnected",
                     G_CALLBACK(+[](IBusBus *, gpointer) { ibus_quit(); }),
                     nullptr);
    auto *factory = ibus_factory_new(ibus_bus_get_connection(bus));
    ibus_factory_add_engine(factory, telexName, viet_engine_get_type());
    ibus_factory_add_engine(factory, vniName, viet_engine_get_type());
    ibus_factory_add_engine(factory, independentName, viet_engine_get_type());
    ibus_factory_add_engine(factory, telexImmediateName, viet_engine_get_type());
    ibus_factory_add_engine(factory, vniImmediateName, viet_engine_get_type());
    ibus_factory_add_engine(factory, independentImmediateName, viet_engine_get_type());
#if IBUS_CHECK_VERSION(1, 5, 27)
    unsigned engineId = 0;
    // Both sets of engines use the client ID for GTK Firefox boundaries.
    // Immediate variants also need it to interpret surrounding offsets.
    g_signal_connect(factory, "create-engine", G_CALLBACK(+[](IBusFactory *factory,
                     const gchar *name, gpointer data) -> IBusEngine * {
        const std::string_view engineName(name);
        if (!isImmediateEngine(engineName) && engineName != telexName &&
            engineName != vniName && engineName != independentName) {
            return nullptr;
        }
        auto &id = *static_cast<unsigned *>(data);
        const auto path = "/org/freedesktop/IBus/Engine/UniKey" + std::to_string(++id);
        return IBUS_ENGINE(g_object_new(viet_engine_get_type(), "engine-name", name,
            "object-path", path.c_str(), "connection", ibus_service_get_connection(IBUS_SERVICE(factory)),
            "has-focus-id", TRUE, nullptr));
    }), &engineId);
#endif

    constexpr guint primaryOwner = 1; // org.freedesktop.DBus RequestName reply
    if (ibus_bus_request_name(bus, componentName,
                              IBUS_BUS_NAME_FLAG_DO_NOT_QUEUE) != primaryOwner) {
        g_printerr("Could not acquire the IBus component name.\n");
        g_object_unref(factory);
        g_object_unref(bus);
        return 1;
    }

    ibus_main();
    g_object_unref(factory);
    g_object_unref(bus);
}
