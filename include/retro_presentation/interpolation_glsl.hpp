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
// kInterpolationScene      2 the motion                                      -> RGBA8, one texel: red for a cut, green for a wipe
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
    "float error_at(ivec2 p,ivec2 delta,out vec3 sums){\n"
    " float error=0.0;sums=vec3(0.0);\n"
    " for(int y=-3;y<=3;y+=3)for(int x=-3;x<=3;x+=3){\n"
    "  ivec2 q=p+ivec2(x,y)-delta/2;\n"
    "  vec3 a=texelFetch(before,bounded(q),0).rgb,b=texelFetch(after,bounded(q+delta),0).rgb;\n"
    "  sums+=vec3(dot(a,a),dot(a,b),dot(b,b));vec3 differs=abs(a-b);\n"
    "  error+=luma(differs)+0.25*max(max(differs.r,differs.g),differs.b);\n"
    " }\n"
    " return error/9.0;\n"
    "}\n"
    // Measure integer displacements, including odd ones. A coarse search alone can jump over the
    // entire correct match on repeating fine detail. Also check the short camera pans directly.
    "void consider(ivec2 p,ivec2 delta,inout ivec2 best,inout float least){\n"
    " vec3 unused;float score=error_at(p,delta,unused)+0.00065*float(abs(delta.x)+abs(delta.y));\n"
    " if(score<least){best=delta;least=score;}\n"
    "}\n"
    "void main(){\n"
    " dims=textureSize(after,0);ivec2 p=bounded(ivec2(gl_FragCoord.xy)*8+4),best=ivec2(0);\n"
    " vec3 sums;float still=error_at(p,best,sums),least=still;\n"
    " if(still>0.009){\n"
    "  for(int y=-16;y<=16;y+=8)for(int x=-16;x<=16;x+=8)consider(p,ivec2(x,y),best,least);\n"
    "  for(int i=-7;i<=7;i++)if(i!=0){\n"
    "   consider(p,ivec2(i,0),best,least);\n"
    "   consider(p,ivec2(0,i),best,least);\n"
    "  }\n"
    "  for(int stride=4;stride>=1;stride/=2){\n"
    "   ivec2 center=best;\n"
    "   for(int y=-1;y<=1;y++)for(int x=-1;x<=1;x++)if(x!=0||y!=0)\n"
    "    consider(p,clamp(center+ivec2(x,y)*stride,ivec2(-20),ivec2(20)),best,least);\n"
    "  }\n"
    " }\n"
    // In a fade the nine RGB samples at rest agree up to one gain. Fit the darker patch to the brighter
    // one and allow an RMS error of one 8-bit level. A darkening glyph can otherwise match a different
    // stroke better than itself. Mark fades in the sign of z, preserving both scores for cut detection.
    " float light=max(sums.x,sums.z),dark=min(sums.x,sums.z);\n"
    " bool fade=still>0.015 && dark>=0.25*light && dark-sums.y*sums.y/max(light,1e-6)<=27.0/(255.0*255.0);\n"
    " color=fade?vec4(0.0,0.0,-still,least):vec4(0.5*vec2(best),still,least);\n"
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
    // A curtain moving over a stationary menu can reveal or hide many letters at once.
    // Decide once for the entire strip. Individual tiles have no way of knowing whether
    // their stroke moved or disappeared. Exclude scattered motion and ordinary small sprites.
    " bool wipe=false;\n"
    " if(changed<=10){\n"
    "  const ivec2 grid=ivec2(32,24);ivec2 lo=grid,hi=ivec2(-1);int activeTiles=0;\n"
    "  for(int y=0;y<grid.y;y++)for(int x=0;x<grid.x;x++){\n"
    "   ivec2 p=ivec2(x,y);vec4 m=texelFetch(motion,(2*p+1)*dims/(2*grid),0);\n"
    "   if(abs(m.z)>0.04){lo=min(lo,p);hi=max(hi,p);activeTiles++;}\n"
    "  }\n"
    "  vec2 span=vec2(hi-lo+1)/vec2(grid);float longer=max(span.x,span.y),shorter=min(span.x,span.y);\n"
    "  wipe=activeTiles>=5 && longer>=0.25 && shorter<=0.16 && longer>=3.0*shorter;\n"
    " }\n"
    " color=vec4(changed>=36 && unmatched>=25?1.0:0.0,wipe?1.0:0.0,0.0,1.0);\n"
    "}\n";

