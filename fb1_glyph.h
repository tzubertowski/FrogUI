/* fb1_glyph.h - find, hide and redraw cubevol's battery glyph on /dev/fb1.
 *
 * Header-only, shared verbatim by picoarch (main.c) and FrogUI
 * (frogui_libretro.c). The includer must already have pulled in <stdio.h>,
 * <string.h>, <stdlib.h>, <fcntl.h>, <unistd.h>, <sys/ioctl.h>, <sys/mman.h>,
 * <linux/fb.h>, and may define FB1G_LOG(fmt, ...) before including this file.
 *
 * Why it looks for the glyph instead of assuming a corner: fb1 is the panel's
 * NATIVE buffer. On the SF3500 that is 480x854 portrait while the UI is shown
 * rotated, so "top-right of the screen" is a different corner of the buffer
 * (and the glyph is drawn rotated). R36SX-class devices are upright. Rather
 * than hardcode per device, scan the four corners of the visible page for the
 * pixels cubevol drew, remember that rectangle, and infer the rotation from
 * which corner it is in. The screen's top-right is: buffer top-left when the
 * panel image is the buffer turned 90 cw (glyph stored turned 90 ccw), buffer
 * bottom-right when it is turned 90 ccw (glyph stored turned 90 cw), buffer
 * top-right when not rotated, buffer bottom-left when turned 180.
 * FB1G_ROT_x below names how the glyph is STORED relative to upright.
 *
 * The rectangle is cached in FB1G_CACHE so the next process in the
 * FrogUI <-> picoarch exec chain does not need the glyph to still be there.
 */
#ifndef FB1_GLYPH_H
#define FB1_GLYPH_H

#ifndef FB1G_LOG
#define FB1G_LOG(...) do {} while (0)
#endif
#ifndef FB1G_CACHE
#define FB1G_CACHE "/tmp/tf_fb1_glyph"
#endif
#ifndef FB1G_PIX
#define FB1G_PIX FB1G_CACHE ".pix"
#endif

/* HDMI.  cubevol learns the cable state with ioctl(/dev/hdmi, 0x40041c02) (non-zero = connected,
 * disassembled from get_hdmi_tx_state).  On connect it turns the MIPI panel off, picks a TV system from
 * the EDID and re-initialises the main plane UNROTATED; fb1 (this overlay) stays a fixed 480x854 portrait
 * ARGB page - it has only that one mode and a 1:1 scale in the DTB - so a glyph rotated to suit the
 * panel is not guaranteed to land anywhere sensible on a TV.  Drawing our warning on fb1 is therefore
 * panel-only; this probe lets us skip it.  Read-only: one persistent descriptor, no other ioctl.
 * Drop /mnt/sdcard/frogui/no_hdmi_probe to disable the probe entirely (reports "not connected"). */
#include <time.h>
#define FB1G_HDMI_IOC_GET 0x40041c02u
static int fb1g_hdmi_connected(void) {
	static int fd = -2, state;
	static time_t last;
	time_t now = time(NULL);
	if (fd == -2) {
		fd = access("/mnt/sdcard/frogui/no_hdmi_probe", F_OK) == 0 ? -1 : open("/dev/hdmi", O_RDONLY);
		last = 0;
	}
	if (fd < 0) return 0;
	if (last && now - last < 2) return state;
	last = now;
	int v = 0;
	if (ioctl(fd, FB1G_HDMI_IOC_GET, &v) < 0) v = 0;
	if ((v != 0) != state) FB1G_LOG("fb1g: HDMI %s\n", v ? "connected" : "disconnected");
	state = v != 0;
	return state;
}

enum { FB1G_ROT_NONE = 0, FB1G_ROT_CW = 1, FB1G_ROT_CCW = 2, FB1G_ROT_180 = 3 };
#define FB1G_WIN 160            /* corner search window, px */
#define FB1G_MAX 120            /* largest plausible glyph side, px */
#define FB1G_SAVE_MAX (FB1G_MAX * FB1G_MAX * 4)

static struct {
	int fd, opened;                 /* zero-init (.bss): the save buffer must not land in .data */
	int mapped;
	unsigned char *mem; size_t len;
	int pitch, bpp, xres, yres, xoff, yoff;
	struct fb_var_screeninfo vi;
	int have;                       /* rectangle known */
	int x, y, w, h, rot;            /* rectangle in buffer coords (absolute row) */
	unsigned last_try;              /* throttle for detection */
	int drawn;                      /* warning glyph currently on screen */
	unsigned char save[FB1G_SAVE_MAX];
	unsigned char stock[FB1G_SAVE_MAX];   /* last real cubevol paint of the glyph, for putting it back */
	int stock_valid;
} fb1g;

