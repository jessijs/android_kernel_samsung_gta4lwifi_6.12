// SPDX-License-Identifier: Apache-2.0
/*
 * audio_hw_612: legacy primary audio HAL for the Galaxy Tab A7 (SM-T500,
 * gta4lwifi) running the mainline-style 6.12 kernel.
 *
 * The QTI audio HAL shipped in the vendor image only knows the downstream
 * 4.19 sound card. On 6.12 the card is the upstream q6asm/q6afe/q6routing
 * "gta4lwifi" card (sm8250.c machine driver):
 *
 *   FE pcmC<card>D0p  MultiMedia1  -> primary output
 *   FE pcmC<card>D1p  MultiMedia2  -> fast output
 *   FE pcmC<card>D2p  MultiMedia3  -> any other output
 *   FE pcmC<card>D2c  MultiMedia3  <- microphones
 *
 *   BE PRI_MI2S_RX       -> 4x FourSemi FS18xx speaker amplifiers
 *   BE RX_CODEC_DMA_RX_0 -> RX macro -> WCD9370 HPHL/HPHR (headset jack)
 *   BE TX_CODEC_DMA_TX_3 <- TX macro <- WCD9370 ADC1/ADC2 (AMIC1..3)
 *
 * This HAL is loaded by the vendor android.hardware.audio@6.0 service as
 * audio.primary.<ro.board.platform>.so. It only needs tinyalsa: an FE is
 * connected to its BE through the q6routing mixer while it is open, and
 * Android does the volume in software (set_volume is not supported).
 * Codec paths inside the macros/WCD are set once; DAPM powers them only
 * while a stream runs through them.
 */

#define LOG_TAG "audio_hw_612"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/system_properties.h>
#include <time.h>
#include <unistd.h>

#include <android/log.h>
#include <hardware/audio.h>
#include <hardware/hardware.h>
#include <system/audio.h>
#include <tinyalsa/asoundlib.h>

#define ALOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)
#define ALOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)
#define ALOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)

#define CARD_ID          "gta4lwifi"
#define RATE             48000
#define CHANNELS         2
#define FRAME_BYTES      (CHANNELS * 2)

#define IN_PCM_DEVICE    2
#define IN_PERIOD_SIZE   960
#define IN_PERIOD_COUNT  4

/* Speaker amplifier gain, 0..255 (0.375 dB steps, 255 = 0 dB). */
#define SPK_VOL_PROP     "persist.vendor.audio612.spk_vol"
#define SPK_VOL_DEFAULT  239

#define BE_SPEAKER       "PRI_MI2S_RX"
#define BE_HEADPHONE     "RX_CODEC_DMA_RX_0"
#define BE_MIC           "TX_CODEC_DMA_TX_3"

#define OUT_HEADPHONE_DEVICES (AUDIO_DEVICE_OUT_WIRED_HEADSET | \
			       AUDIO_DEVICE_OUT_WIRED_HEADPHONE)

static const char *const amp_prefix[] = { "LTOP", "LBTM", "RTOP", "RBTM" };

/*
 * A mixer setting: enum controls take a string (alternatives separated by
 * '|', for the different TX macro versions), the others an integer.
 */
struct ctl_val {
	const char *name;
	const char *str;
	int val;
};

#define ARRAY_LEN(a) (sizeof(a) / sizeof((a)[0]))

/* stock mixer_paths defaults: WCD9370 analog mic gain */
static const struct ctl_val path_defaults[] = {
	{ "ADC1 Volume", NULL, 10 },
	{ "ADC2 Volume", NULL, 12 },
	{ "ADC3 Volume", NULL, 10 },
};

/* stock mixer path "headphones" */
static const struct ctl_val path_headphone[] = {
	{ "RX_MACRO RX0 MUX", "AIF1_PB", 0 },
	{ "RX_MACRO RX1 MUX", "AIF1_PB", 0 },
	{ "RX INT0_1 MIX1 INP0", "RX0", 0 },
	{ "RX INT1_1 MIX1 INP0", "RX1", 0 },
	{ "RX INT0 DEM MUX", "CLSH_DSM_OUT", 0 },
	{ "RX INT1 DEM MUX", "CLSH_DSM_OUT", 0 },
	{ "HPHL_RDAC Switch", NULL, 1 },
	{ "HPHR_RDAC Switch", NULL, 1 },
	{ "HPHL Switch", NULL, 1 },
	{ "HPHR Switch", NULL, 1 },
};

/*
 * stock "handset-mic" (amic3): the main microphone, AMIC3 (ADC2/INP3), on
 * both channels. AMIC1 (ADC1) is only the secondary/noise reference mic.
 */
