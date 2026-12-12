/*
 * SPDX-FileCopyrightText: 2012-2018 CSSlayer <wengxt@gmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 */
#include "unikey-state.h"
#include "unikey-im.h"
#include "unikey-utils.h"
#include "unikey-log.h"
#include <fcitx-utils/capabilityflags.h>
#include <fcitx-utils/key.h>
#include <fcitx-utils/textformatflags.h>
#include <fcitx-utils/utf8.h>
#include <fcitx/inputcontext.h>
#include <fcitx/inputpanel.h>
#include <fcitx/text.h>

namespace fcitx {

UnikeyState::UnikeyState(UnikeyEngine *engine, InputContext *ic)
    : engine_(engine), unikey_(engine->im()), editor_(unikey_), ic_(ic) {}

void UnikeyState::selectComposer() {
    const auto &config = engine_->config();
    const bool standalone = *config.standaloneVni && *config.im == UkVni &&
                            *config.oc == UkConv::XUTF8;
    if (standalone_ == standalone) {
        return;
    }
    // Preserve any visible preedit, then discard opaque recovery tokens
    // before the new composer sees this context.
    if (editor_.composing()) {
        commit();
    }
    clearImmediateCommitHistory();
    lastShiftPressed_ = FcitxKey_None;
    standalone_ = standalone;
    if (standalone_) {
        editor_.setComposer(vni_);
    } else {
        editor_.setComposer(unikey_);
    }
}

void UnikeyState::keyEvent(KeyEvent &keyEvent) {
    // Keep the original deadline. At most one unmodified VNI letter or
    // Space can join a held rewrite, before any deletion has been sent.
    if (pending_ && pending_->edit && pending_->literal.size() == 1 &&
        !keyEvent.isRelease() && !keyEvent.rawKey().states() &&
        *engine_->config().im == UkVni && ic_->hasFocus() && verifyRewrites()) {
        const auto key = keyEvent.rawKey().sym();
        if (auto edit = editor_.extendRewrite({clientPolicy(), editSnapshot(), true, true},
                                               pending_->before, key)) {
            pending_->edit = std::move(edit);
            pending_->literal += static_cast<char>(key);
            FCITX_UNIKEY_DEBUG() << "[pending] extended by one key";
            keyEvent.filterAndAccept();
            return;
        }
    }
    checkPendingRewrite(!keyEvent.isRelease());
    if (keyEvent.isRelease()) {
        // On Firefox Wayland the report for an edit can describe the
        // preceding key. Request feedback on release, before a fast next
        // press cancels the pause timer. Never replay a deletion here.
        if (surroundingRefresh_ && surroundingRefresh_->isEnabled() &&
            ic_->hasFocus() && editor_.history().active() &&
            canRewriteImmediateCommit()) {
            ic_->commitString("");
        }
        // Do not clear lastShiftPressed_ here.
        //
        // Shift+Shift restoration is triggered by tapping two different shift
        // keys in sequence. In practice (and in our tests), a release event
        // for the first shift may be delivered before the second shift press.
        // If we clear the state on release, we lose the ability to detect the
        // tap sequence.
        return;
    }

    surroundingRefresh_.reset();
    const auto &config = engine_->config();
    if (!standalone_) {
        unikey_.configure(*config.oc == UkConv::XUTF8,
                          (*config.im == UkTelex || *config.im == UkSimpleTelex2) &&
                          !*config.process_w_at_begin);
    }
    const bool immediate = immediateCommitMode();

    // Space is treated as a literal space: it should commit the current
    // composition and insert a blank, never pull the previous word back from
    // surrounding text to re-run Vietnamese conversion. Skip the rebuild for
    // space so it never re-feeds the prior word into the Unikey engine.
    if (!selectionPending_ && !immediate && keyEvent.key().isSimple() &&
        keyEvent.rawKey().sym() != FcitxKey_space) {
        rebuildPreedit(keyEvent.rawKey().sym());
    }
    preedit(keyEvent, immediate);
}

viet::ClientPolicy UnikeyState::clientPolicy() const {
    auto policy = viet::policyFor(ic_->program());
    if (feedback_.preeditOnly() ||
        ic_->capabilityFlags().testAny(CapabilityFlag::PasswordOrSensitive)) {
        policy.preeditOnly = true;
    }
    return policy;
}

void UnikeyState::observeDelivery() {
    if (feedback_.observe(editSnapshot())) {
        // The first failed edit is already in the document. Never retry it.
        clearImmediateCommitHistory();
        lastShiftPressed_ = FcitxKey_None;
    }
}

bool UnikeyState::immediateCommitMode() const {
    return viet::Context{clientPolicy(), editSnapshot(),
                         *engine_->config().immediateCommit &&
                         *engine_->config().oc == UkConv::XUTF8}.immediate();
}

void UnikeyState::reset(bool preserveSelection) {
    if (!preserveSelection) {
        selectionPending_ = false;
    }
    previousSource_.clear();
    pending_.reset();
    FCITX_UNIKEY_DEBUG() << "[reset] resetBuf, clearing preedit=\"" << editor_.preedit() << "\"";
    editor_.resetComposition();
    rawAsciiRebuiltFromSurrounding_ = false;
    updatePreedit();
    lastShiftPressed_ = FcitxKey_None;

    // Do not clear surroundingTextUnreliable_ here: reset() may be triggered by
    // applications frequently (e.g., on every key). Keeping it here would cause
    // constant flapping. We reset it in clearImmediateCommitHistory() instead,
    // when the context resets, loses focus or switches input methods.
}

void UnikeyState::clearImmediateCommitHistory() {
    previousSource_.clear();
    pending_.reset();
    editor_.clearHistory();
    lastSurroundingRebuildWasStale_ = false;

    // On focus change, give the new context a fresh chance. The new
    // application (or even a different field in the same app) may
    // provide reliable surrounding text.
    surroundingTextUnreliable_ = false;
    surroundingFailureCount_ = 0;
    surroundingSuccessCount_ = 0;

    surroundingRefresh_.reset();
    // Context changed (focus/reset): our cursor belief is no longer valid.
    // Re-anchor from the next surrounding-text reading.
    expectedCursor_ = -1;
}

bool UnikeyState::hasActiveSelection(const SurroundingText &st) {
    return st.isValid() &&
           (st.cursor() != st.anchor() || !st.selectedText().empty());
}

bool UnikeyState::hasActiveSelection() const {
    return hasActiveSelection(ic_->surroundingText());
}

bool UnikeyState::canRewriteImmediateCommit() const {
    return ic_->capabilityFlags().test(CapabilityFlag::SurroundingText) &&
           !clientPolicy().preeditOnly && !hasActiveSelection();
}

bool UnikeyState::verifyRewrites() const {
    return clientPolicy().refreshAfterPause && immediateCommitMode() &&
           ic_->frontendName() == "wayland" &&
           !ic_->capabilityFlags().test(CapabilityFlag::Url);
}

// Hold the entire edit until the host acknowledges its source. No text is
// removed while waiting. Resolve before passing any later key to the client.
void UnikeyState::checkPendingRewrite(bool final) {
    const auto st = editSnapshot();
    if (!previousSource_.empty() && !viet::confirmsWord(st, previousSource_)) {
        previousSource_.clear();
    }
    if (!pending_) {
        return;
    }
    const bool active = ic_->hasFocus() && verifyRewrites() && !st.selected;
    FCITX_UNIKEY_DEBUG() << "[pending] final=" << final << " active=" << active
                         << " cursor=" << st.cursor << " expected=" << st.expectedCursor
                         << " source=" << pending_->before
                         << " matches=" << viet::confirmsWord(st, pending_->before);
    if (active && viet::confirmsWord(st, pending_->before)) {
        previousSource_ = pending_->before;
        auto edit = std::move(pending_->edit);
        pending_.reset();
        if (edit) {
            feedback_.sent(st, previousSource_, *edit);
            execute(*edit, st.cursor);
        } else {
            dispatch({viet::EventType::Restore}, true);
        }
    } else if (final || !active) {
        auto literal = std::move(pending_->literal);
        pending_.reset();
        if (active && literal.empty() && !previousSource_.empty()) {
            const auto result = editor_.handle({viet::EventType::Restore},
                {clientPolicy(), st, true, true, previousSource_});
            if (!result.edits.empty()) {
                previousSource_.clear();
                execute(result.edits.front(), st.cursor);
                return;
            }
        }
        clearImmediateCommitHistory();
        if (active && !literal.empty()) {
            // Preserve the printable key without deleting at an uncertain caret.
            commitStringTracked(literal);
        }
    }
}

// Firefox can keep reporting the state preceding an IME edit. A release
// requests fresh text during typing. The timer covers held keys.
void UnikeyState::scheduleSurroundingRefresh() {
    if (!verifyRewrites()) {
        return;
    }
    constexpr uint64_t pauseUsec = 45000;
    surroundingRefresh_ = engine_->instance()->eventLoop().addTimeEvent(
        CLOCK_MONOTONIC, now(CLOCK_MONOTONIC) + pauseUsec, 1000,
        [this, retryRestore = pending_ && !pending_->edit](EventSourceTime *timer, uint64_t) mutable {
            // Firefox may expose the old spelling even after a same-length
            // tone change. Ask once more after the pause, while the gesture
            // is still current. A timer never authorizes a deletion.
            if (pending_ && retryRestore && ic_->hasFocus() && canRewriteImmediateCommit()) {
                retryRestore = false;
                timer->setNextInterval(pauseUsec);
                timer->setOneShot();
                ic_->commitString("");
            } else if (pending_) {
                // Resolving may schedule a new timer. Keep this source alive
                // until the callback returns.
                auto source = std::move(surroundingRefresh_);
                checkPendingRewrite(true);
            } else if (ic_->hasFocus() && editor_.history().active() &&
                       canRewriteImmediateCommit()) {
                ic_->commitString("");
            }
            return true;
        });
    surroundingRefresh_->setOneShot();
}

// Commit text to the document while keeping our expected-cursor belief in sync.
// Every insertion into the document goes through here so the cursor-move
// detector can tell "the caret advanced because we typed" apart from "the caret
// jumped because the user clicked".
void UnikeyState::commitStringTracked(const std::string &str) {
    ic_->commitString(str);
    if (str.empty()) {
        return;
    }
    scheduleSurroundingRefresh();
    auto len = utf8::lengthValidated(str);
    if (len == utf8::INVALID_LENGTH) {
        return;
    }
    if (expectedCursor_ >= 0) {
        expectedCursor_ += static_cast<int>(len);
    }
}

// Delete from the document while keeping our expected-cursor belief in sync.
// All call sites delete `size` characters ending at the caret (offset == -size),
// so the caret moves left by `size`.
void UnikeyState::deleteSurroundingTextTracked(int offset, int size) {
    ic_->deleteSurroundingText(offset, size);
    scheduleSurroundingRefresh();
    if (expectedCursor_ >= 0) {
        // offset is negative (region starts before the caret); the caret ends up
        // at caret + offset.
        expectedCursor_ += offset;
        if (expectedCursor_ < 0) {
            expectedCursor_ = 0;
        }
    }
}

bool UnikeyState::dispatch(viet::Event event, bool immediate) {
    const auto snapshot = editSnapshot();
    const auto before = editor_.history().word();
    if (event.type == viet::EventType::Restore) {
        FCITX_UNIKEY_DEBUG() << "[restore] cursor=" << snapshot.cursor
                             << " expected=" << snapshot.expectedCursor
                             << " selected=" << snapshot.selected
                             << " matches=" << viet::confirmsWord(snapshot, before);
        if (!before.empty() && verifyRewrites() && !snapshot.selected &&
            !viet::confirmsWord(snapshot, before)) {
            pending_ = PendingRewrite{before, std::nullopt, {}};
            scheduleSurroundingRefresh();
            ic_->commitString("");
            return true;
        }
    }
    const auto result = editor_.handle(
        event, {clientPolicy(), snapshot, immediate, immediate && verifyRewrites()});
    auto previous = std::move(previousSource_);
    previousSource_.clear();
    for (const auto &edit : result.edits) {
        FCITX_UNIKEY_DEBUG() << "[edit] valid=" << snapshot.valid
                             << " cursor=" << snapshot.cursor
                             << " expected=" << snapshot.expectedCursor
                             << " before=" << before << " after=" << editor_.history().word()
                             << " remove=" << edit.remove << " insert=" << edit.insert;
        if (edit.remove && event.type == viet::EventType::Text &&
            event.key != ' ' && !snapshot.selected && verifyRewrites() &&
            !viet::confirmsWord(snapshot, before)) {
            const bool modifier = *engine_->config().im == UkVni &&
                                  event.key >= '0' && event.key <= '9';
            if (auto replacement = viet::reconcileRewrite(
                    snapshot, previous, before, editor_.history().word(), modifier)) {
                execute(*replacement, snapshot.cursor);
                continue;
            }
            pending_ = PendingRewrite{before, edit, std::string(1, static_cast<char>(event.key))};
            scheduleSurroundingRefresh();
            ic_->commitString("");
        } else {
            if (edit.remove && event.type == viet::EventType::Text &&
                verifyRewrites() && viet::confirmsWord(snapshot, before)) {
                previousSource_ = before;
            }
            feedback_.sent(snapshot, before, edit);
            execute(edit, snapshot.cursor);
        }
    }
    if (result.refreshPreedit) {
        if (!editor_.composing()) {
            rawAsciiRebuiltFromSurrounding_ = false;
        }
        updatePreedit();
    }
    return result.consumed;
}

void UnikeyState::execute(const viet::Edit &edit, size_t cursor) {
    if (edit.action == viet::Action::Decline) {
        return;
    }
    if (edit.action == viet::Action::DismissCompletion) {
        expectedCursor_ = static_cast<int>(cursor - edit.remove);
        // First dismiss the completion, then erase the changed suffix.
        for (size_t i = 0; i <= edit.remove; ++i) {
            ic_->forwardKey(Key(FcitxKey_BackSpace));
            ic_->forwardKey(Key(FcitxKey_BackSpace), true);
        }
    } else if (edit.remove) {
        const auto count = static_cast<int>(edit.remove);
        deleteSurroundingTextTracked(-count, count);
    }
    if (!edit.insert.empty()) {
        commitStringTracked(edit.insert);
    }
}

// Immediate-commit re-edit after navigation.
//
// When the user moves the caret back into (or backspaces up to) a
// previously-committed word and then presses a VNI tone/shape digit, there is no
// active immediate session and the engine is at a word beginning: the word now
// lives only in the application's surrounding text. Rebuild it into a fresh
// immediate session (without deleting it yet) so the modifier key transforms it;
// the normal edit planner path then deletes and rewrites it in place.
//
// Scoped deliberately to VNI digit modifiers: a digit at a word boundary is only
// meaningful as a tone/shape key applied to the preceding Vietnamese word, so
// rebuilding is strictly better than committing a literal digit. Plain letters
// legitimately start a new word and are left untouched. When there is an active
// session (forward typing), this does nothing, preserving the immediate-commit
// invariant that mid-word typing never consults surrounding text.
bool UnikeyState::tryReeditImmediateFromSurrounding(KeySym sym) {
    if (!immediateCommitMode() || *engine_->config().im != UkVni) {
        return false;
    }
    const bool isDigit = (sym >= FcitxKey_0 && sym <= FcitxKey_9);
    if (!isDigit) {
        return false;
    }
    if (editor_.history().active() || !atBeginning()) {
        return false;
    }
    if (clientPolicy().preeditOnly ||
        *engine_->config().oc != UkConv::XUTF8 ||
        !ic_->capabilityFlags().test(CapabilityFlag::SurroundingText)) {
        return false;
    }

    // Rebuild the preceding word from surrounding without deleting it; the diff
    // commit deletes + rewrites once the modifier transforms the word.
    const size_t wordLen = rebuildStateFromSurrounding(false);
    if (wordLen == 0) {
        return false;
    }

    // Establish the immediate session so edit planner treats the
    // rebuilt word as the existing text to rewrite.
    editor_.adoptWord();
    FCITX_UNIKEY_DEBUG()
        << "[reedit] Rebuilt preceding word \"" << editor_.preedit() << "\" ("
        << wordLen << " chars) from surrounding for VNI modifier " << sym;
    return true;
}

viet::Snapshot UnikeyState::editSnapshot() const {
    const auto &st = ic_->surroundingText();
    const auto flags = ic_->capabilityFlags();
    return {
        st.text(), st.cursor(), st.anchor(), expectedCursor_, st.isValid(),
        hasActiveSelection(st), flags.test(CapabilityFlag::SurroundingText),
        flags.test(CapabilityFlag::Url)};
}

void UnikeyState::observeCursor() {
    const auto snapshot = editSnapshot();
    const auto change = viet::classifyCursor(
        snapshot, clientPolicy().delayedSurrounding && immediateCommitMode(),
        editor_.history().active(), editor_.history().word(), editor_.preedit());
    if (change == viet::CursorChange::Ignore) {
        return;
    }
    if (change == viet::CursorChange::Moved &&
        (editor_.composing() ||
         !editor_.history().fallback().empty() || editor_.history().active())) {
        clearImmediateCommitHistory();
        reset();
    }
    expectedCursor_ = static_cast<int>(snapshot.cursor);
}

/**
 * Processes a key event for Vietnamese input method composition.
 *
 * This function handles the core logic for transforming keystrokes into Vietnamese text
 * using various input methods (Telex, VNI, VIQR). It manages preedit state, handles
 * special key combinations for restoration, and decides when to commit text to the
 * input context.
 *
 * Key behaviors:
 * - Shift+Shift: Restores previous keystrokes to allow editing
 * - Shift+Space: Commits current composition with a space
 * - BackSpace: Handles deletion, with special logic in immediate commit mode
 * - Printable characters: Processes through the Unikey engine for Vietnamese transformation
 * - Word breaks: Commits when encountering spaces or punctuation
 * - Special handling for 'W' in Telex mode at word beginnings
 *
 * @param keyEvent The key event to process
 * @param allowImmediateCommitForThisKey Whether immediate commit mode is allowed for this keystroke.
 *        When true, commits each character immediately instead of maintaining preedit state.
 *        This is used for applications with limited preedit support.
 */
void UnikeyState::preedit(KeyEvent &keyEvent, bool allowImmediateCommitForThisKey) {
    auto sym = keyEvent.rawKey().sym();
    auto state = keyEvent.rawKey().states();

    // for VNI input method (tone/shape keys are digits) and also matches user
    // expectations: KP_1 should behave like '1'.
    if (sym >= FcitxKey_KP_0 && sym <= FcitxKey_KP_9) {
        sym = static_cast<KeySym>(FcitxKey_0 + (sym - FcitxKey_KP_0));
    }

    // Ordinary preedit is owned by the input context until commit or reset.
    // A delayed cursor update for the last commit can arrive mid-composition.
    if (allowImmediateCommitForThisKey ||
        (*engine_->config().modifySurroundingText && !clientPolicy().preeditOnly)) {
        observeCursor();
    }

    // We try to detect Press and release of two different shift.
    // The sequence we want to detect is:
    if (keyEvent.rawKey().check(FcitxKey_Shift_L) ||
        keyEvent.rawKey().check(FcitxKey_Shift_R)) {
        // If we don't have any buffered keystrokes, there is nothing meaningful
        // to restore. Avoid arming the Shift+Shift sequence in that case.
        if (!editor_.composing() && !editor_.history().active()) {
            lastShiftPressed_ = FcitxKey_None;
            return;
        }
        if (lastShiftPressed_ == FcitxKey_None) {
            lastShiftPressed_ = keyEvent.rawKey().sym();
        } else {
            // A second shift press (same or different) triggers restore.
            FCITX_UNIKEY_DEBUG() << "[keyEvent] Shift+Shift restoreKeyStrokes, preedit=\"" << editor_.preedit() << "\"";
            dispatch({viet::EventType::Restore}, allowImmediateCommitForThisKey);
            lastShiftPressed_ = FcitxKey_None;
            keyEvent.filterAndAccept();
            return;
        }
    } else {
        // We pressed something else, reset the state.
        lastShiftPressed_ = FcitxKey_None;
    }

    const bool navigation = (sym >= FcitxKey_Home && sym <= FcitxKey_Begin) ||
                            (sym >= FcitxKey_KP_Home && sym <= FcitxKey_KP_Begin);
    if (state.test(KeyState::Ctrl) && !state.test(KeyState::Alt) && !state.test(KeyState::Super) &&
        (sym == FcitxKey_a || sym == FcitxKey_A)) {
        selectionPending_ = true;
    } else if (navigation) {
        selectionPending_ = state.test(KeyState::Shift);
    } else if (sym == FcitxKey_BackSpace || sym == FcitxKey_Delete ||
               sym == FcitxKey_KP_Delete || sym == FcitxKey_Return ||
               sym == FcitxKey_KP_Enter || sym == FcitxKey_Tab) {
        selectionPending_ = false;
    }
    if (state.testAny(KeyState::Ctrl_Alt) || sym == FcitxKey_Control_L ||
        sym == FcitxKey_Control_R || sym == FcitxKey_Tab ||
        sym == FcitxKey_Return || sym == FcitxKey_Delete ||
        sym == FcitxKey_KP_Enter ||
        (sym >= FcitxKey_Home && sym <= FcitxKey_Insert) ||
        (sym >= FcitxKey_KP_Home && sym <= FcitxKey_KP_Delete)) {
        // Any navigation, control key, or shortcut (like Ctrl+A) breaks the
        // immediate editing context. handleIgnoredKey() will clear the state.
        handleIgnoredKey();
        return;
    }
    if (state.test(KeyState::Super)) {
        return;
    }
    if ((sym >= FcitxKey_Caps_Lock && sym <= FcitxKey_Hyper_R) ||
        sym == FcitxKey_Shift_L || sym == FcitxKey_Shift_R) {
        return;
    }
    if (sym == FcitxKey_BackSpace) {
        if (dispatch({viet::EventType::Backspace}, allowImmediateCommitForThisKey)) {
            keyEvent.filterAndAccept();
        } else if (allowImmediateCommitForThisKey) {
            expectedCursor_ = -1;
        }
        return;
    }
    if (sym >= FcitxKey_KP_Multiply && sym <= FcitxKey_KP_9) {
        handleIgnoredKey();
        return;
    }
    if (sym >= FcitxKey_space && sym <= FcitxKey_asciitilde) {
        if (!standalone_) {
            unikey_.setCapsState(state.test(KeyState::Shift), state.test(KeyState::CapsLock));
        }
        // A collapsed snapshot after Select All can be indistinguishable
        // from a caret at the end of the word. Let the client replace its
        // selection with this first key, without deleting the preceding word.
        if (!selectionPending_) {
            tryReeditImmediateFromSurrounding(sym);
        }
        selectionPending_ = false;
        const bool rawSpace = state.test(KeyState::Shift) || rawAsciiRebuiltFromSurrounding_;
        rawAsciiRebuiltFromSurrounding_ = false;
        if (dispatch({viet::EventType::Text, static_cast<viet::Key>(sym), rawSpace},
                     allowImmediateCommitForThisKey)) {
            keyEvent.filterAndAccept();
        }
        return;
    }

    // non process key
    handleIgnoredKey();
}

void UnikeyState::handleIgnoredKey() {
    dispatch({viet::EventType::Flush}, immediateCommitMode());
    lastSurroundingRebuildWasStale_ = false;
    expectedCursor_ = -1;
}

void UnikeyState::commit() {
    if (clientPolicy().delayedSurrounding && immediateCommitMode()) {
        editor_.remember(isWordBreakSym);
    }

    if (!editor_.preedit().empty()) {
        commitStringTracked(editor_.preedit());
    }
    reset();
}

void UnikeyState::updatePreedit() {
    auto &inputPanel = ic_->inputPanel();

    inputPanel.reset();

    if (!editor_.preedit().empty()) {
        const auto useClientPreedit =
            ic_->capabilityFlags().test(CapabilityFlag::Preedit);
        TextFormatFlags formatFlags = TextFormatFlag::NoFlag;
        size_t cursor = editor_.preedit().size();
        if (useClientPreedit) {
            switch (*engine_->config().preeditStyle) {
            case EmbeddedPreeditStyle::None:
                formatFlags = TextFormatFlag::NoFlag;
                break;
            case EmbeddedPreeditStyle::Underline:
                formatFlags = TextFormatFlag::Underline;
                break;
            case EmbeddedPreeditStyle::Highlight:
                formatFlags = TextFormatFlag::HighLight;
                cursor = 0;
                break;
            }
        }
        Text preedit(editor_.preedit(), formatFlags);
        preedit.setCursor(cursor);
        if (useClientPreedit) {
            inputPanel.setClientPreedit(preedit);
        } else {
            inputPanel.setPreedit(preedit);
        }
    }
    ic_->updatePreedit();
    ic_->updateUserInterface(UserInterfaceComponent::InputPanel);
}

} // namespace fcitx
