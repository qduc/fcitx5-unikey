/*
 * SPDX-FileCopyrightText: 2012-2018 CSSlayer <wengxt@gmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 */
#include "unikey-state.h"
#include "composition.h"
#include "unikey-im.h"
#include "charset.h"
#include "inputproc.h"
#include "keycons.h"
#include "unikey-config.h"
#include "unikeyinputcontext.h"
#include "usrkeymap.h"
#include "unikey-utils.h"
#include "unikey-constants.h"
#include "unikey-log.h"
#include "vnconv.h"
#include "vnlexi.h"
#include <cassert>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fcitx-utils/capabilityflags.h>
#include <fcitx-utils/charutils.h>
#include <fcitx-utils/i18n.h>
#include <fcitx-utils/key.h>
#include <fcitx-utils/keysym.h>
#include <fcitx-utils/log.h>
#include <fcitx-utils/macros.h>
#include <fcitx-utils/misc.h>
#include <fcitx-utils/textformatflags.h>
#include <fcitx-utils/utf8.h>
#include <fcitx/inputcontext.h>
#include <fcitx/inputpanel.h>
#include <fcitx/text.h>

#include <iostream>
#include <limits>
namespace fcitx {

namespace {

unsigned int literalForKey(KeySym sym) {
    return sym == FcitxKey_Shift_L || sym == FcitxKey_Shift_R ||
                   sym == FcitxKey_None
               ? 0
               : static_cast<unsigned int>(sym);
}

std::string removeLastUtf8Char(const std::string &text, size_t charLen) {
    if (charLen <= 1) {
        return {};
    }

    auto byteLen = utf8::ncharByteLength(text.begin(), charLen - 1);
    return text.substr(0, byteLen);
}

size_t commonUtf8PrefixChars(const std::string &a, const std::string &b) {
    auto ia = a.begin();
    auto ib = b.begin();
    const auto ea = a.end();
    const auto eb = b.end();
    size_t count = 0;

    while (ia != ea && ib != eb) {
        uint32_t ca = 0;
        uint32_t cb = 0;
        auto na = utf8::getNextChar(ia, ea, &ca);
        auto nb = utf8::getNextChar(ib, eb, &cb);
        if (ca == utf8::INVALID_CHAR || ca == utf8::NOT_ENOUGH_SPACE ||
            cb == utf8::INVALID_CHAR || cb == utf8::NOT_ENOUGH_SPACE ||
            ca != cb) {
            break;
        }
        ia = na;
        ib = nb;
        count++;
    }

    return count;
}

template <typename Simulate>
int findStrokeForVisibleBackspace(size_t strokeCount,
                                  const std::string &currentText,
                                  Simulate simulate) {
    const size_t currentLen = utf8::lengthValidated(currentText);
    if (currentLen == utf8::INVALID_LENGTH || currentLen == 0 ||
        strokeCount == 0) {
        return -1;
    }

    const std::string target = removeLastUtf8Char(currentText, currentLen);
    const size_t targetLen = currentLen - 1;

    for (int remIdx = static_cast<int>(strokeCount) - 1; remIdx >= 0;
         remIdx--) {
        if (simulate(remIdx) == target) {
            return remIdx;
        }
    }

    int bestIdx = -1;
    size_t bestDistance = std::numeric_limits<size_t>::max();
    size_t bestPrefix = 0;
    for (int remIdx = static_cast<int>(strokeCount) - 1; remIdx >= 0;
         remIdx--) {
        const std::string candidate = simulate(remIdx);
        const size_t candidateLen = utf8::lengthValidated(candidate);
        if (candidateLen == utf8::INVALID_LENGTH ||
            candidateLen >= currentLen) {
            continue;
        }

        const size_t distance = candidateLen > targetLen
                                    ? candidateLen - targetLen
                                    : targetLen - candidateLen;
        const size_t prefix = commonUtf8PrefixChars(candidate, target);
        // BackSpace at the end of the word must preserve the visible prefix
        // before the deleted character. If no exact stroke removal exists,
        // do not choose a same-length candidate that rewrites any part of that
        // prefix (e.g. VNI "ca12" -> "cà": removing 'c' yields "à"; after
        // another BackSpace, "chi2" -> "chì": removing 'h' yields "cì").
        // Let the caller fall back to popping strokes until the visible length
        // shrinks instead.
        if (targetLen > 0 && (prefix == 0 || candidateLen >= targetLen)) {
            continue;
        }
        if (bestIdx < 0 || distance < bestDistance ||
            (distance == bestDistance && prefix > bestPrefix)) {
            bestIdx = remIdx;
            bestDistance = distance;
            bestPrefix = prefix;
        }
    }

    return bestIdx;
}

} // namespace

UnikeyState::UnikeyState(UnikeyEngine *engine, InputContext *ic)
    : engine_(engine), uic_(engine->im()), ic_(ic) {}

void UnikeyState::keyEvent(KeyEvent &keyEvent) {
    if (keyEvent.isRelease()) {
        // Do not clear lastShiftPressed_ here.
        //
        // Shift+Shift restoration is triggered by tapping two different shift
        // keys in sequence. In practice (and in our tests), a release event
        // for the first shift may be delivered before the second shift press.
        // If we clear the state on release, we lose the ability to detect the
        // tap sequence.
        return;
    }


    // Snapshot whether immediate-commit is allowed for this keystroke BEFORE
    // any surrounding-text rebuild attempts. rebuildPreedit() may mark
    // surrounding text as unreliable, but we still want the current keystroke
    // (that triggered the threshold) to behave consistently.
    firefoxRefresh_.reset();
    bool allowImmediateCommitForThisKey = immediateCommitMode();

    // Special-case: when surrounding text has been marked unreliable, we
    // generally fall back to preedit for safety. However, for VNI tone/shape
    // keys (digits) we can still safely rewrite using our internal
    // lastImmediateWord_ history, without relying on the application's
    // surrounding snapshot.
    if (!allowImmediateCommitForThisKey && surroundingTextUnreliable_ &&
        !clientPolicy().preeditOnly &&
        *this->engine_->config().immediateCommit &&
        (*this->engine_->config().im == UkVni) &&
        !lastImmediateWord_.empty()) {
        const auto sym = keyEvent.rawKey().sym();
        const bool isDigit =
            (sym >= FcitxKey_0 && sym <= FcitxKey_9) ||
            (sym >= FcitxKey_KP_0 && sym <= FcitxKey_KP_9);
        if (isDigit) {
            allowImmediateCommitForThisKey = true;
        }
    }

    // Space is treated as a literal space: it should commit the current
    // composition and insert a blank, never pull the previous word back from
    // surrounding text to re-run Vietnamese conversion. Skip the rebuild for
    // space so it never re-feeds the prior word into the Unikey engine.
    //
    // In immediate-commit mode we never rebuild from surrounding text at all
    // (no prefix bootstrap, no cursor recovery, no prefix reconstruction):
    // the current word is owned entirely by internal keystroke history. Only
    // non-immediate modes consult the application snapshot via rebuildPreedit().
    if (!immediateCommitMode() && keyEvent.key().isSimple() &&
        keyEvent.rawKey().sym() != FcitxKey_space) {
        rebuildPreedit(keyEvent.rawKey().sym());
    }
    preedit(keyEvent, allowImmediateCommitForThisKey);

    // check last keyevent with shift
    if (keyEvent.rawKey().sym() >= FcitxKey_space &&
        keyEvent.rawKey().sym() <= FcitxKey_asciitilde) {
        lastKeyWithShift_ =
            keyEvent.rawKey().states().test(KeyState::Shift);
    } else {
        lastKeyWithShift_ = false;
    } // end check last keyevent with shift
}

editing::ClientPolicy UnikeyState::clientPolicy() const {
    return editing::policyFor(ic_->program());
}

bool UnikeyState::immediateCommitMode() const {
    if (!*this->engine_->config().immediateCommit) {
        return false;
    }

    // ImmediateCommit owns the current word internally and does not depend on
    // app-reported surrounding text. It only needs UTF-8 output so internal
    // character-count based rewrites are well defined.
    if (*this->engine_->config().oc != UkConv::XUTF8) {
        return false;
    }

    if (!ic_->capabilityFlags().test(CapabilityFlag::SurroundingText) ||
        clientPolicy().preeditOnly) {
        return false;
    }

    return true;
}

void UnikeyState::reset() {
    FCITX_UNIKEY_DEBUG() << "[reset] resetBuf, clearing preedit=\"" << preeditStr_ << "\"";
    uic_.resetBuf();
    preeditStr_.clear();
    keyStrokes_.clear();
    rawAsciiRebuiltFromSurrounding_ = false;
    restoreRawOnNextCommit_ = false;
    updatePreedit();
    lastShiftPressed_ = FcitxKey_None;

    // Do not clear surroundingTextUnreliable_ here: reset() may be triggered by
    // applications frequently (e.g., on every key). Keeping it here would cause
    // constant flapping. We reset it in clearImmediateCommitHistory() instead,
    // which is only called on InputContextReset (focus change).
}

void UnikeyState::clearImmediateCommitHistory() {
    clearImmediateCommitSession();

    // Clear history used only for immediate-commit surrounding rewrite.
    // This is intended for InputContextReset / focus changes where the
    // surrounding context is no longer related to the last committed word.
    lastImmediateWord_.clear();
    lastImmediateWordCharCount_ = 0;
    recordNextCommitAsImmediateWord_ = false;
    lastSurroundingRebuildWasStale_ = false;

    // On focus change, give the new context a fresh chance. The new
    // application (or even a different field in the same app) may
    // provide reliable surrounding text.
    surroundingTextUnreliable_ = false;
    surroundingFailureCount_ = 0;
    surroundingSuccessCount_ = 0;

    firefoxRefresh_.reset();
    // Context changed (focus/reset): our cursor belief is no longer valid.
    // Re-anchor from the next surrounding-text reading.
    expectedCursor_ = -1;
}

bool UnikeyState::restorePreeditToRawKeystrokesIfAvailable() {
    FCITX_UNIKEY_DEBUG() << "[restorePreeditToRaw] restoreKeyStrokes, preedit=\"" << preeditStr_ << "\"";
    uic_.restoreKeyStrokes();
    if (uic_.bufChars() <= 0) {
        FCITX_UNIKEY_DEBUG() << "[restorePreeditToRaw] no output from restoreKeyStrokes";
        return false;
    }

    preeditStr_.clear();
    syncState(FcitxKey_None);
    FCITX_UNIKEY_DEBUG() << "[restorePreeditToRaw] restored preedit=\"" << preeditStr_ << "\"";
    return true;
}

bool UnikeyState::restorePreeditToRawAvailableHistory() {
    if (!keyStrokes_.empty()) {
        return restorePreeditToRawKeystrokesIfAvailable();
    }

    if (!restoreImmediateCommitSession()) {
        return false;
    }

    return restorePreeditToRawKeystrokesIfAvailable();
}

void UnikeyState::clearImmediateCommitSession() {
    immediateCommitWord_.clear();
    immediateCommitWordCharCount_ = 0;
    immediateCommitKeyStrokes_.clear();
    immediateCommitSnapshots_.clear();
    rebuiltImmediateReplayStrokes_.clear();
    rebuiltImmediateReplayKeyStrokeCount_ = 0;
}

bool UnikeyState::hasImmediateCommitSession() const {
    return !immediateCommitKeyStrokes_.empty() || !immediateCommitWord_.empty();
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

void UnikeyState::replayImmediateCommitKeyStroke(const ImmediateCommitKeyStroke &stroke) {
    if (stroke.rebuiltVnChar) {
        FCITX_UNIKEY_DEBUG() << "[replayImmediate] rebuildChar vn=" << stroke.vn;
        uic_.rebuildChar(stroke.vn);
        syncState();
    } else if (stroke.passThrough) {
        FCITX_UNIKEY_DEBUG() << "[replayImmediate] putChar sym=" << stroke.sym;
        uic_.putChar(stroke.sym);
        keyStrokes_.push_back(stroke.sym);
        syncState(stroke.sym);
    } else {
        FCITX_UNIKEY_DEBUG() << "[replayImmediate] filter sym=" << stroke.sym;
        uic_.filter(stroke.sym);
        keyStrokes_.push_back(stroke.sym);
        syncState(stroke.sym);
    }
}

void UnikeyState::setRebuiltImmediateReplayStrokes(
    std::vector<ImmediateCommitKeyStroke> strokes,
    size_t keyStrokeCount) {
    rebuiltImmediateReplayStrokes_ = std::move(strokes);
    rebuiltImmediateReplayKeyStrokeCount_ = keyStrokeCount;
}

bool UnikeyState::restoreImmediateCommitSession() {
    if (!hasImmediateCommitSession()) {
        return false;
    }

    return restoreImmediateCommitStrokes(immediateCommitKeyStrokes_);
}

bool UnikeyState::restoreImmediateCommitStrokes(
    const std::vector<ImmediateCommitKeyStroke> &strokes,
    const std::string *expectedVisibleText) {
    uic_.resetBuf();
    preeditStr_.clear();
    keyStrokes_.clear();

    for (const auto &stroke : strokes) {
        replayImmediateCommitKeyStroke(stroke);
    }
    if (expectedVisibleText && preeditStr_ != *expectedVisibleText) {
        return false;
    }

    immediateCommitKeyStrokes_ = strokes;
    rebuiltImmediateReplayStrokes_ = immediateCommitKeyStrokes_;
    rebuiltImmediateReplayKeyStrokeCount_ = keyStrokes_.size();
    return true;
}

void UnikeyState::recordImmediateCommitSnapshot() {
    if (immediateCommitWord_.empty() || immediateCommitKeyStrokes_.empty()) {
        return;
    }

    if (!immediateCommitSnapshots_.empty() &&
        immediateCommitSnapshots_.back().visibleText == immediateCommitWord_) {
        immediateCommitSnapshots_.back().strokes = immediateCommitKeyStrokes_;
        return;
    }

    immediateCommitSnapshots_.push_back(
        {immediateCommitWord_, immediateCommitKeyStrokes_});
}

bool UnikeyState::restoreImmediateCommitSnapshot(
    const std::string &visibleText) {
    for (int i = static_cast<int>(immediateCommitSnapshots_.size()) - 1;
         i >= 0; --i) {
        if (immediateCommitSnapshots_[i].visibleText != visibleText) {
            continue;
        }

        if (!restoreImmediateCommitStrokes(immediateCommitSnapshots_[i].strokes,
                                           &visibleText)) {
            return false;
        }
        immediateCommitSnapshots_.resize(i + 1);
        immediateCommitWord_ = preeditStr_;
        const size_t charLen = utf8::lengthValidated(preeditStr_);
        immediateCommitWordCharCount_ =
            charLen == utf8::INVALID_LENGTH ? 0 : charLen;
        return true;
    }

    return false;
}

bool UnikeyState::deriveImmediateCommitSnapshotForVisibleText(
    const std::string &visibleText) {
    for (int remIdx = static_cast<int>(immediateCommitKeyStrokes_.size()) - 1;
         remIdx >= 0; --remIdx) {
        auto candidate = immediateCommitKeyStrokes_;
        candidate.erase(candidate.begin() + remIdx);
        if (!restoreImmediateCommitStrokes(candidate, &visibleText)) {
            continue;
        }

        immediateCommitWord_ = preeditStr_;
        const size_t charLen = utf8::lengthValidated(preeditStr_);
        immediateCommitWordCharCount_ =
            charLen == utf8::INVALID_LENGTH ? 0 : charLen;
        recordImmediateCommitSnapshot();
        return true;
    }

    return false;
}

// Firefox on Wayland can report the state preceding an IME edit until the
// next commit. Request the current caret with an empty commit after a pause.
// Cancel on the next key or focus change to avoid racing a burst of edits.
void UnikeyState::scheduleFirefoxRefresh() {
    if (!clientPolicy().delayedSurrounding || !immediateCommitMode() ||
        ic_->frontendName() != "wayland" ||
        ic_->capabilityFlags().test(CapabilityFlag::Url)) {
        return;
    }
    constexpr uint64_t pauseUsec = 45000;
    firefoxRefresh_ = engine_->instance()->eventLoop().addTimeEvent(
        CLOCK_MONOTONIC, now(CLOCK_MONOTONIC) + pauseUsec, 1000,
        [this](EventSourceTime *, uint64_t) {
            if (ic_->hasFocus() && hasImmediateCommitSession() &&
                canRewriteImmediateCommit()) {
                ic_->commitString("");
            }
            return true;
        });
    firefoxRefresh_->setOneShot();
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
    scheduleFirefoxRefresh();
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
    scheduleFirefoxRefresh();
    if (expectedCursor_ >= 0) {
        // offset is negative (region starts before the caret); the caret ends up
        // at caret + offset.
        expectedCursor_ += offset;
        if (expectedCursor_ < 0) {
            expectedCursor_ = 0;
        }
    }
}

void UnikeyState::commitImmediateDiff(const std::string &oldWord,
                                      const std::string &newWord,
                                      KeySym fallbackSym) {
    const auto snapshot = editSnapshot();
    const auto edit = editing::planEdit(clientPolicy(), snapshot, oldWord, newWord);
    if (edit.action == editing::Action::Decline) {
        FCITX_UNIKEY_DEBUG() << "[commitImmediateDiff] declined rewrite sym="
                             << fallbackSym;
        return;
    }
    if (edit.action == editing::Action::DismissCompletion) {
        expectedCursor_ = static_cast<int>(snapshot.cursor - edit.remove);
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
// the normal commitImmediateDiff() path then deletes and rewrites it in place.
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
    if (hasImmediateCommitSession() || !uic_.isAtWordBeginning()) {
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

    // Establish the immediate session so commitImmediateDiff() treats the
    // rebuilt word as the existing text to rewrite.
    updateImmediateCommitSessionFromPreedit();
    FCITX_UNIKEY_DEBUG()
        << "[reedit] Rebuilt preceding word \"" << preeditStr_ << "\" ("
        << wordLen << " chars) from surrounding for VNI modifier " << sym;
    return true;
}

void UnikeyState::updateImmediateCommitSessionFromPreedit(int forcePassThroughIndex) {
    const size_t charLen = utf8::lengthValidated(preeditStr_);
    if (preeditStr_.empty() || charLen == utf8::INVALID_LENGTH) {
        clearImmediateCommitSession();
        return;
    }

    immediateCommitWord_ = preeditStr_;
    immediateCommitWordCharCount_ = charLen;
    std::vector<ImmediateCommitKeyStroke> updatedStrokes;
    if (!rebuiltImmediateReplayStrokes_.empty() &&
        keyStrokes_.size() >= rebuiltImmediateReplayKeyStrokeCount_) {
        updatedStrokes = rebuiltImmediateReplayStrokes_;
        for (size_t i = rebuiltImmediateReplayKeyStrokeCount_;
             i < keyStrokes_.size(); ++i) {
            const auto sym = keyStrokes_[i];
            const bool preservePassThrough =
                static_cast<int>(i) == forcePassThroughIndex;
            updatedStrokes.push_back(
                {sym, preservePassThrough, false, vnl_nonVnChar});
        }
        immediateCommitKeyStrokes_ = std::move(updatedStrokes);
        recordImmediateCommitSnapshot();
        return;
    }

    std::vector<KeySym> previousKeySyms;
    previousKeySyms.reserve(immediateCommitKeyStrokes_.size());
    for (const auto &stroke : immediateCommitKeyStrokes_) {
        if (!stroke.rebuiltVnChar) {
            previousKeySyms.push_back(stroke.sym);
        }
    }
    if (!immediateCommitKeyStrokes_.empty() &&
        keyStrokes_.size() >= previousKeySyms.size() &&
        std::equal(previousKeySyms.begin(), previousKeySyms.end(),
                   keyStrokes_.begin())) {
        updatedStrokes = immediateCommitKeyStrokes_;
        for (size_t i = previousKeySyms.size(); i < keyStrokes_.size(); ++i) {
            const auto sym = keyStrokes_[i];
            const bool preservePassThrough =
                static_cast<int>(i) == forcePassThroughIndex;
            updatedStrokes.push_back(
                {sym, preservePassThrough, false, vnl_nonVnChar});
        }
        immediateCommitKeyStrokes_ = std::move(updatedStrokes);
        recordImmediateCommitSnapshot();
        return;
    }

    updatedStrokes.reserve(keyStrokes_.size());
    for (size_t i = 0; i < keyStrokes_.size(); ++i) {
        const auto sym = keyStrokes_[i];
        const bool preservePassThrough =
            static_cast<int>(i) == forcePassThroughIndex ||
            (i < immediateCommitKeyStrokes_.size() &&
             !immediateCommitKeyStrokes_[i].rebuiltVnChar &&
             immediateCommitKeyStrokes_[i].sym == sym &&
             immediateCommitKeyStrokes_[i].passThrough);
        updatedStrokes.push_back(
            {sym, preservePassThrough, false, vnl_nonVnChar});
    }
    immediateCommitKeyStrokes_ = std::move(updatedStrokes);
    recordImmediateCommitSnapshot();
}

editing::Snapshot UnikeyState::editSnapshot() const {
    const auto &st = ic_->surroundingText();
    const auto flags = ic_->capabilityFlags();
    return {
        st.text(), st.cursor(), st.anchor(), expectedCursor_, st.isValid(),
        hasActiveSelection(st), flags.test(CapabilityFlag::SurroundingText),
        flags.test(CapabilityFlag::Url)};
}

void UnikeyState::observeCursor() {
    const auto snapshot = editSnapshot();
    const auto change = editing::classifyCursor(
        snapshot, clientPolicy().delayedSurrounding && immediateCommitMode(),
        hasImmediateCommitSession(), immediateCommitWord_, preeditStr_);
    if (change == editing::CursorChange::Ignore) {
        return;
    }
    if (change == editing::CursorChange::Moved &&
        (!keyStrokes_.empty() || !preeditStr_.empty() ||
         !lastImmediateWord_.empty() || hasImmediateCommitSession())) {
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

    observeCursor();

    // We try to detect Press and release of two different shift.
    // The sequence we want to detect is:
    if (keyEvent.rawKey().check(FcitxKey_Shift_L) ||
        keyEvent.rawKey().check(FcitxKey_Shift_R)) {
        // If we don't have any buffered keystrokes, there is nothing meaningful
        // to restore. Avoid arming the Shift+Shift sequence in that case.
        if (keyStrokes_.empty() && !hasImmediateCommitSession()) {
            lastShiftPressed_ = FcitxKey_None;
            return;
        }
        if (lastShiftPressed_ == FcitxKey_None) {
            lastShiftPressed_ = keyEvent.rawKey().sym();
        } else {
            // A second shift press (same or different) triggers restore.
            FCITX_UNIKEY_DEBUG() << "[keyEvent] Shift+Shift restoreKeyStrokes, preedit=\"" << preeditStr_ << "\"";
            if (restorePreeditToRawAvailableHistory()) {
                updatePreedit();
                if (immediateCommitMode()) {
                    restoreRawOnNextCommit_ = true;
                }
            }
            lastShiftPressed_ = FcitxKey_None;
            keyEvent.filterAndAccept();
            return;
        }
    } else {
        // We pressed something else, reset the state.
        lastShiftPressed_ = FcitxKey_None;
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
        FCITX_UNIKEY_DEBUG() << "[preedit] BackSpace pressed";
        if (immediateCommitMode()) {
            FCITX_UNIKEY_DEBUG() << "[preedit] BackSpace in immediate commit mode";
            if (!canRewriteImmediateCommit()) {
                expectedCursor_ = -1;
                clearImmediateCommitSession();
                reset();
                return;
            }
            if (!hasImmediateCommitSession()) {
                expectedCursor_ = -1;
                reset();
                return;
            }

            const std::string oldWord = immediateCommitWord_;
            restoreImmediateCommitSession();
            auto currentLen = utf8::lengthValidated(preeditStr_);
            if (currentLen == utf8::INVALID_LENGTH) {
                currentLen = 0;
            }

            FCITX_UNIKEY_DEBUG()
                << "[backspace] immediate-commit visible-state, currentLen="
                << currentLen << " strokes="
                << immediateCommitKeyStrokes_.size()
                << " snapshots=" << immediateCommitSnapshots_.size();

            const std::string target =
                currentLen == 0 ? std::string()
                                : removeLastUtf8Char(preeditStr_, currentLen);
            bool restoredVisibleState = restoreImmediateCommitSnapshot(target);
            if (!restoredVisibleState) {
                restoredVisibleState =
                    deriveImmediateCommitSnapshotForVisibleText(target);
            }

            if (!restoredVisibleState) {
                FCITX_UNIKEY_DEBUG()
                    << "[backspace] no known immediate state for target \""
                    << target << "\"; rewriting visible text and clearing session";
                preeditStr_ = target;
                commitImmediateDiff(oldWord, preeditStr_);
                clearImmediateCommitSession();
                reset();
                keyEvent.filterAndAccept();
                return;
            }

            FCITX_UNIKEY_DEBUG()
                << "[backspace] immediate-commit restored visible state \""
                << preeditStr_ << "\" strokes="
                << immediateCommitKeyStrokes_.size();

            commitImmediateDiff(oldWord, preeditStr_);
            updateImmediateCommitSessionFromPreedit();

            reset();
            keyEvent.filterAndAccept();
            return;
        }

        if (keyStrokes_.empty()) {
            commit();
            return;
        }

        auto currentLen = utf8::lengthValidated(preeditStr_);
        if (currentLen == utf8::INVALID_LENGTH) {
            currentLen = 0;
        }

        FCITX_UNIKEY_DEBUG() << "[backspace] preedit simulation, currentLen=" << currentLen
                             << " strokes=" << keyStrokes_.size();

        // Simulate replaying keyStrokes_, skipping element at skipIdx (-1 = skip none).
        // Used both for the single-removal search and the fallback pop loop.
        auto simulatePreeditStrokes = [&](int skipIdx) -> std::string {
            uic_.resetBuf();
            std::string result;
            for (int j = 0; j < (int)keyStrokes_.size(); j++) {
                if (j == skipIdx) continue;
                auto s = keyStrokes_[j];
                uic_.filter(s);
                applyComposition(result, uic_, *engine_->config().oc == UkConv::XUTF8,
                                 literalForKey(s));
            }
            return result;
        };

        // Prefer deleting the stroke that produces the visible text with its
        // last character removed. This handles cases where a tone modifier sits
        // after the final consonant (e.g. VNI "cán" = [c,a,n,1]: removing 'n'
        // while keeping '1' yields "cá" instead of "ca").
        bool removedForTarget = false;
        int remIdx = findStrokeForVisibleBackspace(keyStrokes_.size(),
                                                   preeditStr_,
                                                   simulatePreeditStrokes);
        if (remIdx >= 0) {
            keyStrokes_.erase(keyStrokes_.begin() + remIdx);
            removedForTarget = true;
        }

        if (!removedForTarget) {
            // Fallback: pop from back until the character count decreases.
            // Handles multi-key single-character sequences (e.g. Telex "aas" → "ấ")
            // where no single removal produces the target.
            do {
                keyStrokes_.pop_back();
                if (currentLen == 0) break;
                auto newLen = utf8::lengthValidated(simulatePreeditStrokes(-1));
                if (newLen == utf8::INVALID_LENGTH) newLen = 0;
                if (newLen < currentLen) break;
            } while (!keyStrokes_.empty());
        }

        FCITX_UNIKEY_DEBUG() << "[backspace] preedit rebuild, remaining strokes=" << keyStrokes_.size();
        uic_.resetBuf();
        preeditStr_.clear();
        for (auto s : keyStrokes_) {
            uic_.filter(s);
            syncState(s);
        }

        if (preeditStr_.empty()) {
            commit();
            keyEvent.filterAndAccept();
            return;
        }

        updatePreedit();
        keyEvent.filterAndAccept();
        return;
    }
    if (sym >= FcitxKey_KP_Multiply && sym <= FcitxKey_KP_9) {
        handleIgnoredKey();
        return;
    }
    if (sym >= FcitxKey_space && sym <= FcitxKey_asciitilde) {
        // capture ascii printable char
        FCITX_UNIKEY_DEBUG() << "[keyEvent] setCapsState shift=" << state.test(KeyState::Shift)
                             << " capsLock=" << state.test(KeyState::CapsLock);
        uic_.setCapsState(state.test(KeyState::Shift),
                          state.test(KeyState::CapsLock));

        // Re-edit support: a VNI modifier digit arriving at a word boundary with
        // no active session means the user navigated back to a committed word.
        // Rebuild that word from surrounding text so the modifier applies to it.
        tryReeditImmediateFromSurrounding(sym);

        const bool immediateCommit = allowImmediateCommitForThisKey;
        const std::string oldImmediateWord = immediateCommitWord_;
        if (immediateCommit) {
            restoreImmediateCommitSession();
        }

        if (rawAsciiRebuiltFromSurrounding_ && sym != FcitxKey_space) {
            // Any non-space printable key edits the word, so drop the deferred
            // raw-commit preference and continue normal converted composition.
            rawAsciiRebuiltFromSurrounding_ = false;
        }
        if (restoreRawOnNextCommit_ && sym != FcitxKey_space) {
            restoreRawOnNextCommit_ = false;
        }

        // process sym

        // process sym

        // auto commit block removed to fix https://github.com/fcitx/fcitx5-unikey/issues/chep1
        // (prevents premature commit of initial consonants which breaks tone placement)


        if ((*this->engine_->config().im == UkTelex ||
             *this->engine_->config().im == UkSimpleTelex2) &&
            !*this->engine_->config().process_w_at_begin &&
            uic_.isAtWordBeginning() &&
            (sym == FcitxKey_w || sym == FcitxKey_W)) {
            if (immediateCommit) {
                FCITX_UNIKEY_DEBUG() << "[preedit] W at word beginning in immediate commit mode";
                uic_.putChar(sym);
                keyStrokes_.push_back(sym);
                syncState(sym);
                commitImmediateDiff(oldImmediateWord, preeditStr_, sym);
                updateImmediateCommitSessionFromPreedit(
                    static_cast<int>(keyStrokes_.size()) - 1);
                reset();
                keyEvent.filterAndAccept();
                return;
            }
            FCITX_UNIKEY_DEBUG() << "[preedit] W at word beginning (normal mode)";
            uic_.putChar(sym);

            // Even when we are not "processing" W at the beginning of a word,
            // we should still keep it inside the IM's composition (preedit)
            // instead of letting it pass through to the application.
            // Mixing pass-through keys with preedit-managed keys would cause
            // inconsistent commits and breaks our tests' model.
            keyStrokes_.push_back(sym);
            syncState(sym);
            updatePreedit();
            keyEvent.filterAndAccept();
            return;
        }

        autoCommit_ = false;

        // Ordinary preedit space must reach UniKey for spell checking,
        // non-Vietnamese restoration and macros. Immediate text is already
        // committed. Explicit raw restoration also owns its word boundary.
        const bool restoreRaw = state.test(KeyState::Shift) ||
                                rawAsciiRebuiltFromSurrounding_ ||
                                restoreRawOnNextCommit_;
        if (sym == FcitxKey_space && (immediateCommit || restoreRaw)) {
            if (restoreRaw) {
                restorePreeditToRawKeystrokesIfAvailable();
            }
            rawAsciiRebuiltFromSurrounding_ = false;
            restoreRawOnNextCommit_ = false;
            if (immediateCommit) {
                if (restoreRaw) {
                    commitImmediateDiff(oldImmediateWord, preeditStr_);
                }
                commitStringTracked(" ");
                clearImmediateCommitSession();
                reset();
                keyEvent.filterAndAccept();
                return;
            }
            preeditStr_.append(" ");
            commit();
            keyEvent.filterAndAccept();
            return;
        }

        // shift + shift event (two different shift keys, no space)
        FCITX_UNIKEY_DEBUG() << "[keyEvent] filter sym=" << sym << " preedit=\"" << preeditStr_ << "\"";
        uic_.filter(sym);
        keyStrokes_.push_back(sym);
        // end process sym

        syncState(sym);
        FCITX_UNIKEY_DEBUG() << "[keyEvent] after filter: backs=" << uic_.backspaces()
                             << " bufChars=" << uic_.bufChars() << " preedit=\"" << preeditStr_ << "\"";

        if (immediateCommit) {
            FCITX_UNIKEY_DEBUG() << "[preedit] ImmediateCommit: applying \"" << preeditStr_ << "\"";
            commitImmediateDiff(oldImmediateWord, preeditStr_, sym);
            updateImmediateCommitSessionFromPreedit();
            reset();
            keyEvent.filterAndAccept();
            return;
        }

        // commit string: if need
        if (!preeditStr_.empty()) {
            if (preeditStr_.back() == sym && isWordBreakSym(sym)) {
                FCITX_UNIKEY_DEBUG() << "[preedit] Word break symbol detected, committing \"" << preeditStr_ << "\"";
                // If we are in modifySurroundingText mode (even if immediateCommit is disabled),
                // we should record this word to help detect stale surrounding text (e.g. in Firefox).
                if (*this->engine_->config().modifySurroundingText) {
                    // recordNextCommitAsImmediateWord_ = true;
                }
                commit();
                keyEvent.filterAndAccept();
                return;
            }
        }
        // end commit string

        updatePreedit();
        keyEvent.filterAndAccept();
        return;
    } // end capture printable char

    // non process key
    handleIgnoredKey();
}

void UnikeyState::handleIgnoredKey() {
    FCITX_UNIKEY_DEBUG() << "[handleIgnoredKey] filter(0), flushing preedit=\"" << preeditStr_ << "\"";
    uic_.filter(0);
    syncState();

    // This is not an immediate-commit keystroke. Avoid using it as a rewrite
    // source.
    recordNextCommitAsImmediateWord_ = false;

    // Since we are passing an ignored key to the application, the cursor context
    // or text content may change unpredictably. Clear immediate word tracking.
    clearImmediateCommitSession();
    lastImmediateWord_.clear();
    lastImmediateWordCharCount_ = 0;
    lastSurroundingRebuildWasStale_ = false;

    commit();
    expectedCursor_ = -1;
}

void UnikeyState::commit() {
    // For Firefox, always record commits to maintain internal state for forward typing.
    // For other apps, only record when explicitly requested.
    bool shouldRecord = recordNextCommitAsImmediateWord_;
    if (clientPolicy().delayedSurrounding && immediateCommitMode()) {
        shouldRecord = true;
    }

    if (shouldRecord) {
        recordNextCommitAsImmediateWord_ = false;

        // Strip trailing word break symbols (e.g. space) to extract the actual word.
        // The surrounding text checking logic expects the "word" part to match.
        std::string candidate = preeditStr_;
        while (!candidate.empty()) {
            unsigned char last = static_cast<unsigned char>(candidate.back());
            if (last < 0x80 && isWordBreakSym(last)) {
                candidate.pop_back();
            } else {
                break;
            }
        }

        // Only keep a safe "word" as rewrite source.
        // - Must be valid UTF-8
        // - Must not contain word-break symbols (ASCII)
        auto charLen = utf8::lengthValidated(candidate);
        bool ok = (charLen != utf8::INVALID_LENGTH);
        if (ok && !candidate.empty()) {
            for (const auto &c : candidate) {
                // Non-ASCII bytes are allowed (Vietnamese letters).
                if (static_cast<unsigned char>(c) < 0x80) {
                    if (isWordBreakSym(static_cast<unsigned char>(c))) {
                        ok = false;
                        break;
                    }
                }
            }
        }
        if (ok && !candidate.empty()) {
            lastImmediateWord_ = candidate;
            lastImmediateWordCharCount_ = static_cast<size_t>(charLen);
        } else {
            lastImmediateWord_.clear();
            lastImmediateWordCharCount_ = 0;
        }
    }

    if (!preeditStr_.empty()) {
        commitStringTracked(preeditStr_);
    }
    reset();
}

void UnikeyState::syncState(KeySym sym) {
    applyComposition(preeditStr_, uic_, *engine_->config().oc == UkConv::XUTF8,
                     literalForKey(sym));
}

void UnikeyState::updatePreedit() {
    auto &inputPanel = ic_->inputPanel();

    inputPanel.reset();

    if (!preeditStr_.empty()) {
        const auto useClientPreedit =
            ic_->capabilityFlags().test(CapabilityFlag::Preedit);
        TextFormatFlags formatFlags = TextFormatFlag::NoFlag;
        size_t cursor = preeditStr_.size();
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
        Text preedit(preeditStr_, formatFlags);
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
