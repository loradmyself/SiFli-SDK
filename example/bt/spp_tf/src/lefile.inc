/** @file Phone GATT file tests. Included by ble_test.c for link state. */
#include <dfs_posix.h>
extern int btsd_card_ready(void);

enum lf_mode { LF_SEND, LF_LOOP, LF_SEQ, LF_RECV };
static enum lf_mode lf_mode;
static char lf_path[96];
static unsigned lf_interval = 100, lf_epoch, lf_seconds, lf_id;
static volatile unsigned lf_active, lf_capture, lf_stop, lf_rounds, lf_bytes, lf_packets;
static volatile unsigned lf_drop, lf_retries, lf_written, lf_in, lf_out, lf_errors;
static uint8_t lf_fifo[4096];

/** @brief Single producer: copy writes without blocking the BLE thread. */
static void lf_push(const uint8_t *data, unsigned len)
{
    rt_enter_critical();
    if (lf_capture)
    {
        le_total_rx += len;
        if (len > sizeof(lf_fifo) - (lf_in - lf_out))
        {
            lf_drop += len;
            lf_capture = 0;
        }
        else
        {
            unsigned pos = lf_in % sizeof(lf_fifo);
            unsigned n = sizeof(lf_fifo) - pos;
            if (n > len) n = len;
            memcpy(lf_fifo + pos, data, n);
            memcpy(lf_fifo, data + n, len - n);
            lf_in += len;
        }
    }
    rt_exit_critical();
}

static int lf_connected(void)
{
    return ready && !central && server && idx == lf_id && disc == lf_epoch;
}

static void lf_status(void)
{
    rt_kprintf("LEFILE active=%u path=%s interval_ms=%u rounds=%u\n", lf_active, lf_path, lf_interval, lf_rounds);
    rt_kprintf("LEFILE tx=%u packets=%u rx=%u written=%u drop=%u retries=%u errors=%u\n",
               lf_bytes, lf_packets, lf_in, lf_written, lf_drop, lf_retries, lf_errors);
}

/** @brief Drain all accepted data on stop. Never truncate or create the user's file. */
static int lf_receive(void)
{
    int fd = open(lf_path, O_WRONLY | O_APPEND, 0);
    if (fd < 0) return -1;
    lf_capture = !lf_stop && lf_connected();
    if (lf_capture) rt_kprintf("LEFILE READY append %s\n", lf_path);
    int rc = 0;
    for (;;)
    {
        if (lf_stop || !lf_connected()) lf_capture = 0;
        unsigned n = lf_in - lf_out;
        if (!n)
        {
            if (!lf_capture) break;
            rt_thread_mdelay(10);
            continue;
        }
        unsigned pos = lf_out % sizeof(lf_fifo);
        if (n > sizeof(lf_fifo) - pos) n = sizeof(lf_fifo) - pos;
        int count = write(fd, lf_fifo + pos, n);
        if (count <= 0) { rc = -1; break; }
        lf_written += count;
        lf_out += count;
    }
    lf_capture = 0;
    if (close(fd) || lf_drop || lf_in != lf_written || !lf_connected()) rc = -1;
    return rc;
}

/** @brief A zero notify return means backpressure, not successful delivery. */
static int lf_notify(uint8_t *data, unsigned len)
{
    sibles_value_t v = {.hdl=server, .idx=2, .len=len, .value=data};
    for (unsigned i = 0; i < 100; ++i)
    {
        if (lf_stop) return 1;
        if (!lf_connected()) return -1;
        int rc = sibles_write_value(lf_id, &v);
        if (rc == (int)len)
        {
            lf_bytes += len;
            le_total_tx += len;
            ++lf_packets;
            return 0;
        }
        if (rc != 0) break;
        ++lf_retries;
        rt_thread_mdelay(20);
    }
    return -1;
}

