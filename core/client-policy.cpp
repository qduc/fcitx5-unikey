/*
 * SPDX-FileCopyrightText: 2012-2018 CSSlayer <wengxt@gmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 */
#include "edit-plan.h"
#include "utf8.h"

namespace viet {

void ClientFeedback::sent(const Snapshot &snapshot, std::string_view before,
                          const Edit &edit) {
    appended_.clear();
    if (ignoredDelete_ || snapshot.url || edit.action != Action::Commit ||
        !edit.remove || edit.insert.empty() || !confirmsWord(snapshot, before)) {
        return;
    }
    const auto count = utf8::lengthValidated(edit.insert);
    if (count != utf8::INVALID_LENGTH) {
        appended_ = std::string(before) + edit.insert;
        cursor_ = snapshot.cursor + count;
    }
}

bool ClientFeedback::observe(const Snapshot &snapshot) {
    if (appended_.empty()) {
        return false;
    }
    // A stale report or a caret jump alone proves nothing. Require the
    // original word and the exact insertion at the append-only position.
    auto appended = snapshot;
    appended.expectedCursor = static_cast<int>(cursor_);
    ignoredDelete_ = !snapshot.url && snapshot.cursor == cursor_ &&
                     confirmsWord(appended, appended_);
    appended_.clear();
    return ignoredDelete_;
}

ClientPolicy policyFor(std::string_view prog, ClientRoute route,
                       bool trustedLibreOffice) {
    const bool directFcitx = route == ClientRoute::DirectFcitx;
    const bool waylandText = route == ClientRoute::WaylandText;
    // These clients can advertise surrounding text but ignore deletions,
    // appending each rewritten word to the previous one.
    if (prog == "com.microsoft.VSCode" || prog == "code" ||
        prog == "org.kde.konsole" || prog == "konsole") {
        return {.preeditOnly = true};
    }
    // The GTK Wayland path reports stale surrounding snapshots. Direct Fcitx
    // modules can provide current text, but the same program can open other
    // LibreOffice components. Keep direct editing opt-in.
    if (prog == "libreoffice" || prog == "LibreOffice" ||
        prog == "soffice" || prog == "soffice.bin" ||
        prog == "libreoffice-writer" || prog == "libreoffice-startcenter" ||
        prog == "org.libreoffice.LibreOffice") {
        return {.preeditOnly = !(directFcitx && trustedLibreOffice)};
    }

    if (prog == "google-chrome" || prog == "Google Chrome" ||
           prog == "com.google.Chrome" || prog == "chrome" ||
           prog == "chromium" || prog == "chromium-browser" ||
           prog == "org.chromium.Chromium" || prog == "brave" ||
           prog == "brave-browser" || prog == "com.brave.Browser" ||
           prog == "microsoft-edge" || prog == "Microsoft Edge" ||
           prog == "com.microsoft.Edge" || prog == "vivaldi" ||
           prog == "vivaldi-stable" || prog == "opera" ||
           prog == "com.opera.Opera") {
        // Ozone can coalesce reports across multiple keystrokes.
        return {.appendSuffix = true, .delayedSurrounding = waylandText,
                .verifyRewrites = waylandText, .guardAfterReset = waylandText,
                .dismissUrlCompletion = true};
    }
    if (waylandText && (prog == "Electron" || prog == "electron")) {
        // Electron can also lose a bare first commit on a newly opened
        // window. Use client preedit for new words and retone directly.
        return {.appendSuffix = true, .delayedSurrounding = true,
                .verifyRewrites = true, .guardAfterReset = true, .preeditNewWords = true};
    }
    // GTK Firefox can reset its input context on each commit, losing
    // the strokes needed to change a tone or restore the typed keys.
    if (prog == "gtk3-im:org.mozilla.firefox" || prog == "gtk3-im:firefox") {
        return {.appendSuffix = true, .delayedSurrounding = true, .preeditNewWords = true};
    }
    const bool firefox = prog == "firefox" || prog == "org.mozilla.firefox";
    if (firefox || prog == "firefox-bin" || prog == "Firefox") {
        return {.appendSuffix = true, .delayedSurrounding = true,
                .verifyRewrites = waylandText,
                .guardAfterBackspace = waylandText,
                .refreshAfterPause = true,
                .preeditNewWords = firefox &&
                                   (directFcitx || route == ClientRoute::DirectFcitxWithoutSurrounding)};
    }
    // D-Bus, IBus bridge and Wayland clients can process the next key
    // before reporting the preceding commit. Append without a deletion
    // whenever possible and verify the source before a rewrite.
    const bool asynchronous = directFcitx || route == ClientRoute::IBusBridge || waylandText;
    return {.appendSuffix = asynchronous, .delayedSurrounding = asynchronous,
            .verifyRewrites = asynchronous};
}

} // namespace viet
