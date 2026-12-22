/* src/view/EffectMgr.cpp —— GDI+ 轻量特效：碎片粒子、冲击环、光束、棱镜闪光、彩纸、震屏
 * 粒子总数上限 256；实体按固定数组管理，无每帧动态分配。
 */
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>

#include "GfxInternal.h"
#include "EffectMgr.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

using namespace Gdiplus;

#define MAX_PARTICLES 256
#define MAX_RINGS     36
#define MAX_BEAMS     12
#define MAX_FLASHES   6

enum {
    PART_SHARD = 0,
    PART_SPARK,
    PART_CONFETTI,
    PART_RAIN
};

struct Particle {
    int used;
    int type;
    float x0, y0, vx, vy, gravity;
    float size;
    float rot, spin;
    BYTE r, g, b;
    ULONGLONG born;
    int life;
};

struct Ring {
    int used;
    int style;              /* 0 = 冲击环, 1 = 中心闪光 */
    float x, y, r0, r1;
    float width;
    BYTE r, g, b;
    ULONGLONG born;
    int life;
};

struct Beam {
    int used;
    int horizontal;
    int index;
    BYTE r, g, b;
    ULONGLONG born;
    int life;
};

struct Flash {
    int used;
    int prism;
    BYTE r, g, b;
    int maxAlpha;
    ULONGLONG born;
    int life;
};

struct EffectMgr {
    Particle parts[MAX_PARTICLES];
    Ring rings[MAX_RINGS];
    Beam beams[MAX_BEAMS];
    Flash flashes[MAX_FLASHES];
    unsigned int rng;
    ULONGLONG shakeStart;
    int shakeDur;
    float shakeAmp;
};

/* 宝石颜色（与 GemRender 主题一致） */
static const int kEffectColors[5][3] = {
    { 255, 95, 122 },   /* 红 */
    { 66, 232, 164 },   /* 绿 */
    { 255, 214, 110 },  /* 黄 */
    { 186, 146, 255 },  /* 紫 */
    { 92, 208, 246 }    /* 蓝 */
};

static const int kRainbow[6][3] = {
    { 255, 90, 90 }, { 255, 170, 60 }, { 255, 228, 80 },
    { 80, 220, 110 }, { 80, 160, 255 }, { 190, 115, 255 }
};

static unsigned int next_rand(EffectMgr* fx)
{
    fx->rng = fx->rng * 1103515245u + 12345u;
    return (fx->rng >> 8) & 0x00FFFFFFu;
}

static float randf(EffectMgr* fx, float lo, float hi)
{
    return lo + (hi - lo) * ((float)next_rand(fx) / 16777215.0f);
}

static int rand_range(EffectMgr* fx, int lo, int hi)
{
    if (hi <= lo) return lo;
    return lo + (int)(next_rand(fx) % (unsigned)(hi - lo + 1));
}

EffectMgr* effect_create(void)
{
    EffectMgr* fx = (EffectMgr*)calloc(1, sizeof(EffectMgr));
    if (!fx) return NULL;
    fx->rng = 20261222u;
    return fx;
}

void effect_destroy(EffectMgr* fx)
{
    if (fx) free(fx);
}

static Particle* alloc_particle(EffectMgr* fx)
{
    int i;
    for (i = 0; i < MAX_PARTICLES; i++) {
        if (!fx->parts[i].used) return &fx->parts[i];
    }
    return NULL;
}

static Ring* alloc_ring(EffectMgr* fx)
{
    int i;
    for (i = 0; i < MAX_RINGS; i++) {
        if (!fx->rings[i].used) return &fx->rings[i];
    }
    return NULL;
}

static Beam* alloc_beam(EffectMgr* fx)
{
    int i;
    for (i = 0; i < MAX_BEAMS; i++) {
        if (!fx->beams[i].used) return &fx->beams[i];
    }
    return NULL;
}

static Flash* alloc_flash(EffectMgr* fx)
{
    int i;
    for (i = 0; i < MAX_FLASHES; i++) {
        if (!fx->flashes[i].used) return &fx->flashes[i];
    }
    return NULL;
}