static int fb1g_open(void) {
	if (fb1g.mapped) return 1;
	if (!fb1g.opened) { fb1g.fd = open("/dev/fb1", O_RDWR); fb1g.opened = 1; }
	if (fb1g.fd < 0) { fb1g.opened = 0; return 0; }   /* fb1 may not be ready yet: retry later */
	struct fb_fix_screeninfo fi;
	if (ioctl(fb1g.fd, FBIOGET_VSCREENINFO, &fb1g.vi) != 0) return 0;
	if (ioctl(fb1g.fd, FBIOGET_FSCREENINFO, &fi) != 0 || fi.smem_len == 0) return 0;
	void *m = mmap(NULL, fi.smem_len, PROT_READ | PROT_WRITE, MAP_SHARED, fb1g.fd, 0);
	if (m == MAP_FAILED) return 0;
	fb1g.mem = m; fb1g.len = fi.smem_len;
	fb1g.bpp = fb1g.vi.bits_per_pixel / 8;
	fb1g.xres = fb1g.vi.xres; fb1g.yres = fb1g.vi.yres;
	fb1g.pitch = fi.line_length ? (int)fi.line_length : fb1g.xres * fb1g.bpp;
	if ((fb1g.bpp != 4 && fb1g.bpp != 2) || fb1g.pitch <= 0 || fb1g.xres <= 0 || fb1g.yres <= 0) {
		munmap(m, fi.smem_len); fb1g.mem = NULL; return 0;
	}
	fb1g.mapped = 1;
	FB1G_LOG("fb1g: fb1 %dx%d bpp=%d pitch=%d virt=%ux%u off=%u,%u smem=%zu fmt r%u/%u g%u/%u b%u/%u a%u/%u\n",
	         fb1g.xres, fb1g.yres, fb1g.bpp * 8, fb1g.pitch, fb1g.vi.xres_virtual, fb1g.vi.yres_virtual,
	         fb1g.vi.xoffset, fb1g.vi.yoffset, fb1g.len,
	         fb1g.vi.red.offset, fb1g.vi.red.length, fb1g.vi.green.offset, fb1g.vi.green.length,
	         fb1g.vi.blue.offset, fb1g.vi.blue.length, fb1g.vi.transp.offset, fb1g.vi.transp.length);
	return 1;
}

static unsigned fb1g_get(int x, int y) {
	unsigned char *p = fb1g.mem + (size_t)y * fb1g.pitch + (size_t)x * fb1g.bpp;
	return fb1g.bpp == 4 ? *(unsigned *)p : *(unsigned short *)p;
}
static void fb1g_put(int x, int y, unsigned v) {
	unsigned char *p = fb1g.mem + (size_t)y * fb1g.pitch + (size_t)x * fb1g.bpp;
	if (fb1g.bpp == 4) *(unsigned *)p = v; else *(unsigned short *)p = (unsigned short)v;
}
static int fb1g_in_bounds(int x, int y, int w, int h) {
	return x >= 0 && y >= 0 && w > 0 && h > 0 && x + w <= fb1g.xres + fb1g.xoff &&
	       (size_t)(y + h) * fb1g.pitch <= fb1g.len && (size_t)(x + w) * fb1g.bpp <= (size_t)fb1g.pitch;
}

static void fb1g_cache_write(void) {
	FILE *f = fopen(FB1G_CACHE, "w");     /* /tmp (tmpfs), never the SD card */
	if (!f) return;
	fprintf(f, "%d %d %d %d %d\n", fb1g.x, fb1g.y, fb1g.w, fb1g.h, fb1g.rot);
	fclose(f);
}

/* Dump the rectangle as ASCII once, so the logs show the real glyph shape. */
static void fb1g_log_shape(void) {
	char line[FB1G_MAX + 1];
	unsigned vals[6] = {0}; int cnt[6] = {0}, nv = 0;
	for (int j = 0; j < fb1g.h; j++)
		for (int i = 0; i < fb1g.w; i++) {
			unsigned v = fb1g_get(fb1g.x + i, fb1g.y + j); int k;
			if (!v) continue;
			for (k = 0; k < nv && vals[k] != v; k++) ;
			if (k == nv) { if (nv == 6) continue; vals[nv++] = v; }
			cnt[k]++;
		}
	for (int k = 0; k < nv; k++) FB1G_LOG("fb1g: colour %08x x%d\n", vals[k], cnt[k]);
	for (int j = 0; j < fb1g.h && j < FB1G_MAX; j++) {
		int n = 0;
		for (int i = 0; i < fb1g.w && n < FB1G_MAX; i++) line[n++] = fb1g_get(fb1g.x + i, fb1g.y + j) ? '#' : '.';
		line[n] = 0;
		FB1G_LOG("fb1g: shape %02d %s\n", j, line);
	}
}

