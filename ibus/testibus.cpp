// SPDX-License-Identifier: GPL-2.0-or-later
#include <ibus.h>

#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>
#include <utility>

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
    explicit Client(IBusBus *bus, bool surrounding = false, bool utf16 = false,
                    const char *name = "testibus")
        : context_(ibus_bus_create_input_context(bus, utf16 ? "QIBusInputContext" : name)),
          feedback_(surrounding), utf16_(utf16) {
        check(context_ != nullptr, "Create IBus input context");
        g_signal_connect(context_, "commit-text",
                         G_CALLBACK(+[](IBusInputContext *, IBusText *text, Client *client) {
                             if (client->preedit_.empty()) {
                                 ++client->bareCommits_;
                             }
                             client->replace(std::min(client->caret_, client->anchor_),
                                             std::max(client->caret_, client->anchor_),
                                             ibus_text_get_text(text));
                         }), this);
        g_signal_connect(context_, "delete-surrounding-text",
                         G_CALLBACK(+[](IBusInputContext *, gint offset, guint count, Client *client) {
                             const auto start = static_cast<int>(client->caret_) + offset;
                             check(start >= 0 && start + count <= client->length(),
                                   "IBus deletion is inside the field in character coordinates");
                             ++client->deletions_;
                             client->replace(start, start + count, "");
                         }), this);
        g_signal_connect(context_, "update-preedit-text",
                         G_CALLBACK(+[](IBusInputContext *, IBusText *text, guint cursor,
                                        gboolean visible, Client *client) {
                             client->preedit_ = visible ? ibus_text_get_text(text) : "";
                             client->preeditCaret_ = cursor;
                         }), this);
        capabilities(surrounding);
    }

    ~Client() { g_object_unref(context_); }

    void focusIn() { ibus_input_context_focus_in(context_); }
    void focusOut() { ibus_input_context_focus_out(context_); }
    void reset() { ibus_input_context_reset(context_); }
    void capabilities(bool surrounding) {
        ibus_input_context_set_capabilities(context_, IBUS_CAP_PREEDIT_TEXT | IBUS_CAP_FOCUS |
                                            (surrounding ? IBUS_CAP_SURROUNDING_TEXT : 0));
    }
    void contentType(guint purpose, guint hints = 0) {
        ibus_input_context_set_content_type(context_, purpose, hints);
    }

    void select(IBusBus *bus, std::string_view engine) {
        check(ibus_bus_set_global_engine(bus, engine.data()),
              std::string("Set global engine ") + std::string(engine));
        check(waitFor([&] {
            auto *description = ibus_input_context_get_engine(context_);
            if (!description) {
                return false;
            }
            const bool selected = ibus_engine_desc_get_name(description) == engine;
            // IBus 1.5.35 returns a fresh floating descriptor despite the
            // transfer-none annotation. Leave borrowed references untouched.
            if (g_object_is_floating(description)) {
                g_object_ref_sink(description);
                g_object_unref(description);
            }
            return selected;
        }), std::string("Select ") + std::string(engine));
        if (feedback_) {
            check(waitFor([&] { return ibus_input_context_needs_surrounding_text(context_); }),
                  "Receive the engine's surrounding-text request");
        }
    }

    void type(std::string_view keys) {
        for (unsigned char keyval : keys) {
            key(keyval);
        }
    }

    void key(guint keyval, guint modifiers = 0, bool handled = true) {
        check(!!ibus_input_context_process_key_event(context_, keyval, 0, modifiers) == handled,
              "Unexpected handling for key " + std::to_string(keyval));
        while (g_main_context_iteration(nullptr, false)) {}
    }

    void expect(std::string_view committed, std::string_view preedit = {}) {
        if (!waitFor([&] { return committed_ == committed && preedit_ == preedit; })) {
            std::cerr << "Expected commit [" << committed << "] and preedit [" << preedit
                      << "], received commit [" << committed_ << "] and preedit [" << preedit_
                      << "]\n";
            std::exit(1);
        }
        if (!preedit.empty()) {
            check(preeditCaret_ == g_utf8_strlen(preedit_.c_str(), -1), "Preedit cursor counts characters");
        }
    }

    void expectField(std::string_view committed, guint caret, std::string_view preedit = {}) {
        expectSelection(committed, caret, caret, preedit);
    }

    void expectSelection(std::string_view committed, guint caret, guint anchor,
                         std::string_view preedit = {}) {
        expect(committed, preedit);
        check(caret_ == caret && anchor_ == anchor, "Unexpected caret or selection in committed text");
    }

    void report(std::string_view text, guint caret, guint anchor) {
        ibus_input_context_set_surrounding_text(context_, ibus_text_new_from_string(std::string(text).c_str()),
                                                caret, anchor);
    }

    void field(std::string text, guint caret, guint anchor, bool report = true) {
        committed_ = std::move(text);
        caret_ = caret;
        anchor_ = anchor;
        if (report) {
            reportCurrentField();
        }
    }

    void move(guint caret, guint anchor) {
        caret_ = caret;
        anchor_ = anchor;
        reportCurrentField();
    }

    unsigned deletions() const { return deletions_; }
    unsigned bareCommits() const { return bareCommits_; }
    void feedback(bool enabled) { feedback_ = enabled; }

