/* Fixed US keymap for a persistent virtual keyboard on the lab compositor. */
#define _GNU_SOURCE
#include <linux/input-event-codes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>
#include <xkbcommon/xkbcommon.h>

#include "virtual-keyboard-client.h"

struct globals {
    struct wl_seat *seat;
    struct zwp_virtual_keyboard_manager_v1 *manager;
};

static void registry_global(void *data, struct wl_registry *registry,
                            uint32_t name, const char *interface,
                            uint32_t version) {
    (void)version;
    struct globals *globals = data;
    if (strcmp(interface, wl_seat_interface.name) == 0) {
        globals->seat = wl_registry_bind(registry, name, &wl_seat_interface, 1);
    } else if (strcmp(interface, zwp_virtual_keyboard_manager_v1_interface.name) == 0) {
        globals->manager = wl_registry_bind(
            registry, name, &zwp_virtual_keyboard_manager_v1_interface, 1);
    }
}

static void registry_remove(void *data, struct wl_registry *registry, uint32_t name) {
    (void)data;
    (void)registry;
    (void)name;
}

static uint32_t milliseconds(void) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint32_t)(now.tv_sec * 1000 + now.tv_nsec / 1000000);
}

int main(void) {
    struct wl_display *display = wl_display_connect(NULL);
    if (!display) {
        perror("connect virtual keyboard to Wayland");
        return 1;
    }
    struct globals globals = {0};
    const struct wl_registry_listener listener = {registry_global, registry_remove};
    struct wl_registry *registry = wl_display_get_registry(display);
    wl_registry_add_listener(registry, &listener, &globals);
    if (wl_display_roundtrip(display) < 0 || !globals.seat || !globals.manager) {
        fputs("Wayland seat or virtual-keyboard-v1 unavailable\n", stderr);
        return 1;
    }
    struct zwp_virtual_keyboard_v1 *keyboard =
        zwp_virtual_keyboard_manager_v1_create_virtual_keyboard(globals.manager, globals.seat);

    struct xkb_context *context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    const struct xkb_rule_names names = {.layout = "us"};
    struct xkb_keymap *keymap = xkb_keymap_new_from_names(
        context, &names, XKB_KEYMAP_COMPILE_NO_FLAGS);
    if (!keymap) {
        fputs("Could not load the US keymap\n", stderr);
        return 1;
    }
    struct xkb_state *state = xkb_state_new(keymap);
    char *mapping = xkb_keymap_get_as_string(keymap, XKB_KEYMAP_FORMAT_TEXT_V1);
    size_t size = strlen(mapping) + 1;
    int fd = memfd_create("lab-keymap", MFD_CLOEXEC);
    if (fd < 0 || write(fd, mapping, size) != (ssize_t)size) {
        perror("write virtual keyboard keymap");
        return 1;
    }
    zwp_virtual_keyboard_v1_keymap(keyboard, WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1, fd, size);
    close(fd);
    free(mapping);

    char line[64];
    unsigned int code, down;
    while (wl_display_roundtrip(display) != -1) {
        puts("ready");
        fflush(stdout);
        if (!fgets(line, sizeof(line), stdin)) {
            zwp_virtual_keyboard_v1_destroy(keyboard);
            wl_display_roundtrip(display);
            wl_display_disconnect(display);
            return 0;
        }
        if (sscanf(line, "%u %u", &code, &down) != 2 || code > KEY_MAX || down > 1) {
            fputs("Expected an evdev keycode and a pressed state (0 or 1)\n", stderr);
            return 1;
        }
        zwp_virtual_keyboard_v1_key(keyboard, milliseconds(), code, down);
        enum xkb_state_component changed = xkb_state_update_key(
            state, code + 8, down ? XKB_KEY_DOWN : XKB_KEY_UP);
        if (changed) {
            zwp_virtual_keyboard_v1_modifiers(
                keyboard, xkb_state_serialize_mods(state, XKB_STATE_MODS_DEPRESSED),
                xkb_state_serialize_mods(state, XKB_STATE_MODS_LATCHED),
                xkb_state_serialize_mods(state, XKB_STATE_MODS_LOCKED),
                xkb_state_serialize_layout(state, XKB_STATE_LAYOUT_EFFECTIVE));
        }
    }
    fputs("Virtual keyboard lost its Wayland connection\n", stderr);
    return 1;
}
