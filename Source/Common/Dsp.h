// Matematicas de medicion y correccion. Solo usa la biblioteca estandar.
#pragma once
#include <algorithm>
#include <cmath>
#include <complex>
#include <locale>
#include <sstream>
#include <string>
#include <vector>

namespace cyber
{
constexpr double pi = 3.14159265358979323846;
using Cplx = std::complex<double>;

inline size_t nextPow2 (size_t n) { size_t p = 1; while (p < n) p <<= 1; return p; }

inline void fft (std::vector<Cplx>& a, bool inverse)
{
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i)
    {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap (a[i], a[j]);
    }
    std::vector<Cplx> tw (n / 2);
    for (size_t k = 0; k < n / 2; ++k)
        tw[k] = std::polar (1.0, (inverse ? 2.0 : -2.0) * pi * (double) k / (double) n);

    for (size_t len = 2; len <= n; len <<= 1)
        for (size_t i = 0; i < n; i += len)
            for (size_t k = 0; k < len / 2; ++k)
            {
                const Cplx u = a[i + k], v = a[i + k + len / 2] * tw[k * (n / len)];
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
            }
    if (inverse)
        for (auto& x : a) x /= (double) n;
}

// Rejilla logaritmica: 1/24 de octava desde 20 Hz hasta 20 kHz
inline std::vector<double> makeGrid()
{
    std::vector<double> g;
    for (double f = 20.0; f < 20000.0; f *= std::pow (2.0, 1.0 / 24.0)) g.push_back (f);
    g.push_back (20000.0);
    return g;
}

// Interpolacion en frecuencia logaritmica (mantiene los extremos)
inline double interp (const std::vector<double>& x, const std::vector<double>& y, double f)
{
    if (x.empty()) return 0.0;
    if (f <= x.front()) return y.front();
    if (f >= x.back()) return y.back();
    const size_t i = (size_t) (std::upper_bound (x.begin(), x.end(), f) - x.begin());
    const double t = std::log (f / x[i - 1]) / std::log (x[i] / x[i - 1]);
    return y[i - 1] + t * (y[i] - y[i - 1]);
}

//==============================================================================
// Medicion
inline std::vector<float> makeSweep (double sr, double seconds, double level)
{
    const double f1 = 20.0, f2 = std::min (20000.0, sr * 0.45);
    const size_t n = (size_t) (sr * seconds);
    const double k = std::log (f2 / f1);
    std::vector<float> s (n);
    const size_t fadeIn = (size_t) (sr * 0.05), fadeOut = (size_t) (sr * 0.01);
    for (size_t i = 0; i < n; ++i)
    {
        const double t = (double) i / sr;
        double v = std::sin (2.0 * pi * f1 * seconds / k * (std::exp (t / seconds * k) - 1.0));
        if (i < fadeIn) v *= (double) i / (double) fadeIn;
        if (i + fadeOut > n) v *= (double) (n - i) / (double) fadeOut;
        s[i] = (float) (v * level);
    }
    return s;
}

struct Analysis
{
    std::vector<double> power; // potencia suavizada en la rejilla
    double snrDb = 0.0;        // pico del impulso contra el ruido de fondo
    size_t peakSample = 0;     // muestra exacta del pico de llegada
};

