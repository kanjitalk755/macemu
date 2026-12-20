#ifndef JIT_TARGET_CACHE_H
#define JIT_TARGET_CACHE_H

static inline void flush_icache_range(unsigned long start, unsigned long stop)
{
#if defined(__x86_64__)
	(void)start;
	(void)stop;
	unsigned int eax = 0, ebx, ecx, edx;
	__asm__ __volatile__ (
		"cpuid"
		: "+a" (eax), "=b" (ebx), "=c" (ecx), "=d" (edx)
		:
		: "memory"
	);
#elif defined(__i386__)
	(void)start;
	(void)stop;
	unsigned int eax = 0, ebx, ecx, edx;
#if defined(__PIC__)
	__asm__ __volatile__ (
		"xchgl %%ebx, %1\n\t"
		"cpuid\n\t"
		"xchgl %%ebx, %1"
		: "+a" (eax), "=r" (ebx), "=c" (ecx), "=d" (edx)
		:
		: "memory"
	);
#else
	__asm__ __volatile__ (
		"cpuid"
		: "+a" (eax), "=b" (ebx), "=c" (ecx), "=d" (edx)
		:
		: "memory"
	);
#endif
#else
	__builtin___clear_cache((char *)start, (char *)stop);
#endif
}

static inline void dyngen_flush_icache_range(unsigned long start, unsigned long stop)
{
	flush_icache_range(start, stop);
}

#endif /* JIT_TARGET_CACHE_H */