static const struct ctl_val path_builtin_mic[] = {
	{ "ADC1_MIXER Switch", NULL, 0 },
	{ "ADC1 Switch", NULL, 0 },
	{ "TX DEC0 MUX", "SWR_MIC", 0 },
	{ "TX SMIC MUX0", "SWR_MIC4", 0 },
	{ "TX DEC1 MUX", "SWR_MIC", 0 },
	{ "TX SMIC MUX1", "SWR_MIC4", 0 },
	{ "TX_AIF1_CAP Mixer DEC0", NULL, 1 },
	{ "TX_AIF1_CAP Mixer DEC1", NULL, 1 },
	{ "ADC2 MUX", "INP3", 0 },
	{ "ADC2_MIXER Switch", NULL, 1 },
	{ "ADC2 Switch", NULL, 1 },
};

/* Decimator gain in dB (TX_DECn Volume 84 = 0 dB, 1 dB steps). */
#define MIC_GAIN_PROP    "persist.vendor.audio612.mic_gain_db"
#define MIC_GAIN_DEFAULT 12

/* stock "headset-mic": AMIC2 (ADC2/INP2) on both channels */
static const struct ctl_val path_headset_mic[] = {
	{ "ADC1_MIXER Switch", NULL, 0 },
	{ "ADC1 Switch", NULL, 0 },
	{ "TX DEC0 MUX", "SWR_MIC", 0 },
	{ "TX SMIC MUX0", "SWR_MIC4", 0 },
	{ "TX DEC1 MUX", "SWR_MIC", 0 },
	{ "TX SMIC MUX1", "SWR_MIC4", 0 },
	{ "TX_AIF1_CAP Mixer DEC0", NULL, 1 },
	{ "TX_AIF1_CAP Mixer DEC1", NULL, 1 },
	{ "ADC2 MUX", "INP2", 0 },
	{ "ADC2_MIXER Switch", NULL, 1 },
	{ "ADC2 Switch", NULL, 1 },
};

struct out_route {
	unsigned int pcm_device;	/* also MultiMedia<pcm_device + 1> */
	unsigned int period_size;
	unsigned int period_count;
};

static const struct out_route route_primary = { 0, 960, 4 };
static const struct out_route route_fast = { 1, 480, 4 };
static const struct out_route route_other = { 2, 960, 4 };

struct gta_audio_device {
	struct audio_hw_device dev;
	pthread_mutex_t lock;
	int card;
	bool mic_mute;
	bool paths_ready;
};

struct gta_stream_out {
	struct audio_stream_out stream;
	pthread_mutex_t lock;
	struct gta_audio_device *adev;
	const struct out_route *route;
	struct pcm_config cfg;
	struct pcm *pcm;
	audio_devices_t devices;
	bool spk_on, hp_on;		/* BE routes set for the open pcm */
	uint64_t frames_written;
};

struct gta_stream_in {
	struct audio_stream_in stream;
	pthread_mutex_t lock;
	struct gta_audio_device *adev;
	audio_channel_mask_t channels;
	audio_devices_t devices;
	struct pcm_config cfg;
	struct pcm *pcm;
	int16_t *buf;			/* stereo scratch for mono capture */
	size_t buf_frames;
	int64_t frames_read;
};

/* ------------------------------------------------------------------ */
/* helpers                                                             */

static int find_card(void)
{
	char path[64], id[32];
	int card;

	for (card = 0; card < 8; card++) {
		FILE *f;

		snprintf(path, sizeof(path), "/proc/asound/card%d/id", card);
		f = fopen(path, "re");
		if (!f)
			continue;
		if (fgets(id, sizeof(id), f)) {
			id[strcspn(id, "\n")] = 0;
			if (!strcmp(id, CARD_ID)) {
				fclose(f);
				return card;
			}
		}
		fclose(f);
	}
	return -ENODEV;
}

static void mixer_apply(struct mixer *mixer, const struct ctl_val *v)
{
	struct mixer_ctl *ctl = mixer_get_ctl_by_name(mixer, v->name);
	char alt[64];
	char *tok, *save = NULL;
	unsigned int i;

	if (!ctl) {
		ALOGW("mixer control '%s' not found", v->name);
		return;
	}
	if (!v->str) {
		for (i = 0; i < mixer_ctl_get_num_values(ctl); i++)
			if (mixer_ctl_set_value(ctl, i, v->val))
				ALOGW("failed to set '%s' to %d", v->name, v->val);
		return;
	}
	snprintf(alt, sizeof(alt), "%s", v->str);
	for (tok = strtok_r(alt, "|", &save); tok;
	     tok = strtok_r(NULL, "|", &save))
		if (!mixer_ctl_set_enum_by_string(ctl, tok))
			return;
	ALOGW("failed to set '%s' to '%s'", v->name, v->str);
}

