/*
 * SPDX-FileCopyrightText: 2012-2018 CSSlayer <wengxt@gmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 */
#ifndef _FCITX5_UNIKEY_UNIKEY_STATE_H_
#define _FCITX5_UNIKEY_UNIKEY_STATE_H_

#include <fcitx/inputcontextproperty.h>
#include <fcitx/event.h>
#include <fcitx-utils/capabilityflags.h>
#include <fcitx-utils/keysym.h>
#include <fcitx-utils/event.h>
#include <fcitx/surroundingtext.h>
#include "composition.h"
#include "vni.h"
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fcitx {

class UnikeyEngine;
class InputContext;

class UnikeyState final : public InputContextProperty {
public:
    UnikeyState(UnikeyEngine *engine, InputContext *ic);
    ~UnikeyState() = default;

    void keyEvent(KeyEvent &keyEvent);
    void noteClientReset();
    void clearImmediateCommitHistory();
    void resetDelivery() { feedback_.reset(); }
    void checkPendingRewrite(bool final = false);
    void surroundingChanged(bool current);
    void capabilitiesChanged(CapabilityFlags old, CapabilityFlags flags);
    bool passwordField() const;
    void preedit(KeyEvent &keyEvent, bool allowImmediateCommitForThisKey);
    void handleIgnoredKey();
    void commit();
    void updatePreedit();

    bool immediateCommitMode() const;
    bool forcePreedit() const;
    viet::ClientPolicy clientPolicy() const;
    void reset(std::optional<EventType> cause = std::nullopt);

    void rebuildFromSurroundingText();
    enum class RebuildMode { Preedit, MarkedPreedit, VniEdit, TelexEdit };
    size_t rebuildStateFromSurrounding(RebuildMode mode);
    size_t rebuildStateFromLastImmediateWord(bool deleteSurrounding, KeySym upcomingSym);
    void rebuildPreedit(KeySym upcomingSym);

    bool mayRebuildStateFromSurroundingText_ = false;

    // Transient flag set by rebuildStateFromSurrounding(): true if the rebuild
    // failed because surrounding text appears stale/truncated compared to the
    // last immediate-commit word. Used to decide whether it's appropriate to
    // use the previous committed word.
    bool lastSurroundingRebuildWasStale_ = false;

    // If surrounding text from the application is unreliable (e.g. Firefox
    // temporarily returns stale/empty surrounding text after a commit), we
    // should stop using immediate-commit mode and fall back to regular
    // composition (preedit) to avoid corrupting text.
    bool surroundingTextUnreliable_ = false;

    // Count consecutive surrounding text rebuild failures before marking
    // as unreliable. This prevents a single fluke from permanently
    // disabling immediate commit mode.
    static constexpr int kSurroundingFailureThreshold = 2;
    int surroundingFailureCount_ = 0;

    // Count consecutive successful surrounding operations. Used to recover
    // from the unreliable state if the application starts providing
    // accurate surrounding text again.
    static constexpr int kSurroundingRecoveryThreshold = 3;
    int surroundingSuccessCount_ = 0;

private:
    UnikeyEngine *engine_;
    UnikeyComposer unikey_;
    viet::VniComposer vni_;
    bool standalone_ = false;
    bool atBeginning() const {
        return standalone_ ? !editor_.composing() : unikey_.atBeginning();
    }
    auto strokeDecoder() const {
        return standalone_ ? viet::VniComposer::strokeFor : UnikeyComposer::strokeFor;
    }
    viet::Editor editor_;
    InputContext *ic_;
    KeySym lastShiftPressed_ = FcitxKey_None;
    // GTK can report cursor == anchor after a keyboard selection.
    bool selectionPending_ = false;
    bool nativeBackspace_ = false;
    enum class FirefoxLocation { None, Shortcut, FocusHandoff, Word };
    FirefoxLocation firefoxLocation_ = FirefoxLocation::None;
    uint64_t firefoxLocationHandoffUntil_ = 0;
    bool panelForSelection_ = false;
    // Last replacement committed from preedit, awaiting a fresh caret.
    std::string replacementCommit_;
    bool surroundingCurrent_ = true;
    bool passwordWithoutHint_ = false;
    void selectComposer();
    void observeDelivery();
    // An unmodified arrow stays native. Each move must be reported on
    // the same text before VS Code can retone the word at the new caret.
    struct MarkedNavigation {
        std::string text;
        bool sourceKnown = false;
        std::vector<size_t> carets;
        std::optional<SurroundingText> prior;
        size_t committedEnd = 0;

        // Multiple positions mean we are waiting for native movements.
        // An empty path means only literal delivery is safe.
        bool confirmed() const { return carets.size() == 1; }
        void append(KeySym sym);
        bool observe(const viet::Snapshot &snapshot);
    };
    bool markedPreeditEnabled() const;
    void consumeMarkedSnapshot(const MarkedNavigation *move = nullptr);
    std::optional<std::string> consumedMarkedText_;
    std::optional<MarkedNavigation> nextMarkedNavigation(KeySym sym);
    void observeMarkedNavigation();
    struct RewriteRange {
        size_t start;
        size_t end;
    };
    struct BackspaceRewrite {
        SurroundingText result;
        RewriteRange range;
    };
    std::optional<BackspaceRewrite> backspaceRewrite() const;
    // A client reset or a pending native edit can hold up IM commits.
    struct EarlyInput {
        std::vector<Key> keys;
        size_t nativeBackspaces = 0;
        std::optional<MarkedNavigation> navigation;
        std::optional<SurroundingText> source;
        std::optional<BackspaceRewrite> rewrite;
        std::optional<size_t> observeBackspace(const viet::Snapshot &st);
        std::unique_ptr<EventSourceTime> timer;
    };
    uint64_t commitsAllowedAt_ = 0;
    std::optional<EarlyInput> earlyInput_;
    bool canDeferInput() const;
    void beginEarlyInput();
    bool deferEarlyKey(KeyEvent &event);
    void deliverEarlyInput();
    void interruptEarlyInput(std::optional<KeyStates> modifiers);

    // --- Experimental: mouse-driven cursor-move detection ---
    // Our running belief of where the document caret is. It is anchored from the
    // application's surrounding-text cursor at the top of each key event and
    // advanced by our own commits/deletes during that event. If, at the next key
    // event, the app-reported cursor differs from this by an amount our own edits
    // cannot explain, the caret most likely moved without a key event (e.g. a
    // mouse click). -1 means "not yet anchored".
    int expectedCursor_ = -1;
    // Zero before the first report, disengaged once resolved or rejected.
    std::optional<size_t> initialPrefixBytes_ = 0;
    void observeInitialPrefix();
    bool provisionalCursor_ = false; // A new field may initially report the old offset.
    bool wordConfirmed_ = false; // The client reported this spelling after our last edit.
    std::unique_ptr<EventSourceTime> surroundingRefresh_;
    std::unique_ptr<EventSource> boundaryPreeditClear_;
    struct WordContext {
        size_t start;
        std::string prefix;
        std::string suffix;
        std::optional<RewriteRange> rewrite = std::nullopt;
        std::optional<std::string_view> reportedWord(std::string_view text, size_t wordStart) const;
        bool matchesEarlierPrefix(const viet::Snapshot &st, int cursor, std::string_view source) const;
    };
    std::optional<WordContext> wordContext_;
    void rememberWordContext(const viet::Snapshot &snapshot, const viet::Edit &edit);
    struct PendingRewrite {
        std::string before;
        viet::Edit edit;
        char literal = 0; // Only a printable modifier that has not yet been committed.
        std::string following;
        std::string appended = {}; // Literal input already sent to advance the caret.
        std::optional<size_t> firstKeyAfterMove = {};
    };
    std::optional<PendingRewrite> pending_;
    std::string previousSource_;
    int previousCursor_ = -1;
    viet::ClientFeedback feedback_;
    bool verifyRewrites() const;
    void beginPendingRewrite(const viet::Snapshot &snapshot, PendingRewrite held);
    bool pendingSourceChanged(const viet::Snapshot &snapshot) const;
    bool caretInsidePendingWord(viet::Snapshot snapshot) const;
    void appendPendingKey(const viet::Snapshot &snapshot);
    void scheduleSurroundingRefresh();
    void observeCursor();
    viet::Snapshot editSnapshot() const;
    void commitStringTracked(const std::string &str);
    void deleteSurroundingTextTracked(int offset, int size);

    bool canRewriteImmediateCommit() const;
    bool hasActiveSelection() const;
    static bool hasActiveSelection(const SurroundingText &st);
    bool dispatch(viet::Event event, bool immediate);
    void execute(const viet::Edit &edit, size_t cursor);
    bool tryReeditImmediateFromSurrounding(KeySym sym);
    bool canRetoneMarkedPreedit(KeySym sym) const;
    // DEFERRED-DECISION flag. True when the visible preedit is a re-converted
    // view of external raw-ASCII text pulled from surrounding text. Rebuild
    // replays raw codes through the composer, so external "ca1" is displayed
    // as "cá". If the next key is plain Space, restore and commit the original
    // raw word ("ca1 "); if the next key edits the word, clear this flag and
    // continue normal converted composition.
    // Set only by rebuildStateFromSurrounding(), not by the internal
    // previous word fallback.
    bool rawAsciiRebuiltFromSurrounding_ = false;

};

} // namespace fcitx

#endif // _FCITX5_UNIKEY_UNIKEY_STATE_H_
