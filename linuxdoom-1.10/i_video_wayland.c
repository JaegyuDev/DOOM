// i_video.c -- SDL2 backend for linuxdoom-1.10
// Drop-in replacement for the original X11/XShm i_video.c.
// Works natively under Wayland via SDL2's Wayland backend.
//
// Implements: I_InitGraphics, I_ShutdownGraphics, I_SetPalette,
//             I_UpdateNoBlit, I_FinishUpdate, I_WaitVBL,
//             I_ReadScreen, I_BeginRead, I_EndRead,
//             I_StartFrame, I_StartTic

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL2/SDL.h>

#include "doomstat.h"
#include "i_system.h"
#include "i_video.h"
#include "v_video.h"
#include "m_argv.h"
#include "d_main.h"
#include "d_event.h"
#include "doomdef.h"

// Scale factor: window will be SCREENWIDTH*SCALE x SCREENHEIGHT*SCALE
#define SCALE 3

static SDL_Window*   sdl_window   = NULL;
static SDL_Renderer* sdl_renderer = NULL;
static SDL_Texture*  sdl_texture  = NULL;

// RGBA pixel buffer — screens[0] is palette-indexed, we expand it here
static uint32_t rgba_buf[SCREENWIDTH * SCREENHEIGHT];

// Current palette: 256 RGBA entries built from I_SetPalette
static uint32_t palette[256];

// Doom key translation
static int xlatekey(SDL_Keycode sym)
{
    switch (sym)
    {
        case SDLK_LEFT:         return KEY_LEFTARROW;
        case SDLK_RIGHT:        return KEY_RIGHTARROW;
        case SDLK_UP:           return KEY_UPARROW;
        case SDLK_DOWN:         return KEY_DOWNARROW;
        case SDLK_ESCAPE:       return KEY_ESCAPE;
        case SDLK_RETURN:       return KEY_ENTER;
        case SDLK_TAB:          return KEY_TAB;
        case SDLK_F1:           return KEY_F1;
        case SDLK_F2:           return KEY_F2;
        case SDLK_F3:           return KEY_F3;
        case SDLK_F4:           return KEY_F4;
        case SDLK_F5:           return KEY_F5;
        case SDLK_F6:           return KEY_F6;
        case SDLK_F7:           return KEY_F7;
        case SDLK_F8:           return KEY_F8;
        case SDLK_F9:           return KEY_F9;
        case SDLK_F10:          return KEY_F10;
        case SDLK_F11:          return KEY_F11;
        case SDLK_F12:          return KEY_F12;
        case SDLK_BACKSPACE:
        case SDLK_DELETE:       return KEY_BACKSPACE;
        case SDLK_PAUSE:        return KEY_PAUSE;
        case SDLK_EQUALS:       return KEY_EQUALS;
        case SDLK_MINUS:        return KEY_MINUS;
        case SDLK_RSHIFT:
        case SDLK_LSHIFT:       return KEY_RSHIFT;
        case SDLK_RCTRL:
        case SDLK_LCTRL:        return KEY_RCTRL;
        case SDLK_RALT:
        case SDLK_LALT:         return KEY_RALT;
        default:
            // SDL keycodes for ASCII printable chars match Doom's
            if (sym >= SDLK_SPACE && sym < 127)
                return (int)sym;
            return 0;
    }
}

void I_InitGraphics(void)
{
    if (SDL_Init(SDL_INIT_VIDEO) < 0)
        I_Error("I_InitGraphics: SDL_Init failed: %s", SDL_GetError());

    sdl_window = SDL_CreateWindow(
        "DOOM",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        SCREENWIDTH * SCALE, SCREENHEIGHT * SCALE,
        SDL_WINDOW_SHOWN
    );
    if (!sdl_window)
        I_Error("I_InitGraphics: SDL_CreateWindow failed: %s", SDL_GetError());

    sdl_renderer = SDL_CreateRenderer(sdl_window, -1,
        SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!sdl_renderer)
        I_Error("I_InitGraphics: SDL_CreateRenderer failed: %s", SDL_GetError());

    // SDL_PIXELFORMAT_ARGB8888 matches the uint32_t layout we write into rgba_buf
    sdl_texture = SDL_CreateTexture(
        sdl_renderer,
        SDL_PIXELFORMAT_ARGB8888,
        SDL_TEXTUREACCESS_STREAMING,
        SCREENWIDTH, SCREENHEIGHT
    );
    if (!sdl_texture)
        I_Error("I_InitGraphics: SDL_CreateTexture failed: %s", SDL_GetError());

    // Allocate screens[0] — the palette-indexed framebuffer the rest of Doom writes into
    screens[0] = (byte*) malloc(SCREENWIDTH * SCREENHEIGHT);
    if (!screens[0])
        I_Error("I_InitGraphics: out of memory for screens[0]");

    memset(screens[0], 0, SCREENWIDTH * SCREENHEIGHT);

    // Default greyscale palette until I_SetPalette is called
    for (int i = 0; i < 256; i++)
        palette[i] = (0xFF << 24) | (i << 16) | (i << 8) | i;
}