static void apply_path(int card, const struct ctl_val *path, size_t n)
{
	struct mixer *mixer = mixer_open(card);
	size_t i;

	if (!mixer) {
		ALOGE("cannot open mixer of card %d", card);
		return;
	}
	for (i = 0; i < n; i++)
		mixer_apply(mixer, &path[i]);
	mixer_close(mixer);
}

/* q6routing: connect/disconnect FE MultiMedia<mm> and a BE */
static void set_fe_route(int card, const char *be, unsigned int mm,
			 bool capture, int on)
{
	char name[64];
	struct ctl_val v = { name, NULL, on };

	if (capture)
		snprintf(name, sizeof(name), "MultiMedia%u Mixer %s", mm, be);
	else
		snprintf(name, sizeof(name), "%s Audio Mixer MultiMedia%u", be, mm);
	apply_path(card, &v, 1);
}

static void set_speaker_gain(int card)
{
	char val[PROP_VALUE_MAX];
	struct mixer *mixer;
	char name[48];
	int vol = SPK_VOL_DEFAULT;
	size_t i;

	if (__system_property_get(SPK_VOL_PROP, val) > 0) {
		vol = atoi(val);
		if (vol < 0 || vol > 255)
			vol = SPK_VOL_DEFAULT;
	}

	mixer = mixer_open(card);
	if (!mixer)
		return;
	for (i = 0; i < ARRAY_LEN(amp_prefix); i++) {
		struct ctl_val v = { name, NULL, vol };

		snprintf(name, sizeof(name), "%s Volume", amp_prefix[i]);
		mixer_apply(mixer, &v);
	}
	mixer_close(mixer);
	ALOGI("speaker gain %d/255", vol);
}

static void set_mic_gain(int card)
{
	char val[PROP_VALUE_MAX];
	int db = MIC_GAIN_DEFAULT;
	struct ctl_val v[2] = {
		{ "TX_DEC0 Volume", NULL, 0 },
		{ "TX_DEC1 Volume", NULL, 0 },
	};

	if (__system_property_get(MIC_GAIN_PROP, val) > 0) {
		db = atoi(val);
		if (db < -84 || db > 40)
			db = MIC_GAIN_DEFAULT;
	}
	v[0].val = v[1].val = 84 + db;
	apply_path(card, v, ARRAY_LEN(v));
	ALOGI("mic gain %+d dB", db);
}

/* Called with adev->lock held. */
static int adev_card_ready(struct gta_audio_device *adev)
{
	if (adev->card < 0)
		adev->card = find_card();
	if (adev->card < 0)
		return adev->card;
	if (!adev->paths_ready) {
		set_speaker_gain(adev->card);
		apply_path(adev->card, path_defaults, ARRAY_LEN(path_defaults));
		set_mic_gain(adev->card);
		apply_path(adev->card, path_headphone, ARRAY_LEN(path_headphone));
		adev->paths_ready = true;
	}
	return 0;
}

static int get_routing(const char *kv)
{
	const char *p = strstr(kv, AUDIO_PARAMETER_STREAM_ROUTING "=");

	if (!p)
		return -1;
	return atoi(p + strlen(AUDIO_PARAMETER_STREAM_ROUTING "="));
}

static int64_t now_ns(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (int64_t)ts.tv_sec * 1000000000LL + ts.tv_nsec;
}

static void sleep_frames(size_t frames)
{
	usleep((useconds_t)(frames * 1000000ULL / RATE));
}

/* ------------------------------------------------------------------ */
/* output stream                                                       */

static uint32_t out_get_sample_rate(const struct audio_stream *s)
{
	return RATE;
}

static int out_set_sample_rate(struct audio_stream *s, uint32_t rate)
{
	return rate == RATE ? 0 : -ENOSYS;
}

static size_t out_get_buffer_size(const struct audio_stream *s)
{
	const struct gta_stream_out *out = (const struct gta_stream_out *)s;

	return out->cfg.period_size * FRAME_BYTES;
}

static audio_channel_mask_t out_get_channels(const struct audio_stream *s)
{
	return AUDIO_CHANNEL_OUT_STEREO;
}

static audio_format_t stream_get_format(const struct audio_stream *s)
{
	return AUDIO_FORMAT_PCM_16_BIT;
}

static int stream_set_format(struct audio_stream *s, audio_format_t format)
{
	return format == AUDIO_FORMAT_PCM_16_BIT ? 0 : -ENOSYS;
}

