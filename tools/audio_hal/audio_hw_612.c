// SPDX-License-Identifier: Apache-2.0
/*
 * audio_hw_612: minimal legacy primary audio HAL for the Galaxy Tab A7
 * (SM-T500, gta4lwifi) running the mainline-style 6.12 kernel.
 *
 * The QTI audio HAL shipped in the vendor image only knows the downstream
 * 4.19 sound card. On 6.12 the card is the upstream q6asm/q6afe/q6routing
 * "gta4lwifi" card (sm8250.c machine driver):
 *
 *   FE pcmC<card>D0p  MultiMedia1  -> primary output
 *   FE pcmC<card>D1p  MultiMedia2  -> fast output
 *   FE pcmC<card>D2p  MultiMedia3  -> any other output
 *   BE PRI_MI2S_RX    -> 4x FourSemi FS18xx speaker amplifiers
 *
 * This HAL is loaded by the vendor android.hardware.audio@6.0 service as
 * audio.primary.<ro.board.platform>.so. It only needs tinyalsa: the FE is
 * routed to the speaker BE through the q6routing mixer while it is open,
 * and Android does the volume in software (set_volume is not supported).
 *
 * Microphones and the headset jack (WCD937x) are not wired yet: input
 * streams deliver silence at the right pace so the framework stays happy.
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
#define OUT_RATE         48000
#define OUT_CHANNELS     2
#define OUT_FRAME_BYTES  (OUT_CHANNELS * 2)
#define IN_PERIOD_MS     20

/* Speaker amplifier gain, 0..255 (0.375 dB steps, 255 = 0 dB). */
#define SPK_VOL_PROP     "persist.vendor.audio612.spk_vol"
#define SPK_VOL_DEFAULT  239

static const char *const amp_prefix[] = { "LTOP", "LBTM", "RTOP", "RBTM" };

struct out_route {
	unsigned int pcm_device;
	const char *mixer_ctl;
	unsigned int period_size;
	unsigned int period_count;
};

static const struct out_route route_primary = {
	0, "PRI_MI2S_RX Audio Mixer MultiMedia1", 960, 4,
};
static const struct out_route route_fast = {
	1, "PRI_MI2S_RX Audio Mixer MultiMedia2", 480, 4,
};
static const struct out_route route_other = {
	2, "PRI_MI2S_RX Audio Mixer MultiMedia3", 960, 4,
};

struct gta_audio_device {
	struct audio_hw_device dev;
	pthread_mutex_t lock;
	int card;
	bool mic_mute;
	bool master_mute;
};

struct gta_stream_out {
	struct audio_stream_out stream;
	pthread_mutex_t lock;
	struct gta_audio_device *adev;
	const struct out_route *route;
	struct pcm_config cfg;
	struct pcm *pcm;
	audio_devices_t devices;
	uint64_t frames_written;
};

