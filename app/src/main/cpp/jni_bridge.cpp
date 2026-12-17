#include <jni.h>
#include <oboe/Oboe.h>
#include <atomic>
#include <memory>
#include <mutex>
#include <vector>
#include "MasteringEngine.hpp"

namespace {
MasteringEngine engine;
std::mutex streamMutex;
std::shared_ptr<oboe::AudioStream> outputStream;
std::atomic<double> tonePhase{0.0};

class OutputCallback final : public oboe::AudioStreamDataCallback {
public:
    oboe::DataCallbackResult onAudioReady(oboe::AudioStream*, void* audioData, int32_t numFrames) override {
        auto* output = static_cast<float*>(audioData);
        const double increment = 2.0 * 3.14159265358979323846 * 220.0 / sampleRate_;
        double phase = tonePhase.load(std::memory_order_relaxed);
        for (int32_t i = 0; i < numFrames; ++i) {
            const float sample = static_cast<float>(0.12 * std::sin(phase));
            output[i * 2] = sample;
            output[i * 2 + 1] = sample;
            phase += increment;
            if (phase >= 2.0 * 3.14159265358979323846) phase -= 2.0 * 3.14159265358979323846;
        }
        tonePhase.store(phase, std::memory_order_relaxed);
        engine.processBlock(output, static_cast<std::size_t>(numFrames));
        return oboe::DataCallbackResult::Continue;
    }
    void setSampleRate(double value) { sampleRate_ = value; }
private:
    double sampleRate_ = 48000.0;
};
std::shared_ptr<OutputCallback> callback = std::make_shared<OutputCallback>();
}

extern "C" JNIEXPORT void JNICALL
Java_com_mastering_app_NativeEngine_prepare(JNIEnv*, jobject, jdouble sampleRate) {
    engine.prepare(sampleRate);
    callback->setSampleRate(sampleRate);
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_mastering_app_NativeEngine_startAudio(JNIEnv*, jobject) {
    std::lock_guard<std::mutex> lock(streamMutex);
    if (outputStream && outputStream->getState() == oboe::StreamState::Started) return JNI_TRUE;
    oboe::AudioStreamBuilder builder;
    builder.setDirection(oboe::Direction::Output)
        ->setPerformanceMode(oboe::PerformanceMode::LowLatency)
        ->setSharingMode(oboe::SharingMode::Shared)
        ->setFormat(oboe::AudioFormat::Float)
        ->setChannelCount(2)
        ->setDataCallback(callback);
    if (builder.openStream(outputStream) != oboe::Result:: OK || !outputStream) return JNI_FALSE;
    callback->setSampleRate(outputStream->getSampleRate());
    engine.prepare(outputStream->getSampleRate());
    return outputStream->requestStart() == oboe::Result::OK ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL
Java_com_mastering_app_NativeEngine_stopAudio(JNIEnv*, jobject) {
    std::lock_guard<std::mutex> lock(streamMutex);
    if (outputStream) {
        outputStream->requestStop();
        outputStream->close();
        outputStream.reset();
    }
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_mastering_app_NativeEngine_pushParameter(JNIEnv*, jobject, jint paramId, jdouble value) {
    if (paramId < 0 || paramId > static_cast<jint>(ParamId::ResetMeters)) return JNI_FALSE;
    return engine.pushParameter(static_cast<ParamId>(paramId), value) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jfloatArray JNICALL
Java_com_mastering_app_NativeEngine_popTelemetry(JNIEnv* env, jobject) {
    TelemetryFrame frame;
    if (!engine.popTelemetry(frame)) return nullptr;
    const jfloat values[] = {frame.peakL, frame.peakR, frame.phaseCorrelation, frame.bandSubDb,
        frame.bandLowMidDb, frame.bandHighMidDb, frame.bandAirDb, frame.integratedLufs};
    jfloatArray result = env->NewFloatArray(8);
    if (result != nullptr) env->SetFloatArrayRegion(result, 0, 8, values);
    return result;
}
