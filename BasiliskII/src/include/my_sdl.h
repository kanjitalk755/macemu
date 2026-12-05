#include "config.h"

#if defined(USE_SDL3)
#include <SDL3/SDL.h>
#elif defined(USE_SDL2)
#include <SDL2/SDL.h>
#else
#include <SDL.h>
#endif

static inline bool sdl_init_subsystems(Uint32 flags)
{
#if SDL_VERSION_ATLEAST(3, 0, 0)
	return SDL_Init(flags);
#else
	return SDL_Init(flags) == 0;
#endif
}
