/*
 * @copyright Copyright © contributors to Project Ocre,
 * which has been established as Project Ocre a Series of LF Projects, LLC
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */

#include <stdio.h>
#include "mongoose.h"

#define HTTP_PORT "8000"
#define LISTEN_ADDRESS "http://0.0.0.0:" HTTP_PORT

// Each connection needs some stack and memory, so there is a limit. The stack in CMakeLists.txt has room for them. The one
// that waits for clients is one of them
#define MAX_CONNECTIONS 20

unsigned int counter = 0;

static void limit_connections(struct mg_connection *c) {
  int count = 0;
  for (struct mg_connection *i = c->mgr->conns; i != NULL; i = i->next) count++;
  if (count > MAX_CONNECTIONS) c->is_closing = 1;
}

static void fn(struct mg_connection *c, int ev, void *ev_data) {
  if (ev == MG_EV_ACCEPT) {
    limit_connections(c);
  } else if (ev == MG_EV_HTTP_MSG) {
    struct mg_http_message *hm = (struct mg_http_message *) ev_data;
    
    if (mg_match(hm->uri, mg_str("/"), NULL) || mg_match(hm->uri, mg_str("/index.html"), NULL)) {
      mg_printf(c,
                "HTTP/1.1 200 OK\r\n"
                "Content-Type: text/html\r\n"
                "Transfer-Encoding: chunked\r\n\r\n");
      mg_http_printf_chunk(c,
        "<!DOCTYPE html>"
        "<html>"
        "<head><title>WASM Webserver Demo</title></head>"
        "<body>"
        "<h1>Hello, World!</h1>"
        "Refresh counter: %d"
        "</body>"
        "</html>", counter++);
      mg_http_printf_chunk(c, "");
      
    } else {
      mg_http_reply(c, 404, "", "Not Found\n");
    }
  } else if (ev == MG_EV_WS_MSG) {
    // Handle WebSocket messages (echo back)
    struct mg_ws_message *wm = (struct mg_ws_message *) ev_data;
    mg_ws_send(c, wm->data.buf, wm->data.len, WEBSOCKET_OP_TEXT);
  }
}

int main(void) {
  mg_log_set(MG_LL_ERROR);                     // Set log level
  setvbuf(stdout, NULL, _IONBF, 0);            // Disable stdout buffering
  struct mg_mgr mgr;                           // Event manager
  mg_mgr_init(&mgr);                           // Initialize event manager
  if (!mg_http_listen(&mgr, LISTEN_ADDRESS, fn, NULL)) { // Create HTTP listener
    fprintf(stderr, "Failed to listen on %s\n", LISTEN_ADDRESS);
    return 1;
  }

  printf("\n**********************************************\n");
  printf("Web server listening on port: %s\n", HTTP_PORT);
  printf("**********************************************\n");
  printf("To connect:\n");
  printf("1. Find the address of this device\n");
  printf("2. Open your web browser\n");
  printf("3. Navigate to: http://ADDRESS:%s\n", HTTP_PORT);
  printf("**********************************************\n");
  fflush(stdout);

  for (;;) mg_mgr_poll(&mgr, 1000);           // Infinite event loop
  mg_mgr_free(&mgr);
  return 0;
}