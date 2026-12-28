// VialFX - fast real FFT. Licensed under GPL-3.0-or-later.
//
// A real transform of N points done as a complex transform of N/2 points plus one pass of twiddles. The butterfly
// loops work on split real/imaginary arrays with per-stage twiddle tables, so they are plain streams that the
// compiler turns into SIMD code. This replaces juce::dsp::FFT's portable fallback on Windows and Linux, which
// runs a full N-point complex transform for real data.
//
// Conventions (the same as the other FourierTransform back ends in fourier_transform.h):
//   forward: data[0..N-1] real in, bins 0..N/2 out as interleaved (re, im) pairs in data[0..N+1]; unscaled.
//   inverse: bins 0..N/2 in the same layout, but with the Nyquist real value in data[N] (what fourier_transform.h
//            hands over after moving it); N real samples out in data[0..N-1], scaled by 1/N.
#pragma once

#include <cmath>
#include <utility>
#include <vector>

namespace vital {

  class RealFft {
    public:
      explicit RealFft(int bits) : n_(1 << bits), m_(n_ / 2) {
        rev_.assign(m_, 0);
        tw_re_.assign(m_, 0.0f);
        tw_im_.assign(m_, 0.0f);
        post_re_.assign(m_ + 1, 0.0f);
        post_im_.assign(m_ + 1, 0.0f);

        int mbits = bits - 1;
        for (int i = 0; i < m_; ++i) {
          int r = 0;
          for (int b = 0; b < mbits; ++b)
            if (i & (1 << b))
              r |= 1 << (mbits - 1 - b);
          rev_[i] = r;
        }
        const double two_pi = 6.283185307179586476925286766559;
        for (int k = 0; k <= m_; ++k) {   // e^{-2 pi i k / N}
          post_re_[k] = static_cast<float>(std::cos(two_pi * k / n_));
          post_im_[k] = static_cast<float>(-std::sin(two_pi * k / n_));
        }
        // Every stage's twiddles are entries of that table: e^{-2 pi i j / len} = post[j * N / len].
        int offset = 0;
        for (int len = 2; len <= m_; len <<= 1) {
          int half = len / 2;
          int stride = n_ / len;
          for (int j = 0; j < half; ++j) {
            tw_re_[offset + j] = post_re_[j * stride];
            tw_im_[offset + j] = post_im_[j * stride];
          }
          offset += half;
        }
      }

      int size() const { return n_; }

      // The tables are read-only after construction and the work arrays belong to the calling thread, so one
      // instance can be used from several threads at once (the wavetable code does, as juce::dsp::FFT allowed).
      void forward(float* data) const {
        const int m = m_;
        float* zr = scratch(m);
        float* zi = zr + m;
        for (int i = 0; i < m; ++i) {   // even samples are the real part, odd the imaginary one (bit-reversed order)
          zr[rev_[i]] = data[2 * i];
          zi[rev_[i]] = data[2 * i + 1];
        }
        butterflies(zr, zi);

        // Split the two interleaved real transforms apart and combine them.
        data[0] = zr[0] + zi[0];
        data[1] = 0.0f;
        data[n_] = zr[0] - zi[0];
        data[n_ + 1] = 0.0f;
        for (int k = 1; k < m; ++k) {
          const int j = m - k;
          const float er = 0.5f * (zr[k] + zr[j]), ei = 0.5f * (zi[k] - zi[j]);   // (Z[k] + conj Z[M-k]) / 2
          const float dr = 0.5f * (zi[k] + zi[j]), di = -0.5f * (zr[k] - zr[j]);   // (Z[k] - conj Z[M-k]) / 2i
          const float wr = post_re_[k], wi = post_im_[k];
          data[2 * k] = er + dr * wr - di * wi;
          data[2 * k + 1] = ei + dr * wi + di * wr;
        }
      }

