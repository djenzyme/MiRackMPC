// Audio output for the MPC build: a fixed ALSA device (the MPC's main outs 1/2 by default) instead
// of RtAudio. RtAudio probes every ALSA device with blocking opens, which hung the MPC; this opens
// one known device without blocking and feeds it from a plain thread.
//
// MIRACK_AUDIO_DEVICE  ALSA device name (default "plughw:0,0": card 0 = the MPC, with format,
//                      rate and channel conversion, as ScummVM uses)
#ifdef MPC
#include "audio.hpp"
#include "engine.hpp"
#include "util/common.hpp"
#include <alsa/asoundlib.h>
#include <atomic>
#include <chrono>
#include <map>
#include <mutex>
#include <thread>
#include <vector>

namespace rack {

struct MpcStream {
	snd_pcm_t *pcm = NULL;
	std::thread thread;
	std::atomic<bool> run{true};
	std::atomic<bool> exited{false};
	int frames = 256;
};

static std::map<AudioIO*, MpcStream*> streams;
static std::mutex streamsMutex;

static void streamThread(AudioIO *io, MpcStream *s) {
	std::vector<float> buf(s->frames * 2);
	while (s->run) {
		std::fill(buf.begin(), buf.end(), 0.f);
		io->processStream(NULL, buf.data(), s->frames);
		snd_pcm_sframes_t n = snd_pcm_writei(s->pcm, buf.data(), s->frames);
		if (n < 0) {
			n = snd_pcm_recover(s->pcm, (int) n, 1);
			if (n < 0) {
				warn("MPC audio: write failed: %s", snd_strerror((int) n));
				std::this_thread::sleep_for(std::chrono::milliseconds(50));
			}
		}
	}
	s->exited = true;
}

std::string mpcAudioDeviceName() {
	const char *d = getenv("MIRACK_AUDIO_DEVICE");
	return d ? d : "plughw:0,0";
}

bool mpcAudioOpen(AudioIO *io, int *sampleRate, int *blockSize) {
	std::lock_guard<std::mutex> lock(streamsMutex);
	if (streams.count(io))
		return true;
	std::string dev = mpcAudioDeviceName();
	snd_pcm_t *pcm = NULL;
	// Non-blocking open: a busy device fails at once instead of hanging the UI.
	int err = snd_pcm_open(&pcm, dev.c_str(), SND_PCM_STREAM_PLAYBACK, SND_PCM_NONBLOCK);
	if (err < 0) {
		warn("MPC audio: cannot open %s: %s", dev.c_str(), snd_strerror(err));
		return false;
	}
	snd_pcm_nonblock(pcm, 0);
	int rate = *sampleRate > 0 ? *sampleRate : 48000;
	int frames = *blockSize > 0 ? *blockSize : 256;
	// Three blocks of buffering first; some rates need more on the MPC, so retry with larger buffers.
	unsigned latencyUs = (unsigned) (3.0 * frames / rate * 1e6);
	err = -1;
	for (int attempt = 0; attempt < 4 && err < 0; attempt++, latencyUs *= 2) {
		err = snd_pcm_set_params(pcm, SND_PCM_FORMAT_FLOAT_LE, SND_PCM_ACCESS_RW_INTERLEAVED, 2, rate, 1, latencyUs);
		if (err < 0)
			info("MPC audio: %d Hz with %u us buffer refused (%s)%s", rate, latencyUs, snd_strerror(err), attempt < 3 ? ", retrying" : "");
	}
	if (err < 0) {
		warn("MPC audio: cannot set %d Hz stereo float on %s: %s", rate, dev.c_str(), snd_strerror(err));
		snd_pcm_close(pcm);
		return false;
	}
	snd_pcm_uframes_t bufferSize = 0, periodSize = 0;
	snd_pcm_get_params(pcm, &bufferSize, &periodSize);
	info("MPC audio: %s open, %d Hz, block %d, ALSA buffer %lu, period %lu", dev.c_str(), rate, frames,
		(unsigned long) bufferSize, (unsigned long) periodSize);

	MpcStream *s = new MpcStream();
	s->pcm = pcm;
	s->frames = frames;
	streams[io] = s;
	*sampleRate = rate;
	*blockSize = frames;
	s->thread = std::thread(streamThread, io, s);
	return true;
}

void mpcAudioClose(AudioIO *io) {
	MpcStream *s;
	{
		std::lock_guard<std::mutex> lock(streamsMutex);
		auto it = streams.find(io);
		if (it == streams.end())
			return;
		s = it->second;
		streams.erase(it);
	}
	s->run = false;
	// Don't hang the UI if the engine never hands the block back: give up after a second.
	for (int i = 0; i < 100 && !s->exited; i++)
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	if (s->exited) {
		s->thread.join();
		snd_pcm_drop(s->pcm);
		snd_pcm_close(s->pcm);
		delete s;
		info("MPC audio: closed");
	}
	else {
		s->thread.detach();   // leaked on purpose; the stream is unusable anyway
		warn("MPC audio: stream thread did not stop; left it running");
	}
}

} // namespace rack
#endif // MPC
