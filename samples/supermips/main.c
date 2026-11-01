/*
 * SuperMips — Endless Climber
 *
 * A showcase application for VitaMipsSDK: all game logic, physics, procedural
 * level generation and audio synthesis run as bare-metal Allegrex (MIPS) code,
 * while rendering goes through real PSPSDK libpspgu and is translated to GXM
 * by the ARM-side GE service at native Vita resolution (960x544, 60 Hz).
 *
 * What this sample exercises:
 *   - GE / libpspgu at the Vita-extended 960x544 render target (FBW 960)
 *   - a single batched GU_SPRITES draw per layer, several hundred quads/frame
 *   - PSP alpha blending for trails, particles, glows and overlays
 *   - sceCtrl analog + digital input at frame rate
 *   - two pspaudiolib channels of MIPS-side software synthesis (SFX + music)
 *   - hardware FPU float math in the simulation
 *
 * It is an interactive title, not a bench: build the file-loading runner so the
 * application owns its lifetime (see samples/supermips/README.md). The runner's
 * exit chord is L + R + SELECT + START.
 */

#include <pspaudiolib.h>
#include <pspctrl.h>
#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <psputils.h>
#include <pspuser.h>

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <vitamips/display.h>
#include <vitamips/ge.h>
#include <vitamips/mips/audio.h>
#include <vitamips/mips/display.h>