// Both pictures moved to the same moment and mixed, as far as the motion can be trusted at that pixel. Where it
// cannot, and all over at a change of scene, the nearer of the two.
inline constexpr char kInterpolationSynthesize[] = RETRO_INTERPOLATION_HEAD
    "layout(set=0,binding=0) uniform sampler2D before;\n"
    "layout(set=0,binding=1) uniform sampler2D after;\n"
    "layout(set=0,binding=2) uniform sampler2D motion;\n"
    "layout(set=0,binding=3) uniform sampler2D scene;\n"
    // A pair of identical pixels may lie on opposite sides of a moving outline. Falling back to
    // the unwarped pixel there punches holes in the object. Choose a displacement over a small
    // patch and keep that displacement even where the two colors happen to agree. Evaluate
    // neighboring tiles separately so background and foreground motions do not average together.
    "float difference(vec2 p,vec2 stepUV){\n"
    " vec3 delta=abs(textureLod(before,p-c.time*stepUV,0.0).rgb-textureLod(after,p+(1.0-c.time)*stepUV,0.0).rgb);\n"
    " return max(delta.r,max(delta.g,delta.b));\n"
    "}\n"
    "float patchError(vec2 p,vec2 d,vec2 scale){\n"
    " vec2 x=vec2(scale.x*2.0,0.0),y=vec2(0.0,scale.y*2.0);\n"
    " return 0.2*(difference(p,d)+difference(p-x,d)+difference(p+x,d)+difference(p-y,d)+difference(p+y,d));\n"
    "}\n"
    "void main(){\n"
    " ivec2 p=ivec2(gl_FragCoord.xy);vec4 a=texelFetch(before,p,0),b=texelFetch(after,p,0),nearest=c.time>0.5?b:a;\n"
    " vec2 transition=texelFetch(scene,ivec2(0),0).rg;\n"
    " if(transition.r>0.5){color=nearest;return;}\n"
    " if(transition.g>0.5){color=mix(a,b,c.time);return;}\n"
    " vec2 scale=1.0/vec2(c.size),uv=(vec2(p)+0.5)*scale;\n"
    " vec2 tile=(vec2(p)+0.5)/(8.0*float(c.by))-0.5;\n"
    " ivec2 last=textureSize(motion,0)-1;\n"
    " vec4 local=texelFetch(motion,clamp(ivec2(floor(tile+0.5)),ivec2(0),last),0);\n"
    " if(local.z<0.0){color=mix(a,b,c.time);return;}\n"
    " vec2 way=vec2(0.0);float least=patchError(uv,way,scale)+0.012;\n"
    " for(int y=0;y<2;y++)for(int x=0;x<2;x++){\n"
    "  ivec2 at=clamp(ivec2(floor(tile))+ivec2(x,y),ivec2(0),last);\n"
    "  vec4 m=texelFetch(motion,at,0);\n"
    "  vec2 d=2.0*float(c.by)*m.xy*scale;\n"
    "  if(m.z<=m.w || all(equal(d,way)))continue;\n"
    "  vec2 dist=vec2(at)-tile;\n"
    // Two patches of background can match perfectly across a small fast object, cutting a
    // hole right through it. Check that the displacement also transports the source pixels
    // at this location. Prefer holding a detail to matching the background through it.
    "  float forward=difference(uv+c.time*d,d),backward=difference(uv-(1.0-c.time)*d,d);\n"
    "  float lost=mix(forward,backward,c.time);\n"
    "  float score=patchError(uv,d,scale)+0.35*m.w+0.018*dot(dist,dist)+0.25*lost;\n"
    "  if(lost<0.35 && score<least){way=d;least=score;}\n"
    " }\n"
    " if(all(equal(way,vec2(0.0))) && least>0.04){color=nearest;return;}\n"
    " vec4 from=textureLod(before,uv-c.time*way,0.0),to=textureLod(after,uv+(1.0-c.time)*way,0.0);\n"
    " vec4 warped=c.time>0.5?to:from;\n"
    " color=mix(mix(from,to,c.time),warped,smoothstep(0.04,0.13,least));\n"
    "}\n";
#undef RETRO_INTERPOLATION_HEAD

}  // namespace retro::presentation
