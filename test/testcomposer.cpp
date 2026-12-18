// SPDX-License-Identifier: GPL-2.0-or-later
#include "editor-host.h"
#include "composition.h"

using namespace viet;
using namespace viet::test;

int main() {
    UnikeyInputMethod method;
    for (auto im : {UkVni, UkTelex}) {
        method.setInputMethod(im);
        for (bool immediate : {true, false}) {
            fcitx::UnikeyComposer composer(&method);
            Host host(composer);
            host.surrounding = immediate;
            host.type(im == UkVni ? "tie6ng1" : "tieengs");
            check(host.document == (immediate ? "tiếng" : ""), "committed text");
            check(host.editor.preedit() == (immediate ? "" : "tiếng"), "composition");
            host.type(" ");
            check(host.document == "tiếng ", "space commits exactly once");

            host.type(im == UkVni ? "can1" : "cans");
            host.send({EventType::Backspace});
            host.type(" ");
            check(host.document == "tiếng cá ", "visible backspace");

            host.type(im == UkVni ? "ca1" : "cas");
            host.send({EventType::Restore});
            host.type(" ");
            check(host.document == (im == UkTelex ? "tiếng cá cas " : "tiếng cá ca1 "),
                  "raw spelling");
        }
    }

    method.setInputMethod(UkVni);
    for (bool space : {false, true}) {
        fcitx::UnikeyComposer composer(&method);
        Host host(composer);
        host.type("xin,ca1");
        check(host.document == "xin,cá", "setup for raw restoration");
        if (space) {
            host.send({EventType::Text, ' ', true});
        } else {
            host.send({EventType::Restore});
        }
        check(host.document == (space ? "xin,ca1 " : "xin,ca1"),
              "restoring the last word must preserve punctuation and earlier words");
    }

    for (bool backspace : {false, true}) {
        fcitx::UnikeyComposer engine(&method);
        Host delayed(engine);
        delayed.type("chao2");
        Snapshot stale{"ch", 2, 2, 4, true, false, true, false};
        auto event = backspace ? Event{EventType::Backspace}
                               : Event{EventType::Text, ' ', true};
        auto result = delayed.editor.handle(event, {policyFor("firefox"), stale, true, true});
        check(!delayed.editor.history().active(), "abandon stale editing state");
        if (backspace) {
            check(!result.consumed && result.edits.empty(), "native backspace on stale source");
        } else {
            check(result.consumed && result.edits.size() == 1 &&
                      !result.edits[0].remove && result.edits[0].insert == " ",
                  "no restoration at a stale caret");
        }
    }

    fcitx::UnikeyComposer composer(&method);
    Host host(composer);
    host.type("ca1");
    host.document = "mẹ";
    host.send({EventType::Restore});
    check(host.document == "mẹ" && !host.editor.history().active(),
          "do not overwrite a different word at the same offset");

    for (bool immediate : {false, true}) {
        for (bool restore : {false, true}) {
            UnikeyOptions options{};
            options.spellCheckEnabled = true;
            options.autoNonVnRestore = restore;
            method.setOptions(&options);
            fcitx::UnikeyComposer engine(&method);
            Host input(engine);
            input.surrounding = immediate;
            input.type("e2e ");
            check(input.document == (restore ? "e2e " : "èe "),
                  immediate ? "immediate VNI auto restore" : "preedit VNI auto restore");
            input.type("tie6ng1 ");
            check(input.document.ends_with(" tiếng "), "keep valid VNI spelling");
            if (immediate && restore) {
                const auto prefix = input.document;
                input.type("e2e");
                input.document = prefix + "me";
                input.type(" ");
                check(input.document == prefix + "me ", "do not restore over changed text");
            }
        }
    }
}
