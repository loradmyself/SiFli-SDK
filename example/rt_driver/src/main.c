/*
 * SPDX-FileCopyrightText: 2021-2021 SiFli Technologies(Nanjing) Co., Ltd
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <rtthread.h>
#include <rtdevice.h>
#include <board.h>
#include <string.h>

#ifdef BSP_USING_TOUCHD
    #include "drv_touch.h"
#endif
#include "mem_section.h"

#if defined(LCD_USING_EPD_B082A05)
/* Full-screen 1216x684 4bpp gray test images for EPD waveform verification. */
#include "epd_test_images.h"

/*
    Expand a 4bpp gray image (0=black, 15=white, two pixels per byte, MSB = left
    pixel) into the framebuffer in the LCD pixel format.
*/
static void draw_gray4_image(uint8_t *buf, uint32_t width, uint32_t height,
                             uint16_t cf, const uint8_t *img)
{
    uint32_t i, j;

    if (RTGRAPHIC_PIXEL_FORMAT_RGB888 == cf)
    {
        for (i = 0; i < height; i++)
        {
            const uint8_t *p_line = img + (width / 2) * i;
            for (j = 0; j < width; j += 2)
            {
                uint8_t g0 = (p_line[j / 2] >> 4) & 0x0F;
                uint8_t g1 = p_line[j / 2] & 0x0F;
                uint8_t c0 = g0 * 17;
                uint8_t c1 = g1 * 17;
                *buf++ = c0; *(buf++) = c0; *(buf++) = c0; /* B */
                *buf++ = c1; *(buf++) = c1; *(buf++) = c1; /* B */
            }
        }
    }
    else if (RTGRAPHIC_PIXEL_FORMAT_RGB565 == cf)
    {
        for (i = 0; i < height; i++)
        {
            const uint8_t *p_line = img + (width / 2) * i;
            for (j = 0; j < width; j += 2)
            {
                uint8_t g0 = (p_line[j / 2] >> 4) & 0x0F;
                uint8_t g1 = p_line[j / 2] & 0x0F;
                uint8_t c0 = g0 * 17;
                uint8_t c1 = g1 * 17;
                uint16_t r565_0 = (uint16_t)(((c0 >> 3) << 11) | ((c0 >> 2) << 5) | (c0 >> 3));
                uint16_t r565_1 = (uint16_t)(((c1 >> 3) << 11) | ((c1 >> 2) << 5) | (c1 >> 3));
                *buf++ = (uint8_t)(r565_0 & 0xFF);
                *buf++ = (uint8_t)(r565_0 >> 8);
                *buf++ = (uint8_t)(r565_1 & 0xFF);
                *buf++ = (uint8_t)(r565_1 >> 8);
            }
        }
    }
    else
    {
        RT_ASSERT(0);
    }
}
#endif /* LCD_USING_EPD_B082A05 */

#if defined(LCD_USING_EPD_B082A05) && defined(BSP_USING_KEY1)
/* KEY1 (PA34, active high): press to show next EPD test image. */
static struct rt_semaphore key1_sema;

static void key1_irq_cb(void *args)
{
    rt_sem_release(&key1_sema);
}

static void key1_init(void)
{
    /* PA34 func -> GPIO_A34, board.conf: BSP_KEY1_PIN=34, active high */
    HAL_PIN_Set(PAD_PA34, GPIO_A34, PIN_NOPULL, 1);
    HAL_PIN_SetMode(PAD_PA34, 1, PIN_DIGITAL_IO_NORMAL);

    rt_sem_init(&key1_sema, "key1", 0, RT_IPC_FLAG_FIFO);
    rt_pin_mode(BSP_KEY1_PIN, PIN_MODE_INPUT);
    rt_pin_attach_irq(BSP_KEY1_PIN, PIN_IRQ_MODE_RISING, key1_irq_cb, RT_NULL);
    rt_pin_irq_enable(BSP_KEY1_PIN, PIN_IRQ_ENABLE);
    rt_kprintf("KEY1 (PA%d) ready for EPD image switch\n", BSP_KEY1_PIN);
}
#endif /* LCD_USING_EPD_B082A05 && BSP_USING_KEY1 */

