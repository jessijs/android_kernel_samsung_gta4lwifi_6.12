// SPDX-License-Identifier: GPL-2.0-only
/*
 * gta4lwifi: minimal gralloc0 module that answers Mesa's "CrOS Gralloc"
 * buffer-info query for buffers allocated by the vendor minigbm (allocator
 * 4.0) service.
 *
 * Mesa only falls back to the plain gralloc0 path otherwise, which cannot
 * import YUV buffers: SurfaceFlinger then aborts on the first NV12 camera
 * preview frame. The module reads the plane layout straight from the
 * cros_gralloc_handle, so it needs no driver of its own.
 */

#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <string.h>

#include <hardware/gralloc.h>

#define CROS_GRALLOC_DRM_GET_BUFFER_INFO	4
#define CROS_GRALLOC_DRM_GET_USAGE		5
#define CROS_GRALLOC_MAGIC			0xABCDDCBA

#define DRV_MAX_PLANES	4
#define DRV_MAX_FDS	(DRV_MAX_PLANES + 1)

/* Layout of minigbm's cros_gralloc_handle (packed). */
struct cros_handle {
	native_handle_t base;
	int32_t fds[DRV_MAX_FDS];
	uint32_t strides[DRV_MAX_PLANES];
	uint32_t offsets[DRV_MAX_PLANES];
	uint32_t sizes[DRV_MAX_PLANES];
	uint32_t id;
	uint32_t width;
	uint32_t height;
	uint32_t format;
	uint32_t tiling;
	uint64_t format_modifier;
	uint64_t use_flags;
	uint32_t magic;
	uint32_t pixel_stride;
	int32_t droid_format;
	int64_t usage;
	uint32_t num_planes;
	uint64_t reserved_region_size;
	uint64_t total_size;
} __attribute__((packed));

struct cros_gralloc0_buffer_info {
	uint32_t drm_fourcc;
	int num_fds;
	int fds[4];
	uint64_t modifier;
	int offset[4];
	int stride[4];
};

/* minigbm internal formats that are not standard fourccs. */
#define fourcc(a, b, c, d) ((uint32_t)(a) | ((uint32_t)(b) << 8) | \
			    ((uint32_t)(c) << 16) | ((uint32_t)(d) << 24))
#define DRM_FORMAT_YVU420		fourcc('Y', 'V', '1', '2')
#define DRM_FORMAT_YVU420_ANDROID	fourcc('9', '9', '9', '7')
#define DRM_FORMAT_MTISP_SXYZW10	fourcc('M', 'T', '9', '0')

static uint32_t standard_fourcc(uint32_t f)
{
	if (f == DRM_FORMAT_YVU420_ANDROID)
		return DRM_FORMAT_YVU420;
	return f;
}

static int shim_perform(const struct gralloc_module_t *mod, int op, ...)
{
	(void)mod;
	va_list args;
	int ret = -EINVAL;

	va_start(args, op);
	if (op == CROS_GRALLOC_DRM_GET_BUFFER_INFO) {
		const struct cros_handle *h =
			va_arg(args, const struct cros_handle *);
		struct cros_gralloc0_buffer_info *info =
			va_arg(args, struct cros_gralloc0_buffer_info *);
		const size_t ints = (sizeof(*h) - sizeof(native_handle_t)) /
				    sizeof(int);

		if (h && info &&
		    (size_t)(h->base.numFds + h->base.numInts) >= ints &&
		    h->magic == CROS_GRALLOC_MAGIC &&
		    h->num_planes >= 1 && h->num_planes <= 4) {
			memset(info, 0, sizeof(*info));
			info->drm_fourcc = standard_fourcc(h->format);
			info->num_fds = h->num_planes;
			info->modifier = h->format_modifier;
			for (uint32_t i = 0; i < h->num_planes; i++) {
				info->fds[i] = h->fds[i];
				info->offset[i] = h->offsets[i];
				info->stride[i] = h->strides[i];
			}
			ret = 0;
		}
	} else if (op == CROS_GRALLOC_DRM_GET_USAGE) {
		(void)va_arg(args, uint32_t);
		uint32_t *out = va_arg(args, uint32_t *);
		if (out)
			*out = 0;
		ret = -ENOTSUP;
	}
	va_end(args);

	return ret;
}

static int shim_register(const struct gralloc_module_t *m, buffer_handle_t h)
{
	(void)m; (void)h;
	return -EINVAL;
}

static int shim_lock(const struct gralloc_module_t *m, buffer_handle_t h,
		     int usage, int l, int t, int w, int hh, void **vaddr)
{
	(void)m; (void)h; (void)usage; (void)l; (void)t; (void)w; (void)hh;
	(void)vaddr;
	return -EINVAL;
}

static int shim_open(const struct hw_module_t *module, const char *name,
		     struct hw_device_t **device)
{
	(void)module; (void)name; (void)device;
	return -ENODEV;
}

static struct hw_module_methods_t shim_methods = {
	.open = shim_open,
};

__attribute__((visibility("default")))
struct gralloc_module_t HAL_MODULE_INFO_SYM = {
	.common = {
		.tag = HARDWARE_MODULE_TAG,
		.module_api_version = GRALLOC_MODULE_API_VERSION_0_2,
		.hal_api_version = HARDWARE_HAL_API_VERSION,
		.id = GRALLOC_HARDWARE_MODULE_ID,
		.name = "CrOS Gralloc",
		.author = "gta4lwifi 6.12 port",
		.methods = &shim_methods,
	},
	.registerBuffer = shim_register,
	.unregisterBuffer = shim_register,
	.lock = shim_lock,
	.unlock = shim_register,
	.perform = shim_perform,
};
