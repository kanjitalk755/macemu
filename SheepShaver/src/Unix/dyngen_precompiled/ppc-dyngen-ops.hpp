#if defined(__x86_64__)
#ifdef __APPLE__
	#include "ppc-dyngen-ops-x86_64_macos.hpp"
#elif defined(USE_BSS_LOWMEM)
	#include "ppc-dyngen-ops-x86_64_lowmem.hpp"
#else
	#include "ppc-dyngen-ops-x86_64.hpp"
#endif
#elif defined(__i386__)
	#include "ppc-dyngen-ops-x86_32.hpp"
#else
	#error Unknown platform
#endif
