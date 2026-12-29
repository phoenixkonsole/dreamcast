// The way out of the console. The modem dials what the browser of the console has stored, else what a DreamPi takes.
// (c) 2026 Pascal Papara. MIT licence, see ../LICENSE.
#include <kos.h>
#include <arpa/inet.h>
#include <dc/flashrom.h>
#include <dc/modem/modem.h>
#include <dc/net/broadband_adapter.h>
#include <dc/net/lan_adapter.h>
#include <kos/net.h>
#include <ppp/ppp.h>
#include <string.h>
#include "line.h"

static volatile int state,modem; static int tried,adapter;

static void nothing(irq_t code,irq_context_t *at,void *none){ (void)code; (void)at; (void)none; }
static void ignore_unasked(void)
{ // the adapter of the emulator Flycast now and then causes interrupts nobody asked for, and KallistiOS would stop
  int code;
  for(code=0x200;code<=0x760;code+=0x20)if(!irq_get_handler(code).hdl)irq_set_handler(code,nothing,0);
}
static void *open_it(void *none)
{
  static flashrom_ispcfg_t isp; char number[64]="1111111",user[32]="dream",word[32]="dreamcast"; int rate;
  (void)none;
  if(!tried)
  {
    tried=1;
    ignore_unasked();
    adapter=bba_init()>=0||la_init()>=0;
    if(net_init(0)<0&&!net_default_dev)adapter=0;
    if(!net_default_dev)adapter=0;
  }
  if(adapter)
  {
    netif_t *d=net_default_dev;
    if(!d->ip_addr[0])
    { // two consoles on one cable, nobody gives out addresses
      d->ip_addr[0]=169; d->ip_addr[1]=254; d->ip_addr[2]=d->mac_addr[4]%254+1; d->ip_addr[3]=d->mac_addr[5];
      d->netmask[0]=d->netmask[1]=255; d->netmask[2]=d->netmask[3]=0;
      d->broadcast[0]=169; d->broadcast[1]=254; d->broadcast[2]=d->broadcast[3]=255;
    }
    state=LINE_UP;
    return 0;
  }
  if(!modem_init()){ state=LINE_NOTHING; return 0; }
  modem=1;
  if(!flashrom_get_ispcfg(&isp)&&(isp.valid_fields&FLASHROM_ISP_PHONE1)&&isp.phone1[0])
  {
    snprintf(number,sizeof number,"%.8s%.26s",isp.valid_fields&FLASHROM_ISP_OUT_PREFIX?isp.out_prefix:"",isp.phone1);
    if(isp.valid_fields&FLASHROM_ISP_PPP_USER)snprintf(user,sizeof user,"%.28s",isp.ppp_login);
    if(isp.valid_fields&FLASHROM_ISP_PPP_PASS)snprintf(word,sizeof word,"%.19s",isp.ppp_passwd);
  }
  ppp_init();
  if(ppp_modem_init(number,1,&rate)<0){ ppp_shutdown(); state=LINE_FAILED; return 0; }
  ppp_set_login(user,word);
  if(ppp_connect()<0){ ppp_shutdown(); modem_shutdown(); state=LINE_FAILED; return 0; }
  net_init(0);                          // without an adapter the first call gave up before there was UDP
  state=LINE_UP;
  return 0;
}
int line_open(void)
{
  kthread_t *t;
  if(state==LINE_UP||state==LINE_BUSY)return 1;
  state=LINE_BUSY; modem=0;
  if(!(t=thd_create(1,open_it,0))){ state=LINE_FAILED; return 0; }
  return 1;
}
int line_state(void){ return state; }
int line_modem(void){ return modem; }
void line_ip(uint8_t *ip){ memset(ip,0,4); if(net_default_dev)memcpy(ip,net_default_dev->ip_addr,4); }
void line_close(void)
{
  if(state!=LINE_UP||!modem)return;
  ppp_shutdown(); modem_shutdown(); state=LINE_OFF;
}
