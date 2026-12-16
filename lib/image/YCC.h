#ifndef YCC_H
#define YCC_H

#include <cmath>
#include <cstdint>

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

inline uint8_t clamp8(float val)
{
    float rounded = floorf(val + 0.5f);
    return rounded < 0 ? 0 : (rounded > 255 ? 255 : static_cast<uint8_t>(rounded));
}

inline uint8_t clamp_to_byte(int val)
{ return static_cast<uint8_t>(val < 0 ? 0 : (val > 255 ? 255 : val)); }

// Fixed-point BT.601 YCbCr to RGB; writes 3 bytes.
inline void ycbcr_to_rgb(int luma, int chromaBlueSample, int chromaRedSample, uint8_t *rgb)
{
    int chromaBlue = chromaBlueSample - 128;
    int chromaRed = chromaRedSample - 128;
    rgb[0] = clamp_to_byte(luma + ((91881 * chromaRed + 32768) >> 16));
    rgb[1] = clamp_to_byte(luma + ((-22554 * chromaBlue - 46802 * chromaRed + 32768) >> 16));
    rgb[2] = clamp_to_byte(luma + ((116130 * chromaBlue + 32768) >> 16));
}

#endif // YCC_H
