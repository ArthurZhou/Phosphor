/*
 * push_band 与 clear_screen 快速突发替换跳板
 *
 * 1. fast_lcd_hook @ 0x08008E98（替换 movs r0,#0 / str r0,[sp,#4]，4B）
 *    调用 fast_push_pixels() 后直跳 0x08008EDA（add sp,#8 / pop {r7,pc}）。
 *
 * 2. fast_clear_hook @ 0x0801140C（替换 str r4,[sp,#8] / b #-2，4B）
 *    调用 fast_clear_pixels() 后直跳 0x0801142C（add sp,#16 / pop {r4,pc}）。
 */
    .syntax unified
    .cpu cortex-m4
    .thumb

    .section .text.fast_lcd_hook, "ax", %progbits
    .global fast_lcd_hook
    .type   fast_lcd_hook, %function
    .thumb_func
fast_lcd_hook:
    bl      fast_push_pixels
    b.w     push_epilogue
    .size   fast_lcd_hook, . - fast_lcd_hook

    .section .text.fast_clear_hook, "ax", %progbits
    .global fast_clear_hook
    .type   fast_clear_hook, %function
    .thumb_func
fast_clear_hook:
    bl      fast_clear_pixels
    b.w     clear_epilogue
    .size   fast_clear_hook, . - fast_clear_hook
