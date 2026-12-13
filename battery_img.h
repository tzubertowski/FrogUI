/* battery_img.h - PNG image set for the battery indicator (header-only; shared by
 * picoarch and the FrogUI core, each supplying its own PNG decoder).
 *
 * Files (RGBA PNG, any size, drawn scaled to the indicator): in /mnt/sdcard/frogui/battery/
 *     level_0..5.png      0-5 lit segments (segs = (pct + 10) / 20), coloured by level:
 *                         green 4-5, blue 2-3, red 0-1  (= "Battery Colour Mode" on)
 *     green_1..3.png      the same 1-3 segment levels in plain green (colour mode off)
 *     charging_0..5.png   plugged in
 * tf_batt_pick() chooses the file: colour mode off => green, except red when critical (<= 15 %).
 * Missing/unreadable file => tf_batt_get() returns NULL and the caller keeps its
 * built-in drawing.  Opacity (20-100 %) multiplies the image's own alpha.
 * Integer maths only (this CPU's FPU is unreliable).  Needs <stdio.h> <stdlib.h> <string.h>.
 */
#ifndef TF_BATTERY_IMG_H
#define TF_BATTERY_IMG_H

#define TF_BATT_DIR "/mnt/sdcard/frogui/battery"
#define TF_BATT_MAXDIM 512

/* Returns a malloc()ed w*h*4 RGBA8 buffer (straight alpha), or NULL. */
typedef unsigned char *(*tf_batt_decode_fn)(const char *path, int *w, int *h);

typedef struct { int w, h; unsigned char *px; } tf_batt_img;

static inline int tf_batt_segs(int pct)
{
	int s = (pct + 10) / 20;
	return s < 0 ? 0 : (s > 5 ? 5 : s);
}

/* Box-filter resample of straight-alpha RGBA, weighting colour by alpha. */
static inline unsigned char *tf_batt_scale(const unsigned char *src, int sw, int sh, int dw, int dh)
{
	unsigned char *out = (unsigned char *)malloc((size_t)dw * dh * 4);
	if (!out) return NULL;
	for (int dy = 0; dy < dh; dy++) {
		int y0 = dy * sh / dh, y1 = ((dy + 1) * sh + dh - 1) / dh;
		if (y1 <= y0) y1 = y0 + 1;
		if (y1 > sh) y1 = sh;
		for (int dx = 0; dx < dw; dx++) {
			int x0 = dx * sw / dw, x1 = ((dx + 1) * sw + dw - 1) / dw;
			if (x1 <= x0) x1 = x0 + 1;
			if (x1 > sw) x1 = sw;
			unsigned long sr = 0, sg = 0, sb = 0, sa = 0;
			int n = 0;
			for (int y = y0; y < y1; y++)
				for (int x = x0; x < x1; x++) {
					const unsigned char *p = src + ((size_t)y * sw + x) * 4;
					sr += (unsigned long)p[0] * p[3]; sg += (unsigned long)p[1] * p[3];
					sb += (unsigned long)p[2] * p[3]; sa += p[3]; n++;
				}
			unsigned char *o = out + ((size_t)dy * dw + dx) * 4;
			if (!sa || !n) { o[0] = o[1] = o[2] = o[3] = 0; continue; }
			o[0] = (unsigned char)(sr / sa); o[1] = (unsigned char)(sg / sa);
			o[2] = (unsigned char)(sb / sa); o[3] = (unsigned char)(sa / n);
		}
	}
	return out;
}

enum { TF_BATT_LEVEL = 0, TF_BATT_CHARGING = 1, TF_BATT_GREEN = 2, TF_BATT_FAMILIES = 3 };

/* Which image family / segment count to show.  Colour mode on: level colours.
 * Off: plain green, red only when critical (<= 15 %) - the stock behaviour. */
static inline void tf_batt_pick(int color_mode, int charging, int pct, int *fam, int *segs)
{
	int s = tf_batt_segs(pct);
	*segs = s;
	if (charging) *fam = TF_BATT_CHARGING;
	else if (color_mode || s >= 4 || pct <= 15) *fam = TF_BATT_LEVEL;
	else *fam = TF_BATT_GREEN;
}

/* Cached, scaled image for (family, segs) at dw x dh; NULL if unavailable. */
static inline const tf_batt_img *tf_batt_get(tf_batt_decode_fn dec, int fam, int segs, int dw, int dh)
{
	static tf_batt_img cache[TF_BATT_FAMILIES][6];
	static unsigned char tried[TF_BATT_FAMILIES][6];
	static int cw, ch;
	if (dw < 4 || dh < 4 || dw > TF_BATT_MAXDIM || dh > TF_BATT_MAXDIM) return NULL;
	if (segs < 0) segs = 0;
	if (segs > 5) segs = 5;
	if (fam < 0 || fam >= TF_BATT_FAMILIES) return NULL;
	if (dw != cw || dh != ch) {                 /* indicator size changed: drop the scaled copies */
		for (int c = 0; c < TF_BATT_FAMILIES; c++)
			for (int s = 0; s < 6; s++) { free(cache[c][s].px); cache[c][s].px = NULL; tried[c][s] = 0; }
		cw = dw; ch = dh;
	}
	if (!tried[fam][segs]) {
		char path[160];
		int w = 0, h = 0;
		tried[fam][segs] = 1;
		static const char *const fname[TF_BATT_FAMILIES] = { "level", "charging", "green" };
		snprintf(path, sizeof path, TF_BATT_DIR "/%s_%d.png", fname[fam], segs);
		unsigned char *px = dec(path, &w, &h);
		if (px) {
			if (w >= 1 && h >= 1 && w <= TF_BATT_MAXDIM && h <= TF_BATT_MAXDIM) {
				unsigned char *sc = tf_batt_scale(px, w, h, dw, dh);
				if (sc) { cache[fam][segs].w = dw; cache[fam][segs].h = dh; cache[fam][segs].px = sc; }
			}
			free(px);
		}
	}
	return cache[fam][segs].px ? &cache[fam][segs] : NULL;
}

/* Alpha-blend onto an RGB565 framebuffer at (x,y); opacity 0-100 scales the image alpha. */
static inline void tf_batt_blit565(unsigned short *fb, int pitch, int fbw, int fbh, int x, int y,
                                   const tf_batt_img *im, int opacity)
{
	if (opacity < 0) opacity = 0;
	if (opacity > 100) opacity = 100;
	for (int j = 0; j < im->h; j++) {
		if (y + j < 0 || y + j >= fbh) continue;
		for (int i = 0; i < im->w; i++) {
			if (x + i < 0 || x + i >= fbw) continue;
			const unsigned char *p = im->px + ((size_t)j * im->w + i) * 4;
			int a = p[3] * opacity / 100;
			if (!a) continue;
			unsigned short *d = &fb[(size_t)(y + j) * pitch + x + i];
			int dr = (*d >> 11) & 31, dg = (*d >> 5) & 63, db = *d & 31;
			dr = (dr << 3) | (dr >> 2); dg = (dg << 2) | (dg >> 4); db = (db << 3) | (db >> 2);
			int r = (p[0] * a + dr * (255 - a)) / 255;
			int g = (p[1] * a + dg * (255 - a)) / 255;
			int b = (p[2] * a + db * (255 - a)) / 255;
			*d = (unsigned short)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
		}
	}
}

#endif