/* Called with out->lock held. */
static void out_close_pcm(struct gta_stream_out *out)
{
	int card = out->adev->card;
	unsigned int mm = out->route->pcm_device + 1;

	if (!out->pcm)
		return;
	pcm_close(out->pcm);
	out->pcm = NULL;
	if (out->spk_on)
		set_fe_route(card, BE_SPEAKER, mm, false, 0);
	if (out->hp_on)
		set_fe_route(card, BE_HEADPHONE, mm, false, 0);
	out->spk_on = out->hp_on = false;
}

/* Called with out->lock held. */
static int out_open_pcm(struct gta_stream_out *out)
{
	struct gta_audio_device *adev = out->adev;
	unsigned int mm = out->route->pcm_device + 1;
	int ret;

	pthread_mutex_lock(&adev->lock);
	ret = adev_card_ready(adev);
	pthread_mutex_unlock(&adev->lock);
	if (ret)
		return ret;

	out->hp_on = !!(out->devices & OUT_HEADPHONE_DEVICES);
	out->spk_on = !out->hp_on || (out->devices & AUDIO_DEVICE_OUT_SPEAKER);

	/* DPCM needs the FE routed to a BE before the FE is prepared. */
	if (out->spk_on)
		set_fe_route(adev->card, BE_SPEAKER, mm, false, 1);
	if (out->hp_on)
		set_fe_route(adev->card, BE_HEADPHONE, mm, false, 1);

	out->pcm = pcm_open(adev->card, out->route->pcm_device,
			    PCM_OUT | PCM_MONOTONIC, &out->cfg);
	if (!out->pcm || !pcm_is_ready(out->pcm)) {
		ALOGE("pcm_open(%d,%u): %s", adev->card, out->route->pcm_device,
		      out->pcm ? pcm_get_error(out->pcm) : "no memory");
		if (out->pcm)
			pcm_close(out->pcm);
		out->pcm = NULL;
		if (out->spk_on)
			set_fe_route(adev->card, BE_SPEAKER, mm, false, 0);
		if (out->hp_on)
			set_fe_route(adev->card, BE_HEADPHONE, mm, false, 0);
		out->spk_on = out->hp_on = false;
		return -EIO;
	}
	ALOGI("output MultiMedia%u -> %s%s", mm,
	      out->spk_on ? "speaker " : "", out->hp_on ? "headphone" : "");
	return 0;
}

static int out_standby(struct audio_stream *s)
{
	struct gta_stream_out *out = (struct gta_stream_out *)s;

	pthread_mutex_lock(&out->lock);
	out_close_pcm(out);
	pthread_mutex_unlock(&out->lock);
	return 0;
}

static int stream_dump(const struct audio_stream *s, int fd)
{
	return 0;
}

static audio_devices_t out_get_device(const struct audio_stream *s)
{
	return ((const struct gta_stream_out *)s)->devices;
}

static void out_route_to(struct gta_stream_out *out, audio_devices_t devices)
{
	pthread_mutex_lock(&out->lock);
	if (devices && devices != out->devices) {
		out->devices = devices;
		/* Reopened on the next write with the new backend. */
		out_close_pcm(out);
	}
	pthread_mutex_unlock(&out->lock);
}

static int out_set_device(struct audio_stream *s, audio_devices_t device)
{
	out_route_to((struct gta_stream_out *)s, device);
	return 0;
}

static int out_set_parameters(struct audio_stream *s, const char *kv)
{
	int routing = get_routing(kv);

	if (routing > 0)
		out_route_to((struct gta_stream_out *)s, (audio_devices_t)routing);
	return 0;
}

static char *stream_get_parameters(const struct audio_stream *s,
				   const char *keys)
{
	return strdup("");
}

static int stream_add_effect(const struct audio_stream *s, effect_handle_t e)
{
	return 0;
}

static int stream_remove_effect(const struct audio_stream *s, effect_handle_t e)
{
	return 0;
}

static uint32_t out_get_latency(const struct audio_stream_out *s)
{
	const struct gta_stream_out *out = (const struct gta_stream_out *)s;

	return out->cfg.period_size * out->cfg.period_count * 1000 / RATE;
}

static int out_set_volume(struct audio_stream_out *s, float left, float right)
{
	return -ENOSYS;
}

static ssize_t out_write(struct audio_stream_out *s, const void *buf,
			 size_t bytes)
{
	struct gta_stream_out *out = (struct gta_stream_out *)s;
	size_t frames = bytes / FRAME_BYTES;
	int ret = 0;

	pthread_mutex_lock(&out->lock);
	if (!out->pcm)
		ret = out_open_pcm(out);
	if (!ret) {
		ret = pcm_writei(out->pcm, buf, frames);
		if (ret < 0) {
			ALOGW("pcm_writei: %s", pcm_get_error(out->pcm));
			out_close_pcm(out);
		}
	}
	if (ret < 0)
		/* Keep the pace so the mixer thread does not spin. */
		sleep_frames(frames);
	out->frames_written += frames;
	pthread_mutex_unlock(&out->lock);
	return bytes;
}