PSP_MODULE_INFO("SuperMips", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

/* ------------------------------------------------------------------ */
/*  Diagnostic switches — keep until the dedicated extended render     */
/*  target (sdk ext_target) is validated on hardware.                  */
/* ------------------------------------------------------------------ */
#define DEBUG_SKIP_TRANSLUCENT 0
#define DEBUG_START_IN_PLAY 1 /* so an unattended capture shows play    */
/* Classic PSP 480x272 instead of the Vita-extended 960x544 target. Still the
   single variable that separates "my drawing is wrong" from "the extended
   render target path is wrong": an FBW below 960 makes the GE backend use the
   PSP-resolution render target instead. */
#define DEBUG_PSP_RESOLUTION 0

/* ================================================================== */
/*  Screen                                                             */
/*                                                                     */
/*  The game simulates and issues draw calls in VIEW units — the        */
/*  classic PSP 480x272 field the physics were tuned (and hardware-     */
/*  validated) on. quad() is the single point that scales view units    */
/*  to the actual framebuffer, so switching resolution changes nothing  */
/*  about game feel: at 960x544 the same run renders natively sharp     */
/*  with sub-pixel motion instead of a 2x upscale.                      */
/* ================================================================== */
#if DEBUG_PSP_RESOLUTION
#define SCREEN_W 480
#define SCREEN_H 272
#define FBW 512 /* PSP framebuffers are 512-pixel aligned              */
#else
#define SCREEN_W 960
#define SCREEN_H 544
#define FBW 960 /* 960+ is what selects the extended target            */
#endif
#define VIEW_W 480
#define VIEW_H 272
#define SCALE ((float)SCREEN_W / (float)VIEW_W)
#define PSM GU_PSM_8888
/* TRANSFORM_2D keeps the PSP's 16-bit screen-space Z; mid-range is the
   convention the GU primitive samples use. */
#define QZ 32768.0f

/* ================================================================== */
/*  Tuning — every value here is a feel decision, kept in one block     */
/*  All in view units; hardware-validated at 480x272 and unchanged by   */
/*  the output resolution.                                              */
/* ================================================================== */
#define GRAVITY 0.62f
#define TERMINAL_VY -17.0f
#define JUMP_VY 13.4f
#define JUMP_CUT 6.2f  /* releasing X early clamps rise to this        */
#define SPRING_VY 20.5f
#define RUN_ACCEL 1.35f
#define RUN_MAX 7.6f
#define FRICTION_GROUND 0.80f
#define FRICTION_AIR 0.94f
#define COYOTE_FRAMES 6
#define BUFFER_FRAMES 6

#define PLAYER_W 30.0f
#define PLAYER_H 34.0f

#define PLATFORM_COUNT 26
#define PLATFORM_MIN_W 90.0f
#define PLATFORM_MAX_W 210.0f
#define PLATFORM_THICK 16.0f
#define GAP_MIN 78.0f
#define GAP_MAX 116.0f

#define PARTICLE_COUNT 64
#define TRAIL_COUNT 6
#define STAR_COUNT 40
#define TOWER_COUNT 9
#define TOWER_NEAR_COUNT 6

/* Camera pressure: the view floor creeps upward and accelerates with height,
   so the run has to end. */
#define RISE_BASE 0.22f
#define RISE_GAIN 0.00016f
#define RISE_MAX 2.6f

/* ================================================================== */
/*  Deterministic PRNG — xorshift32, no libc dependency                */
/* ================================================================== */
static uint32_t rng_state = 0x1a2b3c4du;

static uint32_t rnd(void)
{
    uint32_t x = rng_state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    rng_state = x;
    return x;
}

/* Uniform float in [0,1). */
static float rndf(void) { return (float)(rnd() >> 8) * (1.0f / 16777216.0f); }

/* Uniform float in [lo,hi). */
static float rndr(float lo, float hi) { return lo + rndf() * (hi - lo); }

/* ================================================================== */
/*  Colour helpers — ABGR8888, which is what GU_COLOR_8888 expects      */
/* ================================================================== */
static int clamp8(int v)
{
    if (v < 0)
        return 0;
    if (v > 255)
        return 255;
    return v;
}

static uint32_t abgr(int r, int g, int b, int a)
{
    return ((uint32_t)clamp8(a) << 24) | ((uint32_t)clamp8(b) << 16) |
           ((uint32_t)clamp8(g) << 8) | (uint32_t)clamp8(r);
}

/* Replace the alpha of an existing colour. */
static uint32_t with_alpha(uint32_t c, int a)
{
    return (c & 0x00ffffffu) | ((uint32_t)clamp8(a) << 24);
}

/* Scale RGB, keep alpha — used for shaded top/bottom faces. */
static uint32_t shade(uint32_t c, float k)
{
    int r = (int)((float)(c & 0xffu) * k);
    int g = (int)((float)((c >> 8) & 0xffu) * k);
    int b = (int)((float)((c >> 16) & 0xffu) * k);
    return abgr(r, g, b, (int)((c >> 24) & 0xffu));
}

static uint32_t lerp_color(uint32_t a, uint32_t b, float t)
{
    int ar = a & 0xffu, ag = (a >> 8) & 0xffu, ab = (a >> 16) & 0xffu;
    int br = b & 0xffu, bg = (b >> 8) & 0xffu, bb = (b >> 16) & 0xffu;
    return abgr(ar + (int)((float)(br - ar) * t),
                ag + (int)((float)(bg - ag) * t),
                ab + (int)((float)(bb - ab) * t), 255);
}

/* Hue sweep for procedural platform colours. h in degrees. */
static uint32_t hue(float h, float sat, float val)
{
    float hi = fmodf(h / 60.0f, 6.0f);
    int i = (int)hi;
    float f = hi - (float)i;
    float p = val * (1.0f - sat);
    float q = val * (1.0f - sat * f);
    float t = val * (1.0f - sat * (1.0f - f));
    float r, g, b;
    switch (i)
    {
    case 0: r = val; g = t; b = p; break;
    case 1: r = q; g = val; b = p; break;
    case 2: r = p; g = val; b = t; break;
    case 3: r = p; g = q; b = val; break;
    case 4: r = t; g = p; b = val; break;
    default: r = val; g = p; b = q; break;
    }
    return abgr((int)(r * 255.0f), (int)(g * 255.0f), (int)(b * 255.0f), 255);
}

/* ================================================================== */
/*  Quad batcher                                                       */
/*                                                                     */
/*  Every visual in this game is an axis-aligned rectangle, which is    */
/*  exactly what the PSP's GU_SPRITES primitive draws: two vertices per */
/*  quad instead of four. The whole layer is accumulated into one array */
/*  and submitted as a single sceGuDrawArray, so a frame of ~600 quads  */
/*  costs the GE one PRIM command rather than 600.                      */
/* ================================================================== */
/*
 * Hard budget, and the most important constraint in this file.
 *
 * The ARM GE backend stages lowered vertices in a fenced arena of
 * VITAMIPS_GXM_GE_VERTEX_CAPACITY (4096) vertices. A GU_SPRITES quad lowers to
 * 6 vertices, so a single scene holds 4096/6 = 682 quads. Exceeding that makes
 * the backend retire the scene mid-frame and rotate to the next arena, and the
 * reopened scene does not bring the already-rendered colour contents with it -
 * on screen that reads as half the frame replaced by garbage, with the split
 * moving as the quad count changes.
 *
 * So: stay under one arena's worth, every frame, and measure it rather than
 * estimate it (see quad_high_water in the heartbeat log).
 */
#define QUAD_BUDGET 682
#define MAX_QUADS QUAD_BUDGET
static VitaMipsGeVertexBasic2D quads[MAX_QUADS * 2] __attribute__((aligned(16)));
/* sceGuDrawArray hands the batch to the GE at once, not at sceGuFinish, so its
   vertices must reach memory before that call (see flush_quads). The write
   cursor still advances for the whole frame: the batches are separate ranges
   of one buffer and it is only rewound in begin_frame_quads. */
static uint32_t build_us, sync_us, vblank_us;
static int quad_write;
static int quad_batch_start;
/* Measured, not estimated: the heartbeat prints these so a frame that would
   overrun the arena is visible in the hardware log instead of on screen. */
static int quad_high_water;
static uint32_t quad_dropped;

/* Screen shake, applied once here so no call site has to know about it. */
static float shake_x, shake_y;

/* x/y/w/h in view units; this is the one place they meet the framebuffer. */
static void quad(float x, float y, float w, float h, uint32_t color)
{
    VitaMipsGeVertexBasic2D *v;
    if (w <= 0.0f || h <= 0.0f)
        return;
    if (quad_write >= MAX_QUADS)
    {
        quad_dropped++;
        return;
    }
    x += shake_x;
    y += shake_y;
    /* Cheap reject: the GE would scissor these away anyway, but not
       submitting them keeps the batch small. */
    if (x + w <= 0.0f || x >= (float)VIEW_W || y + h <= 0.0f ||
        y >= (float)VIEW_H)
        return;
    v = &quads[quad_write++ * 2];
    v[0].color = color;
    v[0].x = x * SCALE;
    v[0].y = y * SCALE;
    v[0].z = QZ;
    v[1].color = color;
    v[1].x = (x + w) * SCALE;
    v[1].y = (y + h) * SCALE;
    v[1].z = QZ;
}

static void begin_frame_quads(void)
{
    if (quad_write > quad_high_water)
        quad_high_water = quad_write;
    quad_write = 0;
    quad_batch_start = 0;
}

static void flush_quads(void)
{
    int count = quad_write - quad_batch_start;
    if (count <= 0)
        return;
    /* The GE reads these vertices as soon as the draw is submitted, so the
       CPU's dirty lines have to be written back first. Doing it any later
       draws stale vertices from an earlier frame. */
    sceKernelDcacheWritebackRange(&quads[quad_batch_start * 2],
                                  (unsigned int)count * 2u * sizeof(quads[0]));
    sceGuDrawArray(GU_SPRITES,
                   GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D,
                   count * 2, NULL, &quads[quad_batch_start * 2]);
    quad_batch_start = quad_write;
}

/* ================================================================== */
/*  5x7 bitmap font                                                    */
/* ================================================================== */
#define GLYPH_W 5
#define GLYPH_H 7

static const uint8_t font5x7[][GLYPH_H] = {
    /* A */ {0x0e, 0x11, 0x11, 0x1f, 0x11, 0x11, 0x11},
    /* B */ {0x1e, 0x11, 0x11, 0x1e, 0x11, 0x11, 0x1e},
    /* C */ {0x0e, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0e},
    /* D */ {0x1e, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1e},
    /* E */ {0x1f, 0x10, 0x10, 0x1e, 0x10, 0x10, 0x1f},
    /* F */ {0x1f, 0x10, 0x10, 0x1e, 0x10, 0x10, 0x10},
    /* G */ {0x0e, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0e},
    /* H */ {0x11, 0x11, 0x11, 0x1f, 0x11, 0x11, 0x11},
    /* I */ {0x1f, 0x04, 0x04, 0x04, 0x04, 0x04, 0x1f},
    /* J */ {0x07, 0x02, 0x02, 0x02, 0x02, 0x12, 0x0c},
    /* K */ {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11},
    /* L */ {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1f},
    /* M */ {0x11, 0x1b, 0x15, 0x15, 0x11, 0x11, 0x11},
    /* N */ {0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11},
    /* O */ {0x0e, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0e},
    /* P */ {0x1e, 0x11, 0x11, 0x1e, 0x10, 0x10, 0x10},
    /* Q */ {0x0e, 0x11, 0x11, 0x11, 0x15, 0x13, 0x0d},
    /* R */ {0x1e, 0x11, 0x11, 0x1e, 0x14, 0x12, 0x11},
    /* S */ {0x0f, 0x10, 0x10, 0x0e, 0x01, 0x01, 0x1e},
    /* T */ {0x1f, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04},
    /* U */ {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0e},
    /* V */ {0x11, 0x11, 0x11, 0x11, 0x11, 0x0a, 0x04},
    /* W */ {0x11, 0x11, 0x11, 0x15, 0x15, 0x1b, 0x11},
    /* X */ {0x11, 0x11, 0x0a, 0x04, 0x0a, 0x11, 0x11},
    /* Y */ {0x11, 0x11, 0x0a, 0x04, 0x04, 0x04, 0x04},
    /* Z */ {0x1f, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1f},
    /* 0 */ {0x0e, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0e},
    /* 1 */ {0x04, 0x0c, 0x04, 0x04, 0x04, 0x04, 0x0e},
    /* 2 */ {0x0e, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1f},
    /* 3 */ {0x1f, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0e},
    /* 4 */ {0x02, 0x06, 0x0a, 0x12, 0x1f, 0x02, 0x02},
    /* 5 */ {0x1f, 0x10, 0x1e, 0x01, 0x01, 0x11, 0x0e},
    /* 6 */ {0x06, 0x08, 0x10, 0x1e, 0x11, 0x11, 0x0e},
    /* 7 */ {0x1f, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08},
    /* 8 */ {0x0e, 0x11, 0x11, 0x0e, 0x11, 0x11, 0x0e},
    /* 9 */ {0x0e, 0x11, 0x11, 0x0f, 0x01, 0x02, 0x0c},
    /* space */ {0, 0, 0, 0, 0, 0, 0},
    /* :     */ {0x00, 0x04, 0x00, 0x00, 0x04, 0x00, 0x00},
    /* -     */ {0x00, 0x00, 0x00, 0x1f, 0x00, 0x00, 0x00},
    /* !     */ {0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04},
    /* .     */ {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04},
    /* +     */ {0x00, 0x04, 0x04, 0x1f, 0x04, 0x04, 0x00},
};

#define GLYPH_SPACE 36
#define GLYPH_COLON 37
#define GLYPH_DASH 38
#define GLYPH_BANG 39
#define GLYPH_DOT 40
#define GLYPH_PLUS 41
#define GLYPH_NONE 255

static uint8_t glyph_index(char c)
{
    if (c >= 'A' && c <= 'Z') return (uint8_t)(c - 'A');
    if (c >= 'a' && c <= 'z') return (uint8_t)(c - 'a');
    if (c >= '0' && c <= '9') return (uint8_t)(26 + (c - '0'));
    switch (c)
    {
    case ' ': return GLYPH_SPACE;
    case ':': return GLYPH_COLON;
    case '-': return GLYPH_DASH;
    case '!': return GLYPH_BANG;
    case '.': return GLYPH_DOT;
    case '+': return GLYPH_PLUS;
    default: return GLYPH_NONE;
    }
}

/* Pixel size `px`; one quad per set bit. Returns the advance in pixels. */
static float text_width(const char *s, float px)
{
    float n = 0.0f;
    while (*s++)
        n += 1.0f;
    return n * (float)(GLYPH_W + 1) * px - px;
}

/* One quad per vertical run of set pixels rather than one per pixel. This font
   is mostly vertical strokes, so it roughly halves the quad cost of text -
   which matters because text is by far the biggest consumer of the per-frame
   quad budget. */
static void draw_text(const char *s, float x, float y, float px, uint32_t color)
{
    for (; *s; s++)
    {
        uint8_t gi = glyph_index(*s);
        if (gi != GLYPH_NONE && gi != GLYPH_SPACE)
        {
            int col;
            for (col = 0; col < GLYPH_W; col++)
            {
                uint8_t mask = (uint8_t)(0x10u >> col);
                int row = 0;
                while (row < GLYPH_H)
                {
                    if (font5x7[gi][row] & mask)
                    {
                        int run = 1;
                        while (row + run < GLYPH_H &&
                               (font5x7[gi][row + run] & mask))
                            run++;
                        quad(x + (float)col * px, y + (float)row * px, px,
                             (float)run * px, color);
                        row += run;
                    }
                    else
                    {
                        row++;
                    }
                }
            }
        }
        x += (float)(GLYPH_W + 1) * px;
    }
}

static void draw_text_centered(const char *s, float cx, float y, float px,
                               uint32_t color)
{
    draw_text(s, cx - text_width(s, px) * 0.5f, y, px, color);
}

/* Unsigned decimal into a caller buffer, no printf in the render path. */
static void utoa_pad(uint32_t value, char *out, int pad)
{
    char tmp[12];
    int n = 0;
    int i;
    do
    {
        tmp[n++] = (char)('0' + (value % 10u));
        value /= 10u;
    } while (value != 0u && n < 11);
    while (n < pad)
        tmp[n++] = '0';
    for (i = 0; i < n; i++)
        out[i] = tmp[n - 1 - i];
    out[n] = '\0';
}

/* ================================================================== */
/*  Audio — two pspaudiolib channels of MIPS-side synthesis            */
/*                                                                     */
/*  Channel 0 mixes short SFX voices, channel 1 runs a chiptune bed    */
/*  whose tempo rises with altitude. Everything is generated from phase */
/*  accumulators and an LCG; no sinf in the callbacks, so the audio     */
/*  thread stays cheap and never depends on VFPU state.                 */
/* ================================================================== */
#define SFX_VOICES 6
#define SAMPLE_RATE 44100.0f

enum
{
    SFX_JUMP = 0,
    SFX_LAND,
    SFX_SPRING,
    SFX_CRUMBLE,
    SFX_DEATH,
    SFX_MILESTONE
};

typedef struct
{
    int active;
    int kind;
    float phase;   /* 0..1 saw used to derive square/triangle       */
    float step;    /* phase increment per sample                    */
    float sweep;   /* multiplicative step change per sample         */
    float amp;     /* current envelope                              */
    float decay;   /* envelope multiplier per sample                */
    uint32_t noise;/* LCG state for noisy voices                    */
} SfxVoice;

static SfxVoice sfx_voices[SFX_VOICES];
/* Written by the game thread, read by the audio callback. Each voice is
   claimed by flipping `active` last, so a partially written voice is never
   observed as playable. */
static volatile int sfx_request[SFX_VOICES];

static void sfx_play(int kind)
{
    int i;
    for (i = 0; i < SFX_VOICES; i++)
    {
        if (sfx_voices[i].active)
            continue;
        sfx_voices[i].kind = kind;
        sfx_voices[i].phase = 0.0f;
        sfx_voices[i].noise = 0x2545f491u + (uint32_t)kind * 7919u;
        switch (kind)
        {
        case SFX_JUMP:
            sfx_voices[i].step = 330.0f / SAMPLE_RATE;
            sfx_voices[i].sweep = 1.000035f;
            sfx_voices[i].amp = 0.26f;
            sfx_voices[i].decay = 0.99988f;
            break;
        case SFX_LAND:
            sfx_voices[i].step = 150.0f / SAMPLE_RATE;
            sfx_voices[i].sweep = 0.99993f;
            sfx_voices[i].amp = 0.30f;
            sfx_voices[i].decay = 0.99975f;
            break;
        case SFX_SPRING:
            sfx_voices[i].step = 260.0f / SAMPLE_RATE;
            sfx_voices[i].sweep = 1.00009f;
            sfx_voices[i].amp = 0.30f;
            sfx_voices[i].decay = 0.99985f;
            break;
        case SFX_CRUMBLE:
            sfx_voices[i].step = 90.0f / SAMPLE_RATE;
            sfx_voices[i].sweep = 0.99990f;
            sfx_voices[i].amp = 0.22f;
            sfx_voices[i].decay = 0.99970f;
            break;
        case SFX_DEATH:
            sfx_voices[i].step = 420.0f / SAMPLE_RATE;
            sfx_voices[i].sweep = 0.99988f;
            sfx_voices[i].amp = 0.34f;
            sfx_voices[i].decay = 0.99991f;
            break;
        default: /* SFX_MILESTONE */
            sfx_voices[i].step = 880.0f / SAMPLE_RATE;
            sfx_voices[i].sweep = 1.00004f;
            sfx_voices[i].amp = 0.20f;
            sfx_voices[i].decay = 0.99980f;
            break;
        }
        sfx_request[i] = 1;
        return;
    }
}

static void render_sfx(void *buffer, unsigned int frames, void *data)
{
    int16_t *pcm = (int16_t *)buffer;
    unsigned int i;
    int v;
    (void)data;
    for (v = 0; v < SFX_VOICES; v++)
    {
        if (sfx_request[v])
        {
            sfx_request[v] = 0;
            sfx_voices[v].active = 1;
        }
    }
    for (i = 0; i < frames; i++)
    {
        float mix = 0.0f;
        for (v = 0; v < SFX_VOICES; v++)
        {
            SfxVoice *s = &sfx_voices[v];
            float sample;
            if (!s->active)
                continue;
            s->phase += s->step;
            if (s->phase >= 1.0f)
                s->phase -= 1.0f;
            s->step *= s->sweep;
            if (s->kind == SFX_LAND || s->kind == SFX_CRUMBLE)
            {
                /* Percussive: band-limited-ish noise gated by the phase. */
                s->noise = s->noise * 1664525u + 1013904223u;
                sample = (float)(int32_t)(s->noise >> 16) * (1.0f / 32768.0f) -
                         1.0f;
                sample *= s->phase < 0.5f ? 1.0f : 0.35f;
            }
            else if (s->kind == SFX_MILESTONE)
            {
                /* Triangle: softer than a square for the reward blip. */
                sample = s->phase < 0.5f ? (s->phase * 4.0f - 1.0f)
                                         : (3.0f - s->phase * 4.0f);
            }
            else
            {
                sample = s->phase < 0.5f ? 1.0f : -1.0f;
            }
            mix += sample * s->amp;
            s->amp *= s->decay;
            if (s->amp < 0.0015f)
                s->active = 0;
        }
        if (mix > 1.0f) mix = 1.0f;
        if (mix < -1.0f) mix = -1.0f;
        {
            int16_t out = (int16_t)(mix * 26000.0f);
            pcm[i * 2] = out;
            pcm[i * 2 + 1] = out;
        }
    }
}

/* A-minor pentatonic; a 16-step lead pattern over a 4-step bass root. */
static const float scale_hz[8] = {
    220.00f, 261.63f, 293.66f, 329.63f, 392.00f, 440.00f, 523.25f, 659.25f
};
static const uint8_t lead_pattern[16] = {
    5, 7, 6, 4, 5, 3, 4, 2, 5, 7, 6, 7, 5, 4, 3, 1
};
static const float bass_hz[4] = {110.00f, 130.81f, 98.00f, 146.83f};

static volatile int music_enabled = 1;
/* Set by the game thread from altitude; read by the audio callback. */
static volatile float music_rate = 1.0f;

static void render_music(void *buffer, unsigned int frames, void *data)
{
    static int step;
    static int step_samples_left;
    static float lead_phase, lead_step, lead_amp;
    static float bass_phase, bass_step;
    int16_t *pcm = (int16_t *)buffer;
    unsigned int i;
    (void)data;
    if (!music_enabled)
    {
        memset(pcm, 0, frames * 2u * sizeof(int16_t));
        return;
    }
    for (i = 0; i < frames; i++)
    {
        float lead, bass, mix;
        if (step_samples_left <= 0)
        {
            float rate = music_rate;
            if (rate < 1.0f) rate = 1.0f;
            if (rate > 1.8f) rate = 1.8f;
            step_samples_left = (int)(5512.0f / rate);
            lead_step = scale_hz[lead_pattern[step & 15] & 7] / SAMPLE_RATE;
            lead_amp = 0.17f;
            if ((step & 3) == 0)
                bass_step = bass_hz[(step >> 2) & 3] / SAMPLE_RATE;
            step++;
        }
        step_samples_left--;

        lead_phase += lead_step;
        if (lead_phase >= 1.0f)
            lead_phase -= 1.0f;
        /* 25% duty square reads as a classic chip lead. */
        lead = lead_phase < 0.25f ? 1.0f : -1.0f;
        lead *= lead_amp;
        lead_amp *= 0.99993f;

        bass_phase += bass_step;
        if (bass_phase >= 1.0f)
            bass_phase -= 1.0f;
        /* Triangle bass keeps the low end from masking the SFX channel. */
        bass = bass_phase < 0.5f ? (bass_phase * 4.0f - 1.0f)
                                 : (3.0f - bass_phase * 4.0f);
        bass *= 0.13f;

        mix = lead + bass;
        if (mix > 1.0f) mix = 1.0f;
        if (mix < -1.0f) mix = -1.0f;
        {
            int16_t out = (int16_t)(mix * 20000.0f);
            pcm[i * 2] = out;
            pcm[i * 2 + 1] = out;
        }
    }
}

/* ================================================================== */
/*  World                                                              */
/*                                                                     */
/*  World Y grows UPWARD and is measured in view pixels of altitude;    */
/*  the camera stores the altitude of the bottom view row. View Y is    */
/*  derived in one place, world_to_view_y.                              */
/* ================================================================== */
enum
{
    PLAT_NORMAL = 0,
    PLAT_MOVER,
    PLAT_CRUMBLE,
    PLAT_SPRING
};

typedef struct
{
    float x, y;     /* x left edge, y top surface altitude            */
    float w;
    int type;
    uint32_t color;
    /* Movers */
    float origin_x, range, speed, phase;
    /* Crumblers: >0 once stepped on, counts down to removal */
    int fuse;
    int alive;
} Platform;

typedef struct
{
    float x, y, vx, vy;
    float life, life_max;
    float size;
    uint32_t color;
} Particle;

typedef struct
{
    float x, y;
    float scale;
} Trail;

typedef struct
{
    float x, y;      /* view-space seed; y wraps with parallax        */
    float speed;     /* parallax factor                               */
    float size;
    int bright;
} Star;

typedef struct
{
    float x, w, h;
    float speed;
    uint32_t color;
    uint32_t seed;   /* lit-window pattern for the near layer         */
} Tower;

static Platform platforms[PLATFORM_COUNT];
static Particle particles[PARTICLE_COUNT];
static Trail trail[TRAIL_COUNT];
static Star stars[STAR_COUNT];
static Tower towers[TOWER_COUNT];
static Tower near_towers[TOWER_NEAR_COUNT];
static int trail_head;

/* Player */
static float px_, py_;   /* x left edge, y foot altitude              */
static float pvx, pvy;
static int on_ground;
static int coyote, jump_buffer;
static int facing = 1;
static float squash = 1.0f;  /* >1 tall, <1 wide; eases back to 1     */

/* Camera / progression */
static float cam_y;         /* altitude of the bottom view row        */
static float highest_y;     /* best altitude reached this run         */
static uint32_t score, best_score;
static int combo, best_combo;
static float rise_speed;
static float next_spawn_y;  /* altitude for the next generated platform */
static int milestone;

/* Presentation */
static float flash;         /* white landing/spring flash             */
static float death_fade;
static uint32_t frame_count;
static uint32_t run_frames;
static float combo_pulse = 1.0f; /* combo text pops on every landing  */
static float popup_life;    /* milestone "N!" toast, 1 -> 0           */
static char popup_text[12];
/* One shooting star at a time is plenty; it is set dressing. */
static float ss_x, ss_y, ss_vx, ss_vy;
static int ss_life;

enum
{
    ST_TITLE = 0,
    ST_PLAY,
    ST_DEAD
};
static int state = ST_TITLE;

static float world_to_view_y(float world_y)
{
    return (float)VIEW_H - (world_y - cam_y);
}

/* ------------------------------------------------------------------ */
/*  Particles                                                          */
/* ------------------------------------------------------------------ */
static void spawn_particle(float x, float y, float vx, float vy, float life,
                           float size, uint32_t color)
{
    int i;
    for (i = 0; i < PARTICLE_COUNT; i++)
    {
        if (particles[i].life > 0.0f)
            continue;
        particles[i].x = x;
        particles[i].y = y;
        particles[i].vx = vx;
        particles[i].vy = vy;
        particles[i].life = life;
        particles[i].life_max = life;
        particles[i].size = size;
        particles[i].color = color;
        return;
    }
}

static void burst(float x, float y, int n, float spread, uint32_t color)
{
    int i;
    for (i = 0; i < n; i++)
        spawn_particle(x, y, rndr(-spread, spread), rndr(0.5f, spread),
                       rndr(14.0f, 30.0f), rndr(2.0f, 5.0f), color);
}

/* ------------------------------------------------------------------ */
/*  Level generation                                                   */
/*                                                                     */
/*  Platforms live in a recycled pool. Reachability is the invariant:   */
/*  the vertical gap never exceeds what JUMP_VY clears, and the         */
/*  horizontal step is bounded by the run speed over the airtime.       */
/* ------------------------------------------------------------------ */
static float last_spawn_x = (float)VIEW_W * 0.5f;

static void spawn_platform(int idx, float y)
{
    Platform *p = &platforms[idx];
    float difficulty = highest_y * 0.00035f;
    float w;
    float roll;
    if (difficulty > 1.0f)
        difficulty = 1.0f;

    w = rndr(PLATFORM_MAX_W - (PLATFORM_MAX_W - PLATFORM_MIN_W) * difficulty,
             PLATFORM_MAX_W);
    /* Bounded horizontal step keeps the next platform reachable. */
    {
        float reach = 250.0f;
        float lo = last_spawn_x - reach;
        float hi = last_spawn_x + reach;
        if (lo < 0.0f) lo = 0.0f;
        if (hi > (float)VIEW_W - w) hi = (float)VIEW_W - w;
        if (hi < lo) hi = lo;
        p->x = rndr(lo, hi + 1.0f);
    }
    p->y = y;
    p->w = w;
    p->fuse = 0;
    p->alive = 1;
    p->origin_x = p->x;
    p->range = 0.0f;
    p->speed = 0.0f;
    p->phase = rndf() * 6.2831853f;

    roll = rndf();
    if (difficulty > 0.15f && roll < 0.16f * difficulty + 0.04f)
    {
        p->type = PLAT_MOVER;
        p->range = rndr(60.0f, 140.0f);
        p->speed = rndr(0.010f, 0.022f);
        if (p->origin_x - p->range < 0.0f)
            p->origin_x = p->range;
        if (p->origin_x + p->range > (float)VIEW_W - w)
            p->origin_x = (float)VIEW_W - w - p->range;
        p->color = hue(196.0f, 0.55f, 0.92f);
    }
    else if (difficulty > 0.25f && roll < 0.34f)
    {
        p->type = PLAT_CRUMBLE;
        p->color = hue(18.0f, 0.60f, 0.80f);
    }
    else if (roll > 0.93f)
    {
        p->type = PLAT_SPRING;
        p->color = hue(140.0f, 0.65f, 0.90f);
    }
    else
    {
        p->type = PLAT_NORMAL;
        p->color = hue(fmodf(y * 0.09f, 360.0f), 0.42f, 0.86f);
    }
    last_spawn_x = p->x;
}

static void generate_ahead(void)
{
    int i;
    float ceiling = cam_y + (float)VIEW_H + 260.0f;
    while (next_spawn_y < ceiling)
    {
        for (i = 0; i < PLATFORM_COUNT; i++)
        {
            Platform *p = &platforms[i];
            /* Reuse any slot that has scrolled below the view. */
            if (p->alive && p->y > cam_y - 80.0f)
                continue;
            spawn_platform(i, next_spawn_y);
            next_spawn_y += rndr(GAP_MIN, GAP_MAX);
            break;
        }
        if (i == PLATFORM_COUNT)
            break; /* pool full — try again next frame */
    }
}

/* ------------------------------------------------------------------ */
/*  Backdrop                                                           */
/* ------------------------------------------------------------------ */
static void init_backdrop(void)
{
    int i;
    for (i = 0; i < STAR_COUNT; i++)
    {
        stars[i].x = rndf() * (float)VIEW_W;
        stars[i].y = rndf() * (float)VIEW_H;
        stars[i].speed = rndr(0.05f, 0.30f);
        stars[i].size = rndr(1.0f, 3.0f);
        stars[i].bright = (int)rndr(90.0f, 230.0f);
    }
    for (i = 0; i < TOWER_COUNT; i++)
    {
        towers[i].x = rndf() * (float)VIEW_W;
        towers[i].w = rndr(50.0f, 130.0f);
        towers[i].h = rndr(120.0f, 380.0f);
        towers[i].speed = rndr(0.10f, 0.26f);
        towers[i].color = abgr(20, 22, 42, 255);
        towers[i].seed = rnd();
    }
    /* Nearer, slightly lit layer between the far silhouettes and the
       playfield: scrolls faster, carries a few lit windows. Two layers of
       parallax is what sells the height of the climb. */
    for (i = 0; i < TOWER_NEAR_COUNT; i++)
    {
        near_towers[i].x = rndf() * (float)VIEW_W;
        near_towers[i].w = rndr(36.0f, 84.0f);
        near_towers[i].h = rndr(90.0f, 250.0f);
        near_towers[i].speed = rndr(0.32f, 0.48f);
        near_towers[i].color = abgr(31, 34, 60, 255);
        near_towers[i].seed = rnd();
    }
}

/* ------------------------------------------------------------------ */
/*  Reset                                                              */
/* ------------------------------------------------------------------ */
static void reset_run(void)
{
    int i;
    for (i = 0; i < PLATFORM_COUNT; i++)
        platforms[i].alive = 0;
    for (i = 0; i < PARTICLE_COUNT; i++)
        particles[i].life = 0.0f;

    cam_y = 0.0f;
    /* Ground slab: platform 0 is the full-width floor the run starts on. */
    platforms[0].x = 0.0f;
    platforms[0].y = 90.0f;
    platforms[0].w = (float)VIEW_W;
    platforms[0].type = PLAT_NORMAL;
    platforms[0].color = abgr(58, 96, 74, 255);
    platforms[0].alive = 1;
    platforms[0].fuse = 0;
    platforms[0].range = 0.0f;

    last_spawn_x = (float)VIEW_W * 0.5f - 80.0f;
    next_spawn_y = 90.0f + GAP_MIN;
    generate_ahead();

    px_ = (float)VIEW_W * 0.5f - PLAYER_W * 0.5f;
    py_ = 90.0f;
    pvx = 0.0f;
    pvy = 0.0f;
    on_ground = 1;
    coyote = 0;
    jump_buffer = 0;
    squash = 1.0f;
    facing = 1;

    highest_y = py_;
    score = 0;
    combo = 0;
    rise_speed = 0.0f;
    milestone = 0;
    flash = 0.0f;
    death_fade = 0.0f;
    shake_x = 0.0f;
    shake_y = 0.0f;
    run_frames = 0;
    combo_pulse = 1.0f;
    popup_life = 0.0f;
    for (i = 0; i < TRAIL_COUNT; i++)
    {
        trail[i].x = px_;
        trail[i].y = py_;
        trail[i].scale = 1.0f;
    }
}

/* ------------------------------------------------------------------ */
/*  Simulation                                                         */
/* ------------------------------------------------------------------ */
static SceCtrlData pad;
static uint32_t prev_buttons;

static void update_play(void)
{
    float axis = 0.0f;
    int i;
    float prev_foot = py_;
    int jump_held = (pad.Buttons & PSP_CTRL_CROSS) != 0;
    int jump_pressed = jump_held && !(prev_buttons & PSP_CTRL_CROSS);

    run_frames++;

    /* ---- input: d-pad wins, analog otherwise (dead zone 32) ---- */
    if (pad.Buttons & PSP_CTRL_LEFT)
        axis = -1.0f;
    else if (pad.Buttons & PSP_CTRL_RIGHT)
        axis = 1.0f;
    else
    {
        int lx = (int)pad.Lx - 128;
        if (lx > 32 || lx < -32)
            axis = (float)lx / 112.0f;
        if (axis > 1.0f) axis = 1.0f;
        if (axis < -1.0f) axis = -1.0f;
    }

    /* ---- horizontal ---- */
    if (axis != 0.0f)
    {
        pvx += axis * RUN_ACCEL;
        facing = axis < 0.0f ? -1 : 1;
    }
    else
    {
        pvx *= on_ground ? FRICTION_GROUND : FRICTION_AIR;
        if (pvx > -0.05f && pvx < 0.05f)
            pvx = 0.0f;
    }
    if (pvx > RUN_MAX) pvx = RUN_MAX;
    if (pvx < -RUN_MAX) pvx = -RUN_MAX;
    px_ += pvx;

    /* Toroidal screen: leaving one side re-enters the other. */
    if (px_ + PLAYER_W < 0.0f)
        px_ = (float)VIEW_W;
    else if (px_ > (float)VIEW_W)
        px_ = -PLAYER_W;

    /* ---- jump: coyote time + input buffering ---- */
    if (jump_pressed)
        jump_buffer = BUFFER_FRAMES;
    else if (jump_buffer > 0)
        jump_buffer--;
    if (on_ground)
        coyote = COYOTE_FRAMES;
    else if (coyote > 0)
        coyote--;

    if (jump_buffer > 0 && coyote > 0)
    {
        pvy = JUMP_VY;
        on_ground = 0;
        coyote = 0;
        jump_buffer = 0;
        squash = 1.28f;
        sfx_play(SFX_JUMP);
        burst(px_ + PLAYER_W * 0.5f, py_, 5, 2.2f, abgr(200, 220, 255, 255));
    }
    /* Variable height: letting go early cuts the rise. */
    if (!jump_held && pvy > JUMP_CUT)
        pvy = JUMP_CUT;

    /* ---- vertical ---- */
    pvy -= GRAVITY;
    if (pvy < TERMINAL_VY)
        pvy = TERMINAL_VY;
    py_ += pvy;

    /* ---- platform motion and fuses ---- */
    for (i = 0; i < PLATFORM_COUNT; i++)
    {
        Platform *p = &platforms[i];
        if (!p->alive)
            continue;
        if (p->type == PLAT_MOVER)
        {
            p->phase += p->speed;
            p->x = p->origin_x + sinf(p->phase) * p->range;
        }
        if (p->fuse > 0 && --p->fuse == 0)
        {
            burst(p->x + p->w * 0.5f, p->y, 10, 3.0f, p->color);
            p->alive = 0;
        }
    }

    /* ---- landing: only while descending, one-way collision ---- */
    on_ground = 0;
    if (pvy <= 0.0f)
    {
        for (i = 0; i < PLATFORM_COUNT; i++)
        {
            Platform *p = &platforms[i];
            if (!p->alive)
                continue;
            if (px_ + PLAYER_W <= p->x || px_ >= p->x + p->w)
                continue;
            /* Crossed the surface this frame? */
            if (prev_foot < p->y - 1.0f || py_ > p->y)
                continue;
            py_ = p->y;
            on_ground = 1;
            if (p->type == PLAT_SPRING)
            {
                pvy = SPRING_VY;
                on_ground = 0;
                squash = 1.42f;
                flash = 0.55f;
                sfx_play(SFX_SPRING);
                burst(px_ + PLAYER_W * 0.5f, py_, 12, 3.6f,
                      abgr(140, 255, 190, 255));
            }
            else
            {
                float impact = -pvy;
                pvy = 0.0f;
                squash = 0.68f;
                if (impact > 8.0f)
                {
                    flash = 0.28f;
                    shake_y = 4.0f;
                    sfx_play(SFX_LAND);
                    burst(px_ + PLAYER_W * 0.5f, py_, 8, 2.6f,
                          shade(p->color, 1.2f));
                }
                if (p->type == PLAT_CRUMBLE && p->fuse == 0)
                {
                    p->fuse = 22;
                    sfx_play(SFX_CRUMBLE);
                }
                combo++;
                combo_pulse = 1.45f;
                if (combo > best_combo)
                    best_combo = combo;
            }
            break;
        }
    }

    /* ---- progression ---- */
    if (py_ > highest_y)
    {
        highest_y = py_;
        score = (uint32_t)(highest_y * 0.1f);
        if (score > best_score)
            best_score = score;
        if ((int)(score / 100u) > milestone)
        {
            milestone = (int)(score / 100u);
            sfx_play(SFX_MILESTONE);
            flash = 0.22f;
            /* Milestone toast: "300!" — celebrate without stopping play. */
            utoa_pad((uint32_t)milestone * 100u, popup_text, 1);
            {
                int n = 0;
                while (popup_text[n])
                    n++;
                popup_text[n] = '!';
                popup_text[n + 1] = '\0';
            }
            popup_life = 1.0f;
        }
    }

    /* Camera rises toward the player and never descends; the creeping floor
       adds the time pressure that makes it a run rather than a sandbox. */
    {
        float target = py_ - (float)VIEW_H * 0.40f;
        if (target > cam_y)
            cam_y += (target - cam_y) * 0.12f;
        rise_speed = RISE_BASE + highest_y * RISE_GAIN;
        if (rise_speed > RISE_MAX)
            rise_speed = RISE_MAX;
        cam_y += rise_speed;
    }
    music_rate = 1.0f + highest_y * 0.00006f;

    generate_ahead();

    /* Embers drifting up from the rising floor: they make the hazard read
       as a force, not a gradient. Throttled so the shared particle pool
       always keeps room for gameplay bursts. */
    if ((frame_count & 7u) == 0u)
        spawn_particle(rndr(0.0f, (float)VIEW_W), cam_y + rndr(-6.0f, 4.0f),
                       rndr(-0.4f, 0.4f), rndr(2.2f, 3.8f),
                       rndr(16.0f, 26.0f), rndr(1.5f, 3.0f),
                       abgr(255, (int)rndr(90.0f, 150.0f), 60, 255));

    /* ---- trail ---- */
    trail_head = (trail_head + 1) % TRAIL_COUNT;
    trail[trail_head].x = px_;
    trail[trail_head].y = py_;
    trail[trail_head].scale = squash;

    /* ---- death ---- */
    if (py_ < cam_y - 60.0f)
    {
        state = ST_DEAD;
        death_fade = 0.0f;
        combo = 0;
        shake_y = 10.0f;
        sfx_play(SFX_DEATH);
        burst(px_ + PLAYER_W * 0.5f, cam_y, 24, 5.0f,
              abgr(255, 120, 120, 255));
    }
}

static void update_particles(void)
{
    int i;
    for (i = 0; i < PARTICLE_COUNT; i++)
    {
        Particle *q = &particles[i];
        if (q->life <= 0.0f)
            continue;
        q->x += q->vx;
        q->y += q->vy;
        q->vy -= 0.30f;
        q->vx *= 0.98f;
        q->life -= 1.0f;
    }
}

static void update_presentation(void)
{
    squash += (1.0f - squash) * 0.20f;
    flash *= 0.86f;
    shake_x *= 0.80f;
    shake_y *= 0.80f;
    if (shake_y > -0.2f && shake_y < 0.2f)
        shake_y = 0.0f;
    /* Alternate the shake sign so it reads as a shake, not a nudge. */
    shake_y = -shake_y;
    combo_pulse += (1.0f - combo_pulse) * 0.18f;
    popup_life *= 0.965f;

    /* Shooting star: rare, one at a time, pure set dressing. */
    if (ss_life > 0)
    {
        ss_x += ss_vx;
        ss_y += ss_vy;
        ss_life--;
    }
    else if ((rnd() & 1023u) == 0u)
    {
        ss_x = rndr(80.0f, (float)VIEW_W - 40.0f);
        ss_y = rndr(8.0f, 70.0f);
        ss_vx = rndr(2.6f, 4.2f) * ((rnd() & 1u) ? 1.0f : -1.0f);
        ss_vy = rndr(0.5f, 1.1f);
        ss_life = 34;
    }
    frame_count++;
}

/* ================================================================== */
/*  Rendering                                                          */
/* ================================================================== */
static void draw_tower_layer(const Tower *layer, int count, int windows)
{
    int i;
    for (i = 0; i < count; i++)
    {
        const Tower *t = &layer[i];
        float y = fmodf(cam_y * t->speed, (float)VIEW_H + t->h);
        float top = (float)VIEW_H - t->h + y;
        quad(t->x, top, t->w, t->h + 40.0f, t->color);
        /* Rooftop lip: one lighter line makes the silhouette read as a
           building instead of a bar. */
        quad(t->x, top, t->w, 2.0f, shade(t->color, 1.5f));
        if (!windows)
        {
            /* Far layer: a single lit window is enough to give scale. */
            quad(t->x + t->w * 0.30f, top + 22.0f, 8.0f, 10.0f,
                 abgr(120, 108, 70, 255));
            continue;
        }
        /* Near layer: a sparse grid of windows, lit pattern fixed per
           tower by its seed so it does not flicker frame to frame. */
        {
            int rows = (int)(t->h / 34.0f);
            int r, c;
            if (rows > 6)
                rows = 6;
            for (r = 0; r < rows; r++)
            {
                for (c = 0; c < 2; c++)
                {
                    uint32_t bit = t->seed >> ((r * 2 + c) & 31u);
                    if ((bit & 3u) != 3u)
                        continue; /* ~1 in 4 windows lit */
                    quad(t->x + 6.0f + (float)c * (t->w - 17.0f),
                         top + 12.0f + (float)r * 34.0f, 5.0f, 7.0f,
                         abgr(190, 165, 96, 255));
                }
            }
        }
    }
}

static void draw_moon(float t)
{
    /* Anchored in the sky with a whisper of parallax; the octagon (a cross
       of two overlapping quads) is the classic quad-only circle. Palette
       follows the altitude shift so it always sits in its sky. */
    float mx = (float)VIEW_W - 74.0f;
    float my = 34.0f + fmodf(cam_y * 0.012f, 30.0f);
    uint32_t halo = lerp_color(abgr(52, 56, 96, 255), abgr(84, 46, 106, 255), t);
    uint32_t body = abgr(226, 228, 214, 255);
    /* Halo first: two larger octagon layers stepping toward the sky. */
    quad(mx - 14.0f, my - 20.0f, 28.0f, 40.0f, halo);
    quad(mx - 20.0f, my - 14.0f, 40.0f, 28.0f, halo);
    quad(mx - 11.0f, my - 16.0f, 22.0f, 32.0f, shade(halo, 1.35f));
    quad(mx - 16.0f, my - 11.0f, 32.0f, 22.0f, shade(halo, 1.35f));
    /* Body octagon. */
    quad(mx - 8.0f, my - 12.0f, 16.0f, 24.0f, body);
    quad(mx - 12.0f, my - 8.0f, 24.0f, 16.0f, body);
    /* Craters: fixed, small, slightly darker. */
    quad(mx - 5.0f, my - 6.0f, 4.0f, 4.0f, shade(body, 0.82f));
    quad(mx + 2.0f, my + 1.0f, 3.0f, 3.0f, shade(body, 0.86f));
    quad(mx - 1.0f, my + 6.0f, 2.0f, 2.0f, shade(body, 0.82f));
}

static void draw_backdrop(void)
{
    int i;
    /* Sky: banded vertical gradient whose palette shifts with altitude, so
       the climb visibly changes atmosphere. Bands (rather than one
       colour-interpolated quad) keep the gradient independent of the GE's
       shading model. */
    float t = highest_y * 0.00022f;
    uint32_t top, bottom;
    if (t > 1.0f) t = 1.0f;
    top = lerp_color(abgr(18, 20, 46, 255), abgr(52, 16, 70, 255), t);
    bottom = lerp_color(abgr(46, 52, 96, 255), abgr(14, 12, 28, 255), t);
    {
        const int bands = 16;
        float bh = (float)VIEW_H / (float)bands;
        for (i = 0; i < bands; i++)
            quad(0.0f, (float)i * bh, (float)VIEW_W, bh + 1.0f,
                 lerp_color(top, bottom, (float)i / (float)(bands - 1)));
    }

    draw_moon(t);

    /* Parallax stars — the camera altitude scrolls them at their own rate. */
    for (i = 0; i < STAR_COUNT; i++)
    {
        Star *s = &stars[i];
        float y = fmodf(s->y + cam_y * s->speed, (float)VIEW_H);
        if (y < 0.0f)
            y += (float)VIEW_H;
        {
            int b = s->bright;
            /* Slow twinkle from a per-star phase. */
            if (((frame_count >> 3) + (uint32_t)i) & 4u)
                b = b * 3 / 4;
            quad(s->x, y, s->size, s->size, abgr(b, b, b + 20, 255));
        }
    }

    /* Shooting star: a head plus three fading tail segments along -v. */
    if (ss_life > 0)
    {
        int k;
        int fade = ss_life < 10 ? ss_life * 25 : 255;
        for (k = 0; k < 4; k++)
        {
            float sx = ss_x - ss_vx * (float)k * 1.6f;
            float sy = ss_y - ss_vy * (float)k * 1.6f;
            int b = fade - k * 52;
            float sz = 3.0f - (float)k * 0.6f;
            if (b > 0)
                quad(sx, sy, sz, sz, abgr(b, b, b, 255));
        }
    }

    /* Two parallax layers of tower silhouettes, far then near. */
    draw_tower_layer(towers, TOWER_COUNT, 0);
    draw_tower_layer(near_towers, TOWER_NEAR_COUNT, 1);
}

static void draw_platforms(void)
{
    int i;
    for (i = 0; i < PLATFORM_COUNT; i++)
    {
        Platform *p = &platforms[i];
        float sy;
        uint32_t body = p->color;
        if (!p->alive)
            continue;
        sy = world_to_view_y(p->y);
        if (sy > (float)VIEW_H + 40.0f || sy + PLATFORM_THICK < -40.0f)
            continue;
        /* A crumbling platform flickers faster as its fuse runs out. */
        if (p->fuse > 0 && (p->fuse & 2))
            body = shade(body, 1.7f);
        /* Body, then a lighter cap and a darker skirt: two extra quads buy a
           readable sense of a solid surface without any texture. */
        quad(p->x, sy, p->w, PLATFORM_THICK, shade(body, 0.62f));
        quad(p->x, sy, p->w, 4.0f, shade(body, 1.25f));
        quad(p->x, sy + PLATFORM_THICK - 3.0f, p->w, 3.0f, shade(body, 0.36f));
        if (p->type == PLAT_SPRING)
        {
            /* Coil marks so the type is legible at a glance. */
            int k;
            for (k = 0; k < 3; k++)
                quad(p->x + p->w * 0.5f - 14.0f + (float)k * 12.0f, sy - 6.0f,
                     8.0f, 5.0f, shade(body, 1.5f));
        }
        else if (p->type == PLAT_MOVER)
        {
            quad(p->x + 3.0f, sy + 6.0f, 5.0f, 5.0f, shade(body, 1.6f));
            quad(p->x + p->w - 8.0f, sy + 6.0f, 5.0f, 5.0f, shade(body, 1.6f));
        }
    }
}

static void draw_player(void)
{
    /* Squash and stretch preserves area, so the silhouette stays believable. */
    float hs = PLAYER_H * squash;
    float ws = PLAYER_W / squash;
    float cx = px_ + PLAYER_W * 0.5f;
    float x = cx - ws * 0.5f;
    float sy = world_to_view_y(py_) - hs;
    uint32_t body = abgr(96, 190, 255, 255);
    uint32_t rim = abgr(200, 240, 255, 255);
    /* A short blink every few seconds keeps the character alive even when
       the player is standing still. */
    float eye_h = ((frame_count + 47u) % 190u) < 6u ? 2.0f : 8.0f;

    quad(x, sy, ws, hs, body);
    quad(x, sy, ws, 4.0f, rim);
    quad(x, sy + hs - 4.0f, ws, 4.0f, shade(body, 0.55f));
    /* Eyes look the way we are moving. */
    {
        float ex = facing > 0 ? x + ws * 0.52f : x + ws * 0.18f;
        float ey = sy + hs * 0.30f + (8.0f - eye_h) * 0.5f;
        quad(ex, ey, 6.0f, eye_h, abgr(16, 24, 40, 255));
        quad(ex + 10.0f, ey, 6.0f, eye_h, abgr(16, 24, 40, 255));
    }
}

static void draw_translucent(void)
{
    int i;
    /* Motion trail: older samples are fainter and smaller. */
    for (i = 1; i < TRAIL_COUNT; i++)
    {
        int idx = (trail_head - i + TRAIL_COUNT * 2) % TRAIL_COUNT;
        float k = 1.0f - (float)i / (float)TRAIL_COUNT;
        float hs = PLAYER_H * trail[idx].scale * k;
        float ws = PLAYER_W / trail[idx].scale * k;
        float cx = trail[idx].x + PLAYER_W * 0.5f;
        quad(cx - ws * 0.5f, world_to_view_y(trail[idx].y) - hs, ws, hs,
             with_alpha(abgr(120, 200, 255, 255), (int)(70.0f * k)));
    }

    /* Particles */
    for (i = 0; i < PARTICLE_COUNT; i++)
    {
        Particle *q = &particles[i];
        float k;
        if (q->life <= 0.0f)
            continue;
        k = q->life / q->life_max;
        quad(q->x - q->size * 0.5f, world_to_view_y(q->y) - q->size,
             q->size, q->size, with_alpha(q->color, (int)(235.0f * k)));
    }

    /* Rising-floor hazard band at the bottom of the view. */
    {
        int b;
        for (b = 0; b < 5; b++)
        {
            float a = 90.0f * (1.0f - (float)b / 5.0f) *
                      (0.6f + 0.4f * (rise_speed / RISE_MAX));
            quad(0.0f, (float)VIEW_H - 8.0f - (float)b * 7.0f, (float)VIEW_W,
                 7.0f, with_alpha(abgr(255, 70, 90, 255), (int)a));
        }
    }

    /* Milestone toast: rises and fades; celebratory but out of the way. */
    if (popup_life > 0.04f)
    {
        float rise = (1.0f - popup_life) * 26.0f;
        draw_text_centered(popup_text, (float)VIEW_W * 0.5f, 120.0f - rise,
                           4.0f,
                           with_alpha(abgr(255, 214, 110, 255),
                                      (int)(popup_life * 235.0f)));
    }

    /* Landing / spring flash */
    if (flash > 0.01f)
        quad(0.0f, 0.0f, (float)VIEW_W, (float)VIEW_H,
             with_alpha(abgr(255, 255, 255, 255), (int)(flash * 150.0f)));
}

static void draw_hud(void)
{
    char buf[16];
    /* Score, large, top-left. */
    utoa_pad(score, buf, 1);
    draw_text("HEIGHT", 24.0f, 22.0f, 2.0f, abgr(150, 165, 200, 255));
    draw_text(buf, 24.0f, 42.0f, 5.0f, abgr(240, 246, 255, 255));

    /* Best, smaller, top-right. */
    utoa_pad(best_score, buf, 1);
    draw_text("BEST", (float)VIEW_W - 190.0f, 22.0f, 2.0f,
              abgr(150, 165, 200, 255));
    draw_text(buf, (float)VIEW_W - 190.0f, 42.0f, 3.0f,
              abgr(190, 210, 255, 255));

    /* Combo, only while it means something; pops on every landing. */
    if (combo >= 3)
    {
        float px = 3.0f * combo_pulse;
        utoa_pad((uint32_t)combo, buf, 1);
        draw_text("X", 24.0f, 92.0f, px, abgr(255, 200, 90, 255));
        draw_text(buf, 24.0f + 8.0f * px, 92.0f, px,
                  abgr(255, 220, 130, 255));
    }

    /* Elapsed run time from the vblank count — no timer service needed. */
    {
        uint32_t secs = run_frames / 60u;
        char mm[8], ss[8];
        utoa_pad(secs / 60u, mm, 1);
        utoa_pad(secs % 60u, ss, 2);
        draw_text(mm, (float)VIEW_W * 0.5f - 34.0f, 26.0f, 2.0f,
                  abgr(150, 165, 200, 255));
        draw_text(":", (float)VIEW_W * 0.5f - 10.0f, 26.0f, 2.0f,
                  abgr(150, 165, 200, 255));
        draw_text(ss, (float)VIEW_W * 0.5f + 2.0f, 26.0f, 2.0f,
                  abgr(150, 165, 200, 255));
    }

    /* The showcase credit lives on the title screen, where there is quad
       budget for it; during play the frame belongs to the game. */
}

static void draw_title(void)
{
    float cx = (float)VIEW_W * 0.5f;
    /* Dim the playfield so the panel reads as an overlay. */
    quad(0.0f, 0.0f, (float)VIEW_W, (float)VIEW_H,
         with_alpha(abgr(6, 8, 18, 255), 190));
    quad(cx - 165.0f, 60.0f, 330.0f, 150.0f,
         with_alpha(abgr(24, 28, 54, 255), 235));
    quad(cx - 165.0f, 60.0f, 330.0f, 3.0f, abgr(96, 190, 255, 255));
    quad(cx - 165.0f, 207.0f, 330.0f, 3.0f, abgr(96, 190, 255, 255));

    /* Bobbing title. No drop shadow: a second copy of a 9-glyph string at this
       size costs ~70 quads, which the budget is better off spending elsewhere. */
    {
        float bob = sinf((float)frame_count * 0.045f) * 3.0f;
        draw_text_centered("SUPERMIPS", cx, 77.0f + bob, 4.0f,
                           abgr(120, 210, 255, 255));
    }
    draw_text_centered("ENDLESS CLIMBER", cx, 116.0f, 1.5f,
                       abgr(180, 195, 230, 255));

    /* One rotating line instead of a wall of text: same information, a third
       of the quads, and room to say what the SDK underneath is doing. */
    {
        static const char *const hints[] = {
            "HOLD CROSS TO JUMP HIGHER",
            "EDGES WRAP AROUND",
            "GREEN SPRINGS - ORANGE CRUMBLES",
            "LOGIC RUNS ON ALLEGREX MIPS",
            "NATIVE 960X544 VIA GE",
            "MIPS AUDIO SYNTHESIS",
            "L+R+SELECT+START QUITS"
        };
        const int hint_count = (int)(sizeof(hints) / sizeof(hints[0]));
        int idx = (int)((frame_count / 150u) % (uint32_t)hint_count);
        draw_text_centered(hints[idx], cx, 150.0f, 1.0f,
                           abgr(150, 165, 200, 255));
    }

    /* Blinking prompt. */
    if ((frame_count >> 4) & 1u)
        draw_text_centered("PRESS CROSS", cx, 176.0f, 1.5f,
                           abgr(255, 220, 120, 255));
}

static void draw_gameover(void)
{
    float cx = (float)VIEW_W * 0.5f;
    char buf[16];
    int a = (int)(death_fade * 210.0f);
    quad(0.0f, 0.0f, (float)VIEW_W, (float)VIEW_H,
         with_alpha(abgr(40, 6, 14, 255), a));
    if (death_fade < 0.35f)
        return;

    quad(cx - 150.0f, 75.0f, 300.0f, 125.0f,
         with_alpha(abgr(46, 20, 30, 255), 240));
    quad(cx - 150.0f, 75.0f, 300.0f, 3.0f, abgr(255, 90, 110, 255));
    quad(cx - 150.0f, 197.0f, 300.0f, 3.0f, abgr(255, 90, 110, 255));

    draw_text_centered("YOU FELL", cx, 91.0f, 3.5f, abgr(255, 120, 140, 255));

    utoa_pad(score, buf, 1);
    draw_text_centered("HEIGHT", cx, 129.0f, 1.0f,
                       abgr(200, 170, 180, 255));
    draw_text_centered(buf, cx, 140.0f, 2.5f, abgr(255, 240, 245, 255));

    utoa_pad(best_score, buf, 1);
    draw_text_centered("BEST", cx - 60.0f, 168.0f, 1.0f,
                       abgr(190, 160, 170, 255));
    draw_text(buf, cx - 45.0f, 166.0f, 1.25f, abgr(255, 210, 220, 255));
    utoa_pad((uint32_t)best_combo, buf, 1);
    draw_text("CHAIN", cx + 30.0f, 168.0f, 1.0f, abgr(190, 160, 170, 255));
    draw_text(buf, cx + 72.0f, 166.0f, 1.25f, abgr(255, 210, 220, 255));

    if ((frame_count >> 4) & 1u)
        draw_text_centered("PRESS CROSS", cx, 183.0f, 1.25f,
                           abgr(255, 220, 120, 255));
}

/* ================================================================== */
/*  Main                                                               */
/* ================================================================== */
int main(void)
{
    void *list = (void *)(uintptr_t)VITAMIPS_GE_LIST_ARENA_ADDR;

    pspAudioInit();
    pspAudioSetChannelCallback(0, render_sfx, NULL);
    pspAudioSetChannelCallback(1, render_music, NULL);
    pspAudioSetVolume(0, PSP_VOLUME_MAX, PSP_VOLUME_MAX);
    pspAudioSetVolume(1, PSP_VOLUME_MAX, PSP_VOLUME_MAX);

    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);

    if (sceGuInit() < 0)
    {
        printf("sceGuInit failed\n");
        sceKernelExitGame();
        return 1;
    }

    sceGuStart(GU_DIRECT, list);
    /* Buffer width is in PIXELS, and an FBW of 960 is precisely what selects
       the Vita-extended 960x544 GE render target; a PSP-sized 512 would run
       this at 480x272. */
    sceGuDrawBuffer(PSM, (void *)0, FBW);
    /* No depth buffer, deliberately. At 960x544x32bpp the colour buffer alone
       is 2,088,960 of the 2 MiB of emulated eDRAM, so a 960-stride D16 target
       simply does not fit; pointing one just past the colour buffer wraps
       (address & (EDRAM_SIZE - 1)) straight back onto offset 0 and the depth
       writes corrupt the top 272 scanlines. This is a 2D game with depth
       testing off, so colour-only is also the correct configuration. */
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDisable(GU_CULL_FACE);
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDisable(GU_ALPHA_TEST);
    sceGuDisable(GU_BLEND);
    /* Offset centres the 2048-based guard band on the viewport, exactly as the
       PSP GU samples do; passing a bare 2048 shifts everything off-screen. */
    sceGuOffset(2048u - SCREEN_W / 2u, 2048u - SCREEN_H / 2u);
    sceGuViewport(2048, 2048, SCREEN_W, SCREEN_H);
    sceGuScissor(0, 0, SCREEN_W, SCREEN_H);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuClearColor(0xff100c18u);
    sceGuClear(GU_COLOR_BUFFER_BIT);
    sceGuFinish();
    sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);

    /* Publish at native resolution: no software upscale anywhere. */
    vitamipsDisplaySetFrameBuf(sceGeEdramGetAddr(), SCREEN_W, SCREEN_H, FBW,
                               PSP_DISPLAY_PIXEL_FORMAT_8888,
                               PSP_DISPLAY_SETBUF_NEXTVSYNC);

    init_backdrop();
    reset_run();
