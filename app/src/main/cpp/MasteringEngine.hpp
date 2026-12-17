#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <readerwriterqueue.h>

enum class ParamId : std::uint32_t {
    EqSubDb = 0,
    EqLowMidDb = 1,
    EqHighMidDb = 2,
    EqAirDb = 3,
    Drive = 4,
    CeilingDb = 5,
    ResetMeters = 6
};

struct TelemetryFrame {
    float peakL = 0.0F;
    float peakR = 0.0F;
    float phaseCorrelation = 0.0F;
    float bandSubDb = -120.0F;
    float bandLowMidDb = -120.0F;
    float bandHighMidDb = -120.0F;
    float bandAirDb = -120.0F;
    float integratedLufs = -120.0F;
};

struct Parameter {
    ParamId id;
    double value;
};

class SmoothedValue64 {
public:
    void prepare(double sampleRate, double milliseconds, double initial) noexcept {
        const double denominator = std::max(1.0, milliseconds * 0.001 * sampleRate);
        coefficient_ = 1.0 - std::exp(-1.0 / denominator);
        current_ = target_ = initial;
    }
    void setTarget(double value) noexcept {
        if (std::abs(value - current_) > 1.0e-6) target_ = value;
    }
    double next() noexcept {
        current_ += coefficient_ * (target_ - current_);
        return current_;
    }
    double current() const noexcept { return current_; }
private:
    double coefficient_ = 1.0;
    double current_ = 0.0;
    double target_ = 0.0;
};

class Biquad64 {
public:
    void set(double b0, double b1, double b2, double a0, double a1, double a2) noexcept {
        const double inverseA0 = 1.0 / a0;
        b0_ = b0 * inverseA0;
        b1_ = b1 * inverseA0;
        b2_ = b2 * inverseA0;
        a1_ = a1 * inverseA0;
        a2_ = a2 * inverseA0;
    }
    double process(double input) noexcept {
        const double output = b0_ * input + z1_;
        z1_ = b1_ * input - a1_ * output + z2_;
        z2_ = b2_ * input - a2_ * output;
        return output;
    }
    void reset() noexcept { z1_ = z2_ = 0.0; }
private:
    double b0_ = 1.0, b1_ = 0.0, b2_ = 0.0, a1_ = 0.0, a2_ = 0.0;
    double z1_ = 0.0, z2_ = 0.0;
};

