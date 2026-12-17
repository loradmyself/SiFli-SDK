/** @file Single-link GATT traffic generator for concurrent storage tests. */
#include <rtthread.h>
#include <rtdevice.h>
#include <board.h>
#include <stdlib.h>
#include <string.h>
#include "bf0_ble_gap.h"
#include "bf0_sibles.h"
#include "bf0_sibles_internal.h"
#include "bf0_sibles_advertising.h"
#include "ble_connection_manager.h"

#define UUID(n) {n,0x71,0x38,0x15,0xa2,0x95,0x48,0x84,0xbd,0x56,0x20,0x5d,0x54,0x46,0x53,0x44}
#define SHORT_ID(n) {(n)&255,(n)>>8}
static uint8_t service[] = UUID(1), characteristic[] = UUID(2);
static struct attm_desc_128 attributes[] = {
    {SHORT_ID(ATT_DECL_PRIMARY_SERVICE), PERM(RD, ENABLE), 0, 0},
    {SHORT_ID(ATT_DECL_CHARACTERISTIC), PERM(RD, ENABLE), 0, 0},
    {UUID(2), PERM(WRITE_COMMAND, ENABLE) | PERM(NTF, ENABLE) | PERM(WP, NO_AUTH), PERM(UUID_LEN, UUID_128) | PERM(RI, ENABLE), 244},
    {SHORT_ID(ATT_DESC_CLIENT_CHAR_CFG), PERM(RD, ENABLE) | PERM(WRITE_REQ, ENABLE) | PERM(WP, NO_AUTH), PERM(RI, ENABLE), 2}
};
SIBLES_ADVERTISING_CONTEXT_DECLAR(adv_ctx);
static sibles_hdl server;
static uint16_t remote, handle, descriptor, first, last;
static volatile unsigned idx = 255, mtu = 23, ready, central, disc, subscribing;
static volatile unsigned sending, receiving, tx, rx, errors, expected, target;
static uint8_t cccd[2];
static unsigned started;
volatile unsigned le_total_tx, le_total_rx;
#include "lefile.inc"

/** @brief Include the packet offset in every pattern. */
static uint8_t pattern(unsigned offset)
{
    unsigned v = (offset + 37U) * 2654435761U;
    return (v ^ (v >> 11) ^ (v >> 24)) & 255;
}

static void consume(const uint8_t *data, unsigned n)
{
    if (!receiving || !n) return;
    if (!rx) started = rt_tick_get();
    for (unsigned i = 0; i < n; ++i)
        if (data[i] != pattern(rx + i)) ++errors;
    rx += n;
    le_total_rx += n;
    if (rx >= expected)
    {
        rt_kprintf("BTSD BLE RX %s bytes=%u bad=%u ticks=%u\n", rx == expected && !errors ? "OK" : "FAIL", rx, errors, rt_tick_get() - started);
        receiving = 0;
    }
}

static uint8_t *get_attr(uint8_t id, uint8_t att, uint16_t *len)
{
    *len = att == 3 ? 2 : 0;
    return cccd;
}

static uint8_t set_attr(uint8_t id, sibles_set_cbk_t *p)
{
    if (id != idx || central) return 0;
    if (p->idx == 3 && p->len == 2)
    {
        memcpy(cccd, p->value, 2);
        ready = cccd[0] & 1;
        rt_kprintf("BTSD BLE notify=%u\n", ready);
    }
    if (p->idx == 2 && ready)
    {
        if (lf_capture) lf_push(p->value, p->len);
        else consume(p->value, p->len);
    }
    return 0;
}

static uint8_t adv_event(uint8_t event, void *context, void *data)
{
    rt_kprintf("BTSD BLE adv_event=%u\n", event);
    return 0;
}

