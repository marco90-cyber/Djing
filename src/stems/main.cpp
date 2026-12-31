// djing-stems: separa un brano in 4 stem. Djing lo avvia come programma a parte, così
// un problema del driver video non può fermare la musica.
//
//   djing-stems --in brano.f32 --rate 44100 --out stem.flac --models CARTELLA
//               --model spleeter4|htdemucs --device auto|gpu|cpu [--threads N]
//
// Entrata: float a 32 bit, stereo interlacciato. Uscita: FLAC a 8 canali nell'ordine
// batteria, basso, altro, voce. Su stdout, una riga per volta: DEVICE, PROGRESS, BEST, DONE, ERROR.
// Licenza: GPL-2.0-or-later

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dxgi1_6.h>
#define ENABLE_SNDFILE_WINDOWS_PROTOTYPES 1
#else
#include <unistd.h>
#endif
#include <sndfile.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "stemengine.h"

namespace fs = std::filesystem;

namespace {

void say(const std::string& line) {
    std::printf("%s\n", line.c_str());
    std::fflush(stdout);
}

#ifdef _WIN32
std::string toUtf8(const wchar_t* text) {
    const int size = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    std::string out(size > 0 ? size - 1 : 0, '\0');
    if (size > 1) {
        WideCharToMultiByte(CP_UTF8, 0, text, -1, out.data(), size, nullptr, nullptr);
    }
    return out;
}
#endif

/// Nome della scheda video più potente, vuoto se non c'è.
std::string gpuName() {
#ifdef _WIN32
    IDXGIFactory6* pFactory = nullptr;
    if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory6), reinterpret_cast<void**>(&pFactory)))) {
        return {};
    }
    std::string name;
    IDXGIAdapter1* pAdapter = nullptr;
    for (UINT i = 0; name.empty() &&
            pFactory->EnumAdapterByGpuPreference(i,
                    DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,
                    __uuidof(IDXGIAdapter1),
                    reinterpret_cast<void**>(&pAdapter)) != DXGI_ERROR_NOT_FOUND;
            ++i) {
        DXGI_ADAPTER_DESC1 description;
        if (SUCCEEDED(pAdapter->GetDesc1(&description)) &&
                !(description.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) {
            name = toUtf8(description.Description);
        }
        pAdapter->Release();
    }
    pFactory->Release();
    return name;
#else
    return {};
#endif
}

std::vector<float> readInput(const fs::path& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) {
        throw std::runtime_error("non riesco ad aprire il brano");
    }
    const auto bytes = static_cast<size_t>(file.tellg());
    std::vector<float> samples(bytes / sizeof(float) / 2 * 2);
    file.seekg(0);
    file.read(reinterpret_cast<char*>(samples.data()),
            static_cast<std::streamsize>(samples.size() * sizeof(float)));
    return samples;
}

bool sameSound(const std::vector<float>& a, const std::vector<float>& b) {
    const size_t count = std::min(a.size(), b.size());
    double difference = 0;
    double energy = 0;
    for (size_t i = 0; i < count; ++i) {
        difference += (a[i] - b[i]) * static_cast<double>(a[i] - b[i]);
        energy += b[i] * static_cast<double>(b[i]);
    }
    // vero anche per il silenzio; un NaN fa fallire il confronto
    return count > 0 && difference <= energy * 0.01 + 1e-6 * static_cast<double>(count);
}

class FlacWriter {
  public:
    FlacWriter(const fs::path& path, int sampleRate) {
        SF_INFO info{};
        info.samplerate = sampleRate;
        info.channels = 2 * StemCount;
        info.format = SF_FORMAT_FLAC | SF_FORMAT_PCM_16;
#ifdef _WIN32
        m_pFile = sf_wchar_open(path.c_str(), SFM_WRITE, &info);
#else
        m_pFile = sf_open(path.c_str(), SFM_WRITE, &info);
#endif
        if (!m_pFile) {
            throw std::runtime_error(std::string("non riesco a creare gli stem: ") + sf_strerror(nullptr));
        }
        sf_command(m_pFile, SFC_SET_CLIPPING, nullptr, SF_TRUE);
    }
    ~FlacWriter() {
        sf_close(m_pFile);
    }
    void write(const float* data, size_t frames) {
        // un solo valore non valido farebbe rifiutare tutto il blocco al file FLAC
        std::vector<float> valid;
        const size_t count = frames * 2 * StemCount;
        if (!std::all_of(data, data + count, [](float v) { return isValid(v); })) {
            valid.assign(data, data + count);
            for (float& v : valid) {
                v = isValid(v) ? v : 0.0f;
            }
            data = valid.data();
        }
        if (sf_writef_float(m_pFile, data, static_cast<sf_count_t>(frames)) !=
                static_cast<sf_count_t>(frames)) {
            throw std::runtime_error("disco pieno o non scrivibile");
        }
    }