static void add_ring(EffectMgr* fx, int style, float x, float y,
                     float r0, float r1, float width, int r, int g, int b,
                     int life, ULONGLONG now)
{
    Ring* ring = alloc_ring(fx);
    if (!ring) return;
    ring->used = 1;
    ring->style = style;
    ring->x = x; ring->y = y;
    ring->r0 = r0; ring->r1 = r1;
    ring->width = width;
    ring->r = (BYTE)r; ring->g = (BYTE)g; ring->b = (BYTE)b;
    ring->born = now;
    ring->life = life;
}

static void add_shard(EffectMgr* fx, float x, float y, float angle,
                      float speed, float size, int r, int g, int b,
                      int life, ULONGLONG now)
{
    Particle* p = alloc_particle(fx);
    if (!p) return;
    p->used = 1;
    p->type = PART_SHARD;
    p->x0 = x; p->y0 = y;
    p->vx = (float)cos(angle) * speed;
    p->vy = (float)sin(angle) * speed;
    p->gravity = 420.0f;
    p->size = size;
    p->rot = randf(fx, 0.0f, 6.28f);
    p->spin = randf(fx, -9.0f, 9.0f);
    p->r = (BYTE)r; p->g = (BYTE)g; p->b = (BYTE)b;
    p->born = now;
    p->life = life;
}

static void add_spark(EffectMgr* fx, float x, float y, float vx, float vy,
                      float size, int r, int g, int b, int life, ULONGLONG now)
{
    Particle* p = alloc_particle(fx);
    if (!p) return;
    p->used = 1;
    p->type = PART_SPARK;
    p->x0 = x; p->y0 = y;
    p->vx = vx; p->vy = vy;
    p->gravity = 30.0f;
    p->size = size;
    p->rot = 0.0f; p->spin = 0.0f;
    p->r = (BYTE)r; p->g = (BYTE)g; p->b = (BYTE)b;
    p->born = now;
    p->life = life;
}

static void add_confetti(EffectMgr* fx, ULONGLONG now)
{
    int i;
    for (i = 0; i < 70; i++) {
        Particle* p = alloc_particle(fx);
        int ci = rand_range(fx, 0, 5);
        if (!p) break;
        p->used = 1;
        p->type = PART_CONFETTI;
        p->x0 = randf(fx, 60.0f, 740.0f);
        p->y0 = randf(fx, -140.0f, 60.0f);
        p->vx = randf(fx, -70.0f, 70.0f);
        p->vy = randf(fx, 110.0f, 230.0f);
        p->gravity = 130.0f;
        p->size = randf(fx, 4.0f, 8.0f);
        p->rot = randf(fx, 0.0f, 6.28f);
        p->spin = randf(fx, -8.0f, 8.0f);
        p->r = (BYTE)kRainbow[ci][0];
        p->g = (BYTE)kRainbow[ci][1];
        p->b = (BYTE)kRainbow[ci][2];
        p->born = now;
        p->life = rand_range(fx, 1500, 2300);
    }
}

/* ---------------- 触发接口 ---------------- */

void effect_spawn_clear(EffectMgr* fx, float x, float y, int color, int combo)
{
    ULONGLONG now = GetTickCount64();
    int cr, cg, cb, i, count;
    if (!fx) return;
    if (color < 0 || color > 4) color = 0;
    cr = kEffectColors[color][0];
    cg = kEffectColors[color][1];
    cb = kEffectColors[color][2];

    count = 12 + rand_range(fx, 0, 4);      /* 12~16 个碎片 */
    for (i = 0; i < count; i++) {
        float ang = randf(fx, 0.0f, 6.28318f);
        float spd = randf(fx, 80.0f, 220.0f) + (combo > 1 ? 25.0f : 0.0f);
        int r = cr + (int)randf(fx, -18.0f, 18.0f);
        int g = cg + (int)randf(fx, -18.0f, 18.0f);
        int b = cb + (int)randf(fx, -18.0f, 18.0f);
        if (r < 0) r = 0; if (r > 255) r = 255;
        if (g < 0) g = 0; if (g > 255) g = 255;
        if (b < 0) b = 0; if (b > 255) b = 255;
        add_shard(fx, x, y, ang, spd, randf(fx, 3.8f, 6.4f),
                  r, g, b, rand_range(fx, 350, 450), now);
    }
    /* 中心闪光 */
    add_ring(fx, 1, x, y, 8.0f, 26.0f + combo * 2.0f, 0.0f,
             255, 255, 255, 190, now);
    /* 扩散冲击环 */
    add_ring(fx, 0, x, y, 8.0f, 46.0f + (combo > 1 ? 8.0f : 0.0f), 3.6f,
             cr, cg, cb, 360, now);
    /* 零星火花 */
    for (i = 0; i < 3; i++) {
        float ang = randf(fx, 0.0f, 6.28318f);
        add_spark(fx, x, y, (float)cos(ang) * randf(fx, 30.0f, 80.0f),
                  (float)sin(ang) * randf(fx, 30.0f, 80.0f) - 30.0f,
                  randf(fx, 1.6f, 2.8f), 255, 248, 220, 420, now);
    }
}

