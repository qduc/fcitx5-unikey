// SPDX-License-Identifier: GPL-2.0-or-later
// Test-only input method for a private KWin session. Never install this addon.
#include <fcitx-utils/event.h>
#include <fcitx/addonfactory.h>
#include <fcitx/addonmanager.h>
#include <fcitx/instance.h>
#include <fcitx/event.h>
#include <deque>
#include <fcitx/inputcontext.h>
#include <fcitx/inputmethodengine.h>
#include <fcitx/surroundingtext.h>
#include <fstream>
#include <iomanip>

namespace fcitx {
class Probe final : public InputMethodEngine {
public:
    explicit Probe(Instance *instance) : instance_(instance) {}

private:
    static void logSample(InputContext *ic, char sym) {
        const auto &st = ic->surroundingText();
        const auto flags = ic->capabilityFlags();
        std::ofstream log(std::string(getenv("HOME")) + "/probe.tsv", std::ios::app);
        log << now(CLOCK_MONOTONIC) << '\t' << sym << '\t' << ic->frontend() << '\t'
            << ic->program() << '\t' << ic->hasFocus() << '\t';
        for (auto byte : ic->uuid()) {
            log << std::hex << std::setfill('0') << std::setw(2) << int(byte);
        }
        log << std::dec << '\t' << flags.toInteger() << '\t'
            << flags.test(CapabilityFlag::SurroundingText)
            << '\t' << st.isValid() << '\t' << st.cursor() << '\t' << st.anchor()
            << '\t';
        // A contenteditable snapshot may contain tabs and line breaks.
        for (unsigned char byte : st.text()) {
            log << std::hex << std::setw(2) << int(byte);
        }
        log << std::endl;
    }

    void reset(const InputMethodEntry &, InputContextEvent &event) override {
        if (owner_.get() == event.inputContext()) {
            cancel();
        }
    }

    void cancel() {
        if (timer_) {
            timer_->setEnabled(false);
        }
        queue_.clear();
        owner_.unwatch();
    }

    // Test-only FIFO. The client may reuse the same IC across DOM fields.
    void drain(InputContext *ic) {
        while (!queue_.empty()) {
            char key = queue_.front();
            queue_.pop_front();
            if (key == 't') {
                ic->commitString("â");
                continue;
            }
            const int count = (key - 'g') % 3 + 1;
            if (key <= 'i') {
                ic->deleteSurroundingText(-count, count);
            } else {
                for (int i = 0; i < count; ++i) {
                    ic->forwardKey(Key(FcitxKey_BackSpace));
                    ic->forwardKey(Key(FcitxKey_BackSpace), true);
                }
            }
            if (key < 'm') {
                ic->commitString("ếabc");
                continue;
            }
            owner_ = ic->watch();
            if (!timer_) {
                timer_ = instance_->eventLoop().addTimeEvent(
                    CLOCK_MONOTONIC, 0, 1000, [this](EventSourceTime *, uint64_t) {
                        auto *target = owner_.get();
                        if (!target || !target->hasFocus()) {
                            cancel();
                            return true;
                        }
                        logSample(target, '!');
                        target->commitString("ếabc");
                        if (owner_.get() == target) {
                            owner_.unwatch();
                            drain(target);
                        }
                        return true;
                    });
            }
            timer_->setTime(now(CLOCK_MONOTONIC) + (key < 'p' ? 5000 : 50000));
            timer_->setOneShot();
            return;
        }
    }

    void keyEvent(const InputMethodEntry &, KeyEvent &event) override {
        if (event.isRelease()) {
            return;
        }
        auto *ic = event.inputContext();
        const auto sym = event.key().sym();
        logSample(ic, static_cast<char>(sym));
        event.filterAndAccept();
        if ((sym >= FcitxKey_g && sym <= FcitxKey_r) || sym == FcitxKey_t) {
            if (!owner_.isNull() && owner_.get() != ic) {
                cancel();
            }
            queue_.push_back(static_cast<char>(sym));
            if (owner_.isNull()) {
                drain(ic);
            }
            return;
        }
        switch (sym) {
        case FcitxKey_a:
            ic->commitString("â");
            break;
        case FcitxKey_b:
            ic->deleteSurroundingText(-1, 1);
            break;
        case FcitxKey_c:
            ic->deleteSurroundingText(-2, 2);
            break;
        case FcitxKey_d:
            ic->deleteSurroundingText(-1, 1);
            ic->commitString("â");
            break;
        case FcitxKey_e:
        case FcitxKey_f:
            ic->forwardKey(Key(FcitxKey_BackSpace));
            ic->forwardKey(Key(FcitxKey_BackSpace), true);
            if (sym == FcitxKey_f) {
                ic->commitString("â");
            }
            break;
        default: // z samples the surrounding text without editing.
            break;
        }
    }

    Instance *instance_;
    std::unique_ptr<EventSourceTime> timer_;
    TrackableObjectReference<InputContext> owner_;
    std::deque<char> queue_;
};

class ProbeFactory final : public AddonFactory {
    AddonInstance *create(AddonManager *manager) override {
        return new Probe(manager->instance());
    }
};
} // namespace fcitx

FCITX_ADDON_FACTORY_V2(inputprobe, fcitx::ProbeFactory)
