// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#include "AutoGainLimiter.h"

#include <algorithm>
#include <cmath>

namespace AutoGainLimiter {

static float fromDb(float db) {
	return std::pow(10.f, db / 20.f);
}

// One-pole smoothing factor for a chunk of `seconds` and a time constant in ms
static float smoothing(float seconds, float timeMs) {
	if (timeMs <= 0.f) {
		return 1.f;
	}
	return 1.f - std::exp(-seconds / (timeMs / 1000.f));
}

void process(float *samples, std::size_t frames, unsigned int channels, float sampleRate, const Params &params,
			 State &state) {
	const std::size_t count = frames * channels;
	if (!samples || count == 0 || sampleRate <= 0.f) {
		return;
	}

	double sum  = 0.0;
	float peak  = 0.f;
	for (std::size_t i = 0; i < count; ++i) {
		const float s = samples[i];
		sum += static_cast< double >(s) * s;
		peak = std::max(peak, std::fabs(s));
	}
	const float rms = static_cast< float >(std::sqrt(sum / static_cast< double >(count)));
	if (!std::isfinite(rms) || !std::isfinite(peak)) {
		return;
	}

	const float seconds = static_cast< float >(frames) / sampleRate;
	const float minGain = fromDb(-std::fabs(params.maxCutDb));
	const float maxGain = fromDb(std::fabs(params.maxBoostDb));

	// Silence, padding and concealed packets sit under the gate: keep the gain as it is
	if (rms > fromDb(params.gateDb)) {
		const float desired = std::max(minGain, std::min(fromDb(params.targetDb) / rms, maxGain));
		const float k       = smoothing(seconds, desired < state.gain ? params.attackMs : params.releaseMs);
		state.gain += (desired - state.gain) * k;
	}
	state.gain = std::max(minGain, std::min(state.gain, maxGain));

	// Limiter: drops at once to whatever keeps this chunk's peak under the ceiling, then lets go smoothly
	state.limiterGain += (1.f - state.limiterGain) * smoothing(seconds, 100.f);
	if (params.ceilingDb < 0.f && peak > 0.f) {
		state.limiterGain = std::min(state.limiterGain, fromDb(params.ceilingDb) / (peak * state.gain));
	}
	state.limiterGain = std::min(state.limiterGain, 1.f);

	// Falling gain takes effect from the first sample; rising gain is ramped to avoid clicks
	const float target = state.gain * state.limiterGain;
	const float start  = target < state.applied ? target : state.applied;
	const float step   = (target - start) / static_cast< float >(frames);
	for (std::size_t f = 0; f < frames; ++f) {
		const float g = start + step * static_cast< float >(f + 1);
		for (unsigned int c = 0; c < channels; ++c) {
			samples[f * channels + c] *= g;
		}
	}
	state.applied = target;
}

} // namespace AutoGainLimiter
