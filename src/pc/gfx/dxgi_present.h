#ifndef SM64_PC_DXGI_PRESENT_H
#define SM64_PC_DXGI_PRESENT_H

#include <stdbool.h>
#include <stdint.h>

#ifdef _WIN32

struct SDL_Window;

bool dxgi_present_init(struct SDL_Window *wnd, uint32_t width, uint32_t height);
bool dxgi_present_resize(uint32_t width, uint32_t height);
bool dxgi_present_active(void);
uint32_t dxgi_present_get_fbo(void);
bool dxgi_present_has_tearing(void);
void dxgi_present_swap(bool vsync);
void dxgi_present_shutdown(void);

#endif /* _WIN32 */

#endif /* SM64_PC_DXGI_PRESENT_H */
