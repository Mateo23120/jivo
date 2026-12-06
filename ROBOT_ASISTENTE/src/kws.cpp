#include "kws.h"

#include <FS.h>
#include <LittleFS.h>
#include <esp_heap_caps.h>
#include <math.h>

#include "config.h"

namespace {

constexpr int   FRAME = 400;     // 25 ms
constexpr int   HOP   = 160;     // 10 ms
constexpr int   NFFT  = 512;
constexpr int   NMEL  = 24;
constexpr int   NCEP  = 12;      // c1..c12 (c0 = energia, se descarta)
constexpr int   TMAXF = 110;     // plantilla: hasta 1.1 s
constexpr int   UMAXF = 220;     // frase: se analizan los primeros 2.2 s
constexpr int   START_WIN = 70;  // la palabra debe empezar en los primeros 0.7 s
constexpr const char* FILE_PATH = "/kws.bin";
constexpr uint32_t MAGIC = 0x4A49564F;   // "JIVO"

struct Tpl { int frames; float f[TMAXF][NCEP]; };

Tpl*  tpls = nullptr;         // PSRAM
int   nT   = 0;
float thr  = 0.f;
bool  fsOk = false;

float win[FRAME];
float dctM[NCEP][NMEL];
bool  tablesReady = false;

// Buffers grandes en PSRAM (la RAM interna se reserva para WiFi/TLS)
struct Work {
    float melW[NMEL][NFFT / 2 + 1];
    float re[NFFT], im[NFFT];
    float u[UMAXF][NCEP];
    float e[UMAXF];
    float tu[TMAXF][NCEP];
};
Work* W = nullptr;
#define melW (W->melW)

float melOf(float hz)  { return 2595.f * log10f(1.f + hz / 700.f); }
float hzOf(float mel)  { return 700.f * (powf(10.f, mel / 2595.f) - 1.f); }

void initTables() {
    for (int i = 0; i < FRAME; ++i) win[i] = 0.54f - 0.46f * cosf(2.f * (float)M_PI * i / (FRAME - 1));
    const float m0 = melOf(100.f), m1 = melOf(7600.f);
    float edges[NMEL + 2];
    for (int i = 0; i < NMEL + 2; ++i) edges[i] = hzOf(m0 + (m1 - m0) * i / (NMEL + 1));
    for (int m = 0; m < NMEL; ++m) {
        for (int k = 0; k <= NFFT / 2; ++k) {
            const float f = k * 16000.f / NFFT;
            float w = 0;
            if (f > edges[m] && f <= edges[m + 1])      w = (f - edges[m]) / (edges[m + 1] - edges[m]);
            else if (f > edges[m + 1] && f < edges[m + 2]) w = (edges[m + 2] - f) / (edges[m + 2] - edges[m + 1]);
            melW[m][k] = w;
        }
    }
    for (int c = 0; c < NCEP; ++c)
        for (int m = 0; m < NMEL; ++m) dctM[c][m] = cosf((float)M_PI * (c + 1) * (m + 0.5f) / NMEL);
    tablesReady = true;
}

// FFT compleja radix-2 en el sitio (n potencia de 2)
void fft(float* re, float* im, int n) {
    for (int i = 1, j = 0; i < n; ++i) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) { float t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; }
    }
    for (int len = 2; len <= n; len <<= 1) {
        const float ang = -2.f * (float)M_PI / len, wr = cosf(ang), wi = sinf(ang);
        for (int i = 0; i < n; i += len) {
            float cr = 1, ci = 0;
            for (int k = 0; k < len / 2; ++k) {
                const int a = i + k, b = a + len / 2;
                const float tr = re[b] * cr - im[b] * ci, ti = re[b] * ci + im[b] * cr;
                re[b] = re[a] - tr; im[b] = im[a] - ti; re[a] += tr; im[a] += ti;
                const float nr = cr * wr - ci * wi; ci = cr * wi + ci * wr; cr = nr;
            }
        }
    }
}

