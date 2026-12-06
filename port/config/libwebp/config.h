/*
 * config.h - libwebp build configuration for the legacy-Windows port.
 *
 * Compiling with HAVE_CONFIG_H makes libwebp enable only the features
 * named here, and none are: the port builds the plain C sources in
 * libwebp/c, which have no SSE2/SSE4.1/AVX2/NEON variants. Without it,
 * libwebp's dsp/cpu.h turns on the SSE2 and SSE4.1 dispatch for Visual
 * C++ after 2003 on x86 and x64, and the link then lacks those functions.
 */
