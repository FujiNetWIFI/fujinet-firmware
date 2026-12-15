#ifndef YCC_H
#define YCC_H

// Single precision throughout: the ESP32 FPU has no double.
struct YCC
{ float lum, chromaB, chromaR; };

inline YCC to_ycc(float red, float grn, float blu)
{
    float lum = 0.299f * red + 0.587f * grn + 0.114f * blu;
    return {lum, (blu - lum) * 0.564f, (red - lum) * 0.713f};
}

// Squared distance, with the chroma terms weighted.
inline float ycc_dist2(const YCC &lhs, const YCC &rhs, float chroma)
{
    float dLum = lhs.lum - rhs.lum, dChromaB = lhs.chromaB - rhs.chromaB,
          dChromaR = lhs.chromaR - rhs.chromaR;
    return dLum * dLum + chroma * (dChromaB * dChromaB + dChromaR * dChromaR);
}

inline float clamp_float(float val, float low, float high)
{ return val < low ? low : (val > high ? high : val); }

#endif // YCC_H