/* The BPRT QSPI adapter uses PA53 for standby, driven by BSP_LCD_PowerUp(). */
#if !defined(BSP_USING_BOARD_SF32BPRTYB3N6) || !defined(BSP_LCDC_USING_QADSPI)
    /*
        GOHI RGB 50PIN panel (U8) pin46 STBYBIN, active high:
        pull PA43 high to exit panel standby before LCD init.
    */
    #define BSP_LCD_STBYB_PORT hwp_gpio1
    #define BSP_LCD_STBYB_PIN 43 /* PA43, pin id starting from 0 */

static void lcd_stbyb_init(void)
{
    GPIO_InitTypeDef GPIO_InitStruct;

    /* PA43 func -> GPIO_A43 (PA39~PA43 are free GPIOs in QADSPI mode) */
    HAL_PIN_Set(PAD_PA43, GPIO_A43, PIN_NOPULL, 1);

    GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT;
    GPIO_InitStruct.Pin = BSP_LCD_STBYB_PIN;
    GPIO_InitStruct.Pull = GPIO_NOPULL;
    HAL_GPIO_Init(BSP_LCD_STBYB_PORT, &GPIO_InitStruct);

    HAL_GPIO_WritePin(BSP_LCD_STBYB_PORT, BSP_LCD_STBYB_PIN, GPIO_PIN_SET); // STBYB high
    rt_kprintf("PA43 (LCD STBYB) set high\n");
}
#endif

#ifdef BSP_USING_TOUCHD
static struct rt_semaphore tp_sema;

static rt_err_t tp_rx_indicate(rt_device_t dev, rt_size_t size)
{
    rt_sem_release(&tp_sema);
    return RT_EOK;
}

static void touch_read_task(void *parameter)
{
    rt_device_t touch_device = parameter;
    if (touch_device)
    {
        /*Open touch device*/
        if (RT_EOK == rt_device_open(touch_device, RT_DEVICE_FLAG_RDONLY))
        {
            /*Setup rx indicate callback and semaphore*/
            rt_sem_init(&tp_sema, "tpsem", 0, RT_IPC_FLAG_FIFO);
            rt_device_set_rx_indicate(touch_device, tp_rx_indicate);

            while (1)
            {
                struct touch_message touch_data;

                /*Wait touch indication*/
                rt_sem_take(&tp_sema, RT_WAITING_FOREVER);

                /*Read touch point data*/
                rt_device_read(touch_device, 0, &touch_data, 1);

                if (TOUCH_EVENT_DOWN == touch_data.event)
                    rt_kprintf("Touch down [%d,%d]\r\n", touch_data.x, touch_data.y);
                else
                    rt_kprintf("Touch up   [%d,%d]\r\n", touch_data.x, touch_data.y);
            }
        }
        else
        {
            rt_kprintf("Touch open error!\n");
        }
    }
}

#endif

static uint8_t get_pixel_size(uint16_t color_format)
{
    uint8_t pixel_size;

    if (RTGRAPHIC_PIXEL_FORMAT_RGB332 == color_format)
    {
        pixel_size = 1;
    }
    else if (RTGRAPHIC_PIXEL_FORMAT_RGB565 == color_format)
    {
        pixel_size = 2;
    }
    else if (RTGRAPHIC_PIXEL_FORMAT_RGB888 == color_format)
    {
        pixel_size = 3;
    }
    else
    {
        pixel_size = 0;
    }

    return pixel_size;
}

