// SPDX-License-Identifier: MIT
// The steps of frame_motion.h on a real device: run as GLSL 3.30 on known motion, and compiled as HLSL.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <unknwn.h>
#include <GL/gl.h>
#include "retro_presentation/frame_motion.h"
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>
#include <vector>
#define REQUIRE(x) do { if (!(x)) { std::printf("frame_motion_gpu_test.cpp:%d: %s\n", __LINE__, #x); return 1; } } while (0)

typedef char GLchar;
#define GL_FUNCTIONS(X) \
    X(GLuint, CreateShader, (GLenum)) X(void, ShaderSource, (GLuint, GLsizei, const GLchar *const *, const GLint *)) \
    X(void, CompileShader, (GLuint)) X(void, GetShaderiv, (GLuint, GLenum, GLint *)) \
    X(void, GetShaderInfoLog, (GLuint, GLsizei, GLsizei *, GLchar *)) X(GLuint, CreateProgram, ()) \
    X(void, AttachShader, (GLuint, GLuint)) X(void, LinkProgram, (GLuint)) X(void, GetProgramiv, (GLuint, GLenum, GLint *)) \
    X(void, UseProgram, (GLuint)) X(GLint, GetUniformLocation, (GLuint, const GLchar *)) X(void, Uniform1i, (GLint, GLint)) \
    X(void, Uniform4f, (GLint, GLfloat, GLfloat, GLfloat, GLfloat)) X(void, ActiveTexture, (GLenum)) \
    X(void, GenFramebuffers, (GLsizei, GLuint *)) X(void, BindFramebuffer, (GLenum, GLuint)) \
    X(void, FramebufferTexture2D, (GLenum, GLenum, GLenum, GLuint, GLint)) X(GLenum, CheckFramebufferStatus, (GLenum)) \
    X(void, GenVertexArrays, (GLsizei, GLuint *)) X(void, BindVertexArray, (GLuint))
#define DECLARE(result, name, arguments) static result(APIENTRY *gl##name) arguments;
GL_FUNCTIONS(DECLARE)
static bool OpenGL() {
    WNDCLASSW wc{};
    wc.style = CS_OWNDC; wc.lpfnWndProc = DefWindowProcW; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"FrameMotionHiddenTest";
    if (!RegisterClassW(&wc)) return false;
    HWND window = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, wc.lpszClassName, L"", WS_POPUP, 0, 0, 32, 32, nullptr, nullptr, wc.hInstance, nullptr);
    HDC dc = window ? GetDC(window) : nullptr;
    PIXELFORMATDESCRIPTOR pf{};
    pf.nSize = sizeof(pf); pf.nVersion = 1; pf.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER; pf.iPixelType = PFD_TYPE_RGBA; pf.cColorBits = 32;
    if (!dc || !SetPixelFormat(dc, ChoosePixelFormat(dc, &pf), &pf)) return false;
    HGLRC context = wglCreateContext(dc);
    if (!context || !wglMakeCurrent(dc, context)) return false;
#define LOAD(result, name, arguments) gl##name = reinterpret_cast<result(APIENTRY *) arguments>(reinterpret_cast<void *>(wglGetProcAddress("gl" #name))); if (!gl##name) return false;
    GL_FUNCTIONS(LOAD)
    return true;
}

static const char *const Steps[] = {RETRO_FRAME_MOTION_LEVELS, RETRO_FRAME_MOTION_SEARCH, RETRO_FRAME_MOTION_AGREE,
    RETRO_FRAME_MOTION_SMOOTH, RETRO_FRAME_MOTION_WARP, RETRO_FRAME_MOTION_FINISH};
enum { Levels, Search, Agree, Smooth, Warp, Finish, StepCount };

static GLuint Compile(GLenum type, const std::string &text) {
    GLuint shader = glCreateShader(type);
    const char *source = text.c_str();
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    GLint ok = 0;
    glGetShaderiv(shader, 0x8B81, &ok);
    if (!ok) { char log[4096] = ""; glGetShaderInfoLog(shader, sizeof log, nullptr, log); std::printf("%s\n", log); return 0; }
    return shader;
}
static GLuint Program(const char *step) {
    const GLuint program = glCreateProgram();
    const GLuint vertex = Compile(0x8B31, "#version 330\nvoid main() { vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2); gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0); }\n");
    const GLuint fragment = Compile(0x8B30, std::string("#version 330\nuniform vec4 fm_size, fm_time, fm_veil;\nuniform sampler2D input0, input1, input2;\nout vec4 color;\n"
        "#define FM_LOAD0(p) texelFetch(input0, p, 0)\n#define FM_LOAD1(p) texelFetch(input1, p, 0)\n#define FM_LOAD2(p) texelFetch(input2, p, 0)\n"
        "#define FM_LINEAR0(uv) textureLod(input0, uv, 0.0)\n#define FM_LINEAR1(uv) textureLod(input1, uv, 0.0)\n") +
        RETRO_FRAME_MOTION_COMMON + step + "void main() { color = fm_step(gl_FragCoord.xy); }\n");
    if (!vertex || !fragment) return 0;
    glAttachShader(program, vertex); glAttachShader(program, fragment); glLinkProgram(program);
    GLint ok = 0;
    glGetProgramiv(program, 0x8B82, &ok);
    return ok ? program : 0;
}

