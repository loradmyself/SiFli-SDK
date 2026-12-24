/*
 * SPDX-FileCopyrightText: 2026 SiFli Technologies(Nanjing) Co., Ltd
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "bsp_board.h"
#include "aw9523.h"

#ifdef BSP_USING_RTTHREAD
    #include <rtthread.h>
    #define DBG_TAG "bprt.lcd"
    #define DBG_LVL DBG_ERROR
    #include <rtdbg.h>
#else
    #define LOG_E(...) ((void)0)
#endif

#define LCD_STANDBY_GPIO_PIN 53

#ifdef BSP_LCDC_USING_DDR_QADSPI
    #define LCD_DATA_DRIVE PIN_DS_12MA
#else
    #define LCD_DATA_DRIVE PIN_DS_8MA
#endif

static int set_reset_pin(uint8_t pin, uint8_t level)
{
    if (aw9523_init() != 0 || aw9523_set_pin(pin, level) != 0)
    {
        LOG_E("AW9523 reset pin 0x%02x write failed, level %u", pin, level);
        return -1;
    }
    return 0;
}

void BSP_LCD_Reset(uint8_t high1_low0)
{
    set_reset_pin(AW9523_PIN_LCD_RST, high1_low0);
}

void BSP_LCD_PowerDown(void)
{
    BSP_LCD_Reset(0);
}

static bool set_qspi_pin(int pad, pin_function func,
                         PIN_DrivingStrengthTypeDef drive)
{
    return HAL_PIN_Set(pad, func, PIN_NOPULL, 1) == 0 &&
           HAL_PIN_SetDS(pad, drive) == HAL_OK;
}

void BSP_LCD_PowerUp(void)
{
#ifdef BSP_USING_DCMI
    /* DVP and the QSPI adapter share PA32, PA33 and PA45. */
    BSP_CAMERA_PowerDown();
#endif

    /* The SF32LB58 adapter routes LCD_RST through FPC pin 40 to AW9523 P1_7. */
    if (!set_qspi_pin(PAD_PA39, LCDC1_MATRIX_SPI_DIO0, LCD_DATA_DRIVE) ||
        !set_qspi_pin(PAD_PA38, LCDC1_MATRIX_SPI_DIO1, LCD_DATA_DRIVE) ||
        !set_qspi_pin(PAD_PA37, LCDC1_MATRIX_SPI_DIO2, LCD_DATA_DRIVE) ||
        !set_qspi_pin(PAD_PA32, LCDC1_MATRIX_SPI_DIO3, LCD_DATA_DRIVE) ||
        !set_qspi_pin(PAD_PA33, LCDC1_MATRIX_SPI_CLK, PIN_DS_12MA) ||
        HAL_PIN_Set(PAD_PA31, LCDC1_MATRIX_SPI_CS, PIN_NOPULL, 1) != 0 ||
        HAL_PIN_Set(PAD_PA30, LCDC1_MATRIX_SPI_TE, PIN_NOPULL, 1) != 0 ||
        HAL_PIN_Set(PAD_PA45, GPTIM2_CH2, PIN_NOPULL, 1) != 0 ||
        HAL_PIN_Set(PAD_PA00 + LCD_STANDBY_GPIO_PIN,
                    GPIO_A0 + LCD_STANDBY_GPIO_PIN, PIN_NOPULL, 1) != 0)
    {
        LOG_E("QSPI LCD pin configuration failed");
        return;
    }

    BSP_GPIO_Set(LCD_STANDBY_GPIO_PIN, 1, 1);
    if (set_reset_pin(AW9523_PIN_LCD_RST, 0) != 0)
    {
        return;
    }
    HAL_RCC_HCPU_ClockSelect(RCC_CLK_MOD_LCDC, RCC_CLK_LCDC_SYSCLK);
    BSP_LCD_Reset(1);
}

void BSP_TP_Reset(uint8_t high1_low0)
{
    set_reset_pin(AW9523_PIN_CTP_RST, high1_low0);
}

void BSP_TP_PowerUp(void)
{
    if (set_reset_pin(AW9523_PIN_CTP_RST, 1) != 0)
    {
        return;
    }
    if (HAL_PIN_Set(PAD_PA00 + TOUCH_IRQ_PIN, GPIO_A0 + TOUCH_IRQ_PIN,
                    PIN_PULLUP, 1) != 0)
    {
        LOG_E("Touch IRQ pin configuration failed");
    }
}

void BSP_TP_PowerDown(void)
{
    BSP_TP_Reset(0);
    if (HAL_PIN_Set(PAD_PA00 + TOUCH_IRQ_PIN, GPIO_A0 + TOUCH_IRQ_PIN,
                    PIN_NOPULL, 1) != 0)
    {
        LOG_E("Touch IRQ pin release failed");
    }
}
