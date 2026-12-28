#ifndef SUMMERLINK_CART_H
#define SUMMERLINK_CART_H
#include "session.h"
#include "stadium_terminal.h"
#include "stadium_phase.h"
#include "stadium_action.h"

/* Exclusive cooperative-homebrew SC64 access. One logical PI word operation
   per step; no spin on SC64 busy flags and no ROM/SD/flash writes. */
enum { SL_CART_PAYLOAD=SL_APP_WIRE };
typedef bool (*sl_cart_read32)(void *,uint32_t address,uint32_t *value);
typedef bool (*sl_cart_write32)(void *,uint32_t address,uint32_t value);
typedef enum {
    SL_CART_KEY0,SL_CART_KEY1,SL_CART_KEY2,SL_CART_ID,
    SL_CART_IDLE,SL_CART_STATUS_RX,SL_CART_RX_START,SL_CART_RX_STATUS,
    SL_CART_RX_COPY,SL_CART_TX_STATUS,SL_CART_TX_COPY,SL_CART_TX_START,SL_CART_TX_WAIT,
    SL_CART_CMD_IDLE,SL_CART_CMD_ARG0,SL_CART_CMD_ARG1,SL_CART_CMD_ISSUE,
    SL_CART_CMD_WAIT,SL_CART_CMD_RSP0,SL_CART_CMD_RSP1,SL_CART_FAILED
} sl_cart_state;
typedef enum { SL_CART_ERR_NONE,SL_CART_ERR_IO,SL_CART_ERR_ID,SL_CART_ERR_TIMEOUT,
    SL_CART_ERR_PROTOCOL,SL_CART_ERR_RESET,SL_CART_ERR_CLOCK } sl_cart_error;
typedef struct {
    sl_cart_state state,after;
    sl_cart_error error;
    sl_cart_read32 read;
    sl_cart_write32 write;
    void *ctx;
    uint64_t last_time,deadline,job_deadline,next_poll,ready_at;
    uint32_t arg[2],rsp[2];
    uint8_t cmd;
    uint8_t rx[SL_CART_PAYLOAD],tx[SL_CART_PAYLOAD],ack[SL_APP_HEADER],input[SL_UDP_MAX],terminal[SL_TERMINAL_SIZE];
    size_t rx_len,tx_len,ack_len,input_len,terminal_len,offset;
    bool rx_ready,session_active,tx_is_ack,ident;
} sl_cart;
void sl_cart_init(sl_cart *,sl_cart_read32,sl_cart_write32,void *,uint64_t now_us);
sl_result sl_cart_step(sl_cart *,uint64_t now_us);
sl_result sl_cart_queue_ack(sl_cart *,const uint8_t *,size_t);
sl_result sl_cart_queue_phase(sl_cart *,const uint8_t *,size_t);
sl_result sl_cart_queue_action(sl_cart *,const uint8_t *,size_t);
sl_result sl_cart_queue_terminal(sl_cart *,const uint8_t *,size_t);
sl_result sl_cart_queue_input(sl_cart *,const uint8_t *,size_t);
sl_result sl_cart_take(sl_cart *,uint8_t out[SL_CART_PAYLOAD],size_t *);
#endif