private:
    guint length() const { return g_utf8_strlen(committed_.c_str(), -1); }

    void reportCurrentField() {
        const auto offset = [this](guint position) {
            auto units = position;
            if (utf16_) {
                const auto *character = committed_.c_str();
                for (guint i = 0; i < position; ++i, character = g_utf8_next_char(character)) {
                    units += g_utf8_get_char(character) > 0xffff;
                }
            }
            return units;
        };
        report(committed_, offset(caret_), offset(anchor_));
    }

    void replace(guint start, guint end, const char *insert) {
        const auto *first = g_utf8_offset_to_pointer(committed_.c_str(), start);
        const auto *last = g_utf8_offset_to_pointer(first, end - start);
        committed_.replace(first - committed_.c_str(), last - first, insert);
        caret_ = anchor_ = start + g_utf8_strlen(insert, -1);
        if (feedback_) {
            reportCurrentField();
        }
    }

    IBusInputContext *context_;
    std::string committed_;
    std::string preedit_;
    guint caret_ = 0;
    guint anchor_ = 0;
    guint preeditCaret_ = 0;
    unsigned deletions_ = 0;
    unsigned bareCommits_ = 0;
    bool feedback_;
    bool utf16_;
};

void testImmediate(IBusBus *bus, const char *engine) {
    Client client(bus, true);
    client.focusIn();
    client.select(bus, engine);
    // Both sides of the caret contain multibyte text. Report the widget's
    // selection and deletion feedback in IBus character coordinates.
    client.field("雪 !đ", 2, 2);
    client.key('c');
    client.expectField("雪 c!đ", 3);
    client.key('a');
    client.expectField("雪 ca!đ", 4);
    client.key('1');
    client.expectField("雪 cá!đ", 4);
    client.key('2');
    client.expectField("雪 cà!đ", 4);

    client.key(IBUS_KEY_Left, 0, false);
    client.move(3, 3);
    client.key(IBUS_KEY_Right, 0, false);
    client.move(4, 4);
    client.key('1');
    client.expectField("雪 cá!đ", 4);

    client.key(IBUS_KEY_space);
    client.expectField("雪 cá !đ", 5);
    client.type("a61");
    client.expectField("雪 cá ấ!đ", 6);
    client.key(IBUS_KEY_Shift_L, 0, false);
    client.key(IBUS_KEY_Shift_L, IBUS_RELEASE_MASK, false);
    client.key(IBUS_KEY_Shift_R);
    client.expectField("雪 cá a61!đ", 8);
    client.key(IBUS_KEY_space);
    client.type("can1");
    client.expectField("雪 cá a61 cán!đ", 12);
    client.key(IBUS_KEY_BackSpace);
    client.expectField("雪 cá a61 cá!đ", 11);
    client.key(IBUS_KEY_space, IBUS_SHIFT_MASK);
    client.expectField("雪 cá a61 ca1 !đ", 13);

    client.type("xin chao2 tie6ng1 vie6t5.");
    client.expectField("雪 cá a61 ca1 xin chào tiếng việt.!đ", 33);
    client.focusOut();

    Client interior(bus, true);
    interior.focusIn();
    interior.select(bus, engine);
    interior.field("test can", 7, 7);
    interior.key('1');
    interior.expectField("test cán", 7);
    interior.focusOut();

    Client second(bus, true);
    second.focusIn();
    second.select(bus, engine);
    second.field("é má 雪", 4, 4);
    second.key('2');
    second.expectField("é mà 雪", 4);
    const auto deletions = second.deletions();
    second.move(4, 2); // Reversed selection replaces only the selected word.
    second.key('1');
    second.expectField("é 1 雪", 3);
    check(second.deletions() == deletions, "No surrounding deletion through a selection");

    // A toolkit can move the caret but omit the anchor after Ctrl+A.
    second.field("má", 0, 0);
    second.key(IBUS_KEY_a, IBUS_CONTROL_MASK, false);
    second.reset(); // GtkEntry resets its IM context when the selection changes.
    second.report("má", 2, 2);
    second.key('2', 0, false);
    second.field("2", 1, 1); // The unhandled key replaced the widget's actual selection.
    second.expectField("2", 1);
    check(second.deletions() == deletions, "Select All never rewrites the word beside a missing anchor");
    second.focusOut();
}

void testSelectionFeedback(IBusBus *bus, const char *engine) {
    Client client(bus, true);
    client.focusIn();
    client.select(bus, engine);
    client.field("má", 2, 2);
    client.key(IBUS_KEY_a, IBUS_CONTROL_MASK, false);
    client.reset();
    client.move(2, 0);
    client.type("a61");
    client.expectSelection("má", 2, 0, "ấ");
    client.report("má", 2, 2);
    client.feedback(false);
    client.key(IBUS_KEY_space);
    client.expectField("ấ ", 2);
    client.report("má", 2, 2);
    client.type("2 ");
    client.expectField("ấ 2 ", 4);
    check(client.deletions() == 0, "A late report cannot delete the replacement's space");
    client.feedback(true);
    client.report("ấ 2 ", 4, 4);
    client.type("ca1");
    client.expectField("ấ 2 cá", 6);
    check(client.deletions() == 1, "A confirmed replacement restores direct editing");
    client.focusOut();
}

