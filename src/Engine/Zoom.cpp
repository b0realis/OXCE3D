/*
 * Copyright 2010-2016 OpenXcom Developers.
 *
 * This file is part of OpenXcom.
 *
 * OpenXcom is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * OpenXcom is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with OpenXcom.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "Zoom.h"
#include <cstring>
#include <vector>
#include "Logger.h"
#include "Options.h"
#include "Screen.h"
#include "Scalers/scalebit.h"
#include "Scalers/hqx.h"
#include "Scalers/xbrz.h"

namespace OpenXcom
{

void Zoom::flipWithZoom(SDL_Surface *src, SDL_Surface *dst, int x, int y, int width, int height)
{
	if (width == src->w && height == src->h)
	{
		SDL_Rect rect = {x, y, width, height};
		SDL_BlitSurface(src, nullptr, dst, &rect);
		return;
	}

	// The scaler only uses these raw layout fields. Write straight into
	// the letterboxed region without allocating and copying a temporary frame.
	SDL_Surface region{};
	region.w = width;
	region.h = height;
	region.pitch = dst->pitch;
	region.format = dst->format;
	region.pixels = static_cast<Uint8 *>(dst->pixels) + y * dst->pitch + x * SDL_BYTESPERPIXEL(dst->format);
	_zoomSurfaceY(src, &region, 0, 0);
}

// Exact 2x and 4x palette scaling for the unfiltered software output. Expand
// one row, then copy it vertically. Byte access works with unaligned surfaces
// and skips both surfaces' row padding.
template<int Scale>
static int zoomPaletteRows(const SDL_Surface *src, SDL_Surface *dst)
{
	for (int y = 0; y < src->h; ++y)
	{
		const Uint8 *from = static_cast<const Uint8 *>(src->pixels) + y * src->pitch;
		Uint8 *to = static_cast<Uint8 *>(dst->pixels) + (y * Scale) * dst->pitch;
		for (int x = 0; x < src->w; ++x)
		{
			for (int i = 0; i < Scale; ++i) to[x * Scale + i] = from[x];
		}
		for (int i = 1; i < Scale; ++i) std::memcpy(to + i * dst->pitch, to, dst->w);
	}
	return 0;
}


/**
 * Internal 8-bit Zoomer without smoothing.
 * Source code originally from SDL_gfx (LGPL) with permission by author.
 *
 * Zooms 8bit palette/Y 'src' surface to 'dst' surface.
 * Assumes src and dst surfaces are of 8-bit depth.
 * Assumes dst surface was allocated with the correct dimensions.
 *
 * @param src The surface to zoom (input).
 * @param dst The zoomed surface (output).
 * @param flipx Flag indicating if the image should be horizontally flipped.
 * @param flipy Flag indicating if the image should be vertically flipped.
 * @return 0 for success or -1 for error.
 */
int Zoom::_zoomSurfaceY(SDL_Surface * src, SDL_Surface * dst, int flipx, int flipy)
{
	static bool proclaimed = false;

	if (Screen::use32bitScaler())
	{
		if (Options::useXBRZFilter)
		{
			// check the resolution to see which scale we need
			for (size_t factor = 2; factor <= 6; factor++)
			{
				if (dst->w == src->w * (int)factor && dst->h == src->h * (int)factor)
				{
					// xBRZ expects tightly packed rows. The game canvas aligns to 16 bytes.
					const auto *input = static_cast<const Uint32 *>(src->pixels);
					if (src->pitch != src->w * 4)
					{
						static std::vector<Uint32> packed;
						packed.resize(size_t(src->w) * src->h);
						for (int y = 0; y < src->h; ++y)
							std::memcpy(packed.data() + y * src->w, input + y * (src->pitch / 4), src->w * 4);
						input = packed.data();
					}
					xbrz::scale(factor, input, static_cast<Uint32 *>(dst->pixels), src->w, src->h, xbrz::RGB);
					return 0;
				}
			}
		}

		if (Options::useHQXFilter)
		{
			static bool initDone = false;

			if (!initDone)
			{
				hqxInit();
				initDone = true;
			}

			// HQX_API void HQX_CALLCONV hq2x_32_rb( uint32_t * src, uint32_t src_rowBytes, uint32_t * dest, uint32_t dest_rowBytes, int width, int height );

			if (dst->w == src->w * 2 && dst->h == src->h * 2)
			{
				hq2x_32_rb((uint32_t*)src->pixels, src->pitch, (uint32_t*)dst->pixels, dst->pitch, src->w, src->h);
				return 0;
			}

			if (dst->w == src->w * 3 && dst->h == src->h * 3)
			{
				hq3x_32_rb((uint32_t*)src->pixels, src->pitch, (uint32_t*)dst->pixels, dst->pitch, src->w, src->h);
				return 0;
			}

			if (dst->w == src->w * 4 && dst->h == src->h * 4)
			{
				hq4x_32_rb((uint32_t*)src->pixels, src->pitch, (uint32_t*)dst->pixels, dst->pitch, src->w, src->h);
				return 0;
			}
		}
	}

	if (Options::useScaleFilter)
	{
		// check the resolution to see which of scale2x, scale3x, etc. we need
		for (size_t factor = 2; factor <= 4; factor++)
		{
			if (dst->w == src->w * (int)factor && dst->h == src->h * (int)factor && !scale_precondition(factor, SDL_BYTESPERPIXEL(src->format), src->w, src->h))
			{
				scale(factor, dst->pixels, dst->pitch, src->pixels, src->pitch, SDL_BYTESPERPIXEL(src->format), src->w, src->h);
				return 0;
			}
		}
	}

	if (!proclaimed)
	{
		Log(LOG_INFO) << "Using software scaling routine. For best results, try an OpenGL filter.";
		proclaimed = true;
	}

	if (!flipx && !flipy && SDL_BYTESPERPIXEL(src->format) == 1 && SDL_BYTESPERPIXEL(dst->format) == 1)
	{
		if (dst->w == src->w * 2 && dst->h == src->h * 2) return zoomPaletteRows<2>(src, dst);
		if (dst->w == src->w * 4 && dst->h == src->h * 4) return zoomPaletteRows<4>(src, dst);
	}

	// Match the original top-left nearest sampling at non-integer scales.
	// Reuse the column lookup and duplicate expanded rows for vertical zoom.
	static std::vector<int> columns;
	columns.resize(dst->w);
	for (int x = 0; x < dst->w; ++x)
	{
		const int column = int(Sint64(x) * src->w / dst->w);
		columns[x] = flipx ? src->w - 1 - column : column;
	}
	int last = -1;
	for (int y = 0; y < dst->h; ++y)
	{
		const int row = int(Sint64(y) * src->h / dst->h);
		auto *out = static_cast<Uint8 *>(dst->pixels) + y * dst->pitch;
		if (row == last)
		{
			std::memcpy(out, out - dst->pitch, dst->w);
			continue;
		}
		last = row;
		const auto *in = static_cast<const Uint8 *>(src->pixels) + (flipy ? src->h - 1 - row : row) * src->pitch;
		for (int x = 0; x < dst->w; ++x) out[x] = in[columns[x]];
	}
	return 0;
}

}
