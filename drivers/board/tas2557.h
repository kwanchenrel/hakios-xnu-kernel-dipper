/*
 * TI TAS2557 smart amplifier over bit-bang I2C (Xiaomi Mi 8 / dipper, SDM845).
 * Hardware wiring: GPIO 76 active-high reset, GPIO 85 SDA / GPIO 86 SCL, 7-bit I2C addr 0x4c.
 * Firmware: /fw/tas2557_uCDSP_goer.bin (TI 5552 binary format, 42730 bytes).
 */
#ifndef HAKIOS_TAS2557_H
#define HAKIOS_TAS2557_H

#include "i2c_gpio.h"

#define TAS2557_ADDR            0x4cu
#define TAS2557_RESET_GPIO      76u
#define TAS2557_SDA_GPIO        85u
#define TAS2557_SCL_GPIO        86u

struct tas2557_blk {
	const uint8_t *cmds;
	uint32_t words;
};

struct tas2557_state {
	struct i2c_gpio bus;
	unsigned book, page;
	bool prepared, powered;
};

static struct tas2557_state tas_st = {
	.bus = { .sda = TAS2557_SDA_GPIO, .scl = TAS2557_SCL_GPIO },
	.book = 256,
	.page = 256,
};

static const char *tas_fail_why = "none";
static uint32_t tas_starts, tas_stops;
static const char *tas_last_err = "ok";
static char tas_diag_buf[64];

static const char *
tas2557_diag(void)
{
	snprintf(tas_diag_buf, sizeof(tas_diag_buf), "%s(st=%u,sp=%u,e=%s)",
	    tas_fail_why, tas_starts, tas_stops, tas_last_err);
	return tas_diag_buf;
}

static bool
tas_wraw(uint8_t reg, const uint8_t *v, unsigned n)
{
	bool ok;

	if (!i2c_gpio_take(&tas_st.bus)) {
		return false;
	}
	i2c_gpio_start(&tas_st.bus);
	ok = i2c_gpio_write(&tas_st.bus, (uint8_t)(TAS2557_ADDR << 1)) &&
	    i2c_gpio_write(&tas_st.bus, reg);
	for (unsigned i = 0; ok && i < n; i++) {
		ok = i2c_gpio_write(&tas_st.bus, v[i]);
	}
	i2c_gpio_stop(&tas_st.bus);
	i2c_gpio_give_back(&tas_st.bus);
	return ok;
}

static bool
tas_rraw(uint8_t reg, uint8_t *v, unsigned n)
{
	bool ok;

	if (!i2c_gpio_take(&tas_st.bus)) {
		return false;
	}
	i2c_gpio_start(&tas_st.bus);
	ok = i2c_gpio_write(&tas_st.bus, (uint8_t)(TAS2557_ADDR << 1)) &&
	    i2c_gpio_write(&tas_st.bus, reg);
	if (ok) {
		i2c_gpio_start(&tas_st.bus);
		ok = i2c_gpio_write(&tas_st.bus, (uint8_t)((TAS2557_ADDR << 1) | 1));
		for (unsigned i = 0; ok && i < n; i++) {
			v[i] = i2c_gpio_read(&tas_st.bus, i + 1 < n);
		}
	}
	i2c_gpio_stop(&tas_st.bus);
	i2c_gpio_give_back(&tas_st.bus);
	return ok;
}

static bool
tas_sel(unsigned book, unsigned page)
{
	uint8_t z = 0, b = (uint8_t)book, p = (uint8_t)page;

	if (tas_st.book != book) {
		if (!tas_wraw(0, &z, 1) || !tas_wraw(127, &b, 1)) {
			return false;
		}
		tas_st.book = book;
		tas_st.page = 0;
	}
	if (tas_st.page != page) {
		if (!tas_wraw(0, &p, 1)) {
			return false;
		}
		tas_st.page = page;
	}
	return true;
}