void testFallback(IBusBus *bus, const char *engine) {
    {
        Client client(bus);
        client.focusIn();
        client.select(bus, engine);
        client.type("ca1");
        client.expectField("", 0, "cá");
        client.key(IBUS_KEY_space);
        client.expectField("cá ", 3);
        check(client.deletions() == 0, "No deletes without the surrounding-text capability");
        client.focusOut();
    }
    {
        Client client(bus, true);
        client.focusIn();
        client.select(bus, engine);
        client.type("ca1");
        client.expectField("", 0, "cá");
        client.key(IBUS_KEY_space);
        client.expectField("cá ", 3);
        check(client.deletions() == 0, "No deletes before the first surrounding-text report");
        client.focusOut();
    }
    {
        Client client(bus, true);
        client.focusIn();
        client.select(bus, engine);
        client.key('2');
        client.field("雪 má", 4, 4);
        client.expectField("雪 mà", 4);
        check(client.deletions() == 1, "First key can retone after the requested observation arrives");
        client.focusOut();
    }
    {
        Client client(bus, true);
        client.focusIn();
        client.select(bus, engine);
        client.field("雪 ", 2, 2);
        client.key('c');
        client.expectField("雪 c", 3);
        client.feedback(false);
        client.type("a12");
        client.expectField("雪 ca", 4);
        client.report("雪 c", 3, 3);
        client.feedback(true);
        client.report("雪 ca", 4, 4);
        client.expectField("雪 cà", 4);
        check(client.deletions() == 1, "A confirmed source needs only one replacement for queued tones");
        client.focusOut();
    }
    {
        Client client(bus, true);
        client.focusIn();
        client.select(bus, engine);
        client.field("雪 ", 2, 2);
        client.key('c');
        client.expectField("雪 c", 3);
        client.feedback(false);
        client.key('a');
        client.expectField("雪 ca", 4);
        client.key('1');
        client.expectField("雪 ca", 4, "1");
        client.report("雪 ca", 4, 4); // A late report cannot resurrect the old composition.
        client.type(" ");
        client.expectField("雪 ca1 ", 6);
        check(client.deletions() == 0, "No deletes when feedback lags behind a key");
        client.focusOut();
    }
    {
        Client client(bus, true);
        client.focusIn();
        client.select(bus, engine);
        client.field("cá", 2, 2);
        client.key('2');
        client.expectField("cà", 2);
        client.report("cá", 2, 2); // The old snapshot arrives after the replacement is confirmed.
        client.key('1');
        client.expectField("cà", 2, "1");
        client.type(" ");
        client.expectField("cà1 ", 4);
        check(client.deletions() == 1, "A reordered report cannot authorize a second delete");
        client.focusOut();
    }
    {
        Client client(bus, true);
        client.focusIn();
        client.select(bus, engine);
        client.field("雪 má", 4, 4);
        client.key('2');
        client.expectField("雪 mà", 4);
        client.field("雪 vá", 4, 4);
        client.key('2');
        client.expectField("雪 vá", 4, "2");
        check(client.deletions() == 1, "Unsolicited replacement invalidates active composition");
        client.reset();
        client.expectField("雪 vá", 4);
        client.focusOut();
    }
    {
        Client client(bus, true);
        client.focusIn();
        client.select(bus, engine);
        client.field("雪 má", 4, 4);
        client.report("雪 má", 7, 4); // A byte offset is outside this four-character string.
        client.type("ca1");
        client.expectField("雪 má", 4, "cá");
        check(client.deletions() == 0, "Out-of-range surrounding-text positions fall back to preedit");
        client.focusOut();
    }
    {
        Client client(bus, true);
        client.focusIn();
        client.select(bus, engine);
        client.field("雪 má", 4, 4);
        client.capabilities(false);
        client.type("ca1");
        client.expectField("雪 má", 4, "cá");
        client.contentType(IBUS_INPUT_PURPOSE_PASSWORD);
        client.key('1', 0, false);
        client.expectField("雪 má", 4);
        check(client.deletions() == 0, "No deletes when capability is revoked or the field is private");
        client.focusOut();
    }
#if IBUS_CHECK_VERSION(1, 5, 24)
    {
        Client client(bus, true);
        client.focusIn();
        client.select(bus, engine);
        client.field("雪 má", 4, 4);
        client.key('2');
        client.expectField("雪 mà", 4);
        check(client.deletions() == 1, "The original field permits a surrounding edit");

        client.contentType(IBUS_INPUT_PURPOSE_TERMINAL);
        client.field("雪 má", 4, 4);
        client.type("ca1");
        client.expectField("雪 má", 4, "cá");
        check(client.deletions() == 1, "Terminal input ignores surrounding feedback and uses preedit");

        client.contentType(IBUS_INPUT_PURPOSE_FREE_FORM);
        client.expectField("雪 má", 4);
        client.field("雪 vá", 4, 4);
        client.key('2');
        client.expectField("雪 và", 4);
        check(client.deletions() == 2, "Leaving a terminal clears its preedit and accepts fresh feedback");
        client.focusOut();
    }
#endif
}

