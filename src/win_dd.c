/* Double Dragon (Technos, 1987) - standalone Windows player: Win32 + OpenGL (GDI fallback) + waveOut. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "dd.h"
#include "dddata.h"
#include <GL/gl.h>
#include <GL/glext.h>
#include <GL/wglext.h>

#define APP_TITLE "Double Dragon 4K"
#define APP_VERSION "1.0.0"

/* ------------------------------------------------------------ menu ids */
enum {
    ID_RESET = 100, ID_PAUSE, ID_EXIT, ID_SAVE, ID_LOAD, ID_SLOT1 = 110, ID_SLOT2, ID_SLOT3, ID_SLOT4,
    ID_COIN = 120, ID_START1, ID_START2, ID_QUICK, ID_SERVICE,
    ID_DIFF_EASY = 130, ID_DIFF_NORMAL, ID_DIFF_HARD, ID_DIFF_VHARD, ID_LIVES1 = 135, ID_LIVES2, ID_LIVES3, ID_BONUS0 = 138, ID_BONUS1, ID_BONUS2, ID_BONUS3,
    ID_REMAP = 145, ID_REMAP_DEFAULT,
    ID_FULLSCREEN = 150, ID_SIZE2, ID_SIZE3, ID_SIZE4, ID_SIZE6, ID_SIZE8, ID_SIZE9, ID_ASP43, ID_ASPSQ, ID_ASPSTRETCH,
    ID_WIDE, ID_EDGE, ID_INTEGER, ID_MASK, ID_GLOW, ID_SHOT, ID_FPS, ID_GPU, ID_VSYNC,
    ID_FILTER0 = 170, ID_FILTER1, ID_FILTER2, ID_FILTER3, ID_SCAN0 = 175, ID_SCAN1, ID_SCAN2, ID_SCAN3,
    ID_MUTE = 190, ID_VOL25, ID_VOL50, ID_VOL75, ID_VOL100, ID_HELP, ID_ABOUT, ID_DEMOSND
};

/* ------------------------------------------------------------ settings */
typedef struct {
    int difficulty;   /* 0 easy 1 medium 2 hard 3 hardest */
    int lives;        /* 2, 3 or 4 */
    int bonus;        /* 0: 30k + every 60k, 1: 40k + every 80k, 2: 20k, 3: 40k */
    int demosnd;      /* sound during the attract demo */
    int aspect;       /* 0 = 4:3 arcade, 1 = square pixels (default: 9x9 blocks at 4K), 2 = stretch to window */
    int filter;       /* 0 nearest, 1 sharp bilinear, 2 smooth bilinear, 3 smart upscale (EPX x4 + bilinear) */
    int mute;
    int volume;       /* percent */
    int scale;        /* window size multiplier */
    int scanlines;    /* 0 off, 1 light, 2 medium, 3 heavy */
    int mask;         /* phosphor (RGB triad) mask */
    int glow;         /* soft bloom */
    int integer;      /* integer vertical scaling */
    int gpu;          /* use OpenGL if available */
    int vsync;
    int showfps;
    int slot;         /* save-state slot 1..4 */
    int wide;         /* true widescreen: show more of the level instead of black side borders */
    int edge;         /* in widescreen, enemies enter from the edge of the picture (see dd.h: edge_spawn) */
} Settings;
static Settings cfg = { 1, 2, 0, 1, 1, 3, 0, 100, 3, 0, 0, 0, 1, 1, 0, 0, 1, 1, 1 };

static Dd dd;
static HWND hwnd;
static HMENU hmenu;
static int running = 1, paused = 0, fullscreen = 0;
static WINDOWPLACEMENT saved_wp;
static char ini_path[MAX_PATH], exe_dir[MAX_PATH];

/* ----------------------------------------------------------- key bindings */
enum { A_P1_RIGHT, A_P1_LEFT, A_P1_UP, A_P1_DOWN, A_P1_B1, A_P1_B2, A_P1_B3,
       A_P2_RIGHT, A_P2_LEFT, A_P2_UP, A_P2_DOWN, A_P2_B1, A_P2_B2, A_P2_B3,
       A_COIN1, A_COIN2, A_START1, A_START2, A_COUNT };
static const char *action_name[A_COUNT] = { "P1 Right", "P1 Left", "P1 Up", "P1 Down", "P1 Punch", "P1 Jump", "P1 Kick",
    "P2 Right", "P2 Left", "P2 Up", "P2 Down", "P2 Punch", "P2 Jump", "P2 Kick", "Insert coin 1", "Insert coin 2", "Start 1 player", "Start 2 players" };
static const int default_keys[A_COUNT] = { VK_RIGHT, VK_LEFT, VK_UP, VK_DOWN, 'Z', 'X', 'C', 'D', 'A', 'W', 'S', 'F', 'G', 'H', '5', '6', '1', '2' };
static int keymap[A_COUNT];

/* ---------------------------------------------------------------- INI */
static void ini_load(void) {
    GetModuleFileNameA(NULL, exe_dir, MAX_PATH);
    char *s = strrchr(exe_dir, '\\'); if (s) *(s + 1) = 0;
    strcpy(ini_path, exe_dir); strcat(ini_path, "ddragon.ini");
#define R(sec, key, f) cfg.f = GetPrivateProfileIntA(sec, key, cfg.f, ini_path)
    R("game", "difficulty", difficulty); R("game", "lives", lives); R("game", "bonus", bonus); R("game", "demosound", demosnd);
    R("video", "aspect", aspect); R("video", "filter", filter); R("video", "scale", scale); R("video", "scanlines", scanlines);
    R("video", "mask", mask); R("video", "glow", glow); R("video", "integer", integer); R("video", "gpu", gpu); R("video", "vsync", vsync); R("video", "showfps", showfps);
    R("sound", "mute", mute); R("sound", "volume", volume); R("game", "slot", slot); R("video", "widescreen", wide); R("game", "edgespawn", edge);
#undef R
    for (int i = 0; i < A_COUNT; i++) { char k[16]; snprintf(k, sizeof k, "key%d", i); keymap[i] = GetPrivateProfileIntA("keys", k, default_keys[i], ini_path); }
    if (cfg.difficulty < 0 || cfg.difficulty > 3) cfg.difficulty = 1;
    if (cfg.lives < 2 || cfg.lives > 4) cfg.lives = 2;
    if (cfg.bonus < 0 || cfg.bonus > 3) cfg.bonus = 0;
    if (cfg.scale < 1 || cfg.scale > 9) cfg.scale = 3;
    if (cfg.filter < 0 || cfg.filter > 3) cfg.filter = 3;
    if (cfg.scanlines < 0 || cfg.scanlines > 3) cfg.scanlines = 0;
    if (cfg.aspect < 0 || cfg.aspect > 2) cfg.aspect = 1;
    if (cfg.volume < 0 || cfg.volume > 100) cfg.volume = 100;
    if (cfg.slot < 1 || cfg.slot > 4) cfg.slot = 1;
}
static void ini_save(void) {
    char b[16];
#define W(sec, key, val) do { snprintf(b, sizeof b, "%d", (val)); WritePrivateProfileStringA(sec, key, b, ini_path); } while (0)
    W("game", "difficulty", cfg.difficulty); W("game", "lives", cfg.lives); W("game", "bonus", cfg.bonus); W("game", "demosound", cfg.demosnd); W("game", "slot", cfg.slot);
    W("video", "aspect", cfg.aspect); W("video", "filter", cfg.filter); W("video", "scale", cfg.scale); W("video", "scanlines", cfg.scanlines);
    W("video", "mask", cfg.mask); W("video", "glow", cfg.glow); W("video", "integer", cfg.integer); W("video", "gpu", cfg.gpu);
    W("video", "vsync", cfg.vsync); W("video", "showfps", cfg.showfps); W("video", "widescreen", cfg.wide); W("game", "edgespawn", cfg.edge);
    W("sound", "mute", cfg.mute); W("sound", "volume", cfg.volume);
    for (int i = 0; i < A_COUNT; i++) { char k[16]; snprintf(k, sizeof k, "key%d", i); W("keys", k, keymap[i]); }
#undef W
}

/* DSW0 = coinage etc. (left at 1 coin 1 credit, upright, no flip). DSW1 = difficulty, demo sounds, bonus life, lives. */
static void apply_dips(void) {
    static const uint8_t diff[4] = { 0x01, 0x03, 0x02, 0x00 }, lives[3] = { 0xc0, 0x80, 0x40 }, bonus[4] = { 0x30, 0x20, 0x10, 0x00 };
    dd.dsw0 = 0xff;
    dd.dsw1 = (uint8_t)(diff[cfg.difficulty] | (cfg.demosnd ? 0x04 : 0) | 0x08 | bonus[cfg.bonus] | lives[cfg.lives - 2]);
}

/* --------------------------------------------------------------- video */
/* Layout of the picture inside the window. 'wn' is the width in game pixels of the composed picture:
 * 256 normally, more in widescreen mode (the scenery layer is stretched to fill it). */
typedef struct { int cx, cy, cw, ch, wn; } Layout;

static uint32_t *screenbuf; static int sb_w, sb_h;             /* CPU path output */
static BITMAPINFO bmi;
static uint32_t canvas[DD_WIDE_MAX * DD_H], glowtmp[DD_WIDE_MAX * DD_H];
static uint32_t epx_a[DD_WIDE_MAX * 2 * DD_H * 2], epx_b[DD_WIDE_MAX * 4 * DD_H * 4];
static int *xi0, *xi1, *xw, *yi0, *yi1, *yw; static int tab_cw, tab_ch, tab_sw, tab_filter = -1;
static int title_timer, want_shot;
static Layout last_layout;