static bool
tas_w1(unsigned book, unsigned page, uint8_t reg, uint8_t val)
{
	return tas_sel(book, page) && tas_wraw(reg, &val, 1);
}

static bool
tas_r1(unsigned book, unsigned page, uint8_t reg, uint8_t *val)
{
	return tas_sel(book, page) && tas_rraw(reg, val, 1);
}

static uint32_t
tas_be(const uint8_t *raw, size_t size, size_t *at, unsigned n, bool *bad)
{
	uint32_t v = 0;

	if (*bad || n > size - *at) {
		*bad = true;
		return 0;
	}
	for (unsigned i = 0; i < n; i++) {
		v = (v << 8) | raw[(*at)++];
	}
	return v;
}

static void
tas_skip_name(const uint8_t *raw, size_t size, size_t *at, bool *bad)
{
	if (*bad || 64 > size - *at) {
		*bad = true;
		return;
	}
	*at += 64;
	while (!*bad) {
		if (tas_be(raw, size, at, 1, bad) == 0) {
			return;
		}
	}
}

static bool
tas_read_blk(const uint8_t *raw, size_t size, size_t *at, bool *bad, struct tas2557_blk *out)
{
	(void)tas_be(raw, size, at, 4, bad); /* type */
	(void)tas_be(raw, size, at, 4, bad); /* p/y flags & crcs */
	uint32_t words = tas_be(raw, size, at, 4, bad);

	if (*bad || words == 0 || (size_t)words * 4 > size - *at) {
		*bad = true;
		return false;
	}
	out->cmds = raw + *at;
	out->words = words;
	*at += (size_t)words * 4;
	return true;
}

static bool
tas_exec_blk(const struct tas2557_blk *b)
{
	for (uint32_t i = 0; i < b->words;) {
		const uint8_t *p = b->cmds + 4 * i++;
		uint8_t book = p[0], page = p[1], reg = p[2];
		const uint8_t *vals = p + 3;
		unsigned n = 1;

		if (reg == 0x81) {
			unsigned ms = ((unsigned)book << 8) | page;
			if (ms > 100) ms = 100;
			sleep_ms(ms);
			continue;
		}
		if (reg == 0x85) {
			n = ((unsigned)book << 8) | page;
			if (n == 0 || n > 128 || (size_t)(b->words - i) * 4 < 3 + n) {
				return false;
			}
			p = b->cmds + 4 * i;
			book = p[0]; page = p[1]; reg = p[2]; vals = p + 3;
			i += (3 + n + 3) / 4;
			if (i > b->words || reg + n > 128) {
				return false;
			}
		} else if (reg > 127) {
			return false;
		}
		if (!tas_sel(book, page) || !tas_wraw(reg, vals, n)) {
			return false;
		}
	}
	return true;
}