void testTelexImmediate(IBusBus *bus) {
    const auto *engine = "fcitx5-unikey-telex-immediate";
    {
        Client client(bus, true);
        client.focusIn();
        client.select(bus, engine);
        client.field("Việt: ", 6, 6);
        client.type("casf ");
        client.expectField("Việt: cà ", 9);
        check(client.deletions() == 2, "Telex applies both tones during composition");
        client.key(IBUS_KEY_a, IBUS_CONTROL_MASK, false);
        client.reset();
        client.move(9, 0);
        client.type("sawcs");
        client.expectSelection("Việt: cà ", 9, 0, "sắc");
        client.key(IBUS_KEY_space);
        client.expectField("sắc ", 4);
        check(client.deletions() == 2, "Initial s starts a new syllable over the selection");
        client.focusOut();
    }
    {
        Client client(bus, true);
        client.focusIn();
        client.select(bus, engine);
        client.field("雪 má đ", 4, 4);
        client.key(IBUS_KEY_Left, 0, false);
        client.move(3, 3);
        client.key(IBUS_KEY_Right, 0, false);
        client.move(4, 4);
        client.key('f');
        client.expectField("雪 mà đ", 4);
        check(client.deletions() == 1, "Telex retones a Vietnamese word after navigation");
        client.focusOut();
    }

    auto expectLiteral = [&](guint purpose, std::string word, guint caret, guint key,
                             std::string_view expected) {
        Client client(bus, true);
        client.focusIn();
        client.select(bus, engine);
        client.contentType(purpose);
        client.field(std::move(word), caret, caret);
        client.key(key);
        client.expectField(expected, caret + 1);
        check(client.deletions() == 0, "Telex typed a literal key without deleting existing text");
        client.focusOut();
    };
    expectLiteral(IBUS_INPUT_PURPOSE_FREE_FORM, "ma", 2, 's', "mas");
    expectLiteral(IBUS_INPUT_PURPOSE_FREE_FORM, "mát", 2, 'f', "máft");
    expectLiteral(IBUS_INPUT_PURPOSE_URL, "má", 2, 'f', "máf");
    expectLiteral(IBUS_INPUT_PURPOSE_EMAIL, "má", 2, 'f', "máf");
}

void testCoordinateOffsets(IBusBus *bus) {
#if IBUS_CHECK_VERSION(1, 5, 27)
    for (const auto utf16 : {false, true}) {
        Client client(bus, true, utf16);
        client.focusIn();
        client.select(bus, "fcitx5-unikey-vni-immediate");
        client.field("é 🙂 má đ", 6, 6);
        client.key('2');
        client.expectField("é 🙂 mà đ", 6);
        client.key('1');
        client.expectField("é 🙂 má đ", 6);
        check(client.deletions() == 2, "Retone uses the client's coordinate convention");
        client.move(6, 4);
        client.key('0');
        client.expectField("é 🙂 0 đ", 5);
        check(client.deletions() == 2, "The coordinate convention preserves selection bounds");
        client.focusOut();
    }
    {
        Client client(bus, true, true);
        client.focusIn();
        client.select(bus, "fcitx5-unikey-vni-immediate");
        client.field("🙂 má", 4, 4);
        client.report("🙂 má", 1, 1); // Half of the surrogate pair is not a valid position.
        client.key('2');
        client.expectField("🙂 má", 4, "2");
        check(client.deletions() == 0, "Invalid Qt positions cannot authorize deletion");
        client.focusOut();
    }
#else
    Client client(bus, true);
    client.focusIn();
    client.select(bus, "fcitx5-unikey-vni-immediate");
    client.field("🙂 má", 4, 4);
    client.key('2');
    client.expectField("🙂 má", 4, "2");
    check(client.deletions() == 0, "Ambiguous positions without a client ID use preedit");
    client.focusOut();
#endif
}

void testPassthroughBackspace(IBusBus *bus) {
    Client client(bus, true);
    client.focusIn();
    client.select(bus, "fcitx5-unikey-vni-immediate");
    client.field("x má", 4, 4);
    client.key(' ');
    client.expectField("x má ", 5);
    client.key(IBUS_KEY_BackSpace, 0, false);
    client.field("x má", 4, 4); // Returns to the previous report after native deletion.
    client.field("y cá", 4, 4);
    client.key('2');
    client.expectField("y cà", 4);
    check(client.deletions() == 1, "A new report restores immediate editing after native Backspace");
    client.focusOut();
}

void testSpaceAfterNativeBackspace(IBusBus *bus) {
    Client client(bus, true, false, "gtk3-im:org.mozilla.firefox");
    client.focusIn();
    client.select(bus, "fcitx5-unikey-vni-immediate");
    client.field("xin cá ", 7, 7);
    // The toolkit may still have both Backspaces queued when the next
    // press reaches the engine. A commit here would overtake them.
    client.key(IBUS_KEY_BackSpace, 0, false);
    client.key(IBUS_KEY_BackSpace, 0, false);
    client.key(IBUS_KEY_BackSpace, IBUS_RELEASE_MASK, false);
    client.key(IBUS_KEY_space, 0, false);
    client.expectField("xin cá ", 7);
    client.field("xin c ", 6, 6);
    client.type("ca1 ");
    client.expectField("xin c cá ", 9);
    client.focusOut();
}

