#include "resampler.h"

#include <algorithm>
#include <cmath>

namespace mr {

namespace {
const double kPi = 3.14159265358979323846;
const double kBeta = 9.0;        // Kaiser window: about 90 dB of stop band
const double kZeroCrossings = 12.0;  // of the sinc, on each side, at the cutoff of the lower rate
const double kCutoff = 0.46;     // of the lower rate (92 % of its Nyquist frequency)
const int kMaxL = 320;
const size_t kMaxTable = 24000;  // coefficients (96 KB)

int gcd(int a, int b) {
    while (b != 0) {
        int t = a % b;
        a = b;
        b = t;
    }
    return a;
}

double besselI0(double x) {
    double sum = 1.0, term = 1.0;
    for (int k = 1; k < 60; k++) {
        term *= (x / (2.0 * k)) * (x / (2.0 * k));
        sum += term;
        if (term < 1e-12 * sum) break;
    }
    return sum;
}

int16_t toInt16(float v) {
    long r = lrintf(v);
    return (int16_t)(r > 32767 ? 32767 : r < -32768 ? -32768 : r);
}
}  // namespace

int Resampler::targetRate(int inRate) {
    if (inRate == 44100 || inRate == 48000) return inRate;
    return inRate > 0 && inRate % 11025 == 0 ? 44100 : 48000;
}

bool Resampler::init(int inRate, int outRate, std::string& error) {
    if (inRate < 1000 || outRate < 1000 || inRate > 400000 || outRate > 400000) {
        error = "the sample rate " + std::to_string(inRate) + " Hz is not usable";
        return false;
    }
    buf_.clear();
    base_ = total_ = produced_ = 0;
    int g = gcd(inRate, outRate);
    l_ = outRate / g;
    m_ = inRate / g;
    passthrough_ = l_ == 1 && m_ == 1;
    coef_.clear();
    if (passthrough_) return true;
    int wide = std::max(l_, m_);
    half_ = (int)std::ceil(kZeroCrossings * wide / l_) + 1;
    size_t taps = (size_t)(2 * half_ + 1);
    if (l_ > kMaxL || taps * (size_t)l_ > kMaxTable) {
        error = "a stream of " + std::to_string(inRate) + " Hz cannot be converted to " + std::to_string(outRate) + " Hz (the ratio " + std::to_string(outRate / g) + ":" +
                std::to_string(inRate / g) + " is too fine)";
        passthrough_ = true;
        return false;
    }
    // the prototype: a sinc at the cutoff (in cycles per sample of the rate that is L times the input rate) with a Kaiser window, one set of taps per phase
    double fc = kCutoff / wide;
    double halfLen = kZeroCrossings / (2.0 * fc);  // the window covers this many samples on each side
    double i0Beta = besselI0(kBeta);
    coef_.assign(taps * (size_t)l_, 0.0f);
    for (int p = 0; p < l_; p++) {
        double sum = 0.0;
        std::vector<double> c(taps, 0.0);
        for (int t = 0; t < (int)taps; t++) {
            int m = t - half_;
            double d = p + (double)m * l_;
            if (std::fabs(d) > halfLen) continue;
            double x = d / halfLen;
            double window = besselI0(kBeta * std::sqrt(std::max(0.0, 1.0 - x * x))) / i0Beta;
            double sinc = d == 0.0 ? 2.0 * fc : std::sin(2.0 * kPi * fc * d) / (kPi * d);
            c[(size_t)t] = sinc * window;
            sum += c[(size_t)t];
        }
        for (int t = 0; t < (int)taps; t++) coef_[(size_t)p * taps + (size_t)t] = (float)(sum != 0.0 ? c[(size_t)t] / sum : 0.0);  // unity gain for a constant
    }
    return true;
}

void Resampler::process(const int16_t* in, size_t frames, std::vector<int16_t>& out) {
    if (passthrough_) {
        out.insert(out.end(), in, in + frames * 2);
        return;
    }
    for (size_t i = 0; i < frames * 2; i++) buf_.push_back((float)in[i]);
    total_ += (int64_t)frames;
    produce(out, false);
}

void Resampler::finish(std::vector<int16_t>& out) {
    if (passthrough_) return;
    for (int i = 0; i < half_ * 2; i++) buf_.push_back(0.0f);  // the look-ahead of the filter reads zeros after the end
    produce(out, true);
}

void Resampler::produce(std::vector<int16_t>& out, bool flush) {
    const size_t taps = (size_t)(2 * half_ + 1);
    int64_t available = base_ + (int64_t)(buf_.size() / 2);  // the index after the last frame in buf_
    for (;;) {
        int64_t u = produced_ * m_;
        int64_t i = u / l_;
        int p = (int)(u - i * l_);
        if (flush ? i >= total_ : i + half_ >= available) break;
        const float* c = &coef_[(size_t)p * taps];
        float left = 0.0f, right = 0.0f;
        for (size_t t = 0; t < taps; t++) {
            int64_t j = i - ((int64_t)t - half_);
            if (j < 0) continue;
            size_t at = (size_t)(j - base_) * 2;
            left += c[t] * buf_[at];
            right += c[t] * buf_[at + 1];
        }
        out.push_back(toInt16(left));
        out.push_back(toInt16(right));
        produced_++;
    }
    // what is left of the input that a later output needs: from (the next input index - half)
    int64_t keepFrom = (produced_ * m_) / l_ - half_;
    if (keepFrom > base_) {
        int64_t drop = std::min<int64_t>(keepFrom - base_, (int64_t)(buf_.size() / 2));
        buf_.erase(buf_.begin(), buf_.begin() + drop * 2);
        base_ += drop;
    }
}

}  // namespace mr