struct Image { int w = 0, h = 0; std::vector<std::uint8_t> data; };
static GLuint Texture(int w, int h, const void *data) {
    GLuint name = 0;
    glGenTextures(1, &name);
    glBindTexture(GL_TEXTURE_2D, name);
    for (GLenum p : {GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER}) glTexParameteri(GL_TEXTURE_2D, p, GL_LINEAR);
    for (GLenum p : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T}) glTexParameteri(GL_TEXTURE_2D, p, 0x812F);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, data);
    return name;
}
struct Device {
    GLuint programs[StepCount]{}, target = 0;
    retro_frame_motion_veil veil{};
    Device() { retro_frame_motion_veil_clear(&veil); }
    bool Open() {
        GLuint arrays = 0;
        glGenVertexArrays(1, &arrays); glBindVertexArray(arrays);
        glGenFramebuffers(1, &target);
        for (int i = 0; i < StepCount; ++i) if (!(programs[i] = Program(Steps[i]))) { std::printf("GLSL step %d failed\n", i); return false; }
        return true;
    }
    GLuint Run(int step, int w, int h, int sceneW, int sceneH, float phase, GLuint a, GLuint b = 0, GLuint c = 0) {
        const GLuint out = Texture(w, h, nullptr);
        glBindFramebuffer(0x8D40, target);
        glFramebufferTexture2D(0x8D40, 0x8CE0, GL_TEXTURE_2D, out, 0);
        if (glCheckFramebufferStatus(0x8D40) != 0x8CD5) return 0;
        glViewport(0, 0, w, h);
        glUseProgram(programs[step]);
        const GLuint inputs[] = {a, b, c};
        const char *names[] = {"input0", "input1", "input2"};
        for (int i = 0; i < 3; ++i) { glActiveTexture(0x84C0 + i); glBindTexture(GL_TEXTURE_2D, inputs[i]); glUniform1i(glGetUniformLocation(programs[step], names[i]), i); }
        glUniform4f(glGetUniformLocation(programs[step], "fm_size"), float(sceneW), float(sceneH), float(retro_frame_motion_tile(sceneH)), float(retro_frame_motion_tile_log2(sceneH)));
        glUniform4f(glGetUniformLocation(programs[step], "fm_time"), phase, veil.slack, 0, 0);
        glUniform4f(glGetUniformLocation(programs[step], "fm_veil"), veil.color[0], veil.color[1], veil.color[2], veil.left);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        return out;
    }
    Image Read(GLuint texture, int w, int h) {
        Image image; image.w = w; image.h = h; image.data.resize(size_t(w) * h * 4);
        glActiveTexture(0x84C0);
        glBindTexture(GL_TEXTURE_2D, texture);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, image.data.data());
        return image;
    }
    // The whole chain, for one moment.
    Image Between(const Image &before, const Image &now, const Image &finished, float phase, Image *levels = nullptr) {
        const int w = now.w, h = now.h, t = retro_frame_motion_tile(h), gw = retro_frame_motion_grid(w, t), gh = retro_frame_motion_grid(h, t), lh = retro_frame_motion_levels_height(h);
        const GLuint a = Run(Levels, w, lh, w, h, 0, Texture(w, h, before.data.data())), b = Run(Levels, w, lh, w, h, 0, Texture(w, h, now.data.data()));
        const GLuint search = Run(Search, gw, gh, w, h, 0, a, b), agree = Run(Agree, gw, gh, w, h, 0, a, b, search);
        const GLuint flow = Run(Smooth, gw, gh, w, h, 0, agree, search), moved = Run(Warp, w, h, w, h, phase, a, b, flow);
        if (levels) *levels = Read(b, w, lh);
        return Read(Run(Finish, w, h, w, h, phase, moved, b, Texture(w, h, finished.data.data())), w, h);
    }
};