void testResetAfterNativeBackspace(IBusBus *bus) {
    Client client(bus, true);
    client.focusIn();
    client.select(bus, "fcitx5-unikey-vni-immediate");
    client.field("xin cá ", 7, 7);
    client.key(IBUS_KEY_BackSpace, 0, false);
    client.key(IBUS_KEY_BackSpace, 0, false);
    // GTK can reset the context while the second Backspace is still
    // waiting for native delivery. Space must follow that same path.
    client.reset();
    client.report("xin cá", 6, 6);
    client.key(IBUS_KEY_space, 0, false);
    client.expectField("xin cá ", 7);
    client.focusOut();
}

void testRetoneAfterResetAndNavigation(IBusBus *bus) {
    for (const bool confirmedReturn : {true, false}) {
        Client client(bus, true);
        client.focusIn();
        client.select(bus, "fcitx5-unikey-vni-immediate");
        client.field("má", 2, 2);
        client.key('2');
        client.expectField("mà", 2);

        client.reset();
        client.field("má", 2, 2);
        client.key(IBUS_KEY_Left, 0, false);
        client.move(1, 1);
        if (confirmedReturn) {
            client.key(IBUS_KEY_Right, 0, false);
            client.move(2, 2);
            client.key('2');
            client.expectField("mà", 2);
            check(client.deletions() == 2, "A reported Right move confirms the caret after a reset");
        } else {
            client.key(IBUS_KEY_Left, 0, false);
            client.field("má", 0, 0, false);
            client.report("má", 2, 2);
            client.key('2');
            client.expectField("má", 0, "2");
            check(client.deletions() == 1, "An old report cannot confirm a move in the opposite direction");
        }
        client.focusOut();
    }
}

#if IBUS_CHECK_VERSION(1, 5, 27)
void testFirefoxDelayedPreedit(IBusBus *bus) {
    for (const auto *engine : {"fcitx5-unikey-vni-immediate", "viet-vni-immediate",
                               "fcitx5-unikey-telex-immediate"}) {
        const bool telex = std::string_view(engine) == "fcitx5-unikey-telex-immediate";
        Client client(bus, true, false, "gtk3-im:org.mozilla.firefox");
        client.focusIn();
        client.select(bus, engine);
        client.field("đ ", 2, 2);
        client.feedback(false);
        client.type("xin ");
        client.expectField("đ xin ", 6);
        // Firefox can report an earlier fragment of its visible preedit
        // after several more letters have arrived for the following word.
        client.type(telex ? "cas" : "ca1");
        client.report("đ xi", 4, 4);
        client.expectField("đ xin ", 6, "cá");
        client.report("đ xin ", 6, 6);
        client.key(' ');
        client.expectField("đ xin cá ", 9);
        check(client.deletions() == 0, "Preedit feedback cannot authorize a committed edit");
        client.focusOut();
    }
}

void testFirefoxQueuedWords(IBusBus *bus) {
    Client client(bus, true, false, "gtk3-im:org.mozilla.firefox");
    client.focusIn();
    client.select(bus, "fcitx5-unikey-telex-immediate");
    client.field("đ !", 3, 3);
    client.key(IBUS_KEY_Left, 0, false);
    client.field("đ !", 2, 2, false);
    client.feedback(false);
    // A leading Telex x can modify an existing word. Its first report
    // arrives after the entire phrase, followed by stale visible preedit.
    client.type("xin chaof. ");
    client.report("đ !", 2, 2);
    client.report("đ xi!", 4, 4);
    client.expectField("đ xin chào. !", 12);
    check(client.bareCommits() == 0, "Firefox never receives a bare boundary after punctuation");
    client.focusOut();
}

void testFirefoxStaleWordAfterBoundary(IBusBus *bus) {
    for (const auto *engine : {"fcitx5-unikey-telex-immediate", "fcitx5-unikey-vni-immediate",
                               "viet-vni-immediate"}) {
        const bool telex = std::string_view(engine) == "fcitx5-unikey-telex-immediate";
        for (bool space : {true, false}) {
            Client client(bus, true, false, "gtk3-im:org.mozilla.firefox");
            client.focusIn();
            client.select(bus, engine);
            client.field("đ ", 2, 2);
            client.feedback(false);
            client.type(telex ? "xin tieengs vieetj." : "xin tie6ng1 vie6t5.");
            if (space) {
                client.key(' ');
            }
            const std::string prefix = space ? "đ xin tiếng việt. " : "đ xin tiếng việt.";
            const guint caret = space ? 18 : 17;
            client.expectField(prefix, caret);
            // A fragment of an earlier word must not turn a new word's
            // first x or a literal digit into a tone change.
            client.report("đ xin tiếng", 11, 11);
            client.type(telex ? "xin " : "2 ");
            client.expectField(prefix + (telex ? "xin " : "2 "), caret + (telex ? 4 : 2));
            check(client.deletions() == 0, "A stale preedit cannot consume a new word's first key");
            client.focusOut();
        }
    }
}