class FourBandEq64 {
public:
    void prepare(double sampleRate) noexcept {
        sampleRate_ = sampleRate;
        const double frequencies[] = {80.0, 300.0, 2000.0, 8000.0};
        const double qualities[] = {0.707, 0.8, 0.8, 0.707};
        for (std::size_t band = 0; band < 4; ++band) {
            const double w0 = 2.0 * 3.14159265358979323846 * frequencies[band] / sampleRate_;
            cosW0_[band] = std::cos(w0);
            sinW0_[band] = std::sin(w0);
            alpha_[band] = sinW0_[band] / (2.0 * qualities[band]);
        }
        for (auto& gain : gains_) gain.prepare(sampleRate, 25.0, 0.0);
        updateCoefficients();
    }
    void setGain(std::size_t band, double db) noexcept {
        if (band < gains_.size()) gains_[band].setTarget(std::clamp(db, -6.0, 6.0));
    }
    double process(double input, std::size_t channel) noexcept {
        double signal = input;
        for (std::size_t band = 0; band < gains_.size(); ++band) {
            const double db = gains_[band].next();
            if (std::abs(db - applied_[band]) > 1.0e-4) {
                applied_[band] = db;
                updateBand(band, db);
            }
            signal = filters_[band][channel].process(signal);
        }
        return signal;
    }
    void reset() noexcept {
        for (auto& pair : filters_) for (auto& filter : pair) filter.reset();
    }
private:
    void setFilter(Biquad64& filter, std::size_t band, int type, double db) noexcept {
        const double cosW0 = cosW0_[band], alpha = alpha_[band];
        const double A = std::pow(10.0, db / 40.0);
        double b0, b1, b2, a0, a1, a2;
        if (type == 0) {
            const double beta = 2.0 * std::sqrt(A) * alpha;
            b0 = A * ((A + 1) - (A - 1) * cosW0 + beta);
            b1 = 2 * A * ((A - 1) - (A + 1) * cosW0);
            b2 = A * ((A + 1) - (A - 1) * cosW0 - beta);
            a0 = (A + 1) + (A - 1) * cosW0 + beta;
            a1 = -2 * ((A - 1) + (A + 1) * cosW0);
            a2 = (A + 1) + (A - 1) * cosW0 - beta;
        } else if (type == 2) {
            const double beta = 2 * std::sqrt(A) * alpha;
            b0 = A * ((A + 1) + (A - 1) * cosW0 + beta);
            b1 = -2 * A * ((A - 1) + (A + 1) * cosW0);
            b2 = A * ((A + 1) + (A - 1) * cosW0 - beta);
            a0 = (A + 1) - (A - 1) * cosW0 + beta;
            a1 = 2 * ((A - 1) - (A + 1) * cosW0);
            a2 = (A + 1) - (A - 1) * cosW0 - beta;
        } else {
            b0 = 1 + alpha * A; b1 = -2 * cosW0; b2 = 1 - alpha * A;
            a0 = 1 + alpha / A; a1 = -2 * cosW0; a2 = 1 - alpha / A;
        }
        filter.set(b0, b1, b2, a0, a1, a2);
    }
    void updateBand(std::size_t band, double db) noexcept {
        const int type = (band == 0 || band == 3) ? (band == 0 ? 0 : 2) : 1;
        for (auto& filter : filters_[band]) setFilter(filter, band, type, db);
    }
    void updateCoefficients() noexcept {
        for (std::size_t i = 0; i < gains_.size(); ++i) updateBand(i, applied_[i]);
    }
    double sampleRate_ = 48000.0;
    std::array<double, 4> cosW0_{}, sinW0_{}, alpha_{};
    std::array<SmoothedValue64, 4> gains_{};
    std::array<double, 4> applied_{};
    std::array<std::array<Biquad64, 2>, 4> filters_{};
};

class OversampledSaturator {
public:
    void prepare(double sampleRate) noexcept { drive_.prepare(sampleRate, 20.0, 1.0); }
    void setDrive(double value) noexcept { drive_.setTarget(std::max(1.0, value)); }
    double process(double input) noexcept {
        const double drive = drive_.next();
        return std::tanh(input * drive) / std::tanh(drive);
    }
private:
    SmoothedValue64 drive_;
};

