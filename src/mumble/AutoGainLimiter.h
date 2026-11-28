// Personal customisation (muminahommia): per-user receiver-side auto-gain with a peak limiter.
// Quiet speech is raised, loud speech lowered, and a sudden shout after a whisper never passes the ceiling.
// Design notes: docs/muminahommia_per_user_auto_gain_limiter_proposal.md

#ifndef MUMBLE_MUMBLE_AUTOGAINLIMITER_H_
#define MUMBLE_MUMBLE_AUTOGAINLIMITER_H_

#include <cstddef>

namespace AutoGainLimiter {

struct Params {
	float targetDb    = -20.f; ///< wanted speech level (RMS, dBFS)
	float maxBoostDb  = 12.f;  ///< highest gain that may be applied
	float maxCutDb    = 12.f;  ///< lowest gain, as a positive number of dB
	float attackMs    = 50.f;  ///< how fast the gain falls when the user gets louder
	float releaseMs   = 1000.f; ///< how fast the gain rises when the user gets quieter
	float gateDb      = -50.f; ///< chunks quieter than this leave the gain untouched
	float ceilingDb   = -6.f;  ///< peak limit after gain (at most 0 = full scale, the limiter is always on)
};

/// Kept per user, so the gain carries over from one sentence to the next
struct State {
	float gain        = 1.f; ///< smoothed auto-gain
	float limiterGain = 1.f; ///< extra attenuation from the peak limiter, 1 = none
	float applied     = 1.f; ///< total gain used at the end of the previous chunk
};

/// Processes `frames` frames of `channels` interleaved samples in place. One gain is used for all channels.
void process(float *samples, std::size_t frames, unsigned int channels, float sampleRate, const Params &params,
			 State &state);

} // namespace AutoGainLimiter

#endif