// Deconvoluciona una grabacion contra el barrido emitido
inline Analysis analyseSweep (const std::vector<float>& rec, const std::vector<float>& sweep, double sr)
{
    const size_t n = nextPow2 (rec.size() + sweep.size());
    std::vector<Cplx> R (n), S (n);
    for (size_t i = 0; i < rec.size(); ++i) R[i] = rec[i];
    for (size_t i = 0; i < sweep.size(); ++i) S[i] = sweep[i];
    fft (R, false);
    fft (S, false);

    double maxS = 0.0;
    for (auto& v : S) maxS = std::max (maxS, std::norm (v));
    for (size_t i = 0; i < n; ++i) R[i] = R[i] * std::conj (S[i]) / (std::norm (S[i]) + maxS * 1.0e-6);
    fft (R, true);

    size_t peak = 0;
    for (size_t i = 0; i < rec.size(); ++i)
        if (std::abs (R[i].real()) > std::abs (R[peak].real())) peak = i;

    // Ruido de fondo: mediana de energia en bloques despues de 0.6 s
    std::vector<double> blocks;
    const size_t block = (size_t) (sr * 0.02);
    for (size_t s = peak + (size_t) (sr * 0.6); s + block < rec.size(); s += block)
    {
        double e = 0.0;
        for (size_t i = s; i < s + block; ++i) e += R[i].real() * R[i].real();
        blocks.push_back (e / (double) block);
    }
    Analysis out;
    out.peakSample = peak;
    if (! blocks.empty())
    {
        std::nth_element (blocks.begin(), blocks.begin() + (long) (blocks.size() / 2), blocks.end());
        const double noise = std::sqrt (blocks[blocks.size() / 2]) + 1.0e-12;
        out.snrDb = 20.0 * std::log10 ((std::abs (R[peak].real()) + 1.0e-12) / noise);
    }

    // Ventana: 5 ms antes del pico y 400 ms despues
    const size_t pre = (size_t) (sr * 0.005), post = (size_t) (sr * 0.4), tail = post / 4;
    const size_t m = nextPow2 (pre + post);
    std::vector<Cplx> H (m);
    for (size_t i = 0; i < pre + post; ++i)
    {
        double w = 1.0;
        if (i < pre) w = 0.5 - 0.5 * std::cos (pi * (double) i / (double) pre);
        if (i > pre + post - tail) w = 0.5 - 0.5 * std::cos (pi * (double) (pre + post - i) / (double) tail);
        H[i] = R[(peak + n - pre + i) % n].real() * w;
    }
    fft (H, false);

    // Suavizado de 1/6 de octava (en potencia)
    const double binHz = sr / (double) m, half = std::pow (2.0, 1.0 / 12.0);
    for (double f : makeGrid())
    {
        const size_t lo = (size_t) std::max (1.0, std::floor (f / half / binHz));
        const size_t hi = std::min (m / 2, (size_t) std::max ((double) lo, std::ceil (f * half / binHz)));
        double p = 0.0;
        for (size_t b = lo; b <= hi; ++b) p += std::norm (H[b]);
        out.power.push_back (p / (double) (hi - lo + 1));
    }
    return out;
}

//==============================================================================
// Perfil: respuesta medida de cada monitor, en dB
struct Profile
{
    std::vector<double> freq, left, right;
    double delayLRMs = 0.0; // retardo relativo R - L en ms (centro)
    bool valid() const { return freq.size() >= 8; }
};

// 0 dB = promedio de 200 Hz a 4 kHz de ambos canales (conserva la diferencia L/R)
inline void normalise (Profile& p)
{
    double sum = 0.0;
    int n = 0;
    for (size_t i = 0; i < p.freq.size(); ++i)
        if (p.freq[i] >= 200.0 && p.freq[i] <= 4000.0) { sum += p.left[i] + p.right[i]; n += 2; }
    if (n == 0) return;
    for (size_t i = 0; i < p.freq.size(); ++i) { p.left[i] -= sum / n; p.right[i] -= sum / n; }
}

inline std::string writeProfile (const Profile& p)
{
    std::ostringstream o;
    o.imbue (std::locale::classic());
    o << "CYBERCAL 1\n# frecuencia_Hz  izquierdo_dB  derecho_dB\n";
    o << "# delay_LR_ms  " << p.delayLRMs << '\n';
    for (size_t i = 0; i < p.freq.size(); ++i)
        o << p.freq[i] << ' ' << p.left[i] << ' ' << p.right[i] << '\n';
    return o.str();
}

// Lee numeros de una linea; devuelve vacio si la linea es texto
inline std::vector<double> numbersIn (std::string line)
{
    for (auto& c : line)
        if (c == ',' || c == ';' || c == '\t' || c == '\r') c = ' ';
    std::istringstream in (line);
    in.imbue (std::locale::classic());
    std::vector<double> v;
    double d = 0.0;
    while (in >> d) v.push_back (d);
    return v;
}

// Acepta .cybercal (f, L, R) o una medicion exportada en texto (f, dB, fase)
inline Profile parseProfile (const std::string& text)
{
    const bool stereo = text.find ("CYBERCAL") != std::string::npos;
    std::vector<std::vector<double>> rows;
    std::istringstream in (text);
    std::string line;
    while (std::getline (in, line))
    {
        const auto v = numbersIn (line);
        if (v.size() >= (stereo ? 3u : 2u) && v[0] >= 10.0 && v[0] <= 30000.0
            && std::abs (v[1]) < 200.0)
            rows.push_back (v);
    }
    std::sort (rows.begin(), rows.end(), [] (const auto& a, const auto& b) { return a[0] < b[0]; });

    std::vector<double> f, l, r;
    for (auto& row : rows)
    {
        if (! f.empty() && row[0] <= f.back()) continue;
        f.push_back (row[0]);
        l.push_back (row[1]);
        r.push_back (stereo ? row[2] : row[1]);
    }

    Profile p;
    if (f.size() < 8) return p;

    const double half = std::pow (2.0, 1.0 / 12.0);
    for (double g : makeGrid())
    {
        if (g < f.front() * 0.99 || g > f.back() * 1.01) continue;
        double vl = interp (f, l, g), vr = interp (f, r, g);
        if (! stereo) // suavizado de 1/6 de octava para datos externos
        {
            double pl = 0.0, pr = 0.0;
            int n = 0;
            for (auto it = std::lower_bound (f.begin(), f.end(), g / half); it != f.end() && *it <= g * half; ++it, ++n)
            {
                const size_t i = (size_t) (it - f.begin());
                pl += std::pow (10.0, l[i] / 10.0);
                pr += std::pow (10.0, r[i] / 10.0);
            }
            if (n > 1) { vl = 10.0 * std::log10 (pl / n); vr = 10.0 * std::log10 (pr / n); }
        }
        p.freq.push_back (g);
        p.left.push_back (vl);
        p.right.push_back (vr);
    }
    normalise (p);
    return p;
}

