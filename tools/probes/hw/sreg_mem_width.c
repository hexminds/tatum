/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stdio.h>
#include <string.h>

void probe8c_mem_none(unsigned char *p);
void probe8c_mem_66(unsigned char *p);
void probe8c_mem_rexw(unsigned char *p);
unsigned long long probe8c_reg_none(void);
unsigned long long probe8c_reg_66(void);
unsigned long long probe8c_reg_rexw(void);

static void run_mem(const char *name, void (*fn)(unsigned char *))
{
    unsigned char buf[16];
    memset(buf, 0xFF, sizeof(buf));
    fn(buf);
    printf("%-12s ->", name);
    for (int i = 0; i < 8; i++) printf(" %02X", buf[i]);
    printf("\n");
}

int main(void)
{
    run_mem("8C 00", probe8c_mem_none);
    run_mem("66 8C 00", probe8c_mem_66);
    run_mem("48 8C 00", probe8c_mem_rexw);
    printf("%-12s -> %016llX\n", "8C C0", probe8c_reg_none());
    printf("%-12s -> %016llX\n", "66 8C C0", probe8c_reg_66());
    printf("%-12s -> %016llX\n", "48 8C C0", probe8c_reg_rexw());
    return 0;
}
