#if defined(__x86_64__)
#if defined(__APPLE__) || defined(USE_BSS_LOWMEM)
	#include "basic-dyngen-ops-x86_64_macos.hpp"
#else
	#include "basic-dyngen-ops-x86_64.hpp"
#endif
#elif defined(__i386__)
	#include "basic-dyngen-ops-x86_32.hpp"
#else
	#error Unknown platform
#endif