typedef std::function<void(float x, float y, float *rgb)> Painter;
static Image Paint(int w, int h, const Painter &painter) {
    Image image; image.w = w; image.h = h; image.data.resize(size_t(w) * h * 4);
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
        float rgb[3];
        painter(x + .5f, y + .5f, rgb);
        for (int c = 0; c < 3; ++c) image.data[(size_t(y) * w + x) * 4 + c] = std::uint8_t(std::fmin(1.f, std::fmax(0.f, rgb[c])) * 255 + .5f);
        image.data[(size_t(y) * w + x) * 4 + 3] = 255;
    }
    return image;
}
static float Hash(int x, int y, int seed) {
    std::uint32_t n = std::uint32_t(x) * 374761393u + std::uint32_t(y) * 668265263u + std::uint32_t(seed) * 1274126177u;
    n = (n ^ (n >> 13)) * 1103515245u;
    return float((n ^ (n >> 16)) & 0xffff) / 65535.f;
}
static float Noise(float x, float y, int seed) {
    const int i = int(std::floor(x)), j = int(std::floor(y));
    float u = x - i, v = y - j;
    u = u * u * (3 - 2 * u); v = v * v * (3 - 2 * v);
    return (Hash(i, j, seed) * (1 - u) + Hash(i + 1, j, seed) * u) * (1 - v) + (Hash(i, j + 1, seed) * (1 - u) + Hash(i + 1, j + 1, seed) * u) * v;
}
static Painter Scenery(float dx, float dy, int seed) {
    return [=](float x, float y, float *rgb) {
        for (int c = 0; c < 3; ++c) rgb[c] = .15f + .45f * Noise((x - dx) / 37, (y - dy) / 37, seed + c) + .3f * Noise((x - dx) / 9, (y - dy) / 9, seed + 7 + c);
    };
}
// Mean difference in 8-bit steps where `where` holds.
static double Apart(const Image &a, const Image &b, const std::function<bool(int, int)> &where) {
    double sum = 0; size_t n = 0;
    for (int y = 0; y < a.h; ++y) for (int x = 0; x < a.w; ++x) if (where(x, y)) for (int c = 0; c < 3; ++c, ++n)
        sum += std::abs(int(a.data[(size_t(y) * a.w + x) * 4 + c]) - int(b.data[(size_t(y) * a.w + x) * 4 + c]));
    return n ? sum / n : -1;
}

