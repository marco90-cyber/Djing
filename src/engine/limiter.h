#pragma once

// Limitatore del master: quando due brani sommati superano il massimo li abbassa per un
// attimo, invece di lasciarli distorcere. Sotto la soglia il suono passa identico.
// Guarda avanti di 64 campioni (1,5 ms). Licenza: GPL-2.0-or-later

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace djing {

class Limiter {
  public:
    /// `pBuffer` stereo, `samples` contati su tutti e due i canali. Torna il guadagno più basso usato.
    float process(float* pBuffer, std::size_t samples, double sampleRate, bool enabled) {
        const double release = 1 - std::exp(-1 / (kReleaseSeconds * std::max(8000.0, sampleRate)));
        double lowest = 1;
        for (std::size_t i = 0; i + 1 < samples; i += 2) {
            const float left = pBuffer[i];
            const float right = pBuffer[i + 1];
            const double peak = std::max(std::abs(left), std::abs(right));
            const double wanted = enabled && peak > kCeiling ? kCeiling / peak : 1;

            // il minimo degli ultimi kAhead campioni, senza riguardarli ogni volta
            while (m_count > 0 && m_values[(m_first + m_count - 1) % kAhead] >= wanted) {
                --m_count;
            }
            if (m_count > 0 && m_time - m_times[m_first] >= kAhead) {
                m_first = (m_first + 1) % kAhead;
                --m_count;
            }
            const int slot = (m_first + m_count) % kAhead;
            m_values[slot] = wanted;
            m_times[slot] = m_time;
            ++m_count;
            ++m_time;
            const double minimum = m_values[m_first];

            // scende subito, risale piano; la media toglie gli scalini
            m_hold = minimum < m_hold ? minimum : m_hold + (minimum - m_hold) * release;
            if (m_hold > 0.99999) {
                m_hold = 1;
            }
            m_sum += m_hold - m_smooth[m_index];
            m_smooth[m_index] = m_hold;
            const double gain = std::min(1.0, m_sum / kAhead);
            lowest = std::min(lowest, gain);

            pBuffer[i] = static_cast<float>(m_delay[2 * m_index] * gain);
            pBuffer[i + 1] = static_cast<float>(m_delay[2 * m_index + 1] * gain);
            m_delay[2 * m_index] = left;
            m_delay[2 * m_index + 1] = right;
            m_index = (m_index + 1) % kAhead;
        }
        if (m_index == 0 || samples >= 2 * kAhead) { // niente errori che si accumulano
            m_sum = 0;
            for (const double value : m_smooth) {
                m_sum += value;
            }
        }
        return static_cast<float>(lowest);
    }

    Limiter() {
        m_smooth.fill(1);
        m_sum = kAhead;
    }

    static constexpr int kAhead = 64;

  private:
    static constexpr double kCeiling = 0.977; // -0,2 dB
    static constexpr double kReleaseSeconds = 0.09;

    std::array<float, 2 * kAhead> m_delay{};
    std::array<double, kAhead> m_smooth{};
    std::array<double, kAhead> m_values{};
    std::array<long long, kAhead> m_times{};
    double m_sum = 0;
    double m_hold = 1;
    long long m_time = 0;
    int m_first = 0;
    int m_count = 0;
    int m_index = 0;
};

} // namespace djing
