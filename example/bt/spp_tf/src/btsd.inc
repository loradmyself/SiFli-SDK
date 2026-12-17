/** Single-peer SPP benchmark. All lengths are multiples of 1 MiB. */
#include <dfs_posix.h>
#include <dfs_fs.h>
#include <stdlib.h>
#define CHUNK 512U
#define BLOCK 4096U
#define QUEUE 32768U
static bt_notify_device_mac_t peer;
static struct rt_semaphore confirmed, available;
static volatile unsigned channel, linked, disconnects, tx_busy, rx_busy, io_busy;
static volatile unsigned sent, received, done_rx, dropped, bad, high, io_bytes, worst;
static unsigned tx_goal, rx_goal, io_goal, save_mode, file_tx, io_mode;
static unsigned mounted, owned[2], saved, prepared;

int btsd_card_ready(void)
{
    return mounted != 0;
}
static unsigned char queue[QUEUE], disk[BLOCK];
static char paths[2][16] = {"/BTSDIO.BIN", "/BTSDRX.BIN"};

/** @brief Generate an offset-dependent pattern, independent of packet boundaries. */
static unsigned char sample_byte(unsigned i)
{
    unsigned x = i * 2654435761U;
    return (x ^ (x >> 16) ^ (x >> 24)) & 255;
}

/** @brief Copy the transient controller buffer into a single-producer FIFO. */
static void bench_rx(const void *src, unsigned len)
{
    if (!rx_busy) return;
    unsigned used = received - done_rx;
    if (len > QUEUE - used || len > rx_goal - received)
        dropped += len;
    else
    {
        unsigned offset = received % QUEUE;
        unsigned first = len < QUEUE - offset ? len : QUEUE - offset;
        memcpy(queue + offset, src, first);
        memcpy(queue, (const unsigned char *)src + first, len - first);
        if (used + len > high) high = used + len;
        received += len;
    }
    if (received - done_rx >= BLOCK || dropped) rt_sem_release(&available);
}

/** @brief Refuse to truncate files that predate this boot. */
static int create_test(int index)
{
    if (owned[index]) return open(paths[index], O_WRONLY | O_TRUNC, 0);
    for (unsigned n = 0; n < 100; ++n)
    {
        rt_snprintf(paths[index], sizeof(paths[index]), index ? "/BTSDRX%02u.BIN" : "/BTSDIO%02u.BIN", n);
        int fd = open(paths[index], O_WRONLY | O_CREAT | O_EXCL, 0);
        if (fd >= 0)
        {
            owned[index] = 1;
            rt_kprintf("BTSD file=%s\n", paths[index]);
            return fd;
        }
        struct stat st;
        if (stat(paths[index], &st)) break;
    }
    return -1;
}

static void result(const char *name, unsigned bytes, unsigned start, int ok)
{
    unsigned ticks = rt_tick_get() - start;
    rt_kprintf("BTSD %s %s bytes=%u ticks=%u KiB/s=%u\n", name, ok ? "OK" : "FAIL", bytes, ticks,
               (unsigned)(((uint64_t)bytes * RT_TICK_PER_SECOND) / (ticks ? ticks : 1) / 1024));
}

/** @brief Wait for a stack confirmation before recycling the transmit credit. */
static void transmit(void *arg)
{
    int fd = file_tx ? open(paths[1], O_RDONLY, 0) : -1;
    unsigned start = rt_tick_get(), epoch = disconnects;
    while (tx_busy == 1 && linked && epoch == disconnects && sent < tx_goal)
    {
        unsigned char *p = bmalloc(CHUNK);
        if (!p) break;
        if (file_tx)
        {
            if (fd < 0 || read(fd, p, CHUNK) != CHUNK) { bfree(p); break; }
        }
        else for (unsigned i = 0; i < CHUNK; i++) p[i] = sample_byte(sent + i);
        if (bt_interface_spp_send_data_ext(p, CHUNK, &peer, channel) != BT_EOK) break;
        if (rt_sem_take(&confirmed, 5 * RT_TICK_PER_SECOND) != RT_EOK) break;
        sent += CHUNK;
    }
    if (fd >= 0) close(fd);
    result("TX", sent, start, sent == tx_goal && epoch == disconnects);
    tx_busy = 0;
}

static void receive_test(void *arg)
{
    int fd = save_mode ? create_test(1) : -1;
    unsigned start = rt_tick_get(), epoch = disconnects;
    if (save_mode && fd < 0) goto finish;
    rt_kprintf("BTSD READY %u\n", rx_goal);
    while (rx_busy == 1 && linked && epoch == disconnects && !dropped && done_rx < rx_goal)
    {
        if (received - done_rx < BLOCK)
        {
            if (rt_sem_take(&available, 30 * RT_TICK_PER_SECOND) != RT_EOK) break;
            continue;
        }
        if (!done_rx) start = rt_tick_get();
        unsigned char *p = queue + done_rx % QUEUE;
        for (unsigned i = 0; i < BLOCK; i++) if (p[i] != sample_byte(done_rx + i)) bad++;
        if (save_mode && write(fd, p, BLOCK) != BLOCK) break;
        done_rx += BLOCK;
    }
finish:
    if (fd >= 0 && close(fd)) bad++;
    int ok = done_rx == rx_goal && !bad && !dropped && epoch == disconnects;
    if (save_mode) saved = ok ? done_rx : 0;
    rt_kprintf("BTSD bad=%u drop=%u peak=%u\n", bad, dropped, high);
    result("RX", done_rx, start, ok);
    rx_busy = 0;
}