static int out_get_render_position(const struct audio_stream_out *s,
				   uint32_t *dsp_frames)
{
	return -ENOSYS;
}

static int out_get_next_write_timestamp(const struct audio_stream_out *s,
					int64_t *timestamp)
{
	return -ENOSYS;
}

static int out_get_presentation_position(const struct audio_stream_out *s,
					 uint64_t *frames,
					 struct timespec *timestamp)
{
	struct gta_stream_out *out = (struct gta_stream_out *)s;
	unsigned int avail;
	int ret = -ENODATA;

	pthread_mutex_lock(&out->lock);
	if (out->pcm && !pcm_get_htimestamp(out->pcm, &avail, timestamp)) {
		uint64_t queued = pcm_get_buffer_size(out->pcm) - avail;

		if (queued <= out->frames_written) {
			*frames = out->frames_written - queued;
			ret = 0;
		}
	}
	pthread_mutex_unlock(&out->lock);
	return ret;
}

/* ------------------------------------------------------------------ */
/* input stream: the BE always runs 48 kHz stereo                      */

static uint32_t in_get_sample_rate(const struct audio_stream *s)
{
	return RATE;
}

static int in_set_sample_rate(struct audio_stream *s, uint32_t rate)
{
	return rate == RATE ? 0 : -ENOSYS;
}

static size_t in_channel_count(const struct gta_stream_in *in)
{
	return audio_channel_count_from_in_mask(in->channels);
}

static size_t in_get_buffer_size(const struct audio_stream *s)
{
	const struct gta_stream_in *in = (const struct gta_stream_in *)s;

	return IN_PERIOD_SIZE * in_channel_count(in) * 2;
}

static audio_channel_mask_t in_get_channels(const struct audio_stream *s)
{
	return ((const struct gta_stream_in *)s)->channels;
}

/* Called with in->lock held. */
static void in_close_pcm(struct gta_stream_in *in)
{
	if (!in->pcm)
		return;
	pcm_close(in->pcm);
	in->pcm = NULL;
	set_fe_route(in->adev->card, BE_MIC, IN_PCM_DEVICE + 1, true, 0);
}

/* Called with in->lock held. */
static int in_open_pcm(struct gta_stream_in *in)
{
	struct gta_audio_device *adev = in->adev;
	int ret;

	pthread_mutex_lock(&adev->lock);
	ret = adev_card_ready(adev);
	pthread_mutex_unlock(&adev->lock);
	if (ret)
		return ret;

	if (in->devices & AUDIO_DEVICE_IN_WIRED_HEADSET & ~AUDIO_DEVICE_BIT_IN)
		apply_path(adev->card, path_headset_mic,
			   ARRAY_LEN(path_headset_mic));
	else
		apply_path(adev->card, path_builtin_mic,
			   ARRAY_LEN(path_builtin_mic));

	set_fe_route(adev->card, BE_MIC, IN_PCM_DEVICE + 1, true, 1);
	in->pcm = pcm_open(adev->card, IN_PCM_DEVICE, PCM_IN, &in->cfg);
	if (!in->pcm || !pcm_is_ready(in->pcm)) {
		ALOGE("pcm_open(%d,%u,in): %s", adev->card, IN_PCM_DEVICE,
		      in->pcm ? pcm_get_error(in->pcm) : "no memory");
		if (in->pcm)
			pcm_close(in->pcm);
		in->pcm = NULL;
		set_fe_route(adev->card, BE_MIC, IN_PCM_DEVICE + 1, true, 0);
		return -EIO;
	}
	ALOGI("input MultiMedia%u <- %s mic", IN_PCM_DEVICE + 1,
	      (in->devices & AUDIO_DEVICE_IN_WIRED_HEADSET & ~AUDIO_DEVICE_BIT_IN) ?
	      "headset" : "built-in");
	return 0;
}

static int in_standby(struct audio_stream *s)
{
	struct gta_stream_in *in = (struct gta_stream_in *)s;

	pthread_mutex_lock(&in->lock);
	in_close_pcm(in);
	pthread_mutex_unlock(&in->lock);
	return 0;
}

static audio_devices_t in_get_device(const struct audio_stream *s)
{
	return ((const struct gta_stream_in *)s)->devices;
}

