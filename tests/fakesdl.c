/* Stands in for SDL3.dll with one DualSense on it. `buttons` has a bit for each
 * of SDL's button numbers. */
#include <stdint.h>
#include <stdlib.h>
__declspec(dllexport) uint32_t buttons;
static int pad;
#define API __declspec(dllexport)
API uint32_t SDL_WasInit(uint32_t flags) { return flags; }
API uint32_t* SDL_GetGamepads(int* count)
{
    uint32_t* ids = calloc(2, sizeof *ids);
    ids[0] = 1;
    *count = 1;
    return ids;
}
API void* SDL_GetGamepadFromID(uint32_t id) { return id == 1 ? &pad : 0; }
API void SDL_LockJoysticks(void) {}
API void SDL_UnlockJoysticks(void) {}
API int SDL_GetGamepadType(void* p) { (void)p; return 6; }
API const char* SDL_GetGamepadName(void* p) { (void)p; return "DualSense Wireless Controller"; }
API uint16_t SDL_GetGamepadVendor(void* p) { (void)p; return 0x054C; }
API uint16_t SDL_GetGamepadProduct(void* p) { (void)p; return 0x0CE6; }
API _Bool SDL_GetGamepadButton(void* p, int button) { (void)p; return (buttons >> button) & 1; }
API int16_t SDL_GetGamepadAxis(void* p, int axis) { (void)p; (void)axis; return 0; }
API void SDL_free(void* p) { free(p); }