void testFirefoxStalePreeditAfterAck(IBusBus *bus) {
    struct Case {
        const char *keys;
        const char *text;
        guint caret;
    };
    for (const auto &[keys, text, caret] : {Case{"ca ", "x ca !", 5},
                                            Case{"can ", "x can !", 6},
                                            Case{"ca1 ", "x cá !", 5}}) {
        Client client(bus, true, false, "gtk3-im:org.mozilla.firefox");
        client.focusIn();
        client.select(bus, "fcitx5-unikey-vni-immediate");
        client.field("x !", 2, 2);
        client.feedback(false);
        client.type(keys);
        client.expectField(text, caret);
        client.report(text, caret, caret);
        // This may be an earlier fragment or the spelling before conversion.
        client.report("x ca!", 4, 4);
        client.key('2');
        client.expectField(text, caret, "2");
        check(client.deletions() == 0, "A delayed preedit after the final commit is not a new caret");
        client.focusOut();
    }
}

void testFirefoxNewDocumentAfterAck(IBusBus *bus) {
    Client client(bus, true, false, "gtk3-im:org.mozilla.firefox");
    client.focusIn();
    client.select(bus, "fcitx5-unikey-vni-immediate");
    client.field("đ ", 2, 2);
    client.type("can ");
    client.expectField("đ can ", 6);
    client.field("má", 2, 2);
    client.key('2');
    client.expectField("mà", 2);
    client.focusOut();
}

void testFirefoxPreeditBeforeArrow(IBusBus *bus) {
    Client client(bus, true, false, "gtk3-im:org.mozilla.firefox");
    client.focusIn();
    client.select(bus, "fcitx5-unikey-vni-immediate");
    client.field("x !", 2, 2);
    client.feedback(false);
    client.type("ca");
    client.key(IBUS_KEY_Left, 0, false);
    client.expectField("x ca!", 4);
    client.field("x ca!", 3, 3, false);
    client.report("x ca!", 4, 4);
    client.key('2');
    client.expectField("x ca!", 3, "2");
    check(client.deletions() == 0, "The pre-arrow commit cannot authorize a post-arrow deletion");
    client.focusOut();
}

void testFirefoxConfirmedArrowAfterPreedit(IBusBus *bus) {
    Client client(bus, true, false, "gtk3-im:org.mozilla.firefox");
    client.focusIn();
    client.select(bus, "fcitx5-unikey-vni-immediate");
    client.field("x !", 2, 2);
    client.feedback(false);
    client.type("can");
    client.key(IBUS_KEY_Left, 0, false);
    client.expectField("x can!", 5);
    client.report("x can!", 5, 5);
    client.move(4, 4);
    client.key('2');
    client.expectField("x càn!", 4);
    check(client.deletions() == 1, "An acknowledged move allows retone before a suffix");
    client.focusOut();
}

void testFirefoxPreeditBoundaries(IBusBus *bus) {
    Client client(bus, false, false, "gtk3-im:firefox");
    client.focusIn();
    client.select(bus, "fcitx5-unikey-vni");
    client.type("xin chao2. ");
    client.expect("xin chào. ");
    check(client.bareCommits() == 0, "Firefox preedit uses composition for standalone boundaries");
    client.focusOut();
}

void testFirefoxSelectionArrow(IBusBus *bus) {
    Client client(bus, true, false, "gtk3-im:firefox");
    client.focusIn();
    client.select(bus, "fcitx5-unikey-vni-immediate");
    client.field("x má!", 4, 4);
    client.key(IBUS_KEY_Left, IBUS_SHIFT_MASK, false);
    client.move(3, 4);
    client.key(IBUS_KEY_Left, IBUS_SHIFT_MASK, false);
    client.reset();
    client.move(2, 4);
    client.type("a61");
    client.expectSelection("x má!", 2, 4, "ấ");
    client.feedback(false);
    client.key(IBUS_KEY_Left, 0, false);
    client.expectField("x ấ!", 3);
    client.field("x ấ!", 2, 2, false);
    client.report("x má!", 4, 4);
    client.report("x ấ!", 3, 3);
    client.type("2 ");
    client.expectField("x 2 ấ!", 4);
    check(client.deletions() == 0, "Old selection and pre-arrow caret are unsafe rewrite sources");
    client.focusOut();
}