// MFCC por trama + energia (dB). Devuelve el numero de tramas.
int features(const int16_t* pcm, size_t n, int maxF, float (*out)[NCEP], float* energyDb) {
    if (!tablesReady) initTables();
    float* re = W->re; float* im = W->im;
    int f = 0;
    for (size_t pos = 0; pos + FRAME <= n && f < maxF; pos += HOP, ++f) {
        float e = 0;
        for (int i = 0; i < NFFT; ++i) {
            if (i < FRAME) {
                const float prev = (pos + i) ? pcm[pos + i - 1] : 0.f;
                const float v = ((float)pcm[pos + i] - 0.97f * prev) * win[i];
                re[i] = v; e += v * v;
            } else re[i] = 0;
            im[i] = 0;
        }
        energyDb[f] = 10.f * log10f(e / FRAME + 1.f);
        fft(re, im, NFFT);
        float pw[NFFT / 2 + 1];
        for (int k = 0; k <= NFFT / 2; ++k) pw[k] = re[k] * re[k] + im[k] * im[k];
        float lm[NMEL];
        for (int m = 0; m < NMEL; ++m) {
            float s = 0;
            for (int k = 0; k <= NFFT / 2; ++k) s += melW[m][k] * pw[k];
            lm[m] = logf(s + 1e-3f);
        }
        for (int c = 0; c < NCEP; ++c) {
            float s = 0;
            for (int m = 0; m < NMEL; ++m) s += dctM[c][m] * lm[m];
            out[f][c] = s;
        }
    }
    return f;
}

// Normalizacion de media cepstral sobre las tramas [a, b)
void cmn(float (*x)[NCEP], int a, int b, int total) {
    if (b <= a) return;
    float mean[NCEP] = {0};
    for (int i = a; i < b; ++i) for (int c = 0; c < NCEP; ++c) mean[c] += x[i][c];
    for (int c = 0; c < NCEP; ++c) mean[c] /= (b - a);
    for (int i = 0; i < total; ++i) for (int c = 0; c < NCEP; ++c) x[i][c] -= mean[c];
}

// Tramas con voz: energia a menos de 30 dB del maximo
void speechSpan(const float* e, int n, int& a, int& b) {
    float mx = -1e9f;
    for (int i = 0; i < n; ++i) mx = fmaxf(mx, e[i]);
    a = 0; b = n;
    while (a < n && e[a] < mx - 30.f) ++a;
    while (b > a && e[b - 1] < mx - 30.f) --b;
}

inline float dist(const float* a, const float* b) {
    float s = 0;
    for (int c = 0; c < NCEP; ++c) { const float d = a[c] - b[c]; s += d * d; }
    return sqrtf(s);
}

// DTW de subsecuencia: la plantilla entera dentro de la frase, empezando en
// [0, startWin) y terminando donde sea. Devuelve coste medio por paso.
float dtw(const Tpl& t, float (*u)[NCEP], int nu, int startWin, int& endFrame) {
    static float Dp[UMAXF], Dc[UMAXF];
    static uint16_t Lp[UMAXF], Lc[UMAXF];
    const float INF = 1e30f;
    for (int j = 0; j < nu; ++j) {
        Dp[j] = j < startWin ? dist(t.f[0], u[j]) : INF;
        Lp[j] = 1;
    }
    for (int i = 1; i < t.frames; ++i) {
        for (int j = 0; j < nu; ++j) {
            const float d = dist(t.f[i], u[j]);
            float best = Dp[j]; uint16_t L = Lp[j];                         // (i-1, j)
            if (j > 0 && Dp[j - 1] <= best) { best = Dp[j - 1]; L = Lp[j - 1]; }   // (i-1, j-1)
            if (j > 0 && Dc[j - 1] < best)  { best = Dc[j - 1]; L = Lc[j - 1]; }   // (i, j-1)
            Dc[j] = best >= INF ? INF : best + d;
            Lc[j] = L + 1;
        }
        memcpy(Dp, Dc, sizeof(float) * nu);
        memcpy(Lp, Lc, sizeof(uint16_t) * nu);
    }
    float bestS = INF; endFrame = 0;
    for (int j = 0; j < nu; ++j) {
        if (Dp[j] >= INF) continue;
        const float s = Dp[j] / Lp[j];
        if (s < bestS) { bestS = s; endFrame = j; }
    }
    return bestS;
}

