/*
 * draw_block (0x0801741C) 入口拦截跳板
 *
 * 原厂序言：
 *   0x0801741C  push {r4, lr}    (0xB510)
 *   0x0801741E  sub  sp, #24     (0xB086)
 * 共 4 字节，恰好放一条 b.w draw_block_hook。
 *
 * 原厂 UI 已彻底移除：所有 draw_block 调用都交给 phos_ui_draw_block，
 * 不论页面/图元 id 均不再恢复执行原厂绘制。
 */
    .syntax unified
    .cpu cortex-m4
    .thumb

    .section .text.draw_block_hook, "ax", %progbits
    .global draw_block_hook
    .type   draw_block_hook, %function
    .thumb_func
draw_block_hook:
    push    {r4, lr}
    bl      phos_ui_draw_block
    pop     {r4, pc}
    .size   draw_block_hook, . - draw_block_hook
