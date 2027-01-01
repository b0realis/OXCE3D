#pragma once

#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_endian.h>

// Legacy asset readers expect zero for a missing or incomplete value.
template<typename T>
inline T readLittleEndian(SDL_IOStream *src)
{
	T value = 0;
	if (SDL_ReadIO(src, &value, sizeof(value)) != sizeof(value)) return 0;
	if constexpr (sizeof(T) == 4) return SDL_Swap32LE(value);
	if constexpr (sizeof(T) == 2) return SDL_Swap16LE(value);
	return value;
}