void effect_spawn_line(EffectMgr* fx, int horizontal, int index, int color)
{
    Beam* bm;
    ULONGLONG now = GetTickCount64();
    if (!fx) return;
    if (color < 0 || color > 4) color = 0;
    bm = alloc_beam(fx);
    if (bm) {
        bm->used = 1;
        bm->horizontal = horizontal;
        bm->index = index;
        bm->r = (BYTE)((kEffectColors[color][0] + 255) / 2);
        bm->g = (BYTE)((kEffectColors[color][1] + 255) / 2);
        bm->b = (BYTE)((kEffectColors[color][2] + 255) / 2);
        bm->born = now;
        bm->life = 250;
    }
}

void effect_spawn_bomb(EffectMgr* fx, float x, float y, int color)
{
    ULONGLONG now = GetTickCount64();
    int cr = 255, cg = 214, cb = 90, i;
    if (!fx) return;
    add_ring(fx, 0, x, y, 12.0f, 104.0f, 5.5f, 255, 214, 90, 420, now);
    add_ring(fx, 0, x, y, 8.0f, 64.0f, 3.0f, 255, 246, 200, 320, now);
    add_ring(fx, 1, x, y, 14.0f, 48.0f, 0.0f, 255, 246, 210, 220, now);
    if (color >= 0 && color < 5) {
        cr = kEffectColors[color][0];
        cg = kEffectColors[color][1];
        cb = kEffectColors[color][2];
    }
    for (i = 0; i < 18; i++) {
        float ang = randf(fx, 0.0f, 6.28318f);
        add_shard(fx, x, y, ang, randf(fx, 120.0f, 320.0f), randf(fx, 3.0f, 5.5f),
                  cr, cg, cb, rand_range(fx, 380, 460), now);
    }
    fx->shakeStart = now;
    fx->shakeDur = 200;
    fx->shakeAmp = 3.0f;
}

void effect_spawn_rainbow(EffectMgr* fx)
{
    ULONGLONG now = GetTickCount64();
    int i;
    Flash* fl;
    if (!fx) return;
    fl = alloc_flash(fx);
    if (fl) {
        fl->used = 1;
        fl->prism = 1;
        fl->r = 255; fl->g = 255; fl->b = 255;
        fl->maxAlpha = 120;
        fl->born = now;
        fl->life = 340;
    }
    add_ring(fx, 0, 400.0f, 325.0f, 30.0f, 420.0f, 6.0f, 255, 255, 255, 380, now);
    for (i = 0; i < 44; i++) {
        Particle* p = alloc_particle(fx);
        int ci = i % 6;
        if (!p) break;
        p->used = 1;
        p->type = PART_RAIN;
        p->x0 = randf(fx, 20.0f, 780.0f);
        p->y0 = randf(fx, -40.0f, 300.0f);
        p->vx = randf(fx, -30.0f, 30.0f);
        p->vy = randf(fx, 120.0f, 260.0f);
        p->gravity = 240.0f;
        p->size = randf(fx, 3.2f, 5.8f);
        p->rot = randf(fx, 0.0f, 6.28f);
        p->spin = randf(fx, -6.0f, 6.0f);
        p->r = (BYTE)kRainbow[ci][0];
        p->g = (BYTE)kRainbow[ci][1];
        p->b = (BYTE)kRainbow[ci][2];
        p->born = now;
        p->life = rand_range(fx, 650, 1000);
    }
}

void effect_spawn_confetti(EffectMgr* fx, int win)
{
    if (!fx || !win) return;
    add_confetti(fx, GetTickCount64());
}

/* ---------------- 状态与震动 ---------------- */