//==============================================================================
// Correccion
constexpr double maxBoostDb = 6.0, maxCutDb = -12.0;

// Curva inversa. No intenta realzar lo que el monitor no puede reproducir.
inline std::vector<double> correctionFor (const std::vector<double>& freq, const std::vector<double>& meas)
{
    std::vector<double> c (freq.size(), 0.0);
    if (freq.empty()) return c;
    size_t lo = 0, hi = freq.size() - 1;
    while (lo < hi && meas[lo] < -10.0) ++lo;
    while (hi > lo && meas[hi] < -10.0) --hi;
    for (size_t i = 0; i < freq.size(); ++i)
    {
        double w = 1.0; // transicion de 1/3 de octava en los limites
        if (i < lo) w = std::max (0.0, 1.0 - std::log2 (freq[lo] / freq[i]) * 3.0);
        if (i > hi) w = std::max (0.0, 1.0 - std::log2 (freq[i] / freq[hi]) * 3.0);
        c[i] = w * std::min (maxBoostDb, std::max (maxCutDb, -meas[i]));
    }
    return c;
}

struct Voicing { double bass = 0.0, mid = 0.0, air = 0.0; int translation = 0; };

inline double voicingDb (const Voicing& v, double f)
{
    f = std::max (f, 1.0);
    auto bell = [f] (double fc, double widthOct, double g)
    { const double x = std::log2 (f / fc) / widthOct; return g * std::exp (-0.5 * x * x); };

    const double a = (f / 8000.0) * (f / 8000.0);
    double db = v.bass / (1.0 + (f / 120.0) * (f / 120.0)) + bell (1200.0, 0.8, v.mid) + v.air * a / (1.0 + a);

    if (v.translation > 0) // 1 = auto, 2 = laptop, 3 = telefono
    {
        const double hp[] = { 0, 60, 260, 450 }, lp[] = { 0, 11000, 9000, 6500 }, pk[] = { 0, 2.5, 3.0, 4.0 };
        const int t = std::min (v.translation, 3);
        db += -10.0 * std::log10 (1.0 + std::pow (hp[t] / f, 4.0))
              -10.0 * std::log10 (1.0 + std::pow (f / lp[t], 4.0))
              + bell (t == 1 ? 90.0 : 1600.0, 0.7, pk[t]);
    }
    return db;
}

inline int firLength (double sr) { return sr > 100000.0 ? 65536 : (sr > 50000.0 ? 32768 : 16384); }
inline int latencyFor (int phaseMode, double sr) { return phaseMode == 0 ? 0 : firLength (sr) / 2; }

// phaseMode: 0 = fase minima, 1 = mixta, 2 = lineal
inline std::vector<float> designFir (const std::vector<double>& freq, const std::vector<double>& corrDb,
                                     const Voicing& v, int phaseMode, double sr)
{
    const size_t taps = (size_t) firLength (sr), n = taps * 4;
    const double delay = (double) latencyFor (phaseMode, sr);

    std::vector<double> mag (n / 2 + 1);
    for (size_t k = 0; k <= n / 2; ++k)
    {
        const double f = (double) k * sr / (double) n;
        double db = voicingDb (v, f);
        if (! freq.empty())
        {
            const double fc = std::min (std::max (f, freq.front()), freq.back());
            double w = 1.0;
            if (f > freq.back()) w = std::max (0.0, 1.0 - std::log2 (f / freq.back()) * 3.0);
            db += w * interp (freq, corrDb, fc);
        }
        mag[k] = std::pow (10.0, std::min (24.0, std::max (-48.0, db)) / 20.0);
    }

    // Fase minima por cepstrum
    std::vector<Cplx> c (n);
    for (size_t k = 0; k < n; ++k) c[k] = std::log (mag[k <= n / 2 ? k : n - k]);
    fft (c, true);
    for (size_t i = 1; i < n / 2; ++i) c[i] = 2.0 * c[i].real();
    c[0] = c[0].real();
    c[n / 2] = c[n / 2].real();
    for (size_t i = n / 2 + 1; i < n; ++i) c[i] = 0.0;
    fft (c, false);

    std::vector<Cplx> H (n);
    for (size_t k = 0; k <= n / 2; ++k)
    {
        const double f = (double) k * sr / (double) n;
        double blend = phaseMode == 0 ? 1.0 : 0.0;
        if (phaseMode == 1) // minima bajo 250 Hz, lineal sobre 500 Hz
            blend = f <= 250.0 ? 1.0 : (f >= 500.0 ? 0.0 : 0.5 + 0.5 * std::cos (pi * std::log2 (f / 250.0)));
        const double phase = blend * c[k].imag() - 2.0 * pi * (double) k * delay / (double) n;
        H[k] = std::polar (mag[k], phase);
    }
    H[0] = H[0].real();
    H[n / 2] = H[n / 2].real();
    for (size_t k = 1; k < n / 2; ++k) H[n - k] = std::conj (H[k]);
    fft (H, true);

    std::vector<float> ir (taps);
    const size_t fadeIn = phaseMode == 0 ? 0 : taps / 8, fadeOut = taps / 8;
    for (size_t i = 0; i < taps; ++i)
    {
        double w = 1.0;
        if (i < fadeIn) w = 0.5 - 0.5 * std::cos (pi * (double) i / (double) fadeIn);
        if (i > taps - fadeOut) w = 0.5 - 0.5 * std::cos (pi * (double) (taps - i) / (double) fadeOut);
        ir[i] = (float) (H[i].real() * w);
    }
    return ir;
}