static void advertise(void)
{
    if (server) { sibles_advertising_start(adv_ctx); return; }
    sibles_register_svc_128_t svc = {0};
    svc.att_db = attributes;
    svc.num_entry = 4;
    svc.sec_lvl = PERM(SVC_AUTH, NO_AUTH) | PERM(SVC_UUID_LEN, UUID_128) | PERM(SVC_MI, ENABLE);
    svc.uuid = service;
    server = sibles_register_svc_128(&svc);
    if (!server) { rt_kprintf("BTSD BLE service FAIL\n"); return; }
    sibles_register_cbk(server, get_attr, set_attr);
    sibles_advertising_para_t p = {0};
    p.own_addr_type = GAPM_STATIC_ADDR;
    p.config.adv_mode = SIBLES_ADV_CONNECT_MODE;
    p.config.mode_config.conn_config.interval = 48;
    p.config.max_tx_pwr = 0x7f;
    p.evt_handler = adv_event;
    sibles_adv_type_name_t *name = rt_malloc(sizeof(*name) + 6);
    if (!name) return;
    name->name_len = 6;
    memcpy(name->name, "BTSDLE", 6);
    p.adv_data.completed_name = name;
    int rc = sibles_advertising_init(adv_ctx, &p);
    if (!rc) sibles_advertising_start(adv_ctx);
    rt_free(name);
    rt_kprintf("BTSD BLE advertise rc=%d\n", rc);
}

static int remote_event(uint16_t event, uint8_t *data, uint16_t len)
{
    if (event == SIBLES_REGISTER_REMOTE_SVC_RSP)
    {
        sibles_register_remote_svc_rsp_t *r = (void *)data;
        if (r->conn_idx != idx || r->status) return 0;
        uint8_t enable[] = {1, 0};
        sibles_write_remote_value_t v = {.handle=descriptor, .write_type=SIBLES_WRITE, .len=2, .value=enable};
        subscribing = 1;
        int rc = sibles_write_remote_value(remote, idx, &v);
        rt_kprintf("BTSD BLE subscribe rc=%d\n", rc);
    }
    else if (event == SIBLES_REMOTE_EVENT_IND)
    {
        sibles_remote_event_ind_t *r = (void *)data;
        if (r->conn_idx == idx && r->handle == handle && central) consume(r->value, r->length);
    }
    return 0;
}

static int le_event(uint16_t event, uint8_t *data, uint16_t len, uint32_t context)
{
    switch (event)
    {
    case CONNECTION_MANAGER_CONNCTED_IND:
    {
        connection_manager_connect_ind_t *r = (void *)data;
        if (idx != 255) break;
        idx = r->conn_idx;
        central = r->role == 0;
        rt_kprintf("BTSD BLE connected idx=%u central=%u\n", idx, central);
        if (central) sibles_exchange_mtu(idx);
        break;
    }
    case SIBLES_MTU_EXCHANGE_IND:
    {
        sibles_mtu_exchange_ind_t *r = (void *)data;
        if (r->conn_idx != idx) break;
        mtu = r->mtu;
        rt_kprintf("BTSD BLE mtu=%u\n", mtu);
        if (central && !first) sibles_search_service(idx, sizeof(service), service);
        break;
    }
    case SIBLES_SEARCH_SVC_RSP:
    {
        sibles_svc_search_rsp_t *r = (void *)data;
        if (!central || r->conn_idx != idx || r->search_svc_len != sizeof(service) || memcmp(r->search_uuid, service, sizeof(service))) break;
        if (r->result || !r->svc || r->svc->char_count != 1) { rt_kprintf("BTSD BLE search FAIL\n"); break; }
        sibles_svc_search_char_t *c = (void *)r->svc->att_db;
        if (!c->desc_count || c->uuid_len != 16 || memcmp(c->uuid, characteristic, 16)) break;
        handle = c->pointer_hdl;
        descriptor = c->desc[0].attr_hdl;
        first = r->svc->hdl_start;
        last = r->svc->hdl_end;
        remote = sibles_register_remote_svc(idx, first, last, remote_event);
        break;
    }
    case SIBLES_WRITE_REMOTE_VALUE_RSP:
    {
        sibles_write_remote_value_rsp_t *r = (void *)data;
        if (subscribing && r->conn_idx == idx)
        {
            subscribing = 0;
            ready = !r->result;
            rt_kprintf("BTSD BLE subscribed=%u\n", ready);
        }
        break;
    }
    case BLE_GAP_DISCONNECTED_IND:
    {
        ble_gap_disconnected_ind_t *r = (void *)data;
        if (r->conn_idx != idx) break;
        if (first) sibles_unregister_remote_svc(idx, first, last, remote_event);
        lf_capture = 0;
        ++disc;
        first = ready = subscribing = receiving = 0;
        idx = 255;
        mtu = 23;
        memset(cccd, 0, 2);
        rt_kprintf("BTSD BLE disconnected reason=%u\n", r->reason);
        break;
    }
    }
    return 0;
}
BLE_EVENT_REGISTER(le_event, NULL);