static bool
tas2557_prepare(const uint8_t *raw, uint64_t size)
{
	size_t at = 4;
	bool bad = false;
	struct tas2557_blk pll0 = { 0 }, prog0 = { 0 }, pre0 = { 0 }, coeff0 = { 0 }, tmp = { 0 };
	uint8_t id = 0, fmt = 0;

	if (raw == NULL || size < 64 || memcmp(raw, "5552", 4) != 0) {
		tas_fail_why = "hdr";
		say("tas2557: bad firmware header (%llu bytes)\n", size);
		return false;
	}
	(void)tas_be(raw, (size_t)size, &at, 4, &bad); /* size */
	(void)tas_be(raw, (size_t)size, &at, 4, &bad); /* checksum */
	(void)tas_be(raw, (size_t)size, &at, 4, &bad); /* ver */
	(void)tas_be(raw, (size_t)size, &at, 4, &bad); /* drv */
	(void)tas_be(raw, (size_t)size, &at, 4, &bad); /* ts */
	(void)tas_be(raw, (size_t)size, &at, 4, &bad); /* ddc */
	tas_skip_name(raw, (size_t)size, &at, &bad);
	(void)tas_be(raw, (size_t)size, &at, 4, &bad);
	(void)tas_be(raw, (size_t)size, &at, 4, &bad);
	unsigned np = tas_be(raw, (size_t)size, &at, 2, &bad);
	if (np == 0 || np > 16) bad = true;
	for (unsigned i = 0; !bad && i < np; i++) {
		tas_skip_name(raw, (size_t)size, &at, &bad);
		tas_read_blk(raw, (size_t)size, &at, &bad, i == 0 ? &pll0 : &tmp);
	}
	unsigned ng = tas_be(raw, (size_t)size, &at, 2, &bad);
	if (ng == 0 || ng > 16) bad = true;
	for (unsigned i = 0; !bad && i < ng; i++) {
		tas_skip_name(raw, (size_t)size, &at, &bad);
		(void)tas_be(raw, (size_t)size, &at, 1, &bad);
		(void)tas_be(raw, (size_t)size, &at, 2, &bad);
		tas_skip_name(raw, (size_t)size, &at, &bad);
		unsigned nblk = tas_be(raw, (size_t)size, &at, 2, &bad);
		if (nblk == 0 || nblk > 16) bad = true;
		for (unsigned j = 0; !bad && j < nblk; j++) {
			tas_read_blk(raw, (size_t)size, &at, &bad, (i == 0 && j == 0) ? &prog0 : &tmp);
		}
	}
	unsigned nc = tas_be(raw, (size_t)size, &at, 2, &bad);
	if (nc == 0 || nc > 64) bad = true;
	for (unsigned i = 0; !bad && i < nc; i++) {
		tas_skip_name(raw, (size_t)size, &at, &bad);
		(void)tas_be(raw, (size_t)size, &at, 2, &bad);
		(void)tas_be(raw, (size_t)size, &at, 1, &bad); /* prog */
		(void)tas_be(raw, (size_t)size, &at, 1, &bad); /* pll */
		(void)tas_be(raw, (size_t)size, &at, 4, &bad); /* rate */
		(void)tas_be(raw, (size_t)size, &at, 1, &bad); /* src */
		(void)tas_be(raw, (size_t)size, &at, 4, &bad); /* input */
		tas_skip_name(raw, (size_t)size, &at, &bad);
		unsigned nb = tas_be(raw, (size_t)size, &at, 2, &bad);
		if (nb > 16) bad = true;
		for (unsigned j = 0; !bad && j < nb; j++) {
			uint32_t btype = (at + 4 <= (size_t)size) ?
			    ((uint32_t)raw[at] << 24 | (uint32_t)raw[at + 1] << 16 | (uint32_t)raw[at + 2] << 8 | raw[at + 3]) : 0;
			tas_read_blk(raw, (size_t)size, &at, &bad,
			    (i == 0 && btype == 4) ? &pre0 : (i == 0 && btype == 3) ? &coeff0 : &tmp);
		}
	}
	if (bad || prog0.cmds == NULL || pll0.cmds == NULL) {
		tas_fail_why = "parse";
		say("tas2557: firmware parse failed\n");
		return false;
	}
	/* Release reset on GPIO 76 */
	wr(GPIO_IO(TAS2557_RESET_GPIO), 0);
	wr(GPIO_CFG(TAS2557_RESET_GPIO), (rd(GPIO_CFG(TAS2557_RESET_GPIO)) & ~0x3cu) | CFG_OUTPUT);
	sleep_ms(5);
	wr(GPIO_IO(TAS2557_RESET_GPIO), 2);
	sleep_ms(2);
	tas_st.book = tas_st.page = 256;
	if (!tas_w1(0, 0, 1, 1)) {
		tas_fail_why = "nack";
		say("tas2557: soft reset NACK\n");
		return false;
	}
	sleep_ms(2);
	tas_st.book = tas_st.page = 256;
	if (!tas_r1(0, 0, 3, &id)) {
		tas_fail_why = "id";
		say("tas2557: ID read failed\n");
		return false;
	}
	say("tas2557: chip rev %#x (expect 0xa0)\n", id);
	/* TI load_default + ASI1 16-bit */
	static const uint8_t p0[][2] = { {21, 0x05}, {45, 0x21}, {46, 0x21}, {37, 0x5a} };
	static const uint8_t p1[][2] = { {106, 0x71}, {108, 0x11}, {109, 0x11}, {110, 0x11}, {111, 0x01}, {64, 0x07}, {114, 0x80} };
	for (unsigned i = 0; i < 4; i++) {
		if (!tas_w1(0, 0, p0[i][0], p0[i][1])) { tas_fail_why = "def"; return false; }
	}
	for (unsigned i = 0; i < 7; i++) {
		if (!tas_w1(0, 1, p1[i][0], p1[i][1])) { tas_fail_why = "def"; return false; }
	}
	if (!tas_r1(0, 1, 1, &fmt) || !tas_w1(0, 1, 1, (uint8_t)((fmt & ~0x18u) | 1))) {
		tas_fail_why = "def";
		return false;
	}
	if (!tas_exec_blk(&prog0)) {
		tas_fail_why = "prog";
		say("tas2557: prog download failed\n");
		return false;
	}
	if (!tas_exec_blk(&pll0)) {
		tas_fail_why = "pll";
		say("tas2557: pll download failed\n");
		return false;
	}
	if (pre0.cmds != NULL) (void)tas_exec_blk(&pre0);
	if (coeff0.cmds != NULL) (void)tas_exec_blk(&coeff0);
	tas_st.prepared = true;
	tas_fail_why = "ok";
	say("tas2557: prepared (held in shutdown until playback)\n");
	return true;
}

