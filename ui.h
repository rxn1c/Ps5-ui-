// PS5-style home screen. Draws into a 1920x1080 XRGB buffer (same code on PS4 and PC).
#pragma once
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <string>
#include <set>
#include <vector>
#include <map>
#include "icons.h"
#include <unordered_map>
#include <emmintrin.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include "i18n.h"

namespace ui {
const int W = 1920, H = 1080;
struct Game { std::string id, name, meta; uint32_t *icon; };

static uint32_t mix(uint32_t a, uint32_t b, int t) { // t: 0..255
    uint32_t rb = (((a & 0xff00ff) * (255 - t) + (b & 0xff00ff) * t) >> 8) & 0xff00ff;
    uint32_t g = (((a & 0x00ff00) * (255 - t) + (b & 0x00ff00) * t) >> 8) & 0x00ff00;
    return rb | g;
}
// line[i] = mix(src[i], colour, t), four pixels at a time; the result is the same as mix()
// out = a * (256 - t) / 256 + b * t / 256 for n pixels (t: 0..256); the cross-dissolve between two backgrounds
static void mixImages(uint32_t *out, const uint32_t *a, const uint32_t *b, int t, int n) {
    const __m128i zero = _mm_setzero_si128(), wb = _mm_set1_epi16((short)t), wa = _mm_set1_epi16((short)(256 - t));
    for (int i = 0; i + 4 <= n; i += 4) {
        __m128i x = _mm_loadu_si128((const __m128i *)(a + i)), y = _mm_loadu_si128((const __m128i *)(b + i));
        __m128i lo = _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(_mm_unpacklo_epi8(x, zero), wa), _mm_mullo_epi16(_mm_unpacklo_epi8(y, zero), wb)), 8);
        __m128i hi = _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(_mm_unpackhi_epi8(x, zero), wa), _mm_mullo_epi16(_mm_unpackhi_epi8(y, zero), wb)), 8);
        _mm_storeu_si128((__m128i *)(out + i), _mm_packus_epi16(lo, hi));
    }
}
static void blendRow(uint32_t *out, const uint32_t *src, uint32_t colour, int t, int n) {
    int i = 0;
    const __m128i zero = _mm_setzero_si128();
    const __m128i keep = _mm_set1_epi16((short)(255 - t));
    const __m128i add = _mm_mullo_epi16(_mm_unpacklo_epi8(_mm_set1_epi32((int)(colour & 0xffffff)), zero), _mm_set1_epi16((short)t));
    const __m128i rgb = _mm_set1_epi32(0xffffff);
    for (; i + 4 <= n; i += 4) {
        __m128i p = _mm_loadu_si128((const __m128i *)(src + i));
        __m128i lo = _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(_mm_unpacklo_epi8(p, zero), keep), add), 8);
        __m128i hi = _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(_mm_unpackhi_epi8(p, zero), keep), add), 8);
        _mm_storeu_si128((__m128i *)(out + i), _mm_and_si128(_mm_packus_epi16(lo, hi), rgb));
    }
    for (; i < n; i++) out[i] = mix(src[i], colour, t);
}
static void put(uint32_t *fb, int x, int y, uint32_t c, int a) {
    if (a <= 0 || x < 0 || y < 0 || x >= W || y >= H) return;
    fb[y * W + x] = a >= 255 ? c : mix(fb[y * W + x], c, a);
}
// rounded rectangle; img (220x220) is stretched over it when given
static void rrect(uint32_t *fb, int x, int y, int w, int h, int r, uint32_t c, int a, const uint32_t *img = 0) {
    if (a <= 0 || w <= 0 || h <= 0) return;
    int i0 = x < 0 ? -x : 0, i1 = x + w > W ? W - x : w, j0 = y < 0 ? -y : 0, j1 = y + h > H ? H - y : h;
    if (i0 >= i1 || j0 >= j1) return;
    // the icon is 220x220; every pixel blends its four nearest icon pixels (bilinear), so a scaled icon is smooth, not blocky
    static int cx0[W], cx1[W], cfx[W];
    if (img)
        for (int i = i0; i < i1; i++) {
            int p = ((2 * i + 1) * 220 - w) * 128 / w; // position in the icon, 1/256 pixel units
            if (p < 0) p = 0;
            cx0[i] = p >> 8, cx1[i] = (p >> 8) < 219 ? (p >> 8) + 1 : 219, cfx[i] = p & 255;
        }
    for (int j = j0; j < j1; j++) {
        uint32_t *line = fb + (y + j) * W + x;
        const uint32_t *r0 = 0, *r1 = 0;
        int fy = 0;
        if (img) {
            int p = ((2 * j + 1) * 220 - h) * 128 / h;
            if (p < 0) p = 0;
            int y0 = p >> 8, y1 = y0 < 219 ? y0 + 1 : 219;
            fy = p & 255, r0 = img + y0 * 220, r1 = img + y1 * 220;
        }
        auto tex = [&](int i) -> uint32_t {
            uint32_t a0 = r0[cx0[i]], a1 = r0[cx1[i]], b0 = r1[cx0[i]], b1 = r1[cx1[i]];
            int fx = cfx[i], o = 0;
            for (int sh = 0; sh < 24; sh += 8) {
                int top = (int)((a0 >> sh) & 255) * (256 - fx) + (int)((a1 >> sh) & 255) * fx;
                int bot = (int)((b0 >> sh) & 255) * (256 - fx) + (int)((b1 >> sh) & 255) * fx;
                o |= (((top * (256 - fy) + bot * fy) >> 16) & 255) << sh;
            }
            return (uint32_t)o;
        };
        int dy = j < r ? r - j : (j >= h - r ? j - (h - r - 1) : 0);
        auto corner = [&](int i) { // smooth rounded corners
            int dx = i < r ? r - i : (i >= w - r ? i - (w - r - 1) : 0);
            float cov = dx && dy ? 0.5f + r - sqrtf((float)(dx * dx + dy * dy)) : 1.f;
            if (cov > 0) put(fb, x + i, y + j, r0 ? tex(i) : c, cov < 1 ? (int)(a * cov) : a);
        };
        int left = dy ? r : 0, right = dy ? w - r : w; // the straight part of this line
        if (left < i0) left = i0;
        if (right > i1) right = i1;
        if (left > right) left = right = i1;
        for (int i = i0; i < left; i++) corner(i);
        if (a >= 255) {
            if (r0)
                for (int i = left; i < right; i++) line[i] = tex(i);
            else
                for (int i = left; i < right; i++) line[i] = c;
        } else if (r0) {
            for (int i = left; i < right; i++) line[i] = mix(line[i], tex(i), a);
        } else if (right > left) blendRow(line + left, line + left, c, a, right - left);
        for (int i = right; i < i1; i++) corner(i);
    }
}
// letters are rendered by FreeType once and kept
struct Glyph { int left, top, w, h, advance; std::vector<uint8_t> a; };
struct FaceCache { int current = 0; std::unordered_map<uint64_t, Glyph> glyphs; };
static const Glyph &glyph(FT_Face f, int size, uint32_t ch) {
    static std::map<FT_Face, FaceCache> caches; // one cache per face; references stay valid when it grows
    FaceCache &c = caches[f];
    uint64_t key = (uint64_t)size << 32 | ch;
    auto found = c.glyphs.find(key);
    if (found != c.glyphs.end()) return found->second;
    if (c.current != size) FT_Set_Pixel_Sizes(f, 0, c.current = size);
    Glyph g = {0, 0, 0, 0, 0, {}};
    if (!FT_Load_Char(f, ch, FT_LOAD_RENDER)) {
        FT_GlyphSlot s = f->glyph;
        g.left = s->bitmap_left, g.top = s->bitmap_top, g.w = s->bitmap.width, g.h = s->bitmap.rows, g.advance = s->advance.x >> 6;
        g.a.resize((size_t)g.w * g.h);
        for (int j = 0; j < g.h; j++)
            for (int i = 0; i < g.w; i++) g.a[j * g.w + i] = s->bitmap.buffer[j * s->bitmap.pitch + i];
    }
    return c.glyphs[key] = g;
}
static uint32_t next(const std::string &s, size_t &p) { // one UTF-8 letter
    unsigned char b = s[p++];
    int extra = b >= 0xf0 ? 3 : b >= 0xe0 ? 2 : b >= 0xc0 ? 1 : 0;
    uint32_t ch = extra ? b & (0x3f >> extra) : b;
    while (extra-- && p < s.size()) ch = ch << 6 | (s[p++] & 0x3f);
    return ch;
}
static int text(uint32_t *fb, FT_Face f, int size, int x, int y, const std::string &s, uint32_t c, int a) {
    for (size_t p = 0; p < s.size();) {
        const Glyph &g = glyph(f, size, next(s, p));
        if (a > 0) { // clipped once per letter instead of once per pixel
            const int gx = x + g.left, gy = y - g.top;
            const int i0 = gx < 0 ? -gx : 0, i1 = gx + g.w > W ? W - gx : g.w;
            const int j0 = gy < 0 ? -gy : 0, j1 = gy + g.h > H ? H - gy : g.h;
            for (int j = j0; j < j1; j++) {
                const uint8_t *cover = g.a.data() + j * g.w;
                uint32_t *line = fb + (ptrdiff_t)(gy + j) * W + gx;
                for (int i = i0; i < i1; i++) {
                    if (!cover[i]) continue;
                    const int k = a >= 255 ? cover[i] : cover[i] * a / 255;
                    if (k >= 255) line[i] = c;
                    else if (k > 0) line[i] = mix(line[i], c, k);
                }
            }
        }
        x += g.advance;
    }
    return x;
}
static int width(FT_Face f, int size, const std::string &s) {
    int x = 0;
    for (size_t p = 0; p < s.size();) x += glyph(f, size, next(s, p)).advance;
    return x;
}
static void centered(uint32_t *fb, FT_Face f, int size, int cx, int y, const std::string &s, uint32_t c, int a) {
    text(fb, f, size, cx - width(f, size, s) / 2, y, s, c, a);
}
// optional faces the user copies to the console themselves (see main.cpp); without them the regular face is used
static FT_Face faceMedium = 0, faceLight = 0, faceBadge = 0; // faceBadge: a wordmark-style font for the PS4 badge
static void semibold(uint32_t *fb, FT_Face f, int size, int cx, int y, const std::string &s, uint32_t c, int a) {
    if (faceMedium) centered(fb, faceMedium, size, cx, y, s, c, a);
    else centered(fb, f, size, cx, y, s, c, a), centered(fb, f, size, cx + 1, y, s, c, a); // no medium face: fake it
}
// at most n characters; never cuts a UTF-8 letter in half
static std::string clip(const std::string &s, size_t n) {
    size_t count = 0;
    for (size_t p = 0; p < s.size(); p++)
        if ((s[p] & 0xc0) != 0x80 && count++ == n) return s.substr(0, p) + "...";
    return s;
}
// PS5-like button glyphs, drawn from shapes so they stay sharp
static float seg(float px, float py, float ax, float ay, float bx, float by) {
    float dx = bx - ax, dy = by - ay, t = ((px - ax) * dx + (py - ay) * dy) / (dx * dx + dy * dy);
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    return hypotf(px - ax - t * dx, py - ay - t * dy);
}
static float box(float px, float py, float hw, float hh, float r) {
    float qx = fabsf(px) - hw + r, qy = fabsf(py) - hh + r;
    return hypotf(fmaxf(qx, 0), fmaxf(qy, 0)) + fminf(fmaxf(qx, qy), 0) - r;
}
static int cover(float d) { return d < -0.5f ? 255 : d > 0.5f ? 0 : (int)((0.5f - d) * 255); }
// 0 L1, 1 R1, 2 cross, 3 square, 4 triangle, 5 options, 6 circle; returns x after the glyph
static int icon(uint32_t *fb, FT_Face f, int b, int x, int y) {
    const int w = b < 2 ? 64 : 44;
    for (int j = 0; j < 44; j++)
        for (int i = 0; i < w; i++) {
            float px = i + 0.5f - w / 2.f, py = j + 0.5f - 22, s = 100;
            float d = b < 2 ? box(px, py, 32, 19, 12) : b == 5 ? box(px, py, 22, 14, 14) : hypotf(px, py) - 21.5f;
            put(fb, x + i, y + j, 0xf4f5f8, cover(d));
            if (b == 2) s = fminf(seg(px, py, -8, -8, 8, 8), seg(px, py, 8, -8, -8, 8)) - 1.6f;
            if (b == 3) s = fabsf(box(px, py, 9, 9, 1)) - 1.6f;
            if (b == 4) s = fminf(seg(px, py, 0, -11, 10.5f, 7), fminf(seg(px, py, 10.5f, 7, -10.5f, 7), seg(px, py, -10.5f, 7, 0, -11))) - 1.6f;
            if (b == 5) s = fminf(seg(px, py, -8, -6, 8, -6), fminf(seg(px, py, -8, 0, 8, 0), seg(px, py, -8, 6, 8, 6))) - 1.3f;
            if (b == 6) s = fabsf(hypotf(px, py) - 10) - 1.6f;
            put(fb, x + i, y + j, 0x141824, cover(s));
        }
    if (b < 2) text(fb, f, 28, x + 17, y + 32, b ? "R1" : "L1", 0x141824, 255);
    return x + w + 12;
}
// round top-bar buttons: 0 HEN (star), 1 settings (gear), 2 power; 4x4 supersampled
static bool shape(int kind, float x, float y) {
    float r = hypotf(x, y);
    if (kind == 0) { // five-pointed star
        float t = fabsf(remainderf(atan2f(x, -y), 1.256637f));
        return (7.6f * 0.809f - 18) * r * sinf(t) - 7.6f * 0.5878f * (r * cosf(t) - 18) > 0;
    }
    if (kind == 1) return r > 6 && r < (cosf(8 * atan2f(y, x)) > 0 ? 17.5f : 13.5f);
    return (r > 11.5f && r < 15.5f && !(fabsf(x) < 6 && y < 0)) || (fabsf(x) < 2.3f && y > -18 && y < -1);
}
static void roundButton(uint32_t *fb, int kind, int x, int y, bool on, const uint32_t *logo = 0) {
    static uint8_t mask[3][64 * 64];
    static bool ready[3];
    if (!ready[kind]) { // 40x40 icon masks (icons.h), centred in the 64x64 button
        ready[kind] = true;
        const uint8_t *icon = kind == 0 ? ICON_STAR : kind == 1 ? ICON_GEAR : ICON_POWER;
        for (int j = 0; j < 40; j++)
            for (int i = 0; i < 40; i++) mask[kind][(j + 12) * 64 + i + 12] = icon[j * 40 + i];
    }
    if (!on && !logo) // soft shadow keeps white icons visible on a light wallpaper
        for (int j = 0; j < 62; j++)
            for (int i = 0; i < 62; i++) put(fb, x + i + 2, y + j + 2, 0, mask[kind][j * 64 + i] / 2);
    for (int j = 0; j < 64; j++)
        for (int i = 0; i < 64; i++) {
            float px = i + 0.5f - 32, py = j + 0.5f - 32;
            if (on) put(fb, x + i, y + j, 0xffffff, cover(hypotf(px, py) - 31.5f));
            if (!logo) put(fb, x + i, y + j, on ? 0x10131c : 0xffffff, mask[kind][j * 64 + i]);
            else if (i >= 10 && i < 54 && j >= 10 && j < 54) {
                uint32_t p = logo[(j - 10) * 44 + i - 10];
                put(fb, x + i, y + j, p & 0xffffff, p >> 24);
            }
        }
}
static void panel(uint32_t *fb, FT_Face f, const std::vector<std::string> &rows, int sel, int left, int top) {
    int w = 520;
    for (auto &row : rows)
        if (width(f, 32, row) + 110 > w) w = width(f, 32, row) + 110;
    if (left + w > W - 60) left = W - 60 - w;
    rrect(fb, left, top, w, 80 + 70 * (int)rows.size(), 32, 0x10162a, 245);
    for (int i = 0; i < (int)rows.size(); i++) {
        if (i == sel) rrect(fb, left + 24, top + 32 + i * 70, w - 48, 62, 20, 0xffffff, 60);
        text(fb, f, 32, left + 48, top + 75 + i * 70, rows[i], 0xffffff, 255);
    }
}
static const uint32_t *theme = 0; // picture for titles without a wallpaper of their own
// darkened wallpaper, prepared once per selection
static void compose(uint32_t *out, const uint32_t *wall) {
    if (!wall) wall = theme;
    for (int y = 0; y < H; y++) {
        // dark band under the top bar, open middle, darker again behind the cards
        float t = (float)y / H;
        int shade = t < 0.3f ? 100 - (int)(t / 0.3f * 76) : t < 0.6f ? 24 : 24 + (int)((t - 0.6f) / 0.4f * 150);
        uint32_t *line = out + y * W;
        if (wall) blendRow(line, wall + y * W, 0x05070d, shade, W);
        else {
            const uint32_t flat = mix(0x243a75, 0x05070d, shade);
            for (int x = 0; x < W; x++) line[x] = flat;
        }
        if (y > 300) { // left vignette behind the title block, fading in with the height
            static int vig[1100];
            if (!vig[0])
                for (int x = 0; x < 1100; x++) vig[x] = (int)(110.f * (1100 - x) * (1100 - x) / (1100.f * 1100.f) * 256);
            int rise = y < 560 ? (y - 300) * 256 / 260 : 256;
            for (int x = 0; x < 1100; x++) {
                int k = (vig[x] * rise) >> 16;
                if (k > 0) line[x] = mix(line[x], 0x05070d, k);
            }
        }
    }
}
static const uint32_t *logo = 0; // of the active HEN; without one the star is drawn
static std::string clockTime, clockDate; // top right corner
// what the trophy card under Play shows; filled by cardText() in details.h
static struct TrophyCard {
    std::string name, when; // the trophy earned last
    int grade = 0, got[5] = {0};
    void (*cup)(uint32_t *fb, int grade, int x, int y, int size, int alpha) = 0; // grade 0: the plain cup
} trophyCard;
static void roundButtons(uint32_t *fb, FT_Face f, int focus, const char *hen) {
    const char *name[3] = {hen, tr("Settings", "Настройки"), tr("Power", "Питание")};
    int clock = width(f, 38, clockTime);
    int left = 1833 - clock; // the time is right-aligned like on the PS5; no date
    for (int i = 0; i < 3; i++) {
        int cx = left - 119 - (2 - i) * 104;
        roundButton(fb, i, cx - 32, 31, focus == 4 + i, i ? 0 : logo);
        if (focus == 4 + i) centered(fb, f, 24, cx, 122, name[i], 0xffffff, 230);
    }
    text(fb, f, 38, left, 77, clockTime, 0xffffff, 255);
}
static std::string upper(std::string s) { // ASCII only
    for (auto &c : s)
        if (c >= 'a' && c <= 'z') c -= 32;
    return s;
}
// folder != "" means a folder is open; counts[i] >= 0 means tile i is a folder with that many items
static void draw(uint32_t *fb, FT_Face f, const std::vector<Game> &games, const std::vector<int> &counts, const std::string &folder,
                 int sel, float pos, const uint32_t *base, const std::string &status, int focus, int tab,
                 const std::set<std::string> &running, const char *hen, int fade,
                 const std::string &card1, const std::string &card2, int percent, float dash = 0,
                 const std::string &played = "") {
    memcpy(fb, base, W * H * 4);
    roundButtons(fb, f, focus, hen);
    if (folder.empty()) {
        if (focus == 2 || focus == 3) rrect(fb, focus == 2 ? 65 : 254, 31, 170, 64, 32, 0xffffff, 55);
        // no underline: the active tab is brighter and heavier
        if (tab) centered(fb, f, 36, 150, 75, tr("Games", "Игры"), 0xffffff, 150);
        else semibold(fb, f, 36, 150, 75, tr("Games", "Игры"), 0xffffff, 255);
        if (tab) semibold(fb, f, 36, 339, 75, tr("Media", "Медиа"), 0xffffff, 255);
        else centered(fb, f, 36, 339, 75, tr("Media", "Медиа"), 0xffffff, 150);
    } else {
        int x = text(fb, f, 40, 172, 75, clip(folder, 32), 0xffffff, 255);
        x = icon(fb, f, 6, x + 40, 39);
        text(fb, f, 26, x, 70, tr("Back", "Назад"), 0xffffff, 180);
    }
    for (int i = 0; i < (int)games.size(); i++) {
        float rel = i - pos, d = rel < 0 ? -rel : rel, k = d < 1 ? 1 - d : 0;
        int s = 106 + (int)(71 * k), r = 16 + (int)(9 * k), top = 127 - (int)(6 * k);
        // the selected tile sits at x=168; neighbours are 114 apart, with a wider gap on both sides of it
        int px = 168 + (int)(rel * 114) + (rel > 0 ? (int)(75 * (rel < 1 ? rel : 1)) : -(int)(5 * (rel > -1 ? -rel : 1)));
        if (px < -s || px > W) continue;
        if (k > 0.3f) rrect(fb, px - 3, top - 3, s + 6, s + 6, r + 3, 0x9aa6c4, (int)(150 * k)); // thin soft ring
        rrect(fb, px, top, s, s, r, 0x46557a, 255, games[i].icon);
        if (running.count(games[i].id)) { // green dot: this app is open
            rrect(fb, px + s - 24, top - 6, 30, 30, 15, 0xffffff, 255);
            rrect(fb, px + s - 20, top - 2, 22, 22, 11, 0x2ecc71, 255);
        }
    }
    text(fb, f, 30, 172, 470, status, 0xffffff, 230);
    if (games.empty()) {
        if (dash > 0) return; // the widgets or favourites are there
        text(fb, f, 48, 172, 690, folder.empty() ? tr("Nothing here", "Здесь пусто") : tr("The folder is empty", "Папка пуста"), 0xffffff, 255);
        int x = icon(fb, f, 5, 172, 750);
        text(fb, f, 30, x, 782, folder.empty() ? tr("Create a folder", "Создать папку") : tr("Choose games and apps", "Выбрать игры и приложения"), 0xffffff, 200);
        return;
    }
    int shown = dash < 0.5f ? (int)(fade * (1 - dash * 2)) : 0; // gives way to the widgets
    if (!shown) return; // hidden while scrolling: nothing to draw
    auto a = [shown](int v) { return v * shown / 255; }; // the whole lower block fades in
    bool dir = counts[sel] >= 0, open = running.count(games[sel].id), play = focus == 8; // like the PS5: Play lights up only when it has focus
    // platform badge and name next to the selected tile
    bool lib = games[sel].id == "L:";
    if (!dir && !lib) {
        rrect(fb, 357, 247, 76, 32, 5, 0xffffff, a(255));
        if (faceBadge) centered(fb, faceBadge, 14, 395, 268, "PS4", 0x10131c, a(255));
        else centered(fb, f, 21, 395, 271, "PS4", 0x10131c, a(255));
    }
    text(fb, faceLight ? faceLight : f, 30, dir || lib ? 357 : 447, 276, upper(clip(games[sel].name, 44)), 0xffffff, a(235));
    // games: the big title and tagline you see on the PS5 are part of the game's own background art, so nothing is drawn there;
    // folders and the library have no art, so they get their name and a count
    int end = 172;
    if (dir || lib) {
        text(fb, f, 72, 172, 672, clip(games[sel].name, 44), 0xffffff, a(255));
        std::string sub = lib ? std::string(tr("Items: ", "Элементов: ")) + std::to_string(counts[sel]) : std::string(tr("Folder. Items: ", "Папка. Элементов: ")) + std::to_string(counts[sel]);
        end = text(fb, f, 30, 174, 760, sub, 0xffffff, a(200)) + 40;
    }
    if (open) text(fb, f, 30, end, dir || lib ? 760 : 520, tr("Running now", "Запущено"), 0x2ecc71, a(255));
    rrect(fb, 172, 845, 332, 71, 35, 0xffffff, a(play ? 255 : 38));
    const char *label = dir ? tr("Open", "Открыть") : open ? tr("Resume", "Вернуться") : tab ? tr("Open", "Открыть") : tr("Play Game", "Играть");
    semibold(fb, f, 30, 338, 891, label, play ? 0x10131c : 0xffffff, a(255));
    rrect(fb, 522, 845, 71, 71, 35, 0xffffff, a(focus == 1 ? 255 : 30));
    for (int k = 0; k < 3; k++) // the three dots
        rrect(fb, 540 + k * 17, 877, 7, 7, 3, focus == 1 ? 0x10131c : 0xffffff, a(255));
    if (dir) return;
    if (!played.empty()) { // PS5-style pills: progress and play time, right edge fixed
        const int top = 864, high = 52;
        int w = 66 + width(f, 26, played), x = 1747 - w;
        rrect(fb, x, top, w, high, 12, 0x0b0d12, a(200));
        rrect(fb, x + 18, top + 15, 22, 22, 11, 0xffffff, a(255)); // clock face and hands
        rrect(fb, x + 28, top + 19, 3, 9, 1, 0x0b0d12, a(255));
        rrect(fb, x + 28, top + 25, 8, 3, 1, 0x0b0d12, a(255));
        text(fb, f, 26, x + 50, top + 35, played, 0xffffff, a(255));
        if (percent >= 0) {
            std::string done = std::to_string(percent) + "%";
            w = 68 + width(f, 26, done), x -= w + 26;
            rrect(fb, x, top, w, high, 12, 0x0b0d12, a(200));
            rrect(fb, x + 18, top + 31, 7, 6, 1, 0xffffff, a(255)); // three steps and a marker
            rrect(fb, x + 26, top + 26, 7, 11, 1, 0xffffff, a(255));
            rrect(fb, x + 34, top + 20, 7, 17, 1, 0xffffff, a(255));
            rrect(fb, x + 21, top + 16, 8, 8, 4, 0xffffff, a(255));
            text(fb, f, 26, x + 52, top + 35, done, 0xffffff, a(255));
        }
    }
    // cards along the bottom edge, cut off by the screen like on the PS5 (three slots of 504 px, 32 px apart)
    { // information card
        bool on = focus == 9;
        uint32_t ink = on ? 0x10131c : 0xffffff;
        rrect(fb, 708, 982, 504, 140, 18, on ? 0xffffff : 0x0b0d14, a(on ? 255 : 215));
        text(fb, f, 26, 736, 1034, card1, ink, a(200));
        text(fb, f, 30, 736, 1088, tr("Information", "Сведения"), ink, a(255));
    }
    bool on = focus == 10;
    uint32_t ink = on ? 0x10131c : 0xffffff;
    const TrophyCard &t = trophyCard;
    rrect(fb, 172, 982, 504, 140, 18, on ? 0xffffff : 0x0b0d14, a(on ? 255 : 215));
    text(fb, f, 30, 188, 1088, tr("Trophies", "Трофеи"), ink, a(255));
    if (card2.empty() || percent < 0 || !t.cup) { // still loading, or the game has no trophies
        text(fb, f, 26, 200, 1034, card2.empty() ? std::string(tr("Loading...", "Загрузка...")) : card2, ink, a(200));
        return;
    }
    for (int k = 1; k < 5; k++) { // platinum, gold, silver, bronze: the cup and how many are earned
        int cx = 190 + (k - 1) * 88;
        t.cup(fb, k, cx, 1000, 36, a(255));
        text(fb, f, 30, cx + 44, 1034, std::to_string(t.got[k]), ink, a(255));
    }
}
}