static inline int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

static int cur_w = DD_W;                       /* width (in game pixels) of the picture being shown */
#define PIXEL_ASPECT ((4.0 / 3.0) / ((double)DD_W / DD_H))   /* arcade monitor pixels are wider than tall */
static Layout compute_layout(int W, int H) {
    Layout L;
    double base = cfg.aspect == 0 ? (cur_w / (double)DD_H) * PIXEL_ASPECT : cfg.aspect == 1 ? (double)cur_w / DD_H : (double)W / H;
    int cw, ch;
    if (cfg.aspect == 2) { cw = W; ch = H; }
    else { cw = W; ch = (int)(W / base + 0.5); if (ch > H) { ch = H; cw = (int)(H * base + 0.5); } }
    if (cfg.integer && cfg.aspect != 2) {
        /* in widescreen the picture is rendered a fraction of a game pixel wider than the window and the excess is cropped,
           so exact integer scaling (9x at 4K) fills the whole screen with nothing stretched */
        int wide = cur_w > DD_W, k = H / DD_H; if (k < 1) k = 1;
        while (!wide && k > 1 && (int)(DD_H * k * base + 0.5) > W) k--;
        if (DD_H * k <= H) { ch = DD_H * k; cw = (int)(ch * base + 0.5); if (cw > W && !wide) cw = W; }
    }
    L.cx = (W - cw) / 2; L.cy = (H - ch) / 2; L.cw = cw; L.ch = ch; L.wn = cur_w;
    return L;
}

/* EPX / Scale2x edge-aware 2x upscale: removes stair-stepping on diagonals without blurring. */
static void epx2(const uint32_t *in, int w, int h, uint32_t *out) {
    for (int y = 0; y < h; y++) {
        const uint32_t *row = in + y * w, *up = in + (y > 0 ? y - 1 : y) * w, *dn = in + (y < h - 1 ? y + 1 : y) * w;
        uint32_t *o0 = out + (y * 2) * (w * 2), *o1 = o0 + w * 2;
        for (int x = 0; x < w; x++) {
            uint32_t P = row[x], A = up[x], D = dn[x], C = row[x > 0 ? x - 1 : x], B = row[x < w - 1 ? x + 1 : x];
            uint32_t p1 = P, p2 = P, p3 = P, p4 = P;
            if (C == A && C != D && A != B) p1 = A;
            if (A == B && A != C && B != D) p2 = B;
            if (D == C && D != B && C != A) p3 = C;
            if (B == D && B != A && D != C) p4 = D;
            o0[x * 2] = p1; o0[x * 2 + 1] = p2; o1[x * 2] = p3; o1[x * 2 + 1] = p4;
        }
    }
}

/* ============================== OpenGL (GPU) path ============================== */
#ifndef GL_BGRA_EXT
#define GL_BGRA_EXT 0x80E1
#endif
static PFNWGLSWAPINTERVALEXTPROC pSwapInterval;
static HDC gl_dc; static HGLRC gl_rc; static GLuint gl_tex, gl_prog; static int gl_ok, gl_maxtex = 2048;
static GLint u_tex, u_texSize, u_outSize, u_srcPx, u_mode, u_scan, u_mask, u_glow;
static PFNGLCREATESHADERPROC pCreateShader; static PFNGLSHADERSOURCEPROC pShaderSource; static PFNGLCOMPILESHADERPROC pCompileShader;
static PFNGLGETSHADERIVPROC pGetShaderiv; static PFNGLGETSHADERINFOLOGPROC pGetShaderInfoLog; static PFNGLCREATEPROGRAMPROC pCreateProgram;
static PFNGLATTACHSHADERPROC pAttachShader; static PFNGLLINKPROGRAMPROC pLinkProgram; static PFNGLGETPROGRAMIVPROC pGetProgramiv;
static PFNGLUSEPROGRAMPROC pUseProgram; static PFNGLGETUNIFORMLOCATIONPROC pGetUniformLocation; static PFNGLUNIFORM1FPROC pUniform1f;
static PFNGLUNIFORM2FPROC pUniform2f; static PFNGLUNIFORM1IPROC pUniform1i; static PFNGLGETPROGRAMINFOLOGPROC pGetProgramInfoLog;

static const char *VS_SRC =
    "varying vec2 vUV;\n"
    "void main() { gl_Position = gl_Vertex; vUV = gl_MultiTexCoord0.xy; }\n";

static const char *FS_SRC =
    "uniform sampler2D tex;\n"
    "uniform vec2 texSize;\n"
    "uniform vec2 outSize;\n"
    "uniform vec2 srcPx;\n"
    "uniform float mode;\n"
    "uniform float scan;\n"
    "uniform float maskk;\n"
    "uniform float glowk;\n"
    "varying vec2 vUV;\n"
    "vec3 pick(vec2 uv) {\n"
    "  vec2 texel = uv * texSize;\n"
    "  if (mode < 0.5) return texture2D(tex, (floor(texel) + 0.5) / texSize).rgb;\n"
    "  if (mode > 1.5) return texture2D(tex, uv).rgb;\n"
    "  vec2 scale = max(outSize / texSize, vec2(1.0));\n"
    "  vec2 fl = floor(texel);\n"
    "  vec2 cd = (texel - fl) - 0.5;\n"
    "  vec2 rr = 0.5 - 0.5 / scale;\n"
    "  vec2 f = (cd - clamp(cd, -rr, rr)) * scale + 0.5;\n"
    "  return texture2D(tex, (fl + f) / texSize).rgb;\n"
    "}\n"
    "void main() {\n"
    "  vec3 c = pick(vUV);\n"
    "  if (glowk > 0.0) {\n"
    "    vec2 dx = vec2(srcPx.x, 0.0); vec2 dy = vec2(0.0, srcPx.y);\n"
    "    vec3 b = texture2D(tex, vUV + dx * 1.5).rgb + texture2D(tex, vUV - dx * 1.5).rgb\n"
    "           + texture2D(tex, vUV + dy * 1.5).rgb + texture2D(tex, vUV - dy * 1.5).rgb\n"
    "           + texture2D(tex, vUV + (dx + dy) * 1.1).rgb + texture2D(tex, vUV - (dx + dy) * 1.1).rgb\n"
    "           + texture2D(tex, vUV + (dx - dy) * 1.1).rgb + texture2D(tex, vUV - (dx - dy) * 1.1).rgb\n"
    "           + texture2D(tex, vUV + dx * 3.0).rgb + texture2D(tex, vUV - dx * 3.0).rgb\n"
    "           + texture2D(tex, vUV + dy * 3.0).rgb + texture2D(tex, vUV - dy * 3.0).rgb;\n"
    "    c += (1.0 - c) * (b / 12.0) * glowk;\n"
    "  }\n"
    "  if (scan > 0.0) {\n"
    "    float fr = fract(vUV.y * 238.0); float d = abs(2.0 * fr - 1.0);\n"
    "    c *= (1.0 - scan * d * d) / (1.0 - scan / 3.0);\n"
    "  }\n"
    "  if (maskk > 0.0) {\n"
    "    float t = mod(floor(vUV.x * outSize.x), 3.0);\n"
    "    vec3 m = vec3(1.0 - maskk);\n"
    "    if (t < 0.5) m.r = 1.0; else if (t < 1.5) m.g = 1.0; else m.b = 1.0;\n"
    "    c *= m / ((3.0 - 2.0 * maskk) / 3.0);\n"
    "  }\n"
    "  gl_FragColor = vec4(clamp(c, 0.0, 1.0), 1.0);\n"
    "}\n";

static void gl_log(const char *msg) {
    char p[MAX_PATH]; strcpy(p, ini_path); char *sl = strrchr(p, '\\'); if (sl) sl[1] = 0; strcat(p, "ddragon_gl.log");
    FILE *f = fopen(p, "a"); if (f) { fputs(msg, f); fputc('\n', f); fclose(f); }
}

static GLuint gl_compile(GLenum type, const char *src) {
    GLuint sh = pCreateShader(type);
    pShaderSource(sh, 1, &src, NULL); pCompileShader(sh);
    GLint ok = 0; pGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) { char log[2048] = ""; pGetShaderInfoLog(sh, sizeof log, NULL, log); gl_log("shader compile failed:"); gl_log(log); return 0; }
    return sh;
}

static void gl_teardown(HWND h) {
    if (gl_rc) { wglMakeCurrent(NULL, NULL); wglDeleteContext(gl_rc); }
    if (gl_dc) ReleaseDC(h, gl_dc);
    gl_rc = NULL; gl_dc = NULL; gl_ok = 0;
}