static void in_route_to(struct gta_stream_in *in, audio_devices_t devices)
{
	pthread_mutex_lock(&in->lock);
	if (devices && devices != in->devices) {
		in->devices = devices;
		in_close_pcm(in);
	}
	pthread_mutex_unlock(&in->lock);
}

static int in_set_device(struct audio_stream *s, audio_devices_t device)
{
	in_route_to((struct gta_stream_in *)s, device);
	return 0;
}

static int in_set_parameters(struct audio_stream *s, const char *kv)
{
	int routing = get_routing(kv);

	if (routing > 0)
		in_route_to((struct gta_stream_in *)s, (audio_devices_t)routing);
	return 0;
}

static int in_set_gain(struct audio_stream_in *s, float gain)
{
	return 0;
}

static ssize_t in_read(struct audio_stream_in *s, void *buffer, size_t bytes)
{
	struct gta_stream_in *in = (struct gta_stream_in *)s;
	size_t ch = in_channel_count(in);
	size_t frames = bytes / (ch * 2);
	int16_t *dst = buffer;
	void *src = buffer;
	int ret = 0;

	pthread_mutex_lock(&in->lock);
	if (ch == 1) {
		if (in->buf_frames < frames) {
			free(in->buf);
			in->buf = malloc(frames * FRAME_BYTES);
			in->buf_frames = in->buf ? frames : 0;
		}
		src = in->buf;
	}
	if (!in->pcm)
		ret = in_open_pcm(in);
	if (!ret && src) {
		ret = pcm_readi(in->pcm, src, frames);
		if (ret < 0) {
			ALOGW("pcm_readi: %s", pcm_get_error(in->pcm));
			in_close_pcm(in);
		}
	}
	if (ret < 0 || !src || in->adev->mic_mute) {
		memset(buffer, 0, bytes);
		if (ret < 0 || !src)
			sleep_frames(frames);
	} else if (ch == 1) {
		const int16_t *st = in->buf;
		size_t i;

		for (i = 0; i < frames; i++)
			dst[i] = (int16_t)(((int32_t)st[2 * i] + st[2 * i + 1]) / 2);
	}
	in->frames_read += frames;
	pthread_mutex_unlock(&in->lock);
	return bytes;
}

static uint32_t in_get_input_frames_lost(struct audio_stream_in *s)
{
	return 0;
}

static int in_get_capture_position(const struct audio_stream_in *s,
				   int64_t *frames, int64_t *time)
{
	struct gta_stream_in *in = (struct gta_stream_in *)s;

	pthread_mutex_lock(&in->lock);
	*frames = in->frames_read;
	*time = now_ns();
	pthread_mutex_unlock(&in->lock);
	return 0;
}

static int in_get_active_microphones(const struct audio_stream_in *s,
				     struct audio_microphone_characteristic_t *mic_array,
				     size_t *mic_count)
{
	*mic_count = 0;
	return 0;
}

/* ------------------------------------------------------------------ */
/* device                                                              */

static int adev_init_check(const struct audio_hw_device *dev)
{
	return 0;
}

static int adev_set_voice_volume(struct audio_hw_device *dev, float volume)
{
	return 0;
}

static int adev_set_master_volume(struct audio_hw_device *dev, float volume)
{
	return -ENOSYS;
}

static int adev_get_master_volume(struct audio_hw_device *dev, float *volume)
{
	return -ENOSYS;
}

static int adev_set_master_mute(struct audio_hw_device *dev, bool muted)
{
	return -ENOSYS;
}

static int adev_get_master_mute(struct audio_hw_device *dev, bool *muted)
{
	return -ENOSYS;
}

static int adev_set_mode(struct audio_hw_device *dev, audio_mode_t mode)
{
	return 0;
}

static int adev_set_mic_mute(struct audio_hw_device *dev, bool state)
{
	((struct gta_audio_device *)dev)->mic_mute = state;
	return 0;
}

static int adev_get_mic_mute(const struct audio_hw_device *dev, bool *state)
{
	*state = ((const struct gta_audio_device *)dev)->mic_mute;
	return 0;
}

static int adev_set_parameters(struct audio_hw_device *dev, const char *kv)
{
	return 0;
}

static char *adev_get_parameters(const struct audio_hw_device *dev,
				 const char *keys)
{
	return strdup("");
}

static size_t adev_get_input_buffer_size(const struct audio_hw_device *dev,
					 const struct audio_config *config)
{
	size_t ch = audio_channel_count_from_in_mask(config->channel_mask);

	/* Clients may ask at any rate; AudioFlinger resamples from 48 kHz. */
	return IN_PERIOD_SIZE * (ch ? ch : 1) * 2;
}