void testFirefoxPreeditAndRetone(IBusBus *bus) {
    for (const auto *engine : {"fcitx5-unikey-vni-immediate", "viet-vni-immediate",
                               "fcitx5-unikey-telex-immediate"}) {
        const bool telex = std::string_view(engine) == "fcitx5-unikey-telex-immediate";
        Client client(bus, true, false, "gtk3-im:org.mozilla.firefox");
        client.focusIn();
        client.select(bus, engine);
        client.field("x ", 2, 2);
        client.key('a');
        client.expectField("x ", 2, "a");
        client.type(telex ? "as " : "61 ");
        client.expectField("x ấ ", 4);
        client.type("linux 123 ");
        client.expectField("x ấ linux 123 ", 14);
        client.field("má", 2, 2);
        client.key(IBUS_KEY_a, IBUS_CONTROL_MASK, false);
        client.reset();
        client.move(2, 0);
        client.key('a');
        client.expectSelection("má", 2, 0, "a");
        client.type(telex ? "as " : "61 ");
        client.expectField("ấ ", 2);
        check(client.deletions() == 0, "Firefox new words and literal text stay in preedit");

        if (!telex) {
            client.field("x má đ", 4, 4);
            client.key(IBUS_KEY_Left, IBUS_SHIFT_MASK, false);
            client.key(IBUS_KEY_Left, IBUS_SHIFT_MASK, false);
            client.reset();
            client.move(2, 4);
            client.report("x má đ", 2, 2); // The client can omit the anchor.
            client.key('2');
            client.expectSelection("x má đ", 2, 4, "2");
            client.key(' ');
            client.expectField("x 2  đ", 4);
            check(client.deletions() == 0, "Firefox replaces only the selection");
        }

        client.field("má đ", 2, 2);
        client.key(telex ? 'f' : '2');
        client.expectField("mà đ", 2);
        check(client.deletions() == 1, "Firefox can retone committed text before a suffix");

        client.contentType(IBUS_INPUT_PURPOSE_PASSWORD);
        client.field("má", 2, 2, false);
        client.key(telex ? 'f' : '2', 0, false);
        client.expectField("má", 2);
        check(client.deletions() == 1, "Firefox password text receives untreated keys");
        client.focusOut();
    }

    Client client(bus, true, false, "gtk3-im:firefox");
    client.focusIn();
    client.select(bus, "fcitx5-unikey-vni-immediate");
    client.field("má", 2, 2);
    client.key('x');
    client.feedback(false);
    client.key(' ');
    client.expectField("máx ", 4);
    client.key('2');
    client.report("má", 2, 2); // The location before the preedit was committed.
    client.report("máx", 3, 3); // A preedit report from before the boundary.
    client.expectField("máx ", 4, "2");
    check(client.deletions() == 0, "A preedit commit fences the old caret before retoning");
    client.focusOut();
}

void testFirefoxPreeditSpaceFeedback(IBusBus *bus) {
    Client client(bus, true, false, "gtk3-im:org.mozilla.firefox");
    client.focusIn();
    client.select(bus, "fcitx5-unikey-vni-immediate");
    client.field("má ", 3, 3);
    client.key('a');
    client.feedback(false);
    client.key(' ');
    client.expectField("má a ", 5);
    // Firefox contenteditable can substitute a nonbreaking space.
    client.field("má a\u00a0", 5, 5);
    client.key(IBUS_KEY_Left, 0, false);
    client.move(4, 4);
    client.feedback(true);
    client.key('2');
    client.expectField("má à\u00a0", 4);
    check(client.deletions() == 1, "A confirmed preedit commit permits retoning at the new caret");
    client.focusOut();
}
#endif

void testDeferredInputAtSelection(IBusBus *bus) {
    Client client(bus, true);
    client.focusIn();
    client.select(bus, "fcitx5-unikey-vni-immediate");
    client.field("target ", 7, 7);
    client.feedback(false);
    client.type("ca");
    client.expectField("target c", 8);

    // The document confirms the insertion, but the user has selected text
    // elsewhere before the deferred 'a' could be applied.
    client.move(0, 6);
    client.key(IBUS_KEY_c, IBUS_CONTROL_MASK, false);
    client.expectSelection("target c", 0, 6);
    check(client.deletions() == 0, "Copy must not flush deferred text into a new selection");

    client.feedback(true);
    client.field("雪 má", 4, 4);
    client.key('2');
    client.expectField("雪 mà", 4);
    client.focusOut();
}

void testDeferredInputInReplacedField(IBusBus *bus) {
    Client client(bus, true);
    client.focusIn();
    client.select(bus, "fcitx5-unikey-vni-immediate");
    client.field("source ", 7, 7);
    client.feedback(false);
    client.type("ca");
    client.expectField("source c", 8);

    // An editor can replace the document without changing the IBus context.
    // Tab must not flush the previous field's deferred 'a' here.
    client.field("target ", 7, 7);
    client.key(IBUS_KEY_Tab, 0, false);
    client.expectField("target ", 7);
    client.focusOut();
}

void testDeferredWordInput(IBusBus *bus, const char *engine) {
    Client client(bus, true);
    client.focusIn();
    client.select(bus, engine);
    client.field("雪 ", 2, 2);
    client.type("ca");
    client.expectField("雪 ca", 4);
    client.feedback(false);
    client.type("n1");
    client.key(IBUS_KEY_BackSpace);
    client.type(" ");
    client.expectField("雪 can", 5);
    client.feedback(true);
    client.report("雪 can", 5, 5);
    client.expectField("雪 cá ", 5);
    check(client.deletions() == 1, "The held tone and Backspace edit only the confirmed word once");

    // Even a very fast burst must stay ordered behind the pending edit.
    client.feedback(false);
    client.type("ca12 a61 ca12 a61 ca12 a61 ");
    client.expectField("雪 cá c", 6);
    client.feedback(true);
    client.report("雪 cá c", 6, 6);
    client.expectField("雪 cá cà ấ cà ấ cà ấ ", 20);
    // Shift+Space restores the original spelling. A batch must preserve
    // the strokes and the modifier state at the end of the word.
    client.feedback(false);
    client.type("ca12");
    client.key(IBUS_KEY_space, IBUS_SHIFT_MASK);
    client.expectField("雪 cá cà ấ cà ấ cà ấ c", 21);
    client.feedback(true);
    client.report("雪 cá cà ấ cà ấ cà ấ c", 21, 21);
    client.expectField("雪 cá cà ấ cà ấ cà ấ ca12 ", 25);
    client.focusOut();
}