static int gl_setup(HWND h) {
    gl_dc = GetDC(h);
    PIXELFORMATDESCRIPTOR pfd; memset(&pfd, 0, sizeof pfd);
    pfd.nSize = sizeof pfd; pfd.nVersion = 1; pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA; pfd.cColorBits = 32; pfd.iLayerType = PFD_MAIN_PLANE;
    int pf = ChoosePixelFormat(gl_dc, &pfd);
    if (!pf || !SetPixelFormat(gl_dc, pf, &pfd)) { gl_log("pixel format failed"); goto fail; }
    gl_rc = wglCreateContext(gl_dc);
    if (!gl_rc || !wglMakeCurrent(gl_dc, gl_rc)) { gl_log("context creation failed"); goto fail; }

    const char *ver = (const char *)glGetString(GL_VERSION);
    gl_log(ver ? ver : "(no GL_VERSION)");
    if (!ver || ver[0] < '2') { gl_log("OpenGL 2.0 required"); goto fail; }
#define LOAD(var, name) var = (void *)wglGetProcAddress(name); if (!var) { gl_log("missing " name); goto fail; }
    LOAD(pCreateShader, "glCreateShader"); LOAD(pShaderSource, "glShaderSource"); LOAD(pCompileShader, "glCompileShader");
    LOAD(pGetShaderiv, "glGetShaderiv"); LOAD(pGetShaderInfoLog, "glGetShaderInfoLog"); LOAD(pCreateProgram, "glCreateProgram");
    LOAD(pAttachShader, "glAttachShader"); LOAD(pLinkProgram, "glLinkProgram"); LOAD(pGetProgramiv, "glGetProgramiv");
    LOAD(pUseProgram, "glUseProgram"); LOAD(pGetUniformLocation, "glGetUniformLocation"); LOAD(pUniform1f, "glUniform1f");
    LOAD(pUniform2f, "glUniform2f"); LOAD(pUniform1i, "glUniform1i"); LOAD(pGetProgramInfoLog, "glGetProgramInfoLog");
#undef LOAD
    GLuint vs = gl_compile(GL_VERTEX_SHADER, VS_SRC), fs = gl_compile(GL_FRAGMENT_SHADER, FS_SRC);
    if (!vs || !fs) goto fail;
    gl_prog = pCreateProgram(); pAttachShader(gl_prog, vs); pAttachShader(gl_prog, fs); pLinkProgram(gl_prog);
    GLint ok = 0; pGetProgramiv(gl_prog, GL_LINK_STATUS, &ok);
    if (!ok) { char log[2048] = ""; pGetProgramInfoLog(gl_prog, sizeof log, NULL, log); gl_log("link failed:"); gl_log(log); goto fail; }
    u_tex = pGetUniformLocation(gl_prog, "tex"); u_texSize = pGetUniformLocation(gl_prog, "texSize");
    u_outSize = pGetUniformLocation(gl_prog, "outSize"); u_srcPx = pGetUniformLocation(gl_prog, "srcPx");
    u_mode = pGetUniformLocation(gl_prog, "mode"); u_scan = pGetUniformLocation(gl_prog, "scan");
    u_mask = pGetUniformLocation(gl_prog, "maskk"); u_glow = pGetUniformLocation(gl_prog, "glowk");

    glGenTextures(1, &gl_tex); glBindTexture(GL_TEXTURE_2D, gl_tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, 0x812F); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, 0x812F);
    { GLint mt = 0; glGetIntegerv(GL_MAX_TEXTURE_SIZE, &mt); if (mt >= 1024) gl_maxtex = mt; }
    PFNWGLSWAPINTERVALEXTPROC swap = (PFNWGLSWAPINTERVALEXTPROC)wglGetProcAddress("wglSwapIntervalEXT");
    pSwapInterval = swap; if (swap) swap(cfg.vsync ? 1 : 0);
    glDisable(GL_DEPTH_TEST); glDisable(GL_DITHER);
    gl_ok = 1;
    return 1;
fail:
    gl_teardown(h);
    return 0;
}

/* ============================== CPU (fallback) path ============================== */
static void build_axis(int n, int src, double sharp, int smooth, int *i0, int *i1, int *w) {
    for (int d = 0; d < n; d++) {
        double u = (d + 0.5) * src / n;
        if (!smooth) { int i = (int)floor(u); if (i > src - 1) i = src - 1; i0[d] = i1[d] = i; w[d] = 0; continue; }
        u -= 0.5;
        int a = (int)floor(u); double f = u - a;
        if (sharp > 1.0) { f = (f - 0.5) * sharp + 0.5; if (f < 0) f = 0; if (f > 1) f = 1; }
        int b = a + 1; a = clampi(a, 0, src - 1); b = clampi(b, 0, src - 1);
        i0[d] = a; i1[d] = b; w[d] = (int)(f * 256.0 + 0.5);
    }
}

static inline uint32_t lerp(uint32_t a, uint32_t b, int w) {
    uint32_t rb = (((a & 0xff00ffu) * (uint32_t)(256 - w) + (b & 0xff00ffu) * (uint32_t)w) >> 8) & 0xff00ffu;
    uint32_t g  = (((a & 0x00ff00u) * (uint32_t)(256 - w) + (b & 0x00ff00u) * (uint32_t)w) >> 8) & 0x00ff00u;
    return rb | g;
}

static void glow_pass(uint32_t *buf, int W, int H) {
    static uint32_t tmp[DD_WIDE_MAX * DD_H], bl[DD_WIDE_MAX * DD_H];
    static const int k[5] = { 1, 4, 6, 4, 1 };
    for (int pass = 0; pass < 2; pass++) {
        const uint32_t *in = pass ? tmp : buf; uint32_t *out = pass ? bl : tmp;
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
            int r = 0, g = 0, b = 0;
            for (int t = -2; t <= 2; t++) {
                uint32_t p = pass ? in[clampi(y + t, 0, H - 1) * W + x] : in[y * W + clampi(x + t, 0, W - 1)];
                r += (int)((p >> 16) & 255) * k[t + 2]; g += (int)((p >> 8) & 255) * k[t + 2]; b += (int)(p & 255) * k[t + 2];
            }
            out[y * W + x] = ((uint32_t)(r >> 4) << 16) | ((uint32_t)(g >> 4) << 8) | (uint32_t)(b >> 4);
        }
    }
    for (int i = 0; i < W * H; i++) {
        uint32_t p = buf[i], q = bl[i]; uint32_t o = 0;
        for (int sh = 0; sh <= 16; sh += 8) {
            int c = (p >> sh) & 255, g = (q >> sh) & 255;
            c += ((255 - c) * g * 52) >> 16;
            o |= (uint32_t)clampi(c, 0, 255) << sh;
        }
        buf[i] = o;
    }
}

/* Effective strengths of the CRT effects: they fade out when the picture is too small to look right. */
static void crt_strengths(const Layout *L, double *scan, double *mask) {
    static const double kstr[4] = { 0.0, 0.25, 0.42, 0.60 };
    double fy = L->ch / (double)DD_H - 1.6; fy = fy < 0 ? 0 : fy > 1 ? 1 : fy;
    double fx = L->cw / (double)L->wn - 2.0; fx = fx < 0 ? 0 : fx > 1 ? 1 : fx;
    *scan = kstr[cfg.scanlines] * fy;
    *mask = cfg.mask ? 0.26 * fx : 0.0;
}

static void crt_post(const Layout *L, int W) {
    static int rw[8192];
    double k, m; crt_strengths(L, &k, &m);
    int ch = L->ch > 8192 ? 8192 : L->ch;
    double gy = 1.0 / (1.0 - k / 3.0);
    for (int y = 0; y < ch; y++) {
        double v = (y + 0.5) * (double)DD_H / ch, fr = v - floor(v), d = fabs(2 * fr - 1);
        rw[y] = (int)(256.0 * (1.0 - k * d * d) * gy);
    }
    double gm = 1.0 / ((1.0 + 2.0 * (1.0 - m)) / 3.0);
    int mk[3][3];
    for (int t = 0; t < 3; t++) for (int c = 0; c < 3; c++) mk[t][c] = (int)(256.0 * ((c == t) ? 1.0 : (1.0 - m)) * gm);
    for (int y = 0; y < ch; y++) {
        uint32_t *row = &screenbuf[(L->cy + y) * W + L->cx];
        int wy = rw[y];
        for (int x = 0; x < L->cw; x++) {
            uint32_t p = row[x]; int t = x % 3;
            int r = (int)(((p >> 16) & 255) * wy * mk[t][0]) >> 16;
            int g = (int)(((p >> 8) & 255) * wy * mk[t][1]) >> 16;
            int b = (int)((p & 255) * wy * mk[t][2]) >> 16;
            row[x] = ((uint32_t)clampi(r, 0, 255) << 16) | ((uint32_t)clampi(g, 0, 255) << 8) | (uint32_t)clampi(b, 0, 255);
        }
    }
}

static void ensure_buffers(int w, int h) {
    if (w == sb_w && h == sb_h && screenbuf) return;
    free(screenbuf);
    screenbuf = (uint32_t *)calloc((size_t)w * h, 4);
    sb_w = w; sb_h = h;
    memset(&bmi, 0, sizeof bmi);
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w; bmi.bmiHeader.biHeight = -h;
    bmi.bmiHeader.biPlanes = 1; bmi.bmiHeader.biBitCount = 32; bmi.bmiHeader.biCompression = BI_RGB;
}