static bool
tas2557_start(void)
{
	if (!tas_st.prepared) {
		tas_last_err = "unprep";
		return false;
	}
	tas_starts++;
	tas_st.book = tas_st.page = 256;
	if (!tas_w1(0, 1, 0x4d, 0x15) || !tas_w1(0, 1, 0x3d, 1) || !tas_w1(0, 1, 0x3e, 1) ||
	    !tas_w1(0, 0, 5, 0xa0) || !tas_w1(0, 0, 5, 0xa3) || !tas_w1(0, 0, 4, 0xf8)) {
		tas_last_err = "i2c1";
		return false;
	}
	sleep_ms(2);
	if (!tas_w1(0, 0, 0x2c, 0x2b)) {
		tas_last_err = "i2c2c";
		return false;
	}
	sleep_ms(35);
	if (!tas_w1(0, 0, 7, 0x00) || !tas_w1(100, 0, 7, 0x00)) {
		tas_last_err = "unmute";
		return false;
	}
	tas_st.powered = true;
	tas_last_err = "ok";
	say("tas2557: powered on and unmuted\n");
	return true;
}

static void
tas2557_stop(void)
{
	if (tas_st.powered) {
		tas_stops++;
		(void)tas_w1(100, 0, 7, 1);
		sleep_ms(10);
		(void)tas_w1(0, 0, 7, 3);
		(void)tas_w1(0, 0, 0x2c, 0);
		(void)tas_w1(0, 0, 4, 0x60);
		sleep_ms(2);
		(void)tas_w1(0, 0, 5, 0);
		(void)tas_w1(0, 0, 4, 0);
		(void)tas_w1(0, 1, 0x3d, 0);
		(void)tas_w1(0, 1, 0x3e, 0);
		(void)tas_w1(0, 1, 0x4d, 0);
		tas_st.powered = false;
	}
}

static void
tas2557_quiesce(void)
{
	tas2557_stop();
	if (tas_st.prepared && tlmm != 0) {
		wr(GPIO_IO(TAS2557_RESET_GPIO), 0);
	}
	tas_st.prepared = false;
}

#endif /* HAKIOS_TAS2557_H */
