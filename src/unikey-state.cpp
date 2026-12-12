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
#include "utf8.h"
#include <fcitx-utils/capabilityflags.h>
#include <fcitx-utils/key.h>
#include <fcitx-utils/textformatflags.h>
#include <fcitx-utils/utf8.h>
#include <fcitx/inputcontext.h>
#include <fcitx/inputpanel.h>
#include <fcitx/text.h>
#include <algorithm>
#include <utility>

namespace fcitx {
namespace {

bool telexToneKey(UkInputMethod method, viet::Key key) {
    return (method == UkTelex || method == UkSimpleTelex || method == UkSimpleTelex2) &&
           UnikeyComposer::isTelexToneKey(key);
}

KeySym normalizedKey(KeySym sym) {
    if (sym >= FcitxKey_KP_0 && sym <= FcitxKey_KP_9) {
        return static_cast<KeySym>(FcitxKey_0 + (sym - FcitxKey_KP_0));
    }
    return sym;
}

KeyStates textModifiers(const Key &key) {
    return key.states() & ~KeyStates{KeyState::NumLock, KeyState::CapsLock, KeyState::Repeat};
}

bool horizontalNavigation(KeySym sym) {
    return sym == FcitxKey_Left || sym == FcitxKey_Right ||
           sym == FcitxKey_Home || sym == FcitxKey_End;
}

bool isModifier(UkInputMethod method, viet::Key key) {
    return (method == UkVni && key >= '0' && key <= '9') || telexToneKey(method, key);
}

} // namespace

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

void UnikeyState::noteClientReset() {
    // Chromium's InputMethodAuraLinux suppresses asynchronous commits
    // and preedit for 100 ms after resetting a composition. A surrounding
    // deletion can still take effect, so hold the *key*, never half an edit.
    constexpr uint64_t ignoreCommitsUsec = 100000;
    if (!ic_->inputPanel().clientPreedit().empty() && clientPolicy().guardAfterReset) {
        commitsAllowedAt_ = now(CLOCK_MONOTONIC) + ignoreCommitsUsec;
    }
}

bool UnikeyState::canDeferInput() const {
    const auto policy = clientPolicy();
    return policy.guardAfterReset || markedPreeditEnabled() ||
           (policy.guardAfterBackspace && ic_->capabilityFlags().test(CapabilityFlag::SurroundingText));
}

static constexpr uint64_t nativeEditTimeout = 180000;

void UnikeyState::beginEarlyInput() {
    earlyInput_.emplace();
    earlyInput_->nativeBackspaces = nativeBackspace_ ? 1 : 0;
    earlyInput_->timer = engine_->instance()->eventLoop().addTimeEvent(
        CLOCK_MONOTONIC, commitsAllowedAt_, 1000, [this](EventSourceTime *, uint64_t) {
            commitsAllowedAt_ = 0;
            deliverEarlyInput();
            return true;
        });
    earlyInput_->timer->setOneShot();
}

bool UnikeyState::deferEarlyKey(KeyEvent &event) {
    if (!commitsAllowedAt_ || event.isRelease()) {
        return false;
    }
    const bool buffered = earlyInput_ && !earlyInput_->keys.empty();
    if (!buffered && now(CLOCK_MONOTONIC) >= commitsAllowedAt_) {
        commitsAllowedAt_ = 0;
        if (earlyInput_) {
            deliverEarlyInput();
        }
        return false;
    }
    if (!canDeferInput() || !ic_->hasFocus() ||
        ic_->capabilityFlags().testAny(CapabilityFlag::PasswordOrSensitive)) {
        if (earlyInput_ && earlyInput_->navigation) {
            commitsAllowedAt_ = 0;
        }
        earlyInput_.reset();
        return false;
    }
    const auto &raw = event.rawKey();
    const auto key = normalizedKey(raw.sym());
    const auto modifiers = textModifiers(raw);
    const bool printable = key >= FcitxKey_space && key <= FcitxKey_asciitilde &&
                           (!modifiers || modifiers == KeyState::Shift);
    const bool shift = key == FcitxKey_Shift_L || key == FcitxKey_Shift_R;
    if (!buffered && earlyInput_ && earlyInput_->navigation) {
        if (shift || (!modifiers && horizontalNavigation(key))) {
            return false;
        }
        // Ordinary typing never needs to wait for the caret.
        const bool confirmed = earlyInput_->navigation->confirmed();
        if (modifiers || !canRetoneMarkedPreedit(key) || confirmed) {
            commitsAllowedAt_ = 0;
            if (!confirmed) {
                consumeMarkedSnapshot(&*earlyInput_->navigation);
            }
            earlyInput_.reset();
            return false;
        }
    }
    if (nativeBackspace_ && !buffered && key == FcitxKey_space && !modifiers) {
        earlyInput_.reset();
        return false;
    }
    if (nativeBackspace_ && !buffered && earlyInput_ && key == FcitxKey_BackSpace &&
        !modifiers) {
        // Leave repeated Backspaces native and count the outstanding
        // deletions. The first report cannot release a later letter.
        ++earlyInput_->nativeBackspaces;
        commitsAllowedAt_ = now(CLOCK_MONOTONIC) + nativeEditTimeout;
        earlyInput_->timer->setTime(commitsAllowedAt_);
        return true;
    }
    const bool editingPrefix = buffered && (shift || (key == FcitxKey_BackSpace && !modifiers));
    if ((!printable && !editingPrefix) || (earlyInput_ && earlyInput_->keys.size() >= 64)) {
        // A shortcut or navigation must not overtake the typed prefix.
        if (earlyInput_ && (buffered || !shift)) {
            interruptEarlyInput(raw.states());
        }
        return false;
    }
    if (!earlyInput_) {
        beginEarlyInput();
        if (editSnapshot().valid) {
            earlyInput_->source = ic_->surroundingText();
        }
    }
    earlyInput_->keys.push_back(raw);
    if (!shift) {
        event.filterAndAccept();
    }
    return true;
}

void UnikeyState::interruptEarlyInput(std::optional<KeyStates> modifiers) {
    auto input = std::exchange(earlyInput_, std::nullopt);
    if (input->navigation) {
        commitsAllowedAt_ = 0;
        consumeMarkedSnapshot(&*input->navigation);
        surroundingChanged(false);
    }
    // Keep a literal prefix ahead of the shortcut. Never forward a
    // Backspace which depends on a client applying an earlier insertion.
    std::vector<Key> prefix;
    for (const auto &key : input->keys) {
        if (key.sym() == FcitxKey_BackSpace) {
            if (!prefix.empty()) {
                prefix.pop_back();
            }
        } else if (key.sym() != FcitxKey_Shift_L && key.sym() != FcitxKey_Shift_R) {
            prefix.push_back(key);
        }
    }
    // Wayland uses current modifiers when forwarding a physical keycode.
    // Avoid triggering a shortcut or changing the typed case.
    for (const auto &key : prefix) {
        if (!modifiers || *modifiers != key.states()) {
            ic_->commitString(std::string(1, static_cast<char>(normalizedKey(key.sym()))));
        } else {
            ic_->forwardKey(key);
        }
    }
}

void UnikeyState::deliverEarlyInput() {
    // Keep the timer alive through its callback. An Ozone reset cancels
    // this batch. Another native Backspace queues the remaining keys again.
    auto input = std::exchange(earlyInput_, std::nullopt);
    if (input->nativeBackspaces || (input->navigation && !input->navigation->confirmed())) {
        // A timeout can release new keys, but the old word may have
        // moved or been deleted. Never retone an unconfirmed echo.
        expectedCursor_ = -1;
        if (input->navigation) {
            consumeMarkedSnapshot(&*input->navigation);
        }
        surroundingChanged(false);
    }
    if (input->keys.empty()) {
        return;
    }
    nativeBackspace_ = false;
    for (const auto &key : input->keys) {
        if ((commitsAllowedAt_ && !nativeBackspace_) || !ic_->hasFocus() || passwordField() ||
            !canDeferInput() || ic_->capabilityFlags().test(CapabilityFlag::Sensitive)) {
            break;
        }
        KeyEvent held(ic_, key);
        keyEvent(held);
        if (!held.accepted() && key.sym() != FcitxKey_Shift_L && key.sym() != FcitxKey_Shift_R) {
            ic_->forwardKey(key);
        }
    }
}

void UnikeyState::keyEvent(KeyEvent &keyEvent) {
    if (deferEarlyKey(keyEvent)) {
        return;
    }
    if (!keyEvent.isRelease()) {
        observeDelivery();
    }
    selectComposer();
    if (!immediateCommitMode()) {
        rebuildFromSurroundingText();
    }
    // Do not let a fast subsequent keystroke overtake an unconfirmed
    // rewrite. Keep the original deadline and flush before any shortcut,
    // navigation or other unhandled input.
    constexpr size_t maxHeldKeys = 512;
    if (pending_ && pending_->following.size() < maxHeldKeys - 1 &&
        !keyEvent.isRelease() &&
        ic_->hasFocus() && verifyRewrites() && !hasActiveSelection()) {
        const auto &raw = keyEvent.rawKey();
        // Shift by itself does not change the text or end a pending
        // tone change. Keep the timer and let the next key distinguish
        // punctuation from a shortcut or a second Shift tap.
        if (lastShiftPressed_ == FcitxKey_None &&
            (raw.check(FcitxKey_Shift_L) || raw.check(FcitxKey_Shift_R))) {
            lastShiftPressed_ = raw.sym();
            return;
        }
        const auto key = normalizedKey(raw.sym());
        const bool text = key >= FcitxKey_space && key <= FcitxKey_asciitilde;
        const auto modifiers = textModifiers(raw);
        const bool hold = !modifiers ? text || key == FcitxKey_BackSpace
                                     : modifiers == KeyState::Shift && text && key != FcitxKey_space;
        const auto st = editSnapshot();
        const bool inside = caretInsidePendingWord(st);
        if (hold && (inside || !pendingSourceChanged(st))) {
            lastShiftPressed_ = FcitxKey_None;
            if (inside && !pending_->firstKeyAfterMove) {
                pending_->firstKeyAfterMove = pending_->following.size();
            }
            pending_->following += key == FcitxKey_BackSpace ? '\b' : static_cast<char>(key);
            checkPendingRewrite();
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
            clientPolicy().refreshAfterPause &&
            ic_->hasFocus() && (pending_ || editor_.history().active()) &&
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
        const auto sym = normalizedKey(keyEvent.rawKey().sym());
        if (canRetoneMarkedPreedit(sym)) {
            if (rebuildStateFromSurrounding(RebuildMode::MarkedPreedit)) {
                consumeMarkedSnapshot();
                updatePreedit();
            }
        } else {
            rebuildPreedit(sym);
        }
    }
    preedit(keyEvent, immediate);
}

// VS Code appends ordinary immediate rewrites. The native Wayland editor
// can instead transfer a marked word into preedit on a tone keystroke.
// Never relax the application's immediate-mode or privacy restrictions.
bool UnikeyState::markedPreeditEnabled() const {
    const auto &config = engine_->config();
    const auto flags = ic_->capabilityFlags();
    return *config.vsCodeSurroundingEditing && *config.modifySurroundingText &&
           !*config.immediateCommit && *config.oc == UkConv::XUTF8 &&
           ic_->program() == "com.microsoft.VSCode" && ic_->frontendName() == "wayland" &&
           flags.test(CapabilityFlag::SurroundingText) &&
           !flags.testAny(CapabilityFlag::PasswordOrSensitive) &&
           !flags.test(CapabilityFlag::Terminal) && !flags.test(CapabilityFlag::Url) &&
           !forcePreedit() && !feedback_.preeditOnly();
}

bool UnikeyState::canRetoneMarkedPreedit(KeySym sym) const {
    const auto &config = engine_->config();
    return markedPreeditEnabled() && !editor_.composing() && atBeginning() &&
           ((*config.im == UkVni && sym >= FcitxKey_0 && sym <= FcitxKey_5) ||
            telexToneKey(*config.im, sym));
}

bool UnikeyState::forcePreedit() const {
    const auto &program = ic_->program();
    const auto &apps = *engine_->config().preeditApplications;
    return !program.empty() && std::find(apps.begin(), apps.end(), program) != apps.end();
}

viet::ClientPolicy UnikeyState::clientPolicy() const {
    const auto &config = engine_->config();
    auto route = viet::ClientRoute::Other;
    const auto flags = ic_->capabilityFlags();
    if (ic_->frontendName() == "dbus" && !flags.test(CapabilityFlag::Url)) {
        route = flags.test(CapabilityFlag::SurroundingText)
                    ? viet::ClientRoute::DirectFcitx
                    : viet::ClientRoute::DirectFcitxWithoutSurrounding;
    } else if (ic_->frontendName() == "ibus" && flags.test(CapabilityFlag::SurroundingText) &&
               !flags.test(CapabilityFlag::Url)) {
        route = viet::ClientRoute::IBusBridge;
    } else if (ic_->frontendName() == "wayland" && !flags.test(CapabilityFlag::Url)) {
        route = viet::ClientRoute::WaylandText;
    }
    auto policy = viet::policyFor(ic_->program(), route,
                                  *config.libreOfficeDirectEditing && *config.immediateCommit);
    if (forcePreedit() || feedback_.preeditOnly() ||
        ic_->capabilityFlags().test(CapabilityFlag::Terminal) ||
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

void UnikeyState::reset(std::optional<EventType> cause) {
    consumedMarkedText_.reset();
    if ((earlyInput_ && earlyInput_->navigation) ||
        (nativeBackspace_ && !clientPolicy().guardAfterReset)) {
        commitsAllowedAt_ = 0;
    }
    earlyInput_.reset();
    nativeBackspace_ = false;
    replacementCommit_.clear();
    // Moving from a page field to the address bar can disable and re-enable
    // text input immediately after Ctrl+L. Allow that one local handoff.
    const bool handoffPending = firefoxLocationHandoffUntil_ &&
                                now(CLOCK_MONOTONIC) <= firefoxLocationHandoffUntil_;
    if (handoffPending && cause == EventType::InputContextFocusOut &&
        firefoxLocation_ == FirefoxLocation::Shortcut) {
        firefoxLocation_ = FirefoxLocation::FocusHandoff;
    } else if (handoffPending && cause == EventType::InputContextReset &&
               firefoxLocation_ == FirefoxLocation::FocusHandoff) {
        firefoxLocation_ = FirefoxLocation::Shortcut;
        firefoxLocationHandoffUntil_ = 0;
    } else {
        firefoxLocation_ = FirefoxLocation::None;
        firefoxLocationHandoffUntil_ = 0;
    }
    if (cause != EventType::InputContextReset) {
        selectionPending_ = false;
    }
    previousSource_.clear();
    wordContext_.reset();
    pending_.reset();
    FCITX_UNIKEY_DEBUG() << "[reset] clearing preedit";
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
    replacementCommit_.clear();
    previousSource_.clear();
    wordContext_.reset();
    pending_.reset();
    initialPrefixBytes_ = 0;
    editor_.clearHistory();
    if (firefoxLocation_ == FirefoxLocation::Word) {
        firefoxLocation_ = FirefoxLocation::None;
    }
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
    provisionalCursor_ = false;
    wordConfirmed_ = false;
}

bool UnikeyState::hasActiveSelection(const SurroundingText &st) {
    return st.isValid() &&
           (st.cursor() != st.anchor() || !st.selectedText().empty());
}

bool UnikeyState::hasActiveSelection() const {
    return surroundingCurrent_ && hasActiveSelection(ic_->surroundingText());
}

bool UnikeyState::passwordField() const {
    return passwordWithoutHint_ || ic_->capabilityFlags().test(CapabilityFlag::Password);
}

void UnikeyState::capabilitiesChanged(CapabilityFlags old, CapabilityFlags flags) {
    if (nativeBackspace_ && clientPolicy().guardAfterBackspace &&
        !flags.test(CapabilityFlag::SurroundingText)) {
        // A new field can reuse the context without a focus event.
        earlyInput_.reset();
        nativeBackspace_ = false;
        commitsAllowedAt_ = 0;
        surroundingChanged(false);
    }
    if (consumedMarkedText_ && !markedPreeditEnabled()) {
        consumedMarkedText_.reset();
    }
    if (earlyInput_ && earlyInput_->navigation && !markedPreeditEnabled()) {
        commitsAllowedAt_ = 0;
        earlyInput_.reset();
    }
    if (flags.test(CapabilityFlag::Url)) {
        earlyInput_.reset();
    }
    // Electron 43 can disable and enable text-input-v3 on the first
    // password keystroke, dropping content_type. The same Fcitx context
    // then has only transport flags until the next explicit field hint.
    const CapabilityFlags transport{CapabilityFlag::Preedit, CapabilityFlag::FormattedPreedit,
                                    CapabilityFlag::ClientUnfocusCommit,
                                    CapabilityFlag::SurroundingText};
    const bool wasWithoutHint = passwordWithoutHint_;
    passwordWithoutHint_ = (wasWithoutHint || old.test(CapabilityFlag::Password)) &&
                           !(flags & ~transport) && ic_->frontendName() == "wayland" &&
                           (ic_->program() == "electron" || ic_->program() == "Electron");
    if (passwordWithoutHint_ == wasWithoutHint &&
        (old & CapabilityFlag::PasswordOrSensitive) == (flags & CapabilityFlag::PasswordOrSensitive)) {
        return;
    }
    surroundingChanged(false);
    resetDelivery();
    clearImmediateCommitHistory();
    reset();
}

// A report can acknowledge several native keys at once. Only text
// removed immediately before the caret (or the selected range) counts.
// A zero count means the caret and document arrived separately.
static std::optional<size_t> nativeDeletions(const SurroundingText &source,
                                             const viet::Snapshot &st, size_t pending) {
    const auto start = std::min(source.cursor(), source.anchor());
    const auto end = std::max(source.cursor(), source.anchor());
    if (!st.valid || st.selected || !pending) {
        return std::nullopt;
    }
    const auto before = std::string_view(source.text());
    const auto oldLength = viet::utf8::lengthValidated(before);
    const auto newLength = viet::utf8::lengthValidated(st.text);
    if (oldLength == viet::utf8::INVALID_LENGTH || newLength == viet::utf8::INVALID_LENGTH ||
        oldLength < end || newLength < oldLength - end) {
        return std::nullopt;
    }
    const size_t caret = newLength - (oldLength - end);
    const size_t position = before == st.text ? st.cursor : caret;
    if (position >= end || position > start || start - position + (start != end) > pending) {
        return std::nullopt;
    }
    if (before == st.text) {
        return 0; // Caret first.
    }
    const auto offset = viet::utf8::byteOffset(st.text, caret);
    if (!viet::utf8::sameTextWithNormalizedSpaces(
            before.substr(0, viet::utf8::byteOffset(before, caret)), st.text.substr(0, offset)) ||
        !viet::utf8::sameTextWithNormalizedSpaces(
            before.substr(viet::utf8::byteOffset(before, end)), st.text.substr(offset))) {
        return std::nullopt;
    }
    if (st.cursor != caret) {
        return st.cursor == source.cursor() ? std::optional<size_t>{0} : std::nullopt;
    }
    return start - caret + (start != end);
}

// Firefox may report "can" -> "c" -> "cá" for the rewrite to "cán"
// followed by a native Backspace. The projected word is used only to
// recognize the client's report, never as a source for a deletion.
std::optional<UnikeyState::BackspaceRewrite> UnikeyState::backspaceRewrite() const {
    if (!wordContext_ || !wordContext_->rewrite || previousSource_.empty()) {
        return std::nullopt;
    }
    const auto &ctx = *wordContext_;
    const auto &word = editor_.history().word();
    const auto st = editSnapshot();
    if (!st.valid || st.selected || st.url || word.empty() || st.expectedCursor < 0 ||
        ctx.start + utf8::length(word) != static_cast<size_t>(st.expectedCursor)) {
        return std::nullopt;
    }
    const auto [start, end] = *ctx.rewrite;
    const auto reported = ctx.reportedWord(st.text, ctx.start);
    if (!reported || end > static_cast<size_t>(st.expectedCursor)) {
        return std::nullopt;
    }
    const auto caret = ctx.start + utf8::length(*reported);
    const bool before = *reported == previousSource_ && (st.cursor == caret || st.cursor == start);
    const bool removed = st.cursor == start && caret == start && word.starts_with(*reported);
    if (!before && !removed) {
        return std::nullopt;
    }
    BackspaceRewrite rewrite{{}, *ctx.rewrite};
    rewrite.result.setText(ctx.prefix + word + ctx.suffix, st.expectedCursor, st.expectedCursor);
    return rewrite;
}

std::optional<size_t> UnikeyState::EarlyInput::observeBackspace(const viet::Snapshot &st) {
    if (!source || !nativeBackspaces) {
        return std::nullopt;
    }
    if (rewrite && st.valid && !st.selected) {
        const auto &result = rewrite->result;
        const auto [start, end] = rewrite->range;
        // The caret, removal and insertion of the preceding edit can
        // arrive separately. None acknowledges a native key by itself.
        if (st.cursor == result.cursor() &&
            viet::utf8::sameTextWithNormalizedSpaces(st.text, result.text())) {
            source = std::move(rewrite->result);
            rewrite.reset();
            return 0;
        }
        if ((st.cursor == start || st.cursor == source->cursor()) &&
            viet::utf8::sameTextWithNormalizedSpaces(st.text, source->text())) {
            return 0;
        }
        // "c" can be the removal half of ca -> cá, and "cá" can
        // precede an unreported append of n. Wait for the complete
        // spelling before treating either ambiguous echo as Backspace.
        const auto limit = std::max(nativeBackspaces, result.cursor() - start);
        const auto count = nativeDeletions(result, st, limit);
        if (count && (st.cursor == start || st.cursor >= end)) {
            return 0;
        }
        return count && *count <= nativeBackspaces ? count : std::nullopt;
    }
    return nativeDeletions(*source, st, nativeBackspaces);
}

// On direct D-Bus the first report can arrive after both appends and
// a tone key. A single matching echo might be stale. Learn the caret
// from a proper prefix, then require monotonic progress to the full
// source. A different first report leaves the literal fallback intact.
void UnikeyState::observeInitialPrefix() {
    if (!initialPrefixBytes_ || (expectedCursor_ >= 0 && !*initialPrefixBytes_) ||
        ic_->frontendName() != "dbus" || !verifyRewrites()) {
        return;
    }
    const auto &word = pending_ ? pending_->before : editor_.history().word();
    if (word.empty()) {
        return;
    }
    const auto st = editSnapshot();
    const bool prefix = st.valid && st.surrounding && !st.selected && !st.url &&
                        !st.text.empty() && st.cursor == st.anchor &&
                        word.starts_with(st.text) &&
                        st.cursor == viet::utf8::lengthValidated(st.text);
    if (*initialPrefixBytes_) {
        if (!prefix || st.text.size() < *initialPrefixBytes_) {
            clearImmediateCommitHistory();
            return;
        }
    } else if (prefix && st.text.size() < word.size() && !wordContext_) {
        expectedCursor_ = static_cast<int>(utf8::length(word));
        wordContext_ = WordContext{0, {}, {}};
    } else {
        initialPrefixBytes_.reset();
        return;
    }
    if (word.size() == st.text.size()) {
        initialPrefixBytes_.reset();
    } else {
        initialPrefixBytes_ = st.text.size();
    }
}

void UnikeyState::surroundingChanged(bool current) {
    current = current && !passwordField() && !ic_->capabilityFlags().test(CapabilityFlag::Sensitive);
    if (current && consumedMarkedText_) {
        const auto &st = ic_->surroundingText();
        if (!st.isValid() || st.text() == *consumedMarkedText_) {
            return;
        }
        consumedMarkedText_.reset();
    }
    surroundingCurrent_ = current;
    mayRebuildStateFromSurroundingText_ = current;
    if (earlyInput_ && earlyInput_->navigation) {
        observeMarkedNavigation();
    } else if (earlyInput_) {
        // Mouse moves and in-place field changes can happen without reset.
        const auto st = editSnapshot();
        const auto &source = earlyInput_->source;
        const auto deletions = nativeBackspace_ ? earlyInput_->observeBackspace(st) : std::nullopt;
        if (deletions) {
            if (*deletions) {
                earlyInput_->source = ic_->surroundingText();
                earlyInput_->rewrite.reset();
                earlyInput_->nativeBackspaces -= *deletions;
            }
            if (!earlyInput_->nativeBackspaces) {
                if (earlyInput_->keys.empty()) {
                    commitsAllowedAt_ = 0;
                    earlyInput_.reset();
                } else {
                    // Leave the report callback before committing new input.
                    earlyInput_->timer->setNextInterval(0);
                }
            }
        } else if (!current || (source && (!st.valid || source->text() != st.text))) {
            earlyInput_.reset();
        } else if (source && (source->cursor() != st.cursor || source->anchor() != st.anchor)) {
            // An initial caret correction may arrive after the first letter.
            // Only an ordinary new word can follow it, never a retone or edit.
            const auto letters = [this](const Key &key) {
                const auto sym = key.sym();
                return ((sym >= FcitxKey_a && sym <= FcitxKey_z) ||
                        (sym >= FcitxKey_A && sym <= FcitxKey_Z)) &&
                       !telexToneKey(*engine_->config().im, sym);
            };
            if (st.selected || source->cursor() != source->anchor() ||
                !std::all_of(earlyInput_->keys.begin(), earlyInput_->keys.end(), letters)) {
                earlyInput_.reset();
            } else {
                earlyInput_->source = ic_->surroundingText();
            }
        } else if (!source && st.valid) {
            earlyInput_->source = ic_->surroundingText();
        }
    }
    FCITX_UNIKEY_DEBUG() << "[surrounding] current=" << current
                         << " valid=" << (current && ic_->surroundingText().isValid());
    observeInitialPrefix();
    if (current) {
        if (!replacementCommit_.empty()) {
            // Firefox can echo fragments of the old selection long after
            // committing preedit. Only resume direct input at a caret
            // following our actual replacement (including its delimiter).
            const auto st = editSnapshot();
            if (viet::confirmsReplacement(st, replacementCommit_)) {
                replacementCommit_.clear();
                expectedCursor_ = static_cast<int>(st.cursor);
                provisionalCursor_ = false;
            }
        }
        if (editor_.history().active() && !pending_) {
            auto st = editSnapshot();
            if (st.expectedCursor < 0) {
                st.expectedCursor = static_cast<int>(st.cursor);
            }
            if (viet::confirmsWord(st, editor_.history().word())) {
                // A replacement field can contain the same word at the
                // same offset. It must not inherit Telex shape keys or
                // raw keystroke history from a different document.
                if (wordContext_ && wordContext_->reportedWord(st.text, wordContext_->start) !=
                                        editor_.history().word()) {
                    clearImmediateCommitHistory();
                    reset();
                } else {
                    wordConfirmed_ = true;
                    expectedCursor_ = st.expectedCursor;
                }
            } else if (!previousSource_.empty() && st.valid && !st.selected && !st.url &&
                       expectedCursor_ > 0 && st.cursor == static_cast<size_t>(expectedCursor_) &&
                       !viet::confirmsWord(st, previousSource_)) {
                // A rewrite with a confirmed source can still elicit the old
                // spelling. A third spelling at the predicted caret means we
                // can no longer use that history, even before acknowledgment.
                clearImmediateCommitHistory();
                reset();
            }
        }
        checkPendingRewrite();
    }
}

bool UnikeyState::canRewriteImmediateCommit() const {
    return ic_->capabilityFlags().test(CapabilityFlag::SurroundingText) &&
           !clientPolicy().preeditOnly && !hasActiveSelection();
}

bool UnikeyState::verifyRewrites() const {
    return clientPolicy().verifyRewrites && immediateCommitMode();
}

// Locate the part the client has reported between the two unchanged
// sides of a word. Character offsets remain stable when Firefox changes
// a trailing space to NBSP and back in contenteditable.
std::optional<std::string_view> UnikeyState::WordContext::reportedWord(
    std::string_view text, size_t wordStart) const {
    const auto length = viet::utf8::lengthValidated(text);
    const auto after = utf8::length(suffix);
    if (wordStart > start || length == viet::utf8::INVALID_LENGTH || length < wordStart + after) {
        return std::nullopt;
    }
    const auto begin = viet::utf8::byteOffset(text, wordStart);
    const auto end = viet::utf8::byteOffset(text, length - after);
    const auto prefixLength = wordStart == start ? prefix.size() : viet::utf8::byteOffset(prefix, wordStart);
    const auto before = std::string_view(prefix).substr(0, prefixLength);
    if (!viet::utf8::sameTextWithNormalizedSpaces(text.substr(0, begin), before) ||
        !viet::utf8::sameTextWithNormalizedSpaces(text.substr(end), suffix)) {
        return std::nullopt;
    }
    return text.substr(begin, end - begin);
}

bool UnikeyState::WordContext::matchesEarlierPrefix(const viet::Snapshot &st, int cursor,
                                                   std::string_view source) const {
    // The source can end at the new word's start when a shortening edit
    // folds the following delimiter and word into the same commit.
    if (source.empty() || cursor < 0 || static_cast<size_t>(cursor) > start) {
        return false;
    }
    const auto length = utf8::length(source);
    if (length > static_cast<size_t>(cursor)) {
        return false;
    }
    const auto earlierStart = cursor - length;
    const auto reported = reportedWord(st.text, earlierStart);
    return reported && source.starts_with(*reported) && st.cursor >= earlierStart &&
           st.cursor <= earlierStart + utf8::length(*reported);
}

// A buffered rewrite can finish one word and start another in one
// commit. If it ends at a delimiter, keep the projected boundary too.
// A stale report of "cáf" has the same caret as the corrected "cà ".
void UnikeyState::rememberWordContext(const viet::Snapshot &st, const viet::Edit &edit) {
    wordContext_.reset();
    const auto &word = editor_.history().word();
    // Firefox can change the completion after the caret on every commit.
    // The typed source and caret are still checked before a rewrite.
    if (firefoxLocation_ == FirefoxLocation::Word ||
        (word.empty() && (previousSource_.empty() || edit.insert.empty())) ||
        edit.action != viet::Action::Commit || !st.valid || st.selected ||
        st.expectedCursor < 0 || st.cursor != static_cast<size_t>(st.expectedCursor) ||
        edit.remove > st.cursor) {
        return;
    }
    const auto length = viet::utf8::lengthValidated(st.text);
    if (length == viet::utf8::INVALID_LENGTH || st.cursor > length) {
        return;
    }
    std::string prefix(st.text.substr(0, viet::utf8::byteOffset(st.text, st.cursor - edit.remove)));
    prefix += edit.insert;
    if (!prefix.ends_with(word)) {
        return;
    }
    prefix.resize(prefix.size() - word.size());
    wordContext_ = WordContext{utf8::length(prefix), std::move(prefix),
                               std::string(st.text.substr(viet::utf8::byteOffset(st.text, st.cursor)))};
    if (edit.remove && !edit.insert.empty() && st.cursor - edit.remove >= wordContext_->start) {
        const auto start = st.cursor - edit.remove;
        wordContext_->rewrite = RewriteRange{start, start + utf8::length(edit.insert)};
    }
}

void UnikeyState::beginPendingRewrite(const viet::Snapshot &st, PendingRewrite held) {
    if (wordContext_ && (st.expectedCursor < 0 ||
        wordContext_->start + utf8::length(held.before) != static_cast<size_t>(st.expectedCursor))) {
        wordContext_.reset();
    }
    pending_ = std::move(held);
    scheduleSurroundingRefresh();
    if (clientPolicy().refreshAfterPause) {
        ic_->commitString("");
    }
}

bool UnikeyState::pendingSourceChanged(const viet::Snapshot &st) const {
    if (viet::classifyCursor(st, true, true, pending_->before, {}) == viet::CursorChange::Moved) {
        return true;
    }
    // A replacement field can reuse the exact same caret offset. A repeated
    // source or an echo of our appended literal still permits waiting. Only
    // a match for the entire source can authorize the eventual rewrite.
    return st.valid && st.expectedCursor > 0 && st.cursor == static_cast<size_t>(st.expectedCursor) &&
           !viet::confirmsWord(st, pending_->before) && !viet::confirmsWord(st, previousSource_) &&
           !viet::confirmsWord(st, pending_->appended);
}

// Text and caret can arrive in different Wayland updates. Recognize the
// complete word at its predicted position, without treating the mismatched
// caret as permission to delete anything.
bool UnikeyState::caretInsidePendingWord(viet::Snapshot st) const {
    if (st.expectedCursor <= 0 || st.selected || st.cursor != st.anchor ||
        st.cursor >= static_cast<size_t>(st.expectedCursor) ||
        st.expectedCursor - st.cursor > utf8::length(pending_->before)) {
        return false;
    }
    st.cursor = st.anchor = st.expectedCursor;
    return viet::confirmsWord(st, pending_->before);
}

// Firefox can coalesce the delete and insert of a same-length tone
// change. Even after a refresh it may report the old spelling while a
// deletion is still in flight. Append the user's literal key once. Its
// new caret offset lets us verify the *actual* spelling before deleting.
void UnikeyState::appendPendingKey(const viet::Snapshot &snapshot) {
    auto &held = *pending_;
    const auto &target = held.literal ? editor_.history().word() : held.edit.insert;
    if (!viet::canAppendLiteral(snapshot, previousSource_, held.before, target,
                                held.literal && isModifier(*engine_->config().im, held.literal))) {
        return;
    }
    // For Shift+Shift only the missing suffix of the raw spelling is
    // eligible. No placeholder or other untyped character is sent.
    const auto suffix = held.literal ? std::string(1, held.literal)
                                     : target.substr(previousSource_.size());
    // Retain the previous spelling to recognize reordered reports until
    // the newly appended suffix is acknowledged at its longer position.
    held.appended = suffix;
    held.before += suffix;
    held.edit.remove += utf8::length(suffix);
    held.literal = 0;
    commitStringTracked(suffix);
}

// Hold the edit until the host acknowledges its source. No text is
// removed while waiting. Resolve before passing any later key to the client.
void UnikeyState::checkPendingRewrite(bool final) {
    const auto st = editSnapshot();
    if (provisionalCursor_ && viet::confirmsWord(st, editor_.history().word())) {
        provisionalCursor_ = false;
    }
    if (!previousSource_.empty() && viet::confirmsWord(st, editor_.history().word())) {
        previousSource_.clear();
    }
    if (!pending_) {
        return;
    }
    const bool active = ic_->hasFocus() && verifyRewrites() && !st.selected;
    const bool confirmed = active && viet::confirmsWord(st, pending_->before);
    const bool inside = active && caretInsidePendingWord(st);
    const bool changed = active && !confirmed && pendingSourceChanged(st);
    if (inside && !wordContext_) {
        const auto start = st.expectedCursor - utf8::length(pending_->before);
        wordContext_ = WordContext{
            start, std::string(st.text.substr(0, viet::utf8::byteOffset(st.text, start))),
            std::string(st.text.substr(viet::utf8::byteOffset(st.text, st.expectedCursor)))};
    }
    bool prefix = false;
    if (active && wordContext_ && st.valid && !st.text.empty()) {
        const auto word = wordContext_->reportedWord(st.text, wordContext_->start);
        if (word) {
            prefix = pending_->before.starts_with(*word) &&
                     st.cursor >= wordContext_->start &&
                     st.cursor <= wordContext_->start + utf8::length(*word);
        }
        // A folded edit can span a boundary. The acknowledged source of
        // that edit may still be visible, before the new word's start.
        // The unchanged text on both sides must still match.
        const bool priorWord = !word &&
            wordContext_->matchesEarlierPrefix(st, previousCursor_, previousSource_);
        // Revoke a pending edit as soon as a replacement is reported.
        // A matching stale report must never revive it in another field.
        if ((!word && !priorWord) ||
            (word && !pending_->before.starts_with(*word) && !previousSource_.starts_with(*word) &&
             !viet::confirmsWord(st, pending_->appended))) {
            FCITX_UNIKEY_DEBUG() << "[pending] cancelled outsideWord=" << !word
                                 << " start=" << wordContext_->start << " cursor=" << st.cursor
                                 << " expected=" << st.expectedCursor;
            clearImmediateCommitHistory();
            return;
        }
    }
    if (changed && st.expectedCursor > 0 && st.cursor == static_cast<size_t>(st.expectedCursor)) {
        clearImmediateCommitHistory();
        return;
    }
    bool atMovedCaret = false;
    if (active && !confirmed && (changed || pending_->firstKeyAfterMove)) {
        if (!final) {
            return;
        }
        // A persistent move within the original word admits only the new
        // keystrokes at that location. Never replay the old edit there.
        if (!pending_->firstKeyAfterMove || (!inside && !prefix)) {
            clearImmediateCommitHistory();
            return;
        }
        pending_->literal = 0;
        pending_->following.erase(0, *pending_->firstKeyAfterMove);
        atMovedCaret = true;
    }
    FCITX_UNIKEY_DEBUG() << "[pending] final=" << final << " active=" << active
                         << " cursor=" << st.cursor << " expected=" << st.expectedCursor
                         << " source=" << pending_->before
                         << " matches=" << viet::confirmsWord(st, pending_->before);
    if (!confirmed && !final && active) {
        if (clientPolicy().refreshAfterPause && pending_->appended.empty() &&
            viet::confirmsWord(st, previousSource_)) {
            appendPendingKey(st);
        }
        return;
    }
    auto pending = std::move(*pending_);
    pending_.reset();
    if (confirmed) {
        provisionalCursor_ = false;
        previousSource_ = pending.before;
        previousCursor_ = st.expectedCursor;
        if (auto edit = editor_.finishRewrite({clientPolicy(), st, true, true},
                                               pending.before, pending.edit, pending.following)) {
            rememberWordContext(st, *edit);
            feedback_.sent(st, pending.before, *edit);
            execute(*edit, st.cursor);
            return;
        }
    }
    clearImmediateCommitHistory();
    if (active && (pending.literal || !pending.following.empty())) {
        // A timeout cannot authorize a deletion. Backspace can still undo
        // buffered input without touching any text already in the field.
        std::string fallback;
        if (pending.literal) {
            fallback += pending.literal;
        }
        for (const char key : pending.following) {
            if (key != '\b') {
                fallback += key;
            } else if (!fallback.empty()) {
                fallback.pop_back();
            } else if (atMovedCaret) {
                // This is the user's own Backspace at the reported move,
                // never a generated deletion to apply the abandoned edit.
                ic_->forwardKey(Key(FcitxKey_BackSpace));
                ic_->forwardKey(Key(FcitxKey_BackSpace), true);
            }
        }
        if (!fallback.empty()) {
            commitStringTracked(fallback);
        }
    }
}

// Firefox can keep reporting the state preceding an IME edit. A release
// requests fresh text during typing. The timer covers held keys.
void UnikeyState::scheduleSurroundingRefresh() {
    if (!verifyRewrites() || (!pending_ && !clientPolicy().refreshAfterPause)) {
        return;
    }
    constexpr uint64_t pauseUsec = 45000;
    surroundingRefresh_ = engine_->instance()->eventLoop().addTimeEvent(
        CLOCK_MONOTONIC, now(CLOCK_MONOTONIC) + pauseUsec, 1000,
        [this, refreshes = 0](EventSourceTime *timer, uint64_t) mutable {
            // Firefox may expose the old spelling even after a same-length
            // tone change. Request fresh feedback while the gesture
            // is still current. A timer never authorizes a deletion.
            // A burst can outlast a single key's 180 ms window. Allow
            // three more requests, still bounded from the first key.
            if (pending_ && refreshes < (pending_->following.empty() ? 3 : 6) &&
                ic_->hasFocus() && canRewriteImmediateCommit()) {
                ++refreshes;
                timer->setNextInterval(pauseUsec);
                timer->setOneShot();
                if (clientPolicy().refreshAfterPause) {
                    ic_->commitString("");
                }
            } else if (pending_) {
                // Resolving may schedule a new timer. Keep this source alive
                // until the callback returns.
                auto source = std::move(surroundingRefresh_);
                checkPendingRewrite(true);
            } else if (clientPolicy().refreshAfterPause &&
                       ic_->hasFocus() && editor_.history().active() &&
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
    const bool verify = immediate && verifyRewrites();
    auto prior = snapshot;
    prior.expectedCursor = previousCursor_;
    const bool reportsPreviousSource = verify && viet::confirmsWord(prior, previousSource_);
    const bool reuseBoundary = wordContext_ && before.empty() && reportsPreviousSource &&
                               snapshot.expectedCursor == previousCursor_ &&
                               wordContext_->start == snapshot.cursor;
    if (before.empty() && !reuseBoundary) {
        initialPrefixBytes_ = 0;
        wordContext_.reset();
    }
    if (event.type == viet::EventType::Restore) {
        FCITX_UNIKEY_DEBUG() << "[restore] cursor=" << snapshot.cursor
                             << " expected=" << snapshot.expectedCursor
                             << " selected=" << snapshot.selected
                             << " matches=" << viet::confirmsWord(snapshot, before);
        if (!before.empty() && verifyRewrites() && !snapshot.selected &&
            !viet::confirmsWord(snapshot, before)) {
            auto raw = editor_.takeRawWord();
            if (!raw) {
                return true;
            }
            beginPendingRewrite(snapshot, {before, {viet::Action::Commit, utf8::length(before),
                                                    std::move(*raw)}, 0, {}});
            return true;
        }
    }
    const auto policy = clientPolicy();
    const bool bareClientCommit = !immediate && policy.preeditNewWords && !panelForSelection_ &&
                                  ic_->capabilityFlags().test(CapabilityFlag::Preedit) &&
                                  !editor_.composing();
    const auto result = editor_.handle(event, {policy, snapshot, immediate, verify});
    if (firefoxLocation_ == FirefoxLocation::Word && !editor_.history().active()) {
        firefoxLocation_ = FirefoxLocation::None;
    }
    const bool boundaryPreedit =
        bareClientCommit && event.type == viet::EventType::Text && result.consumed &&
        result.edits.size() == 1 && result.edits.front().action == viet::Action::Commit &&
        result.edits.front().remove == 0 && result.edits.front().insert.size() == 1 &&
        static_cast<unsigned char>(result.edits.front().insert.front()) == event.key;
    if (boundaryPreedit) {
        // A bare boundary commit can reset Firefox GTK's next preedit or
        // disappear between two preedits on Electron Wayland.
        Text preedit(result.edits.front().insert, TextFormatFlag::DontCommit);
        preedit.setCursor(1);
        ic_->inputPanel().setClientPreedit(std::move(preedit));
        ic_->updatePreedit();
    }
    auto previous = std::move(previousSource_);
    previousSource_.clear();
    for (const auto &edit : result.edits) {
        if (!ic_->capabilityFlags().testAny(CapabilityFlag::PasswordOrSensitive)) {
            FCITX_UNIKEY_DEBUG() << "[edit] valid=" << snapshot.valid
                                 << " cursor=" << snapshot.cursor
                                 << " expected=" << snapshot.expectedCursor
                                 << " before=" << before << " after=" << editor_.history().word()
                                 << " remove=" << edit.remove << " insert=" << edit.insert;
        }
        if (edit.remove && event.type == viet::EventType::Text &&
            event.key != ' ' && !snapshot.selected && verifyRewrites() &&
            !viet::confirmsWord(snapshot, before)) {
            previousSource_ = std::move(previous);
            beginPendingRewrite(snapshot, {before, edit, static_cast<char>(event.key), {}});
        } else {
            if (edit.remove && event.type == viet::EventType::Text &&
                viet::confirmsWord(snapshot, before)) {
                previousSource_ = before;
                previousCursor_ = snapshot.expectedCursor;
            } else if (!previous.empty() && !edit.remove && !before.empty() &&
                       editor_.history().word().starts_with(before) &&
                       !viet::confirmsWord(snapshot, before)) {
                // Firefox can still report the pre-rewrite spelling after
                // we append a consonant and start the next tone change.
                previousSource_ = std::move(previous);
            }
            if (reportsPreviousSource && !before.empty() && !editor_.history().active() &&
                !edit.remove && wordContext_ && previousCursor_ > snapshot.expectedCursor &&
                wordContext_->start + utf8::length(before) == static_cast<size_t>(snapshot.expectedCursor) &&
                wordContext_->reportedWord(snapshot.text, wordContext_->start) == previous) {
                // A report before a shortening rewrite can have the same
                // caret as the rewritten word plus a delimiter. Carry the
                // known prefix through that delimiter to anchor the next word.
                wordContext_->prefix += before + edit.insert;
                wordContext_->start = utf8::length(wordContext_->prefix);
                previousSource_ = std::move(previous);
            } else if (reuseBoundary && editor_.history().active()) {
                // Until the first letter is acknowledged, the last report
                // can still refer to the spelling before the delimiter.
                previousSource_ = std::move(previous);
            } else if (verify && (before.empty() || viet::confirmsWord(snapshot, before))) {
                rememberWordContext(snapshot, edit);
            }
            feedback_.sent(snapshot, before, edit);
            if (!immediate && event.type == viet::EventType::Text && immediateCommitMode() &&
                !policy.preeditNewWords && !edit.insert.empty()) {
                replacementCommit_ = edit.insert;
            }
            execute(edit, snapshot.cursor);
        }
    }
    if (result.refreshPreedit) {
        if (!editor_.composing()) {
            rawAsciiRebuiltFromSurrounding_ = false;
        }
        if (boundaryPreedit && ic_->frontendName() == "dbus") {
            // The D-Bus frontend reads the current panel when delivering its
            // queued updates. Keep the boundary visible through this key event.
            boundaryPreeditClear_ = engine_->instance()->eventLoop().addDeferEvent(
                [this](EventSource *) {
                    const auto event = std::move(boundaryPreeditClear_);
                    updatePreedit();
                    return true;
                });
        } else {
            updatePreedit();
        }
    }
    return result.consumed;
}

void UnikeyState::execute(const viet::Edit &edit, size_t cursor) {
    if (edit.action == viet::Action::Decline) {
        return;
    }
    wordConfirmed_ = false;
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

// At a word boundary the previous word may live only in the application.
// Forward typing uses our existing strokes and never adopts an external word.
bool UnikeyState::tryReeditImmediateFromSurrounding(KeySym sym) {
    if (!immediateCommitMode() || !canRewriteImmediateCommit() ||
        editor_.history().active() || !atBeginning()) {
        return false;
    }
    // A report preceding the last space still names the previous word.
    // A Telex tone letter here may be the first letter of the new word.
    const auto snapshot = editSnapshot();
    if (!snapshot.valid ||
        (snapshot.expectedCursor >= 0 &&
         snapshot.cursor != static_cast<size_t>(snapshot.expectedCursor))) {
        return false;
    }
    const auto method = *engine_->config().im;
    const bool vni = method == UkVni && sym >= FcitxKey_0 && sym <= FcitxKey_9;
    const bool telex = telexToneKey(method, sym) &&
                       !ic_->capabilityFlags().test(CapabilityFlag::Url);
    if (!vni && !telex) {
        return false;
    }

    const auto mode = vni ? RebuildMode::VniEdit : RebuildMode::TelexEdit;
    const size_t wordLen = rebuildStateFromSurrounding(mode);
    if (!wordLen) {
        return false;
    }
    FCITX_UNIKEY_DEBUG() << "[reedit] Adopted " << wordLen << " characters";
    return true;
}

viet::Snapshot UnikeyState::editSnapshot() const {
    const auto &st = ic_->surroundingText();
    const auto flags = ic_->capabilityFlags();
    if (!surroundingCurrent_ || flags.testAny(CapabilityFlag::PasswordOrSensitive)) {
        return {{}, 0, 0, expectedCursor_, false, false,
                flags.test(CapabilityFlag::SurroundingText),
                flags.test(CapabilityFlag::Url)};
    }
    return {
        st.text(), st.cursor(), st.anchor(), expectedCursor_, st.isValid(),
        hasActiveSelection(st), flags.test(CapabilityFlag::SurroundingText),
        flags.test(CapabilityFlag::Url)};
}

void UnikeyState::observeCursor() {
    const auto snapshot = editSnapshot();
    // A cached report can outlive the client's surrounding-text capability.
    if (!snapshot.surrounding) {
        return;
    }
    if (!previousSource_.empty() && !wordConfirmed_ &&
        previousCursor_ > snapshot.expectedCursor && verifyRewrites()) {
        // A report from just before a shortening edit still includes the
        // literal key. It cannot establish a new, longer caret position.
        auto previous = snapshot;
        previous.expectedCursor = previousCursor_;
        if (viet::confirmsWord(previous, previousSource_)) {
            return;
        }
    }
    auto change = viet::classifyCursor(
        snapshot, clientPolicy().delayedSurrounding && immediateCommitMode(),
        editor_.history().active(), editor_.history().word(), editor_.preedit(),
        provisionalCursor_);
    // A client may replace a word in place without moving the caret. Once
    // it has acknowledged our spelling, the next conflicting report is
    // evidence of an external edit. Clients which never acknowledged it
    // can still be reporting the old document while we type.
    if (wordConfirmed_ && snapshot.valid && !snapshot.selected && !snapshot.url &&
        !viet::confirmsWord(snapshot, editor_.history().word())) {
        change = viet::CursorChange::Moved;
    }
    if (change == viet::CursorChange::Ignore) {
        return;
    }
    if (change == viet::CursorChange::Moved &&
        (editor_.composing() ||
         !editor_.history().fallback().empty() || editor_.history().active())) {
        clearImmediateCommitHistory();
        reset();
    }
    provisionalCursor_ = expectedCursor_ < 0 && snapshot.cursor > 0;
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
    const auto sym = normalizedKey(keyEvent.rawKey().sym());
    auto state = keyEvent.rawKey().states();
    const auto policy = clientPolicy();
    const auto flags = ic_->capabilityFlags();
    // Firefox Wayland can advertise the normal text purpose in its address bar.
    // Keep the Ctrl+L hint through Ctrl+A, then consume it on the next key.
    const auto &raw = keyEvent.rawKey();
    const bool shiftOnly = sym == FcitxKey_Shift_L || sym == FcitxKey_Shift_R;
    const bool afterNativeBackspace = !shiftOnly && std::exchange(nativeBackspace_, false);
    if (afterNativeBackspace && !policy.guardAfterReset) {
        commitsAllowedAt_ = 0;
    }
    const bool afterLocationShortcut = firefoxLocation_ == FirefoxLocation::Shortcut;
    if (allowImmediateCommitForThisKey && raw.check(FcitxKey_l, KeyState::Ctrl) &&
        ic_->frontendName() == "wayland" && !flags.test(CapabilityFlag::Url) &&
        (ic_->program() == "firefox" || ic_->program() == "org.mozilla.firefox")) {
        constexpr uint64_t handoffUsec = 100000;
        firefoxLocation_ = FirefoxLocation::Shortcut;
        firefoxLocationHandoffUntil_ = now(CLOCK_MONOTONIC) + handoffUsec;
    } else if ((afterLocationShortcut || firefoxLocation_ == FirefoxLocation::FocusHandoff) &&
               sym != FcitxKey_Control_L && sym != FcitxKey_Control_R) {
        firefoxLocationHandoffUntil_ = 0;
        if (!afterLocationShortcut || !raw.check(FcitxKey_a, KeyState::Ctrl)) {
            firefoxLocation_ = FirefoxLocation::None;
        }
    }
    const bool preeditNewWords = allowImmediateCommitForThisKey && policy.preeditNewWords &&
                                 flags.test(CapabilityFlag::Preedit) &&
                                 !flags.test(CapabilityFlag::Url);

    // Ordinary preedit is owned by the input context until commit or reset.
    // A delayed cursor update for the last commit can arrive mid-composition.
    if (!replacementCommit_.empty() ||
        (allowImmediateCommitForThisKey && editor_.composing() && !editor_.history().active())) {
        allowImmediateCommitForThisKey = false;
    } else if (preeditNewWords) {
        if (!editor_.composing()) {
            observeCursor();
        }
        allowImmediateCommitForThisKey = editor_.history().active();
    } else if (allowImmediateCommitForThisKey ||
               (*engine_->config().modifySurroundingText && !policy.preeditOnly)) {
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
            FCITX_UNIKEY_DEBUG() << "[keyEvent] Shift+Shift restoreKeyStrokes";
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
        auto move = navigation && !selectionPending_
                        ? nextMarkedNavigation(textModifiers(raw) ? FcitxKey_None : sym)
                        : std::nullopt;
        handleIgnoredKey();
        if (sym == FcitxKey_Delete || sym == FcitxKey_KP_Delete) {
            consumeMarkedSnapshot();
        }
        if (navigation || sym == FcitxKey_Delete || sym == FcitxKey_KP_Delete) {
            surroundingChanged(false);
        }
        if (move) {
            commitsAllowedAt_ = now(CLOCK_MONOTONIC) + nativeEditTimeout;
            beginEarlyInput();
            earlyInput_->navigation = std::move(move);
        }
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
        const bool guardBackspace = policy.guardAfterBackspace &&
                                    flags.test(CapabilityFlag::SurroundingText) &&
                                    !flags.testAny(CapabilityFlag::PasswordOrSensitive);
        auto rewrite = guardBackspace && allowImmediateCommitForThisKey
                           ? backspaceRewrite() : std::nullopt;
        if (dispatch({viet::EventType::Backspace}, allowImmediateCommitForThisKey)) {
            keyEvent.filterAndAccept();
        } else {
            nativeBackspace_ = true;
            consumeMarkedSnapshot();
            if (allowImmediateCommitForThisKey || guardBackspace) {
                const auto st = editSnapshot();
                expectedCursor_ = -1;
                surroundingChanged(false);
                if (guardBackspace) {
                    // Firefox can start preedit or commit before an earlier
                    // native key. Watch the original selection or caret until
                    // its deletion arrives. Bound the wait for missing reports.
                    const bool track = st.valid && (st.cursor || st.anchor);
                    commitsAllowedAt_ = now(CLOCK_MONOTONIC) + (track ? nativeEditTimeout : 45000);
                    if (track) {
                        beginEarlyInput();
                        earlyInput_->source = ic_->surroundingText();
                        earlyInput_->rewrite = std::move(rewrite);
                    }
                }
            }
        }
        return;
    }
    // Firefox can apply a later IM commit before a native Backspace.
    // Keep plain Space on the same keyboard path when there is no word
    // to commit, just as the native IBus host does.
    if (afterNativeBackspace && sym == FcitxKey_space && !textModifiers(raw) &&
        !editor_.composing() && !editor_.history().active()) {
        handleIgnoredKey();
        surroundingChanged(false);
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
        // A collapsed snapshot can hide a selection. Keep a new word in
        // preedit until it can replace the selection in one commit. A
        // standalone tone key must still replace the selection literally.
        const bool activeSelection = hasActiveSelection();
        const bool startsLocationWord = afterLocationShortcut &&
                                        allowImmediateCommitForThisKey && !activeSelection;
        if (startsLocationWord) {
            firefoxLocation_ = FirefoxLocation::Word;
        }
        const bool replacement = activeSelection || (selectionPending_ && !startsLocationWord);
        if (replacement && !editor_.history().active() && !flags.test(CapabilityFlag::Url) &&
            flags.test(CapabilityFlag::Preedit) && !isWordBreakSym(sym) &&
            (!isModifier(*engine_->config().im, sym) || UnikeyComposer::isTelexToneInitial(sym))) {
            allowImmediateCommitForThisKey = false;
        } else if (!selectionPending_ && replacementCommit_.empty() &&
                   tryReeditImmediateFromSurrounding(sym)) {
            allowImmediateCommitForThisKey = true;
        }
        // GtkText clears the selection on preedit-start. Over the IBus
        // bridge this can reset the input context and commit the first
        // character at the wrong caret. Keep just this composition in
        // Fcitx's panel so the widget replaces its selection in one commit.
        if (!allowImmediateCommitForThisKey && replacement &&
            ic_->frontendName() == "ibus" && ic_->program().starts_with("gtk4-im:")) {
            panelForSelection_ = true;
        }
        selectionPending_ = false;
        const bool rawSpace = state.test(KeyState::Shift) || rawAsciiRebuiltFromSurrounding_;
        rawAsciiRebuiltFromSurrounding_ = false;
        if (dispatch({viet::EventType::Text, static_cast<viet::Key>(sym), rawSpace},
                     allowImmediateCommitForThisKey)) {
            keyEvent.filterAndAccept();
        }
        if (!editor_.composing()) {
            consumeMarkedSnapshot();
        }
        return;
    }

    // non process key
    handleIgnoredKey();
}

void UnikeyState::handleIgnoredKey() {
    replacementCommit_.clear();
    dispatch({viet::EventType::Flush}, immediateCommitMode());
    lastSurroundingRebuildWasStale_ = false;
    expectedCursor_ = -1;
}

void UnikeyState::commit() {
    // An IM switch can arrive before the client confirms a native edit,
    // caret move or rewrite. Resolve accepted keys before resetting state.
    if (ic_->hasFocus() && !passwordField() &&
        !ic_->capabilityFlags().test(CapabilityFlag::Sensitive)) {
        if (earlyInput_) {
            interruptEarlyInput(std::nullopt);
        }
        if (pending_) {
            checkPendingRewrite(true);
        }
    }
    if (clientPolicy().delayedSurrounding && immediateCommitMode()) {
        editor_.remember(isWordBreakSym);
    }

    if (!editor_.preedit().empty()) {
        commitStringTracked(editor_.preedit());
    }
    reset();
}

void UnikeyState::updatePreedit() {
    boundaryPreeditClear_.reset();
    auto &inputPanel = ic_->inputPanel();

    inputPanel.reset();

    if (editor_.preedit().empty()) {
        panelForSelection_ = false;
    } else {
        const auto useClientPreedit =
            !panelForSelection_ && ic_->capabilityFlags().test(CapabilityFlag::Preedit);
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