      void inverse(float* data) const {
        const int m = m_;
        float* zr = scratch(m);
        float* zi = zr + m;
        // Z[k] = E[k] + i O[k], E = (X[k] + conj X[M-k]) / 2, O = (X[k] - conj X[M-k]) / 2 * e^{+2 pi i k / N}
        for (int k = 0; k < m; ++k) {
          const int j = m - k;
          const float xr = data[2 * k], xi = k == 0 ? 0.0f : data[2 * k + 1];
          const float yr = j == m ? data[n_] : data[2 * j], yi = (j == m || j == 0) ? 0.0f : data[2 * j + 1];
          const float er = 0.5f * (xr + yr), ei = 0.5f * (xi - yi);
          const float dr = 0.5f * (xr - yr), di = 0.5f * (xi + yi);
          const float wr = post_re_[k], wi = -post_im_[k];   // e^{+i...}
          const float or_ = dr * wr - di * wi, oi = dr * wi + di * wr;
          // E + i O
          const int r = rev_[k];
          zr[r] = er - oi;
          zi[r] = ei + or_;
        }
        butterflies(zr, zi, true);

        const float scale = 2.0f / n_;
        for (int i = 0; i < m; ++i) {
          data[2 * i] = zr[i] * scale;
          data[2 * i + 1] = zi[i] * scale;
        }
      }

    private:
      // Forward complex transform of M points, input already bit-reversed. For the inverse the real and
      // imaginary arrays swap roles.
      void butterflies(float* re, float* im, bool inverse = false) const {
        if (inverse)
          std::swap(re, im);
        const int m = m_;
        if (m < 8) {
          smallTransform(re, im);
          return;
        }
        // First two stages together: 4-point butterflies.
        for (int i = 0; i < m; i += 4) {
          float r0 = re[i] + re[i + 1], i0 = im[i] + im[i + 1];
          float r1 = re[i] - re[i + 1], i1 = im[i] - im[i + 1];
          float r2 = re[i + 2] + re[i + 3], i2 = im[i + 2] + im[i + 3];
          float r3 = re[i + 2] - re[i + 3], i3 = im[i + 2] - im[i + 3];
          re[i] = r0 + r2;
          im[i] = i0 + i2;
          re[i + 2] = r0 - r2;
          im[i + 2] = i0 - i2;
          re[i + 1] = r1 + i3;
          im[i + 1] = i1 - r3;
          re[i + 3] = r1 - i3;
          im[i + 3] = i1 + r3;
        }
        int offset = 3;
        for (int len = 8; len <= m; len <<= 1) {
          const int half = len / 2;
          const float* __restrict wr = tw_re_.data() + offset;
          const float* __restrict wi = tw_im_.data() + offset;
          for (int i = 0; i < m; i += len) {
            float* __restrict ar = re + i;
            float* __restrict ai = im + i;
            float* __restrict br = ar + half;
            float* __restrict bi = ai + half;
            for (int j = 0; j < half; j += 4) {
              for (int k = 0; k < 4; ++k) {
                float tr = br[j + k] * wr[j + k] - bi[j + k] * wi[j + k];
                float ti = br[j + k] * wi[j + k] + bi[j + k] * wr[j + k];
                br[j + k] = ar[j + k] - tr;
                bi[j + k] = ai[j + k] - ti;
                ar[j + k] += tr;
                ai[j + k] += ti;
              }
            }
          }
          offset += half;
        }
      }

      // Sizes below 8 points (not used by the plugins): plain stages.
      void smallTransform(float* re, float* im) const {
        int offset = 0;
        for (int len = 2; len <= m_; len <<= 1) {
          const int half = len / 2;
          for (int i = 0; i < m_; i += len) {
            for (int j = 0; j < half; ++j) {
              const float wr = tw_re_[offset + j], wi = tw_im_[offset + j];
              const int a = i + j, b = a + half;
              float tr = re[b] * wr - im[b] * wi;
              float ti = re[b] * wi + im[b] * wr;
              re[b] = re[a] - tr;
              im[b] = im[a] - ti;
              re[a] += tr;
              im[a] += ti;
            }
          }
          offset += half;
        }
      }

      // 2 * m floats of per-thread work space.
      static float* scratch(int m) {
        thread_local std::vector<float> work;
        if (static_cast<int>(work.size()) < 2 * m)
          work.assign(2 * m, 0.0f);
        return work.data();
      }

      int n_, m_;
      std::vector<float> tw_re_, tw_im_, post_re_, post_im_;
      std::vector<int> rev_;
  };
} // namespace vital
