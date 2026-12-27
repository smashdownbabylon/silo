/* SILO: its page on the MPC Sample (320 x 218 in Melodee), drawn and worked without the XL's overlay. Three parameters at
 * a time on the pots K1-K3; the wheel goes through the groups of three, -/+ through the sections. The host side (VST2,
 * sample_screen.h) is silo_vst2_entry.c. Everything here runs on the host's screen thread.
 * Copyright (c) 2026 helmz.stu, MIT License. */
#pragma once
#include <stdint.h>
#include "silo.h"
#include "silo_gfx.h"

typedef struct small small_t;
/* set: a parameter's new plain value, handed to the engine the way the host's calls are (under the wrapper's lock) */
small_t *small_new(silo_t *e, void (*set)(void *ctx, int param, float v), void *ctx);
void small_free(small_t *s);

enum { SMALL_WHEEL, SMALL_PUSH, SMALL_STEP };
int small_input(small_t *s, int kind, int value, int shift);   /* 1 = used */
int small_param(const small_t *s, int k);                      /* what pot k (0..2) turns, -1 nothing */
void small_touched(small_t *s, int param);                     /* a pot turned it: it gets the outline */
int small_moving(const small_t *s);                            /* 1: the picture moves by itself, draw often */
/* pots: where each sits (0..127, -1 unknown); live: 1 when it drives its value. 0 = nothing changed, nothing drawn */
int small_draw(small_t *s, g_canvas_t *c, const int16_t pots[3], const uint8_t live[3], int all);
