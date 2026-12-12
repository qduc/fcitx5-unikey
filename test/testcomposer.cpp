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

    fcitx::UnikeyComposer composer(&method);
    Host host(composer);
    host.type("ca1");
    host.document = "mẹ";
    host.send({EventType::Restore});
    check(host.document == "mẹ" && !host.editor.history().active(),
          "do not overwrite a different word at the same offset");
}