int effect_active(EffectMgr* fx)
{
    ULONGLONG now = GetTickCount64();
    int i;
    if (!fx) return 0;
    for (i = 0; i < MAX_PARTICLES; i++) {
        Particle* p = &fx->parts[i];
        if (p->used) {
            if (now - p->born >= (ULONGLONG)p->life) p->used = 0;
            else return 1;
        }
    }
    for (i = 0; i < MAX_RINGS; i++) {
        Ring* r = &fx->rings[i];
        if (r->used) {
            if (now - r->born >= (ULONGLONG)r->life) r->used = 0;
            else return 1;
        }
    }
    for (i = 0; i < MAX_BEAMS; i++) {
        Beam* b = &fx->beams[i];
        if (b->used) {
            if (now - b->born >= (ULONGLONG)b->life) b->used = 0;
            else return 1;
        }
    }
    for (i = 0; i < MAX_FLASHES; i++) {
        Flash* f = &fx->flashes[i];
        if (f->used) {
            if (now - f->born >= (ULONGLONG)f->life) f->used = 0;
            else return 1;
        }
    }
    if (fx->shakeDur > 0 && now - fx->shakeStart < (ULONGLONG)fx->shakeDur) return 1;
    return 0;
}

void effect_shake_offset(EffectMgr* fx, int* dx, int* dy)
{
    if (dx) *dx = 0;
    if (dy) *dy = 0;
    if (!fx || fx->shakeDur <= 0) return;
    {
        ULONGLONG now = GetTickCount64();
        ULONGLONG elapsed = now - fx->shakeStart;
        float t, amp;
        if (elapsed >= (ULONGLONG)fx->shakeDur) return;
        t = (float)elapsed / (float)fx->shakeDur;
        amp = fx->shakeAmp * (1.0f - t);
        if (dx) *dx = (int)(sin((double)elapsed * 0.09) * amp + 0.5);
        if (dy) *dy = (int)(cos((double)elapsed * 0.12) * amp + 0.5);
    }
}

/* ---------------- 绘制 ---------------- */

static void draw_particle(Graphics& g, Particle* p, ULONGLONG now)
{
    float t = (float)(now - p->born) / (float)p->life;
    float age = (float)(now - p->born) / 1000.0f;
    float x = p->x0 + p->vx * age;
    float y = p->y0 + p->vy * age + 0.5f * p->gravity * age * age;
    float alpha = 1.0f - t;
    Color col;
    if (t < 0.0f) t = 0.0f;
    if (alpha > 1.0f) alpha = 1.0f;
    if (alpha <= 0.01f) return;
    col = Color((BYTE)(255 * alpha), p->r, p->g, p->b);

    if (p->type == PART_SPARK) {
        float r = p->size * (1.0f + t * 0.8f);
        SolidBrush glow(Color((BYTE)(60 * alpha), 255, 250, 230));
        g.FillEllipse(&glow, x - r * 2.2f, y - r * 2.2f, r * 4.4f, r * 4.4f);
        SolidBrush core(Color((BYTE)(240 * alpha), 255, 255, 245));
        g.FillEllipse(&core, x - r, y - r, r * 2.0f, r * 2.0f);
        return;
    }

    {
        GraphicsState st = g.Save();
        float rot = p->rot + p->spin * age;
        float s = p->size;
        g.TranslateTransform(x, y);
        g.RotateTransform((float)(rot * 57.29578));
        if (p->type == PART_SHARD || p->type == PART_RAIN) {
            PointF pts[4] = {
                PointF(0.0f, -s * 1.15f), PointF(s * 0.82f, 0.0f),
                PointF(0.0f, s * 1.15f), PointF(-s * 0.82f, 0.0f)
            };
            LinearGradientBrush lg(PointF(-s, -s), PointF(s, s),
                                   Color((BYTE)(255 * alpha), 255, 255, 255),
                                   col);
            g.FillPolygon(&lg, pts, 4);
            Pen edge(Color((BYTE)(190 * alpha), p->r / 2, p->g / 2, p->b / 2), 0.9f);
            g.DrawPolygon(&edge, pts, 4);
            SolidBrush hl(Color((BYTE)(190 * alpha), 255, 255, 255));
            g.FillEllipse(&hl, -s * 0.28f, -s * 0.42f, s * 0.42f, s * 0.28f);
        } else { /* 彩纸 */
            float sy = 0.55f + 0.35f * (float)fabs(sin(age * 9.0 + p->rot));
            SolidBrush br(Color((BYTE)(245 * alpha), p->r, p->g, p->b));
            g.FillRectangle(&br, -s, -s * sy, s * 2.0f, s * 2.0f * sy);
            SolidBrush hi(Color((BYTE)(110 * alpha), 255, 255, 255));
            g.FillRectangle(&hi, -s, -s * sy, s * 2.0f, s * 0.5f * sy);
            Pen edge(Color((BYTE)(140 * alpha), p->r / 2, p->g / 2, p->b / 2), 0.8f);
            g.DrawRectangle(&edge, -s, -s * sy, s * 2.0f, s * 2.0f * sy);
        }
        g.Restore(st);
    }
}

