// SPDX-License-Identifier: GPL-2.0-or-later
#include "composition.h"
#include "vni.h"

#include <ibus.h>

#include <memory>
#include <string_view>

namespace {

constexpr char componentName[] = "org.freedesktop.IBus.Fcitx5Unikey";
constexpr char telexName[] = "fcitx5-unikey-telex";
constexpr char vniName[] = "fcitx5-unikey-vni";
constexpr char independentName[] = "viet-vni";
constexpr viet::Context preeditOnly{
    {true}, {{}, 0, 0, -1, false, false, false, false}, false};

class Session {
public:
    explicit Session(std::string_view engineName)
        : composer_(makeComposer(engineName)), editor_(*composer_) {}

    bool dispatch(IBusEngine *engine, viet::Event event) {
        const auto result = editor_.handle(event, preeditOnly);
        for (const auto &edit : result.edits) {
            if (edit.action == viet::Action::Commit && !edit.remove) {
                ibus_engine_commit_text(
                    engine, ibus_text_new_from_string(edit.insert.c_str()));
            }
        }
        if (result.refreshPreedit && (visible_ || !editor_.preedit().empty())) {
            const auto &text = editor_.preedit();
            visible_ = !text.empty();
            ibus_engine_update_preedit_text_with_mode(
                engine, ibus_text_new_from_string(text.c_str()),
                static_cast<guint>(g_utf8_strlen(text.c_str(), -1)), visible_,
                IBUS_ENGINE_PREEDIT_CLEAR);
        }
        return result.consumed;
    }

    void reset(IBusEngine *engine) {
        lastShift_ = 0;
        dispatch(engine, {viet::EventType::Reset});
    }

    void setContentType(IBusEngine *engine, guint purpose) {
        privateInput_ = purpose == IBUS_INPUT_PURPOSE_PASSWORD ||
                        purpose == IBUS_INPUT_PURPOSE_PIN;
        if (privateInput_) {
            reset(engine);
        }
    }

    bool key(IBusEngine *engine, guint keyval, guint state) {
        if (privateInput_ || (state & (IBUS_RELEASE_MASK | IBUS_FORWARD_MASK))) {
            return false;
        }
        constexpr guint shortcutMask = IBUS_CONTROL_MASK | IBUS_MOD1_MASK |
                                       IBUS_MOD4_MASK | IBUS_SUPER_MASK |
                                       IBUS_HYPER_MASK | IBUS_META_MASK;
        if (!(state & shortcutMask) &&
            (keyval == IBUS_KEY_Shift_L || keyval == IBUS_KEY_Shift_R)) {
            if (editor_.composing() && lastShift_) {
                lastShift_ = 0;
                return dispatch(engine, {viet::EventType::Restore});
            }
            lastShift_ = editor_.composing() ? keyval : 0;
            return false;
        }

        lastShift_ = 0;
        if (keyval == IBUS_KEY_Escape && !(state & shortcutMask) &&
            editor_.composing()) {
            reset(engine);
            return true;
        }
        if (state & shortcutMask) {
            return dispatch(engine, {viet::EventType::Flush});
        }
        if (keyval >= IBUS_KEY_Shift_L && keyval <= IBUS_KEY_Hyper_R) {
            return false;
        }
        if (keyval == IBUS_KEY_BackSpace) {
            return dispatch(engine, {viet::EventType::Backspace});
        }
        if (keyval >= IBUS_KEY_KP_0 && keyval <= IBUS_KEY_KP_9) {
            keyval = IBUS_KEY_0 + keyval - IBUS_KEY_KP_0;
        } else if (keyval == IBUS_KEY_KP_Space) {
            keyval = IBUS_KEY_space;
        }
        if (keyval >= IBUS_KEY_space && keyval <= IBUS_KEY_asciitilde) {
            if (auto *unikey =
                    dynamic_cast<fcitx::UnikeyComposer *>(composer_.get())) {
                unikey->setCapsState(state & IBUS_SHIFT_MASK,
                                     state & IBUS_LOCK_MASK);
            }
            return dispatch(engine, {viet::EventType::Text,
                                     static_cast<viet::Key>(keyval),
                                     (state & IBUS_SHIFT_MASK) != 0});
        }
        return dispatch(engine, {viet::EventType::Flush});
    }

private:
    std::unique_ptr<viet::Composer> makeComposer(std::string_view engineName) {
        if (engineName == independentName) {
            return std::make_unique<viet::VniComposer>();
        }
        method_.setInputMethod(engineName == vniName ? UkVni : UkTelex);
        return std::make_unique<fcitx::UnikeyComposer>(&method_);
    }