static int adev_open_output_stream(struct audio_hw_device *dev,
				   audio_io_handle_t handle,
				   audio_devices_t devices,
				   audio_output_flags_t flags,
				   struct audio_config *config,
				   struct audio_stream_out **stream_out,
				   const char *address)
{
	struct gta_audio_device *adev = (struct gta_audio_device *)dev;
	struct gta_stream_out *out;

	*stream_out = NULL;
	if (config->sample_rate != RATE ||
	    config->format != AUDIO_FORMAT_PCM_16_BIT ||
	    config->channel_mask != AUDIO_CHANNEL_OUT_STEREO) {
		config->sample_rate = RATE;
		config->format = AUDIO_FORMAT_PCM_16_BIT;
		config->channel_mask = AUDIO_CHANNEL_OUT_STEREO;
		return -EINVAL;
	}

	out = calloc(1, sizeof(*out));
	if (!out)
		return -ENOMEM;

	if (flags & AUDIO_OUTPUT_FLAG_PRIMARY)
		out->route = &route_primary;
	else if (flags & AUDIO_OUTPUT_FLAG_FAST)
		out->route = &route_fast;
	else
		out->route = &route_other;

	out->adev = adev;
	out->devices = devices;
	out->cfg.channels = CHANNELS;
	out->cfg.rate = RATE;
	out->cfg.format = PCM_FORMAT_S16_LE;
	out->cfg.period_size = out->route->period_size;
	out->cfg.period_count = out->route->period_count;
	out->cfg.start_threshold = out->cfg.period_size * 2;
	out->cfg.stop_threshold = out->cfg.period_size * out->cfg.period_count;
	pthread_mutex_init(&out->lock, NULL);

	out->stream.common.get_sample_rate = out_get_sample_rate;
	out->stream.common.set_sample_rate = out_set_sample_rate;
	out->stream.common.get_buffer_size = out_get_buffer_size;
	out->stream.common.get_channels = out_get_channels;
	out->stream.common.get_format = stream_get_format;
	out->stream.common.set_format = stream_set_format;
	out->stream.common.standby = out_standby;
	out->stream.common.dump = stream_dump;
	out->stream.common.get_device = out_get_device;
	out->stream.common.set_device = out_set_device;
	out->stream.common.set_parameters = out_set_parameters;
	out->stream.common.get_parameters = stream_get_parameters;
	out->stream.common.add_audio_effect = stream_add_effect;
	out->stream.common.remove_audio_effect = stream_remove_effect;
	out->stream.get_latency = out_get_latency;
	out->stream.set_volume = out_set_volume;
	out->stream.write = out_write;
	out->stream.get_render_position = out_get_render_position;
	out->stream.get_next_write_timestamp = out_get_next_write_timestamp;
	out->stream.get_presentation_position = out_get_presentation_position;

	ALOGI("open output: flags 0x%x devices 0x%x -> MultiMedia%u",
	      flags, devices, out->route->pcm_device + 1);
	*stream_out = &out->stream;
	return 0;
}

static void adev_close_output_stream(struct audio_hw_device *dev,
				     struct audio_stream_out *stream)
{
	struct gta_stream_out *out = (struct gta_stream_out *)stream;

	out_standby(&stream->common);
	pthread_mutex_destroy(&out->lock);
	free(out);
}

static int adev_open_input_stream(struct audio_hw_device *dev,
				  audio_io_handle_t handle,
				  audio_devices_t devices,
				  struct audio_config *config,
				  struct audio_stream_in **stream_in,
				  audio_input_flags_t flags,
				  const char *address,
				  audio_source_t source)
{
	struct gta_audio_device *adev = (struct gta_audio_device *)dev;
	struct gta_stream_in *in;

	*stream_in = NULL;
	if (config->sample_rate != RATE ||
	    config->format != AUDIO_FORMAT_PCM_16_BIT ||
	    (config->channel_mask != AUDIO_CHANNEL_IN_MONO &&
	     config->channel_mask != AUDIO_CHANNEL_IN_STEREO)) {
		/* AudioFlinger retries with this and converts. */
		if (config->channel_mask != AUDIO_CHANNEL_IN_MONO)
			config->channel_mask = AUDIO_CHANNEL_IN_STEREO;
		config->sample_rate = RATE;
		config->format = AUDIO_FORMAT_PCM_16_BIT;
		return -EINVAL;
	}

	in = calloc(1, sizeof(*in));
	if (!in)
		return -ENOMEM;
	in->adev = adev;
	in->channels = config->channel_mask;
	in->devices = devices;
	in->cfg.channels = CHANNELS;
	in->cfg.rate = RATE;
	in->cfg.format = PCM_FORMAT_S16_LE;
	in->cfg.period_size = IN_PERIOD_SIZE;
	in->cfg.period_count = IN_PERIOD_COUNT;
	pthread_mutex_init(&in->lock, NULL);

	in->stream.common.get_sample_rate = in_get_sample_rate;
	in->stream.common.set_sample_rate = in_set_sample_rate;
	in->stream.common.get_buffer_size = in_get_buffer_size;
	in->stream.common.get_channels = in_get_channels;
	in->stream.common.get_format = stream_get_format;
	in->stream.common.set_format = stream_set_format;
	in->stream.common.standby = in_standby;
	in->stream.common.dump = stream_dump;
	in->stream.common.get_device = in_get_device;
	in->stream.common.set_device = in_set_device;
	in->stream.common.set_parameters = in_set_parameters;
	in->stream.common.get_parameters = stream_get_parameters;
	in->stream.common.add_audio_effect = stream_add_effect;
	in->stream.common.remove_audio_effect = stream_remove_effect;
	in->stream.set_gain = in_set_gain;
	in->stream.read = in_read;
	in->stream.get_input_frames_lost = in_get_input_frames_lost;
	in->stream.get_capture_position = in_get_capture_position;
	in->stream.get_active_microphones = in_get_active_microphones;

	ALOGI("open input: mask 0x%x devices 0x%x source %d",
	      in->channels, devices, source);
	*stream_in = &in->stream;
	return 0;
}

