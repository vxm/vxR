#pragma once
#include <vector>

namespace studio {
// Fit one uninterrupted, silence-trimmed 24 kHz mono utterance. Split the
// result around handbacks afterwards so the resumed word stays continuous.
// Both clips must be nonempty, at most 60 s, and within 4x of each other.
// Aim for 0.75–1.4x by setting a suitable synthesis rate first.
std::vector<double> fitSpeech(const std::vector<double> &mono,int frames);
}
