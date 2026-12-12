// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace viet {

// Normalized numeric printable key code. Zero indicates no physical key.
using Key = std::uint32_t;

struct Stroke {
    Key sym = 0;
    bool passThrough = false;
    // Opaque composition token for a rebuilt character with no physical key.
    std::optional<int> rebuilt = std::nullopt;
};

class EditSession {
public:
    using Strokes = std::vector<Stroke>;
    // Reset the composition engine and render the supplied strokes.
    using Replay = std::function<std::string_view(const Strokes &)>;

    bool active() const { return !word_.empty() || !strokes_.empty(); }
    const std::string &word() const { return word_; }
    std::size_t strokeCount() const { return strokes_.size(); }
    std::size_t snapshotCount() const { return history_.size(); }

    void clearWord();
    void seed(Strokes strokes, std::size_t keyCount);
    void update(const std::string &text, const std::vector<Key> &keys,
                int passThroughIndex = -1);
    bool restore(const Replay &replay);
    bool restorePrefix(const std::string &target, const Replay &replay);

    // Recovery survives a word boundary but never a context change.
    void remember(std::string text, bool (*wordBreak)(unsigned char));
    const std::string &fallback() const { return fallback_; }
    std::size_t fallbackLength() const { return fallbackLength_; }

private:
    struct Entry {
        std::string text;
        Strokes strokes;
    };
    void record();
    void acceptReplay(const Strokes &strokes);

    std::string word_;
    Strokes strokes_;
    std::vector<Entry> history_;
    Strokes seed_;
    std::size_t seedKeyCount_ = 0;
    std::string fallback_;
    std::size_t fallbackLength_ = 0;
};

} // namespace viet