/** @brief Run independently of both SPP workers. */
static void storage(void *arg)
{
    int writing = io_mode == 1 || io_mode == 3;
    extern volatile unsigned le_total_tx, le_total_rx;
    unsigned start = rt_tick_get(), errors = 0;
    unsigned lt = le_total_tx, lr = le_total_rx, st = sent, sr = received;
    do
    {
        int fd = writing ? create_test(0) : open(paths[io_mode == 4], O_RDONLY, 0);
        if (fd < 0) { errors++; break; }
        for (unsigned pos = 0; io_busy == 1 && pos < io_goal; pos += BLOCK)
        {
            if (writing) for (unsigned i = 0; i < BLOCK; i++) disk[i] = sample_byte(pos + i);
            unsigned t = rt_tick_get();
            int n = writing ? write(fd, disk, BLOCK) : read(fd, disk, BLOCK);
            t = rt_tick_get() - t;
            if (t > worst) worst = t;
            if (n != BLOCK) { errors++; break; }
            if (!writing) for (unsigned i = 0; i < BLOCK; i++) if (disk[i] != sample_byte(pos + i)) errors++;
            io_bytes += BLOCK;
            if (errors) break;
        }
        if (close(fd)) errors++;
        if (writing && !errors && io_busy == 1) prepared = io_goal;
        if (errors || !writing || io_mode != 3) break;
        writing = 0;
    } while (io_busy == 1);
    if (io_mode == 2)
        rt_kprintf("BTSD during_read BLEtx=%u BLErx=%u SPPtx=%u SPPrx=%u\n", le_total_tx - lt, le_total_rx - lr, sent >= st ? sent - st : 0, received >= sr ? received - sr : 0);
    rt_kprintf("BTSD errors=%u max_ticks=%u\n", errors, worst);
    result("TF", io_bytes, start, !errors && io_bytes == io_goal * (io_mode == 3 ? 2 : 1));
    io_busy = 0;
}

static void bench_init(void)
{
    rt_sem_init(&confirmed, "txcfm", 0, RT_IPC_FLAG_FIFO);
    rt_sem_init(&available, "rxdata", 0, RT_IPC_FLAG_FIFO);
#ifdef RT_USING_SPI_MSD
    mounted = rt_device_find("sd0") && !dfs_mount("sd0", "/", "elm", 0, 0);
#endif
    rt_kprintf("BTSD TF=%u tick_hz=%u\n", mounted, RT_TICK_PER_SECOND);
}

static void launch(const char *name, void (*fn)(void *), volatile unsigned *busy, int priority)
{
    rt_thread_t th = rt_thread_create(name, fn, NULL, 4096, priority, 10);
    if (!th) { rt_kprintf("BTSD no memory\n"); return; }
    *busy = 1;
    rt_thread_startup(th);
}

#define CMD(s) (!strcmp(argv[1], s))
static int btsd(int argc, char **argv)
{
    if (argc < 2 || CMD("help"))
    {
        rt_kprintf("btsd info|status|stop|send|check or tx|rx|save|write|read|verify MiB (1..512)\n");
        return 0;
    }
    if (CMD("info") || CMD("status"))
    {
        rt_kprintf("BTSD link=%u ch=%u disc=%u TF=%u hz=%u busy(tx,rx,io)=%u,%u,%u\n", linked, channel, disconnects, mounted, RT_TICK_PER_SECOND, tx_busy, rx_busy, io_busy);
        rt_kprintf("tx=%u rx=%u bad=%u drop=%u peak=%u io=%u max_ticks=%u saved=%u\n", sent, done_rx, bad, dropped, high, io_bytes, worst, saved);
        return 0;
    }
    if (CMD("stop"))
    {
        if (tx_busy) tx_busy = 2;
        if (rx_busy) { rx_busy = 2; rt_sem_release(&available); }
        if (io_busy) io_busy = 2;
        return 0;
    }
    int mb = argc == 3 ? atoi(argv[2]) : 0;
    unsigned size = CMD("send") || CMD("check") ? saved : (mb > 0 && mb <= 512 ? (unsigned)mb << 20 : 0);
    if (!size) goto reject;
    if (CMD("tx") || CMD("send"))
    {
        if (!linked || tx_busy || (CMD("send") && ((rx_busy && save_mode) || io_busy))) goto reject;
        file_tx = CMD("send");
        sent = 0;
        tx_goal = size;
        rt_sem_control(&confirmed, RT_IPC_CMD_RESET, 0);
        launch("sdtx", transmit, &tx_busy, 19);
    }
    else if (CMD("rx") || CMD("save"))
    {
        if (!linked || rx_busy || (CMD("save") && (!mounted || io_busy || (tx_busy && file_tx)))) goto reject;
        save_mode = CMD("save");
        if (save_mode) saved = 0;
        received = done_rx = dropped = high = bad = 0;
        rx_goal = size;
        rt_sem_control(&available, RT_IPC_CMD_RESET, 0);
        launch("sdrx", receive_test, &rx_busy, 18);
    }
    else
    {
        if (!mounted || io_busy || (rx_busy && save_mode) || (tx_busy && file_tx)) goto reject;
        io_mode = CMD("write") ? 1 : CMD("read") ? 2 : CMD("verify") ? 3 : CMD("check") ? 4 : 0;
        if (!io_mode || (io_mode == 2 && size > prepared)) goto reject;
        if (io_mode == 1 || io_mode == 3) prepared = 0;
        io_goal = size;
        io_bytes = worst = 0;
        launch("sdio", storage, &io_busy, 22);
    }
    return 0;
reject:
    rt_kprintf("BTSD rejected: check link, TF, size, busy or source file\n");
    return -1;
}
MSH_CMD_EXPORT(btsd, SPP and TF benchmark);
#undef CMD
