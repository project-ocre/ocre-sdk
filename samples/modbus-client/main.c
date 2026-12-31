/*
 * @copyright Copyright © contributors to Project Ocre,
 * which has been established as Project Ocre a Series of LF Projects, LLC
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */

#include "mongoose.h"

#define MODBUS_TCP_PORT     "1502"
#define MODBUS_TCP_ADDRESS  "tcp://0.0.0.0:" MODBUS_TCP_PORT

#define MODBUS_HEADER_SIZE   7
#define MODBUS_MAX_SIZE      260  // The longest request, with its header
#define MODBUS_MAX_REGISTERS 64

// Each connection needs some stack and memory, so there is a limit. The stack in CMakeLists.txt has room for them. The one
// that waits for clients is one of them
#define MAX_CONNECTIONS 20

static uint16_t holding_registers[MODBUS_MAX_REGISTERS] = {0};

// Utility to split float into two 16-bit words (assuming IEEE 754 and little endian)
void float_to_registers(float value, uint16_t *reg_out) {
    union {
        float f;
        uint16_t u16[2];
    } u;
    u.f = value;

    // Store low word first (Modbus register 0 = lower 16 bits)
    reg_out[0] = u.u16[0];
    reg_out[1] = u.u16[1];
}

static void send_exception(struct mg_connection *c, uint8_t unit_id,
                           uint16_t transaction_id, uint8_t function_code, uint8_t exception_code) {
    uint8_t response[9] = {
        (transaction_id >> 8), (transaction_id & 0xFF),
        0x00, 0x00, // Protocol ID
        0x00, 0x03, // Length
        unit_id,
        (function_code | 0x80),
        exception_code
    };
    mg_send(c, response, sizeof(response));
}

// One complete request
static void handle_modbus(struct mg_connection *c, const uint8_t *buf, size_t len) {
    uint16_t transaction_id = (buf[0] << 8) | buf[1];
    uint8_t unit_id = buf[6];
    uint8_t function_code = buf[7];

    switch (function_code) {
        case 0x03: { // Read Holding Registers
            if (len != MODBUS_HEADER_SIZE + 5) {
                send_exception(c, unit_id, transaction_id, function_code, 0x03); // Illegal data value
                return;
            }

            uint16_t start = (buf[8] << 8) | buf[9];
            uint16_t count = (buf[10] << 8) | buf[11];

            if (count == 0 || count > 125) {
                send_exception(c, unit_id, transaction_id, function_code, 0x03);
                return;
            }

            if (start + count > MODBUS_MAX_REGISTERS) {
                send_exception(c, unit_id, transaction_id, function_code, 0x02); // Illegal data address
                return;
            }

            uint8_t response[260];
            size_t res_len = 0;
            response[res_len++] = buf[0]; response[res_len++] = buf[1]; // Transaction ID
            response[res_len++] = 0x00; response[res_len++] = 0x00;     // Protocol ID
            response[res_len++] = 0x00;
            response[res_len++] = 3 + count * 2;                        // Length
            response[res_len++] = unit_id;
            response[res_len++] = function_code;
            response[res_len++] = count * 2;

            for (uint16_t i = 0; i < count; i++) {
                response[res_len++] = holding_registers[start + i] >> 8;
                response[res_len++] = holding_registers[start + i] & 0xFF;
            }

            mg_send(c, response, res_len);
            break;
        }

        case 0x06: { // Write Single Register
            if (len != MODBUS_HEADER_SIZE + 5) {
                send_exception(c, unit_id, transaction_id, function_code, 0x03);
                return;
            }

            uint16_t reg = (buf[8] << 8) | buf[9];
            uint16_t value = (buf[10] << 8) | buf[11];

            if (reg >= MODBUS_MAX_REGISTERS) {
                send_exception(c, unit_id, transaction_id, function_code, 0x02);
                return;
            }

            holding_registers[reg] = value;
            mg_send(c, buf, len); // Echo original request
            break;
        }

        default:
            send_exception(c, unit_id, transaction_id, function_code, 0x01); // Illegal function
            break;
    }
}

// TCP has no messages: a request can arrive in several parts, and several requests can arrive together
static void handle_received(struct mg_connection *c) {
    while (c->recv.len >= MODBUS_HEADER_SIZE) {
        const uint8_t *buf = c->recv.buf;
        size_t len = 6 + ((buf[4] << 8) | buf[5]);  // The length in the header begins with the unit ID

        if (buf[2] || buf[3] || len < MODBUS_HEADER_SIZE + 1 || len > MODBUS_MAX_SIZE) {
            c->is_closing = 1;  // This is not Modbus
            return;
        }

        if (c->recv.len < len) return;

        handle_modbus(c, buf, len);
        mg_iobuf_del(&c->recv, 0, len);
    }
}

static void limit_connections(struct mg_connection *c) {
    int count = 0;
    for (struct mg_connection *i = c->mgr->conns; i != NULL; i = i->next) count++;
    if (count > MAX_CONNECTIONS) c->is_closing = 1;
}

static void modbus_slave_handler(struct mg_connection *c, int ev, void *ev_data) {
    if (ev == MG_EV_ACCEPT) limit_connections(c);
    if (ev == MG_EV_READ) handle_received(c);
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);             // Logs don't show up reliably so disable stdout buffering

    struct mg_mgr mgr;
    mg_mgr_init(&mgr);
    if (!mg_listen(&mgr, MODBUS_TCP_ADDRESS, modbus_slave_handler, NULL)) {
        fprintf(stderr, "Failed to listen on %s\n", MODBUS_TCP_ADDRESS);
        return 1;
    }

    printf("Modbus Listening on %s\n", MODBUS_TCP_ADDRESS);
    
    for (;;) {
        mg_mgr_poll(&mgr, 1000);
    }
    
    mg_mgr_free(&mgr);
    return 0;
}