// Mayor ganancia real del filtro, en dB
inline double peakGainDb (const std::vector<float>& ir)
{
    std::vector<Cplx> a (ir.size() * 2);
    for (size_t i = 0; i < ir.size(); ++i) a[i] = ir[i];
    fft (a, false);
    double m = 0.0;
    for (size_t k = 0; k <= a.size() / 2; ++k) m = std::max (m, std::abs (a[k]));
    return 20.0 * std::log10 (m + 1.0e-12);
}
//==============================================================================
// Rastreador acustico en tiempo real (chirp corto + correlacion cruzada FFT)
inline std::vector<float> makeTrackerChirp (double sr)
{
    const double seconds = 0.0045; // 4.5 ms: sonido "clic" nitido
    const size_t n = std::max<size_t> (32, (size_t) (sr * seconds));
    const double f1 = 1500.0, f2 = std::min (9000.0, sr * 0.42);
    const double k = std::log (f2 / f1);
    std::vector<float> c (n);
    for (size_t i = 0; i < n; ++i)
    {
        const double t = (double) i / sr;
        const double w = 0.5 - 0.5 * std::cos (2.0 * pi * (double) i / (double) (n - 1));
        const double ph = 2.0 * pi * f1 * seconds / k * (std::exp (t / seconds * k) - 1.0);
        c[i] = (float) (std::sin (ph) * w * 0.22);
    }
    return c;
}

// Devuelve la posicion sub-muestra del pico de llegada del chirp en 'rec'
inline double findChirpDelaySamples (const std::vector<float>& rec, const std::vector<float>& chirp, double& snrOut)
{
    snrOut = 0.0;
    if (rec.empty() || chirp.empty() || rec.size() <= chirp.size()) return -1.0;

    const size_t n = nextPow2 (rec.size() + chirp.size());
    std::vector<Cplx> R (n), C (n);
    for (size_t i = 0; i < rec.size(); ++i) R[i] = rec[i];
    for (size_t i = 0; i < chirp.size(); ++i) C[i] = chirp[i];
    fft (R, false);
    fft (C, false);

    for (size_t i = 0; i < n; ++i) R[i] *= std::conj (C[i]);
    fft (R, true);

    const size_t searchLen = rec.size() - chirp.size();
    size_t peak = 0;
    double maxAbs = 0.0, sumSq = 0.0;
    for (size_t i = 0; i < searchLen; ++i)
    {
        const double v = std::abs (R[i].real());
        sumSq += v * v;
        if (v > maxAbs) { maxAbs = v; peak = i; }
    }

    const double rms = std::sqrt (sumSq / (double) std::max<size_t> (1, searchLen)) + 1.0e-12;
    snrOut = maxAbs / rms;

    // Interpolacion parabolica sub-muestra alrededor del pico
    double refined = (double) peak;
    if (peak > 0 && peak + 1 < searchLen)
    {
        const double y0 = std::abs (R[peak - 1].real());
        const double y1 = std::abs (R[peak].real());
        const double y2 = std::abs (R[peak + 1].real());
        const double denom = y0 - 2.0 * y1 + y2;
        if (std::abs (denom) > 1.0e-12)
            refined += std::clamp (0.5 * (y0 - y2) / denom, -0.5, 0.5);
    }
    return refined;
}
} // namespace cyber