void recomputeThreshold() {
    if (nT < 2) { thr = 0; return; }
    float sum = 0, sq = 0; int n = 0;
    float (*u)[NCEP] = W->tu;
    for (int a = 0; a < nT; ++a) {
        memcpy(u, tpls[a].f, sizeof(float) * NCEP * tpls[a].frames);
        for (int b = 0; b < nT; ++b) {
            if (a == b) continue;
            int e;
            const float s = dtw(tpls[b], u, tpls[a].frames, 8, e);
            if (s < 1e29f) { sum += s; sq += s * s; ++n; }
        }
    }
    if (!n) { thr = 0; return; }
    const float mean = sum / n, sd = sqrtf(fmaxf(0.f, sq / n - mean * mean));
    thr = (mean + 1.5f * sd) * 1.15f * KWS_SENSITIVITY;
    Serial.printf("[KWS] umbral %.2f (media entre ejemplos %.2f, desv %.2f, %d pares)\n", thr, mean, sd, n);
}

}  // namespace

namespace kws {

bool begin() {
    tpls = (Tpl*)heap_caps_calloc(MAX_TEMPLATES, sizeof(Tpl), MALLOC_CAP_SPIRAM);
    W    = (Work*)heap_caps_calloc(1, sizeof(Work), MALLOC_CAP_SPIRAM);
    if (!tpls || !W) return false;
    fsOk = LittleFS.begin(true, "/littlefs", 5, "spiffs");
    if (!fsOk) { Serial.println(F("[KWS] ERROR: no se pudo montar LittleFS")); return false; }
    File f = LittleFS.open(FILE_PATH, "r");
    if (f) {
        uint32_t magic = 0; int n = 0;
        f.read((uint8_t*)&magic, 4); f.read((uint8_t*)&n, 4); f.read((uint8_t*)&thr, 4);
        if (magic == MAGIC && n > 0 && n <= MAX_TEMPLATES) {
            for (int i = 0; i < n; ++i) f.read((uint8_t*)&tpls[i], sizeof(Tpl));
            nT = n;
        }
        f.close();
    }
    Serial.printf("[KWS] %d ejemplos de \"Jivo\" guardados%s\n", nT, nT ? "" : " (ensename mi nombre: tecla e o 4 palmadas)");
    return true;
}

int count() { return nT; }
float threshold() { return thr; }

bool enroll(const int16_t* pcm, size_t n) {
    float (*x)[NCEP] = W->u; float* e = W->e;
    const int nf = features(pcm, n, UMAXF, x, e);
    int a, b;
    speechSpan(e, nf, a, b);
    const int len = b - a;
    if (len < 15 || len > TMAXF) {
        Serial.printf("[KWS] ejemplo descartado (%d ms de voz; se espera 0.15-1.1 s)\n", len * 10);
        return false;
    }
    cmn(x, a, b, nf);
    Tpl& t = tpls[nT < MAX_TEMPLATES ? nT : MAX_TEMPLATES - 1];   // lleno: reemplaza el ultimo
    t.frames = len;
    memcpy(t.f, x[a], sizeof(float) * NCEP * len);
    if (nT < MAX_TEMPLATES) ++nT;
    Serial.printf("[KWS] ejemplo %d guardado (%d ms)\n", nT, len * 10);
    return true;
}

bool save() {
    recomputeThreshold();
    if (!fsOk) return false;
    File f = LittleFS.open(FILE_PATH, "w");
    if (!f) return false;
    f.write((const uint8_t*)&MAGIC, 4); f.write((const uint8_t*)&nT, 4); f.write((const uint8_t*)&thr, 4);
    for (int i = 0; i < nT; ++i) f.write((const uint8_t*)&tpls[i], sizeof(Tpl));
    f.close();
    return true;
}

void clear() {
    nT = 0; thr = 0;
    if (fsOk) LittleFS.remove(FILE_PATH);
    Serial.println(F("[KWS] ejemplos borrados"));
}

bool match(const int16_t* pcm, size_t n, float& score, size_t& endSample) {
    score = 1e30f; endSample = 0;
    if (nT < 2 || thr <= 0) return false;
    float (*u)[NCEP] = W->u; float* e = W->e;
    const int nf = features(pcm, n, UMAXF, u, e);
    int a, b;
    speechSpan(e, nf, a, b);
    // Media cepstral sobre el primer segundo de voz (donde esta "Jivo")
    cmn(u, a, a + 100 < b ? a + 100 : b, nf);
    const int startWin = a + 25 < nf ? a + 25 : nf;
    int bestEnd = 0;
    for (int i = 0; i < nT; ++i) {
        int endF;
        const float s = dtw(tpls[i], u, nf, startWin, endF);
        if (s < score) { score = s; bestEnd = endF; }
    }
    endSample = (size_t)bestEnd * HOP + FRAME;
    return score <= thr;
}

}  // namespace kws