static void cpu_draw(const Layout *Lin, int W, int H, const uint32_t *src, int sw, int sh) {
    ensure_buffers(W, H);
    Layout Lc = *Lin, *L = &Lc;
    int x0 = L->cx < 0 ? -L->cx : 0;                         /* widescreen crop: picture slightly wider than the window */
    memset(screenbuf, 0, (size_t)W * H * 4);
    int cw = L->cw, ch = L->ch;
    if (cw != tab_cw || ch != tab_ch || sw != tab_sw || cfg.filter != tab_filter) {
        free(xi0); free(xi1); free(xw); free(yi0); free(yi1); free(yw);
        xi0 = malloc(cw * sizeof(int)); xi1 = malloc(cw * sizeof(int)); xw = malloc(cw * sizeof(int));
        yi0 = malloc(ch * sizeof(int)); yi1 = malloc(ch * sizeof(int)); yw = malloc(ch * sizeof(int));
        int smooth = cfg.filter != 0;
        build_axis(cw, sw, cfg.filter == 2 ? 1.0 : (double)cw / sw, smooth, xi0, xi1, xw);
        build_axis(ch, sh, cfg.filter == 2 ? 1.0 : (double)ch / sh, smooth, yi0, yi1, yw);
        tab_cw = cw; tab_ch = ch; tab_sw = sw; tab_filter = cfg.filter;
    }
    for (int y = 0; y < ch; y++) {
        const uint32_t *r0 = &src[yi0[y] * sw], *r1 = &src[yi1[y] * sw];
        uint32_t *dst = &screenbuf[(L->cy + y) * W + L->cx];
        int wy = yw[y];
        for (int x = x0; x < cw && L->cx + x < W; x++) {
            int a = xi0[x], b = xi1[x], wx = xw[x];
            uint32_t top = wx ? lerp(r0[a], r0[b], wx) : r0[a];
            if (wy) { uint32_t bot = wx ? lerp(r1[a], r1[b], wx) : r1[a]; top = lerp(top, bot, wy); }
            dst[x] = top;
        }
    }
    if (x0) { L->cx = 0; L->cw = W; }                         /* (crt_post works on the visible part) */
    if (cfg.scanlines || cfg.mask) crt_post(L, W);
    HDC dc = GetDC(hwnd);
    SetDIBitsToDevice(dc, 0, 0, sb_w, sb_h, 0, 0, 0, sb_h, screenbuf, &bmi, DIB_RGB_COLORS);
    ReleaseDC(hwnd, dc);
}

/* ================================ shared drawing ================================ */
static void write_bmp(const uint32_t *px, int w, int h, int topdown) {
    char path[MAX_PATH]; strcpy(path, ini_path); char *sl = strrchr(path, '\\'); if (sl) sl[1] = 0;
    SYSTEMTIME t; GetLocalTime(&t);
    char name[96]; snprintf(name, sizeof name, "DoubleDragon_%04d%02d%02d_%02d%02d%02d.bmp", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    strcat(path, name);
    int stride = (w * 3 + 3) & ~3;
    FILE *f = fopen(path, "wb"); if (!f) return;
    unsigned char hdr[54] = { 'B', 'M' }; uint32_t fs = 54 + stride * h, off = 54, hs = 40; uint16_t pl = 1, bp = 24;
    memcpy(hdr + 2, &fs, 4); memcpy(hdr + 10, &off, 4); memcpy(hdr + 14, &hs, 4);
    memcpy(hdr + 18, &w, 4); memcpy(hdr + 22, &h, 4); memcpy(hdr + 26, &pl, 2); memcpy(hdr + 28, &bp, 2);
    fwrite(hdr, 1, 54, f);
    unsigned char *line = calloc(1, stride);
    for (int y = h - 1; y >= 0; y--) {                    /* BMP rows are stored bottom-up */
        const uint32_t *row = &px[(topdown ? y : h - 1 - y) * w];
        for (int x = 0; x < w; x++) { line[x * 3] = row[x] & 255; line[x * 3 + 1] = (row[x] >> 8) & 255; line[x * 3 + 2] = (row[x] >> 16) & 255; }
        fwrite(line, 1, stride, f);
    }
    free(line); fclose(f);
    char t2[160]; snprintf(t2, sizeof t2, APP_TITLE " - saved %s", name); SetWindowTextA(hwnd, t2); title_timer = 150;
}

static void gl_draw(const Layout *L, int W, int H, const uint32_t *src, int sw, int sh) {
    static int tw, th;
    glBindTexture(GL_TEXTURE_2D, gl_tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    if (sw != tw || sh != th) { glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, sw, sh, 0, GL_BGRA_EXT, GL_UNSIGNED_BYTE, src); tw = sw; th = sh; }
    else glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, sw, sh, GL_BGRA_EXT, GL_UNSIGNED_BYTE, src);

    glViewport(0, 0, W, H); glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT);
    glViewport(L->cx, H - L->cy - L->ch, L->cw, L->ch);
    double sc, mk; crt_strengths(L, &sc, &mk);
    pUseProgram(gl_prog);
    pUniform1i(u_tex, 0);
    pUniform2f(u_texSize, (float)sw, (float)sh);
    pUniform2f(u_outSize, (float)L->cw, (float)L->ch);
    pUniform2f(u_srcPx, 1.0f / L->wn, 1.0f / DD_H);
    pUniform1f(u_mode, cfg.filter == 0 ? 0.0f : cfg.filter == 2 ? 2.0f : 1.0f);
    pUniform1f(u_scan, (float)sc); pUniform1f(u_mask, (float)mk); pUniform1f(u_glow, cfg.glow ? 0.20f : 0.0f);
    glBegin(GL_QUADS);
    glTexCoord2f(0, 0); glVertex2f(-1,  1);
    glTexCoord2f(1, 0); glVertex2f( 1,  1);
    glTexCoord2f(1, 1); glVertex2f( 1, -1);
    glTexCoord2f(0, 1); glVertex2f(-1, -1);
    glEnd();
    pUseProgram(0);
    if (want_shot) {
        want_shot = 0;
        int rx = L->cx < 0 ? 0 : L->cx, rw = L->cw < W ? L->cw : W;        /* widescreen crop: only the visible part */
        uint32_t *buf = malloc((size_t)rw * L->ch * 4);
        if (buf) {
            glPixelStorei(GL_PACK_ALIGNMENT, 1); glReadBuffer(GL_BACK);
            glReadPixels(rx, H - L->cy - L->ch, rw, L->ch, GL_BGRA_EXT, GL_UNSIGNED_BYTE, buf);
            write_bmp(buf, rw, L->ch, 0);           /* GL returns rows bottom-up */
            free(buf);
        }
    }
    SwapBuffers(gl_dc);
}

static void present(void) {
    RECT rc; GetClientRect(hwnd, &rc);
    int W = rc.right - rc.left, H = rc.bottom - rc.top;
    if (W < 1 || H < 1) return;
    /* widescreen: pick the picture width that fills this window's shape (arcade pixel aspect kept, nothing stretched) */
    int want = 0;
    if (cfg.wide && cfg.aspect != 2 && !dd.flip) {
        double par = cfg.aspect == 0 ? PIXEL_ASPECT : 1.0;
        int h = cfg.integer ? (H / DD_H < 1 ? H : H / DD_H * DD_H) : H;      /* height the picture will really get */
        want = ((int)ceil((double)DD_H * W / h / par - 0.01) + 1) & ~1;      /* round up: cover the window, crop the excess */
        if (want < DD_W + 8) want = 0; else if (want > DD_WIDE_MAX) want = DD_WIDE_MAX;
    }
    if (dd.wide_n != want) { dd.wide_n = want; dd_render_now(&dd); }
    dd.edge_spawn = cfg.edge && want ? want : 0;        /* gameplay option: enemies enter from the edge of this picture */
    int usewide = want && dd.fbw_n == want;
    cur_w = usewide ? want : DD_W;
    Layout L = compute_layout(W, H); last_layout = L;
    int sw = cur_w, sh = DD_H;
    memcpy(canvas, usewide ? dd.fbw : dd.fb, (size_t)cur_w * DD_H * 4);
    const uint32_t *src = canvas;
    if (!gl_ok && cfg.glow) { memcpy(glowtmp, canvas, (size_t)sw * sh * 4); glow_pass(glowtmp, sw, sh); src = glowtmp; }
    if (cfg.filter == 3) {
        int k = 4;
        if (gl_ok) { if (4 * sw > gl_maxtex) k = 2; if (2 * sw > gl_maxtex) k = 1; }
        if (k >= 2) { epx2(src, sw, sh, epx_a); src = epx_a; sw *= 2; sh *= 2; }
        if (k >= 4) { epx2(src, sw, sh, epx_b); src = epx_b; sw *= 2; sh *= 2; }
    }
    if (gl_ok) gl_draw(&L, W, H, src, sw, sh);
    else {
        cpu_draw(&L, W, H, src, sw, sh);
        if (want_shot) {
            want_shot = 0;
            uint32_t *buf = malloc((size_t)L.cw * L.ch * 4);
            int rx = L.cx < 0 ? 0 : L.cx, rw = L.cw < W ? L.cw : W;
            if (buf) { for (int y = 0; y < L.ch; y++) memcpy(&buf[y * rw], &screenbuf[(L.cy + y) * sb_w + rx], (size_t)rw * 4); write_bmp(buf, rw, L.ch, 1); free(buf); }
        }
    }
}
static void paint_window(HDC dc) { (void)dc; present(); }

/* --------------------------------------------------------------- input */
typedef struct { DWORD packet; WORD buttons; BYTE lt, rt; SHORT lx, ly, rx, ry; } XSTATE;
typedef DWORD (WINAPI *XGetState_t)(DWORD, XSTATE *);
static XGetState_t xinput_get;
static int coin_timer[2], start_timer[2], quick_delay;
static int prev_edge[4];

static int key(int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; }

