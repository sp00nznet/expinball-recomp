/* blit.h - runs the drawing code the game writes for itself (blit.c): the host's dos32_code_at. */
#pragma once
#include <stdint.h>
void (*blit_code_at(uint32_t va))(void);
