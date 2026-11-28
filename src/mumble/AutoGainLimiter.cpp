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

	// Settings come from a file or a profile and may hold anything: clamp to the ranges of the settings page
	const auto bound = [](float v, float lo, float hi) { return std::isfinite(v) ? std::max(lo, std::min(v, hi)) : lo; };
	const float targetDb  = bound(params.targetDb, -60.f, -3.f);
	const float attackMs  = bound(params.attackMs, 1.f, 2000.f);
	const float releaseMs = bound(params.releaseMs, 50.f, 10000.f);
	const float gateDb    = bound(params.gateDb, -90.f, -20.f);
	const float ceilingDb = bound(params.ceilingDb, -120.f, 0.f); // never above full scale, so there is always a limit

	const float seconds = static_cast< float >(frames) / sampleRate;
	const float minGain = fromDb(-bound(params.maxCutDb, 0.f, 30.f));
	const float maxGain = fromDb(bound(params.maxBoostDb, 0.f, 30.f));

	// Silence, padding and concealed packets sit under the gate: keep the gain as it is
	if (rms > fromDb(gateDb)) {
		const float desired = std::max(minGain, std::min(fromDb(targetDb) / rms, maxGain));
		const float k       = smoothing(seconds, desired < state.gain ? attackMs : releaseMs);
		state.gain += (desired - state.gain) * k;
	}
	state.gain = std::max(minGain, std::min(state.gain, maxGain));

	// Limiter: drops at once to whatever keeps this chunk's peak under the ceiling, then lets go smoothly
	state.limiterGain += (1.f - state.limiterGain) * smoothing(seconds, 100.f);
	if (peak > 0.f) {
		state.limiterGain = std::min(state.limiterGain, fromDb(ceilingDb) / (peak * state.gain));
	}
	state.limiterGain = std::min(state.limiterGain, 1.f);

	// Falling gain takes effect from the first sample; rising gain is ramped to avoid clicks
	const float target = state.gain * state.limiterGain;
	if (!std::isfinite(target) || !std::isfinite(state.applied)) {
		state = State();
		return;
	}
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