    UnikeyInputMethod method_;
    std::unique_ptr<viet::Composer> composer_;
    viet::Editor editor_;
    guint lastShift_ = 0;
    bool visible_ = false;
    bool privateInput_ = false;
};

struct VietEngine {
    IBusEngine parent;
    Session *session;
};

struct VietEngineClass {
    IBusEngineClass parent;
};

G_DEFINE_TYPE(VietEngine, viet_engine, IBUS_TYPE_ENGINE)

Session &session(IBusEngine *engine) {
    return *reinterpret_cast<VietEngine *>(engine)->session;
}

void viet_engine_init(VietEngine *) {}

void viet_engine_class_init(VietEngineClass *klass) {
    auto *objectClass = G_OBJECT_CLASS(klass);
    objectClass->constructed = [](GObject *object) {
        G_OBJECT_CLASS(viet_engine_parent_class)->constructed(object);
        auto *engine = reinterpret_cast<VietEngine *>(object);
        engine->session = new Session(ibus_engine_get_name(IBUS_ENGINE(engine)));
    };
    objectClass->finalize = [](GObject *object) {
        delete reinterpret_cast<VietEngine *>(object)->session;
        G_OBJECT_CLASS(viet_engine_parent_class)->finalize(object);
    };

    auto *engineClass = IBUS_ENGINE_CLASS(klass);
    engineClass->process_key_event = [](IBusEngine *engine, guint keyval, guint,
                                       guint state) -> gboolean {
        return session(engine).key(engine, keyval, state);
    };
    engineClass->reset = [](IBusEngine *engine) { session(engine).reset(engine); };
    engineClass->focus_out = [](IBusEngine *engine) { session(engine).reset(engine); };
    engineClass->disable = [](IBusEngine *engine) { session(engine).reset(engine); };
    engineClass->set_content_type = [](IBusEngine *engine, guint purpose, guint) {
        session(engine).setContentType(engine, purpose);
    };
}

} // namespace

int main() {
    ibus_init();
    auto *bus = ibus_bus_new();
    if (!ibus_bus_is_connected(bus)) {
        g_printerr("Could not connect to the IBus daemon.\n");
        g_object_unref(bus);
        return 1;
    }

    g_signal_connect(bus, "disconnected",
                     G_CALLBACK(+[](IBusBus *, gpointer) { ibus_quit(); }),
                     nullptr);
    auto *factory = ibus_factory_new(ibus_bus_get_connection(bus));
    ibus_factory_add_engine(factory, telexName, viet_engine_get_type());
    ibus_factory_add_engine(factory, vniName, viet_engine_get_type());

    ibus_factory_add_engine(factory, independentName, viet_engine_get_type());

    constexpr guint primaryOwner = 1; // org.freedesktop.DBus RequestName reply
    if (ibus_bus_request_name(bus, componentName,
                              IBUS_BUS_NAME_FLAG_DO_NOT_QUEUE) != primaryOwner) {
        g_printerr("Could not acquire the IBus component name.\n");
        g_object_unref(factory);
        g_object_unref(bus);
        return 1;
    }

    ibus_main();
    g_object_unref(factory);
    g_object_unref(bus);
}
