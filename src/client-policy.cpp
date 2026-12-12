/*
 * SPDX-FileCopyrightText: 2012-2018 CSSlayer <wengxt@gmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 */
#include "edit-plan.h"

namespace fcitx::editing {

ClientPolicy policyFor(std::string_view prog) {
    // These clients can advertise surrounding text but ignore deletions,
    // appending each rewritten word to the previous one.
    if (prog == "com.microsoft.VSCode" || prog == "code" ||
        prog == "org.kde.konsole" || prog == "konsole") {
        return {.preeditOnly = true};
    }
    // Treat various LibreOffice frontends as unsupported for surrounding-text
    // handling due to inconsistent surrounding snapshots.
    if (prog == "libreoffice" || prog == "LibreOffice" ||
        prog == "soffice" || prog == "soffice.bin" ||
        prog == "libreoffice-writer" || prog == "org.libreoffice.LibreOffice") {
        return {.preeditOnly = true};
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
        return {.appendSuffix = true, .dismissUrlCompletion = true};
    }
    if (prog == "firefox" || prog == "org.mozilla.firefox" ||
            prog == "firefox-bin" || prog == "Firefox") {
        return {.appendSuffix = true, .delayedSurrounding = true,
                .refreshAfterPause = true};
    }
    return {};
}

} // namespace fcitx::editing
