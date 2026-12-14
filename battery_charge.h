/* battery_charge.h - "is the device really charging?" for the SF3500 family.
 *
 * Shared, header-only (same file is used by picoarch and by the FrogUI core).
 *
 * The stock daemon (cubevol, battery_monitor) decides it like this:
 *     v = byte(/dev/check_adc5) * 1890 * 0x10fef011 >> 36     (~ byte * 7.84)
 *     charging  <=>  v >= 400  (default; a DT property may override)
 *               for more than 25 consecutive samples
 * v >= 400 first holds at a raw byte of 52 (51 -> 399, 52 -> 407).  The old
 * R36SX-derived rule (byte >= 64) misses raw bytes 52..63.
 *
 * The caller samples every few seconds, so instead of cubevol's 25-sample
 * streak a state *change* is confirmed by three quick re-reads (~240 ms),
 * which rejects single-sample noise without a long delay.  No change = no wait.
 *
 * Needs <stdio.h> <time.h> <unistd.h>; the caller supplies the ADC reader
 * (slot 0 = check_adc1 level, slot 1 = check_adc5 charging, -1 on error).
 */
#ifndef TF_BATTERY_CHARGE_H
#define TF_BATTERY_CHARGE_H

#define TF_CHARGE_RAW_MIN 52            /* cubevol: scaled value >= 400 */

typedef int (*tf_adc_read_fn)(int slot);

static inline int tf_charge_raw_says_charging(int a5)
{
	return a5 >= TF_CHARGE_RAW_MIN;
}

/* Returns the new charging state (0/1); `prev` is returned if the ADC is unreadable. */
static inline int tf_charging_sample(tf_adc_read_fn rd, int prev, int *raw_out)
{
	int a5 = rd(1);
	if (raw_out) *raw_out = a5;
	if (a5 < 0) return prev;
	int now = tf_charge_raw_says_charging(a5);
	if (now != prev) {
		int i;
		for (i = 0; i < 3; i++) {
			usleep(80000);
			int b = rd(1);
			if (b < 0 || tf_charge_raw_says_charging(b) != now) return prev;
		}
	}
	return now;
}

/* Opt-in diagnostics (only when /mnt/sdcard/log.txt exists, like picoarch's
 * own log): raw ADC bytes whenever they move or the state flips, so a plug /
 * unplug test shows what the hardware really reports.  Capped at 3000 lines. */
static inline void tf_charge_log(const char *who, int a1, int a5, int charging)
{
	static int enabled = -1, n;
	static int la1 = -1000, la5 = -1000, lst = -1;
	static FILE *lf;
	if (enabled == -1) {
		enabled = 0;
		if (access("/mnt/sdcard/log.txt", F_OK) == 0) {
			lf = fopen("/mnt/sdcard/logs/battery.log", "a");
			enabled = lf != NULL;
		}
	}
	if (!enabled || n >= 3000) return;
	int d1 = a1 - la1, d5 = a5 - la5;
	if (d1 < 0) d1 = -d1;
	if (d5 < 0) d5 = -d5;
	if (charging == lst && d1 < 3 && d5 < 3) return;
	la1 = a1; la5 = a5; lst = charging; n++;
	fprintf(lf, "%ld %s adc1=%d adc5=%d (scaled5=%d) charging=%d rule=raw>=%d\n",
	        (long)time(NULL), who, a1, a5, a5 < 0 ? -1 : (int)(((long long)a5 * 1890 * 0x10fef011LL) >> 36),
	        charging, TF_CHARGE_RAW_MIN);
	fflush(lf);
}

/* ---- charging glyph --------------------------------------------------------
 * The stock charging icon is a white battery body with a green mains plug and
 * an orange bolt.  This draws the same idea procedurally (nothing copied from
 * the firmware) so every indicator can show "plugged in" the way the stock one
 * does.  Pixel function on an upright glyph of gw x gh pixels (body + nub);
 * returns 0 for a transparent pixel, else 0x01RRGGBB.  Designed on a 60x24
 * grid and scaled, so it also works at the small header size.
 */
#define TF_PLUG_OPAQUE 0x01000000u

/* Integer maths only: this CPU's FPU has been seen to misbehave (see notes). Coordinates are
 * on the 60x24 design grid in 1/8 units. */
static inline int tf_plug_in_tri(int px, int py, int ax, int ay, int bx, int by, int cx, int cy)
{
	int d1 = (px - bx) * (ay - by) - (ax - bx) * (py - by);
	int d2 = (px - cx) * (by - cy) - (bx - cx) * (py - cy);
	int d3 = (px - ax) * (cy - ay) - (cx - ax) * (py - ay);
	int neg = d1 < 0 || d2 < 0 || d3 < 0, pos = d1 > 0 || d2 > 0 || d3 > 0;
	return !(neg && pos);
}

