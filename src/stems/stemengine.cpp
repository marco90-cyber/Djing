#include "stemengine.h"

#include <onnxruntime_cxx_api.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <thread>

#include "stemfft.h"

namespace {

using Complex = StereoFft::Complex;
constexpr double kPi = 3.14159265358979323846;
constexpr int kNfft = 4096;
constexpr int kHop = 1024;

Ort::Env& ortEnv() {
    static Ort::Env env(ORT_LOGGING_LEVEL_ERROR, "djing-stems");
    return env;
}

std::unique_ptr<Ort::Session> openModel(const StemOptions& options, const std::string& file) {
    Ort::SessionOptions session;
    session.SetIntraOpNumThreads(options.threads);
    session.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
    if (options.gpu) {
#ifdef _WIN32
        // regole di DirectML: niente schemi di memoria, un'operazione alla volta
        session.DisableMemPattern();
        session.SetExecutionMode(ExecutionMode::ORT_SEQUENTIAL);
        try {
            session.AppendExecutionProvider("DML",
                    {{"performance_preference", "high_performance"}, {"device_filter", "gpu"}});
        } catch (const Ort::Exception&) {
            session.AppendExecutionProvider("DML", {{"device_id", "0"}});
        }
#else
        throw std::runtime_error("GPU disponibile solo su Windows");
#endif
    }
    const auto path = std::filesystem::u8path(options.modelDir) / file;
    if (!std::filesystem::exists(path)) {
        throw std::runtime_error("manca il modello " + file);
    }
    return std::make_unique<Ort::Session>(ortEnv(), path.c_str(), session);
}

/// Esegue fn(0..count-1) su più thread.
void parallel(int count, int threads, const std::function<void(int)>& fn) {
    threads = std::clamp(threads, 1, count);
    std::vector<std::thread> workers;
    for (int t = 1; t < threads; ++t) {
        workers.emplace_back([=, &fn] {
            for (int i = t; i < count; i += threads) {
                fn(i);
            }
        });
    }
    for (int i = 0; i < count; i += threads) {
        fn(i);
    }
    for (auto& worker : workers) {
        worker.join();
    }
}

std::vector<float> hann() {
    std::vector<float> window(kNfft);
    for (int i = 0; i < kNfft; ++i) {
        window[i] = static_cast<float>(0.5 * (1.0 - std::cos(2.0 * kPi * i / kNfft)));
    }
    return window;
}

double secondsSince(std::chrono::steady_clock::time_point start) {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

// ------------------------------------------------------------------ Spleeter

double runSpleeter(const StemOptions& options,
        const std::vector<float>& stereo,
        const StemSink& sink,
        const StemProgress& progress,
        int maxBlocks) {
    constexpr int T = 512;  // frame per blocco, fissati dal modello
    constexpr int F = 1024; // bin visti dalla rete, il resto usa la media
    constexpr int kBins = kNfft / 2 + 1;
    constexpr int kPad = kNfft - kHop;
    constexpr double kEps = 1e-10;
    static const char* const kFiles[StemCount] = {"spleeter4_drums.onnx",
            "spleeter4_bass.onnx",
            "spleeter4_other.onnx",
            "spleeter4_vocals.onnx"};

    const int64_t n = static_cast<int64_t>(stereo.size() / 2);
    const int64_t frames = (kPad + n + kHop - 1) / kHop;
    const int64_t blocks = (frames + T - 1) / T;

    std::vector<std::unique_ptr<Ort::Session>> sessions;
    for (const char* file : kFiles) {
        sessions.push_back(openModel(options, file));
    }
    const auto memory = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
    const std::array<int64_t, 4> shape{2, 1, T, F};
    const char* const inputName = "x";
    const char* const outputName = "y";

    const StereoFft fft(kNfft);
    const std::vector<float> window = hann();
    const size_t capacity = static_cast<size_t>(T) * kHop + kNfft;
    std::array<std::vector<float>, StemCount> sum;
    for (auto& s : sum) {
        s.assign(capacity * 2, 0.0f);
    }
    std::vector<float> weight(capacity, 0.0f);
    std::vector<Complex> spectrum(static_cast<size_t>(2) * T * kBins);
    std::vector<float> magnitude(static_cast<size_t>(2) * T * F);
    std::array<std::vector<float>, StemCount> estimate;
    for (auto& e : estimate) {
        e.resize(magnitude.size());
    }
    std::vector<float> block;
    int64_t base = 0;
    int64_t emitted = 0;
    double lastSeconds = 0;

    for (int64_t k = 0; k < blocks; ++k) {
        const auto started = std::chrono::steady_clock::now();
        const int64_t a = k * T;
        const int64_t b = std::min(frames, a + T);
        const int count = static_cast<int>(b - a);
        std::fill(magnitude.begin(), magnitude.end(), 0.0f);

        parallel(count, options.threads, [&](int t) {
            std::vector<Complex> z(kNfft);
            const int64_t start = (a + t) * kHop - kPad;
            for (int i = 0; i < kNfft; ++i) {
                const int64_t j = start + i;
                z[i] = j >= 0 && j < n
                        ? Complex(stereo[2 * j] * window[i], stereo[2 * j + 1] * window[i])
                        : Complex();
            }
            fft.transform(z.data(), false);
            Complex* pLeft = &spectrum[static_cast<size_t>(t) * kBins];
            Complex* pRight = &spectrum[static_cast<size_t>(T + t) * kBins];
            for (int f = 0; f < kBins; ++f) {
                fft.split(z.data(), f, pLeft + f, pRight + f);
            }
            for (int f = 0; f < F; ++f) {
                magnitude[static_cast<size_t>(t) * F + f] = std::abs(pLeft[f]);
                magnitude[static_cast<size_t>(T + t) * F + f] = std::abs(pRight[f]);
            }
        });

        const auto run = [&](int s, std::vector<float>& from) {
            Ort::Value input = Ort::Value::CreateTensor<float>(memory,
                    from.data(),
                    from.size(),
                    shape.data(),
                    shape.size());
            Ort::Value output = Ort::Value::CreateTensor<float>(memory,
                    estimate[s].data(),
                    estimate[s].size(),
                    shape.data(),
                    shape.size());
            sessions[s]->Run(Ort::RunOptions{nullptr}, &inputName, &input, 1, &outputName, &output, 1);
            return std::all_of(estimate[s].begin(), estimate[s].end(), [](float v) {
                return isValid(v);
            });
        };
        for (int s = 0; s < StemCount; ++s) {
            if (run(s, magnitude)) {
                continue;
            }
            // il modello lavora a 16 bit e certi passaggi escono dalla scala: più piano ci stanno
            constexpr float kQuieter = 0.25f;
            std::vector<float> quiet(magnitude);
            for (float& v : quiet) {
                v *= kQuieter;
            }
            run(s, quiet);
            for (float& v : estimate[s]) {
                v = isValid(v) ? v / kQuieter : 0.0f;
            }
        }

        // maschere "soft": la somma dei quattro stem ridà il brano
        parallel(StemCount, options.threads, [&](int s) {
            std::vector<Complex> z(kNfft);
            std::array<std::vector<float>, 2> mask{
                    std::vector<float>(kBins), std::vector<float>(kBins)};
            for (int t = 0; t < count; ++t) {
                for (int c = 0; c < 2; ++c) {
                    const size_t offset = (static_cast<size_t>(c) * T + t) * F;
                    double mean = 0;
                    for (int f = 0; f < F; ++f) {
                        double total = kEps;
                        for (const auto& e : estimate) {
                            total += static_cast<double>(e[offset + f]) * e[offset + f];
                        }
                        const double own = estimate[s][offset + f];
                        const double m = (own * own + kEps / static_cast<int>(StemCount)) / total;
                        mask[c][f] = static_cast<float>(m);
                        mean += m;
                    }
                    std::fill(mask[c].begin() + F, mask[c].end(), static_cast<float>(mean / F));
                }
                const Complex* pLeft = &spectrum[static_cast<size_t>(t) * kBins];
                const Complex* pRight = &spectrum[static_cast<size_t>(T + t) * kBins];
                z[0] = Complex(pLeft[0].real() * mask[0][0], pRight[0].real() * mask[1][0]);
                z[kNfft / 2] = Complex(pLeft[kNfft / 2].real() * mask[0][kNfft / 2],
                        pRight[kNfft / 2].real() * mask[1][kNfft / 2]);
                for (int f = 1; f < kNfft / 2; ++f) {
                    fft.join(z.data(), f, pLeft[f] * mask[0][f], pRight[f] * mask[1][f]);
                }
                fft.transform(z.data(), true);
                float* pOut = &sum[s][static_cast<size_t>((a + t) * kHop - base) * 2];
                for (int i = 0; i < kNfft; ++i) {
                    const float w = window[i] / kNfft;
                    pOut[2 * i] += z[i].real() * w;
                    pOut[2 * i + 1] += z[i].imag() * w;
                }
            }
        });
        for (int t = 0; t < count; ++t) {
            float* pWeight = &weight[static_cast<size_t>((a + t) * kHop - base)];
            for (int i = 0; i < kNfft; ++i) {
                pWeight[i] += window[i] * window[i];
            }
        }

        // campioni ormai definitivi
        const int64_t end = b < frames ? std::min(n, b * kHop - kPad) : n;
        if (end > emitted) {
            const size_t ready = static_cast<size_t>(end - emitted);
            block.resize(ready * 2 * StemCount);
            for (size_t i = 0; i < ready; ++i) {
                const size_t index = static_cast<size_t>(emitted + kPad - base) + i;
                const float w = weight[index];
                const float gain = w > 1e-8f ? 1.0f / w : 0.0f;
                for (int s = 0; s < StemCount; ++s) {
                    block[i * 8 + 2 * s] = sum[s][2 * index] * gain;
                    block[i * 8 + 2 * s + 1] = sum[s][2 * index + 1] * gain;
                }
            }
            sink(block.data(), ready);
            emitted = end;
        }
        if (b < frames) {
            const size_t shift = static_cast<size_t>(b * kHop - base);
            for (auto& s : sum) {
                std::copy(s.begin() + shift * 2, s.end(), s.begin());
                std::fill(s.end() - shift * 2, s.end(), 0.0f);
            }
            std::copy(weight.begin() + shift, weight.end(), weight.begin());
            std::fill(weight.end() - shift, weight.end(), 0.0f);
            base += static_cast<int64_t>(shift);
        }
        lastSeconds = secondsSince(started);
        progress(static_cast<double>(k + 1) / blocks);
        if (maxBlocks > 0 && k + 1 >= maxBlocks) {
            break;
        }
    }
    return lastSeconds;
}

// ----------------------------------------------------------------- HT-Demucs

double runDemucs(const StemOptions& options,
        const std::vector<float>& stereo,
        const StemSink& sink,
        const StemProgress& progress,
        int maxBlocks) {
    constexpr int kSegment = 343980; // 7,8 secondi, fissati dal modello
    constexpr int kFreq = kNfft / 2;
    constexpr int kFrames = (kSegment + kHop - 1) / kHop;
    constexpr int kPad = kHop / 2 * 3;
    constexpr int kRightPad = kPad + kFrames * kHop - kSegment;
    constexpr int kTotalFrames = 1 + (kSegment + kPad + kRightPad) / kHop;
    constexpr int kOutSamples = kNfft + kHop * (kTotalFrames - 1);
    constexpr int kOffset = kNfft / 2 + kPad;
    constexpr int kStride = kSegment / 4 * 3; // 25% di sovrapposizione
    static_assert(kFrames == 336);

    const int64_t total = static_cast<int64_t>(stereo.size() / 2);
    auto pSession = openModel(options, "htdemucs.onnx");
    const auto memory = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
    const std::array<int64_t, 3> mixShape{1, 2, kSegment};
    const std::array<int64_t, 4> magShape{1, 4, kFreq, kFrames};
    const std::array<const char*, 2> inputNames{"mix", "mag"};
    const std::array<const char*, 2> outputNames{"spec", "wav"};

    // demucs normalizza con media e deviazione del mono di tutto il brano
    double mean = 0;
    for (int64_t i = 0; i < total; ++i) {
        mean += (stereo[2 * i] + stereo[2 * i + 1]) * 0.5;
    }
    mean /= static_cast<double>(total);
    double variance = 0;
    for (int64_t i = 0; i < total; ++i) {
        const double d = (stereo[2 * i] + stereo[2 * i + 1]) * 0.5 - mean;
        variance += d * d;
    }
    const double gain = std::sqrt(variance / static_cast<double>(total)) + 1e-8;

    const StereoFft fft(kNfft);
    const std::vector<float> window = hann();
    std::vector<float> envelope(kOutSamples, 0.0f);
    for (int t = 0; t < kTotalFrames; ++t) {
        for (int i = 0; i < kNfft; ++i) {
            envelope[t * kHop + i] += window[i] * window[i];
        }
    }
    std::vector<float> fade(kSegment);
    const int half = kSegment / 2;
    for (int i = 0; i < kSegment; ++i) {
        fade[i] = static_cast<float>(i < half ? i + 1 : kSegment - i) / static_cast<float>(half);
    }
    const auto reflect = [](int i, int size) {
        const int period = 2 * (size - 1);
        int j = ((i % period) + period) % period;
        return j >= size ? period - j : j;
    };

    std::vector<float> mix(static_cast<size_t>(2) * kSegment);
    std::vector<float> mag(static_cast<size_t>(4) * kFreq * kFrames);
    const size_t capacity = static_cast<size_t>(kSegment) + kStride;
    std::array<std::vector<float>, StemCount> sum;
    for (auto& s : sum) {
        s.assign(capacity * 2, 0.0f);
    }
    std::vector<float> weight(capacity, 0.0f);
    std::vector<float> block;
    int64_t base = 0;
    const int64_t blocks = (total + kStride - 1) / kStride;
    double lastSeconds = 0;

    for (int64_t k = 0; k < blocks; ++k) {
        const auto started = std::chrono::steady_clock::now();
        const int64_t offset = k * kStride;
        const int length = static_cast<int>(std::min<int64_t>(total - offset, kSegment));
        const int trim = (kSegment - length) / 2;
        const int64_t start = offset - trim;
        std::fill(mix.begin(), mix.end(), 0.0f);
        for (int i = 0; i < kSegment; ++i) {
            const int64_t j = start + i;
            if (j >= 0 && j < total) {
                mix[i] = static_cast<float>((stereo[2 * j] - mean) / gain);
                mix[kSegment + i] = static_cast<float>((stereo[2 * j + 1] - mean) / gain);
            }
        }

        const float scale = 1.0f / std::sqrt(static_cast<float>(kNfft));
        constexpr int kInner = kSegment + kPad + kRightPad;
        parallel(kFrames, options.threads, [&](int t) {
            std::vector<Complex> z(kNfft);
            for (int i = 0; i < kNfft; ++i) {
                // doppio riempimento a specchio, come in HTDemucs._spec
                const int inner = reflect((2 + t) * kHop + i - kNfft / 2, kInner);
                const int j = reflect(inner - kPad, kSegment);
                z[i] = Complex(mix[j] * window[i], mix[kSegment + j] * window[i]);
            }
            fft.transform(z.data(), false);
            for (int f = 0; f < kFreq; ++f) {
                Complex left;
                Complex right;
                fft.split(z.data(), f, &left, &right);
                const float values[4] = {left.real(), left.imag(), right.real(), right.imag()};
                for (int p = 0; p < 4; ++p) {
                    mag[(static_cast<size_t>(p) * kFreq + f) * kFrames + t] = values[p] * scale;
                }
            }
        });

        std::array<Ort::Value, 2> inputs{
                Ort::Value::CreateTensor<float>(memory, mix.data(), mix.size(), mixShape.data(), mixShape.size()),
                Ort::Value::CreateTensor<float>(memory, mag.data(), mag.size(), magShape.data(), magShape.size())};
        auto outputs = pSession->Run(Ort::RunOptions{nullptr},
                inputNames.data(),
                inputs.data(),
                inputs.size(),
                outputNames.data(),
                outputNames.size());
        const float* pSpec = outputs[0].GetTensorData<float>();
        const float* pWave = outputs[1].GetTensorData<float>();

        parallel(StemCount, options.threads, [&](int s) { // stesso ordine del modello
            std::vector<Complex> z(kNfft);
            std::vector<Complex> wave(kOutSamples);
            const float* pOwn = pSpec + static_cast<size_t>(s) * 4 * kFreq * kFrames;
            const float inverseScale = std::sqrt(static_cast<float>(kNfft)) / kNfft;
            for (int t = 0; t < kFrames; ++t) {
                const auto bin = [&](int plane, int f) {
                    return pOwn[(static_cast<size_t>(plane) * kFreq + f) * kFrames + t];
                };
                z[0] = Complex(bin(0, 0), bin(2, 0));
                z[kNfft / 2] = Complex();
                for (int f = 1; f < kFreq; ++f) {
                    fft.join(z.data(), f, Complex(bin(0, f), bin(1, f)), Complex(bin(2, f), bin(3, f)));
                }
                fft.transform(z.data(), true);
                Complex* pOut = &wave[static_cast<size_t>(t + 2) * kHop];
                for (int i = 0; i < kNfft; ++i) {
                    pOut[i] += z[i] * (window[i] * inverseScale);
                }
            }
            const float* pDirect = pWave + static_cast<size_t>(s) * 2 * kSegment;
            float* pSum = &sum[s][static_cast<size_t>(offset - base) * 2];
            for (int i = 0; i < length; ++i) {
                const int j = trim + i;
                const Complex v = wave[kOffset + j] / envelope[kOffset + j];
                pSum[2 * i] += (v.real() + pDirect[j]) * fade[i];
                pSum[2 * i + 1] += (v.imag() + pDirect[kSegment + j]) * fade[i];
            }
        });
        for (int i = 0; i < length; ++i) {
            weight[static_cast<size_t>(offset - base) + i] += fade[i];
        }

        const int64_t upTo = std::min(total, offset + kStride);
        const size_t ready = static_cast<size_t>(upTo - base);
        block.resize(ready * 2 * StemCount);
        for (size_t i = 0; i < ready; ++i) {
            for (int s = 0; s < StemCount; ++s) {
                for (int c = 0; c < 2; ++c) {
                    block[i * 8 + 2 * s + c] = static_cast<float>(
                            sum[s][2 * i + c] / weight[i] * gain + mean);
                }
            }
        }
        sink(block.data(), ready);
        for (auto& s : sum) {
            std::copy(s.begin() + ready * 2, s.end(), s.begin());
            std::fill(s.end() - ready * 2, s.end(), 0.0f);
        }
        std::copy(weight.begin() + ready, weight.end(), weight.begin());
        std::fill(weight.end() - ready, weight.end(), 0.0f);
        base = upTo;
        lastSeconds = secondsSince(started);
        progress(static_cast<double>(k + 1) / blocks);
        if (maxBlocks > 0 && k + 1 >= maxBlocks) {
            break;
        }
    }
    return lastSeconds;
}

} // namespace

double separateStems(const StemOptions& options,
        const std::vector<float>& stereo,
        const StemSink& sink,
        const StemProgress& progress,
        int maxBlocks) {
    if (stereo.size() < 2) {
        throw std::runtime_error("brano vuoto");
    }
    if (options.model == "spleeter4") {
        return runSpleeter(options, stereo, sink, progress, maxBlocks);
    }
    if (options.model == "htdemucs") {
        return runDemucs(options, stereo, sink, progress, maxBlocks);
    }
    throw std::runtime_error("modello sconosciuto: " + options.model);
}
