// SPDX-License-Identifier: GPL-2.0-or-later
#include "edit-plan.h"
#include "edit-session.h"
#include <cstdlib>
#include <iostream>

using namespace fcitx::editing;

namespace {

void check(bool ok, const char *description) {
    if (!ok) {
        std::cerr << "Failed: " << description << '\n';
        std::exit(EXIT_FAILURE);
    }
}

void expect(Edit edit, Action action, size_t remove, std::string_view insert,
            const char *description) {
    check(edit.action == action && edit.remove == remove && edit.insert == insert,
          description);
}

void testSession() {
    EditSession session;
    session.update("w", {FcitxKey_w}, 0);
    session.update("wa", {FcitxKey_w, FcitxKey_a});
    check(session.restorePrefix("w", [](const auto &keys) {
        check(keys.size() == 1 && keys.front().passThrough, "literal W survives replay");
        return "w";
    }), "restore previous spelling");
    check(session.snapshotCount() == 1, "discard undone history");

    session.clearWord();
    session.seed({{FcitxKey_m}, {FcitxKey_None, false, 42}}, 1);
    session.update("mà", {FcitxKey_m, FcitxKey_2});
    check(session.restore([](const auto &keys) {
        check(keys.size() == 3 && keys[1].rebuilt == 42 &&
                  keys[2].sym == FcitxKey_2, "append after rebuilt vowel");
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

} // namespace

int main() {
    testSession();
    const auto chrome = policyFor("com.google.Chrome");
    const auto firefox = policyFor("org.mozilla.firefox");
    const auto generic = policyFor("unknown");
    for (auto app : {"code", "org.kde.konsole", "soffice.bin"}) {
        check(policyFor(app).preeditOnly, app);
    }

    Snapshot field{"má", 2, 2, 2, true, false, true, false};
    expect(planEdit(generic, field, "má", "mà"), Action::Commit, 2, "mà",
           "whole word with multibyte vowel");
    expect(planEdit(firefox, field, "má", "mà"), Action::Commit, 1, "à",
           "shared leading byte is not a shared character");
    expect(planEdit(firefox, field, "má", "mán"), Action::Commit, 0, "n",
           "append preserves prefix");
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
