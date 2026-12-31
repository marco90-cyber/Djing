#pragma once

// FFT complessa a potenza di 2. I due canali viaggiano insieme come parte reale
// e immaginaria, così ogni trasformata vale per tutta la coppia stereo.
// Licenza: GPL-2.0-or-later

#include <cmath>
#include <complex>
#include <vector>

class StereoFft {
  public:
    using Complex = std::complex<float>;

    explicit StereoFft(int size)
            : m_size(size),
              m_twiddle(size / 2),
              m_reverse(size) {
        const double step = -2.0 * 3.14159265358979323846 / size;
        for (int i = 0; i < size / 2; ++i) {
            m_twiddle[i] = Complex(static_cast<float>(std::cos(step * i)),
                    static_cast<float>(std::sin(step * i)));
        }
        int bits = 0;
        while ((1 << bits) < size) {
            ++bits;
        }
        for (int i = 0; i < size; ++i) {
            int r = 0;
            for (int b = 0; b < bits; ++b) {
                r |= ((i >> b) & 1) << (bits - 1 - b);
            }
            m_reverse[i] = r;
        }
    }

    int size() const {
        return m_size;
    }

    /// Trasformata sul posto. L'inversa non è normalizzata.
    void transform(Complex* data, bool inverse) const {
        for (int i = 0; i < m_size; ++i) {
            if (i < m_reverse[i]) {
                std::swap(data[i], data[m_reverse[i]]);
            }
        }
        for (int len = 2; len <= m_size; len <<= 1) {
            const int half = len >> 1;
            const int stride = m_size / len;
            for (int start = 0; start < m_size; start += len) {
                for (int k = 0; k < half; ++k) {
                    const Complex w = m_twiddle[k * stride];
                    const float wr = w.real();
                    const float wi = inverse ? -w.imag() : w.imag();
                    Complex& a = data[start + k];
                    Complex& b = data[start + k + half];
                    const float tr = b.real() * wr - b.imag() * wi;
                    const float ti = b.real() * wi + b.imag() * wr;
                    b = Complex(a.real() - tr, a.imag() - ti);
                    a = Complex(a.real() + tr, a.imag() + ti);
                }
            }
        }
    }

    /// Separa gli spettri dei due canali dal risultato di transform().
    void split(const Complex* z, int bin, Complex* pLeft, Complex* pRight) const {
        const Complex a = z[bin];
        const Complex b = std::conj(z[(m_size - bin) % m_size]);
        *pLeft = (a + b) * 0.5f;
        const Complex d = (a - b) * 0.5f;
        *pRight = Complex(d.imag(), -d.real());
    }

    /// Ricompone un bin (1..size/2-1) e il suo simmetrico prima dell'inversa.
    void join(Complex* z, int bin, Complex left, Complex right) const {
        z[bin] = Complex(left.real() - right.imag(), left.imag() + right.real());
        z[m_size - bin] = Complex(left.real() + right.imag(), right.real() - left.imag());
    }

  private:
    int m_size;
    std::vector<Complex> m_twiddle;
    std::vector<int> m_reverse;
};
