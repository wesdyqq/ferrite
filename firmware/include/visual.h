#pragma once
// The visual subsystem, compiled from visual/src by compiler/llvm/visual.py. Each slice is a
// pointer and its length in elements; every contract is proved in visual/proofs.

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

void rt_fill_rect(uint16_t *px, size_t px_len, int32_t top, size_t rows,
                  int32_t x, int32_t y, int32_t w, int32_t h, uint16_t color);
void rt_xor_rect(uint16_t *px, size_t px_len, int32_t top, size_t rows,
                 int32_t x, int32_t y, int32_t w, int32_t h, uint16_t mask);
uint32_t rt_text(uint16_t *px, size_t px_len, int32_t top, int32_t x, int32_t y, int32_t end,
                 int32_t w, uint16_t color, const uint8_t *s, size_t s_len,
                 const uint8_t *mono8, size_t mono8_len, const uint8_t *mono10, size_t mono10_len,
                 const uint8_t *mono12, size_t mono12_len, const uint16_t *atlas, size_t atlas_len,
                 int32_t scroll, bool scrolling, uint32_t *pending, size_t pending_len);
int32_t rt_label_width(const uint8_t *s, size_t s_len, int32_t w);
void rt_advance(int16_t *pcm, size_t pcm_len, int32_t *state, size_t state_len,
                int16_t *wave, size_t wave_len, uint32_t elapsed);
int32_t rt_marquee_offset(int32_t distance, uint32_t age);
int32_t rt_smoothstep(int32_t t);
uint32_t rt_phase(uint32_t age,uint32_t duration);
void rt_tile(uint16_t *dst,size_t n,const uint16_t *src,size_t len,size_t tile);
uint32_t rt_reel_ms(bool opening,uint32_t gap);
int32_t rt_label_fade(bool opening,uint32_t phase);
uint32_t rt_log_index(uint32_t age,uint32_t count,uint32_t duration);
size_t rt_sleeve_size(int32_t dy,uint32_t phase,int32_t delay);
void rt_sleeve(uint16_t *px,size_t len,const uint16_t *src,size_t count,int32_t top,int32_t y,size_t size);
int32_t rt_mix(int32_t from, int32_t to, int32_t m);
int32_t rt_spline(int32_t a, int32_t b, int32_t j, int32_t step);
void rt_wave_rows(uint16_t *px, size_t px_len, int32_t top, size_t rows,
                  const int16_t *wave, size_t wave_len, int32_t wave_top, int32_t height);
void rt_distances(uint8_t *field, size_t field_len);
void rt_boot_light(uint8_t *light, size_t light_len, uint32_t age, uint32_t boot_ms);
void rt_boot_rows(uint16_t *px, size_t px_len, uint32_t y0, size_t rows,
                  const uint8_t *field, size_t field_len, const uint8_t *light, size_t light_len);
void rt_eye(uint8_t *spans, size_t spans_len);
uint32_t rt_changed_rows(uint32_t *hashes, size_t hashes_len, int32_t y,
                         const uint16_t *px, size_t px_len, size_t rows);
