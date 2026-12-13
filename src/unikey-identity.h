/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef UNIKEY_IDENTITY_H
#define UNIKEY_IDENTITY_H

#ifdef ENABLE_QDUC
#define UNIKEY_ADDON_ID "unikey-qduc"
#else
#define UNIKEY_ADDON_ID "unikey"
#endif

namespace fcitx {

inline constexpr char unikeyConfigPath[] = "conf/" UNIKEY_ADDON_ID ".conf";

} // namespace fcitx

#endif // UNIKEY_IDENTITY_H