/* Remember the glyph exactly as cubevol painted it, so it can be put back when
 * the indicator is switched on again (cubevol only repaints on a charge tick).
 * Skipped while our own warning glyph is on screen. Mirrored to /tmp so the
 * next process in the exec chain has it even if the plane was already wiped. */
static void fb1g_snapshot(void) {
	if (!fb1g.have || !fb1g.mapped || fb1g.drawn) return;
	size_t rb = (size_t)fb1g.w * fb1g.bpp, total = rb * fb1g.h;
	if (total > sizeof fb1g.stock || !fb1g_in_bounds(fb1g.x, fb1g.y, fb1g.w, fb1g.h)) return;
	int any = 0;
	for (int j = 0; j < fb1g.h && !any; j++)
		for (int i = 0; i < fb1g.w; i++) if (fb1g_get(fb1g.x + i, fb1g.y + j)) { any = 1; break; }
	if (!any) return;
	unsigned char tmp[FB1G_SAVE_MAX];
	for (int j = 0; j < fb1g.h; j++)
		memcpy(tmp + j * rb, fb1g.mem + (size_t)(fb1g.y + j) * fb1g.pitch + (size_t)fb1g.x * fb1g.bpp, rb);
	if (fb1g.stock_valid && memcmp(tmp, fb1g.stock, total) == 0) return;
	memcpy(fb1g.stock, tmp, total); fb1g.stock_valid = 1;
	FILE *f = fopen(FB1G_PIX, "wb");      /* /tmp (tmpfs) */
	if (f) { fwrite(fb1g.stock, 1, total, f); fclose(f); }
}

static void fb1g_load_stock_file(void) {
	size_t total = (size_t)fb1g.w * fb1g.bpp * fb1g.h;
	if (fb1g.stock_valid || total > sizeof fb1g.stock) return;
	FILE *f = fopen(FB1G_PIX, "rb");
	if (!f) return;
	if (fread(fb1g.stock, 1, total, f) == total) fb1g.stock_valid = 1;
	fclose(f);
}

/* Find the glyph. Returns 1 when the rectangle is known (cached or scanned). */
static int fb1g_locate(void) {
	if (fb1g.have) return 1;
	if (!fb1g_open()) return 0;
	fb1g.xoff = fb1g.vi.xoffset; fb1g.yoff = fb1g.vi.yoffset;

	/* 1. cache from an earlier process in this boot */
	FILE *f = fopen(FB1G_CACHE, "r");
	if (f) {
		int x, y, w, h, r;
		if (fscanf(f, "%d %d %d %d %d", &x, &y, &w, &h, &r) == 5 && r >= 0 && r <= 3 &&
		    w > 0 && h > 0 && w <= FB1G_MAX && h <= FB1G_MAX && fb1g_in_bounds(x, y, w, h)) {
			fb1g.x = x; fb1g.y = y; fb1g.w = w; fb1g.h = h; fb1g.rot = r; fb1g.have = 1;
			FB1G_LOG("fb1g: rect from cache %d,%d %dx%d rot=%d\n", x, y, w, h, r);
		}
		fclose(f);
		if (fb1g.have) { fb1g_load_stock_file(); fb1g_snapshot(); return 1; }
	}

	/* 2. scan the four corner windows of the visible page */
	int win = FB1G_WIN; if (win > fb1g.xres / 2) win = fb1g.xres / 2; if (win > fb1g.yres / 2) win = fb1g.yres / 2;
	struct { int x0, y0, rot; const char *name; } c[4] = {
		{ fb1g.xoff,                  fb1g.yoff,                  FB1G_ROT_CCW,  "top-left"     },
		{ fb1g.xoff + fb1g.xres - win, fb1g.yoff,                  FB1G_ROT_NONE, "top-right"    },
		{ fb1g.xoff,                  fb1g.yoff + fb1g.yres - win, FB1G_ROT_180,  "bottom-left"  },
		{ fb1g.xoff + fb1g.xres - win, fb1g.yoff + fb1g.yres - win, FB1G_ROT_CW,  "bottom-right" },
	};
	int best = -1, bestn = 0, bx0 = 0, by0 = 0, bx1 = 0, by1 = 0;
	for (int k = 0; k < 4; k++) {
		int n = 0, x0 = 1 << 30, y0 = 1 << 30, x1 = -1, y1 = -1;
		if (!fb1g_in_bounds(c[k].x0, c[k].y0, win, win)) continue;
		for (int j = 0; j < win; j++)
			for (int i = 0; i < win; i++)
				if (fb1g_get(c[k].x0 + i, c[k].y0 + j)) {
					n++;
					if (c[k].x0 + i < x0) x0 = c[k].x0 + i;
					if (c[k].x0 + i > x1) x1 = c[k].x0 + i;
					if (c[k].y0 + j < y0) y0 = c[k].y0 + j;
					if (c[k].y0 + j > y1) y1 = c[k].y0 + j;
				}
		FB1G_LOG("fb1g: scan %-12s nonzero=%d bbox=%d,%d..%d,%d\n", c[k].name, n, n ? x0 : -1, n ? y0 : -1, n ? x1 : -1, n ? y1 : -1);
		if (n > bestn) { best = k; bestn = n; bx0 = x0; by0 = y0; bx1 = x1; by1 = y1; }
	}
	if (best < 0 || bestn < 8 || bx1 - bx0 + 1 > FB1G_MAX || by1 - by0 + 1 > FB1G_MAX) {
		FB1G_LOG("fb1g: no glyph found (best=%d n=%d)\n", best, bestn);
		return 0;
	}
	fb1g.x = bx0; fb1g.y = by0; fb1g.w = bx1 - bx0 + 1; fb1g.h = by1 - by0 + 1;
	/* A landscape glyph that is taller than wide was rotated by the panel. */
	fb1g.rot = c[best].rot;
	fb1g.have = 1;
	FB1G_LOG("fb1g: glyph %s rect=%d,%d %dx%d rot=%d nonzero=%d\n", c[best].name, fb1g.x, fb1g.y, fb1g.w, fb1g.h, fb1g.rot, bestn);
	fb1g_log_shape();
	fb1g_cache_write();
	fb1g_snapshot();
	return 1;
}