/** @brief Pace traffic for functional testing, retry only stack backpressure. */
static void produce(void *arg)
{
    unsigned start = rt_tick_get(), epoch = disc, retries = 0;
    uint8_t buf[128];
    while (sending == 1 && ready && epoch == disc && tx < target)
    {
        unsigned n = mtu > 131 ? 128 : mtu - 3;
        if (n > target - tx) n = target - tx;
        for (unsigned i = 0; i < n; ++i) buf[i] = pattern(tx + i);
        int rc;
        if (central)
        {
            sibles_write_remote_value_t v = {.handle=handle, .write_type=SIBLES_WRITE_WITHOUT_RSP, .len=n, .value=buf};
            rc = sibles_write_remote_value(remote, idx, &v);
        }
        else
        {
            sibles_value_t v = {.hdl=server, .idx=2, .len=n, .value=buf};
            rc = sibles_write_value(idx, &v);
            rc = rc == (int)n ? 0 : (rc == 0 ? SIBLES_WIRTE_TX_FLOWCTRL_ERR : -1);
        }
        if (!rc) { tx += n; le_total_tx += n; retries = 0; }
        else if (rc != SIBLES_WIRTE_TX_FLOWCTRL_ERR || ++retries > 200) { rt_kprintf("BTSD BLE rc=%d\n", rc); break; }
        rt_thread_mdelay(8);
    }
    rt_kprintf("BTSD BLE TX %s bytes=%u ticks=%u\n", tx == target && epoch == disc ? "OK" : "FAIL", tx, rt_tick_get() - start);
    sending = 0;
}

static int lecard(int argc, char **argv)
{
    const char *op = argc > 1 ? argv[1] : "info";
    if (!strcmp(op, "info"))
    {
        rt_kprintf("BTSD BLE ready=%u central=%u mtu=%u disc=%u tx=%u rx=%u bad=%u busy=%u,%u\n", ready, central, mtu, disc, tx, rx, errors, sending, receiving);
        return 0;
    }
    if (!strcmp(op, "stop")) { if (sending) sending = 2; receiving = 0; return 0; }
    if (!strcmp(op, "adv") && idx == 255) { advertise(); return 0; }
    if (!strcmp(op, "connect") && idx == 255 && argc == 3 && strlen(argv[2]) == 12)
    {
        static ble_gap_connection_create_param_t p;
        for (unsigned i = 0; i < 6; ++i)
        {
            char pair[] = {argv[2][2*i], argv[2][2*i+1], 0};
            char *end;
            p.peer_addr.addr.addr[i] = strtoul(pair, &end, 16);
            if (*end) return -1;
        }
        p.own_addr_type = GAPM_STATIC_ADDR;
        p.type = GAPM_INIT_TYPE_DIRECT_CONN_EST;
        p.conn_to = 500;
        p.conn_param_1m.scan_intv = p.conn_param_1m.scan_wd = 48;
        p.conn_param_1m.conn_intv_min = p.conn_param_1m.conn_intv_max = 12;
        p.conn_param_1m.supervision_to = 500;
        p.conn_param_1m.ce_len_max = 48;
        rt_kprintf("BTSD BLE connect rc=%d\n", ble_gap_create_connection(&p));
        return 0;
    }
    if (!strcmp(op, "disc") && idx != 255)
    {
        ble_gap_disconnect_t d = {.conn_idx=idx, .reason=CO_ERROR_REMOTE_USER_TERM_CON};
        return ble_gap_disconnect(&d);
    }
    int kib = argc == 3 ? atoi(argv[2]) : 0;
    if (!lf_active && ready && kib > 0 && kib <= 524288)
    {
        if (!strcmp(op, "rx") && !receiving)
        {
            expected = (unsigned)kib << 10;
            rx = errors = 0;
            receiving = 1;
            rt_kprintf("BTSD BLE READY %u\n", expected);
            return 0;
        }
        if (!strcmp(op, "tx") && !sending && (central || server))
        {
            rt_thread_t t = rt_thread_create("letx", produce, NULL, 3072, 19, 10);
            if (!t) return -1;
            target = (unsigned)kib << 10;
            tx = 0;
            sending = 1;
            return rt_thread_startup(t);
        }
    }
    rt_kprintf("BTSD BLE rejected: lecard adv|connect addrLE|info|rx KiB|tx KiB|stop|disc\n");
    return -1;
}
MSH_CMD_EXPORT(lecard, BLE GATT storage traffic);
