/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Matthew Stanley */
#include "retro_presentation/sdl2.h"
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>

struct RpSdl2 {
    SDL_Renderer *renderer;
    SDL_Texture *texture, *sharp, *even;
    Uint32 format;
    int width, height, sharp_w, sharp_h, linear, sharp_target_failed;
    int even_w, even_h, even_failed_w, even_failed_h;
    unsigned source_w, source_h;
};
void rp_sdl2_reset_sharp(RpSdl2 *p) {
    if (!p) return;
    if (p->sharp) SDL_DestroyTexture(p->sharp);
    if (p->even) SDL_DestroyTexture(p->even);
    p->sharp = p->even = NULL;
    p->sharp_w = p->sharp_h = p->even_w = p->even_h = 0;
    p->even_failed_w = p->even_failed_h = 0;
}
static void scale_mode(SDL_Texture *t, int linear) {
#if SDL_VERSION_ATLEAST(2,0,12)
    if (linear >= 0) SDL_SetTextureScaleMode(t, linear ? SDL_ScaleModeLinear : SDL_ScaleModeNearest);
#else
    (void)t; (void)linear;
#endif
}
int rp_sdl2_resize(RpSdl2 *p, int w, int h) {
    SDL_Texture *replacement;
    if (!p || w <= 0 || h <= 0) return 0;
    if (p->texture && w == p->width && h == p->height) return 1;
    replacement = SDL_CreateTexture(p->renderer, p->format,
                                   SDL_TEXTUREACCESS_STREAMING, w, h);
    if (!replacement) return 0;
    SDL_SetTextureBlendMode(replacement, SDL_BLENDMODE_NONE);
    scale_mode(replacement, p->linear);
    if (p->texture) SDL_DestroyTexture(p->texture);
    rp_sdl2_reset_sharp(p);
    p->texture = replacement; p->width = w; p->height = h;
    p->source_w = p->source_h = 0;
    return 1;
}
RpSdl2 *rp_sdl2_create(SDL_Renderer *renderer, Uint32 format, int w, int h, int linear) {
    RpSdl2 *p;
    if (!renderer) return NULL;
    p = (RpSdl2 *)calloc(1, sizeof(*p));
    if (!p) return NULL;
    p->renderer = renderer; p->format = format; p->linear = linear;
    if (!rp_sdl2_resize(p, w, h)) { free(p); return NULL; }
    return p;
}
void rp_sdl2_destroy(RpSdl2 *p) {
    if (!p) return;
    rp_sdl2_reset_sharp(p);
    if (p->texture) SDL_DestroyTexture(p->texture);
    free(p);
}
SDL_Texture *rp_sdl2_texture(RpSdl2 *p) { return p ? p->texture : NULL; }
void rp_sdl2_set_linear(RpSdl2 *p, int linear) {
    if (!p) return;
    p->linear = linear; scale_mode(p->texture, linear);
}
int rp_sdl2_prepare_source(RpSdl2 *p, unsigned w, unsigned h, int halve,
                           int *upload_w, int *upload_h) {
    unsigned tw = w, th = h;
    SDL_RendererInfo info;
    if (!p || !w || !h || w > INT_MAX || h > INT_MAX) return 0;
    if (p->source_w != w || p->source_h != h) {
        SDL_zero(info); SDL_GetRendererInfo(p->renderer, &info);
        if (halve) {
            while ((info.max_texture_width > 0 && tw > (unsigned)info.max_texture_width) ||
                   (info.max_texture_height > 0 && th > (unsigned)info.max_texture_height)) {
                tw = tw > 1 ? tw / 2 : 1; th = th > 1 ? th / 2 : 1;
            }
        }
        while (!rp_sdl2_resize(p, (int)tw, (int)th)) {
            if (!halve || (tw == 1 && th == 1)) return 0;
            tw = tw > 1 ? tw / 2 : 1; th = th > 1 ? th / 2 : 1;
        }
        p->source_w = w; p->source_h = h;
    }
    if (upload_w) *upload_w = p->width;
    if (upload_h) *upload_h = p->height;
    return 1;
}
int rp_sdl2_upload(RpSdl2 *p, const void *pixels, int pitch) {
    return p && pixels && pitch > 0 && SDL_UpdateTexture(p->texture, NULL, pixels, pitch) == 0;
}
static int ensure_sharp(RpSdl2 *p, int w, int h) {
    SDL_RendererInfo info;
    if (p->sharp && p->sharp_w == w && p->sharp_h == h) return 1;
    SDL_zero(info);
    if (SDL_GetRendererInfo(p->renderer, &info) == 0 &&
        ((info.max_texture_width > 0 && w > info.max_texture_width) ||
         (info.max_texture_height > 0 && h > info.max_texture_height))) {
        if (!p->sharp_target_failed)
            fprintf(stderr, "recomp-presentation: sharp target %dx%d exceeds renderer limit %dx%d; using nearest fallback\n",
                    w,h,info.max_texture_width,info.max_texture_height);
        p->sharp_target_failed = 1;
        rp_sdl2_reset_sharp(p); return 0;
    }
    rp_sdl2_reset_sharp(p);
    p->sharp = SDL_CreateTexture(p->renderer, SDL_PIXELFORMAT_RGBA8888,
                                SDL_TEXTUREACCESS_TARGET, w, h);
    if (!p->sharp) {
        if (!p->sharp_target_failed)
            fprintf(stderr, "recomp-presentation: sharp target creation failed: %s; using nearest fallback\n",SDL_GetError());
        p->sharp_target_failed = 1; return 0;
    }
    p->sharp_target_failed = 0;
    p->sharp_w = w; p->sharp_h = h;
    SDL_SetTextureBlendMode(p->sharp, SDL_BLENDMODE_NONE);
    scale_mode(p->sharp, 1); return 1;
}
int rp_sdl2_copy(RpSdl2 *p, SDL_Texture *source, const SDL_Rect *crop,
                  const SDL_Rect *destination, int w, int h, int factor) {
    if (!p || !source) return 0;
    if (factor >= 2 && w > 0 && h > 0 && w <= INT_MAX/factor && h <= INT_MAX/factor &&
        ensure_sharp(p, w*factor, h*factor) &&
        SDL_SetRenderTarget(p->renderer, p->sharp) == 0) {
        int copied = SDL_RenderCopy(p->renderer, source, crop, NULL) == 0;
        int restored = SDL_SetRenderTarget(p->renderer, NULL) == 0;
        if (copied && restored && SDL_RenderCopy(p->renderer, p->sharp, NULL, destination) == 0)
            return 1;
    }
    if (factor >= 2) SDL_SetRenderTarget(p->renderer, NULL);
    return SDL_RenderCopy(p->renderer, source, crop, destination) == 0;
}
static int ensure_even(RpSdl2 *p, int w, int h) {
    if (p->even && p->even_w == w && p->even_h == h) return 1;
    if (p->even_failed_w == w && p->even_failed_h == h) return 0;
    if (p->even) SDL_DestroyTexture(p->even);
    p->even_w = p->even_h = 0;
    p->even = SDL_CreateTexture(p->renderer, SDL_PIXELFORMAT_ARGB8888,
                                SDL_TEXTUREACCESS_TARGET, w, h);
    if (!p->even) {
        fprintf(stderr, "recomp-presentation: even scaling target %dx%d failed: %s; using nearest fallback\n",
                w, h, SDL_GetError());
        p->even_failed_w = w; p->even_failed_h = h;
        return 0;
    }
    p->even_w = w; p->even_h = h;
    scale_mode(p->even, 0);
    return 1;
}
/* Scale one axis. A destination line inside one source line copies it; a line
 * across several source lines averages them by the share each one covers. */
