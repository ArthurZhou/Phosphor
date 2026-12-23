/*
 * Phosphor 固件主循环钩子（R39：全新 Phosphor 主界面 + 零闪烁呼吸状态点）
 */
#include <stdint.h>

#define ORIG_TASK  0x08008EE0u

void usb_poll(void);
void phosphor_param_poll(void);

__attribute__((section(".text.hook")))
void hook(void)
{
    usb_poll();
    ((void (*)(void))(ORIG_TASK | 1u))();
    phosphor_param_poll();
}
