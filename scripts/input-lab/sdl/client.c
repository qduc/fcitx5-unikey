/* Print native SDL text events separately from ordinary editing keys. */
#include <stdio.h>

#ifdef LAB_SDL3
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#else
#include <SDL.h>
#endif

static int failure(const char *operation)
{
    fprintf(stderr, "%s: %s\n", operation, SDL_GetError());
    return 1;
}

static void text_event(const char *type, const char *text)
{
    printf("%s\t", type);
    for (const unsigned char *byte = (const unsigned char *)text; *byte; ++byte) {
        printf("%02x", *byte);
    }
    putchar('\n');
}

static void editing_key(SDL_Keycode key)
{
    switch (key) {
    case SDLK_BACKSPACE:
        puts("key\tbackspace");
        break;
    case SDLK_DELETE:
        puts("key\tdelete");
        break;
    case SDLK_LEFT:
        puts("key\tleft");
        break;
    case SDLK_RIGHT:
        puts("key\tright");
        break;
    }
}

int main(void)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    SDL_SetHint("SDL_IME_IMPLEMENTED_UI", "composition");
#ifdef LAB_SDL3
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        return failure("SDL_Init");
    }
    SDL_Window *window = SDL_CreateWindow("UniKey SDL test", 320, 120, 0);
    int version = SDL_GetVersion();
    printf("version\t%d.%d.%d\n", SDL_VERSIONNUM_MAJOR(version),
           SDL_VERSIONNUM_MINOR(version), SDL_VERSIONNUM_MICRO(version));
#else
    if (SDL_Init(SDL_INIT_VIDEO) < 0) {
        return failure("SDL_Init");
    }
    SDL_Window *window = SDL_CreateWindow("UniKey SDL test", SDL_WINDOWPOS_CENTERED,
                                         SDL_WINDOWPOS_CENTERED, 320, 120, 0);
    SDL_version version;
    SDL_GetVersion(&version);
    printf("version\t%d.%d.%d\n", version.major, version.minor, version.patch);
#endif
    if (!window || !SDL_GetWindowSurface(window)) {
        return failure("create SDL window surface");
    }
    SDL_UpdateWindowSurface(window);
    SDL_Rect text_area = {16, 16, 288, 36};
#ifdef LAB_SDL3
    if (!SDL_SetTextInputArea(window, &text_area, 0) || !SDL_StartTextInput(window)) {
        return failure("start SDL text input");
    }
#else
    SDL_SetTextInputRect(&text_area);
    SDL_StartTextInput();
#endif
    printf("video\t%s\n", SDL_GetCurrentVideoDriver());
    int focused = 0;
    for (;;) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
#ifdef LAB_SDL3
            switch (event.type) {
            case SDL_EVENT_QUIT:
                SDL_StopTextInput(window);
                SDL_DestroyWindow(window);
                SDL_Quit();
                return 0;
            case SDL_EVENT_TEXT_INPUT:
                text_event("input", event.text.text);
                break;
            case SDL_EVENT_TEXT_EDITING:
                text_event("edit", event.edit.text);
                break;
            case SDL_EVENT_KEY_DOWN:
                editing_key(event.key.key);
                break;
            }
#else
            switch (event.type) {
            case SDL_QUIT:
                SDL_StopTextInput();
                SDL_DestroyWindow(window);
                SDL_Quit();
                return 0;
            case SDL_TEXTINPUT:
                text_event("input", event.text.text);
                break;
            case SDL_TEXTEDITING:
                text_event("edit", event.edit.text);
                break;
            case SDL_KEYDOWN:
                editing_key(event.key.keysym.sym);
                break;
            }
#endif
        }
        int current_focus = SDL_GetKeyboardFocus() == window;
        if (current_focus != focused) {
            puts(current_focus ? "focus\tin" : "focus\tout");
            focused = current_focus;
        }
        SDL_Delay(10);
    }
}