static void adev_close_input_stream(struct audio_hw_device *dev,
				    struct audio_stream_in *stream)
{
	struct gta_stream_in *in = (struct gta_stream_in *)stream;

	in_standby(&stream->common);
	pthread_mutex_destroy(&in->lock);
	free(in->buf);
	free(in);
}

static int adev_dump(const struct audio_hw_device *dev, int fd)
{
	return 0;
}

static int adev_close(hw_device_t *device)
{
	struct gta_audio_device *adev = (struct gta_audio_device *)device;

	pthread_mutex_destroy(&adev->lock);
	free(adev);
	return 0;
}

static int adev_open(const hw_module_t *module, const char *name,
		     hw_device_t **device)
{
	struct gta_audio_device *adev;

	if (strcmp(name, AUDIO_HARDWARE_INTERFACE))
		return -EINVAL;

	adev = calloc(1, sizeof(*adev));
	if (!adev)
		return -ENOMEM;
	pthread_mutex_init(&adev->lock, NULL);
	adev->card = -ENODEV;

	adev->dev.common.tag = HARDWARE_DEVICE_TAG;
	/* 2.0: no audio patch support, routing comes through set_parameters. */
	adev->dev.common.version = AUDIO_DEVICE_API_VERSION_2_0;
	adev->dev.common.module = (struct hw_module_t *)module;
	adev->dev.common.close = adev_close;

	adev->dev.init_check = adev_init_check;
	adev->dev.set_voice_volume = adev_set_voice_volume;
	adev->dev.set_master_volume = adev_set_master_volume;
	adev->dev.get_master_volume = adev_get_master_volume;
	adev->dev.set_master_mute = adev_set_master_mute;
	adev->dev.get_master_mute = adev_get_master_mute;
	adev->dev.set_mode = adev_set_mode;
	adev->dev.set_mic_mute = adev_set_mic_mute;
	adev->dev.get_mic_mute = adev_get_mic_mute;
	adev->dev.set_parameters = adev_set_parameters;
	adev->dev.get_parameters = adev_get_parameters;
	adev->dev.get_input_buffer_size = adev_get_input_buffer_size;
	adev->dev.open_output_stream = adev_open_output_stream;
	adev->dev.close_output_stream = adev_close_output_stream;
	adev->dev.open_input_stream = adev_open_input_stream;
	adev->dev.close_input_stream = adev_close_input_stream;
	adev->dev.dump = adev_dump;

	/* The ADSP may still be booting: the card is looked up again later. */
	pthread_mutex_lock(&adev->lock);
	adev_card_ready(adev);
	pthread_mutex_unlock(&adev->lock);
	ALOGI("opened, card %d", adev->card);

	*device = &adev->dev.common;
	return 0;
}

static struct hw_module_methods_t hal_module_methods = {
	.open = adev_open,
};

__attribute__((visibility("default")))
struct audio_module HAL_MODULE_INFO_SYM = {
	.common = {
		.tag = HARDWARE_MODULE_TAG,
		.module_api_version = AUDIO_MODULE_API_VERSION_0_1,
		.hal_api_version = HARDWARE_HAL_API_VERSION,
		.id = AUDIO_HARDWARE_MODULE_ID,
		.name = "gta4lwifi 6.12 audio HAL",
		.author = "jessijs",
		.methods = &hal_module_methods,
	},
};