void I_ShutdownGraphics(void)
{
    if (sdl_texture)  { SDL_DestroyTexture(sdl_texture);   sdl_texture  = NULL; }
    if (sdl_renderer) { SDL_DestroyRenderer(sdl_renderer); sdl_renderer = NULL; }
    if (sdl_window)   { SDL_DestroyWindow(sdl_window);     sdl_window   = NULL; }
    SDL_Quit();
}

// Called with a pointer into the PLAYPAL lump: 256 * 3 bytes of RGB
void I_SetPalette(byte* pal)
{
    for (int i = 0; i < 256; i++)
    {
        byte r = *pal++;
        byte g = *pal++;
        byte b = *pal++;
        // ARGB8888: alpha=0xFF, then R G B
        palette[i] = (0xFF << 24) | (r << 16) | (g << 8) | b;
    }
}

void I_UpdateNoBlit(void)
{
    // Nothing — we blit everything in I_FinishUpdate
}

void I_FinishUpdate(void)
{
    // Expand palette-indexed screens[0] → ARGB rgba_buf
    byte*     src  = screens[0];
    uint32_t* dest = rgba_buf;
    int       n    = SCREENWIDTH * SCREENHEIGHT;
    while (n--)
        *dest++ = palette[*src++];

    SDL_UpdateTexture(sdl_texture, NULL, rgba_buf, SCREENWIDTH * sizeof(uint32_t));
    SDL_RenderClear(sdl_renderer);
    SDL_RenderCopy(sdl_renderer, sdl_texture, NULL, NULL);
    SDL_RenderPresent(sdl_renderer);
}

void I_ReadScreen(byte* scr)
{
    memcpy(scr, screens[0], SCREENWIDTH * SCREENHEIGHT);
}


void I_StartFrame(void)
{
    // Nothing pre-frame
}

void I_StartTic(void)
{
    SDL_Event e;
    event_t   doom_event;

    while (SDL_PollEvent(&e))
    {
        switch (e.type)
        {
            case SDL_QUIT:
                I_Quit();
                break;

            case SDL_KEYDOWN:
            case SDL_KEYUP:
            {
                int key = xlatekey(e.key.keysym.sym);
                if (!key) break;
                doom_event.type  = (e.type == SDL_KEYDOWN) ? ev_keydown : ev_keyup;
                doom_event.data1 = key;
                D_PostEvent(&doom_event);
                break;
            }

            case SDL_MOUSEMOTION:
                doom_event.type  = ev_mouse;
                doom_event.data1 = SDL_GetMouseState(NULL, NULL) &
                                   (SDL_BUTTON_LMASK | SDL_BUTTON_RMASK | SDL_BUTTON_MMASK);
                doom_event.data2 = e.motion.xrel << 2;
                doom_event.data3 = e.motion.yrel << 2;
                D_PostEvent(&doom_event);
                break;

            case SDL_MOUSEBUTTONDOWN:
            case SDL_MOUSEBUTTONUP:
            {
                int btn = 0;
                if (e.button.button == SDL_BUTTON_LEFT)   btn = 1;
                if (e.button.button == SDL_BUTTON_RIGHT)  btn = 2;
                if (e.button.button == SDL_BUTTON_MIDDLE) btn = 4;
                doom_event.type  = ev_mouse;
                doom_event.data1 = (e.type == SDL_MOUSEBUTTONDOWN)
                                   ? (SDL_GetMouseState(NULL, NULL) | btn)
                                   : (SDL_GetMouseState(NULL, NULL) & ~btn);
                doom_event.data2 = 0;
                doom_event.data3 = 0;
                D_PostEvent(&doom_event);
                break;
            }
        }
    }
}
