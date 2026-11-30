// SPDX-License-Identifier: GPL-3.0-only
/* Small compiler-required memory primitives; no C library or allocator. */
#include <stddef.h>
#include <stdint.h>

int memcmp(const void *left, const void *right, size_t count)
{
    const uint8_t *a = left, *b = right;
    while (count--) {
        if (*a != *b) return (int)*a - (int)*b;
        a++; b++;
    }
    return 0;
}

void *memset(void *destination, int value, size_t count)
{
	volatile uint8_t *out = destination;
	while (count--)
		*out++ = (uint8_t)value;
	return destination;
}

void *memcpy(void *destination, const void *source, size_t count)
{
	volatile uint8_t *out = destination;
	const volatile uint8_t *in = source;
	while (count--)
		*out++ = *in++;
	return destination;
}

void __aeabi_memclr(void *destination, size_t count)
{
	(void)memset(destination, 0, count);
}

void __aeabi_memclr4(void *destination, size_t count)
{
	__aeabi_memclr(destination, count);
}

void __aeabi_memcpy(void *destination, const void *source, size_t count)
{
	(void)memcpy(destination, source, count);
}

void __aeabi_memcpy4(void *destination, const void *source, size_t count)
{
	__aeabi_memcpy(destination, source, count);
}