/** @brief Reopen on every pass. Sequence prefixes are per file, not per fragment. */
static int lf_once(void)
{
    uint8_t block[512], packet[244];
    unsigned cap = mtu > 247 ? 244 : mtu - 3;
    int fd = open(lf_path, O_RDONLY, 0);
    if (fd < 0) return -1;
    int rc = 0, n;
    unsigned total = 0;
    while (!lf_stop && (n = read(fd, block, sizeof(block))) > 0)
    {
        unsigned offset = 0;
        while (offset < (unsigned)n)
        {
            unsigned prefix = 0;
            if (lf_mode == LF_SEQ && !total)
                prefix = rt_snprintf((char *)packet, sizeof(packet), "%04u:", (lf_rounds + 1) % 10000);
            unsigned count = n - offset;
            if (count > cap - prefix) count = cap - prefix;
            memcpy(packet + prefix, block + offset, count);
            rc = lf_notify(packet, prefix + count);
            if (rc) goto finish;
            offset += count;
            total += count;
            if (offset < (unsigned)n || n == sizeof(block)) rt_thread_mdelay(20);
        }
    }
    if (lf_stop) rc = 1;
    else if (n < 0 || !total) rc = -1;
finish:
    if (close(fd)) rc = -1;
    if (!rc) ++lf_rounds;
    return rc;
}

static void lf_worker(void *arg)
{
    unsigned start = rt_tick_get();
    int rc = 0;
    if (lf_mode == LF_RECV) rc = lf_receive();
    else do
    {
        rc = lf_once();
        if (rc || lf_mode == LF_SEND) break;
        unsigned left = lf_interval;
        while (left && !lf_stop && lf_connected())
        {
            unsigned step = left > 20 ? 20 : left;
            rt_thread_mdelay(step);
            left -= step;
        }
        if (!lf_connected()) { rc = -1; break; }
    } while (!lf_stop && rt_tick_get() - start < lf_seconds * RT_TICK_PER_SECOND);
    if (rc < 0) ++lf_errors;
    rt_kprintf("LEFILE %s ticks=%u\n", rc < 0 ? "FAIL" : lf_stop ? "STOP" : "OK", rt_tick_get() - start);
    lf_active = 0;
    lf_status();
}

static unsigned lf_number(const char *s, unsigned max)
{
    char *end;
    unsigned long value = strtoul(s, &end, 10);
    return (*end || value > max) ? 0 : value;
}

static int lefile(int argc, char **argv)
{
    const char *op = argc > 1 ? argv[1] : "help";
    if (!strcmp(op, "status")) { lf_status(); return 0; }
    if (!strcmp(op, "stop")) { lf_stop = 1; lf_capture = 0; return 0; }
    if (!strcmp(op, "help"))
    {
        rt_kprintf("lefile send /send.txt | loop /send.txt sec | seq /send.txt sec\n");
        rt_kprintf("lefile interval 100 | status | stop | recv /receive.txt (append)\n");
        return 0;
    }
    if (lf_active) { rt_kprintf("LEFILE busy\n"); return -1; }
    if (!strcmp(op, "interval") && argc == 3)
    {
        unsigned ms = lf_number(argv[2], 10000);
        if (ms < 20) goto invalid;
        lf_interval = ms;
        rt_kprintf("LEFILE interval_ms=%u\n", ms);
        return 0;
    }
    if (argc < 3 || argv[2][0] != '/' || strlen(argv[2]) >= sizeof(lf_path)) goto invalid;
    if (!strcmp(op, "send") && argc == 3) lf_mode = LF_SEND;
    else if (!strcmp(op, "recv") && argc == 3 && !strcmp(argv[2], "/receive.txt")) lf_mode = LF_RECV;
    else if (argc == 4 && (!strcmp(op, "loop") || !strcmp(op, "seq")))
    {
        lf_seconds = lf_number(argv[3], 86400);
        if (!lf_seconds) goto invalid;
        lf_mode = !strcmp(op, "seq") ? LF_SEQ : LF_LOOP;
    }
    else goto invalid;
    if (!btsd_card_ready() || sending || receiving || central || !server || !ready || mtu < 23)
    {
        rt_kprintf("LEFILE need mounted TF, phone Notify and idle lecard\n");
        return -1;
    }
    strcpy(lf_path, argv[2]);
    lf_id = idx;
    lf_epoch = disc;
    lf_stop = lf_capture = lf_in = lf_out = lf_errors = lf_drop = 0;
    lf_rounds = lf_packets = lf_bytes = lf_written = lf_retries = 0;
    rt_thread_t t = rt_thread_create("lefile", lf_worker, NULL, 4096, 19, 10);
    if (!t) return -1;
    lf_active = 1;
    if (rt_thread_startup(t) == RT_EOK) return 0;
    lf_active = 0;
    return -1;
invalid:
    rt_kprintf("LEFILE invalid arguments: lefile help\n");
    return -1;
}
MSH_CMD_EXPORT(lefile, BLE phone TF file tests);
