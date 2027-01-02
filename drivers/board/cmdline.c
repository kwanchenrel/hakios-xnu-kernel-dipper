/*
 * The boot arguments the kernel and user space read (PE_boot_args(), kern.bootargs): the loader's line and those built
 * into this kernel (cmdline.h).
 *
 * Boot-arg cmdline_builtin=0: the loader's line alone, as BENCH_PLAIN=1 asks.
 */
#include "cmdline.h"
#include "cmdline_builtin.h"            /* (HAKIOS_CMDLINE, "" without a KERNEL_DEFCONFIG: tools/gen_headers.py) */
#include "log.h"

/* Dipper static hardware/display/UFS/Metal defaults merged when no KERNEL_DEFCONFIG is set.
 * Loader -Cmdline always overrides any matching key; cmdline_builtin=0 disables this completely. */
#define DIPPER_BUILTIN_CMDLINE \
	"launchd_unsecure_cache=1 ufs=2 ufs_native_write=2 var_store_keychain=1 root_apfs=ufs_darwin " \
	"vtimer_intid=19 fts=1 fts_steps=6 buttons=1 backlight=2 bl_auto=0 cpufreq=1 thermal=2 " \
	"panel_autorefresh=2 panel_vtotal=2272 fb_scan=0 fb_compose_flip=1 fb_hold_black=1 fb_video_pipe=1 " \
	"fb_scanout_complete=1 th_trip=820 th_clear=780 " \
	"mpss=1 wlanprobe=8 mpss_irq=0 gpu=1 metal=1 metal_profile=1 metal_gmem_binning=1 " \
	"gpu_recover=1 metal_unstick=1 battery_native=1 adsp=1 sound=4"

static char line[HAKIOS_BOOT_LINE_MAX];
static unsigned dropped;
static bool made;

static const char *
builtin_args(void)
{
	return sizeof(HAKIOS_CMDLINE) > 1 ? HAKIOS_CMDLINE : DIPPER_BUILTIN_CMDLINE;
}

static const char *
builtin_name(void)
{
	return sizeof(HAKIOS_CMDLINE) > 1 ? HAKIOS_CMDLINE_MADE_OF : "dipper-default";
}

/* first called by the one processor there is at the start, before anything else reads an argument */
char *
hakios_boot_line(char *given)
{
	if (!made) {
		dropped = hakios_cmdline_merge(given, builtin_args(), line, sizeof(line));
		made = true;
	}
	return line;
}

void
hakios_cmdline_report(void)
{
	hakios_say("cmdline: with this kernel's own arguments (%s): %s\n", builtin_name(), line);
	if (dropped != 0) {
		hakios_say("cmdline: %u of this kernel's own arguments had no room in the line and are NOT SET\n", dropped);
	}
}
