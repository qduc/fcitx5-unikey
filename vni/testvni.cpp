// SPDX-License-Identifier: GPL-2.0-or-later
#include "vni.h"
#include "../test/editor-host.h"

using namespace viet;
using namespace viet::test;

namespace {

std::string visible(const Host &host) {
    return host.document + host.editor.preedit();
}

void words(bool immediate) {
    for (const auto &[keys, expected] : std::initializer_list<
             std::pair<std::string_view, std::string_view>>{
             {"ca1", "cá"}, {"chao2", "chào"}, {"tie6ng1", "tiếng"},
             {"xin chao2 tie6ng1 vie6t5. xin chao2 tie6ng1 vie6t5.",
              "xin chào tiếng việt. xin chào tiếng việt."},
             {"a3", "ả"}, {"a4", "ã"}, {"a5", "ạ"}, {"a10", "a"},
             {"ma12", "mà"}, {"ca11", "ca1"}, {"bao66", "bao6"},
             {"2026", "2026"}, {"co8", "co8"}, {"test1", "test1"},
             {"d9a8k", "đăk"}, {"D9A85K", "ĐẶK"}, {"d99", "d9"},
             {"truo7ng2", "trường"}, {"du7o7i1", "dưới"}, {"thuo73", "thuở"},
             {"quo7n5", "quợn"}, {"qua3", "quả"}, {"qu1a", "quá"},
             {"gia2", "già"}, {"gi1", "gí"}, {"gia1i", "giái"},
             {"hoa2", "hòa"}, {"hoa2ng", "hoàng"}, {"hoa2n", "hoàn"},
             {"giu7a4", "giữa"}, {"sua73", "sửa"}, {"tuye6n1", "tuyến"},
             {"tinh2 ye6u", "tình yêu"}, {"Tie6ng1 Vie6t5", "Tiếng Việt"},
         }) {
        VniComposer composer;
        Host host(composer);
        host.surrounding = immediate;
        host.type(keys);
        if (visible(host) != expected) {
            std::cerr << keys << " produced " << visible(host)
                      << ", expected " << expected << '\n';
            std::exit(1);
        }
        host.type(" ");
        check(host.document == std::string(expected) + " ", "space commits once");
    }
}

void editing(bool immediate) {
    VniComposer composer;
    Host host(composer);
    host.surrounding = immediate;

    host.type("c");
    check(visible(host) == "c", "first letter");
    host.type("a");
    check(visible(host) == "ca", "second letter");
    host.type("1");
    check(host.document == (immediate ? "cá" : "") &&
          host.editor.preedit() == (immediate ? "" : "cá"), "composition mode");
    host.send({EventType::Restore});
    check(visible(host) == "ca1", "restoration before boundary");
    host.type(" xin,ca1");
    host.send({EventType::Restore});
    host.type(" ");
    check(host.document == "ca1 xin,ca1 ", "restoration after punctuation");
    host.type("ca1");
    host.send({EventType::Text, ' ', true});
    check(host.document == "ca1 xin,ca1 ca1 ", "restore and commit with space");
    host.type("can1");
    host.send({EventType::Backspace});
    host.type(" ");
    check(host.document == "ca1 xin,ca1 ca1 cá ", "delete visible consonant");
}

void existingWords() {
    VniComposer composer;
    Host host(composer);
    host.document = "má";
    auto m = VniComposer::strokeFor(U'm');
    auto a = VniComposer::strokeFor(U'á');
    check(m.has_value() && a.has_value(), "existing word token");
    host.editor.rebuild({*m, *a});
    host.editor.adoptWord();
    host.type("2");
    check(host.document == "mà", "retone an existing word");

    host.document = "má";
    host.send({EventType::Reset});
    auto selected = host.editor.handle({EventType::Text, '2'},
        {{}, {"má", 2, 0, 2, true, true, true, false}, true});
    check(selected.edits.size() == 1 && selected.edits.front().remove == 0 &&
          selected.edits.front().insert == "2", "do not retone selected text");

    host.document.clear();
    host.send({EventType::Reset});
    host.type("ca1");
    host.document = "mẹ";
    host.send({EventType::Restore});
    check(host.document == "mẹ" && !host.editor.history().active(),
          "do not overwrite a replaced word");
}

} // namespace

int main() {
    for (const auto immediate : {false, true}) {
        words(immediate);
        editing(immediate);
    }
    existingWords();
    for (const auto report : {"ca", "mẹ"}) {
        VniComposer composer;
        Host host(composer);
        host.type("ca1");
        const auto undo = host.editor.handle({EventType::Restore},
            {policyFor("firefox"), {report, 2, 2, 2, true, false, true, false},
             true, true, "ca"});
        if (std::string_view(report) == "ca") {
            check(undo.edits.size() == 1 && undo.edits.front().remove == 1 &&
                  undo.edits.front().insert == "a1", "recover raw spelling from delayed report");
        } else {
            check(undo.edits.empty(), "leave same-length replacement untouched");
        }
    }
    check(!VniComposer::strokeFor(U'\u0301'), "reject decomposed vowel marks");
}
