// SPDX-License-Identifier: GPL-2.0-or-later
#include "edit-plan.h"
#include "edit-session.h"
#include "utf8.h"
#include <cstdlib>
#include <iostream>

using namespace viet;

namespace {

void check(bool ok, const char *description) {
    if (!ok) {
        std::cerr << "Failed: " << description << '\n';
        std::exit(EXIT_FAILURE);
    }
}

void expect(Edit edit, Action action, std::size_t remove, std::string_view insert,
            const char *description) {
    check(edit.action == action && edit.remove == remove && edit.insert == insert,
          description);
}

void testSession() {
    EditSession session;
    session.update("w", {'w'}, 0);
    session.update("wa", {'w', 'a'});
    check(session.restorePrefix("w", [](const auto &keys) {
        check(keys.size() == 1 && keys.front().passThrough, "literal W survives replay");
        return "w";
    }), "restore previous spelling");
    check(session.snapshotCount() == 1, "discard undone history");

    session.clearWord();
    session.seed({{'m'}, {0, false, 42}}, 1);
    session.update("mà", {'m', '2'});
    check(session.restore([](const auto &keys) {
        check(keys.size() == 3 && keys[1].rebuilt == 42 &&
                  keys[2].sym == '2', "append after rebuilt vowel");
        return "mà";
    }), "replay seeded word");
    check(!session.restorePrefix("m", [](const auto &) { return "a"; }),
          "reject same-length replay with different text");
    check(session.word() == "mà" && session.strokeCount() == 3,
          "failed search preserves history");

    const auto space = [](unsigned char c) { return c == ' '; };
    session.remember("mà  ", space);
    session.clearWord();
    check(!session.active() && session.fallback() == "mà" &&
              session.fallbackLength() == 2, "retain one word across boundary");
    session.remember("a b", space);
    check(session.fallback().empty(), "reject multiword recovery");
}

void testUtf8() {
    const std::string unicode = "aàế🙂";
    check(utf8::lengthValidated(unicode) == 4,
          "count one through four byte code points");
    check(utf8::byteOffset(unicode, 0) == 0 &&
              utf8::byteOffset(unicode, 2) == 3 &&
              utf8::byteOffset(unicode, 3) == 6 &&
              utf8::byteOffset(unicode, 4) == unicode.size(),
          "translate character indices into byte offsets");
    check(utf8::lengthValidated("\xf4\x8f\xbf\xbf") == 1,
          "accept the highest Unicode scalar value");
    check(utf8::sameTextWithNormalizedSpaces("🙂 cách\u00a0", "🙂\u00a0cách ") &&
              !utf8::sameTextWithNormalizedSpaces("má ", "mà ") &&
              !utf8::sameTextWithNormalizedSpaces("a b", "a\tb") &&
              !utf8::sameTextWithNormalizedSpaces("a", "a\u00a0"),
          "only equivalent browser spaces match");

    const Snapshot field{"má", 2, 2, 2, true, false, true, false};
    for (const std::string invalid : {"\x80", "\xc0\xaf", "\xe0\x9f\x80",
                                      "\xed\xa0\x80", "\xf0\x8f\xbf\xbf",
                                      "\xf4\x90\x80\x80", "\xf0\x9f\x99",
                                      "\xc2" "a"}) {
        check(utf8::lengthValidated(invalid) == utf8::INVALID_LENGTH,
              "reject malformed UTF-8");
        expect(planEdit({}, field, invalid, "mà"), Action::Decline, 0, "",
               "reject deletion with a malformed source word");

        EditSession session;
        session.update("má", {'m', 'a', 's'});
        session.update(invalid, {'m', 'a', 's'});
        check(!session.active(), "discard malformed composition");
        const auto space = [](unsigned char c) { return c == ' '; };
        session.remember("má", space);
        session.remember(invalid, space);
        check(session.fallback().empty() && session.fallbackLength() == 0,
              "discard malformed fallback");
    }
}

// Separate the application's buffer, the last delivered snapshot and
// the IME's prediction. The client may apply a delete relative to either
// caret, even when the same report and request crossed the boundary.
struct SimulatedClient {
    std::string actual = "chao";
    std::size_t caret = 4;
    std::string intended = "chao";
    Snapshot reported{"cha", 3, 3, 4, true, false, true, false};

    CursorChange observe() const {
        return classifyCursor(reported, true, true, intended, "");
    }

