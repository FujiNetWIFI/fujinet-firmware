/* zx_inline.h -- core1 serves a bus cycle without a call (checksram --no-calls), and
 * compilers differ on what they inline, so everything on its path is forced inline. */
#ifndef ZX_INLINE_H
#define ZX_INLINE_H

#if defined(__GNUC__)
#define ZX_INLINE static inline __attribute__((always_inline))
#else
#define ZX_INLINE static inline
#endif

#endif /* ZX_INLINE_H */