static int Motion(Device &gl, int w, int h) {
    const int m = h / 6;
    const float s = h / 272.f, dx = 13 * s, dy = -4 * s;
    const auto inside = [=](int x, int y) { return x >= m && y >= m && x < w - m && y < h - m; };
    const auto everywhere = [](int, int) { return true; };
    const Image before = Paint(w, h, Scenery(0, 0, 1)), now = Paint(w, h, Scenery(dx, dy, 1));
    Image levels;
    for (float phase : {.25f, .5f, .75f}) {
        const Image between = gl.Between(before, now, now, phase, &levels), wanted = Paint(w, h, Scenery(dx * phase, dy * phase, 1));
        const double error = Apart(between, wanted, inside), without = std::fmin(Apart(before, wanted, inside), Apart(now, wanted, inside));
        std::printf("%dx%d phase %.2f: %.2f from the true picture, %.2f without\n", w, h, phase, error, without);
        REQUIRE(error < without * .3);
    }
    // The smaller copies are averages: every level has the picture's mean.
    for (int level = 1, x0 = 0, y0 = h; level <= 5; ++level) {
        const int lw = w >> level, lh = h >> level;
        double mean = 0, full = 0;
        for (int y = 0; y < lh; ++y) for (int x = 0; x < lw; ++x) mean += levels.data[(size_t(y0 + y) * w + x0 + x) * 4 + 1];
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) full += now.data[(size_t(y) * w + x) * 4 + 1];
        REQUIRE(std::fabs(mean / (lw * lh) - full / (w * h)) < 2);
        if (level == 1) x0 = w / 2; else y0 += lh;
    }
    // Standing still, and a cut: exactly the new picture.
    REQUIRE(Apart(gl.Between(now, now, now, .5f), now, everywhere) == 0);
    const Image other = Paint(w, h, [&](float x, float y, float *rgb) { Scenery(0, 0, 90)(x, y, rgb); for (int c = 0; c < 3; ++c) rgb[c] = c ? rgb[c] * .3f : 1 - rgb[c] * .3f; });
    for (float phase : {.25f, .5f, .75f}) REQUIRE(Apart(gl.Between(before, other, other, phase), other, everywhere) == 0);
    // The same between two pictures in the same colours, where chance matches abound.
    const Image alike = Paint(w, h, Scenery(0, 0, 90));
    for (float phase : {.25f, .5f, .75f}) REQUIRE(Apart(gl.Between(before, alike, alike, phase), alike, everywhere) == 0);
    // No cut: a fast pan, a turn that lights the scene differently, and new scenery on a third of the picture.
    const auto moved = [&](const char *name, const Painter &from, const Painter &to) {
        const Image a = Paint(w, h, from), b = Paint(w, h, to);
        const double changed = Apart(gl.Between(a, b, b, .5f), b, everywhere) / Apart(a, b, everywhere);
        std::printf("%s: %.2f of the step\n", name, changed);
        return changed > .15;
    };
    REQUIRE(moved("fast pan", Scenery(0, 0, 1), Scenery(20 * s, 6 * s, 1)));
    REQUIRE(moved("light", Scenery(0, 0, 1), [=](float x, float y, float *rgb) { Scenery(dx, dy, 1)(x, y, rgb); for (int c = 0; c < 3; ++c) rgb[c] = rgb[c] * 1.04f + .01f; }));
    REQUIRE(moved("new scenery", Scenery(0, 0, 1), [=](float x, float y, float *rgb) { Scenery(dx, dy, x > w * .67f ? 90 : 1)(x, y, rgb); }));

    // 2D over the scene: the newer picture's, to the last bit, with the scenery moving beside and behind it.
    const auto panel = [=](int x, int y) { return x >= w / 3 && x < w / 3 + int(90 * s) && y >= h / 3 && y < h / 3 + int(30 * s); };
    const auto text = [=](int x, int y) { return panel(x, y) && (x / int(3 * s) + y / int(4 * s)) % 3 == 0; };
    const auto draw = [&](Image image, int value) {
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) if (panel(x, y)) for (int c = 0; c < 3; ++c) {
            auto &p = image.data[(size_t(y) * w + x) * 4 + c];
            p = std::uint8_t(text(x, y) ? value : p / 2);
        }
        return image;
    };
    const Image finished = draw(now, 250), between = gl.Between(before, now, finished, .5f), wanted = Paint(w, h, Scenery(dx / 2, dy / 2, 1));
    REQUIRE(Apart(between, finished, panel) == 0);
    REQUIRE(Apart(between, wanted, [&](int x, int y) { return inside(x, y) && !panel(x, y); }) < Apart(now, wanted, inside) * .3);

    // The same under fades over all of it, each rounded to 8 bits as a title's own drawing is.
    const auto fade = [](Image image, const float *color, float left) {
        for (size_t i = 0; i < image.data.size(); ++i) if (i % 4 != 3) {
            const float v = std::fmin(1.f, image.data[i] / 255.f * left + color[i % 4]);
            image.data[i] = std::uint8_t(v * 255 + .5f);
        }
        return image;
    };
    const struct { float color[3], left; } fades[] = {{{0, 0, 0}, 87 / 255.f}, {{.1f, .02f, 0}, .9f}, {{.2f, .2f, .2f}, 1}};
    for (int from = 0; from < 3; ++from) {
        Image dimmed = finished, truth = wanted;
        for (int i = from; i < (from ? 3 : 1); ++i) {
            dimmed = fade(dimmed, fades[i].color, fades[i].left);
            truth = fade(truth, fades[i].color, fades[i].left);
            retro_frame_motion_veil_add(&gl.veil, fades[i].color, fades[i].left);
        }
        const Image faded = gl.Between(before, now, dimmed, .5f);
        const double error = Apart(faded, truth, [&](int x, int y) { return inside(x, y) && !panel(x, y); }), without = Apart(dimmed, truth, inside);
        std::printf("under fades from %d: %.2f, %.2f without\n", from, error, without);
        REQUIRE(error < without * .3);
        // Where the scene shows through a panel, a fade may bring the two within its rounding.
        REQUIRE(Apart(faded, dimmed, text) == 0);
        REQUIRE(Apart(faded, dimmed, panel) < .02);
        retro_frame_motion_veil_clear(&gl.veil);
        // Not told of the fade: the finished picture, as it is.
        REQUIRE(Apart(gl.Between(before, now, dimmed, .5f), dimmed, inside) < without * .1);
    }

    // A figure moving over standing scenery: it is halfway, and the scenery stands.
    const auto figure = [&](float x0, float y0) {
        return Paint(w, h, [=](float x, float y, float *rgb) {
            Scenery(0, 0, 1)(x, y, rgb);
            const float u = (x - x0) / (40 * s), v = (y - y0) / (56 * s);
            if (u >= 0 && u < 1 && v >= 0 && v < 1) { rgb[0] = .9f; rgb[1] = .25f + .5f * Noise(u * 5, v * 7, 5); rgb[2] = .1f; }
        });
    };
    const Image half = gl.Between(figure(200 * s, 100 * s), figure(216 * s, 100 * s), figure(216 * s, 100 * s), .5f), true_half = figure(208 * s, 100 * s);
    const auto body = [=](int x, int y) { return x >= 214 * s && x < 242 * s && y >= 106 * s && y < 150 * s; };
    const auto away = [=](int x, int y) { return x < 170 * s || x > 290 * s || y < 70 * s || y > 190 * s; };
    std::printf("figure %.2f, without %.2f, scenery %.3f\n", Apart(half, true_half, body), Apart(figure(216 * s, 100 * s), true_half, body), Apart(half, true_half, away));
    REQUIRE(Apart(half, true_half, body) < Apart(figure(216 * s, 100 * s), true_half, body) * .5);
    REQUIRE(Apart(half, true_half, away) == 0);
    return 0;
}