    std::string apply(std::size_t deletionCursor, const std::string &after) {
        const auto edit = planEdit(policyFor("firefox"), reported, intended, after);
        check(edit.action == Action::Commit && edit.remove <= deletionCursor &&
                  deletionCursor <= caret, "valid simulated edit");
        intended = after;
        auto at = [this](std::size_t pos) {
            return actual.begin() + utf8::byteOffset(actual, pos);
        };
        actual.erase(at(deletionCursor - edit.remove), at(deletionCursor));
        caret = deletionCursor - edit.remove;
        const auto intermediate = actual;
        actual.insert(at(caret), edit.insert.begin(), edit.insert.end());
        caret += utf8::lengthValidated(edit.insert);
        return intermediate;
    }
};

void testReportOrder() {
    SimulatedClient late;
    check(late.observe() == CursorChange::Ignore, "late insertion report");
    auto staleDelete = late;
    check(late.apply(late.caret, "chào") == "ch" && late.actual == late.intended,
          "late report alone need not corrupt the word");
    check(staleDelete.apply(staleDelete.reported.cursor, "chào") == "co" &&
              staleDelete.actual == "càoo" && staleDelete.caret == 3,
          "stale deletion endpoint reproduces the Firefox event sequence");

    SimulatedClient shape{"tie", 3, "tie",
                          {"ti", 2, 2, 3, true, false, true, false}};
    check(shape.apply(shape.reported.cursor, "tiê") == "te" &&
              shape.actual == "têe" && shape.caret == 2,
          "stale endpoint also explains the missing i in tiếng");

    // Firefox reported tiê at 3 while the DOM already held tiêng at 5.
    // Ending the delete at 4 reproduces the stranded final g. Neither the
    // last report nor the predicted caret tells us where GTK applied it.
    SimulatedClient tone{"tiêng", 5, "tiêng",
                         {"tiê", 3, 3, 5, true, false, true, false}};
    auto currentTone = tone;
    check(currentTone.apply(5, "tiếng") == "ti" && currentTone.actual == "tiếng",
          "tone edit succeeds at the live caret");
    check(tone.apply(4, "tiếng") == "tg" && tone.actual == "tếngg" &&
              tone.caret == 4, "intermediate deletion endpoint strands the final g");

    SimulatedClient reordered;
    reordered.reported = {"chao", 4, 4, 4, true, false, true, false};
    check(reordered.observe() == CursorChange::Anchor, "current report first");
    reordered.reported = {"cha", 3, 3, 4, true, false, true, false};
    check(reordered.observe() == CursorChange::Ignore, "older report arrives last");
    reordered.apply(reordered.caret, "chào");
    check(reordered.actual == reordered.intended, "reordered reports with live caret");

    SimulatedClient missing;
    missing.reported = {"", 0, 0, 4, false, false, true, false};
    check(missing.observe() == CursorChange::Ignore, "no client update");
    missing.apply(missing.caret, "chào");
    check(missing.actual == missing.intended, "missing report with live caret");

    SimulatedClient moved;
    moved.caret = 3;
    moved.reported.text = moved.actual;
    check(moved.observe() == CursorChange::Moved, "real move invalidates old word");
}

} // namespace