/* Throttled locate for per-frame callers (never scans more than ~1/s). */
static __attribute__((unused)) int fb1g_locate_throttled(unsigned now_ms) {
	if (fb1g.have) return 1;
	if (fb1g.last_try && now_ms - fb1g.last_try < 1000) return 0;
	fb1g.last_try = now_ms ? now_ms : 1;
	return fb1g_locate();
}

/* Zero the glyph rectangle (plus a 1px margin). Cheap: a few dozen rows. */
static __attribute__((unused)) void fb1g_hide(void) {
	if (!fb1g.have || !fb1g.mapped || fb1g.drawn) return;
	fb1g_snapshot();                         /* keep the latest real paint before wiping it */
	int x = fb1g.x > 0 ? fb1g.x - 1 : 0, y = fb1g.y > 0 ? fb1g.y - 1 : 0;
	int w = fb1g.w + 2, h = fb1g.h + 2;
	if (x + w > fb1g.xres + fb1g.xoff) w = fb1g.xres + fb1g.xoff - x;
	if (!fb1g_in_bounds(x, y, w, h)) return;
	for (int j = 0; j < h; j++)
		memset(fb1g.mem + (size_t)(y + j) * fb1g.pitch + (size_t)x * fb1g.bpp, 0, (size_t)w * fb1g.bpp);
}

static unsigned fb1g_pack(int r, int g, int b) {
	const struct fb_var_screeninfo *vi = &fb1g.vi;
	if (fb1g.bpp == 2)
		return ((r >> (8 - vi->red.length)) << vi->red.offset) | ((g >> (8 - vi->green.length)) << vi->green.offset) |
		       ((b >> (8 - vi->blue.length)) << vi->blue.offset) |
		       (vi->transp.length ? (((1u << vi->transp.length) - 1) << vi->transp.offset) : 0);
	return ((unsigned)r << vi->red.offset) | ((unsigned)g << vi->green.offset) | ((unsigned)b << vi->blue.offset) |
	       (vi->transp.length ? (0xFFu << vi->transp.offset) : 0xFF000000u);
}

/* Colour of the upright glyph at (lx,ly), gw x gh, fill = pct. 0 = transparent. */
static unsigned fb1g_glyph_px(int lx, int ly, int gw, int gh, int pct, unsigned white, unsigned dark, unsigned red) {
	int nub = gw / 10; if (nub < 2) nub = 2;
	int body = gw - nub, bd = gh / 8; if (bd < 1) bd = 1;
	if (lx >= body) return (ly >= gh / 3 && ly < gh - gh / 3) ? white : 0;
	if (ly < bd || ly >= gh - bd || lx < bd || lx >= body - bd) return white;
	int ix0 = bd + 1, ix1 = body - bd - 1, iy0 = bd + 1, iy1 = gh - bd - 1;
	if (ly < iy0 || ly >= iy1 || lx < ix0 || lx >= ix1) return dark;
	int fw = (ix1 - ix0) * (pct > 100 ? 100 : (pct < 0 ? 0 : pct)) / 100; if (fw < 1) fw = 1;
	return lx < ix0 + fw ? red : dark;
}

