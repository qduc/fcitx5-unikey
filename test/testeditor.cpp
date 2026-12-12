// SPDX-License-Identifier: GPL-2.0-or-later
#include "editor-host.h"

using namespace viet;
using namespace viet::test;

namespace {
// Deliberately different from UniKey. A double colon becomes one emoji.
struct Symbols : Composer {
    std::string raw;
    void reset() override { raw.clear(); }
    void apply(const Stroke &stroke, std::string &text) override {
        raw += static_cast<char>(stroke.sym);
        text = raw == "::" ? "🙂" : raw;
    }
    bool restoreRaw(std::string &text) override {
        text = raw;
        return true;
    }
};

} // namespace

int main() {
    Symbols symbols;
    Host host(symbols);
    check(host.editor.adoptSurrounding(":", {{':'}}) && host.editor.history().active(),
          "adopt an exact spelling");
    check(!host.editor.adoptSurrounding("::", {{':'}, {':'}}) &&
              !host.editor.history().active() && !host.editor.composing(),
          "never replace the width of a converted replay in the original text");
    host.type("::");
    check(host.document == "🙂" && !host.editor.composing(), "immediate replacement");
    host.send({EventType::Restore});
    check(host.document == "::" && !host.editor.history().active(), "raw restoration");
    host.type(" ::");
    host.send({EventType::Backspace});
    check(host.document == ":: ", "delete one visible character");
    check(!host.send({EventType::Backspace}).consumed, "pass through at boundary");
    host.type(":");
    host.send({EventType::Reset});
    host.type(":");
    check(host.document == ":: ::", "reset must isolate history");

    Symbols replacement;
    replacement.raw = "stale";
    host.editor.setComposer(replacement);
    check(!host.editor.history().active() && !host.editor.composing(),
          "changing composers must drop replay history");
    host.type(":");
    check(host.document == ":: :::", "replacement composer starts clean");
    host.editor.setComposer(symbols);
    host.document = ":: ::";
    host.surrounding = false;
    host.type("a");
    host.surrounding = true;
    host.type("b ");
    check(host.document == ":: ::ab " && !host.editor.history().active(),
          "changing capabilities must finish preedit before resuming immediate edits");

    for (bool surrounding : {false, true}) {
        Symbols other;
        Host fallback(other);
        fallback.surrounding = surrounding;
        fallback.policy.preeditOnly = surrounding;
        fallback.type("::");
        check(fallback.document.empty() && fallback.editor.preedit() == "🙂", "preedit");
        fallback.send({EventType::Restore});
        check(fallback.editor.preedit() == "::", "preedit restore");
        fallback.send({EventType::Backspace});
        fallback.type(" ");
        check(fallback.document == ": " && !fallback.editor.composing(), "commit boundary");
        fallback.type("x");
        check(!fallback.send({EventType::Flush}).consumed && fallback.document == ": x",
              "flush before passing through navigation");
    }
}
