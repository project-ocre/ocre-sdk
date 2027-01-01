/*
 * @copyright Copyright © contributors to Project Ocre,
 * which has been established as Project Ocre a Series of LF Projects, LLC
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#define MODBUS_TCP_PORT      1502

#define MODBUS_HEADER_SIZE   7
#define MODBUS_MAX_SIZE      260  // The longest request, with its header
#define MODBUS_MAX_REGISTERS 64
#define MODBUS_MAX_ANSWER    (MODBUS_HEADER_SIZE + 2 + 2 * MODBUS_MAX_REGISTERS)

// Each one needs about 400 bytes, also if nobody uses it. And poll() needs some stack for each one. CMakeLists.txt has
// the size of the memory and of the stack
#define MAX_CLIENTS          19

// How long to wait after accept() has failed, in milliseconds
#define ACCEPT_PAUSE         1000

struct client {
    int fd;  // -1 if this place is free
    size_t received;
    size_t answer_size;  // 0 if there is no answer to send
    size_t sent;         // How much of the answer is already sent
    uint8_t request[MODBUS_MAX_SIZE];
    uint8_t answer[MODBUS_MAX_ANSWER];
};

static struct client clients[MAX_CLIENTS];
static uint16_t holding_registers[MODBUS_MAX_REGISTERS];

static void set_answer(struct client *c, const uint8_t *data, size_t size) {
    memcpy(c->answer, data, size);
    c->answer_size = size;
    c->sent = 0;
}

static void set_exception(struct client *c, uint8_t unit_id,
                          uint16_t transaction_id, uint8_t function_code, uint8_t exception_code) {
    uint8_t response[9] = {
        (transaction_id >> 8), (transaction_id & 0xFF),
        0x00, 0x00, // Protocol ID
        0x00, 0x03, // Length
        unit_id,
        (function_code | 0x80),
        exception_code
    };
    set_answer(c, response, sizeof(response));
}

// One complete request. There is always an answer
static void handle_modbus(struct client *c, const uint8_t *buf, size_t len) {
    uint16_t transaction_id = (buf[0] << 8) | buf[1];
    uint8_t unit_id = buf[6];
    uint8_t function_code = buf[7];

    switch (function_code) {
        case 0x03: { // Read Holding Registers
            if (len != MODBUS_HEADER_SIZE + 5) {
                set_exception(c, unit_id, transaction_id, function_code, 0x03); // Illegal data value
                return;
            }

            uint16_t start = (buf[8] << 8) | buf[9];
            uint16_t count = (buf[10] << 8) | buf[11];

            if (count == 0 || count > 125) {
                set_exception(c, unit_id, transaction_id, function_code, 0x03);
                return;
            }

            if (start + count > MODBUS_MAX_REGISTERS) {
                set_exception(c, unit_id, transaction_id, function_code, 0x02); // Illegal data address
                return;
            }

            uint8_t response[MODBUS_MAX_ANSWER];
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

            set_answer(c, response, res_len);
            break;
        }

        case 0x06: { // Write Single Register
            if (len != MODBUS_HEADER_SIZE + 5) {
                set_exception(c, unit_id, transaction_id, function_code, 0x03);
                return;
            }

            uint16_t reg = (buf[8] << 8) | buf[9];
            uint16_t value = (buf[10] << 8) | buf[11];

            if (reg >= MODBUS_MAX_REGISTERS) {
                set_exception(c, unit_id, transaction_id, function_code, 0x02);
                return;
            }

            holding_registers[reg] = value;
            set_answer(c, buf, len); // Echo original request
            break;
        }

        default:
            set_exception(c, unit_id, transaction_id, function_code, 0x01); // Illegal function
            break;
    }
}

// Send as much of the answer as possible now. Returns false if the connection is broken
static bool send_answer(struct client *c) {
    while (c->sent < c->answer_size) {
        ssize_t size = send(c->fd, c->answer + c->sent, c->answer_size - c->sent, 0);
        if (size < 0) return errno == EAGAIN;
        c->sent += size;
    }

    c->answer_size = 0;
    return true;
}

// Called when poll() has something for this client. Returns false to close the connection
static bool handle_client(struct client *c) {
    // While there is an answer to send, nothing more is received. So a client that does not read its answers only stops
    // itself, and not the others. If there is none, the request is not complete yet, so the buffer has space
    if (!c->answer_size) {
        ssize_t size = recv(c->fd, c->request + c->received, sizeof(c->request) - c->received, 0);
        if (size == 0) return false;  // The client has closed it, maybe in the middle of a request
        if (size < 0) return errno == EAGAIN;
        c->received += size;
    }

    // TCP has no messages: a request can arrive in several parts, and several requests can arrive together
    for (;;) {
        if (!send_answer(c)) return false;
        if (c->answer_size) return true;  // poll() tells when the rest can be sent

        if (c->received < MODBUS_HEADER_SIZE) return true;

        const uint8_t *buf = c->request;
        size_t len = 6 + ((buf[4] << 8) | buf[5]);  // The length in the header begins with the unit ID

        // This is not Modbus
        if (buf[2] || buf[3] || len < MODBUS_HEADER_SIZE + 1 || len > MODBUS_MAX_SIZE) return false;

        if (c->received < len) return true;

        handle_modbus(c, buf, len);
        c->received -= len;
        memmove(c->request, c->request + len, c->received);
    }
}

// Returns false if accept() has failed
static bool accept_client(int server) {
    int fd = accept4(server, NULL, NULL, SOCK_NONBLOCK);
    if (fd < 0) return errno == EAGAIN;  // The client is already gone

    for (int i = 0; i < MAX_CLIENTS; i++) {
        struct client *c = &clients[i];
        if (c->fd < 0) {
            c->fd = fd;
            c->received = 0;
            c->answer_size = 0;
            return true;
        }
    }

    close(fd);  // There are too many
    return true;
}

static int start_server(void) {
    struct sockaddr_in address = {
        .sin_family = AF_INET,
        .sin_addr.s_addr = htonl(INADDR_ANY),
        .sin_port = htons(MODBUS_TCP_PORT),
    };
    // A client can be gone before accept(), which must not wait for the next one then
    int fd = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK, 0);

    if (fd < 0 || bind(fd, (struct sockaddr *)&address, sizeof(address)) || listen(fd, MAX_CLIENTS)) {
        fprintf(stderr, "Failed to listen on tcp://0.0.0.0:%d: %s\n", MODBUS_TCP_PORT, strerror(errno));
        return -1;
    }

    return fd;
}

int main(void) {
    setvbuf(stdout, NULL, _IOLBF, 0);  // Each line is in the log at once

    int server = start_server();
    if (server < 0) return 1;

    for (int i = 0; i < MAX_CLIENTS; i++) clients[i].fd = -1;

    printf("Modbus Listening on tcp://0.0.0.0:%d\n", MODBUS_TCP_PORT);

    bool failed = false;  // The last accept()
    bool pause = false;   // Do not look at the server now

    for (;;) {
        // poll() ignores the ones with the descriptor -1. The last one is the server
        struct pollfd fds[MAX_CLIENTS + 1];

        for (int i = 0; i < MAX_CLIENTS; i++) {
            fds[i].fd = clients[i].fd;
            fds[i].events = clients[i].answer_size ? POLLOUT : POLLIN;
        }

        fds[MAX_CLIENTS].fd = pause ? -1 : server;
        fds[MAX_CLIENTS].events = POLLIN;

        if (poll(fds, MAX_CLIENTS + 1, pause ? ACCEPT_PAUSE : -1) < 0) {
            perror("poll");
            return 1;
        }

        pause = false;

        for (int i = 0; i < MAX_CLIENTS; i++) {
            if (clients[i].fd >= 0 && fds[i].revents && !handle_client(&clients[i])) {
                close(clients[i].fd);
                clients[i].fd = -1;
            }
        }

        // A device can have fewer connections than MAX_CLIENTS. Then accept() fails, and the client continues to wait.
        // So poll() would return at once, again and again. The pause prevents this, and ends before if a client leaves
        if (fds[MAX_CLIENTS].revents) {
            pause = !accept_client(server);
            if (pause && !failed) perror("accept");  // Only the first time
            failed = pause;
        }
    }
}
