/*
 * SPDX-FileCopyrightText: 2026
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "testconfig.h"
#include "testdir.h"
#include <fcitx-utils/event.h>
#include <fcitx-utils/eventdispatcher.h>
#include <fcitx-utils/key.h>
#include <fcitx-utils/log.h>
#include <fcitx-utils/macros.h>
#include <fcitx-utils/testing.h>
#include <fcitx-utils/utf8.h>
#include <fcitx/addonmanager.h>
#include <fcitx/inputcontext.h>
#include <fcitx/inputmethodgroup.h>
#include <fcitx/inputmethodmanager.h>
#include <fcitx/inputpanel.h>
#include <fcitx/instance.h>
#include <algorithm>
#include <array>
#include <cstddef>
#include <functional>
#include <initializer_list>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

using namespace fcitx;

namespace {

// Apply edits at the client's actual caret. Reports may show an earlier
// document and caret, or they may be withheld entirely.
class TestEditor final : public InputContext {
public:
    TestEditor(Instance &instance, const char *program, const char *frontend)
        : InputContext(instance.inputContextManager(), program), frontend_(frontend) {
        created();
        setCapabilityFlags(CapabilityFlag::SurroundingText);
        focusIn();
        press("Control+space");
        FCITX_ASSERT(instance.inputMethod(this) == "unikey");
    }

    ~TestEditor() override { destroy(); }

    const char *frontend() const override { return frontend_; }

    bool press(const std::string &name) {
        return press(Key(name));
    }

    bool press(const Key &key) {
        KeyEvent event(this, key, false);
        const bool handled = keyEvent(event);
        if (!handled) {
            applyKey(key);
        }
        return handled;
    }

    void press(std::initializer_list<const char *> keys) {
        for (const auto *key : keys) {
            press(key);
        }
    }

    void setDocument(std::string document, size_t caret) {
        FCITX_ASSERT(caret <= utf8::length(document));
        document_ = std::move(document);
        caret_ = caret;
    }

    void report(const std::string &document, size_t caret) {
        surroundingText().setText(document, caret, caret);
        updateSurroundingText();
    }

    void report() { report(document_, caret_); }
    std::function<void()> nextRefresh;
    std::function<void(TestEditor &)> duringGuard;
    std::function<void(TestEditor &)> afterGuard;
    std::string preeditAtCommit;
    unsigned deletions = 0;

    void expect(std::string_view document, size_t caret) const {
        FCITX_ASSERT(document_ == document && caret_ == caret)
            << "Expected [" << document << "] at " << caret
            << ", got [" << document_ << "] at " << caret_;
    }

private:
    void applyKey(const Key &key) {
        auto sym = key.sym();
        if (sym >= FcitxKey_KP_0 && sym <= FcitxKey_KP_9) {
            sym = static_cast<KeySym>(FcitxKey_0 + sym - FcitxKey_KP_0);
        }
        if (sym == FcitxKey_Home) {
            const auto prefix = document_.substr(0, byteOffset(caret_));
            caret_ = utf8::length(prefix.substr(0, prefix.rfind('\n') + 1));
        } else if (sym == FcitxKey_End) {
            caret_ = utf8::length(document_.substr(0, document_.find('\n', byteOffset(caret_))));
        } else if (sym == FcitxKey_Left && caret_ > 0) {
            --caret_;
        } else if (sym == FcitxKey_Right && caret_ < utf8::length(document_)) {
            ++caret_;
        } else if (sym == FcitxKey_BackSpace && caret_ > 0) {
            deleteSurroundingTextImpl(-1, 1);
        } else if (!key.states() && sym >= FcitxKey_space &&
                   sym <= FcitxKey_asciitilde) {
            commitStringImpl(std::string(1, static_cast<char>(sym)));
        }
    }

    size_t byteOffset(size_t position) const {
        return utf8::ncharByteLength(document_.begin(), position);
    }

    void commitStringImpl(const std::string &text) override {
        if (text.empty() && nextRefresh) {
            std::exchange(nextRefresh, {})();
            return;
        }
        preeditAtCommit = inputPanel().clientPreedit().toString();
        document_.insert(byteOffset(caret_), text);
        caret_ += utf8::length(text);
    }

    void deleteSurroundingTextImpl(int offset, unsigned int count) override {
        ++deletions;
        const auto start = static_cast<std::ptrdiff_t>(caret_) + offset;
        FCITX_ASSERT(start >= 0 &&
                     static_cast<size_t>(start) + count <= utf8::length(document_));
        const auto first = byteOffset(start);
        const auto last = byteOffset(start + count);
        document_.erase(first, last - first);
        caret_ = start;
    }

    void forwardKeyImpl(const ForwardKeyEvent &event) override {
        if (!event.isRelease()) {
            applyKey(event.key());
        }
    }

    void updatePreeditImpl() override {}

    const char *frontend_;
    std::string document_;
    size_t caret_ = 0;
};

void delayedReport(TestEditor &editor) {
    editor.report();
    editor.press({"c", "a", "1", "n", "space", "c", "a", "2"});
    editor.expect("ca", 2);
    editor.report("c", 1);
    editor.expect("ca", 2);
    editor.report();
    editor.expect("cán cà", 6);
}

void ozoneDelayedReport(TestEditor &editor) {
    // An empty commit can itself disrupt a Chromium edit. Wait for
    // asynchronous updates without asking for Firefox-style refreshes.
    editor.nextRefresh = [] { FCITX_ASSERT(false) << "Unexpected empty commit"; };
    // Ordinary focus and a reset without open composition need no delay.
    editor.reset();
    delayedReport(editor);
}

void interruptComposition(TestEditor &editor) {
    editor.setCapabilityFlags({CapabilityFlag::Preedit, CapabilityFlag::SurroundingText,
                               CapabilityFlag::ClientUnfocusCommit});
    editor.report();
    editor.press({"Control+a", "c"});
    FCITX_ASSERT(editor.inputPanel().clientPreedit().toString() == "c");
    editor.reset();
    editor.setCapabilityFlags(CapabilityFlag::SurroundingText);
    editor.setDocument("", 0);
}

void ozoneFieldChange(TestEditor &editor) {
    interruptComposition(editor);
    editor.setDocument("má", 2);
    editor.report();
    editor.press("2");
    editor.expect("má", 2);
    // An in-place field change can retain the original cursor offset.
    editor.setDocument("cá", 2);
    editor.report();
    editor.press("2");
    editor.setDocument("cá", 1);
    editor.report();
    editor.setDocument("cá", 2);
    editor.report();
    editor.afterGuard = [](TestEditor &field) { field.expect("cá", 2); };
}

void ozoneFocusChange(TestEditor &editor) {
    interruptComposition(editor);
    editor.report();
    editor.press({"c", "a"});
    editor.focusOut();
    editor.focusIn();
    editor.report();
    editor.afterGuard = [](TestEditor &field) { field.expect("", 0); };
}

void ozoneReset(TestEditor &editor) {
    editor.setCapabilityFlags({CapabilityFlag::Preedit, CapabilityFlag::SurroundingText,
                               CapabilityFlag::ClientUnfocusCommit});
    editor.report();
    editor.press({"c", "a"});
    FCITX_ASSERT(editor.inputPanel().clientPreedit().toString() == "ca");
    editor.focusOut();
    editor.focusIn();
    editor.setDocument("má", 2);
    editor.report();
    editor.press(Key(FcitxKey_2, KeyState::NumLock));
    editor.expect("má", 2);
    editor.afterGuard = [](TestEditor &field) { field.expect("mà", 2); };
}

void ozoneCorrectedCaret(TestEditor &editor) {
    interruptComposition(editor);
    editor.setDocument("abc", 3);
    editor.report("abc", 2);
    editor.press("m");
    editor.expect("abc", 3);
    editor.report();
    editor.afterGuard = [](TestEditor &field) { field.expect("abcm", 4); };
}

void ozoneEditing(TestEditor &editor) {
    interruptComposition(editor);
    editor.setCapabilityFlags({CapabilityFlag::Preedit, CapabilityFlag::SurroundingText});
    editor.report();
    // The test frontend can intercept a standalone left Shift.
    editor.press({"c", "a", "1", "BackSpace", "space", "c", "a", "1",
                  "Shift_R", "Shift_R", "space"});
    editor.expect("", 0);
    editor.afterGuard = [](TestEditor &field) { field.expect("c ca1 ", 6); };
}

void ozoneInterrupt(TestEditor &editor) {
    interruptComposition(editor);
    editor.setDocument("abc", 3);
    editor.report();
    editor.press({"m", "BackSpace", "Left"});
    editor.expect("abc", 2);
    editor.report();
    editor.press({"c", "a", "Left"});
    editor.expect("abcac", 3);
    editor.afterGuard = [](TestEditor &field) { field.expect("abcac", 3); };
}

void delayedDirectAppend(TestEditor &editor) {
    editor.setDocument("ấ ", 2);
    editor.report();
    // The first append can be in flight while we handle the second.
    // The final report agrees with the caret predicted from both appends.
    editor.press({"c", "a"});
    editor.report();
    editor.press({"s", "space"});
    editor.expect("ấ cá ", 5);

    // A tone key can arrive while the report still shows the shorter
    // spelling. Delay the rewrite until the complete source is reported.
    editor.report();
    editor.press({"c", "a"});
    editor.expect("ấ cá ca", 7);
    editor.report("ấ cá c", 6);
    editor.press({"s", "space"});
    editor.expect("ấ cá ca", 7);
    editor.report();
    editor.expect("ấ cá cá ", 8);
}

void lateInitialUnverified(TestEditor &editor) {
    // A single matching report can come from the old field.
    editor.press({"c", "a", "1"});
    editor.setDocument("ka", 2);
    editor.report("ca", 2);
    editor.expect("ka", 2);
}

void lateInitialPrefilled(TestEditor &editor) {
    // Without an initial caret, preserve the baseline literal fallback.
    editor.setDocument("雪  cuối", 2);
    editor.press({"c", "a", "1", "space", "x"});
    editor.report("雪 c cuối", 3);
    editor.report();
    editor.press("Left");
    editor.expect("雪 ca1 x cuối", 6);
}

void lateInitialCaretMoved(TestEditor &editor) {
    editor.press({"c", "a", "1"});
    editor.report("c", 1);
    editor.setDocument("ca", 1);
    editor.report();
    editor.report("ca", 2);
    editor.expect("ca", 1);
}

void lateInitialCaretReversed(TestEditor &editor) {
    editor.press({"c", "a", "1"});
    editor.setDocument("c", 0);
    editor.report();
    editor.report("c", 1);
    editor.report("ca", 2);
    editor.expect("c", 0);
}

void lateInitialCleared(TestEditor &editor) {
    editor.press({"c", "a", "1"});
    editor.report("c", 1);
    editor.setDocument("", 0);
    editor.report();
    editor.report("ca", 2);
    editor.expect("", 0);
}

void lateInitialShortened(TestEditor &editor) {
    editor.press({"c", "a", "n", "1"});
    editor.report("ca", 2);
    editor.setDocument("c", 1);
    editor.report();
    editor.report("can", 3);
    editor.expect("c", 1);
}

void lateInitialCaret(TestEditor &editor) {
    // The first D-Bus report can arrive after both appends and the
    // first tone key. Acknowledging only "c" must not authorize a delete.
    editor.press({"c", "a", "1", "2", "space", "a", "6", "1", "space"});
    editor.expect("ca", 2);
    editor.report("c", 1);
    editor.expect("ca", 2);
    editor.report();
    editor.expect("cà ấ ", 5);
}

void lateInitialReplacement(TestEditor &editor) {
    // A different first report also invalidates the unanchored edit.
    editor.press({"c", "a", "1"});
    editor.setDocument("ma", 2);
    editor.report();
    editor.report("ca", 2);
    editor.expect("ma", 2);
}

void latePrefixReplacement(TestEditor &editor) {
    editor.press({"c", "a", "1"});
    editor.report("c", 1);
    editor.setDocument("ca khác", 2);
    editor.report();
    editor.report("ca", 2);
    editor.expect("ca khác", 2);
}

void lateInitialPrefix(TestEditor &editor) {
    editor.press({"c", "a"});
    editor.report("c", 1);
    editor.press({"s", "f", "space"});
    editor.expect("ca", 2);
    editor.report();
    editor.expect("cà ", 3);
}

void delayedShift(TestEditor &editor) {
    editor.report();
    editor.press({"c", "a", "1", "Shift_L", "Shift+exclam"});
    editor.expect("ca", 2);
    editor.report();
    editor.expect("cá!", 3);

    editor.press({"space", "c", "a", "2", "Shift+question"});
    editor.report();
    editor.expect("cá! cà?", 7);

    // Shift+Space restores the raw input. It is not a normal delimiter.
    editor.press({"space", "c", "a", "1", "Shift_R", "Shift+space"});
    editor.report();
    editor.expect("cá! cà? ca1 ", 12);
}

void delayedBeforeSuffix(TestEditor &editor) {
    editor.setDocument(" cuối", 0);
    editor.report();
    editor.press({"c", "a", "1"});
    editor.expect("ca cuối", 2);
    editor.report();
    editor.expect("cá cuối", 2);
}

void prefixBeforeCaret(TestEditor &editor) {
    editor.setDocument("🙂 !", 2);
    editor.report();
    editor.press({"c", "h", "a", "o"});
    // A partial insertion has been reported but the caret still points
    // at the beginning of the word. The suffix is just "!".
    editor.report("🙂 ch!", 2);
    editor.press("2");
    editor.report();
    editor.expect("🙂 chào!", 6);
}

void contentEditableSpace(TestEditor &editor) {
    editor.setDocument("xin ", 4);
    editor.report("xin\u00a0", 4);
    editor.press({"c", "h", "a", "o", "2", "space", "t"});
    // Firefox changes a trailing NBSP back to a space when text follows.
    editor.report("xin chao", 5);
    editor.press("i");
    editor.report();
    editor.expect("xin chào ti", 11);
}

void delayedCaret(TestEditor &editor) {
    editor.report();
    editor.press({"c", "h", "a", "o", "2", "space", "t", "i", "e", "6", "n"});
    editor.expect("chao", 4);
    // Firefox can publish the new text first and its caret in a later
    // Wayland update, before the next keystroke arrives.
    editor.report("cha", 3);
    editor.report("chao", 3);
    editor.expect("chao", 4);
    editor.report();
    editor.press({"g", "1", "space"});
    editor.report();
    editor.expect("chào tiếng ", 11);
}

void typingDuringCaretDelay(TestEditor &editor) {
    editor.report();
    editor.press({"c", "h", "a", "o", "2", "space", "t"});
    editor.report("chao", 1);
    editor.press("i");
    editor.expect("chao", 4);
    editor.report();
    editor.press({"e", "6", "n", "g", "1", "space"});
    editor.report();
    editor.expect("chào tiếng ", 11);
}

void replaceAfterCaretDelay(TestEditor &editor) {
    editor.report();
    editor.press({"c", "a", "1", "n"});
    editor.report("ca", 1);
    editor.press("x");
    editor.setDocument("!!", 1);
    editor.report();
    editor.press("Tab");
    editor.expect("!!", 1);
}

void caretMoveAndType(TestEditor &editor) {
    editor.report();
    editor.press({"c", "a", "1", "n"});
    editor.setDocument("ca", 1);
    editor.report();
    editor.press("x");
    editor.report();
    editor.press("Tab");
    editor.expect("cxa", 2);
}

void caretMoveAndBackspace(TestEditor &editor) {
    editor.report();
    editor.press({"c", "a", "1", "n"});
    editor.setDocument("ca", 1);
    editor.report();
    editor.press({"BackSpace", "Tab"});
    editor.expect("a", 0);
}

void changedContext(TestEditor &editor) {
    editor.setDocument("🙂 !", 1);
    editor.report();
    editor.press({"c", "a", "1", "n"});
    editor.expect("🙂ca !", 3);
    editor.setDocument("🙂ca ?", 3);
    editor.report();
    editor.expect("🙂ca ?", 3);
}

void changedContextAfterMove(TestEditor &editor) {
    editor.setDocument("! ", 1);
    editor.report();
    editor.press({"c", "a", "1", "n"});
    editor.report("!ca ", 2);
    editor.press("x");
    editor.setDocument("?ca ", 2);
    editor.report();
    editor.press("Tab");
    editor.expect("?ca ", 2);
}

void replacementThenOldReport(TestEditor &editor) {
    editor.report();
    editor.press({"c", "a", "1", "n"});
    editor.setDocument("!!", 2);
    editor.report();
    editor.report("ca", 2);
    editor.expect("!!", 2);
}

void caretDelayTimeout(TestEditor &editor) {
    editor.report();
    editor.press({"c", "h", "a", "o", "2", "space"});
    editor.report("chao", 1);
    editor.press("t");
    editor.report("chao", 2);
    editor.press("i");
    editor.press("Tab");
    // Both keys after the apparent move belong together. Without a
    // matching caret the pre-move input is unsafe to replay.
    editor.expect("chaoti", 6);
}

void caretDelayThenPrefix(TestEditor &editor) {
    editor.report();
    editor.press({"c", "h", "a", "o", "2", "space"});
    editor.report("chao", 1);
    editor.press("t");
    editor.report("c", 1);
    editor.press("i");
    editor.press("Tab");
    editor.expect("chaoti", 6);
}

void guardPrefixAdvances(TestEditor &editor) {
    editor.report();
    editor.press({"c", "h", "a", "o", "2", "space"});
    editor.report("chao", 1);
    editor.press("t");
    editor.report("ch", 2);
    editor.press("i");
    editor.press("Tab");
    editor.expect("chaoti", 6);
}

void guardPreviousSpellingReplaced(TestEditor &editor) {
    editor.setDocument("! ", 2);
    editor.report();
    editor.press("a");
    editor.report();
    editor.press("a");
    editor.press("s");
    editor.expect("! â", 3);
    editor.setDocument("? a", 3);
    editor.report();
    editor.expect("? a", 3);
}

void guardChainedRewriteReplaced(TestEditor &editor) {
    editor.setDocument("! ", 2);
    editor.report();
    editor.press({"c", "a", "1", "space", "a"});
    editor.report();
    editor.expect("! cá a", 6);
    editor.press("6");
    editor.expect("! cá a", 6);
    editor.setDocument("? cá a", 6);
    editor.report();
    editor.expect("? cá a", 6);
}

void guardChainedPriorReplaced(TestEditor &editor) {
    editor.setDocument("! ", 2);
    editor.report();
    editor.press({"c", "a", "1", "space", "a"});
    editor.report();
    editor.expect("! cá a", 6);
    editor.press("6");
    // The replacement ends with the previous source at exactly the
    // previous caret. Its other text still identifies a different field.
    editor.setDocument("? ca", 4);
    editor.report();
    editor.report("! cá a", 6);
    editor.expect("? ca", 4);
}

void guardChainedPriorConfirmed(TestEditor &editor) {
    editor.setDocument("🙂 !", 2);
    editor.report();
    editor.press({"c", "a", "1", "space", "a"});
    editor.report();
    editor.expect("🙂 cá a!", 6);
    editor.press("6");
    editor.report("🙂\u00a0ca!", 4);
    editor.expect("🙂 cá a!", 6);
    editor.report();
    editor.expect("🙂 cá â!", 6);
}

void guardChainedPriorPrefix(TestEditor &editor) {
    editor.setDocument("! ?", 2);
    editor.report();
    editor.press({"c", "a", "1", "space", "a"});
    editor.report();
    editor.expect("! cá a?", 6);
    editor.press("6");
    editor.report("! c?", 3);
    editor.report("! ?", 2);
    editor.expect("! cá a?", 6);
    editor.report();
    editor.expect("! cá â?", 6);
}

void guardSameWordNewContext(TestEditor &editor) {
    editor.setDocument("! ", 2);
    editor.report();
    editor.press("a");
    editor.report();
    // A different document ending in the same letter cannot inherit
    // a Telex shape change from the original field.
    editor.setDocument("? a", 3);
    editor.report();
    editor.press("a");
    editor.expect("? aa", 4);
}

void guardSameWordNewSuffix(TestEditor &editor) {
    editor.setDocument("!", 0);
    editor.report();
    editor.press("a");
    editor.setDocument("a?", 1);
    editor.report();
    editor.press("a");
    editor.expect("aa?", 2);
}

void guardMoveThenPrefixBackspace(TestEditor &editor) {
    editor.report();
    editor.press({"c", "a", "1"});
    editor.setDocument("ca", 1);
    editor.report();
    editor.press("BackSpace");
    editor.report("c", 1);
    editor.press("Tab");
    editor.expect("a", 0);
}

void guardReorderedAfterDifferentCaret(TestEditor &editor) {
    editor.setDocument("! ", 2);
    editor.report();
    editor.press({"c", "a", "1", "n"});
    editor.expect("! ca", 4);
    editor.setDocument("xxxx!!", 3);
    editor.report();
    editor.report("! ca", 4);
    editor.expect("xxxx!!", 3);
}

void replacementBeforeWord(TestEditor &editor) {
    editor.setDocument("đầu ", 4);
    editor.report();
    editor.press({"c", "a", "1", "n"});
    editor.setDocument("??", 2);
    editor.report();
    editor.report("đầu ca", 6);
    editor.expect("??", 2);
}

void guardPrefixWithSuffix(TestEditor &editor) {
    editor.setDocument(" !", 0);
    editor.report();
    editor.press({"c", "h", "a", "o", "2", "space"});
    editor.report("chao !", 1);
    editor.press("t");
    editor.report("ch !", 1);
    editor.press("i");
    editor.press("Tab");
    editor.expect("chaoti !", 6);
}

void guardNormalizedPrefix(TestEditor &editor) {
    editor.setDocument("xin ", 4);
    editor.report("xin\u00a0", 4);
    editor.press({"c", "h", "a", "o", "2", "space"});
    editor.report("xin chao", 5);
    editor.press("t");
    editor.report("xin ch", 5);
    editor.press("i");
    editor.press("Tab");
    editor.expect("xin chaoti", 10);
}

void delayedBurst(TestEditor &editor) {
    editor.report();
    editor.press({"c", "a", "1", "n", "space"});
    editor.expect("ca", 2);
}

void delayedShapeThenTone(TestEditor &editor) {
    editor.setDocument("xin chào ", 9);
    editor.report();
    editor.press({"t", "i", "e", "e", "n"});
    editor.report();
    editor.expect("xin chào tiên", 13);
    editor.press({"g", "s"});
    // The last confirmed spelling still lacks the shape and consonants.
    editor.report("xin chào tie", 12);
    editor.press("space");
    editor.report();
    editor.expect("xin chào tiếng ", 15);
}

void reorderedReport(TestEditor &editor) {
    editor.report();
    editor.press({"c", "a"});
    editor.report();
    editor.press("1");
    editor.expect("cá", 2);
    editor.report("c", 1);
    editor.press("2");
    editor.expect("cá", 2);
    editor.report("ca", 2);
    editor.expect("cá2", 3);
}

void overlappingTones(TestEditor &editor) {
    editor.setDocument("đã ", 3);
    editor.report();
    editor.press("a");
    editor.report();
    editor.press("a");
    editor.expect("đã â", 4);
    // Firefox still advertises the old spelling and caret while it
    // processes the previous delete and insert in two separate batches.
    editor.press("s");
    editor.expect("đã â", 4);
    editor.report("đã a", 4);
    editor.report("đã a", 3);
    editor.expect("đã âs", 5);
    editor.report("đã â", 4);
    editor.expect("đã âs", 5);
    editor.report();
    editor.expect("đã ấ", 4);
    // The last report still includes the literal key. Re-anchoring the
    // cursor there loses the first tone change in the next word.
    editor.press("space");
    editor.report();
    editor.press("a");
    editor.report();
    editor.press("a");
    editor.expect("đã ấ â", 6);
}

enum class BoundaryReport { Fresh, Replaced, Delayed };

void shortenedWordBeforeDelayedBoundary(TestEditor &editor, BoundaryReport report,
                                        bool bufferedSpace = false) {
    editor.report();
    editor.press({"c", "a"});
    editor.report();
    editor.press("s");
    editor.press("f");
    editor.report("ca", 2);
    editor.expect("cáf", 3);
    // Space can arrive while Firefox still reports the first spelling.
    // The pending rewrite then commits the corrected word and space together.
    if (bufferedSpace) {
        editor.press("space");
    }
    editor.report();
    if (bufferedSpace) {
        editor.expect("cà ", 3);
    } else {
        editor.expect("cà", 2);
        editor.press("space");
    }

    // The stale three-character report shares the caret position of
    // the corrected two-character word plus a space.
    editor.press("a");
    editor.expect("cà a", 4);
    if (report == BoundaryReport::Replaced) {
        // A new field at the same offset must not inherit the typed a.
        editor.setDocument("mẹ a", 4);
    }
    if (report != BoundaryReport::Delayed) {
        editor.report();
    }
    editor.press("a");
    if (report == BoundaryReport::Delayed) {
        editor.report("cáf", 3);
    }
    editor.report();
    editor.press("s");
    editor.report();
    if (report == BoundaryReport::Replaced) {
        editor.expect("mẹ aá", 5);
    } else {
        editor.expect("cà ấ", 4);
    }
}

void delayedFoldedBoundary(TestEditor &editor) {
    editor.report();
    editor.press({"c", "a"});
    editor.report();
    editor.press({"s", "f"});
    editor.report("ca", 2);
    editor.expect("cáf", 3);
    editor.press({"space", "a", "a"});
    editor.report();
    editor.expect("cà â", 4);

    // The acknowledged caret for cáf coincides with the start of â
    // after the folded rewrite. It can still be a report of the source.
    editor.press("s");
    editor.report("cáf", 3);
    editor.report();
    editor.expect("cà ấ", 4);
}

void previousSpellingWithLaggingCaret(TestEditor &editor) {
    editor.setDocument("cà  cuối", 3);
    editor.report();
    editor.press("a");
    editor.report();
    editor.press("a");
    editor.expect("cà â cuối", 4);
    // The caret moves to the deletion point while Firefox still reports
    // the spelling from before the replacement.
    editor.report("cà a cuối", 3);
    editor.press("s");
    editor.report();
    editor.expect("cà ấ cuối", 4);
}

void delayedRawRestore(TestEditor &editor) {
    editor.setDocument("🙂  cuối", 2);
    editor.report();
    editor.press({"c", "a"});
    editor.report();
    editor.press({"1", "Shift_R", "Shift_R"});
    editor.expect("🙂 cá cuối", 4);
    editor.report("🙂 ca cuối", 4);
    editor.expect("🙂 cá1 cuối", 5);
    editor.press("space");
    editor.report("🙂 cá cuối", 4);
    editor.expect("🙂 cá1 cuối", 5);
    editor.report();
    editor.expect("🙂 ca1  cuối", 6);
}

void unconfirmedLiteral(TestEditor &editor) {
    editor.report();
    editor.press({"c", "a"});
    editor.report();
    editor.press({"1", "2"});
    editor.report("ca", 2);
    editor.expect("cá2", 3);
    editor.press("n");
    editor.report("ca", 2);
    // An unrelated spelling at the predicted offset cannot authorize
    // deletion. Flush only the keys we have not already delivered.
    editor.setDocument("má2", 3);
    editor.report();
    editor.press("Tab");
    editor.expect("má2n", 4);
}

void switchWhileWaiting(TestEditor &editor) {
    editor.report();
    editor.press({"c", "a", "1", "n"});
    editor.expect("ca", 2);
    editor.press("Control+space");
    editor.expect("ca1n", 4);
    FCITX_ASSERT(!editor.deletions);
}

void replacedWhileWaiting(TestEditor &editor) {
    editor.report();
    editor.press({"c", "a", "1", "n"});
    editor.expect("ca", 2);
    editor.setDocument("!!", 2);
    editor.report();
    editor.press("Tab");
    editor.expect("!!", 2);
}

void replacedAfterLiteral(TestEditor &editor) {
    editor.report();
    editor.press({"c", "a"});
    editor.report();
    editor.press({"1", "2"});
    editor.report("ca", 2);
    editor.expect("cá2", 3);
    editor.press("n");
    editor.setDocument("!!!", 3);
    editor.report();
    editor.press("x");
    editor.expect("!!!x", 4);
}

void surplusBackspace(TestEditor &editor) {
    editor.report();
    editor.press({"c", "a", "1", "BackSpace", "BackSpace", "BackSpace"});
    editor.expect("ca", 2);
    editor.report();
    editor.expect("", 0);
}

void boundaryBackspace(TestEditor &editor) {
    editor.report();
    editor.press({"c", "a", "1", "space", "BackSpace", "2"});
    editor.expect("ca", 2);
    editor.report();
    editor.expect("cà", 2);
}

void nativeBackspaceSpace(TestEditor &editor) {
    editor.setDocument("xin cá ", 7);
    editor.report();
    FCITX_ASSERT(!editor.press("BackSpace"));
    editor.report();
    FCITX_ASSERT(!editor.press("BackSpace"));
    // Native key callbacks can run later than the next IM commit.
    // Space must stay in the same stream as the previous Backspace.
    FCITX_ASSERT(!editor.press("space"));
    editor.expect("xin c ", 6);
    editor.report();
    editor.press("a");
    editor.report();
    editor.press("1");
    editor.expect("xin c á", 7);
}

void nativeBackspaceLetter(TestEditor &editor) {
    editor.setDocument("xin cá ", 7);
    editor.report();
    // Deliver the physical Backspace after the next IM event, as seen
    // in Firefox. The following letter must survive the native deletion.
    KeyEvent backspace(&editor, Key("BackSpace"), false);
    FCITX_ASSERT(!editor.keyEvent(backspace));
    editor.report(); // KWin can repeat the old snapshot before every key.
    editor.press("b");
    editor.expect("xin cá ", 7);
    editor.setDocument("xin cá", 6);
    editor.report();
    editor.afterGuard = [](TestEditor &field) { field.expect("xin cáb", 7); };
}

void nativeBackspacePreedit(TestEditor &editor) {
    editor.setDocument("xin cá!", 7);
    editor.report();
    KeyEvent backspace(&editor, Key("BackSpace"), false);
    FCITX_ASSERT(!editor.keyEvent(backspace));
    // Firefox can dispatch a new composition ahead of that Backspace.
    editor.press({"b", "space"});
    editor.expect("xin cá!", 7);
    editor.setDocument("xin cá", 6);
    editor.report();
    editor.afterGuard = [](TestEditor &field) { field.expect("xin cáb ", 8); };
}

void nativeBackspaceBurst(TestEditor &editor) {
    editor.setDocument("abc", 3);
    editor.report();
    for (int i = 0; i < 2; ++i) {
        KeyEvent backspace(&editor, Key("BackSpace"), false);
        FCITX_ASSERT(!editor.keyEvent(backspace));
        editor.report();
    }
    editor.press("z");
    editor.setDocument("ab", 2);
    editor.report(); // Acknowledges only the first Backspace.
    editor.duringGuard = [](TestEditor &field) {
        field.expect("ab", 2);
        field.setDocument("a", 1);
        field.report();
    };
    editor.afterGuard = [](TestEditor &field) { field.expect("az", 2); };
}

void nativeBackspaceSplit(TestEditor &editor, bool textFirst) {
    editor.setDocument("abc!", 3);
    editor.report();
    FCITX_ASSERT(!editor.press("BackSpace"));
    editor.press("z");
    if (textFirst) {
        editor.report("ab!", 3);
    } else {
        editor.report("abc!", 2);
    }
    editor.report();
    editor.afterGuard = [](TestEditor &field) { field.expect("abz!", 3); };
}

void nativeBackspaceEmptyField(TestEditor &editor) {
    editor.setDocument("abc", 3);
    editor.report();
    FCITX_ASSERT(!editor.press("BackSpace"));
    editor.press("z");
    editor.setDocument("", 0);
    editor.report();
    editor.afterGuard = [](TestEditor &field) { field.expect("", 0); };
}

void nativeBackspaceSlow(TestEditor &editor) {
    // Firefox can first process native input well after a frame or two.
    editor.setDocument("xin cá!", 7);
    editor.report();
    KeyEvent backspace(&editor, Key("BackSpace"), false);
    FCITX_ASSERT(!editor.keyEvent(backspace));
    editor.report();
    editor.press("b");
    editor.duringGuard = [](TestEditor &field) {
        field.expect("xin cá!", 7);
        field.setDocument("xin cá", 6);
        field.report();
    };
    editor.afterGuard = [](TestEditor &field) { field.expect("xin cáb", 7); };
}

void nativeBackspaceAcknowledged(TestEditor &editor) {
    editor.setDocument("xin cá!", 7);
    editor.report();
    FCITX_ASSERT(!editor.press("BackSpace"));
    editor.report();
    editor.press("b");
    editor.expect("xin cáb", 7);
}

enum class RewriteReport { Combined, Split, Partial, Changed };

void nativeBackspaceRewrite(TestEditor &editor, RewriteReport report) {
    editor.setDocument("xin  🙂", 4);
    editor.report();
    editor.press({"c", "a", "n"});
    editor.report();
    editor.press("1");
    editor.expect("xin cán 🙂", 7);
    if (report == RewriteReport::Partial) {
        editor.report("xin c 🙂", 5);
    }
    FCITX_ASSERT(!editor.press("BackSpace"));
    editor.expect("xin cá 🙂", 6);
    if (report == RewriteReport::Combined) {
        editor.report();
        editor.press("2");
        editor.expect("xin cà 🙂", 6);
        return;
    }
    editor.press("2");
    if (report == RewriteReport::Changed) {
        editor.setDocument("xin cá 🚲", 6);
        editor.report();
        editor.afterGuard = [](TestEditor &field) { field.expect("xin cá 🚲", 6); };
        return;
    }
    if (report == RewriteReport::Split) {
        editor.report("xin can\u00a0🙂", 5);
        editor.report("xin c\u00a0🙂", 5);
        editor.report("xin cán\u00a0🙂", 7);
    }
    editor.report();
    editor.afterGuard = [](TestEditor &field) { field.expect("xin cà 🙂", 6); };
}

enum class EarlyEcho { Removal, Burst, Append };

void nativeBackspaceEarlyEcho(TestEditor &editor, EarlyEcho echo) {
    editor.setDocument("xin ", 4);
    editor.report();
    editor.press({"c", "a"});
    if (echo == EarlyEcho::Burst) {
        editor.press("n");
    }
    editor.report();
    editor.press("1");
    if (echo == EarlyEcho::Append) {
        editor.press("n");
    }
    const auto count = echo == EarlyEcho::Burst ? 2 : 1;
    for (int i = 0; i < count; ++i) {
        KeyEvent backspace(&editor, Key("BackSpace"), false);
        FCITX_ASSERT(!editor.keyEvent(backspace));
    }
    editor.press("b");
    // A report from before the native deletion and the final document
    // can have exactly the same text and cursor.
    const std::string partial = echo == EarlyEcho::Append ? "xin cá" : "xin c";
    const auto caret = utf8::length(partial);
    editor.setDocument(partial, caret);
    editor.report();
    editor.duringGuard = [=](TestEditor &field) {
        field.expect(partial, caret);
        field.report(echo == EarlyEcho::Removal ? "xin cá" : "xin cán",
                     echo == EarlyEcho::Removal ? 6 : 7);
        field.report();
    };
    editor.afterGuard = [=](TestEditor &field) { field.expect(partial + "b", caret + 1); };
}

void nativeBackspaceLostCapability(TestEditor &editor) {
    editor.setDocument("xin cá!", 7);
    editor.report();
    FCITX_ASSERT(!editor.press("BackSpace"));
    editor.press({"b", "space"});
    editor.setCapabilityFlags(CapabilityFlag::Preedit);
    editor.setDocument("other", 5);
    editor.setCapabilityFlags(CapabilityFlag::SurroundingText);
    editor.afterGuard = [](TestEditor &field) { field.expect("other", 5); };
}

void nativeBackspaceStaleTone(TestEditor &editor) {
    editor.setDocument("má", 2);
    editor.report();
    FCITX_ASSERT(!editor.press("BackSpace"));
    editor.report("má", 2);
    editor.press("2");
    editor.afterGuard = [](TestEditor &field) { field.expect("m2", 2); };
}

void nativeBackspaceCoalesced(TestEditor &editor) {
    editor.setDocument("cá!!", 4);
    editor.report();
    FCITX_ASSERT(!editor.press("BackSpace"));
    FCITX_ASSERT(!editor.press("BackSpace"));
    editor.report();
    editor.press("2");
    editor.expect("cà", 2);
}

void nativeBackspaceUnreported(TestEditor &editor) {
    editor.setDocument("xin cá!", 7);
    editor.report();
    FCITX_ASSERT(!editor.press("BackSpace"));
    editor.press("b");
    editor.afterGuard = [](TestEditor &field) { field.expect("xin cáb", 7); };
}

void nativeBackspaceWord(TestEditor &editor) {
    editor.setDocument("xin cá x", 8);
    editor.report();
    FCITX_ASSERT(!editor.press("BackSpace"));
    editor.press({"c", "a", "1", "space"});
    editor.expect("xin cá ", 7);
    editor.report();
    editor.afterGuard = [](TestEditor &field) {
        field.report();
        field.expect("xin cá cá ", 10);
    };
}

void nativeBackspaceFieldChange(TestEditor &editor) {
    editor.setDocument("xin cá!", 7);
    editor.report();
    FCITX_ASSERT(!editor.press("BackSpace"));
    editor.report("xin cá!", 7);
    editor.press("b");
    editor.setDocument("xin mẹ", 6);
    editor.report();
    editor.afterGuard = [](TestEditor &field) { field.expect("xin mẹ", 6); };
}

void nativeBackspaceSwitch(TestEditor &editor) {
    editor.setDocument("x", 1);
    editor.report();
    editor.press({"BackSpace", "b", "Control+space"});
    editor.afterGuard = [](TestEditor &field) { field.expect("b", 1); };
}

void nativeBackspaceReset(TestEditor &editor) {
    editor.setDocument("x", 1);
    editor.report();
    FCITX_ASSERT(!editor.press("BackSpace"));
    editor.press("b");
    editor.reset();
    editor.setDocument("new", 3);
    editor.report();
    editor.afterGuard = [](TestEditor &field) { field.expect("new", 3); };
}

void keypad(TestEditor &editor) {
    editor.report();
    editor.press({"c", "a", "1", "KP_2"});
    editor.expect("ca", 2);
    editor.report();
    editor.expect("cà", 2);
}

void fieldReset(TestEditor &editor) {
    editor.setDocument("cá", 2);
    editor.report();
    editor.reset();
    editor.setDocument("ex", 2);
    editor.press("2");
    editor.expect("ex2", 3);
}

void navigation(TestEditor &editor) {
    editor.setDocument("abc má", 6);
    editor.report();
    editor.press("Left");
    editor.expect("abc má", 5);
    editor.press("f");
    editor.expect("abc mfá", 6);
}

void vniInsideWord(TestEditor &editor) {
    editor.setDocument("test can", 8);
    editor.report();
    editor.press("Left");
    editor.report();
    editor.press("1");
    editor.expect("test cán", 7);
}

void confirmedCaretMove(TestEditor &editor) {
    editor.setDocument("test ", 5);
    editor.report();
    for (const auto *key : {"c", "a", "n"}) {
        editor.press(key);
        editor.report();
    }
    editor.expect("test can", 8);
    editor.setDocument("test can", 7);
    editor.report();
    editor.press("1");
    editor.expect("test cán", 7);
}

void caretMove(TestEditor &editor) {
    editor.setDocument("!", 0);
    editor.report();
    editor.press({"c", "a", "1", "n"});
    editor.expect("ca!", 2);
    editor.setDocument("ca!", 3);
    editor.report();
    // Tab forces the pending deadline path without waiting for the timer.
    editor.press("Tab");
    editor.expect("ca!", 3);
}

void replaceConfirmed(TestEditor &editor) {
    editor.setDocument("đã  cuối", 3);
    editor.report();
    editor.press("c");
    editor.report();
    editor.press("a");
    editor.report();
    editor.expect("đã ca cuối", 5);
    // A completion or an external edit can change the word without
    // causing a reset, focus change or any movement of the caret.
    editor.setDocument("đã má cuối", 5);
    editor.report();
}

void changedWord(TestEditor &editor) {
    replaceConfirmed(editor);
    editor.press("2");
    editor.expect("đã mà cuối", 5);
}

void changedWordAppend(TestEditor &editor) {
    replaceConfirmed(editor);
    editor.press("x");
    editor.expect("đã máx cuối", 6);
}

void changedWordBackspace(TestEditor &editor) {
    replaceConfirmed(editor);
    editor.press("BackSpace");
    editor.expect("đã m cuối", 4);
}

void changedBeforeConfirmation(TestEditor &editor) {
    editor.report();
    editor.press({"c", "a"});
    editor.report();
    editor.press("1");
    editor.expect("cá", 2);
    // The next report contains neither the original nor the updated spelling.
    editor.setDocument("!!", 2);
    editor.report();
    editor.press("2");
    editor.expect("!!2", 3);
}

void staleAfterSwitch(TestEditor &editor) {
    editor.setDocument("cá", 2);
    editor.report();
    editor.press("Control+space");
    editor.setDocument("!!", 2);
    editor.press("Control+space");
    editor.press("2");
    editor.expect("!!2", 3);
}

void freshAfterSwitch(TestEditor &editor) {
    editor.setDocument("!!", 2);
    editor.report();
    editor.press("Control+space");
    editor.setDocument("má", 2);
    editor.report();
    editor.press({"Control+space", "2"});
    editor.expect("mà", 2);
}

void delayedSameWidth(TestEditor &editor) {
    editor.report();
    editor.press({"c", "a"});
    editor.report();
    editor.press("1");
    editor.report("ca", 2);
    editor.press("2");
    editor.expect("cà", 2);
}

void waylandSameWidth(TestEditor &editor) {
    editor.report();
    editor.press({"c", "a"});
    editor.report();
    editor.press("1");
    editor.report("ca", 2);
    editor.press("2");
    // The retained source and the new spelling have the same length.
    // Wait for the new spelling before applying a second tone.
    editor.expect("cá", 2);
    editor.report();
    editor.expect("cà", 2);
}

void changedBeforeBackspace(TestEditor &editor) {
    editor.report();
    editor.press({"c", "a"});
    editor.report();
    editor.press("1");
    editor.setDocument("!!", 2);
    editor.report();
    editor.press("BackSpace");
    editor.expect("!", 1);
}

void vsCodePreedit(TestEditor &editor) {
    editor.report();
    editor.press({"c", "a", "1"});
    editor.expect("", 0);
    editor.press("space");
    editor.expect("cá ", 3);
}

void vsCodeRetone(TestEditor &editor) {
    vsCodePreedit(editor);
    editor.setDocument("giữ 🙂 má; cuối", 8);
    editor.report();
    editor.press({"2", "space"});
    editor.expect("giữ 🙂 mà ; cuối", 9);
    editor.setDocument("ca", 2);
    editor.report();
    editor.press({"1", "space"});
    editor.expect("ca1 ", 4);
    editor.setCapabilityFlags(CapabilityFlag::SurroundingText);
    editor.setDocument("má", 2);
    editor.report();
    editor.reset();
    editor.press({"2", "space"});
    editor.expect("má2 ", 4);
    for (auto flag : {CapabilityFlag::Sensitive, CapabilityFlag::Terminal, CapabilityFlag::Url}) {
        editor.setCapabilityFlags(CapabilityFlags(CapabilityFlag::SurroundingText) | flag);
        editor.setDocument("má", 2);
        editor.report();
        editor.press({"2", "space"});
        editor.expect("má2 ", 4);
    }
}

void vsCodeInterveningSpace(TestEditor &editor) {
    editor.setDocument("má cá", 2);
    editor.report();
    editor.press({"Right", "Right", "Right"});
    editor.report("má cá", 2);
    editor.press({"space", "2", "space"});
    editor.afterGuard = [](TestEditor &field) {
        field.expect("má cá 2 ", 8);
        FCITX_ASSERT(!field.deletions);
    };
}

void vsCodeCoalescedEmoji(TestEditor &editor) {
    editor.setDocument("giữ 🙂 má; cuối", 14);
    editor.report();
    editor.press("Home");
    editor.report();
    for (int i = 0; i < 8; ++i) {
        editor.press("Right");
    }
    editor.press({"2", "space"});
    for (auto pos : {1, 2, 4, 5, 6, 7, 8}) {
        editor.report("giữ 🙂 má; cuối", pos);
    }
    editor.afterGuard = [](TestEditor &field) {
        field.expect("giữ 🙂 mà ; cuối", 9);
    };
}

void vsCodeStaleBoundary(TestEditor &editor) {
    editor.setDocument("má", 2);
    editor.report();
    editor.press({"space", "2", "space"});
    editor.afterGuard = [](TestEditor &field) {
        field.expect("má 2 ", 5);
        FCITX_ASSERT(!field.deletions);
    };
}

void vsCodeStaleBoundaryEcho(TestEditor &editor, bool earlyEcho) {
    editor.setDocument("má cá", 2);
    editor.report();
    editor.press({"Right", "Right", "Right"});
    if (earlyEcho) {
        editor.report("má cá", 2);
    }
    editor.press("space");
    editor.report("má cá", 2);
    editor.press({"2", "space"});
    editor.afterGuard = [](TestEditor &field) {
        field.expect("má cá 2 ", 8);
        FCITX_ASSERT(!field.deletions);
    };
}

void vsCodePhantomAtOrigin(TestEditor &editor) {
    editor.report();
    editor.press({"c", "a", "1"});
    editor.report("c", 0);
    editor.press({"Left", "Right", "2", "x", "space"});
    editor.report("cáac", 2);
    editor.report("các", 1);
    editor.report();
    editor.afterGuard = [](TestEditor &field) {
        field.expect("cá2x ", 5);
        FCITX_ASSERT(!field.deletions);
    };
}

void vsCodeOneRetonePerReport(TestEditor &editor) {
    editor.setDocument("má", 1);
    editor.report();
    editor.press({"Right", "2", "space", "1", "space"});
    editor.report();
    editor.afterGuard = [](TestEditor &field) {
        field.expect("mà 1 ", 5);
        FCITX_ASSERT(field.deletions == 1);
    };
}

void vsCodeNativeBackspace(TestEditor &editor) {
    editor.setDocument("má cá", 5);
    editor.report();
    editor.press({"BackSpace", "2", "space"});
    editor.afterGuard = [](TestEditor &field) {
        field.expect("má c2 ", 6);
        // TestEditor counts the native Backspace as a deletion too.
        FCITX_ASSERT(field.deletions == 1);
    };
}

void vsCodeRestoredAfterUpdate(TestEditor &editor) {
    editor.setDocument("má", 2);
    editor.report();
    editor.press("space");
    editor.setDocument("má cá", 5);
    editor.report();
    editor.press({"2", "space"});
    editor.expect("má cà ", 6);
}

void vsCodeSwitch(TestEditor &editor) {
    editor.setDocument("má", 1);
    editor.report();
    editor.press({"Right", "2", "x", "space", "Control+space"});
    editor.afterGuard = [](TestEditor &field) {
        field.expect("má2x ", 5);
        FCITX_ASSERT(!field.deletions);
    };
}

void vsCodeCoalescedGrapheme(TestEditor &editor) {
    // A grapheme can consume two code points in one Right. Matching a
    // later predicted position alone cannot prove every move was applied.
    editor.setDocument("a\u0301 má cá", 0);
    editor.report();
    editor.press({"Right", "Right", "Right", "Right", "Right"});
    editor.setDocument("a\u0301 má cá", 6);
    editor.press({"2", "space"});
    for (auto pos : {2, 3, 4, 5}) {
        editor.report("a\u0301 má cá", pos);
    }
    editor.afterGuard = [](TestEditor &field) {
        field.expect("a\u0301 má 2 cá", 8);
        FCITX_ASSERT(!field.deletions);
    };
}

void passwordDropsPreedit(TestEditor &editor) {
    editor.report();
    editor.press({"c", "a", "1"});
    editor.expect("", 0);
    editor.setCapabilityFlags(CapabilityFlag::Password);
    editor.expect("", 0);
    editor.press({"x", "space"});
    editor.expect("x ", 2);
}

void vsCodeDelayedNavigation(TestEditor &editor) {
    editor.report();
    editor.press({"c", "a", "1"});
    // The VS Code Wayland trace includes stale preedit fragments *after*
    // the caret. They never appear in the saved document.
    editor.report("c", 0);
    editor.press("Left");
    editor.report("c", 0);
    editor.press({"Right", "2", "space"});
    editor.report("c", 0);
    editor.expect("cá", 2);
    editor.duringGuard = [](TestEditor &field) {
        field.report("các", 2);
        field.report("cáac", 1);
        FCITX_ASSERT(!field.deletions);
        field.report("cáac", 2);
    };
    editor.afterGuard = [](TestEditor &field) { field.expect("cà ", 3); };
}

void vsCodeDelayedEmoji(TestEditor &editor) {
    editor.setDocument("giữ 🙂 má; cuối", 5);
    editor.report();
    editor.press({"Right", "Right", "Right", "2", "space"});
    editor.expect("giữ 🙂 má; cuối", 8);
    editor.duringGuard = [](TestEditor &field) {
        field.report("giữ 🙂 má; cuối", 6);
        field.report("giữ 🙂 má; cuối", 7);
        field.report();
    };
    editor.afterGuard = [](TestEditor &field) { field.expect("giữ 🙂 mà ; cuối", 9); };
}

void vsCodeDelayedHome(TestEditor &editor) {
    editor.setDocument("má cá", 5);
    // A selection made during setup can outlive the End that collapsed it.
    editor.surroundingText().setText("má cá", 5, 0);
    editor.updateSurroundingText();
    editor.press("Home");
    editor.updateSurroundingText();
    // KWin can repeat the last position between each pair of keys.
    editor.report("má cá", 5);
    editor.press("Right");
    editor.report("má cá", 5);
    editor.press("Right");
    editor.report("má cá", 5);
    editor.press({"2", "space"});
    editor.expect("má cá", 2);
    editor.duringGuard = [](TestEditor &field) {
        field.report("má cá", 0);
        field.report("má cá", 1);
        field.report();
    };
    editor.afterGuard = [](TestEditor &field) { field.expect("mà  cá", 3); };
}

void vsCodeIntermediateCaret(TestEditor &editor) {
    editor.setDocument("má cá", 1);
    editor.report();
    editor.press({"Right", "Right", "Right", "Right"});
    // The report for the first Right arrives before the tone. Retoning
    // this word would overwrite cá using the spelling of má.
    editor.report("má cá", 2);
    editor.press({"2", "space"});
    editor.expect("má cá", 5);
    editor.afterGuard = [](TestEditor &field) { field.expect("má cá2 ", 7); };
}

void vsCodeUnknownOrigin(TestEditor &editor) {
    editor.setDocument("má cá", 1);
    editor.reset();
    editor.press({"Right", "Right", "Right", "Right"});
    // The first report may arrive after the tone was already held.
    editor.press({"2", "space"});
    editor.report("má cá", 2);
    editor.afterGuard = [](TestEditor &field) {
        field.expect("má cá2 ", 7);
        FCITX_ASSERT(!field.deletions);
    };
}

void vsCodeSamePrefix(TestEditor &editor) {
    editor.report();
    editor.press({"c", "a", "1"});
    editor.report("ac", 0);
    editor.press({"Left", "Right", "2", "space"});
    // A different document can share the just-committed prefix.
    editor.setDocument("cá mới", 2);
    editor.report();
    editor.afterGuard = [](TestEditor &field) {
        field.expect("cá mới", 2);
        FCITX_ASSERT(!field.deletions);
    };
}

void vsCodeCoalesced(TestEditor &editor) {
    editor.setDocument("má cá", 0);
    editor.report();
    editor.press({"Right", "Right", "Right", "Right", "Right"});
    editor.report("má cá", 2);
    editor.press({"2", "space"});
    editor.afterGuard = [](TestEditor &field) {
        field.expect("má cá2 ", 7);
        FCITX_ASSERT(!field.deletions);
    };
}

void vsCodeEdge(TestEditor &editor) {
    editor.setDocument("má cá", 1);
    editor.report();
    editor.press({"Right", "Right", "Right", "Right", "Right"});
    editor.report("má cá", 2);
    editor.press({"2", "space"});
    editor.afterGuard = [](TestEditor &field) {
        field.expect("má cá2 ", 7);
        FCITX_ASSERT(!field.deletions);
    };
}

void vsCodeReordered(TestEditor &editor) {
    editor.setDocument("má cá", 0);
    editor.report();
    editor.press({"End", "2", "space"});
    editor.report();
    // An intermediate position arrives after the apparent final report
    // but before the queued keys have been delivered.
    editor.report("má cá", 2);
    editor.afterGuard = [](TestEditor &field) {
        field.expect("má cá2 ", 7);
        FCITX_ASSERT(!field.deletions);
    };
}

void vsCodeLocalEnd(TestEditor &editor) {
    editor.setDocument("má\ncá", 0);
    editor.report();
    editor.press({"End", "2", "space"});
    editor.report();
    editor.afterGuard = [](TestEditor &field) {
        field.expect("má2 \ncá", 4);
        FCITX_ASSERT(!field.deletions);
    };
}

void vsCodeTransientSuffix(TestEditor &editor) {
    editor.report();
    editor.press({"c", "a", "1"});
    editor.report("ac", 0);
    editor.press({"Left", "Right", "2", "space"});
    editor.report("cáac", 1);
    editor.report();
    editor.afterGuard = [](TestEditor &field) {
        field.expect("cá2 ", 4);
        FCITX_ASSERT(!field.deletions);
    };
}

void vsCodePrivateTransition(TestEditor &editor) {
    for (bool confirmed : {false, true}) {
        editor.setDocument("má", 1);
        editor.report();
        editor.press({"Right", "2", "space"});
        if (confirmed) {
            editor.report();
        }
        editor.setCapabilityFlags(CapabilityFlag::Password);
        editor.setCapabilityFlags(CapabilityFlag::SurroundingText);
        editor.expect("má", 2);
        editor.report();
    }
    editor.press({"x", "space"});
    editor.expect("máx ", 4);
    editor.afterGuard = [](TestEditor &field) {
        field.expect("máx ", 4);
        FCITX_ASSERT(!field.deletions);
    };
}

void vsCodeNavigationInterrupted(TestEditor &editor) {
    editor.setDocument("má", 1);
    editor.report();
    editor.press({"Right", "2", "space"});
    editor.focusOut();
    editor.focusIn();
    editor.setDocument("cá", 2);
    editor.report();
    editor.press({"Left", "Right", "2", "space"});
    editor.expect("cá", 2);
    editor.setDocument("má", 2);
    editor.report();
    editor.press({"Left", "Right", "x", "space"});
    editor.expect("máx ", 4);
    editor.afterGuard = [](TestEditor &field) { field.expect("máx ", 4); };
}

void preeditOnly(TestEditor &editor) {
    vsCodePreedit(editor);
    editor.setDocument("má", 2);
    editor.report();
    editor.press({"2", "space"});
    editor.expect("má2 ", 4);
}

void immediateControl(TestEditor &editor) {
    editor.report();
    editor.press("c");
    editor.expect("c", 1);
    editor.report();
    editor.press("a");
    editor.report();
    editor.press("1");
    editor.expect("cá", 2);
}

void passwordReset(TestEditor &editor) {
    interruptComposition(editor);
    const CapabilityFlags bare{CapabilityFlag::Preedit, CapabilityFlag::FormattedPreedit,
                               CapabilityFlag::ClientUnfocusCommit,
                               CapabilityFlag::SurroundingText};
    editor.press("x");
    editor.expect("", 0);
    editor.setCapabilityFlags(bare | CapabilityFlag::Password | CapabilityFlag::Sensitive);
    editor.press("c");
    // Electron 43 re-enables text-input-v3 after the first password key.
    // No new content_type accompanies that enable.
    editor.reset();
    editor.setCapabilityFlags(bare);
    editor.report();
    editor.press({"a", "1", "space"});
    editor.expect("ca1 ", 4);
    FCITX_ASSERT(editor.inputPanel().clientPreedit().empty());

    editor.setDocument("má", 2);
    editor.report();
    editor.setCapabilityFlags(bare | CapabilityFlag::UppercaseWords);
    // Don't inherit a previous field's snapshot as the hint returns.
    editor.setDocument("ex", 2);
    editor.press({"2", "space"});
    editor.expect("ex", 2);
    editor.afterGuard = [](TestEditor &field) {
        field.expect("ex2 ", 4);
        field.setDocument("", 0);
        field.report();
        field.press({"c", "a", "1"});
        field.expect("", 0);
        FCITX_ASSERT(field.inputPanel().clientPreedit().toString() == "cá");
        field.press("space");
        field.expect("cá ", 3);
        field.press("Left");
        field.setDocument("má", 2);
        field.report();
        field.press("2");
        field.expect("mà", 2);
    };
}

void composeReplacement(TestEditor &editor) {
    editor.setCapabilityFlags(CapabilityFlags(CapabilityFlag::SurroundingText) |
                              CapabilityFlag::Preedit);
    editor.setDocument("má", 2);
    editor.report();
    editor.press("Control+a");
    // The toolkit reports the old collapsed caret until preedit starts.
    editor.press("a");
    editor.expect("má", 2);
    FCITX_ASSERT(editor.inputPanel().clientPreedit().toString() == "a");
    editor.setDocument("", 0);
    editor.report();
    editor.press({"6", "1"});
    FCITX_ASSERT(editor.inputPanel().clientPreedit().toString() == "ấ");
    editor.press("space");
    editor.expect("ấ ", 2);
    editor.report();
    editor.press({"c", "a"});
    editor.expect("ấ ca", 4);
    editor.report();
    editor.press("1");
    editor.expect("ấ cá", 4);

    editor.press("Control+a");
    editor.setDocument("", 0);
    editor.report("đầu má cuối", 0);
    editor.press({"a", "6", "1", "space"});
    // Firefox can still report fragments of the old selection at zero.
    editor.report("đầu má cuốiầu má cuối", 0);
    editor.press({"c", "a", "1", "space"});
    editor.expect("ấ cá ", 5);
    editor.report("ấ cá\u00a0", 5);
    editor.press("x");
    editor.expect("ấ cá x", 6);
}

void telexReplacement(TestEditor &editor) {
    editor.setCapabilityFlags(CapabilityFlags(CapabilityFlag::SurroundingText) |
                              CapabilityFlag::Preedit);
    editor.press("Control+a");
    editor.report("má", 2);
    editor.press({"s", "a", "w", "c", "s"});
    editor.expect("", 0);
    FCITX_ASSERT(editor.inputPanel().clientPreedit().toString() == "sắc");
    editor.press("space");
    editor.expect("sắc ", 4);
}

void gtk4Selection(TestEditor &editor) {
    editor.setCapabilityFlags(CapabilityFlags(CapabilityFlag::SurroundingText) |
                              CapabilityFlag::Preedit);
    editor.report();
    editor.press("Control+a");
    editor.press({"a", "6", "1"});
    const auto &panel = editor.inputPanel();
    if (editor.frontendName() == "ibus") {
        FCITX_ASSERT(panel.clientPreedit().empty());
        FCITX_ASSERT(panel.preedit().toString() == "ấ");
    } else {
        FCITX_ASSERT(panel.clientPreedit().toString() == "ấ");
    }
    editor.press("space");
    editor.expect("ấ ", 2);
    editor.press("x");
    FCITX_ASSERT(panel.clientPreedit().toString() == "x");
}

void firefoxWaylandLocation(TestEditor &editor) {
    editor.setCapabilityFlags(CapabilityFlags(CapabilityFlag::SurroundingText) |
                              CapabilityFlag::Preedit);
    editor.press("Control+l");
    editor.focusOut();
    editor.focusIn();
    editor.reset();
    editor.report("previous address", 0);
    editor.press("Control+a");
    editor.press("c");
    editor.expect("c", 1);
    FCITX_ASSERT(editor.inputPanel().clientPreedit().empty());

    // The address bar reports its changing completion after the collapsed caret.
    editor.report("c first suggestion", 1);
    editor.press("a");
    editor.report("ca another suggestion", 2);
    editor.press("n");
    editor.report();
    editor.press("1");
    editor.expect("cán", 3);

    editor.reset();
    editor.setDocument("má", 2);
    editor.report();
    editor.press({"Control+l", "Escape", "Control+a", "a", "6", "1"});
    editor.expect("má", 2);
    FCITX_ASSERT(editor.inputPanel().clientPreedit().toString() == "ấ");
}

void gtkFirefox(TestEditor &editor) {
    const auto caps = CapabilityFlags(CapabilityFlag::SurroundingText) | CapabilityFlag::Preedit;
    editor.setCapabilityFlags(caps);
    editor.report();
    editor.press({"c", "a", "1"});
    editor.expect("", 0);
    FCITX_ASSERT(editor.inputPanel().clientPreedit().toString() == "cá");
    editor.press({"Shift_R", "Shift_R", "space"});
    editor.expect("ca1 ", 4);
    // GTK can drop SurroundingText while leaving client preedit enabled.
    editor.setCapabilityFlags(CapabilityFlag::Preedit);
    editor.press("space");
    FCITX_ASSERT(editor.preeditAtCommit == " ");
    editor.press({"c", "a", "1"});
    FCITX_ASSERT(editor.inputPanel().clientPreedit().toString() == "cá");
    editor.press("space");
    editor.expect("ca1  cá ", 8);
    editor.setCapabilityFlags(caps);
    editor.reset();
    editor.setDocument("má", 2);
    editor.report();
    editor.press("2");
    editor.expect("mà", 2);

    // After a GTK reset the field can have changed at the same offset.
    editor.reset();
    editor.setDocument("ex", 2);
    editor.press({"2", "space"});
    editor.expect("ex2 ", 4);
    editor.reset();
    editor.setCapabilityFlags(caps | CapabilityFlag::Sensitive);
    editor.setDocument("má", 2);
    editor.report();
    editor.press({"2", "space"});
    editor.expect("má2 ", 4);
}

void gtkFirefoxPreeditCapabilityDrop(TestEditor &editor) {
    const auto caps = CapabilityFlags(CapabilityFlag::SurroundingText) | CapabilityFlag::Preedit;
    editor.setCapabilityFlags(caps);
    editor.setDocument("cà ", 3);
    editor.report();
    editor.press({"a", "6", "1", "space"});
    editor.expect("cà ấ ", 5);
    // The client has yet to report the prior commit, but can show new preedit.
    editor.press("c");
    FCITX_ASSERT(editor.inputPanel().clientPreedit().toString() == "c");
    editor.setCapabilityFlags(CapabilityFlag::Preedit);
    editor.press("a");
    FCITX_ASSERT(editor.inputPanel().clientPreedit().toString() == "ca")
        << editor.inputPanel().clientPreedit().toString();
    editor.setCapabilityFlags(caps);
    editor.report();
    editor.press({"1", "2", "space"});
    editor.expect("cà ấ cà ", 8);
}

void gtkFirefoxStalePreedit(TestEditor &editor) {
    editor.setCapabilityFlags(CapabilityFlags(CapabilityFlag::SurroundingText) |
                              CapabilityFlag::Preedit);
    editor.setDocument("cá! ", 4);
    editor.report("c", 1);
    editor.press({"c", "a", "s"});
    FCITX_ASSERT(editor.inputPanel().clientPreedit().toString() == "cá");
    editor.press("space");
    editor.expect("cá! cá ", 7);
}

enum class Mode { Immediate, Preedit, PlainPreedit, ImmediateAndModify,
                  VSCodeRetone, VSCodeImmediate };

struct Scenario {
    std::string_view name;
    void (*run)(TestEditor &);
    const char *inputMethod = "VNI";
    const char *program = "org.mozilla.firefox";
    Mode mode = Mode::Immediate;
    const char *frontend = "wayland";
    bool preeditList = false;
    bool standalone = false;
};

constexpr std::array scenarios{
    Scenario{"electron-password", passwordReset, "VNI", "electron"},
    Scenario{"wayland-delayed-report", delayedReport, "VNI", "org.example.Editor"},
    Scenario{"ibus-delayed-report", delayedReport, "VNI", "python3", Mode::Immediate, "ibus"},
    Scenario{"ozone-field-change", ozoneFieldChange, "VNI", "chromium"},
    Scenario{"ozone-focus-change", ozoneFocusChange, "VNI", "chromium"},
    Scenario{"ozone-reset", ozoneReset, "VNI", "electron"},
    Scenario{"ozone-corrected-caret", ozoneCorrectedCaret, "VNI", "chromium"},
    Scenario{"ozone-editing", ozoneEditing, "VNI", "Electron"},
    Scenario{"ozone-interrupt", ozoneInterrupt, "VNI", "chromium"},
    Scenario{"compose-replacement", composeReplacement},
    Scenario{"telex-replacement", telexReplacement, "Telex"},
    Scenario{"gtk4-ibus-selection", gtk4Selection, "VNI", "gtk4-im:editor", Mode::Preedit, "ibus"},
    Scenario{"gtk4-dbus-selection", gtk4Selection, "VNI", "gtk4-im:editor", Mode::Preedit, "dbus"},
    Scenario{"firefox-wayland-location", firefoxWaylandLocation},
    Scenario{"firefox-dbus", gtkFirefox, "VNI", "org.mozilla.firefox", Mode::Immediate, "dbus"},
    Scenario{"firefox-ibus", gtkFirefox, "VNI", "gtk3-im:firefox", Mode::Immediate, "ibus"},
    Scenario{"firefox-preedit-capability-drop", gtkFirefoxPreeditCapabilityDrop, "VNI",
             "org.mozilla.firefox", Mode::ImmediateAndModify, "dbus"},
    Scenario{"firefox-standalone-capability-drop", gtkFirefoxPreeditCapabilityDrop, "VNI",
             "org.mozilla.firefox", Mode::ImmediateAndModify, "dbus", false, true},
    Scenario{"firefox-stale-preedit", gtkFirefoxStalePreedit, "Telex", "org.mozilla.firefox",
             Mode::PlainPreedit, "dbus"},
    Scenario{"delayed-report", delayedReport},
    Scenario{"delayed-direct-append", delayedDirectAppend, "Telex", "editor", Mode::Immediate, "dbus"},
    Scenario{"late-initial-unverified", lateInitialUnverified, "VNI", "editor", Mode::Immediate, "dbus"},
    Scenario{"late-initial-prefilled", lateInitialPrefilled, "VNI", "editor", Mode::Immediate, "dbus"},
    Scenario{"late-initial-caret-moved", lateInitialCaretMoved, "VNI", "editor", Mode::Immediate, "dbus"},
    Scenario{"late-initial-caret-reversed", lateInitialCaretReversed, "VNI", "editor", Mode::Immediate, "dbus"},
    Scenario{"late-initial-cleared", lateInitialCleared, "VNI", "editor", Mode::Immediate, "dbus"},
    Scenario{"late-initial-shortened", lateInitialShortened, "VNI", "editor", Mode::Immediate, "dbus"},
    Scenario{"late-initial-caret", lateInitialCaret, "VNI", "editor", Mode::Immediate, "dbus"},
    Scenario{"late-initial-replacement", lateInitialReplacement, "VNI", "editor", Mode::Immediate, "dbus"},
    Scenario{"late-prefix-replacement", latePrefixReplacement, "VNI", "editor", Mode::Immediate, "dbus"},
    Scenario{"late-initial-prefix", lateInitialPrefix, "Telex", "editor", Mode::Immediate, "dbus"},
    Scenario{"direct-confirmed-caret-move", confirmedCaretMove, "VNI", "editor", Mode::Immediate, "dbus"},
    Scenario{"direct-changed-before-confirmation", changedBeforeConfirmation, "VNI", "editor", Mode::Immediate, "dbus"},
    Scenario{"chrome-delayed", ozoneDelayedReport, "VNI", "google-chrome"},
    Scenario{"electron-delayed", ozoneDelayedReport, "VNI", "Electron"},
    Scenario{"delayed-shift", delayedShift},
    Scenario{"delayed-before-suffix", delayedBeforeSuffix},
    Scenario{"prefix-before-caret", prefixBeforeCaret},
    Scenario{"contenteditable-space", contentEditableSpace},
    Scenario{"delayed-caret", delayedCaret},
    Scenario{"typing-during-caret-delay", typingDuringCaretDelay},
    Scenario{"replace-after-caret-delay", replaceAfterCaretDelay},
    Scenario{"caret-move-and-type", caretMoveAndType},
    Scenario{"caret-move-and-backspace", caretMoveAndBackspace},
    Scenario{"changed-context", changedContext},
    Scenario{"changed-context-after-move", changedContextAfterMove},
    Scenario{"replacement-then-old-report", replacementThenOldReport},
    Scenario{"caret-delay-timeout", caretDelayTimeout},
    Scenario{"caret-delay-then-prefix", caretDelayThenPrefix},
    Scenario{"confirmed-caret-move", confirmedCaretMove},
    Scenario{"vni-inside-word", vniInsideWord},
    Scenario{"guard-reordered-different-caret", guardReorderedAfterDifferentCaret},
    Scenario{"replacement-before-word", replacementBeforeWord},
    Scenario{"guard-prefix-with-suffix", guardPrefixWithSuffix},
    Scenario{"guard-normalized-prefix", guardNormalizedPrefix},
    Scenario{"guard-advancing-prefix", guardPrefixAdvances},
    Scenario{"guard-previous-spelling-replaced", guardPreviousSpellingReplaced, "Telex"},
    Scenario{"guard-chained-rewrite-replaced", guardChainedRewriteReplaced},
    Scenario{"guard-chained-prior-replaced", guardChainedPriorReplaced},
    Scenario{"guard-chained-prior-confirmed", guardChainedPriorConfirmed},
    Scenario{"guard-chained-prior-prefix", guardChainedPriorPrefix},
    Scenario{"guard-same-word-new-context", guardSameWordNewContext, "Telex"},
    Scenario{"guard-same-word-new-suffix", guardSameWordNewSuffix, "Telex"},
    Scenario{"guard-move-prefix-backspace", guardMoveThenPrefixBackspace},
    Scenario{"delayed-burst", delayedBurst},
    Scenario{"delayed-shape-then-tone", delayedShapeThenTone, "Telex"},
    Scenario{"reordered-report", reorderedReport},
    Scenario{"overlapping-tones", overlappingTones, "Telex"},
    Scenario{"shortened-word-delayed-boundary", [](auto &editor) {
        shortenedWordBeforeDelayedBoundary(editor, BoundaryReport::Fresh);
    }, "Telex"},
    Scenario{"guard-shortened-word-delayed-boundary", [](auto &editor) {
        shortenedWordBeforeDelayedBoundary(editor, BoundaryReport::Replaced);
    }, "Telex"},
    Scenario{"shortened-word-repeated-report", [](auto &editor) {
        shortenedWordBeforeDelayedBoundary(editor, BoundaryReport::Delayed);
    }, "Telex"},
    Scenario{"delayed-folded-boundary", delayedFoldedBoundary, "Telex"},
    Scenario{"buffered-space", [](auto &editor) {
        shortenedWordBeforeDelayedBoundary(editor, BoundaryReport::Fresh, true);
    }, "Telex"},
    Scenario{"guard-buffered-space", [](auto &editor) {
        shortenedWordBeforeDelayedBoundary(editor, BoundaryReport::Replaced, true);
    }, "Telex"},
    Scenario{"delayed-buffered-space", [](auto &editor) {
        shortenedWordBeforeDelayedBoundary(editor, BoundaryReport::Delayed, true);
    }, "Telex"},
    Scenario{"previous-spelling-caret", previousSpellingWithLaggingCaret, "Telex"},
    Scenario{"delayed-raw-restore", delayedRawRestore},
    Scenario{"unconfirmed-literal", unconfirmedLiteral},
    Scenario{"switch-while-waiting", switchWhileWaiting},
    Scenario{"replaced-while-waiting", replacedWhileWaiting},
    Scenario{"replaced-after-literal", replacedAfterLiteral},
    Scenario{"surplus-backspace", surplusBackspace},
    Scenario{"boundary-backspace", boundaryBackspace},
    Scenario{"native-backspace-space", nativeBackspaceSpace},
    Scenario{"native-backspace-switch", nativeBackspaceSwitch},
    Scenario{"native-backspace-letter", nativeBackspaceLetter},
    Scenario{"native-backspace-preedit", nativeBackspacePreedit, "Telex", "org.mozilla.firefox", Mode::PlainPreedit},
    Scenario{"native-backspace-burst", nativeBackspaceBurst},
    Scenario{"native-backspace-text-first", [](auto &editor) { nativeBackspaceSplit(editor, true); }},
    Scenario{"native-backspace-caret-first", [](auto &editor) { nativeBackspaceSplit(editor, false); }},
    Scenario{"native-backspace-empty-field", nativeBackspaceEmptyField},
    Scenario{"native-backspace-stale-tone", nativeBackspaceStaleTone},
    Scenario{"native-backspace-coalesced", nativeBackspaceCoalesced},
    Scenario{"native-backspace-slow", nativeBackspaceSlow},
    Scenario{"native-backspace-acknowledged", nativeBackspaceAcknowledged},
    Scenario{"native-backspace-rewrite",
             [](auto &editor) { nativeBackspaceRewrite(editor, RewriteReport::Combined); }},
    Scenario{"native-backspace-rewrite-split",
             [](auto &editor) { nativeBackspaceRewrite(editor, RewriteReport::Split); }},
    Scenario{"native-backspace-rewrite-partial",
             [](auto &editor) { nativeBackspaceRewrite(editor, RewriteReport::Partial); }},
    Scenario{"native-backspace-rewrite-changed",
             [](auto &editor) { nativeBackspaceRewrite(editor, RewriteReport::Changed); }},
    Scenario{"native-backspace-early-removal",
             [](auto &editor) { nativeBackspaceEarlyEcho(editor, EarlyEcho::Removal); }},
    Scenario{"native-backspace-early-burst",
             [](auto &editor) { nativeBackspaceEarlyEcho(editor, EarlyEcho::Burst); }},
    Scenario{"native-backspace-early-append",
             [](auto &editor) { nativeBackspaceEarlyEcho(editor, EarlyEcho::Append); }},
    Scenario{"native-backspace-lost-capability", nativeBackspaceLostCapability,
             "Telex", "org.mozilla.firefox", Mode::PlainPreedit},
    Scenario{"native-backspace-unreported", nativeBackspaceUnreported},
    Scenario{"native-backspace-word", nativeBackspaceWord},
    Scenario{"native-backspace-reset", nativeBackspaceReset},
    Scenario{"native-backspace-field-change", nativeBackspaceFieldChange},
    Scenario{"keypad", keypad},
    Scenario{"field-reset", fieldReset},
    Scenario{"navigation", navigation, "Telex"},
    Scenario{"caret-move", caretMove},
    Scenario{"changed-word", changedWord, "VNI", "editor"},
    Scenario{"changed-word-append", changedWordAppend, "VNI", "editor"},
    Scenario{"changed-word-backspace", changedWordBackspace, "VNI", "editor"},
    Scenario{"changed-before-confirmation", changedBeforeConfirmation, "VNI", "editor"},
    Scenario{"stale-after-switch", staleAfterSwitch, "VNI", "editor"},
    Scenario{"fresh-after-switch", freshAfterSwitch, "VNI", "editor"},
    Scenario{"delayed-same-width", delayedSameWidth, "VNI", "editor", Mode::Immediate, "test"},
    Scenario{"wayland-same-width", waylandSameWidth, "VNI", "editor"},
    Scenario{"changed-before-backspace", changedBeforeBackspace, "VNI", "editor"},
    Scenario{"vscode-retone", vsCodeRetone, "VNI", "com.microsoft.VSCode", Mode::VSCodeRetone},
    Scenario{"vscode-intervening-space", vsCodeInterveningSpace, "VNI", "com.microsoft.VSCode", Mode::VSCodeRetone},
    Scenario{"vscode-coalesced-emoji", vsCodeCoalescedEmoji, "VNI", "com.microsoft.VSCode", Mode::VSCodeRetone},
    Scenario{"vscode-stale-boundary", vsCodeStaleBoundary, "VNI", "com.microsoft.VSCode", Mode::VSCodeRetone},
    Scenario{"vscode-stale-boundary-echo", [](auto &editor) {
        vsCodeStaleBoundaryEcho(editor, true);
    }, "VNI", "com.microsoft.VSCode", Mode::VSCodeRetone},
    Scenario{"vscode-late-echo", [](auto &editor) {
        vsCodeStaleBoundaryEcho(editor, false);
    }, "VNI", "com.microsoft.VSCode", Mode::VSCodeRetone},
    Scenario{"vscode-phantom-origin", vsCodePhantomAtOrigin, "VNI", "com.microsoft.VSCode", Mode::VSCodeRetone},
    Scenario{"vscode-consumed", vsCodeOneRetonePerReport, "VNI", "com.microsoft.VSCode", Mode::VSCodeRetone},
    Scenario{"vscode-native-backspace", vsCodeNativeBackspace, "VNI", "com.microsoft.VSCode", Mode::VSCodeRetone},
    Scenario{"vscode-fresh", vsCodeRestoredAfterUpdate, "VNI", "com.microsoft.VSCode", Mode::VSCodeRetone},
    Scenario{"vscode-switch", vsCodeSwitch, "VNI", "com.microsoft.VSCode", Mode::VSCodeRetone},
    Scenario{"vscode-coalesced-grapheme", vsCodeCoalescedGrapheme, "VNI", "com.microsoft.VSCode", Mode::VSCodeRetone},
    Scenario{"vscode-switch-password", passwordDropsPreedit, "VNI", "com.microsoft.VSCode", Mode::VSCodeRetone},
    Scenario{"password-drops-preedit", passwordDropsPreedit, "VNI", "org.example.Editor", Mode::PlainPreedit},
    Scenario{"vscode-nav", vsCodeDelayedNavigation, "VNI", "com.microsoft.VSCode", Mode::VSCodeRetone},
    Scenario{"vscode-home", vsCodeDelayedHome, "VNI", "com.microsoft.VSCode", Mode::VSCodeRetone},
    Scenario{"vscode-emoji", vsCodeDelayedEmoji, "VNI", "com.microsoft.VSCode", Mode::VSCodeRetone},
    Scenario{"vscode-intermediate", vsCodeIntermediateCaret, "VNI", "com.microsoft.VSCode", Mode::VSCodeRetone},
    Scenario{"vscode-unknown", vsCodeUnknownOrigin, "VNI", "com.microsoft.VSCode", Mode::VSCodeRetone},
    Scenario{"vscode-prefix", vsCodeSamePrefix, "VNI", "com.microsoft.VSCode", Mode::VSCodeRetone},
    Scenario{"vscode-interrupted", vsCodeNavigationInterrupted, "VNI", "com.microsoft.VSCode", Mode::VSCodeRetone},
    Scenario{"vscode-coalesced", vsCodeCoalesced, "VNI", "com.microsoft.VSCode", Mode::VSCodeRetone},
    Scenario{"vscode-edge", vsCodeEdge, "VNI", "com.microsoft.VSCode", Mode::VSCodeRetone},
    Scenario{"vscode-reordered", vsCodeReordered, "VNI", "com.microsoft.VSCode", Mode::VSCodeRetone},
    Scenario{"vscode-local-end", vsCodeLocalEnd, "VNI", "com.microsoft.VSCode", Mode::VSCodeRetone},
    Scenario{"vscode-transient", vsCodeTransientSuffix, "VNI", "com.microsoft.VSCode", Mode::VSCodeRetone},
    Scenario{"vscode-private", vsCodePrivateTransition, "VNI", "com.microsoft.VSCode", Mode::VSCodeRetone},
    Scenario{"vscode-default", preeditOnly, "VNI", "com.microsoft.VSCode", Mode::Preedit},
    Scenario{"vscode-immediate", preeditOnly, "VNI", "com.microsoft.VSCode", Mode::VSCodeImmediate},
    Scenario{"vscode-other-id", preeditOnly, "VNI", "code", Mode::VSCodeRetone},
    Scenario{"preedit-list", preeditOnly, "VNI", "gtk3-im:editor", Mode::Immediate, "ibus", true},
    Scenario{"preedit-list-exact", immediateControl, "VNI", "editor", Mode::Immediate, "ibus", true},
    Scenario{"preedit-list-office", preeditOnly, "VNI", "soffice.bin", Mode::Immediate, "dbus", true},
    Scenario{"preedit-list-code", preeditOnly, "VNI", "com.microsoft.VSCode",
             Mode::VSCodeRetone, "wayland", true},
};

void configure(Instance &instance, const Scenario &scenario) {
    auto *unikey = instance.addonManager().addon("unikey", true);
    FCITX_ASSERT(unikey);

    auto group = instance.inputMethodManager().currentGroup();
    group.inputMethodList().clear();
    group.inputMethodList().push_back(InputMethodGroupItem("keyboard-us"));
    group.inputMethodList().push_back(InputMethodGroupItem("unikey"));
    group.setDefaultInputMethod("");
    instance.inputMethodManager().setGroup(group);

    RawConfig config;
    const auto mode = scenario.mode;
    config.setValueByPath("InputMethod", scenario.inputMethod);
    config.setValueByPath("StandaloneVNI", scenario.standalone ? "True" : "False");
    config.setValueByPath("OutputCharset", "Unicode");
    const bool immediate = mode == Mode::Immediate || mode == Mode::ImmediateAndModify ||
                           mode == Mode::VSCodeImmediate;
    config.setValueByPath("ImmediateCommit", immediate ? "True" : "False");
    config.setValueByPath("ModifySurroundingText",
                          mode == Mode::Immediate || mode == Mode::PlainPreedit ? "False" : "True");
    if (mode == Mode::VSCodeRetone || mode == Mode::VSCodeImmediate) {
        config.setValueByPath("VSCodeSurroundingEditing", "True");
    }
    if (scenario.preeditList) {
        config.setValueByPath("ModifySurroundingText", "True");
        config.setValueByPath("LibreOfficeDirectEditing", "True");
        config.setValueByPath("PreeditApplications/0", "soffice.bin");
        config.setValueByPath("PreeditApplications/1", "gtk3-im:editor");
        config.setValueByPath("PreeditApplications/2", "com.microsoft.VSCode");
    }
    config.setValueByPath("SpellCheck", mode == Mode::PlainPreedit ? "True" : "False");
    config.setValueByPath("Macro", "False");
    config.setValueByPath("AutoNonVnRestore", "False");
    setTestConfig(unikey, config);
}

} // namespace

int main(int argc, char **argv) {
    FCITX_ASSERT(argc == 2);
    const auto scenario =
        std::find_if(scenarios.begin(), scenarios.end(),
                     [&](const auto &item) { return item.name == argv[1]; });
    FCITX_ASSERT(scenario != scenarios.end()) << "Unknown scenario " << argv[1];

    setupTestingEnvironmentPath(TESTING_BINARY_DIR, {"bin"},
                                {TESTING_BINARY_DIR "/test"});
    char arg0[] = "testdelivery";
    char arg1[] = "--disable=all";
    char arg2[] = "--enable=testim,unikey";
    char *fcitxArgv[] = {arg0, arg1, arg2};
    Instance instance(FCITX_ARRAY_SIZE(fcitxArgv), fcitxArgv);
    instance.addonManager().registerDefaultLoader(nullptr);

    EventDispatcher dispatcher;
    dispatcher.attach(&instance.eventLoop());
    std::unique_ptr<TestEditor> editor;
    std::unique_ptr<EventSourceTime> progressTimer;
    std::unique_ptr<EventSourceTime> verifyTimer;
    auto finish = [&] {
        editor.reset();
        dispatcher.detach();
        instance.exit();
    };
    unsigned refreshes = 0;
    std::function<void()> delayedReport;
    dispatcher.schedule([&] {
        configure(instance, *scenario);
        editor = std::make_unique<TestEditor>(instance, scenario->program, scenario->frontend);
        scenario->run(*editor);
        if (editor->duringGuard) {
            progressTimer = instance.eventLoop().addTimeEvent(
                CLOCK_MONOTONIC, now(CLOCK_MONOTONIC) + 90000, 1000,
                [&](EventSourceTime *, uint64_t) {
                    editor->duringGuard(*editor);
                    return true;
                });
            progressTimer->setOneShot();
        }
        if (editor->afterGuard) {
            const bool timeout = scenario->run == nativeBackspaceUnreported ||
                                 scenario->run == nativeBackspaceLostCapability ||
                                 scenario->run == nativeBackspaceStaleTone ||
                                 scenario->mode == Mode::VSCodeRetone;
            const auto wait = timeout ? 250000 : 150000;
            verifyTimer = instance.eventLoop().addTimeEvent(
                CLOCK_MONOTONIC, now(CLOCK_MONOTONIC) + wait, 1000,
                [&](EventSourceTime *, uint64_t) {
                    editor->afterGuard(*editor);
                    finish();
                    return true;
                });
            verifyTimer->setOneShot();
        } else if (scenario->run == delayedBurst) {
            delayedReport = [&] {
                if (++refreshes < 4) {
                    editor->nextRefresh = delayedReport;
                    return;
                }
                dispatcher.schedule([&] {
                    editor->report();
                    editor->expect("cán ", 4);
                    finish();
                });
            };
            editor->nextRefresh = delayedReport;
        } else if (scenario->run == reorderedReport) {
            // Firefox can continue reporting the earlier spelling. Deliver
            // that report after a real refresh request from the engine.
            editor->nextRefresh = [&] {
                dispatcher.schedule([&] {
                    editor->expect("cá2", 3);
                    editor->report("ca", 2);
                    editor->expect("cá2", 3);
                    editor->report();
                    editor->expect("cà", 2);
                    finish();
                });
            };
        } else {
            finish();
        }
    });
    return instance.exec();
}
