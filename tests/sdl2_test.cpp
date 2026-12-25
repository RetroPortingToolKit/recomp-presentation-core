/* SPDX-License-Identifier: MIT */
#define SDL_MAIN_HANDLED
#include <retro_presentation/sdl2.h>
#include <retro_presentation/capture.h>
#include <retro_presentation/layout.hpp>
#include <cstdio>
#include <cstdlib>
#include <vector>
#define CHECK(x) do {if(!(x)){std::fprintf(stderr,"%d: %s: %s\n",__LINE__,#x,SDL_GetError());std::exit(1);}}while(0)
static std::vector<unsigned char> pixels(SDL_Renderer *r) {
    std::vector<unsigned char> out(73*51*4);
    CHECK(SDL_RenderReadPixels(r,nullptr,SDL_PIXELFORMAT_RGBA32,out.data(),73*4)==0);return out;
}
static void clear(SDL_Renderer *r) {
    CHECK(SDL_SetRenderDrawColor(r,7,11,20,255)==0);CHECK(SDL_RenderClear(r)==0);
}
static unsigned even_scaling(SDL_Renderer *r) {
    // Even scaling: one bright source pixel must light the same total amount
    // wherever it stands, and whole ratios must stay plain copies.
    unsigned positions=0;
    for(const SDL_Rect destination:{SDL_Rect{3,4,60,45},SDL_Rect{0,0,63,33},SDL_Rect{5,2,31,23},SDL_Rect{2,3,13,11}}) {
        const int sw=20,sh=15;
        auto *p=rp_sdl2_create(r,SDL_PIXELFORMAT_ARGB8888,sw,sh,0);CHECK(p);
        const double wanted=255.0*destination.w*destination.h/(sw*sh);
        const bool whole=destination.w%sw==0 && destination.h%sh==0;
        double nearest_low=1e9,nearest_high=0;
        for(int y=1;y<sh-1;++y)for(int x=1;x<sw-1;++x) {
            std::vector<uint32_t> source(sw*sh,0xff000000u);source[size_t(y)*sw+x]=0xffffffffu;
            CHECK(rp_sdl2_upload(p,source.data(),sw*4));
            const auto light=[&] {
                double sum=0;const auto out=pixels(r);
                for(int dy=0;dy<destination.h;++dy)for(int dx=0;dx<destination.w;++dx)
                    sum+=out[(size_t(destination.y+dy)*73+destination.x+dx)*4];
                return sum;
            };
            clear(r);CHECK(SDL_RenderCopy(r,rp_sdl2_texture(p),nullptr,&destination)==0);
            const double plain=light();const auto copied=pixels(r);
            nearest_low=SDL_min(nearest_low,plain);nearest_high=SDL_max(nearest_high,plain);
            clear(r);CHECK(rp_sdl2_copy_even(p,rp_sdl2_texture(p),nullptr,&destination));
            CHECK(SDL_fabs(light()-wanted)<=wanted*0.03+4);
            if(whole)CHECK(pixels(r)==copied);
            CHECK(SDL_GetRenderTarget(r)==nullptr);++positions;
        }
        if(!whole)CHECK(nearest_high>nearest_low*1.4);
        // A flat picture stays flat; each 8-bit blend may round down by one.
        std::vector<uint32_t> flat(sw*sh,0xff4a90d9u);CHECK(rp_sdl2_upload(p,flat.data(),sw*4));
        clear(r);CHECK(rp_sdl2_copy_even(p,rp_sdl2_texture(p),nullptr,&destination));
        const auto out=pixels(r);
        for(int dy=0;dy<destination.h;++dy)for(int dx=0;dx<destination.w;++dx) {
            const auto *at=&out[(size_t(destination.y+dy)*73+destination.x+dx)*4];
            CHECK(SDL_abs(at[0]-0x4a)<=4 && SDL_abs(at[1]-0x90)<=4 && SDL_abs(at[2]-0xd9)<=4);
        }
        rp_sdl2_destroy(p);
    }
    return positions;
}
int main() {
    auto *surface=SDL_CreateRGBSurfaceWithFormat(0,73,51,32,SDL_PIXELFORMAT_RGBA32);CHECK(surface);
    auto *r=SDL_CreateSoftwareRenderer(surface);CHECK(r);
    const int w=11,h=7;
    std::vector<unsigned char> rgb(w*h*3);
    for(size_t i=0;i<rgb.size();++i)rgb[i]=static_cast<unsigned char>(i*73+(i>>4)*19);
    unsigned copies=0;
    for(Uint32 format:{SDL_PIXELFORMAT_RGB24,SDL_PIXELFORMAT_ARGB8888,SDL_PIXELFORMAT_ABGR8888}) {
      std::vector<unsigned char> packed(w*h*4);
      CHECK(SDL_ConvertPixels(w,h,SDL_PIXELFORMAT_RGB24,rgb.data(),w*3,format,packed.data(),w*(format==SDL_PIXELFORMAT_RGB24?3:4))==0);
      for(int linear:{0,1}) {
        auto *p=rp_sdl2_create(r,format,w,h,linear);CHECK(p);
        CHECK(rp_sdl2_upload(p,packed.data(),w*(format==SDL_PIXELFORMAT_RGB24?3:4)));
        auto *reference=SDL_CreateTexture(r,format,SDL_TEXTUREACCESS_STREAMING,w,h);CHECK(reference);
        CHECK(SDL_SetTextureBlendMode(reference,SDL_BLENDMODE_NONE)==0);
        CHECK(SDL_SetTextureScaleMode(reference,linear?SDL_ScaleModeLinear:SDL_ScaleModeNearest)==0);
        CHECK(SDL_UpdateTexture(reference,nullptr,packed.data(),w*(format==SDL_PIXELFORMAT_RGB24?3:4))==0);
        SDL_Rect crop{2,1,7,5}, destination{3,4,61,39};
        for(int cropped:{0,1}) for(int sharp:{0,3}) {
          clear(r);
          if(sharp) {
            auto *intermediate=SDL_CreateTexture(r,SDL_PIXELFORMAT_RGBA8888,SDL_TEXTUREACCESS_TARGET,w*sharp,h*sharp);CHECK(intermediate);
            CHECK(SDL_SetTextureBlendMode(intermediate,SDL_BLENDMODE_NONE)==0);
            CHECK(SDL_SetTextureScaleMode(intermediate,SDL_ScaleModeLinear)==0);
            CHECK(SDL_SetRenderTarget(r,intermediate)==0);
            CHECK(SDL_RenderCopy(r,reference,cropped?&crop:nullptr,nullptr)==0);
            CHECK(SDL_SetRenderTarget(r,nullptr)==0);
            CHECK(SDL_RenderCopy(r,intermediate,nullptr,&destination)==0);
            SDL_DestroyTexture(intermediate);
          } else CHECK(SDL_RenderCopy(r,reference,cropped?&crop:nullptr,&destination)==0);
          auto expected=pixels(r); clear(r);
          CHECK(rp_sdl2_copy(p,rp_sdl2_texture(p),cropped?&crop:nullptr,&destination,w,h,sharp));
          CHECK(pixels(r)==expected);++copies;
        }
        auto *held=rp_sdl2_texture(p);int uw=0,uh=0;
        CHECK(rp_sdl2_prepare_source(p,w,h,1,&uw,&uh));CHECK(uw==w&&uh==h&&rp_sdl2_texture(p)==held);
        CHECK(rp_sdl2_prepare_source(p,w,h,1,&uw,&uh));CHECK(rp_sdl2_texture(p)==held);
        CHECK(!rp_sdl2_resize(p,0,h));CHECK(rp_sdl2_texture(p)==held);
        CHECK(!rp_sdl2_prepare_source(p,0,h,1,&uw,&uh));CHECK(rp_sdl2_texture(p)==held);
        rp_sdl2_set_linear(p,!linear);CHECK(rp_sdl2_resize(p,13,9));
        SDL_ScaleMode mode;CHECK(SDL_GetTextureScaleMode(rp_sdl2_texture(p),&mode)==0);
        CHECK(mode==(!linear?SDL_ScaleModeLinear:SDL_ScaleModeNearest));
        rp_sdl2_reset_sharp(p);rp_sdl2_destroy(p);SDL_DestroyTexture(reference);
      }
    }
    unsigned positions=even_scaling(r),gpu_positions=0;
    // The GPU path draws differently; check it wherever a hidden window can.
    if(SDL_Init(SDL_INIT_VIDEO)==0) {
        auto *window=SDL_CreateWindow("even",0,0,73,51,SDL_WINDOW_HIDDEN);
        auto *gpu=window?SDL_CreateRenderer(window,-1,SDL_RENDERER_ACCELERATED):nullptr;
        if(gpu)gpu_positions=even_scaling(gpu);
        if(gpu)SDL_DestroyRenderer(gpu);
        if(window)SDL_DestroyWindow(window);
        SDL_Quit();
    }
    // SMS/GG capture crop/stride, bars, alpha and fractional downscale.
    const uint32_t source[]={1,2,3,999,4,5,6,999};uint32_t captured[12];
    rp_capture_argb(source,3,2,4,captured,4,3);
    const uint32_t expected[]={0xff000001,0xff000001,0xff000002,0xff000003,
                              0xff000004,0xff000004,0xff000005,0xff000006,
                              0xff000000,0xff000000,0xff000000,0xff000000};
    for(unsigned i=0;i<12;i++)CHECK(captured[i]==expected[i]);
    for(int linear:{0,1}) {
        CHECK(SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY,linear?"linear":"nearest"));
        auto *p=rp_sdl2_create(r,SDL_PIXELFORMAT_ARGB8888,w,h,-1);CHECK(p);
        SDL_ScaleMode mode;CHECK(SDL_GetTextureScaleMode(rp_sdl2_texture(p),&mode)==0);
        CHECK(mode==(linear?SDL_ScaleModeLinear:SDL_ScaleModeNearest));
        rp_sdl2_destroy(p);
    }
    SDL_DestroyRenderer(r);SDL_FreeSurface(surface);
    std::printf("SDL2: %u matched real pixel copies, formats, filtering, sharp/crop, reuse and lifetime; %u even-scaling positions (%u on the GPU); capture stride/alpha/bars pass\n",copies,positions,gpu_positions);
}
