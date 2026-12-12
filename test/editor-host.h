// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "editor.h"
#include "utf8.h"
#include <cstdlib>
#include <iostream>

namespace viet::test {
inline void check(bool value, const char *message) {
    if (!value) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

struct Host {
    explicit Host(Composer &composer) : editor(composer) {}
    Editor editor;
    std::string document;
    bool surrounding = true;
    ClientPolicy policy{};

    Result send(Event event) {
        const auto n = utf8::lengthValidated(document);
        Snapshot snapshot{document, n, n, static_cast<int>(n), true, false, surrounding, false};
        auto result = editor.handle(event, {policy, snapshot, true});
        for (const auto &edit : result.edits) {
            auto length = utf8::lengthValidated(document);
            check(edit.action == Action::Commit && edit.remove <= length, "bad effect");
            document.resize(utf8::byteOffset(document, length - edit.remove));
            document += edit.insert;
        }
        return result;
    }
    void type(std::string_view text) {
        for (unsigned char c : text) {
            check(send({EventType::Text, c}).consumed, "lost key");
        }
    }
};
} // namespace viet::test