class TruePeakLimiter64 {
public:
    void prepare(double sampleRate) noexcept {
        sampleRate_ = sampleRate;
        lookahead_ = std::clamp(static_cast<std::size_t>(sampleRate * 0.0015),
                                std::size_t{1}, std::size_t{511});
        releaseCoefficient_ = std::exp(-1.0 / (0.060 * sampleRate));
        ceiling_.prepare(sampleRate, 5.0, 0.0);
        reset();
    }
    void setCeiling(double db) noexcept { ceiling_.setTarget(std::clamp(db, -12.0, 0.0)); }
    std::size_t getLatencySamples() const noexcept { return lookahead_; }
    void process(double& left, double& right) noexcept {
        delayL_[write_] = left;
        delayR_[write_] = right;
        const double truePeak = std::max(interpolatedPeak(delayL_), interpolatedPeak(delayR_));
        peakHistory_[write_] = truePeak;
        const std::size_t peakStart = (write_ + delayL_.size() - lookahead_) % delayL_.size();
        double lookaheadPeak = 0.0;
        for (std::size_t i = 0; i <= lookahead_; ++i)
            lookaheadPeak = std::max(lookaheadPeak, peakHistory_[(peakStart + i) % peakHistory_.size()]);
        const double ceiling = std::pow(10.0, ceiling_.next() / 20.0);
        const double wanted = lookaheadPeak > ceiling ? ceiling / lookaheadPeak : 1.0;
        if (wanted < gain_) gain_ = wanted;
        else gain_ = wanted + releaseCoefficient_ * (gain_ - wanted);
        const std::size_t read = (write_ + delayL_.size() - lookahead_) % delayL_.size();
        left = delayL_[read] * gain_;
        right = delayR_[read] * gain_;
        write_ = (write_ + 1) % delayL_.size();
    }
    void reset() noexcept {
        delayL_.fill(0.0); delayR_.fill(0.0);
        peakHistory_.fill(0.0);
        historyL_.fill(0.0); historyR_.fill(0.0);
        write_ = historyIndex_ = 0; gain_ = 1.0;
    }
private:
    double interpolatedPeak(const std::array<double, 512>& delay) noexcept {
        const double sample = delay[write_];
        auto& history = (&delay == &delayL_) ? historyL_ : historyR_;
        history[historyIndex_] = sample;
        const double p0 = history[(historyIndex_ + 1) % 4];
        const double p1 = history[(historyIndex_ + 2) % 4];
        const double p2 = history[(historyIndex_ + 3) % 4];
        const double p3 = history[historyIndex_];
        double peak = std::max(std::abs(p1), std::abs(p2));
        for (double t : {0.25, 0.50, 0.75}) {
            const double t2 = t * t, t3 = t2 * t;
            const double value = 0.5 * ((2 * p1) + (-p0 + p2) * t
                + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t2
                + (-p0 + 3 * p1 - 3 * p2 + p3) * t3);
            peak = std::max(peak, std::abs(value));
        }
        if (&delay == &delayR_) historyIndex_ = (historyIndex_ + 1) % 4;
        return peak;
    }
    double sampleRate_ = 48000.0;
    std::size_t lookahead_ = 72, write_ = 0, historyIndex_ = 0;
    std::array<double, 512> delayL_{}, delayR_{}, historyL_{}, historyR_{};
    std::array<double, 512> peakHistory_{};
    double gain_ = 1.0, releaseCoefficient_ = 0.999;
    SmoothedValue64 ceiling_;
};

class BandAnalyzer64 {
public:
    void prepare(double sampleRate) noexcept {
        const double frequencies[] = {120.0, 500.0, 4000.0};
        for (std::size_t i = 0; i < 3; ++i)
            coefficients_[i] = 1.0 - std::exp(-2.0 * 3.14159265358979323846 * frequencies[i] / sampleRate);
    }
    void process(double input) noexcept {
        double remainder = input;
        for (std::size_t i = 0; i < 3; ++i) {
            low_[i] += coefficients_[i] * (remainder - low_[i]);
            bands_[i] = low_[i] - (i == 0 ? 0.0 : low_[i - 1]);
            remainder -= bands_[i];
        }
        bands_[3] = remainder;
        for (std::size_t i = 0; i < 4; ++i) energy_[i] += bands_[i] * bands_[i];
        ++count_;
    }
    void reset() noexcept { low_.fill(0.0); bands_.fill(0.0); energy_.fill(0.0); count_ = 0; }
    float bandDb(std::size_t index) const noexcept {
        return count_ == 0 ? -120.0F : static_cast<float>(10.0 * std::log10(std::max(energy_[index] / count_, 1.0e-12)));
    }
private:
    std::array<double, 3> coefficients_{}, low_{};
    std::array<double, 4> bands_{}, energy_{};
    std::uint64_t count_ = 0;
};

class LufsMeter64 {
public:
    void prepare(double sampleRate) noexcept {
        highPassCoefficient_ = std::exp(-2.0 * 3.14159265358979323846 * 60.0 / sampleRate);
        shelfCoefficient_ = 1.0 - std::exp(-2.0 * 3.14159265358979323846 * 1500.0 / sampleRate);
    }
    void process(double input) noexcept {
        highPass_ = input - previousInput_ + highPassCoefficient_ * highPass_;
        previousInput_ = input;
        shelf_ += shelfCoefficient_ * (highPass_ - shelf_);
        const double weighted = highPass_ + 0.5 * shelf_;
        energy_ += weighted * weighted;
        ++count_;
    }
    void reset() noexcept { highPass_ = previousInput_ = shelf_ = energy_ = 0.0; count_ = 0; }
    float integrated() const noexcept {
        if (count_ == 0) return -120.0F;
        return static_cast<float>(-0.691 + 10.0 * std::log10(std::max(energy_ / count_, 1.0e-12)));
    }
private:
    double highPassCoefficient_ = 0.99, shelfCoefficient_ = 0.1;
    double highPass_ = 0.0, previousInput_ = 0.0, shelf_ = 0.0, energy_ = 0.0;
    std::uint64_t count_ = 0;
};