static void pad_read(int idx, uint8_t *d, int *coin, int *start) {
    XSTATE st;
    if (!xinput_get || xinput_get(idx, &st) != 0) return;
    WORD b = st.buttons;
    if ((b & 0x0004) || st.lx < -16000) *d |= DD_LEFT;
    if ((b & 0x0008) || st.lx >  16000) *d |= DD_RIGHT;
    if ((b & 0x0001) || st.ly >  16000) *d |= DD_UP;
    if ((b & 0x0002) || st.ly < -16000) *d |= DD_DOWN;
    if (b & (0x4000 | 0x0100)) *d |= DD_BTN1;           /* X, LB    : punch */
    if (b & (0x2000 | 0x8000 | 0x0200)) *d |= DD_BTN2;  /* B, Y, RB : kick  */
    if (b & 0x1000) *d |= 0x80;                         /* A        : jump (button 3, flagged in bit 7) */
    if (b & 0x0020) *coin = 1;                            /* Back  : coin  */
    if (b & 0x0010) *start = 1;                           /* Start : start */
}

static void read_inputs(void) {
    uint8_t p0 = 0, p1 = 0, ex = 0;
    int focused = (GetForegroundWindow() == hwnd);
    int edge[4] = { 0, 0, 0, 0 };                          /* coin1 coin2 start1 start2 */
    if (focused) {
#define K(a) key(keymap[a])
        if (K(A_P1_RIGHT)) p0 |= DD_RIGHT; if (K(A_P1_LEFT)) p0 |= DD_LEFT; if (K(A_P1_UP)) p0 |= DD_UP; if (K(A_P1_DOWN)) p0 |= DD_DOWN;
        if (K(A_P1_B1)) p0 |= DD_BTN1; if (K(A_P1_B2)) ex |= DD_P1_BTN3; if (K(A_P1_B3)) p0 |= DD_BTN2;
        if (K(A_P2_RIGHT)) p1 |= DD_RIGHT; if (K(A_P2_LEFT)) p1 |= DD_LEFT; if (K(A_P2_UP)) p1 |= DD_UP; if (K(A_P2_DOWN)) p1 |= DD_DOWN;
        if (K(A_P2_B1)) p1 |= DD_BTN1; if (K(A_P2_B2)) ex |= DD_P2_BTN3; if (K(A_P2_B3)) p1 |= DD_BTN2;
        edge[0] = K(A_COIN1); edge[1] = K(A_COIN2); edge[2] = K(A_START1); edge[3] = K(A_START2);
        if (key(VK_F2)) ex |= DD_SERVICE;
#undef K
    }
    for (int pad = 0; pad < 2; pad++) {
        uint8_t d = 0; int coin = 0, start = 0;
        pad_read(pad, &d, &coin, &start);
        uint8_t *dst = pad ? &p1 : &p0;
        *dst |= (d & 0x3f);
        if (d & 0x80) ex |= pad ? DD_P2_BTN3 : DD_P1_BTN3;
        if (coin) edge[pad] = 1;
        if (start) edge[2 + pad] = 1;
    }
    if (edge[0] && !prev_edge[0]) coin_timer[0] = 4;
    if (edge[1] && !prev_edge[1]) coin_timer[1] = 4;
    if (edge[2] && !prev_edge[2]) start_timer[0] = 4;
    if (edge[3] && !prev_edge[3]) start_timer[1] = 4;
    memcpy(prev_edge, edge, sizeof edge);
    if (quick_delay > 0 && --quick_delay == 0) start_timer[0] = 4;
    if (coin_timer[0] > 0)  { p1 |= DD_COIN1;  coin_timer[0]--; }
    if (coin_timer[1] > 0)  { p1 |= DD_COIN2;  coin_timer[1]--; }
    if (start_timer[0] > 0) { p0 |= DD_START1; start_timer[0]--; }
    if (start_timer[1] > 0) { p0 |= DD_START2; start_timer[1]--; }
    dd_set_inputs(&dd, p0, p1, ex);
}

/* --------------------------------------------------------------- audio */
#define NBUF 6
static HWAVEOUT hwo; static HANDLE audio_evt; static WAVEHDR whdr[NBUF]; static int16_t abuf[NBUF][DD_MAX_FRAME_SAMPLES];
static int abusy[NBUF], audio_ok;

static int audio_open(void) {
    WAVEFORMATEX wf = { WAVE_FORMAT_PCM, 1, DD_SAMPLE_RATE, DD_SAMPLE_RATE * 2, 2, 16, 0 };
    audio_evt = CreateEventA(NULL, FALSE, FALSE, NULL);
    if (waveOutOpen(&hwo, WAVE_MAPPER, &wf, (DWORD_PTR)audio_evt, 0, CALLBACK_EVENT) != MMSYSERR_NOERROR) return 0;
    for (int i = 0; i < NBUF; i++) {
        memset(&whdr[i], 0, sizeof whdr[i]);
        whdr[i].lpData = (LPSTR)abuf[i]; whdr[i].dwBufferLength = sizeof abuf[i];
        if (waveOutPrepareHeader(hwo, &whdr[i], sizeof whdr[i]) != MMSYSERR_NOERROR) return 0;
    }
    return 1;
}
static int audio_inflight(void) {
    int n = 0;
    for (int i = 0; i < NBUF; i++) {
        if (abusy[i] && (whdr[i].dwFlags & WHDR_DONE)) abusy[i] = 0;
        n += abusy[i];
    }
    return n;
}
static void audio_push(void) {
    for (int i = 0; i < NBUF; i++) if (!abusy[i]) {
        int n = dd.audio_count; if (n > DD_MAX_FRAME_SAMPLES) n = DD_MAX_FRAME_SAMPLES;
        if (cfg.mute) memset(abuf[i], 0, (size_t)n * 2);
        else for (int k = 0; k < n; k++) abuf[i][k] = (int16_t)(dd.audio[k] * cfg.volume / 100);
        whdr[i].dwBufferLength = (DWORD)n * 2;
        abusy[i] = 1;
        waveOutWrite(hwo, &whdr[i], sizeof whdr[i]);
        return;
    }
}

/* ------------------------------------------------- save states + rewind */
#define RW_COUNT 420                                  /* 420 snapshots, one per 2 frames: ~14.6 s of rewind */
static uint8_t *rw_buf; static int *rw_len; static int rw_head, rw_n, rw_frame, state_cap;
static void rw_init(void) { state_cap = dd_state_max(); rw_buf = malloc((size_t)state_cap * RW_COUNT); rw_len = calloc(RW_COUNT, sizeof(int)); }
static void rw_push(void) {
    if (!rw_buf) return;
    rw_head = (rw_head + 1) % RW_COUNT;
    rw_len[rw_head] = dd_save_state(&dd, rw_buf + (size_t)rw_head * state_cap);
    if (rw_n < RW_COUNT) rw_n++;
}
static int rw_pop(void) {
    if (rw_n <= 0) return 0;
    int ok = dd_load_state(&dd, rw_buf + (size_t)rw_head * state_cap, rw_len[rw_head]);
    rw_head = (rw_head + RW_COUNT - 1) % RW_COUNT; rw_n--;
    return ok;
}
static void set_msg(const char *m) { char t[160]; snprintf(t, sizeof t, APP_TITLE " - %s", m); SetWindowTextA(hwnd, t); title_timer = 150; }
static void state_path(char *p, int slot) { snprintf(p, MAX_PATH, "%sddragon_state%d.sav", exe_dir, slot); }
static void save_state(void) {
    uint8_t *b = malloc(state_cap); if (!b) return;
    int n = dd_save_state(&dd, b); char p[MAX_PATH]; state_path(p, cfg.slot);
    FILE *f = fopen(p, "wb");
    if (f && n > 0) { fwrite("RNS1", 1, 4, f); fwrite(&n, 4, 1, f); fwrite(b, 1, n, f); fclose(f); char m[64]; snprintf(m, sizeof m, "state saved to slot %d", cfg.slot); set_msg(m); }
    else { if (f) fclose(f); set_msg("could not save state"); }
    free(b);
}
static void load_state(void) {
    char p[MAX_PATH]; state_path(p, cfg.slot); FILE *f = fopen(p, "rb");
    if (!f) { char m[64]; snprintf(m, sizeof m, "slot %d is empty", cfg.slot); set_msg(m); return; }
    char mg[4]; int n = 0; uint8_t *b = NULL;
    if (fread(mg, 1, 4, f) == 4 && !memcmp(mg, "RNS1", 4) && fread(&n, 4, 1, f) == 1 && n > 0 && n <= state_cap) {
        b = malloc(n); if (b && fread(b, 1, n, f) == (size_t)n && dd_load_state(&dd, b, n)) { char m[64]; snprintf(m, sizeof m, "state loaded from slot %d", cfg.slot); set_msg(m); rw_n = 0; }
        else set_msg("state is not compatible");
    } else set_msg("state is not compatible");
    free(b); fclose(f);
}

