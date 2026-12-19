// One encrypted HID service, with a separate Report Reference for each notification.
#include "ble_gatt.h"
#include "ble_hid.h"
#include <string.h>

typedef struct {
    uint16_t value, end, ref, cccd;
    uint8_t id;
    bool enabled;
} Report;

static struct {
    uint16_t connection, start, end, map, length;
    uint8_t bytes[2048];
    int count, index, subscribed;
    Report report[HID_REPORTS];
    HidMap hid;
} g;

void pager_gatt_clear(void)
{
    memset(&g,0,sizeof(g));
    g.connection=BLE_HS_CONN_HANDLE_NONE;
}

static int check(int rc)
{
    if (rc) pager_ready(g.connection,false);
    return rc;
}

uint32_t pager_notify(uint16_t handle,uint16_t attribute,struct os_mbuf *data,int64_t now)
{
    if (handle!=g.connection || !data) return 0;
    for (int i=0; i<g.count; ++i) {
        Report *r=&g.report[i];
        if (!r->enabled || attribute!=r->value) continue;
        uint8_t input[HID_BYTES];
        unsigned n=OS_MBUF_PKTLEN(data);
        if (n>sizeof(input) || os_mbuf_copydata(data,0,n,input)) return 0;
        return hid_press(&g.hid,r->id,input,n,now);
    }
    return 0;
}

static int next_report(void);

static int subscribed(uint16_t h,const struct ble_gatt_error *e,struct ble_gatt_attr *a,void *arg)
{
    if (h!=g.connection) return 1;
    if (!e->status) {
        g.report[g.index].enabled=true;
        ++g.subscribed;
    }
    return next_report();
}

static int reference(uint16_t h,const struct ble_gatt_error *e,struct ble_gatt_attr *a,void *arg)
{
    if (h!=g.connection) return 1;
    uint8_t ref[2], on[2]={1,0};
    if (e->status || !a || OS_MBUF_PKTLEN(a->om)!=2 ||
        os_mbuf_copydata(a->om,0,2,ref) || ref[1]!=1) return next_report();
    Report *r=&g.report[g.index];
    for (unsigned i=0; i<g.hid.count; ++i) {
        if (g.hid.reports[i].id!=ref[0]) continue;
        r->id=ref[0];
        return check(ble_gattc_write_flat(h,r->cccd,on,2,subscribed,NULL));
    }
    return next_report();
}

static int descriptor(uint16_t h,const struct ble_gatt_error *e,uint16_t value,
                      const struct ble_gatt_dsc *d,void *arg)
{
    if (h!=g.connection) return 1;
    Report *r=&g.report[g.index];
    if (!e->status) {
        uint16_t type=ble_uuid_u16(&d->uuid.u);
        if (type==0x2902) r->cccd=d->handle;
        if (type==0x2908) r->ref=d->handle;
        return 0;
    }
    if (e->status!=BLE_HS_EDONE) return check(e->status);
    if (!r->cccd || !r->ref) return next_report();
    return check(ble_gattc_read(h,r->ref,reference,NULL));
}

static int next_report(void)
{
    while (++g.index<g.count) {
        Report *r=&g.report[g.index];
        if (r->end>r->value)
            return check(ble_gattc_disc_all_dscs(g.connection,r->value,r->end,descriptor,NULL));
    }
    pager_ready(g.connection,g.subscribed>0);
    return 0;
}

static int report_map(uint16_t h,const struct ble_gatt_error *e,struct ble_gatt_attr *a,void *arg)
{
    if (h!=g.connection) return 1;
    if (!e->status && a) {
        unsigned n=OS_MBUF_PKTLEN(a->om);
        if (a->offset!=g.length || n>sizeof(g.bytes)-g.length ||
            os_mbuf_copydata(a->om,0,n,g.bytes+g.length)) return check(1);
        g.length+=n;
        return 0;
    }
    if (e->status!=BLE_HS_EDONE || !hid_parse(&g.hid,g.bytes,g.length)) return check(1);
    g.index=-1;
    return next_report();
}

static int characteristic(uint16_t h,const struct ble_gatt_error *e,
                          const struct ble_gatt_chr *c,void *arg)
{
    if (h!=g.connection) return 1;
    if (!e->status) {
        if (g.count && !g.report[g.count-1].end) g.report[g.count-1].end=c->def_handle-1;
        uint16_t type=ble_uuid_u16(&c->uuid.u);
        if (type==0x2a4b) g.map=c->val_handle;
        if (type==0x2a4d && (c->properties & BLE_GATT_CHR_PROP_NOTIFY) && g.count<HID_REPORTS)
            g.report[g.count++].value=c->val_handle;
        return 0;
    }
    if (e->status!=BLE_HS_EDONE || !g.count || !g.map) return check(1);
    if (!g.report[g.count-1].end) g.report[g.count-1].end=g.end;
    return check(ble_gattc_read_long(h,g.map,0,report_map,NULL));
}

void pager_subscribe(uint16_t h)
{
    if (h==g.connection && g.start)
        check(ble_gattc_disc_all_chrs(h,g.start,g.end,characteristic,NULL));
}

static int service(uint16_t h,const struct ble_gatt_error *e,
                   const struct ble_gatt_svc *s,void *arg)
{
    if (h!=g.connection) return 1;
    if (!e->status) {
        if (!g.start) {
            g.start=s->start_handle;
            g.end=s->end_handle;
        }
        return 0;
    }
    if (e->status!=BLE_HS_EDONE || !g.start) return check(1);
    pager_secure(h);
    return 0;
}

void pager_discover(uint16_t h)
{
    pager_gatt_clear();
    g.connection=h;
    check(ble_gattc_disc_svc_by_uuid(h,BLE_UUID16_DECLARE(0x1812),service,NULL));
}