/* Put cubevol's last real glyph paint back (indicator switched on). 1 = done. */
static __attribute__((unused)) int fb1g_restore_stock(void) {
	if (!fb1g_locate() || !fb1g.stock_valid || fb1g.drawn) return 0;
	size_t rb = (size_t)fb1g.w * fb1g.bpp;
	if (!fb1g_in_bounds(fb1g.x, fb1g.y, fb1g.w, fb1g.h)) return 0;
	for (int j = 0; j < fb1g.h; j++)
		memcpy(fb1g.mem + (size_t)(fb1g.y + j) * fb1g.pitch + (size_t)fb1g.x * fb1g.bpp, fb1g.stock + j * rb, rb);
	return 1;
}

static __attribute__((unused)) void fb1g_undraw(void) {
	if (!fb1g.drawn) return;
	for (int j = 0; j < fb1g.h; j++)
		memcpy(fb1g.mem + (size_t)(fb1g.y + j) * fb1g.pitch + (size_t)fb1g.x * fb1g.bpp,
		       fb1g.save + (size_t)j * fb1g.w * fb1g.bpp, (size_t)fb1g.w * fb1g.bpp);
	fb1g.drawn = 0;
}

/* Draw the warning glyph filling the located rectangle, rotated to match the
 * panel. Returns 1 if drawn. Saves the pixels underneath for fb1g_undraw(). */
static void fb1g_render(int pct);
static __attribute__((unused)) int fb1g_draw(int pct) {
	if (fb1g_hdmi_connected()) return 0;        /* panel-only overlay, see fb1g_hdmi_connected() */
	if (!fb1g_locate() || !fb1g.mapped) return 0;
	if ((size_t)fb1g.w * fb1g.h * fb1g.bpp > sizeof fb1g.save) return 0;
	fb1g_undraw();
	fb1g_snapshot();                         /* the real glyph, if still there, before we cover it */
	for (int j = 0; j < fb1g.h; j++)
		memcpy(fb1g.save + (size_t)j * fb1g.w * fb1g.bpp,
		       fb1g.mem + (size_t)(fb1g.y + j) * fb1g.pitch + (size_t)fb1g.x * fb1g.bpp, (size_t)fb1g.w * fb1g.bpp);
	fb1g.drawn = 1;
	fb1g_render(pct);
	return 1;
}

/* Paint our own glyph with nothing saved and nothing to undo: the fallback when
 * the indicator is switched on and no real cubevol paint was ever captured. */
static __attribute__((unused)) int fb1g_paint(int pct) {
	if (fb1g_hdmi_connected()) return 0;
	if (!fb1g_locate() || !fb1g.mapped || fb1g.drawn || pct < 0) return 0;
	fb1g_render(pct);
	return 1;
}

static void fb1g_render(int pct) {
	int swap = (fb1g.rot == FB1G_ROT_CW || fb1g.rot == FB1G_ROT_CCW);
	int gw = swap ? fb1g.h : fb1g.w, gh = swap ? fb1g.w : fb1g.h;   /* upright glyph size */
	unsigned white = fb1g_pack(255, 255, 255), dark = fb1g_pack(16, 16, 16), red = fb1g_pack(255, 40, 40);
	for (int py = 0; py < fb1g.h; py++) {
		for (int px = 0; px < fb1g.w; px++) {
			int lx, ly;               /* inverse of the panel rotation */
			switch (fb1g.rot) {
			case FB1G_ROT_CW:  lx = py;               ly = gh - 1 - px; break;   /* (x,y)->(gh-1-y,x) */
			case FB1G_ROT_CCW: lx = gw - 1 - py;      ly = px;          break;   /* (x,y)->(y,gw-1-x) */
			case FB1G_ROT_180: lx = gw - 1 - px;      ly = gh - 1 - py; break;
			default:           lx = px;               ly = py;          break;
			}
			fb1g_put(fb1g.x + px, fb1g.y + py, fb1g_glyph_px(lx, ly, gw, gh, pct, white, dark, red));
		}
	}
}

#endif /* FB1_GLYPH_H */