static int even_axis(SDL_Renderer *r, SDL_Texture *t, SDL_Rect src, SDL_Rect dst, int vertical) {
    const int from = vertical ? src.h : src.w, to = vertical ? dst.h : dst.w;
    const int src0 = vertical ? src.y : src.x, dst0 = vertical ? dst.y : dst.x;
    int d, ok = SDL_SetTextureBlendMode(t, SDL_BLENDMODE_NONE) == 0 &&
        SDL_SetTextureAlphaMod(t, 255) == 0 && SDL_RenderCopy(r, t, &src, &dst) == 0;
    if (from == to || to % from == 0) return ok;
    ok = ok && SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND) == 0;
    for (d = 0; ok && d < to; ++d) {
        /* Exact shares in units of 1/to of a source line. */
        const Sint64 begin = (Sint64)d * from, end = begin + from;
        Sint64 line = begin / to, covered = 0;
        if ((line + 1) * to >= end) continue;
        for (; ok && line * to < end; ++line) {
            const Sint64 low = SDL_max(begin, line * to), high = SDL_min(end, (line + 1) * to);
            covered += high - low;
            if (vertical) { src.y = src0 + (int)line; src.h = 1; dst.y = dst0 + d; dst.h = 1; }
            else { src.x = src0 + (int)line; src.w = 1; dst.x = dst0 + d; dst.w = 1; }
            ok = SDL_SetTextureAlphaMod(t, (Uint8)(((high - low) * 255 + covered / 2) / covered)) == 0 &&
                SDL_RenderCopy(r, t, &src, &dst) == 0;
        }
    }
    return ok;
}
int rp_sdl2_copy_even(RpSdl2 *p, SDL_Texture *source, const SDL_Rect *crop,
                      const SDL_Rect *destination) {
    SDL_Rect src = {0, 0, 0, 0}, across;
    SDL_Texture *old;
    SDL_BlendMode blend;
    Uint8 alpha;
    int ok;
    if (!p || !source || !destination || destination->w <= 0 || destination->h <= 0) return 0;
    if (crop) src = *crop;
    else if (SDL_QueryTexture(source, NULL, NULL, &src.w, &src.h) != 0) return 0;
    if (src.w <= 0 || src.h <= 0) return 0;
    if ((destination->w % src.w == 0 && destination->h % src.h == 0) ||
        !ensure_even(p, destination->w, src.h) ||
        SDL_GetTextureBlendMode(source, &blend) != 0 ||
        SDL_GetTextureAlphaMod(source, &alpha) != 0)
        return SDL_RenderCopy(p->renderer, source, &src, destination) == 0;
    across.x = across.y = 0; across.w = destination->w; across.h = src.h;
    old = SDL_GetRenderTarget(p->renderer);
    ok = SDL_SetRenderTarget(p->renderer, p->even) == 0;
    ok = ok && even_axis(p->renderer, source, src, across, 0);
    ok = SDL_SetRenderTarget(p->renderer, old) == 0 && ok;
    SDL_SetTextureBlendMode(source, blend);
    SDL_SetTextureAlphaMod(source, alpha);
    ok = ok && even_axis(p->renderer, p->even, across, *destination, 1);
    return ok ? 1 : SDL_RenderCopy(p->renderer, source, &src, destination) == 0;
}