  private:
    SNDFILE* m_pFile = nullptr;
};

int run(std::map<std::string, std::string> args) {
    for (const char* name : {"in", "out", "models", "model"}) {
        if (args[name].empty()) {
            throw std::runtime_error(std::string("manca --") + name);
        }
    }
    const fs::path out = fs::u8path(args["out"]);
    const fs::path partial = fs::u8path(args["out"] + ".part");
    const int sampleRate = args["rate"].empty() ? 44100 : std::stoi(args["rate"]);
    const int cores = std::max(1u, std::thread::hardware_concurrency());

    StemOptions options;
    options.model = args["model"];
    options.modelDir = args["models"];
    // metà dei processori: l'altra metà resta alla musica
    options.threads = args["threads"].empty() ? std::max(1, cores / 2) : std::stoi(args["threads"]);

    const std::vector<float> stereo = readInput(fs::u8path(args["in"]));
    const std::string device = args["device"].empty() ? "auto" : args["device"];
    const std::string gpu = device == "cpu" ? std::string() : gpuName();
    options.gpu = !gpu.empty();

    const auto silent = [](double) {};
    if (options.gpu && device == "auto") {
        // la prima volta si misura: una scheda integrata può essere più lenta del processore
        try {
            std::vector<float> fromGpu;
            std::vector<float> fromCpu;
            const auto keep = [](std::vector<float>* pTarget) {
                return [pTarget](const float* data, size_t frames) {
                    pTarget->insert(pTarget->end(), data, data + frames * 2 * StemCount);
                };
            };
            const double onGpu = separateStems(options, stereo, keep(&fromGpu), silent, 2);
            StemOptions onCpuOptions = options;
            onCpuOptions.gpu = false;
            const double onCpu = separateStems(onCpuOptions, stereo, keep(&fromCpu), silent, 1);
            // certi driver danno risultati sbagliati senza segnalare errori
            const bool reliable = sameSound(fromGpu, fromCpu);
            if (!reliable) {
                say("INFO la GPU dà risultati sbagliati, uso il processore");
            }
            options.gpu = reliable && onGpu < onCpu;
            say(options.gpu ? "BEST gpu" : "BEST cpu");
        } catch (const std::exception& e) {
            say(std::string("INFO GPU non utilizzabile: ") + e.what());
            say("BEST cpu");
            options.gpu = false;
        }
    }

    for (;;) {
        say(options.gpu ? "DEVICE GPU " + gpu : std::string("DEVICE CPU"));
        try {
            FlacWriter writer(partial, sampleRate);
            separateStems(
                    options,
                    stereo,
                    [&writer](const float* data, size_t frames) { writer.write(data, frames); },
                    [](double value) { say("PROGRESS " + std::to_string(value)); });
            break;
        } catch (const std::exception& e) {
            if (!options.gpu) {
                std::error_code ignored;
                fs::remove(partial, ignored);
                throw;
            }
            say(std::string("INFO la GPU si è fermata, continuo con il processore: ") + e.what());
            options.gpu = false;
        }
    }
    fs::rename(partial, out);
    say("DONE");
    return 0;
}

} // namespace

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
    SetPriorityClass(GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS);
#else
int main(int argc, char** argv) {
    if (nice(10) == -1) {
        // non importante
    }
#endif
    std::map<std::string, std::string> args;
    for (int i = 1; i + 1 < argc; i += 2) {
#ifdef _WIN32
        args[toUtf8(argv[i]).substr(2)] = toUtf8(argv[i + 1]);
#else
        args[std::string(argv[i]).substr(2)] = argv[i + 1];
#endif
    }
    try {
        return run(std::move(args));
    } catch (const std::exception& e) {
        say(std::string("ERROR ") + e.what());
        return 1;
    }
}
