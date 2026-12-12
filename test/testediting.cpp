// SPDX-License-Identifier: GPL-2.0-or-later
#include "edit-plan.h"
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

} // namespace

int main() {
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