class MasteringEngine {
public:
    MasteringEngine() : parameters_(256), telemetry_(64) {}
    void prepare(double sampleRate) noexcept {
        sampleRate_ = sampleRate;
        eqL_.prepare(sampleRate); eqR_.prepare(sampleRate);
        saturator_.prepare(sampleRate); limiter_.prepare(sampleRate);
        analyzer_.prepare(sampleRate); lufs_.prepare(sampleRate);
    }
    bool pushParameter(ParamId id, double value) noexcept { return parameters_.try_enqueue(Parameter{id, value}); }
    bool popTelemetry(TelemetryFrame& frame) noexcept { return telemetry_.try_dequeue(frame); }
    void processBlock(float* interleaved, std::size_t frames) noexcept {
        Parameter parameter{};
        while (parameters_.try_dequeue(parameter)) apply(parameter);
        double peakL = 0.0, peakR = 0.0, cross = 0.0, powerL = 0.0, powerR = 0.0;
        for (std::size_t i = 0; i < frames; ++i) {
            double l = eqL_.process(static_cast<double>(interleaved[i * 2]), 0);
            double r = eqR_.process(static_cast<double>(interleaved[i * 2 + 1]), 1);
            l = saturator_.process(l); r = saturator_.process(r);
            analyzer_.process((l + r) * 0.5);
            lufs_.process((l + r) * 0.5);
            limiter_.process(l, r);
            interleaved[i * 2] = static_cast<float>(l);
            interleaved[i * 2 + 1] = static_cast<float>(r);
            peakL = std::max(peakL, std::abs(l)); peakR = std::max(peakR, std::abs(r));
            cross += l * r; powerL += l * l; powerR += r * r;
        }
        if (frames > 0) {
            TelemetryFrame frame;
            frame.peakL = static_cast<float>(peakL); frame.peakR = static_cast<float>(peakR);
            frame.phaseCorrelation = static_cast<float>(cross / std::sqrt(std::max(powerL * powerR, 1.0e-20)));
            frame.bandSubDb = analyzer_.bandDb(0); frame.bandLowMidDb = analyzer_.bandDb(1);
            frame.bandHighMidDb = analyzer_.bandDb(2); frame.bandAirDb = analyzer_.bandDb(3);
            frame.integratedLufs = lufs_.integrated();
            telemetry_.try_enqueue(frame);
        }
    }
    void resetMeters() noexcept { analyzer_.reset(); lufs_.reset(); }
private:
    void apply(const Parameter& parameter) noexcept {
        switch (parameter.id) {
            case ParamId::EqSubDb: eqL_.setGain(0, parameter.value); eqR_.setGain(0, parameter.value); break;
            case ParamId::EqLowMidDb: eqL_.setGain(1, parameter.value); eqR_.setGain(1, parameter.value); break;
            case ParamId::EqHighMidDb: eqL_.setGain(2, parameter.value); eqR_.setGain(2, parameter.value); break;
            case ParamId::EqAirDb: eqL_.setGain(3, parameter.value); eqR_.setGain(3, parameter.value); break;
            case ParamId::Drive: saturator_.setDrive(parameter.value); break;
            case ParamId::CeilingDb: limiter_.setCeiling(parameter.value); break;
            case ParamId::ResetMeters: resetMeters(); break;
        }
    }
    double sampleRate_ = 48000.0;
    moodycamel::ReaderWriterQueue<Parameter> parameters_;
    moodycamel::ReaderWriterQueue<TelemetryFrame> telemetry_;
    FourBandEq64 eqL_, eqR_;
    OversampledSaturator saturator_;
    TruePeakLimiter64 limiter_;
    BandAnalyzer64 analyzer_;
    LufsMeter64 lufs_;
};