int main() {
    Snapshot old{"🙂ca!", 3, 3, 3, true, false, true, false};
    check(canAppendLiteral(old, "ca", "cá", "ca1"), "raw undo can append a literal");
    check(!canAppendLiteral(old, "ca", "cá", "cà") &&
          !canAppendLiteral(old, "ca", "cán", "ca1") &&
          !canAppendLiteral(old, "mẹ", "cá", "ca1"), "reject ambiguous raw undo");
    check(canAppendLiteral(old, "ca", "cá", "cà", true), "second tone over delayed spelling");
    check(!canAppendLiteral(old, "ca", "cá", "mà", true),
          "never change the common prefix");
    check(canAppendLiteral({"a", 1, 1, 1, true, false, true, false}, "a", "â", "ấ", true),
          "append the tone key while the shape is unconfirmed");
    old.anchor = 2;
    check(!canAppendLiteral(old, "ca", "cá", "ca1"), "never restore over selection");
    old.cursor = 2;
    check(!canAppendLiteral(old, "ca", "cá", "ca1"), "never restore after caret change");
    ClientFeedback feedback;
    const Snapshot source{"🙂ca", 3, 3, 3, true, false, true, false};
    const Edit tone{Action::Commit, 1, "á"};
    const Snapshot duplicate{"🙂caá", 4, 4, 3, true, false, true, false};
    feedback.sent(source, "ca", tone);
    check(!feedback.observe(source) && !feedback.observe(duplicate),
          "stale report expires the check after one press");
    feedback.sent(source, "ca", tone);
    check(!feedback.observe({"🙂mẹá", 4, 4, 3, true, false, true, false}),
          "caret movement alone is insufficient");
    feedback.sent(source, "ca", tone);
    check(feedback.observe(duplicate) && feedback.preeditOnly(),
          "detect an ignored partial deletion");
    feedback.reset();
    check(!feedback.preeditOnly(), "fallback belongs to one field");
    testSession();
    testUtf8();
    testReportOrder();
    const auto chrome = policyFor("com.google.Chrome");
    const auto ozone = policyFor("com.google.Chrome", ClientRoute::WaylandText);
    check(ozone.delayedSurrounding && !ozone.refreshAfterPause && !ozone.preeditNewWords &&
              ozone.guardAfterReset && !chrome.guardAfterReset &&
              !chrome.delayedSurrounding && chrome.dismissUrlCompletion,
          "Wayland web editors wait for reports without changing the URL protocol");
    for (auto name : {"electron", "Electron"}) {
        const auto electron = policyFor(name, ClientRoute::WaylandText);
        check(electron.delayedSurrounding && !electron.preeditOnly && !electron.refreshAfterPause &&
                  electron.guardAfterReset && electron.preeditNewWords &&
                  !policyFor(name).guardAfterReset && !policyFor(name).delayedSurrounding,
              "Electron waits for surrounding text on Wayland");
    }
    const auto wayland = policyFor("my-electron", ClientRoute::WaylandText);
    check(wayland.appendSuffix && wayland.delayedSurrounding && wayland.verifyRewrites,
          "ordinary Wayland clients can report the preceding key");
    check(!wayland.preeditNewWords &&
              !wayland.guardAfterReset && !wayland.guardAfterBackspace &&
              !policyFor("firefox", ClientRoute::WaylandText).guardAfterReset,
          "do not infer Electron capabilities from part of an application name");
    const auto firefox = policyFor("org.mozilla.firefox");
    check(!firefox.preeditNewWords &&
              policyFor("org.mozilla.firefox", ClientRoute::DirectFcitx).preeditNewWords &&
              policyFor("gtk3-im:org.mozilla.firefox").preeditNewWords &&
              policyFor("gtk3-im:firefox").preeditNewWords &&
              !policyFor("gtk3-im:firefox-other").preeditNewWords &&
              !policyFor("firefox-bin", ClientRoute::DirectFcitx).preeditNewWords,
          "GTK Firefox starts new words in preedit on tested module routes");
    const auto generic = policyFor("unknown");
    for (auto app : {"code", "org.kde.konsole", "soffice.bin", "libreoffice-startcenter"}) {
        check(policyFor(app).preeditOnly, app);
    }
    for (auto app : {"soffice", "soffice.bin", "libreoffice-writer",
                     "libreoffice-startcenter"}) {
        check(policyFor(app, ClientRoute::DirectFcitx).preeditOnly,
              "LibreOffice direct Fcitx requires explicit opt-in");
        check(policyFor(app, ClientRoute::Other, true).preeditOnly,
              "LibreOffice opt-in still requires direct Fcitx");
        check(!policyFor(app, ClientRoute::DirectFcitx, true).preeditOnly,
              "LibreOffice opt-in allows direct Fcitx editing");
    }
    check(policyFor("code", ClientRoute::DirectFcitx, true).preeditOnly &&
              policyFor("org.kde.konsole", ClientRoute::DirectFcitx, true).preeditOnly,
          "LibreOffice opt-in cannot affect other fallback clients");

    check(policyFor("firefox", ClientRoute::WaylandText).guardAfterBackspace &&
              !firefox.guardAfterBackspace && !ozone.guardAfterBackspace,
          "only Firefox Wayland waits for native Backspace");
    check(firefox.refreshAfterPause && !chrome.refreshAfterPause &&
              !generic.refreshAfterPause, "empty refresh is Firefox-specific");

    Snapshot field{"má", 2, 2, 2, true, false, true, false};
    expect(planEdit(generic, field, "má", "mà"), Action::Commit, 2, "mà",
           "whole word with multibyte vowel");
    expect(planEdit(firefox, field, "má", "mà"), Action::Commit, 1, "à",
           "shared leading byte is not a shared character");
    expect(planEdit(firefox, field, "má", "mán"), Action::Commit, 0, "n",
           "append preserves prefix");
    const auto bridge = policyFor("python3", ClientRoute::IBusBridge);
    check(bridge.verifyRewrites && bridge.delayedSurrounding,
          "the IBus bridge can report a previous commit");
    expect(planEdit(bridge, {"xi", 2, 2, 2, true, false, true, false}, "xi", "xin"),
           Action::Commit, 0, "n", "the IBus bridge appends without retyping xi");
    check(policyFor("soffice.bin", ClientRoute::IBusBridge, true).preeditOnly,
          "bridged clients do not inherit direct Fcitx opt-ins");
    const auto directFcitx = policyFor("unknown", ClientRoute::DirectFcitx);
    const Snapshot afterSelection{"ấ c", 3, 3, 3, true, false, true, false};
    expect(planEdit(directFcitx, afterSelection, "c", "ca"), Action::Commit, 0, "a",
           "direct Fcitx inserts the appended vowel without a deletion");
    expect(planEdit(directFcitx, field, "má", "mán"), Action::Commit, 0, "n",
           "direct Fcitx preserves an existing multibyte prefix");
    expect(planEdit(directFcitx, field, "má", "mà"), Action::Commit, 1, "à",
           "direct Fcitx can still replace the changed suffix during a tone change");
    field.surrounding = false;
    expect(planEdit(generic, field, "má", "mà"), Action::Decline, 0, "",
           "no deletion without capability");

    Snapshot selection{"candy", 2, 5, 2, true, true, true, true};
    expect(planEdit(chrome, selection, "ca", "cá"), Action::DismissCompletion,
           1, "á", "verified URL completion");
    expect(planEdit(chrome, selection, "ca", "can"), Action::Commit, 0, "n",
           "append over selection");
    expect(planEdit(chrome, selection, "ma", "má"), Action::Decline, 0, "",
           "mismatched prefix");
    selection.url = false;
    expect(planEdit(chrome, selection, "ca", "cá"), Action::Commit, 2, "cá",
           "ordinary field never synthesizes Backspace");
    selection = {"má", 0, 2, 0, true, true, true, false};
    expect(planEdit(firefox, selection, "", "2"), Action::Commit, 0, "2",
           "replace selected word");
    selection = {"candy", 5, 2, 5, true, true, true, true};
    expect(planEdit(chrome, selection, "dy", "dý"), Action::Decline, 0, "",
           "backward selection");

    Snapshot delayed{"cha", 3, 3, 4, true, false, true, false};
    check(classifyCursor(delayed, true, true, "chao", "") == CursorChange::Ignore,
          "previous insertion has not been reported");
    expect(planEdit(firefox, delayed, "chao", "chào"), Action::Commit, 2, "ào",
           "current partial rewrite policy for a late report");
    check(!confirmsWord(delayed, "chao"), "short report cannot authorize a rewrite");
    Snapshot middle{"ch cuối", 2, 2, 4, true, false, true, false};
    check(classifyCursor(middle, true, true, "chao", "") == CursorChange::Ignore,
          "right-hand text should not hide a delayed prefix");
    middle.text = "chao cuối";
    check(classifyCursor(middle, true, true, "chao", "") == CursorChange::Moved,
          "a complete word still reveals a move even with a suffix");
    middle.text = "ma cuối";
    check(classifyCursor(middle, true, true, "chao", "") == CursorChange::Moved,
          "an unrelated prefix cannot explain a delayed caret");
    Snapshot shorter{"xin chao", 8, 8, 67, true, false, true, false};
    check(classifyCursor(shorter, true, true, "chao", "", true) == CursorChange::Anchor,
          "re-anchor an exact word after the previous field was cleared");
    check(classifyCursor(shorter, true, true, "chaoo", "", true) == CursorChange::Ignore,
          "a partial word cannot re-anchor a delayed report");
    Snapshot previous{"ca", 2, 2, 4, true, false, true, false};
    check(classifyCursor(previous, true, true, "a", "") == CursorChange::Ignore,
          "an earlier matching suffix must not shift an established caret");
    Snapshot spaceInFlight{"cà", 2, 2, 3, true, false, true, false};
    check(classifyCursor(spaceInFlight, false, false, "", "") == CursorChange::Ignore,
          "a delayed space must not move the predicted caret backwards");
    Snapshot actual{"🙂cá!", 3, 3, 3, true, false, true, false};
    check(confirmsWord(actual, "cá"), "word confirmed at a Unicode caret");
    check(!confirmsWord(actual, "mẹ"), "same caret but different word");
    actual.anchor = 4;
    check(!confirmsWord(actual, "cá"), "selection invalidates pending rewrite");
    actual.anchor = actual.cursor = 2;
    check(!confirmsWord(actual, "c"), "moved caret");
    delayed.text = "chao";
    check(classifyCursor(delayed, true, true, "chao", "") == CursorChange::Moved,
          "caret moved inside complete word");
    delayed.cursor = delayed.anchor = 4;
    check(classifyCursor(delayed, true, true, "chao", "") == CursorChange::Anchor,
          "confirmed caret");
    delayed.valid = false;
    check(classifyCursor(delayed, true, true, "chao", "") == CursorChange::Ignore,
          "missing report");
}