#if DEBUG_START_IN_PLAY
    state = ST_PLAY;
#endif

    unsigned int frame_start, frame_built, frame_synced;

    for (;;)
    {
        sceCtrlReadBufferPositive(&pad, 1);

        /* ---- simulate ---- */
        switch (state)
        {
        case ST_TITLE:
            /* Idle-attract: the backdrop keeps scrolling behind the panel. */
            cam_y += 0.30f;
            if ((pad.Buttons & PSP_CTRL_CROSS) &&
                !(prev_buttons & PSP_CTRL_CROSS))
            {
                /* Seed from how long the title sat on screen, so runs differ
                   without needing a clock. */
                rng_state ^= frame_count * 2654435761u;
                reset_run();
                state = ST_PLAY;
            }
            break;
        case ST_PLAY:
            update_play();
            break;
        default: /* ST_DEAD */
            death_fade += (1.0f - death_fade) * 0.10f;
            if (death_fade > 0.5f && (pad.Buttons & PSP_CTRL_CROSS) &&
                !(prev_buttons & PSP_CTRL_CROSS))
            {
                reset_run();
                state = ST_PLAY;
            }
            break;
        }
        update_particles();
        update_presentation();
        prev_buttons = pad.Buttons;

        /* ---- render ---- */
        frame_start = sceKernelGetSystemTimeLow();
        begin_frame_quads();
        sceGuStart(GU_DIRECT, list);
        sceGuClear(GU_COLOR_BUFFER_BIT);

        /* Opaque layer: one batched GU_SPRITES draw for the whole world. */
        sceGuDisable(GU_BLEND);
        draw_backdrop();
        /* The title panel dims the playfield to near-black anyway, so the
           world's quads would buy nothing there and the budget is tight. */
        if (state != ST_TITLE)
        {
            draw_platforms();
            if (state != ST_DEAD)
                draw_player();
        }
        flush_quads();

#if !DEBUG_SKIP_TRANSLUCENT
        /* Translucent layer: trail, particles, hazard band, overlays. */
        sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
        sceGuEnable(GU_BLEND);
        draw_translucent();
        if (state == ST_TITLE)
            draw_title();
        else if (state == ST_DEAD)
            draw_gameover();
        flush_quads();
        sceGuDisable(GU_BLEND);
#endif

        /* HUD last so nothing overdraws it. */
        if (state == ST_PLAY)
        {
            draw_hud();
            flush_quads();
        }

        /* Report the real per-frame quad cost against the arena budget. A
           high_water at the cap, or any drop, means content was silently lost
           and the budget needs trimming - not something to leave to chance. */
        if ((frame_count % 180u) == 0u)
        {
            printf("[supermips] quads: frame=%d high=%d budget=%d dropped=%lu\n",
                   quad_write, quad_high_water, QUAD_BUDGET,
                   (unsigned long)quad_dropped);
            printf("[supermips] us/frame: build=%lu sync=%lu vblank=%lu\n",
                   (unsigned long)(build_us / 180u),
                   (unsigned long)(sync_us / 180u),
                   (unsigned long)(vblank_us / 180u));
            build_us = sync_us = vblank_us = 0u;
        }

        frame_built = sceKernelGetSystemTimeLow();
        build_us += frame_built - frame_start;
        sceGuFinish();
        sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
        frame_synced = sceKernelGetSystemTimeLow();
        sync_us += frame_synced - frame_built;
        sceDisplayWaitVblankStart();
        vblank_us += sceKernelGetSystemTimeLow() - frame_synced;
    }

    return 0;
}