struct gta_stream_in {
	struct audio_stream_in stream;
	pthread_mutex_t lock;
	uint32_t rate;
	audio_channel_mask_t channels;
	audio_devices_t devices;
	bool standby;
	struct timespec next;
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

static void mixer_set_int(struct mixer *mixer, const char *name, int value)
{
	struct mixer_ctl *ctl = mixer_get_ctl_by_name(mixer, name);

	if (!ctl) {
		ALOGW("mixer control '%s' not found", name);
		return;
	}
	if (mixer_ctl_set_value(ctl, 0, value))
		ALOGW("failed to set '%s' to %d", name, value);
}

static void set_route(int card, const char *ctl, int on)
{
	struct mixer *mixer = mixer_open(card);

	if (!mixer) {
		ALOGE("cannot open mixer of card %d", card);
		return;
	}
	mixer_set_int(mixer, ctl, on);
	mixer_close(mixer);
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
	for (i = 0; i < sizeof(amp_prefix) / sizeof(amp_prefix[0]); i++) {
		snprintf(name, sizeof(name), "%s Volume", amp_prefix[i]);
		mixer_set_int(mixer, name, vol);
	}
	mixer_close(mixer);
	ALOGI("speaker gain %d/255", vol);
}

static int64_t ts_ns(const struct timespec *ts)
{
	return (int64_t)ts->tv_sec * 1000000000LL + ts->tv_nsec;
}

static void sleep_frames(size_t frames, uint32_t rate)
{
	usleep((useconds_t)(frames * 1000000ULL / rate));
}

/* ------------------------------------------------------------------ */
/* output stream                                                       */

static uint32_t out_get_sample_rate(const struct audio_stream *s)
{
	return OUT_RATE;
}

static int out_set_sample_rate(struct audio_stream *s, uint32_t rate)
{
	return rate == OUT_RATE ? 0 : -ENOSYS;
}

static size_t out_get_buffer_size(const struct audio_stream *s)
{
	const struct gta_stream_out *out = (const struct gta_stream_out *)s;

	return out->cfg.period_size * OUT_FRAME_BYTES;
}

static audio_channel_mask_t out_get_channels(const struct audio_stream *s)
{
	return AUDIO_CHANNEL_OUT_STEREO;
}

static audio_format_t out_get_format(const struct audio_stream *s)
{
	return AUDIO_FORMAT_PCM_16_BIT;
}

static int out_set_format(struct audio_stream *s, audio_format_t format)
{
	return format == AUDIO_FORMAT_PCM_16_BIT ? 0 : -ENOSYS;
}

/* Called with out->lock held. */
static void out_close_pcm(struct gta_stream_out *out)
{
	if (!out->pcm)
		return;
	pcm_close(out->pcm);
	out->pcm = NULL;
	set_route(out->adev->card, out->route->mixer_ctl, 0);
}

/* Called with out->lock held. */
static int out_open_pcm(struct gta_stream_out *out)
{
	struct gta_audio_device *adev = out->adev;

	if (adev->card < 0) {
		adev->card = find_card();
		if (adev->card < 0)
			return adev->card;
		set_speaker_gain(adev->card);
	}

	/* DPCM needs the FE routed to a BE before the FE is prepared. */
	set_route(adev->card, out->route->mixer_ctl, 1);
	out->pcm = pcm_open(adev->card, out->route->pcm_device,
			    PCM_OUT | PCM_MONOTONIC, &out->cfg);
	if (!out->pcm || !pcm_is_ready(out->pcm)) {
		ALOGE("pcm_open(%d,%u): %s", adev->card, out->route->pcm_device,
		      out->pcm ? pcm_get_error(out->pcm) : "no memory");
		if (out->pcm)
			pcm_close(out->pcm);
		out->pcm = NULL;
		set_route(adev->card, out->route->mixer_ctl, 0);
		return -EIO;
	}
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

static int out_dump(const struct audio_stream *s, int fd)
{
	return 0;
}

static audio_devices_t out_get_device(const struct audio_stream *s)
{
	return ((const struct gta_stream_out *)s)->devices;
}

static int out_set_device(struct audio_stream *s, audio_devices_t device)
{
	((struct gta_stream_out *)s)->devices = device;
	return 0;
}

static int out_set_parameters(struct audio_stream *s, const char *kv)
{
	return 0;
}

static char *out_get_parameters(const struct audio_stream *s, const char *keys)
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

	return out->cfg.period_size * out->cfg.period_count * 1000 / OUT_RATE;
}

static int out_set_volume(struct audio_stream_out *s, float left, float right)
{
	return -ENOSYS;
}

static ssize_t out_write(struct audio_stream_out *s, const void *buf,
			 size_t bytes)
{
	struct gta_stream_out *out = (struct gta_stream_out *)s;
	size_t frames = bytes / OUT_FRAME_BYTES;
	int ret = 0;

	pthread_mutex_lock(&out->lock);
	if (!out->pcm)
		ret = out_open_pcm(out);
	if (!ret && !out->adev->master_mute) {
		ret = pcm_writei(out->pcm, buf, frames);
		if (ret < 0) {
			ALOGW("pcm_writei: %s", pcm_get_error(out->pcm));
			out_close_pcm(out);
		}
	}
	if (ret < 0 || out->adev->master_mute)
		/* Keep the pace so the mixer thread does not spin. */
		sleep_frames(frames, OUT_RATE);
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
/* input stream (silence until the WCD937x microphones are wired)      */

static uint32_t in_get_sample_rate(const struct audio_stream *s)
{
	return ((const struct gta_stream_in *)s)->rate;
}

static int in_set_sample_rate(struct audio_stream *s, uint32_t rate)
{
	return -ENOSYS;
}

static size_t in_frames_per_period(const struct gta_stream_in *in)
{
	return in->rate * IN_PERIOD_MS / 1000;
}

static size_t in_frame_bytes(const struct gta_stream_in *in)
{
	return audio_channel_count_from_in_mask(in->channels) * 2;
}

static size_t in_get_buffer_size(const struct audio_stream *s)
{
	const struct gta_stream_in *in = (const struct gta_stream_in *)s;

	return in_frames_per_period(in) * in_frame_bytes(in);
}

static audio_channel_mask_t in_get_channels(const struct audio_stream *s)
{
	return ((const struct gta_stream_in *)s)->channels;
}

static audio_format_t in_get_format(const struct audio_stream *s)
{
	return AUDIO_FORMAT_PCM_16_BIT;
}

static int in_set_format(struct audio_stream *s, audio_format_t format)
{
	return format == AUDIO_FORMAT_PCM_16_BIT ? 0 : -ENOSYS;
}

static int in_standby(struct audio_stream *s)
{
	struct gta_stream_in *in = (struct gta_stream_in *)s;

	pthread_mutex_lock(&in->lock);
	in->standby = true;
	pthread_mutex_unlock(&in->lock);
	return 0;
}

static audio_devices_t in_get_device(const struct audio_stream *s)
{
	return ((const struct gta_stream_in *)s)->devices;
}

static int in_set_device(struct audio_stream *s, audio_devices_t device)
{
	((struct gta_stream_in *)s)->devices = device;
	return 0;
}

static int in_set_gain(struct audio_stream_in *s, float gain)
{
	return 0;
}

static ssize_t in_read(struct audio_stream_in *s, void *buf, size_t bytes)
{
	struct gta_stream_in *in = (struct gta_stream_in *)s;
	size_t frames = bytes / in_frame_bytes(in);
	struct timespec now;
	int64_t wait_ns;

	pthread_mutex_lock(&in->lock);
	clock_gettime(CLOCK_MONOTONIC, &now);
	if (in->standby) {
		in->next = now;
		in->standby = false;
	}
	/* Deliver silence in real time. */
	wait_ns = ts_ns(&in->next) - ts_ns(&now);
	if (wait_ns > 0)
		usleep((useconds_t)(wait_ns / 1000));
	{
		int64_t next = ts_ns(&in->next) +
			       (int64_t)frames * 1000000000LL / in->rate;

		in->next.tv_sec = next / 1000000000LL;
		in->next.tv_nsec = next % 1000000000LL;
	}
	in->frames_read += frames;
	pthread_mutex_unlock(&in->lock);

	memset(buf, 0, bytes);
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
	struct timespec now;

	pthread_mutex_lock(&in->lock);
	clock_gettime(CLOCK_MONOTONIC, &now);
	*frames = in->frames_read;
	*time = ts_ns(&now);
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

static bool in_config_ok(const struct audio_config *config)
{
	switch (config->sample_rate) {
	case 8000: case 11025: case 12000: case 16000: case 22050:
	case 24000: case 32000: case 44100: case 48000:
		break;
	default:
		return false;
	}
	if (config->format != AUDIO_FORMAT_PCM_16_BIT)
		return false;
	return config->channel_mask == AUDIO_CHANNEL_IN_MONO ||
	       config->channel_mask == AUDIO_CHANNEL_IN_STEREO ||
	       config->channel_mask == AUDIO_CHANNEL_IN_FRONT_BACK;
}

static size_t adev_get_input_buffer_size(const struct audio_hw_device *dev,
					 const struct audio_config *config)
{
	if (!in_config_ok(config))
		return 0;
	return config->sample_rate * IN_PERIOD_MS / 1000 *
	       audio_channel_count_from_in_mask(config->channel_mask) * 2;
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
	if (config->sample_rate != OUT_RATE ||
	    config->format != AUDIO_FORMAT_PCM_16_BIT ||
	    config->channel_mask != AUDIO_CHANNEL_OUT_STEREO) {
		config->sample_rate = OUT_RATE;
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
	out->cfg.channels = OUT_CHANNELS;
	out->cfg.rate = OUT_RATE;
	out->cfg.format = PCM_FORMAT_S16_LE;
	out->cfg.period_size = out->route->period_size;
	out->cfg.period_count = out->route->period_count;
	out->cfg.start_threshold = out->cfg.period_size;
	out->cfg.stop_threshold = out->cfg.period_size * out->cfg.period_count;
	pthread_mutex_init(&out->lock, NULL);

	out->stream.common.get_sample_rate = out_get_sample_rate;
	out->stream.common.set_sample_rate = out_set_sample_rate;
	out->stream.common.get_buffer_size = out_get_buffer_size;
	out->stream.common.get_channels = out_get_channels;
	out->stream.common.get_format = out_get_format;
	out->stream.common.set_format = out_set_format;
	out->stream.common.standby = out_standby;
	out->stream.common.dump = out_dump;
	out->stream.common.get_device = out_get_device;
	out->stream.common.set_device = out_set_device;
	out->stream.common.set_parameters = out_set_parameters;
	out->stream.common.get_parameters = out_get_parameters;
	out->stream.common.add_audio_effect = stream_add_effect;
	out->stream.common.remove_audio_effect = stream_remove_effect;
	out->stream.get_latency = out_get_latency;
	out->stream.set_volume = out_set_volume;
	out->stream.write = out_write;
	out->stream.get_render_position = out_get_render_position;
	out->stream.get_next_write_timestamp = out_get_next_write_timestamp;
	out->stream.get_presentation_position = out_get_presentation_position;

	ALOGI("open output: flags 0x%x devices 0x%x -> pcm device %u",
	      flags, devices, out->route->pcm_device);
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
	struct gta_stream_in *in;

	*stream_in = NULL;
	if (!in_config_ok(config)) {
		config->sample_rate = 48000;
		config->format = AUDIO_FORMAT_PCM_16_BIT;
		config->channel_mask = AUDIO_CHANNEL_IN_MONO;
		return -EINVAL;
	}

	in = calloc(1, sizeof(*in));
	if (!in)
		return -ENOMEM;
	in->rate = config->sample_rate;
	in->channels = config->channel_mask;
	in->devices = devices;
	in->standby = true;
	pthread_mutex_init(&in->lock, NULL);

	in->stream.common.get_sample_rate = in_get_sample_rate;
	in->stream.common.set_sample_rate = in_set_sample_rate;
	in->stream.common.get_buffer_size = in_get_buffer_size;
	in->stream.common.get_channels = in_get_channels;
	in->stream.common.get_format = in_get_format;
	in->stream.common.set_format = in_set_format;
	in->stream.common.standby = in_standby;
	in->stream.common.dump = out_dump;
	in->stream.common.get_device = in_get_device;
	in->stream.common.set_device = in_set_device;
	in->stream.common.set_parameters = out_set_parameters;
	in->stream.common.get_parameters = out_get_parameters;
	in->stream.common.add_audio_effect = stream_add_effect;
	in->stream.common.remove_audio_effect = stream_remove_effect;
	in->stream.set_gain = in_set_gain;
	in->stream.read = in_read;
	in->stream.get_input_frames_lost = in_get_input_frames_lost;
	in->stream.get_capture_position = in_get_capture_position;
	in->stream.get_active_microphones = in_get_active_microphones;

	ALOGI("open input (silence): rate %u mask 0x%x devices 0x%x",
	      in->rate, in->channels, devices);
	*stream_in = &in->stream;
	return 0;
}

static void adev_close_input_stream(struct audio_hw_device *dev,
				    struct audio_stream_in *stream)
{
	struct gta_stream_in *in = (struct gta_stream_in *)stream;

	pthread_mutex_destroy(&in->lock);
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

	/* The ADSP may still be booting: look the card up lazily too. */
	adev->card = find_card();
	if (adev->card >= 0)
		set_speaker_gain(adev->card);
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