void effect_draw_world(EffectMgr* fx, HDC dc,
                       float board_x, float board_y, float cell,
                       int cols, int rows)
{
    Graphics* g = gfx_graphics();
    ULONGLONG now = GetTickCount64();
    int i;
    (void)dc;
    if (!fx || !g) return;

    /* 1. 行/列渐变光束（裁剪在棋盘内） */
    {
        GraphicsState bs = g->Save();
        g->SetClip(RectF(board_x - 2.0f, board_y - 2.0f,
                         cols * cell + 4.0f, rows * cell + 4.0f));
        for (i = 0; i < MAX_BEAMS; i++) {
            Beam* bm = &fx->beams[i];
            float t, fade, len, x0, y0, x1, y1, cyPos, cxPos;
            if (!bm->used) continue;
            if (now - bm->born >= (ULONGLONG)bm->life) { bm->used = 0; continue; }
            t = (float)(now - bm->born) / (float)bm->life;
            fade = 1.0f - t;
            if (fade <= 0.01f) continue;
            if (bm->horizontal) {
                x0 = board_x; x1 = board_x + cols * cell;
                cyPos = board_y + (bm->index + 0.5f) * cell;
                y0 = cyPos; y1 = cyPos;
            } else {
                y0 = board_y; y1 = board_y + rows * cell;
                cxPos = board_x + (bm->index + 0.5f) * cell;
                x0 = cxPos; x1 = cxPos;
            }
            len = bm->horizontal ? (x1 - x0) : (y1 - y0);

            {
                /* 3 层光束：外发光、中层、亮芯 */
                struct Layer { float width; int alpha; int r, g, b; };
                Layer layers[3] = {
                    { cell * 1.0f, (int)(82 * fade), bm->r, bm->g, bm->b },
                    { cell * 0.50f, (int)(152 * fade), bm->r, bm->g, bm->b },
                    { cell * 0.18f, (int)(245 * fade), 255, 255, 255 }
                };
                int li;
                for (li = 0; li < 3; li++) {
                    Color cols3[3] = {
                        Color(0, layers[li].r, layers[li].g, layers[li].b),
                        Color((BYTE)layers[li].alpha, layers[li].r, layers[li].g, layers[li].b),
                        Color(0, layers[li].r, layers[li].g, layers[li].b)
                    };
                    REAL pos[3] = { 0.0f, 0.5f, 1.0f };
                    LinearGradientBrush lg(PointF(x0, y0), PointF(x1 + (bm->horizontal ? 0.01f : 0.0f),
                                                                   y1 + (bm->horizontal ? 0.0f : 0.01f)),
                                           cols3[0], cols3[2]);
                    lg.SetInterpolationColors(cols3, pos, 3);
                    if (bm->horizontal) {
                        g->FillRectangle(&lg, x0, cyPos - layers[li].width * 0.5f,
                                         len, layers[li].width);
                    } else {
                        g->FillRectangle(&lg, cxPos - layers[li].width * 0.5f, y0,
                                         layers[li].width, len);
                    }
                }
            }
            /* 扫过亮头 */
            {
                float headT = t / 0.55f;
                if (headT > 1.0f) headT = 1.0f;
                float hx = bm->horizontal ? (x0 + len * headT) : cxPos;
                float hy = bm->horizontal ? cyPos : (y0 + len * headT);
                float hr = cell * 0.34f * fade;
                SolidBrush hb(Color((BYTE)(200 * fade), 255, 255, 255));
                g->FillEllipse(&hb, hx - hr, hy - hr, hr * 2.0f, hr * 2.0f);
                SolidBrush hb2(Color((BYTE)(90 * fade), bm->r, bm->g, bm->b));
                g->FillEllipse(&hb2, hx - hr * 2.2f, hy - hr * 2.2f, hr * 4.4f, hr * 4.4f);
            }
        }
        g->Restore(bs);
    }

    /* 2. 冲击环与中心闪光 */
    for (i = 0; i < MAX_RINGS; i++) {
        Ring* r = &fx->rings[i];
        float t, e, radius, alpha;
        if (!r->used) continue;
        if (now - r->born >= (ULONGLONG)r->life) { r->used = 0; continue; }
        t = (float)(now - r->born) / (float)r->life;
        e = 1.0f - (1.0f - t) * (1.0f - t);     /* ease-out */
        radius = r->r0 + (r->r1 - r->r0) * e;
        alpha = 1.0f - t;
        if (r->style == 0) {
            Color c((BYTE)(230 * alpha), r->r, r->g, r->b);
            Pen glow(Color((BYTE)(64 * alpha), r->r, r->g, r->b), r->width * 3.2f + 2.0f);
            Pen pen(c, r->width * (0.6f + 0.4f * alpha));
            g->DrawEllipse(&glow, r->x - radius, r->y - radius, radius * 2.0f, radius * 2.0f);
            g->DrawEllipse(&pen, r->x - radius, r->y - radius, radius * 2.0f, radius * 2.0f);
        } else {
            SolidBrush outer(Color((BYTE)(44 * alpha), 255, 255, 255));
            SolidBrush mid(Color((BYTE)(120 * alpha), 255, 252, 236));
            SolidBrush core(Color((BYTE)(220 * alpha), 255, 255, 255));
            g->FillEllipse(&outer, r->x - radius * 1.25f, r->y - radius * 1.25f,
                           radius * 2.5f, radius * 2.5f);
            g->FillEllipse(&mid, r->x - radius, r->y - radius, radius * 2.0f, radius * 2.0f);
            g->FillEllipse(&core, r->x - radius * 0.52f, r->y - radius * 0.52f,
                           radius * 1.04f, radius * 1.04f);
        }
    }

    /* 3. 世界层粒子（碎片/火花/雨） */
    for (i = 0; i < MAX_PARTICLES; i++) {
        Particle* p = &fx->parts[i];
        if (!p->used) continue;
        if (now - p->born >= (ULONGLONG)p->life) { p->used = 0; continue; }
        if (p->type == PART_CONFETTI) continue;
        draw_particle(*g, p, now);
    }

    /* 4. 全屏闪光（彩虹棱镜） */
    for (i = 0; i < MAX_FLASHES; i++) {
        Flash* f = &fx->flashes[i];
        float t, alpha;
        if (!f->used) continue;
        if (now - f->born >= (ULONGLONG)f->life) { f->used = 0; continue; }
        t = (float)(now - f->born) / (float)f->life;
        alpha = (1.0f - t) * (1.0f - t);
        if (f->prism) {
            int k;
            for (k = 0; k < 6; k++) {
                int a = (int)(f->maxAlpha * 0.42f * alpha);
                if (a <= 0) continue;
                SolidBrush band(Color((BYTE)a, kRainbow[k][0], kRainbow[k][1], kRainbow[k][2]));
                g->FillRectangle(&band, RectF(800.0f * k / 6.0f, 0.0f, 800.0f / 6.0f + 1.0f, 650.0f));
            }
            SolidBrush white(Color((BYTE)(f->maxAlpha * 0.5f * alpha), 255, 255, 255));
            g->FillRectangle(&white, RectF(0.0f, 0.0f, 800.0f, 650.0f));
        } else {
            SolidBrush br(Color((BYTE)(f->maxAlpha * alpha), f->r, f->g, f->b));
            g->FillRectangle(&br, RectF(0.0f, 0.0f, 800.0f, 650.0f));
        }
    }
}

void effect_draw_overlay(EffectMgr* fx, HDC dc)
{
    Graphics* g = gfx_graphics();
    ULONGLONG now = GetTickCount64();
    int i;
    (void)dc;
    if (!fx || !g) return;
    for (i = 0; i < MAX_PARTICLES; i++) {
        Particle* p = &fx->parts[i];
        if (!p->used) continue;
        if (now - p->born >= (ULONGLONG)p->life) { p->used = 0; continue; }
        if (p->type != PART_CONFETTI) continue;
        draw_particle(*g, p, now);
    }
}
