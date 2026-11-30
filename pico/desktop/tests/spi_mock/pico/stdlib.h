/* SPDX-License-Identifier: GPL-3.0-only */
#include <stdbool.h>
#include <stdint.h>
#define GPIO_OUT 1
#define GPIO_FUNC_SPI 1
void gpio_init(unsigned);
void gpio_put(unsigned, bool);
void gpio_set_dir(unsigned, bool);
void gpio_set_function(unsigned, unsigned);
void gpio_pull_up(unsigned);
void sleep_ms(unsigned);
uint32_t time_us_32(void);
