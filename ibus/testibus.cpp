// SPDX-License-Identifier: GPL-2.0-or-later
#include <ibus.h>

#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>

namespace {

void check(bool condition, std::string_view description) {
    if (!condition) {
        std::cerr << description << '\n';
        std::exit(1);
    }
}

template <typename Predicate>
bool waitFor(Predicate ready) {
    const auto deadline = g_get_monotonic_time() + 3 * G_TIME_SPAN_SECOND;
    do {
        while (g_main_context_iteration(nullptr, false)) {}
        if (ready()) {
            return true;
        }
        g_usleep(1000);
    } while (g_get_monotonic_time() < deadline);
    return false;
}

class Client {
public:
    explicit Client(IBusBus *bus) : context_(ibus_bus_create_input_context(bus, "testibus")) {
        check(context_ != nullptr, "Create IBus input context");
        g_signal_connect(context_, "commit-text",
                         G_CALLBACK(+[](IBusInputContext *, IBusText *text, Client *client) {
                             client->committed_ += ibus_text_get_text(text);
                         }), this);
        g_signal_connect(context_, "update-preedit-text",
                         G_CALLBACK(+[](IBusInputContext *, IBusText *text, guint cursor,
                                        gboolean visible, Client *client) {
                             client->preedit_ = visible ? ibus_text_get_text(text) : "";
                             client->cursor_ = cursor;
                         }), this);
        ibus_input_context_set_capabilities(context_, IBUS_CAP_PREEDIT_TEXT | IBUS_CAP_FOCUS);
    }

    ~Client() { g_object_unref(context_); }

    void focusIn() { ibus_input_context_focus_in(context_); }
    void focusOut() { ibus_input_context_focus_out(context_); }
    void reset() { ibus_input_context_reset(context_); }

    void select(IBusBus *bus, std::string_view engine) {
        check(ibus_bus_set_global_engine(bus, engine.data()),
              std::string("Set global engine ") + std::string(engine));
        check(waitFor([&] {
            auto *description = ibus_input_context_get_engine(context_);
            return description && ibus_engine_desc_get_name(description) == engine;
        }), std::string("Select ") + std::string(engine));
    }

    void type(std::string_view keys) {
        for (unsigned char keyval : keys) {
            key(keyval);
        }
    }

    void key(guint keyval, guint modifiers = 0, bool handled = true) {
        check(!!ibus_input_context_process_key_event(context_, keyval, 0, modifiers) == handled,
              "Unexpected handling for key " + std::to_string(keyval));
    }

    void expect(std::string_view committed, std::string_view preedit = {}) {
        if (!waitFor([&] { return committed_ == committed && preedit_ == preedit; })) {
            std::cerr << "Expected commit [" << committed << "] and preedit [" << preedit
                      << "], received commit [" << committed_ << "] and preedit [" << preedit_
                      << "]\n";
            std::exit(1);
        }
        if (!preedit.empty()) {
            check(cursor_ == g_utf8_strlen(preedit_.c_str(), -1), "Preedit cursor counts characters");
        }
    }

private:
    IBusInputContext *context_;
    std::string committed_;
    std::string preedit_;
    guint cursor_ = 0;
};

} // namespace

int main() {
    ibus_init();
    IBusBus *bus = nullptr;
    check(waitFor([&] {
        bus = ibus_bus_new();
        if (ibus_bus_is_connected(bus)) {
            return true;
        }
        g_object_unref(bus);
        return false;
    }), "Connect to the isolated daemon");

    {
        Client first(bus);
        first.focusIn();
        first.select(bus, "fcitx5-unikey-telex");

        first.type("tieengs");
        first.expect("", "tiếng");
        first.key(IBUS_KEY_s, IBUS_RELEASE_MASK, false);
        first.key(IBUS_KEY_space);
        first.expect("tiếng ");

        first.type("cans");
        first.key(IBUS_KEY_BackSpace);
        first.expect("tiếng ", "cá");
        first.key(IBUS_KEY_Left, 0, false);
        first.expect("tiếng cá");
        first.key(IBUS_KEY_BackSpace, 0, false);

        first.type("cas");
        first.key(IBUS_KEY_a, IBUS_CONTROL_MASK, false);
        first.expect("tiếng cácá");
        first.type("cas");
        first.expect("tiếng cácá", "cá");
        first.reset();
        first.expect("tiếng cácá");

        first.type("cas");
        first.key(IBUS_KEY_Shift_L, 0, false);
        first.key(IBUS_KEY_Shift_L, IBUS_RELEASE_MASK, false);
        first.key(IBUS_KEY_Shift_R);
        first.expect("tiếng cácá", "cas");
        first.key(IBUS_KEY_Escape);
        first.expect("tiếng cácá");

        first.type("cas");
        first.expect("tiếng cácá", "cá");
        first.focusOut();

        Client second(bus);
        first.expect("tiếng cácá");
        second.focusIn();
        second.expect("");
        second.select(bus, "fcitx5-unikey-vni");
        second.type("tie");
        second.key(IBUS_KEY_KP_6, IBUS_MOD2_MASK);
        second.type("ng1");
        second.expect("", "tiếng");
        second.type(" ");
        second.expect("tiếng ");
        second.type("ca1");
        second.key(IBUS_KEY_space, IBUS_SHIFT_MASK);
        second.expect("tiếng ca1 ");
        std::string expected = "tiếng ca1 ";
        for (auto engine : {"fcitx5-unikey-vni", "viet-vni"}) {
            second.select(bus, engine);
            second.type("xin chao2 tie6ng1 vie6t5. ");
            second.type("ca1");
            second.key(IBUS_KEY_Shift_R, 0, false);
            second.key(IBUS_KEY_Shift_R, IBUS_RELEASE_MASK, false);
            second.key(IBUS_KEY_Shift_R);
            second.key(IBUS_KEY_space);
            expected += "xin chào tiếng việt. ca1 ";
            second.expect(expected);
        }
        second.focusOut();

        first.focusIn();
        first.select(bus, "fcitx5-unikey-telex");
        first.type("cas ");
        first.expect("tiếng cácácá ");
    }

    g_object_unref(bus);
}