/* ------------------------------------------------------------- windows */
static void update_title(void) { SetWindowTextA(hwnd, APP_TITLE); }
static void update_menu(void) {
    CheckMenuRadioItem(hmenu, ID_DIFF_EASY, ID_DIFF_VHARD, ID_DIFF_EASY + cfg.difficulty, MF_BYCOMMAND);
    CheckMenuRadioItem(hmenu, ID_LIVES1, ID_LIVES3, ID_LIVES1 + cfg.lives - 2, MF_BYCOMMAND);
    CheckMenuRadioItem(hmenu, ID_BONUS0, ID_BONUS3, ID_BONUS0 + cfg.bonus, MF_BYCOMMAND);
    CheckMenuItem(hmenu, ID_DEMOSND, cfg.demosnd ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuRadioItem(hmenu, ID_SLOT1, ID_SLOT4, ID_SLOT1 + cfg.slot - 1, MF_BYCOMMAND);
    CheckMenuRadioItem(hmenu, ID_ASP43, ID_ASPSTRETCH, ID_ASP43 + cfg.aspect, MF_BYCOMMAND);
    CheckMenuRadioItem(hmenu, ID_FILTER0, ID_FILTER3, ID_FILTER0 + cfg.filter, MF_BYCOMMAND);
    CheckMenuRadioItem(hmenu, ID_SCAN0, ID_SCAN3, ID_SCAN0 + cfg.scanlines, MF_BYCOMMAND);
    CheckMenuItem(hmenu, ID_WIDE, cfg.wide ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(hmenu, ID_EDGE, cfg.edge ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(hmenu, ID_MASK, cfg.mask ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(hmenu, ID_GLOW, cfg.glow ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(hmenu, ID_INTEGER, cfg.integer ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(hmenu, ID_FPS, cfg.showfps ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(hmenu, ID_GPU, cfg.gpu ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(hmenu, ID_VSYNC, cfg.vsync ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(hmenu, ID_MUTE, cfg.mute ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuRadioItem(hmenu, ID_VOL25, ID_VOL100, cfg.volume <= 25 ? ID_VOL25 : cfg.volume <= 50 ? ID_VOL50 : cfg.volume <= 75 ? ID_VOL75 : ID_VOL100, MF_BYCOMMAND);
    CheckMenuItem(hmenu, ID_PAUSE, paused ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(hmenu, ID_FULLSCREEN, fullscreen ? MF_CHECKED : MF_UNCHECKED);
}

static void set_window_scale(int k) {
    if (fullscreen) return;
    cfg.scale = k;
    int ch = DD_H * k;
    int cw = cfg.aspect == 1 ? (cfg.wide ? ch * 16 / 9 : DD_W * k) : ch * 4 / 3;
    RECT r = { 0, 0, cw, ch };
    AdjustWindowRect(&r, GetWindowLong(hwnd, GWL_STYLE), TRUE);
    ShowWindow(hwnd, SW_RESTORE);
    SetWindowPos(hwnd, NULL, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOMOVE | SWP_NOZORDER);
}

static void toggle_fullscreen(void) {
    if (!fullscreen) {
        MONITORINFO mi = { sizeof mi };
        saved_wp.length = sizeof saved_wp; GetWindowPlacement(hwnd, &saved_wp);
        GetMonitorInfoA(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi);
        SetMenu(hwnd, NULL);
        SetWindowLong(hwnd, GWL_STYLE, WS_POPUP | WS_VISIBLE);
        SetWindowPos(hwnd, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left,
                     mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_FRAMECHANGED | SWP_SHOWWINDOW);
        fullscreen = 1;
    } else {
        SetWindowLong(hwnd, GWL_STYLE, WS_OVERLAPPEDWINDOW | WS_VISIBLE);
        SetMenu(hwnd, hmenu);
        SetWindowPlacement(hwnd, &saved_wp);
        SetWindowPos(hwnd, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
        fullscreen = 0;
    }
    update_menu();
    present();
}

static void game_setting_changed(void) { apply_dips(); dd_reset(&dd); rw_n = 0; update_menu(); ini_save(); }
static void vid_changed(void) { update_menu(); ini_save(); present(); }

static void remap_keys(void) {
    int was = paused; paused = 1;
    for (int a = 0; a < A_COUNT; a++) {
        char t[160]; snprintf(t, sizeof t, APP_TITLE " - press a key for:  %s   (%d/%d, Esc = stop)", action_name[a], a + 1, A_COUNT);
        SetWindowTextA(hwnd, t);
        int got = 0;
        for (int vk = 1; vk < 255; vk++) while (key(vk)) { MSG m; while (PeekMessageA(&m, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageA(&m); } Sleep(10); }
        while (!got && running) {
            MSG m; while (PeekMessageA(&m, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageA(&m); }
            for (int vk = 7; vk < 255; vk++) {
                if (vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU) continue;          /* use the left/right variants */
                if (key(vk)) { if (vk == VK_ESCAPE) { a = A_COUNT; got = 2; } else { keymap[a] = vk; got = 1; } break; }
            }
            Sleep(10);
        }
    }
    ini_save(); update_title(); paused = was; update_menu();
}

static const char *HELP_TEXT =
    "PLAYER 1 (default)\n"
    "  Arrow keys   Move       Z  Punch   X  Jump   C  Kick\n"
    "PLAYER 2 (default)\n"
    "  W A S D      Move       F  Punch   G  Jump   H  Kick\n\n"
    "  5 / 6   Insert coin (P1 / P2)      1 / 2   Start 1P / 2P\n"
    "  Enter   Quick start (coin + 1P start)\n\n"
    "GAMEPADS (Xbox-style, pad 1 = P1, pad 2 = P2)\n"
    "  D-pad/stick Move    X or LB  Punch   A  Jump   B/Y/RB  Kick\n"
    "  Back  Coin          Start  Start\n\n"
    "EMULATOR\n"
    "  P Pause   M Mute   F3 Reset   F2 (hold) Service/test\n"
    "  F5 Save state   F7 Load state   F6 Change slot (1-4)\n"
    "  Backspace (hold)  REWIND up to ~14 seconds\n"
    "  Tab (hold)        Fast-forward (4x)\n"
    "  F8 FPS counter    F9 Widescreen (shows more of the level)\n"
    "  F11 / Alt+Enter Fullscreen    F12 Screenshot\n"
    "  Esc  Leave fullscreen / quit\n\n"
    "Keys can be changed in Game > Remap controls. Settings are saved in ddragon.ini.";

static void command(int id) {
    switch (id) {
    case ID_RESET: dd_reset(&dd); rw_n = 0; break;
    case ID_PAUSE: paused = !paused; update_menu(); break;
    case ID_EXIT: DestroyWindow(hwnd); break;
    case ID_SAVE: save_state(); break;
    case ID_LOAD: load_state(); present(); break;
    case ID_SLOT1: case ID_SLOT2: case ID_SLOT3: case ID_SLOT4: cfg.slot = id - ID_SLOT1 + 1; update_menu(); ini_save(); { char m[40]; snprintf(m, sizeof m, "state slot %d", cfg.slot); set_msg(m); } break;
    case ID_COIN: coin_timer[0] = 4; break;
    case ID_START1: start_timer[0] = 4; break;
    case ID_START2: start_timer[1] = 4; break;
    case ID_QUICK: coin_timer[0] = 4; quick_delay = 14; break;
    case ID_SERVICE: coin_timer[1] = 0; break;
    case ID_DIFF_EASY: case ID_DIFF_NORMAL: case ID_DIFF_HARD: case ID_DIFF_VHARD: cfg.difficulty = id - ID_DIFF_EASY; game_setting_changed(); break;
    case ID_LIVES1: case ID_LIVES2: case ID_LIVES3: cfg.lives = id - ID_LIVES1 + 2; game_setting_changed(); break;
    case ID_BONUS0: case ID_BONUS1: case ID_BONUS2: case ID_BONUS3: cfg.bonus = id - ID_BONUS0; game_setting_changed(); break;
    case ID_DEMOSND: cfg.demosnd = !cfg.demosnd; game_setting_changed(); break;
    case ID_EDGE: cfg.edge = !cfg.edge; update_menu(); ini_save(); break;
    case ID_REMAP: remap_keys(); break;
    case ID_REMAP_DEFAULT: memcpy(keymap, default_keys, sizeof keymap); ini_save(); set_msg("controls reset to defaults"); break;
    case ID_FULLSCREEN: toggle_fullscreen(); break;
    case ID_SIZE2: set_window_scale(2); break;  case ID_SIZE3: set_window_scale(3); break;  case ID_SIZE4: set_window_scale(4); break;
    case ID_SIZE6: set_window_scale(6); break;  case ID_SIZE8: set_window_scale(8); break;  case ID_SIZE9: set_window_scale(9); break;
    case ID_ASP43: case ID_ASPSQ: case ID_ASPSTRETCH: cfg.aspect = id - ID_ASP43; vid_changed(); break;
    case ID_INTEGER: cfg.integer = !cfg.integer; vid_changed(); break;
    case ID_FILTER0: case ID_FILTER1: case ID_FILTER2: case ID_FILTER3: cfg.filter = id - ID_FILTER0; vid_changed(); break;
    case ID_SCAN0: case ID_SCAN1: case ID_SCAN2: case ID_SCAN3: cfg.scanlines = id - ID_SCAN0; vid_changed(); break;
    case ID_MASK: cfg.mask = !cfg.mask; vid_changed(); break;
    case ID_GLOW: cfg.glow = !cfg.glow; vid_changed(); break;
    case ID_FPS: cfg.showfps = !cfg.showfps; update_menu(); ini_save(); if (!cfg.showfps) update_title(); break;
    case ID_GPU: cfg.gpu = !cfg.gpu; update_menu(); ini_save(); set_msg(cfg.gpu ? "GPU rendering will be used on next start" : "CPU rendering will be used on next start"); break;
    case ID_VSYNC: cfg.vsync = !cfg.vsync; if (pSwapInterval) pSwapInterval(cfg.vsync ? 1 : 0); update_menu(); ini_save(); break;
    case ID_SHOT: want_shot = 1; present(); break;
    case ID_MUTE: cfg.mute = !cfg.mute; update_menu(); ini_save(); break;
    case ID_VOL25: cfg.volume = 25; update_menu(); ini_save(); break;   case ID_VOL50: cfg.volume = 50; update_menu(); ini_save(); break;
    case ID_VOL75: cfg.volume = 75; update_menu(); ini_save(); break;   case ID_VOL100: cfg.volume = 100; update_menu(); ini_save(); break;
    case ID_HELP: MessageBoxA(hwnd, HELP_TEXT, APP_TITLE " - Controls", MB_OK | MB_ICONINFORMATION); break;
    case ID_ABOUT:
        MessageBoxA(hwnd, "Double Dragon (Technos Japan, 1987 - US version)\nStandalone player version " APP_VERSION "\n\nStandalone player with a built-in emulation of the arcade hardware:\n"
                    "HD6309 main CPU, HD63701 sub CPU, 6809 sound CPU, YM2151 FM synthesis and two MSM5205 ADPCM.\n"
                    "FM chip emulation: ymfm by Aaron Giles (BSD-3-Clause).\n\n"
                    "Personal-use build containing your own ROM data - please do not redistribute.", "About", MB_OK | MB_ICONINFORMATION);
        break;
    }
}

static LRESULT CALLBACK wndproc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_COMMAND: command(LOWORD(w)); return 0;
    case WM_KEYDOWN: {
        int rep = (l & 0x40000000) != 0;
        if (!rep) {                                              /* coin/start presses are latched so a quick tap can't be missed */
            if ((int)w == keymap[A_COIN1]) coin_timer[0] = 4;
            if ((int)w == keymap[A_COIN2]) coin_timer[1] = 4;
            if ((int)w == keymap[A_START1]) start_timer[0] = 4;
            if ((int)w == keymap[A_START2]) start_timer[1] = 4;
        }
        switch (w) {
        case 'P': if (!rep) command(ID_PAUSE); break;
        case 'M': if (!rep) command(ID_MUTE); break;
        case VK_RETURN: if (!rep) command(ID_QUICK); break;
        case VK_F3: if (!rep) command(ID_RESET); break;
        case VK_F5: if (!rep) command(ID_SAVE); break;
        case VK_F6: if (!rep) command(ID_SLOT1 + (cfg.slot % 4)); break;
        case VK_F7: if (!rep) command(ID_LOAD); break;
        case VK_F8: if (!rep) command(ID_FPS); break;
        case VK_F9: if (!rep) command(ID_WIDE); break;
        case VK_F12: if (!rep) command(ID_SHOT); break;
        case VK_F1: if (!rep) command(ID_HELP); break;
        case VK_F11: if (!rep) toggle_fullscreen(); break;
        case VK_ESCAPE: if (fullscreen) toggle_fullscreen(); else DestroyWindow(h); break;
        }
        return 0;
    }
    case WM_SYSKEYDOWN:
        if (w == VK_RETURN) { if (!(l & 0x40000000)) toggle_fullscreen(); return 0; }
        break;
    case WM_SYSCOMMAND:
        if ((w & 0xfff0) == SC_KEYMENU && fullscreen) return 0;
        break;
    case WM_SETCURSOR:
        if (fullscreen && LOWORD(l) == HTCLIENT) { SetCursor(NULL); return TRUE; }
        break;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: { PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); paint_window(dc); EndPaint(h, &ps); return 0; }
    case WM_SIZE: if (w != SIZE_MINIMIZED) present(); return 0;
    case WM_DESTROY: running = 0; PostQuitMessage(0); return 0;
    }
    return DefWindowProcA(h, m, w, l);
}

static HMENU build_menu(void) {
    HMENU mb = CreateMenu(), f = CreatePopupMenu(), g = CreatePopupMenu(), v = CreatePopupMenu(), snd = CreatePopupMenu(), hlp = CreatePopupMenu(),
          slot = CreatePopupMenu(), diff = CreatePopupMenu(), lives = CreatePopupMenu(), bonus = CreatePopupMenu(), size = CreatePopupMenu(),
          asp = CreatePopupMenu(), filt = CreatePopupMenu(), scan = CreatePopupMenu(), vol = CreatePopupMenu();
    AppendMenuA(f, MF_STRING, ID_RESET, "&Reset\tF3");
    AppendMenuA(f, MF_STRING, ID_PAUSE, "&Pause\tP");
    AppendMenuA(f, MF_SEPARATOR, 0, NULL);
    AppendMenuA(f, MF_STRING, ID_SAVE, "&Save state\tF5");
    AppendMenuA(f, MF_STRING, ID_LOAD, "&Load state\tF7");
    AppendMenuA(slot, MF_STRING, ID_SLOT1, "Slot 1"); AppendMenuA(slot, MF_STRING, ID_SLOT2, "Slot 2");
    AppendMenuA(slot, MF_STRING, ID_SLOT3, "Slot 3"); AppendMenuA(slot, MF_STRING, ID_SLOT4, "Slot 4");
    AppendMenuA(f, MF_POPUP, (UINT_PTR)slot, "State s&lot\tF6");
    AppendMenuA(f, MF_SEPARATOR, 0, NULL);
    AppendMenuA(f, MF_STRING, ID_EXIT, "E&xit\tEsc");
    AppendMenuA(g, MF_STRING, ID_QUICK, "&Quick start (coin + 1P)\tEnter");
    AppendMenuA(g, MF_STRING, ID_COIN, "Insert &coin\t5");
    AppendMenuA(g, MF_STRING, ID_START1, "Start &1 player\t1");
    AppendMenuA(g, MF_STRING, ID_START2, "Start &2 players\t2");
    AppendMenuA(g, MF_SEPARATOR, 0, NULL);
    AppendMenuA(diff, MF_STRING, ID_DIFF_EASY, "Easy"); AppendMenuA(diff, MF_STRING, ID_DIFF_NORMAL, "Medium");
    AppendMenuA(diff, MF_STRING, ID_DIFF_HARD, "Hard"); AppendMenuA(diff, MF_STRING, ID_DIFF_VHARD, "Hardest");
    AppendMenuA(lives, MF_STRING, ID_LIVES1, "2 lives"); AppendMenuA(lives, MF_STRING, ID_LIVES2, "3 lives"); AppendMenuA(lives, MF_STRING, ID_LIVES3, "4 lives");
    AppendMenuA(bonus, MF_STRING, ID_BONUS0, "30000 and every 60000"); AppendMenuA(bonus, MF_STRING, ID_BONUS1, "40000 and every 80000");
    AppendMenuA(bonus, MF_STRING, ID_BONUS2, "20000 only"); AppendMenuA(bonus, MF_STRING, ID_BONUS3, "40000 only");
    AppendMenuA(g, MF_POPUP, (UINT_PTR)diff, "&Difficulty (restarts)");
    AppendMenuA(g, MF_POPUP, (UINT_PTR)lives, "&Lives (restarts)");
    AppendMenuA(g, MF_POPUP, (UINT_PTR)bonus, "&Bonus life (restarts)");
    AppendMenuA(g, MF_STRING, ID_DEMOSND, "Demo &sounds (restarts)");
    AppendMenuA(g, MF_STRING, ID_EDGE, "&Enemies enter from the widescreen edge");
    AppendMenuA(g, MF_SEPARATOR, 0, NULL);
    AppendMenuA(g, MF_STRING, ID_REMAP, "&Remap controls...");
    AppendMenuA(g, MF_STRING, ID_REMAP_DEFAULT, "Reset controls to defaults");
    AppendMenuA(v, MF_STRING, ID_FULLSCREEN, "&Fullscreen\tF11");
    AppendMenuA(size, MF_STRING, ID_SIZE2, "2x"); AppendMenuA(size, MF_STRING, ID_SIZE3, "3x"); AppendMenuA(size, MF_STRING, ID_SIZE4, "4x");
    AppendMenuA(size, MF_STRING, ID_SIZE6, "6x"); AppendMenuA(size, MF_STRING, ID_SIZE8, "8x"); AppendMenuA(size, MF_STRING, ID_SIZE9, "9x (4K)");
    AppendMenuA(v, MF_POPUP, (UINT_PTR)size, "Window &size");
    AppendMenuA(asp, MF_STRING, ID_ASP43, "4:3 arcade monitor"); AppendMenuA(asp, MF_STRING, ID_ASPSQ, "Square pixels"); AppendMenuA(asp, MF_STRING, ID_ASPSTRETCH, "Stretch to window");
    AppendMenuA(v, MF_POPUP, (UINT_PTR)asp, "&Aspect ratio");
    AppendMenuA(v, MF_STRING, ID_WIDE, "&Widescreen - show more of the level\tF9");
    AppendMenuA(v, MF_STRING, ID_INTEGER, "&Integer scaling");
    AppendMenuA(filt, MF_STRING, ID_FILTER0, "Nearest (sharp pixels)"); AppendMenuA(filt, MF_STRING, ID_FILTER1, "Sharp bilinear");
    AppendMenuA(filt, MF_STRING, ID_FILTER2, "Smooth bilinear"); AppendMenuA(filt, MF_STRING, ID_FILTER3, "Smart upscale (EPX + bilinear)");
    AppendMenuA(v, MF_POPUP, (UINT_PTR)filt, "&Filter");
    AppendMenuA(scan, MF_STRING, ID_SCAN0, "Off"); AppendMenuA(scan, MF_STRING, ID_SCAN1, "Light"); AppendMenuA(scan, MF_STRING, ID_SCAN2, "Medium"); AppendMenuA(scan, MF_STRING, ID_SCAN3, "Heavy");
    AppendMenuA(v, MF_POPUP, (UINT_PTR)scan, "&Scanlines");
    AppendMenuA(v, MF_STRING, ID_MASK, "&Phosphor mask");
    AppendMenuA(v, MF_STRING, ID_GLOW, "&Glow");
    AppendMenuA(v, MF_SEPARATOR, 0, NULL);
    AppendMenuA(v, MF_STRING, ID_GPU, "Use &GPU (OpenGL) - next start");
    AppendMenuA(v, MF_STRING, ID_VSYNC, "&VSync");
    AppendMenuA(v, MF_STRING, ID_FPS, "Show F&PS\tF8");
    AppendMenuA(v, MF_STRING, ID_SHOT, "Screen&shot\tF12");
    AppendMenuA(snd, MF_STRING, ID_MUTE, "&Mute\tM");
    AppendMenuA(vol, MF_STRING, ID_VOL25, "25%"); AppendMenuA(vol, MF_STRING, ID_VOL50, "50%"); AppendMenuA(vol, MF_STRING, ID_VOL75, "75%"); AppendMenuA(vol, MF_STRING, ID_VOL100, "100%");
    AppendMenuA(snd, MF_POPUP, (UINT_PTR)vol, "&Volume");
    AppendMenuA(hlp, MF_STRING, ID_HELP, "&Controls\tF1");
    AppendMenuA(hlp, MF_STRING, ID_ABOUT, "&About");
    AppendMenuA(mb, MF_POPUP, (UINT_PTR)f, "&File"); AppendMenuA(mb, MF_POPUP, (UINT_PTR)g, "&Game");
    AppendMenuA(mb, MF_POPUP, (UINT_PTR)v, "&Video"); AppendMenuA(mb, MF_POPUP, (UINT_PTR)snd, "S&ound");
    AppendMenuA(mb, MF_POPUP, (UINT_PTR)hlp, "&Help");
    return mb;
}

/* ---------------------------------------------------------------- main */
static DWORD fps_t0; static int fps_n;
static void fps_tick(void) {
    fps_n++;
    DWORD now = GetTickCount();
    if (!fps_t0) fps_t0 = now;
    if (now - fps_t0 >= 1000) {
        if (cfg.showfps && title_timer <= 0) {
            char t[96]; snprintf(t, sizeof t, APP_TITLE " - %.1f fps [%s]  %d x 240", fps_n * 1000.0 / (now - fps_t0), gl_ok ? "GPU" : "CPU", cur_w);
            SetWindowTextA(hwnd, t);
        }
        fps_t0 = now; fps_n = 0;
    }
}
static void step_frame(void) {
    read_inputs();
    if (title_timer > 0 && --title_timer == 0) update_title();
    if ((++rw_frame & 1) == 0) rw_push();
    dd_run_frame(&dd);
    fps_tick();
}

static const DdRomEntry *rom(const char *name) {
    for (int i = 0; i < DD_ROM_COUNT; i++) if (!strcmp(dd_rom_table[i].name, name)) return &dd_rom_table[i];
    return NULL;
}

int WINAPI WinMain(HINSTANCE hi, HINSTANCE hprev, LPSTR cmd, int show) {
    (void)hprev; (void)cmd;
    typedef BOOL (WINAPI *SetDPIAware_t)(void);
    HMODULE u32 = GetModuleHandleA("user32.dll");
    SetDPIAware_t sda = u32 ? (SetDPIAware_t)GetProcAddress(u32, "SetProcessDPIAware") : NULL;
    if (sda) sda();
    timeBeginPeriod(1);

    static const char *mn[4] = { "21a-1-5.26", "21j-2-3.25", "21a-3.24", "21a-4.23" };
    static const char *sn[8] = { "21j-a", "21j-b", "21j-c", "21j-d", "21j-e", "21j-f", "21j-g", "21j-h" };
    static const char *tn[4] = { "21j-8", "21j-9", "21j-i", "21j-j" };
    DdRoms rm;
    for (int i = 0; i < 4; i++) rm.main[i] = rom(mn[i])->data;
    rm.sub = rom("21jm-0.ic55")->data; rm.sound = rom("21j-0-1")->data; rm.chars = rom("21j-5")->data;
    for (int i = 0; i < 8; i++) rm.sprites[i] = rom(sn[i])->data;
    for (int i = 0; i < 4; i++) rm.tiles[i] = rom(tn[i])->data;
    rm.adpcm[0] = rom("21j-6")->data; rm.adpcm[1] = rom("21j-7")->data;
    ini_load();
    dd_init(&dd, &rm);
    apply_dips(); dd_reset(&dd);
    rw_init();

    HMODULE xi = LoadLibraryA("xinput1_4.dll"); if (!xi) xi = LoadLibraryA("xinput1_3.dll"); if (!xi) xi = LoadLibraryA("xinput9_1_0.dll");
    if (xi) xinput_get = (XGetState_t)GetProcAddress(xi, "XInputGetState");

    WNDCLASSA wc = { 0 };
    wc.style = CS_OWNDC; wc.lpfnWndProc = wndproc; wc.hInstance = hi; wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.lpszClassName = "DDragon4KWnd"; wc.hIcon = LoadIconA(hi, MAKEINTRESOURCEA(1));
    if (!wc.hIcon) wc.hIcon = LoadIcon(NULL, IDI_APPLICATION);
    RegisterClassA(&wc);
    hmenu = build_menu();
    int ch = DD_H * cfg.scale, cw = cfg.aspect == 1 ? (cfg.wide ? ch * 16 / 9 : DD_W * cfg.scale) : ch * 4 / 3;
    RECT r = { 0, 0, cw, ch };
    AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, TRUE);
    hwnd = CreateWindowA("DDragon4KWnd", APP_TITLE, WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                         r.right - r.left, r.bottom - r.top, NULL, hmenu, hi, NULL);
    update_menu();
    if (cfg.gpu) {                    /* probe OpenGL on a throw-away window first so the real window stays GDI-clean on failure */
        WNDCLASSA pc = { 0 }; pc.style = CS_OWNDC; pc.lpfnWndProc = DefWindowProcA; pc.hInstance = hi; pc.lpszClassName = "DDragon4KProbe";
        RegisterClassA(&pc);
        HWND probe = CreateWindowA("DDragon4KProbe", "", WS_POPUP, 0, 0, 64, 64, NULL, NULL, hi, NULL);
        int ok = probe && gl_setup(probe);
        if (ok) gl_teardown(probe);
        if (probe) DestroyWindow(probe);
        if (ok) gl_setup(hwnd);
    }
    ShowWindow(hwnd, show); UpdateWindow(hwnd);

    audio_ok = audio_open();
    LARGE_INTEGER qf, qlast, qbase; QueryPerformanceFrequency(&qf); QueryPerformanceCounter(&qlast); qbase = qlast;
    double acc = 0.0, fdt = 1.0 / DD_FPS; long long fcount = 0;

    MSG msg;
    while (running) {
        while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) running = 0;
            TranslateMessage(&msg); DispatchMessageA(&msg);
        }
        if (!running) break;
        if (paused || IsIconic(hwnd)) { Sleep(20); QueryPerformanceCounter(&qlast); qbase = qlast; fcount = 0; continue; }
        int focused = (GetForegroundWindow() == hwnd);

        if (focused && key(VK_BACK)) {                         /* ---- rewind ---- */
            if (rw_pop()) { present(); set_msg("rewinding..."); }
            Sleep(30); QueryPerformanceCounter(&qlast); qbase = qlast; fcount = 0;
            continue;
        }
        if (focused && key(VK_TAB)) {                          /* ---- fast-forward (4x) ---- */
            LARGE_INTEGER now; QueryPerformanceCounter(&now);
            double elapsed = (double)(now.QuadPart - qbase.QuadPart) / (double)qf.QuadPart;
            if (fcount * fdt / 4.0 - elapsed > 0.03) { Sleep(2); continue; }
            for (int i = 0; i < 4; i++) { step_frame(); fcount++; }
            present();
            continue;
        }

        if (audio_ok) {
            int guard = 0, produced = 0;
            for (;;) {
                LARGE_INTEGER now; QueryPerformanceCounter(&now);
                double elapsed = (double)(now.QuadPart - qbase.QuadPart) / (double)qf.QuadPart;
                double ahead = fcount * fdt - elapsed;
                if (ahead < -0.5 || ahead > 1.0) { qbase = now; fcount = 0; ahead = 0; }      /* resync after drag / fast-forward */
                if (audio_inflight() >= 3 || guard++ >= NBUF || ahead > 0.06) break;
                step_frame(); audio_push(); fcount++; produced = 1;
            }
            if (produced) present();
            WaitForSingleObject(audio_evt, 6);
        } else {
            LARGE_INTEGER now; QueryPerformanceCounter(&now);
            acc += (double)(now.QuadPart - qlast.QuadPart) / (double)qf.QuadPart; qlast = now;
            if (acc > 0.25) acc = 0.25;
            if (acc >= fdt) { step_frame(); present(); acc -= fdt; } else Sleep(1);
        }
    }
    if (audio_ok) { waveOutReset(hwo); for (int i = 0; i < NBUF; i++) waveOutUnprepareHeader(hwo, &whdr[i], sizeof whdr[i]); waveOutClose(hwo); }
    ini_save();
    if (gl_ok) gl_teardown(hwnd);
    timeEndPeriod(1);
    return 0;
}
