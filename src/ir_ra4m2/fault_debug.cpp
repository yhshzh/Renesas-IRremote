#include <stdint.h>

extern "C"
{
volatile uint32_t g_fault_exc_return = 0U;
volatile uint32_t g_fault_active_exception = 0U;
volatile uint32_t g_fault_stacked_r0 = 0U;
volatile uint32_t g_fault_stacked_r1 = 0U;
volatile uint32_t g_fault_stacked_r2 = 0U;
volatile uint32_t g_fault_stacked_r3 = 0U;
volatile uint32_t g_fault_stacked_r12 = 0U;
volatile uint32_t g_fault_stacked_lr = 0U;
volatile uint32_t g_fault_stacked_pc = 0U;
volatile uint32_t g_fault_stacked_xpsr = 0U;
volatile uint32_t g_fault_cfsr = 0U;
volatile uint32_t g_fault_hfsr = 0U;
volatile uint32_t g_fault_dfsr = 0U;
volatile uint32_t g_fault_bfar = 0U;
volatile uint32_t g_fault_mmfar = 0U;

void hard_fault_handler_c(uint32_t *stack, uint32_t exc_return);
void HardFault_Handler(void);

void hard_fault_handler_c(uint32_t *stack, uint32_t exc_return)
{
    uint32_t ipsr = 0U;
    __asm volatile ("mrs %0, ipsr" : "=r" (ipsr));

    g_fault_exc_return = exc_return;
    g_fault_active_exception = ipsr;

    if (0U != reinterpret_cast<uint32_t>(stack))
    {
        g_fault_stacked_r0 = stack[0];
        g_fault_stacked_r1 = stack[1];
        g_fault_stacked_r2 = stack[2];
        g_fault_stacked_r3 = stack[3];
        g_fault_stacked_r12 = stack[4];
        g_fault_stacked_lr = stack[5];
        g_fault_stacked_pc = stack[6];
        g_fault_stacked_xpsr = stack[7];
    }

    g_fault_cfsr = *reinterpret_cast<volatile uint32_t *>(0xE000ED28UL);
    g_fault_hfsr = *reinterpret_cast<volatile uint32_t *>(0xE000ED2CUL);
    g_fault_dfsr = *reinterpret_cast<volatile uint32_t *>(0xE000ED30UL);
    g_fault_mmfar = *reinterpret_cast<volatile uint32_t *>(0xE000ED34UL);
    g_fault_bfar = *reinterpret_cast<volatile uint32_t *>(0xE000ED38UL);

    __asm volatile ("bkpt #0");
    while (true)
    {
    }
}

__attribute__((naked)) void HardFault_Handler(void)
{
    __asm volatile (
        "tst lr, #4                    \n"
        "ite eq                        \n"
        "mrseq r0, msp                 \n"
        "mrsne r0, psp                 \n"
        "mov r1, lr                    \n"
        "b hard_fault_handler_c        \n");
}
}