typedef HRESULT(WINAPI *D3DCompileType)(const void *, SIZE_T, const char *, const void *, void *, const char *, const char *, UINT, UINT, IUnknown **, IUnknown **);
static int Hlsl() {
    const HMODULE library = LoadLibraryW(L"d3dcompiler_47.dll");
    const auto compile = library ? reinterpret_cast<D3DCompileType>(reinterpret_cast<void *>(GetProcAddress(library, "D3DCompile"))) : nullptr;
    if (!compile) { std::puts("no HLSL compiler here"); return 0; }
    for (const char *profile : {"ps_4_0", "ps_5_0"}) for (int i = 0; i < StepCount; ++i) {
        const std::string text = std::string("#define vec2 float2\n#define vec3 float3\n#define vec4 float4\n#define ivec2 int2\n#define mix lerp\n#define mod(x, y) fmod(x, y)\n"
            "cbuffer b : register(b0) { vec4 fm_size; vec4 fm_time; vec4 fm_veil; };\nTexture2D<float4> t0 : register(t0); Texture2D<float4> t1 : register(t1); Texture2D<float4> t2 : register(t2);\n"
            "SamplerState s0 : register(s0); SamplerState s1 : register(s1);\n"
            "#define FM_LOAD0(p) t0.Load(int3(p, 0))\n#define FM_LOAD1(p) t1.Load(int3(p, 0))\n#define FM_LOAD2(p) t2.Load(int3(p, 0))\n"
            "#define FM_LINEAR0(uv) t0.SampleLevel(s0, uv, 0.0)\n#define FM_LINEAR1(uv) t1.SampleLevel(s1, uv, 0.0)\n") +
            RETRO_FRAME_MOTION_COMMON + Steps[i] + "float4 main(float4 position : SV_Position) : SV_Target { return fm_step(position.xy); }\n";
        IUnknown *code = nullptr, *errors = nullptr;
        const ULONGLONG begin = GetTickCount64();
        const HRESULT result = compile(text.data(), text.size(), nullptr, nullptr, nullptr, "main", profile, 0, 0, &code, &errors);
        std::printf("HLSL %s step %d: %s, %llu ms\n", profile, i, SUCCEEDED(result) ? "ok" : "failed", GetTickCount64() - begin);
        if (FAILED(result)) {
            // ID3DBlob: GetBufferPointer is the fourth entry.
            if (errors) std::printf("%s\n", static_cast<const char *>((*reinterpret_cast<void *(STDMETHODCALLTYPE ***)(IUnknown *)>(errors))[3](errors)));
            return 1;
        }
    }
    return 0;
}

int main() {
    if (Hlsl()) return 1;
    if (!OpenGL()) { std::puts("native WGL context unavailable"); return 77; }
    std::printf("renderer: %s\n", reinterpret_cast<const char *>(glGetString(GL_RENDERER)));
    Device gl;
    REQUIRE(gl.Open());
    for (const auto &size : {std::pair<int, int>{480, 272}, {636, 272}, {1920, 1088}}) if (Motion(gl, size.first, size.second)) return 1;
    REQUIRE(glGetError() == 0);
    std::puts("known motion, standing 2D, cut and level sequences passed");
    return 0;
}