static inline unsigned tf_plug_glyph_px(int lx, int ly, int gw, int gh)
{
	const unsigned WHITE = TF_PLUG_OPAQUE | 0xFFFFFF, DARK = TF_PLUG_OPAQUE | 0x202020;
	const unsigned GREEN = TF_PLUG_OPAQUE | 0x00E000, ORANGE = TF_PLUG_OPAQUE | 0xFF9A14;
	int nub = gw / 10; if (nub < 2) nub = 2;
	int body = gw - nub, bd = gh / 8; if (bd < 1) bd = 1;
	if (lx >= body) return (ly >= gh / 3 && ly < gh - gh / 3) ? DARK : 0;
	if (ly < bd || ly >= gh - bd || lx < bd || lx >= body - bd) return DARK;
	/* interior pixel centre on the 60x24 design grid, in 1/8 units */
	int x = (2 * lx + 1) * 240 / body, y = (2 * ly + 1) * 96 / gh;
	int dx = x - 33 * 8, dy = y - 12 * 8, r2 = dx * dx + dy * dy;
	if (r2 <= 52 * 52) {                           /* inside the ring (r 6.5) */
		if (r2 >= 32 * 32) return GREEN;           /* ring (inner r 4) */
		if (tf_plug_in_tri(x, y, 284, 56, 236, 106, 272, 106) ||
		    tf_plug_in_tri(x, y, 248, 86, 292, 86, 244, 136))
			return ORANGE;                         /* bolt */
		return WHITE;
	}
	if (y >= 84 && y < 108 && x >= 56 && x < 212) return GREEN;   /* cable */
	if (x >= 312 && x < 336 && y >= 56 && y < 136) return GREEN;  /* plug head */
	if (x >= 336 && x < 424 && ((y >= 56 && y < 80) || (y >= 112 && y < 136))) return GREEN;   /* prongs */
	return WHITE;
}

static inline unsigned short tf_rgb565(unsigned c)
{
	return (unsigned short)(((c >> 8) & 0xF800) | ((c >> 5) & 0x07E0) | ((c >> 3) & 0x001F));
}

/* Raw /dev/check_adc1 byte -> percent, anchored on cubevol's own bar thresholds so the
 * stock glyph and ours show the same number of bars.  cubevol (battery_monitor) computes
 *     v = byte * 1890 * 0x10fef011 >> 36
 * and shows 1 bar below v 1070, then 2/3/4/5 bars from v 1070/1140/1210/1280, i.e. from
 * raw bytes 137/146/155/164.  With tf_batt_segs() = (pct + 10) / 20 those edges are the
 * pct 30/50/70/90 below.  64 = empty and 180 = full are the measured R36SX pack limits. */
static inline int tf_batt_raw_to_pct(int raw)
{
	static const short rx[] = { 64, 137, 146, 155, 164, 180 };
	static const short py[] = {  0,  30,  50,  70,  90, 100 };
	int i;
	if (raw <= rx[0]) return 0;
	if (raw >= rx[5]) return 100;
	for (i = 1; i < 6; i++)
		if (raw <= rx[i])
			return py[i - 1] + (raw - rx[i - 1]) * (py[i] - py[i - 1]) / (rx[i] - rx[i - 1]);
	return 100;
}

/* cubevol's bar count (1..5) for a raw byte; used by the host test to prove the match. */
static inline int tf_batt_stock_bars(int raw)
{
	unsigned long long v = ((unsigned long long)raw * 1890ULL * 0x10fef011ULL) >> 36;
	return v >= 1280 ? 5 : v >= 1210 ? 4 : v >= 1140 ? 3 : v >= 1070 ? 2 : 1;
}

/* Colour of the "NN%" text beside the glyph: 0 auto (the caller's theme colour), 1 white,
 * 2 black, 3 green, 4 yellow, 5 red.  Stored in settings.txt by name. */
#define TF_PCT_COLOR_COUNT 6
static inline const char *tf_pct_color_name(int i)
{
	static const char *const n[TF_PCT_COLOR_COUNT] = { "auto", "white", "black", "green", "yellow", "red" };
	return (i >= 0 && i < TF_PCT_COLOR_COUNT) ? n[i] : n[0];
}
static inline unsigned short tf_pct_color_rgb(int i, unsigned short auto_col)
{
	switch (i) {
	case 1: return 0xFFFF;
	case 2: return 0x0000;
	case 3: return 0x2FE6;
	case 4: return 0xFFE0;
	case 5: return 0xF800;
	default: return auto_col;
	}
}

#endif
