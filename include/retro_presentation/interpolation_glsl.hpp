/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Matthew Stanley */
#pragma once

namespace retro::presentation {

// Pictures between two finished ones, out of these two alone: no depth, no motion of the source, no word about what is a HUD.
// The method and its numbers are those of the GameCube engine (gc-wii-core, native/gx/scanout_interpolation.inc, the same
// author and license), as fragment shaders for Vulkan GLSL 450, each drawn over a whole target. Motion is measured in reduced
// pictures (interpolation_reduction) and scaled back up. A uniform change in brightness is handled as a fade.
//
// kInterpolationReduce     binding 0 a finished picture                      -> RGBA8, size / by, rounded up
// kInterpolationMotion     0 and 1 the reduced pictures, before and after    -> RGBA16F, a texel for each tile of 8 by 8
// kInterpolationScene      2 the motion                                      -> RGBA8, one texel: red if the scene has changed
// kInterpolationSynthesize 0 and 1 the finished pictures, 2 motion, 3 scene  -> as the finished pictures
// All bindings are combined image samplers of set 0, linear and clamped to the edge.
struct InterpolationConstants { // push constants of the fragment stage
    int width, height; // of the finished pictures
    int by;            // interpolation_reduction(height)
    float time;        // InterpolatedFrame::time
};
#define RETRO_INTERPOLATION_HEAD \
    "#version 450\n" \
    "layout(push_constant) uniform Constants {ivec2 size;int by;float time;} c;\n" \
    "layout(location=0) out vec4 color;\n"

inline constexpr char kInterpolationReduce[] = RETRO_INTERPOLATION_HEAD
    "layout(set=0,binding=0) uniform sampler2D picture;\n"
    "void main(){\n"
    " ivec2 at=ivec2(gl_FragCoord.xy)*c.by;vec3 sum=vec3(0.0);\n"
    " for(int y=0;y<c.by;y++)for(int x=0;x<c.by;x++)sum+=texelFetch(picture,min(at+ivec2(x,y),c.size-1),0).rgb;\n"
    " color=vec4(sum/float(c.by*c.by),1.0);\n"
    "}\n";

// Half of the way from the one picture to the other in xy, the difference without motion in abs(z), and the best score in w.
// Of two equally good ones the smaller counts, so what stands still, as a HUD does, stays sharp.
inline constexpr char kInterpolationMotion[] = RETRO_INTERPOLATION_HEAD
    "layout(set=0,binding=0) uniform sampler2D before;\n"
    "layout(set=0,binding=1) uniform sampler2D after;\n"
    "ivec2 dims;\n"
    "ivec2 bounded(ivec2 p){return clamp(p,ivec2(0),dims-1);}\n"
    "float luma(vec3 rgb){return dot(rgb,vec3(0.2126,0.7152,0.0722));}\n"
    "float error_at(ivec2 p,ivec2 h,out vec3 sums){\n"
    " float error=0.0;sums=vec3(0.0);\n"
    " for(int y=-3;y<=3;y+=3)for(int x=-3;x<=3;x+=3){\n"
    "  ivec2 q=p+ivec2(x,y);\n"
    "  vec3 a=texelFetch(before,bounded(q-h),0).rgb,b=texelFetch(after,bounded(q+h),0).rgb;\n"
    "  sums+=vec3(dot(a,a),dot(a,b),dot(b,b));vec3 differs=abs(a-b);\n"
    "  error+=luma(differs)+0.25*max(max(differs.r,differs.g),differs.b);\n"
    " }\n"
    " return error/9.0;\n"
    "}\n"
    "float error_at(ivec2 p,ivec2 h){vec3 unused;return error_at(p,h,unused);}\n"
    "float cost(ivec2 h){return 0.0025*float(abs(h.x)+abs(h.y));}\n"
    "void main(){\n"
    " dims=textureSize(after,0);ivec2 p=bounded(ivec2(gl_FragCoord.xy)*8+4),best=ivec2(0);\n"
    " vec3 sums;float still=error_at(p,best,sums),least=still;\n"
    " if(still>0.015){\n"
    "  for(int y=-8;y<=8;y+=4)for(int x=-8;x<=8;x+=4){\n"
    "   ivec2 h=ivec2(x,y);float score=error_at(p,h)+cost(h);\n"
    "   if(score<least){best=h;least=score;}\n"
    "  }\n"
    "  for(int stride=2;stride>=1;stride/=2){\n"
    "   ivec2 center=best;\n"
    "   for(int y=-1;y<=1;y++)for(int x=-1;x<=1;x++){\n"
    "    ivec2 h=clamp(center+ivec2(x,y)*stride,ivec2(-10),ivec2(10));float score=error_at(p,h)+cost(h);\n"
    "    if(score<least){best=h;least=score;}\n"
    "   }\n"
    "  }\n"
    " }\n"
    // In a fade the nine RGB samples at rest agree up to one gain. Fit the darker patch to the brighter
    // one and allow an RMS error of one 8-bit level. A darkening glyph can otherwise match a different
    // stroke better than itself. Mark fades in the sign of z, preserving both scores for cut detection.
    " float light=max(sums.x,sums.z),dark=min(sums.x,sums.z);\n"
    " bool fade=still>0.015 && dark>=0.25*light && dark-sums.y*sums.y/max(light,1e-6)<=27.0/(255.0*255.0);\n"
    " color=fade?vec4(0.0,0.0,-still,least):vec4(vec2(best),still,least);\n"
    "}\n";

// Another scene: of 64 places most have changed, and too many are nowhere to be found in the other picture.
inline constexpr char kInterpolationScene[] = RETRO_INTERPOLATION_HEAD
    "layout(set=0,binding=2) uniform sampler2D motion;\n"
    "void main(){\n"
    " ivec2 dims=textureSize(motion,0);int changed=0,unmatched=0;\n"
    " for(int y=0;y<8;y++)for(int x=0;x<8;x++){\n"
    "  vec4 m=texelFetch(motion,(ivec2(x,y)*2+1)*dims/16,0);\n"
    "  if(abs(m.z)>0.14)changed++;if(m.w>0.10)unmatched++;\n"
    " }\n"
    " color=vec4(changed>=36 && unmatched>=25?1.0:0.0,0.0,0.0,1.0);\n"
    "}\n";

// Both pictures moved to the same moment and mixed, as far as the motion can be trusted at that pixel. Where it
// cannot, and all over at a change of scene, the nearer of the two.
inline constexpr char kInterpolationSynthesize[] = RETRO_INTERPOLATION_HEAD
    "layout(set=0,binding=0) uniform sampler2D before;\n"
    "layout(set=0,binding=1) uniform sampler2D after;\n"
    "layout(set=0,binding=2) uniform sampler2D motion;\n"
    "layout(set=0,binding=3) uniform sampler2D scene;\n"
    "float luma(vec3 rgb){return dot(rgb,vec3(0.2126,0.7152,0.0722));}\n"
    "void main(){\n"
    " ivec2 p=ivec2(gl_FragCoord.xy);vec4 a=texelFetch(before,p,0),b=texelFetch(after,p,0),nearest=c.time>0.5?b:a;\n"
    " if(texelFetch(scene,ivec2(0),0).r>0.5){color=nearest;return;}\n"
    " vec2 center=vec2(p)+0.5,scale=1.0/vec2(c.size);\n"
    " vec4 m=textureLod(motion,center/(8.0*float(c.by)*vec2(textureSize(motion,0))),0.0);vec2 way=2.0*float(c.by)*m.xy;\n"
    " if(m.z<0.0){color=mix(a,b,c.time);return;}\n"
    " vec4 from=textureLod(before,(center-c.time*way)*scale,0.0),to=textureLod(after,(center+(1.0-c.time)*way)*scale,0.0);\n"
    " vec3 differs=abs(a.rgb-b.rgb);float still=max(max(differs.r,differs.g),differs.b),mismatch=luma(abs(from.rgb-to.rgb));\n"
    " float trust=smoothstep(0.018,0.055,still)*(1.0-smoothstep(0.05,0.13,m.w))*(1.0-smoothstep(0.055,0.20,mismatch));\n"
    " color=mix(nearest,mix(from,to,c.time),trust);\n"
    "}\n";
#undef RETRO_INTERPOLATION_HEAD

}  // namespace retro::presentation