static uint32_t make_color(uint16_t cf, uint32_t rgb888)
{
    uint8_t r, g, b;

    r = (rgb888 >> 16) & 0xFF;
    g = (rgb888 >> 8) & 0xFF;
    b = (rgb888 >> 0) & 0xFF;

    switch (cf)
    {
    case RTGRAPHIC_PIXEL_FORMAT_RGB332:
        return (((r & 0xE0) >> 0) | ((g & 0xE0) >> 3) | ((b & 0xC0) >> 6));
    case RTGRAPHIC_PIXEL_FORMAT_RGB565:
        return ((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | (((b) & 0xF8) >> 3));
    case RTGRAPHIC_PIXEL_FORMAT_RGB666:
        return ((((r) & 0xFC) << 10) | (((g) & 0xFC) << 4) | (((b) & 0xFC) >> 2));
    case RTGRAPHIC_PIXEL_FORMAT_RGB888:
        return ((((r) & 0xFF) << 16) | (((g) & 0xFF) << 8) | ((b) & 0xFF));

    default:
        return 0;
    }
}

static void fill_color(uint8_t *buf, uint32_t width, uint32_t height,
                       uint16_t cf, uint32_t ARGB8888)
{
    uint8_t pixel_size = get_pixel_size(cf);

    uint32_t i, j, k, c;
    c = make_color(cf, ARGB8888);
    for (i = 0; i < height; i++)
    {
        for (j = 0; j < width; j++)
        {
            for (k = 0; k < pixel_size; k++)
            {
                *buf++ = (c >> (k << 3)) & 0xFF;
            }
        }
    }
}

/*
        |<-------------  buffer width --------------------->|
---      0x00000001   0x00000002  0x00000003  ....  0x000000FF
^       0x00000001   0x00000002  0x00000003  ....  0x000000FF
|       0x00000001   0x00000002  0x00000003  ....  0x000000FF
buffer   0x00000001   0x00000002  0x00000003  ....  0x000000FF
height   0x00000001   0x00000002  0x00000003  ....  0x000000FF
 |      0x00000001   0x00000002  0x00000003  ....  0x000000FF
 |      0x00000001   0x00000002  0x00000003  ....  0x000000FF
 v      0x00000001   0x00000002  0x00000003  ....  0x000000FF
----     0x00000001   0x00000002  0x00000003  ....  0x000000FF

*/
static void fill_hor_gradient_color(uint8_t *buf, uint32_t width, uint32_t height,
                                    uint16_t cf, uint32_t color)
{
    uint8_t pixel_size;
    uint8_t *buf_head = buf;

    pixel_size = get_pixel_size(cf);

    uint32_t i, j, k;
    for (i = 0; i < height; i++)
    {
        if (0 == i) //fill first line
        {
            for (j = 0; j < width; j++)
            {
                uint8_t r, g, b;
                uint32_t grad_color;

                r = ((color >> 16) & 0xFF) * j / width;
                g = ((color >> 8) & 0xFF) * j / width;
                b = ((color >> 0) & 0xFF) * j / width;

                grad_color = make_color(cf, (r << 16 | g << 8 | b));
                switch (cf)
                {
                case RTGRAPHIC_PIXEL_FORMAT_RGB332:
                    *(buf ++) = (uint8_t)((grad_color >> 0) & 0xFF);
                    break;
                case RTGRAPHIC_PIXEL_FORMAT_RGB565:
                    grad_color = grad_color & 0xFFDF; //Convert to RGB555 to make gradient more smooth.
                    *(buf ++) = (uint8_t)((grad_color >> 0) & 0xFF);
                    *(buf ++) = (uint8_t)((grad_color >> 8) & 0xFF);
                    break;

                case RTGRAPHIC_PIXEL_FORMAT_RGB888:
                    *(buf ++) = (uint8_t)((grad_color >> 0) & 0xFF);
                    *(buf ++) = (uint8_t)((grad_color >> 8) & 0xFF);
                    *(buf ++) = (uint8_t)((grad_color >> 16) & 0xFF);
                    break;
                default:
                    RT_ASSERT(0);
                    break;
                }
            }
        }
        else//copy to left lines
        {
            memcpy(buf, buf - width * pixel_size, width * pixel_size);
            buf += width * pixel_size;
        }
    }
}

/*
        |<-------------  buffer width --------------------->|
---        0x00000000      0x00000000      0x00000000       0x00000000
^          0x00010101      0x00010101      0x00010101       0x00010101
|          0x00020202      0x00020202      0x00020202       0x00020202
buffer     0x00030303      0x00030303      0x00030303       0x00030303
height           ....         ....         ....         ....
 |         0x00FFFFFF      0x00FFFFFF      0x00FFFFFF      0x00FFFFFF
 |         0x00000001      0x00000001      0x00000001      0x00000001
 |         0x00020202      0x00020202      0x00020202      0x00020202
 |         0x00030303      0x00030303      0x00030303      0x00030303
 |             ....      ....           ....              ....
 |         0x00FFFFFF      0x00FFFFFF      0x00FFFFFF      0x00FFFFFF
 v              ...          ...           ...                ...
----

*/
static void fill_ver_gradient_color(uint8_t *buf, uint32_t width, uint32_t height,
                                    uint16_t cf)
{
    uint8_t pixel_size;
    uint8_t *buf_head = buf;

    pixel_size = get_pixel_size(cf);

    uint32_t i, j;
    for (i = 0; i < height; i++)
    {
        uint8_t r, g, b;
        uint32_t grad_color;

        r = (uint8_t) i & 0xFF;
        g = r;
        b = r;

        grad_color = make_color(cf, (r << 16 | g << 8 | b));

        for (j = 0; j < width; j++)
        {
            switch (cf)
            {
            case RTGRAPHIC_PIXEL_FORMAT_RGB332:
                *(buf ++) = (uint8_t)((grad_color >> 0) & 0xFF);
                break;
            case RTGRAPHIC_PIXEL_FORMAT_RGB565:
                *(buf ++) = (uint8_t)((grad_color >> 0) & 0xFF);
                *(buf ++) = (uint8_t)((grad_color >> 8) & 0xFF);
                break;

            case RTGRAPHIC_PIXEL_FORMAT_RGB888:
                *(buf ++) = (uint8_t)((grad_color >> 0) & 0xFF);
                *(buf ++) = (uint8_t)((grad_color >> 8) & 0xFF);
                *(buf ++) = (uint8_t)((grad_color >> 16) & 0xFF);
                break;
            default:
                RT_ASSERT(0);
                break;
            }
        }
    }
}

static void fill_color_bar(uint8_t *buf, uint32_t width, uint32_t height, uint16_t cf)
{
    uint32_t i = 0;
    uint32_t line_height = height / 8;
    uint32_t offset = get_pixel_size(cf) * width * line_height;

    fill_hor_gradient_color(buf + offset * i, width, line_height, cf, 0xFFFFFF);
    i++;
    fill_hor_gradient_color(buf + offset * i, width, line_height, cf, 0x777777);
    i++;
    fill_hor_gradient_color(buf + offset * i, width, line_height, cf, 0xFF0000);
    i++;
    fill_hor_gradient_color(buf + offset * i, width, line_height, cf, 0x00FF00);
    i++;
    fill_hor_gradient_color(buf + offset * i, width, line_height, cf, 0x0000FF);
    i++;
    fill_hor_gradient_color(buf + offset * i, width, line_height, cf, 0x00FFFF);
    i++;
    fill_hor_gradient_color(buf + offset * i, width, line_height, cf, 0xFF00FF);
    i++;
    fill_hor_gradient_color(buf + offset * i, width, line_height, cf, 0xFFFF00);
    i++;
}

#ifdef BSP_USING_LCD
#define FB_WIDTH  LCD_HOR_RES_MAX
#define FB_HEIGHT LCD_VER_RES_MAX
/*
    Using RGB888 format framebuffer if there is PSRAM on board.
*/
#ifdef BSP_USING_PSRAM
    #define FB_COLOR_FORMAT RTGRAPHIC_PIXEL_FORMAT_RGB888
    #define FB_PIXEL_BYTES  3
#else
    #define FB_COLOR_FORMAT RTGRAPHIC_PIXEL_FORMAT_RGB565
    #define FB_PIXEL_BYTES  2
#endif
#define FB_TOTAL_BYTES (FB_WIDTH * FB_HEIGHT *FB_PIXEL_BYTES)

/*
    Define framebuffer for flushing LCD, using double framebuffer if LCD is ramless.
*/
L2_NON_RET_BSS_SECT_BEGIN(frambuf)
L2_NON_RET_BSS_SECT(frambuf, ALIGN(64) static uint8_t framebuffer1[FB_TOTAL_BYTES]);
#ifdef BSP_USING_RAMLESS_LCD
    L2_NON_RET_BSS_SECT(frambuf, ALIGN(64) static uint8_t framebuffer2[FB_TOTAL_BYTES]);
#endif /* BSP_USING_RAMLESS_LCD */
L2_NON_RET_BSS_SECT_END

static struct rt_semaphore lcd_sema;
static rt_err_t lcd_flush_done(rt_device_t dev, void *buffer)
{
    rt_sem_release(&lcd_sema);
    return RT_EOK;
}

static void lcd_refresh_task(void *parameter)
{
    /*
        Check macro values
    */
    RT_ASSERT(get_pixel_size(FB_COLOR_FORMAT) == FB_PIXEL_BYTES);

    /*
        Open LCD Device and get LCD infomation
    */
    rt_device_t lcd_device = (rt_device_t) parameter;
    if (rt_device_open(lcd_device, RT_DEVICE_OFLAG_RDWR) == RT_EOK)
    {
        struct rt_device_graphic_info info;
        if (rt_device_control(lcd_device, RTGRAPHIC_CTRL_GET_INFO, &info) == RT_EOK)
        {
            rt_kprintf("Lcd info w:%d, h%d, bits_per_pixel %d, draw_align:%d\r\n",
                       info.width, info.height, info.bits_per_pixel, info.draw_align);
        }
    }
    else
    {
        rt_kprintf("Lcd open error!\n");
        return;
    }

    /*
        Start Loop
    */
    uint8_t loop = 0;
    uint8_t *p_framebuffer = (uint8_t *)&framebuffer1[0];

    rt_sem_init(&lcd_sema, "lcdsem", 0, RT_IPC_FLAG_FIFO);

#if defined(LCD_USING_EPD_B082A05) && defined(BSP_USING_KEY1)
    /*
        EPD waveform verification mode:
        refresh a blank white frame at startup, then each KEY1 press
        shows the next image (first image is always "SIFLI").
    */
    key1_init();

    /*
        One-time panel state reset: the vendor GC16 waveform does NOT drive
        white->white pixels (drive code 0 for the whole waveform), so any
        residue whose framebuffer old-data says "white" can never be cleared.
        Forcing a full-black refresh (white->black is driven) followed by a
        full-white refresh (black->white is driven) re-aligns the real panel
        state with the driver's old-data, after which the waveform behaves
        normally. Remove this block once the panel is clean if unwanted.
    */
    fill_color(p_framebuffer, FB_WIDTH, FB_HEIGHT, FB_COLOR_FORMAT, 0x000000); // all black
    mpu_dcache_clean((uint32_t *)p_framebuffer, sizeof(framebuffer1));
    uint16_t fb_cf = FB_COLOR_FORMAT;
    rt_device_control(lcd_device, RTGRAPHIC_CTRL_SET_BUF_FORMAT, &fb_cf);
    rt_graphix_ops(lcd_device)->set_window(0, 0, FB_WIDTH - 1, FB_HEIGHT - 1);
    rt_device_set_tx_complete(lcd_device, lcd_flush_done);
    rt_graphix_ops(lcd_device)->draw_rect_async((const char *)p_framebuffer, 0, 0, FB_WIDTH - 1, FB_HEIGHT - 1);
    rt_sem_take(&lcd_sema, RT_WAITING_FOREVER);
    rt_kprintf("EPD all-black reset frame shown\n");

    fill_color(p_framebuffer, FB_WIDTH, FB_HEIGHT, FB_COLOR_FORMAT, 0xFFFFFF); // all white
    mpu_dcache_clean((uint32_t *)p_framebuffer, sizeof(framebuffer1));
    rt_graphix_ops(lcd_device)->set_window(0, 0, FB_WIDTH - 1, FB_HEIGHT - 1);
    rt_device_set_tx_complete(lcd_device, lcd_flush_done);
    rt_graphix_ops(lcd_device)->draw_rect_async((const char *)p_framebuffer, 0, 0, FB_WIDTH - 1, FB_HEIGHT - 1);
    rt_sem_take(&lcd_sema, RT_WAITING_FOREVER);
    rt_kprintf("EPD all-white reset frame shown\n");

    fill_color(p_framebuffer, FB_WIDTH, FB_HEIGHT, FB_COLOR_FORMAT, 0xFFFFFF); // blank
    mpu_dcache_clean((uint32_t *)p_framebuffer, sizeof(framebuffer1));
    rt_device_control(lcd_device, RTGRAPHIC_CTRL_SET_BUF_FORMAT, &fb_cf);
    rt_graphix_ops(lcd_device)->set_window(0, 0, FB_WIDTH - 1, FB_HEIGHT - 1);
    rt_device_set_tx_complete(lcd_device, lcd_flush_done);
    rt_graphix_ops(lcd_device)->draw_rect_async((const char *)p_framebuffer, 0, 0, FB_WIDTH - 1, FB_HEIGHT - 1);
    rt_sem_take(&lcd_sema, RT_WAITING_FOREVER);
    rt_kprintf("EPD blank frame shown, press KEY1 to switch image\n");

    loop = 0; /* 0 = SIFLI, 1 = SIFLI EPD */
    while (1)
    {
        if (0 == loop) draw_gray4_image(p_framebuffer, FB_WIDTH, FB_HEIGHT, FB_COLOR_FORMAT, g_image_sifli);     //"SIFLI"
        if (1 == loop) draw_gray4_image(p_framebuffer, FB_WIDTH, FB_HEIGHT, FB_COLOR_FORMAT, g_image_sifli_epd); //"SIFLI EPD"

        mpu_dcache_clean((uint32_t *)p_framebuffer, sizeof(framebuffer1));
        fb_cf = FB_COLOR_FORMAT;
        rt_device_control(lcd_device, RTGRAPHIC_CTRL_SET_BUF_FORMAT, &fb_cf);
        rt_graphix_ops(lcd_device)->set_window(0, 0, FB_WIDTH - 1, FB_HEIGHT - 1);
        rt_device_set_tx_complete(lcd_device, lcd_flush_done);
        rt_graphix_ops(lcd_device)->draw_rect_async((const char *)p_framebuffer, 0, 0, FB_WIDTH - 1, FB_HEIGHT - 1);
        rt_sem_take(&lcd_sema, RT_WAITING_FOREVER);

        rt_kprintf("EPD image %d shown, press KEY1 for next\n", loop);
        loop ^= 1;

        /* Wait for KEY1 press, with simple debounce: swallow extra IRQs while pressed. */
        rt_sem_take(&key1_sema, RT_WAITING_FOREVER);
        rt_thread_mdelay(30);
        while (1 == rt_pin_read(BSP_KEY1_PIN))
            rt_thread_mdelay(10);
        rt_thread_mdelay(30);
        /* drain any IRQs raised during the press */
        while (RT_EOK == rt_sem_take(&key1_sema, 0));
    }
#else
    while (1)
    {
        uint16_t framebuffer_color_format = FB_COLOR_FORMAT;

rt_kprintf("FB_COLOR_FORMAT=%d, pixel_size=%d\n", framebuffer_color_format, get_pixel_size(framebuffer_color_format));

        /*Fill framebuffer*/
        rt_kprintf("Fill framebuffer addr=0x%x, w=%d, h=%d, size=%d(Bytes)\n", p_framebuffer, FB_WIDTH, FB_HEIGHT, FB_TOTAL_BYTES);
#if defined(LCD_USING_EPD_B082A05)
        /* EPD waveform verification: alternate two centered bold test images. */
        if (0 == loop) draw_gray4_image(p_framebuffer, FB_WIDTH, FB_HEIGHT, framebuffer_color_format, g_image_sifli);     //"SIFLI"
        if (1 == loop) draw_gray4_image(p_framebuffer, FB_WIDTH, FB_HEIGHT, framebuffer_color_format, g_image_sifli_epd); //"SIFLI EPD"
        loop = (1 == loop) ? 0 : (loop + 1);
#else
        if (0 == loop) fill_color_bar((uint8_t *)p_framebuffer, FB_WIDTH, FB_HEIGHT, framebuffer_color_format);  //Fill 8 gradient color bar
        if (1 == loop) fill_ver_gradient_color((uint8_t *)p_framebuffer, FB_WIDTH, FB_HEIGHT, framebuffer_color_format);  //Fill vertical grey color bar
        if (2 == loop) fill_color((uint8_t *)p_framebuffer, FB_WIDTH, FB_HEIGHT, framebuffer_color_format, 0xFF0000); //Fill RED color
        if (3 == loop) fill_color((uint8_t *)p_framebuffer, FB_WIDTH, FB_HEIGHT, framebuffer_color_format, 0x00FF00); //Fill GREEN color
        if (4 == loop) fill_color((uint8_t *)p_framebuffer, FB_WIDTH, FB_HEIGHT, framebuffer_color_format, 0x0000FF); //Fill BLUE color
        if (5 == loop) fill_color((uint8_t *)p_framebuffer, FB_WIDTH, FB_HEIGHT, framebuffer_color_format, 0xFFFFFF); //Fill WHITE color
        if (6 == loop) fill_color((uint8_t *)p_framebuffer, FB_WIDTH, FB_HEIGHT, framebuffer_color_format, 0x000000); //Fill BLACK color
        loop = (6 == loop) ? 0 : (loop + 1);
#endif

        mpu_dcache_clean((uint32_t *)p_framebuffer, sizeof(framebuffer1));

        /*Flush framebuffer to LCD*/
        rt_device_control(lcd_device, RTGRAPHIC_CTRL_SET_BUF_FORMAT, &framebuffer_color_format);
        rt_graphix_ops(lcd_device)->set_window(0, 0, FB_WIDTH - 1, FB_HEIGHT - 1);
        rt_device_set_tx_complete(lcd_device, lcd_flush_done);
        rt_graphix_ops(lcd_device)->draw_rect_async((const char *)p_framebuffer, 0, 0, FB_WIDTH - 1, FB_HEIGHT - 1);

        /*Waitting for Flushing LCD done*/
        rt_sem_take(&lcd_sema, RT_WAITING_FOREVER);

        /* Set LCD backlight brightness level */
        uint8_t brightness = 100;
        rt_device_control(lcd_device, RTGRAPHIC_CTRL_SET_BRIGHTNESS, &brightness);

        /*Delay*/
        rt_thread_delay(rt_tick_from_millisecond(3000));

#ifdef BSP_USING_RAMLESS_LCD
        /*
            ramless LCD is reading current framebuffer always,

            so fill another framebuffer.
        */
        if (p_framebuffer == (uint8_t *)&framebuffer1[0])
            p_framebuffer = (uint8_t *)&framebuffer2[0];
        else
            p_framebuffer = (uint8_t *)&framebuffer1[0];
#endif /* BSP_USING_RAMLESS_LCD */
    }

#endif /* LCD_USING_EPD_B082A05 && BSP_USING_KEY1 */

}
#endif

int main(void)
{
    rt_device_t p_device;

    rt_thread_t tid;

#if !defined(BSP_USING_BOARD_SF32BPRTYB3N6) || !defined(BSP_LCDC_USING_QADSPI)
    /* Panel standby release (STBYB) must be ready before LCD task opens the LCD
     */
    lcd_stbyb_init();
#endif

#ifdef BSP_USING_LCD
    /*
        Create LCD refreshing task if found 'lcd' device.
    */
    p_device = rt_device_find("lcd");
    if (p_device)
    {
        tid = rt_thread_create("lcd_refr", lcd_refresh_task, p_device, 1024, 30, 10);
        rt_thread_startup(tid);
    }
#endif

#ifdef BSP_USING_TOUCHD
    /*
        Create touch reading task if found 'touch' device.
    */
    p_device = rt_device_find("touch");
    if (p_device)
    {
        tid = rt_thread_create("touch_read", touch_read_task, p_device, 1024, 16, 10);
        rt_thread_startup(tid);
    }
#endif

    while (1)
    {
        rt_thread_mdelay(5000);
        rt_kprintf("__main loop__\r\n");
    }

    return RT_EOK;
}