void testDeferredBackspace(IBusBus *bus, const char *engine) {
    {
        Client client(bus, true);
        client.focusIn();
        client.select(bus, engine);
        client.field("xin ", 4, 4);
        client.key('c');
        client.expectField("xin c", 5);
        client.feedback(false);
        client.type("a1 ");
        client.key(IBUS_KEY_BackSpace);
        client.key(IBUS_KEY_BackSpace);
        client.key(' ');
        client.expectField("xin ca", 6);
        client.feedback(true);
        client.report("xin ca", 6, 6);
        client.expectField("xin c ", 6);
        client.focusOut();
    }
    // Once Backspace removes the entire new word, the next modifier
    // applies to the existing text at the newly acknowledged caret.
    {
        Client client(bus, true);
        client.focusIn();
        client.select(bus, engine);
        client.field("ca", 2, 2, false);
        client.key('N', IBUS_SHIFT_MASK);
        client.key(IBUS_KEY_BackSpace);
        client.key('1');
        client.report("ca", 2, 2);
        client.expectField("cá", 2);
        client.focusOut();
    }
    {
        Client client(bus, true);
        client.focusIn();
        client.select(bus, engine);
        client.field("雪 ", 2, 2);
        client.type("ca");
        client.expectField("雪 ca", 4);
        client.feedback(false);
        client.type("n1");
        client.key(IBUS_KEY_BackSpace);
        client.key(IBUS_KEY_BackSpace);
        client.expectField("雪 can", 5);
        client.feedback(true);
        client.report("雪 can", 5, 5);
        client.expectField("雪 c", 3);
        client.focusOut();
    }
}

void testCaretReturnsToPendingPosition(IBusBus *bus) {
    Client client(bus, true);
    client.focusIn();
    client.select(bus, "fcitx5-unikey-vni-immediate");
    client.field("má", 2, 2);
    client.feedback(false);
    client.key('o');
    client.expectField("máo", 3);

    client.move(2, 2);
    client.move(3, 3); // Also looks like a delayed acknowledgment for 'o'.
    client.key('2');
    client.expectField("máo", 3, "2");
    check(client.deletions() == 0, "A report that may be stale cannot confirm the old caret");
    client.focusOut();
}

void testDeferredRestoreAtMovedCaret(IBusBus *bus) {
    Client client(bus, true);
    client.focusIn();
    client.select(bus, "fcitx5-unikey-vni-immediate");
    client.field("x !", 2, 2);
    client.type("ca");
    client.expectField("x ca!", 4);
    client.feedback(false);
    client.key('1');
    client.expectField("x cá!", 4);
    client.key(IBUS_KEY_Shift_L, 0, false);
    client.key(IBUS_KEY_Shift_R);

    client.move(5, 5);
    client.report("x cá!", 4, 4);
    client.key(IBUS_KEY_Tab, 0, false);
    client.expectField("x cá!", 5);
    check(client.deletions() == 1, "A delayed report cannot restore typing at a different caret");
    client.focusOut();
}

void testDelayedReportAfterReset(IBusBus *bus) {
    Client client(bus, true);
    client.focusIn();
    client.select(bus, "fcitx5-unikey-vni-immediate");
    client.field("cá", 2, 2);
    client.feedback(false);
    client.key('2');
    client.expectField("cà", 2);

    client.reset();
    client.field("ex", 2, 2, false);
    client.report("cà", 2, 2); // The old widget's delayed edit acknowledgment.
    client.key('1');
    client.feedback(true);
    client.report("ex", 2, 2);
    client.expectField("ex1", 3);
    check(client.deletions() == 1, "A delayed acknowledgment cannot authorize a delete after reset");
    client.focusOut();
}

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

    for (auto engine : {"fcitx5-unikey-vni-immediate", "viet-vni-immediate"}) {
        std::cerr << "Testing " << engine << '\n';
        testImmediate(bus, engine);
        testSelectionFeedback(bus, engine);
        testFallback(bus, engine);
        testDeferredWordInput(bus, engine);
        testDeferredBackspace(bus, engine);
    }
    testTelexImmediate(bus);
    testCoordinateOffsets(bus);
    testPassthroughBackspace(bus);
    testSpaceAfterNativeBackspace(bus);
    testResetAfterNativeBackspace(bus);
    testRetoneAfterResetAndNavigation(bus);
#if IBUS_CHECK_VERSION(1, 5, 27)
    testFirefoxDelayedPreedit(bus);
    testFirefoxQueuedWords(bus);
    testFirefoxStaleWordAfterBoundary(bus);
    testFirefoxStalePreeditAfterAck(bus);
    testFirefoxPreeditBeforeArrow(bus);
    testFirefoxConfirmedArrowAfterPreedit(bus);
    testFirefoxNewDocumentAfterAck(bus);
    testFirefoxPreeditBoundaries(bus);
    testFirefoxSelectionArrow(bus);
    testFirefoxPreeditAndRetone(bus);
    testFirefoxPreeditSpaceFeedback(bus);
#endif
    testDeferredInputAtSelection(bus);
    testDeferredInputInReplacedField(bus);
    testCaretReturnsToPendingPosition(bus);
    testDeferredRestoreAtMovedCaret(bus);
    testDelayedReportAfterReset(bus);

    g_object_unref(bus);
}
