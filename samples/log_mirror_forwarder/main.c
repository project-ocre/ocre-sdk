/*
 * @copyright Copyright © contributors to Project Ocre,
 * which has been established as Project Ocre a Series of LF Projects, LLC
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */

// main.c – A log file in a web page, with new lines over a WebSocket, and forwarded to an MQTT server
// Mongoose 7.x
#include "mongoose.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>

#define LOG_FILE      "/log/syslog"
#define WEB_ROOT      "/web"
#define MAX_LINES     200
#define MQTT_HOST_DEFAULT "127.0.0.1"
#define MQTT_PORT_DEFAULT 1883

// Each connection needs some stack and memory, so there is a limit. The stack in CMakeLists.txt has room for them. The one
// that waits for clients is one of them
#define MAX_CONNECTIONS 20

// ===== In-memory ring (last 200 lines) =====
static char *lines[MAX_LINES];
static int line_count = 0;

// ===== MQTT state =====
static struct mg_connection *mqtt_conn = NULL;
static int mqtt_ready = 0;
static char mqtt_host[128] = MQTT_HOST_DEFAULT;
static int mqtt_port = MQTT_PORT_DEFAULT;

// ===== WebSocket state =====
static int ws_clients = 0;

// ===== Log =====
static int log_fd = -1;
static char linebuf[4096];
static size_t linelen = 0;

static void store_line(const char *line, size_t len) {
  char *copy = strndup(line, len);
  if (!copy) return;
  if (line_count == MAX_LINES) {
    free(lines[0]);
    memmove(lines, lines + 1, sizeof(lines[0]) * (MAX_LINES - 1));
    line_count--;
  }
  lines[line_count++] = copy;
}

// Store a new line, and send it to the MQTT server and to the browsers
static void process_new_line(struct mg_mgr *mgr, const char *line, size_t len) {
  store_line(line, len);

  if (mqtt_ready) {
    struct mg_mqtt_opts pub = {0};
    pub.topic = mg_str("demo/syslog/lines");
    pub.message = mg_str_n(line, len);
    mg_mqtt_pub(mqtt_conn, &pub);
  }

  for (struct mg_connection *c = mgr->conns; c != NULL; c = c->next) {
    if (c->is_websocket) mg_ws_send(c, line, len, WEBSOCKET_OP_TEXT);
  }
}

// Where the last lines of the file begin
static off_t find_last_lines(int fd, int keep) {
  char buf[512];
  off_t pos = lseek(fd, 0, SEEK_END);
  int newlines = 0;

  while (pos > 0) {
    size_t size = pos < (off_t) sizeof(buf) ? (size_t) pos : sizeof(buf);
    if (pread(fd, buf, size, pos - size) != (ssize_t) size) break;
    for (size_t i = size; i > 0; i--) {
      if (buf[i - 1] == '\n' && ++newlines > keep) return pos - size + i;
    }
    pos -= size;
  }
  return pos;
}

// Read what is new in the log. The first time, these are the last lines
static void read_log(struct mg_mgr *mgr) {
  if (log_fd < 0) {
    log_fd = open(LOG_FILE, O_RDONLY);
    if (log_fd < 0) return;
    lseek(log_fd, find_last_lines(log_fd, MAX_LINES), SEEK_SET);
    fprintf(stderr, "[LOG] Opened %s\n", LOG_FILE);
  }

  // If the file is shorter than before, somebody has written it again from the beginning
  struct stat st;
  if (fstat(log_fd, &st) == 0 && st.st_size < lseek(log_fd, 0, SEEK_CUR)) {
    lseek(log_fd, 0, SEEK_SET);
    linelen = 0;
  }

  // Not more than 128 KB, so that the connections do not wait for too long
  for (int count = 0; count < 256; count++) {
    char buf[512];
    ssize_t r = read(log_fd, buf, sizeof(buf));
    if (r <= 0) break;

    for (ssize_t i = 0; i < r; i++) {
      if (buf[i] == '\0') continue;  // The lines are strings
      linebuf[linelen++] = buf[i];
      if (linelen == sizeof(linebuf)) linebuf[linelen - 1] = '\n';  // Split a line that is too long
      if (linebuf[linelen - 1] == '\n') {
        process_new_line(mgr, linebuf, linelen);
        linelen = 0;
      }
    }
  }
}

// ===== MQTT =====
static void mqtt_handler(struct mg_connection *c, int ev, void *ev_data) {
  (void) ev_data;
  if (c != mqtt_conn) return;  // An older one, which was replaced
  if (ev == MG_EV_MQTT_OPEN) mqtt_ready = 1;
  if (ev == MG_EV_CLOSE) {
    mqtt_ready = 0;
    mqtt_conn = NULL;
  }
}

static void mqtt_connect(struct mg_mgr *mgr) {
  char url[160];
  snprintf(url, sizeof(url), "mqtt://%s:%d", mqtt_host, mqtt_port);
  struct mg_mqtt_opts opts = {0};
  if (mqtt_conn) mqtt_conn->is_closing = 1;
  mqtt_ready = 0;
  mqtt_conn = mg_mqtt_connect(mgr, url, &opts, mqtt_handler, NULL);
}

// ===== HTTP helpers =====
static void serve_config(struct mg_connection *c, struct mg_http_message *hm, struct mg_mgr *mgr) {
  char hostbuf[128], portbuf[16];
  int okh = mg_http_get_var(&hm->body, "host", hostbuf, sizeof(hostbuf));
  int okp = mg_http_get_var(&hm->body, "port", portbuf, sizeof(portbuf));
  if (okh > 0 && okp > 0) {
    strncpy(mqtt_host, hostbuf, sizeof(mqtt_host) - 1);
    mqtt_host[sizeof(mqtt_host) - 1] = 0;
    mqtt_port = atoi(portbuf);
    mqtt_connect(mgr);
    mg_http_reply(c, 200, "Content-Type: application/json\r\n", "{\"ok\":true}\n");
  } else {
    mg_http_reply(c, 400, "Content-Type: application/json\r\n", "{\"ok\":false,\"error\":\"missing host or port\"}\n");
  }
}

static void serve_status(struct mg_connection *c) {
  mg_http_reply(
    c, 200, "Content-Type: application/json\r\nCache-Control: no-store\r\n",
    "{"
      "\"mqtt_host\":%m,"
      "\"mqtt_port\":%d,"
      "\"mqtt_ready\":%s,"
      "\"ws_clients\":%d"
    "}\n",
    MG_ESC(mqtt_host), mqtt_port, mqtt_ready ? "true" : "false", ws_clients
  );
}

static void serve_log(struct mg_connection *c) {
  mg_printf(c, "HTTP/1.1 200 OK\r\nContent-Type: text/plain; charset=utf-8\r\n"
               "Cache-Control: no-store\r\nTransfer-Encoding: chunked\r\n\r\n");
  for (int i = 0; i < line_count; i++) mg_http_write_chunk(c, lines[i], strlen(lines[i]));
  mg_http_write_chunk(c, "", 0);
}

static void serve_download(struct mg_connection *c, struct mg_http_message *hm) {
  struct mg_http_serve_opts opts = {
    .extra_headers = "Content-Type: text/plain\r\n"
                     "Content-Disposition: attachment; filename=\"syslog\"\r\n"
  };
  mg_http_serve_file(c, hm, LOG_FILE, &opts);
}

static void limit_connections(struct mg_connection *c) {
  int count = 0;
  for (struct mg_connection *i = c->mgr->conns; i != NULL; i = i->next) count++;
  if (count > MAX_CONNECTIONS) c->is_closing = 1;
}

// ===== HTTP/WS handler =====
static void ev_handler(struct mg_connection *c, int ev, void *ev_data) {
  switch (ev) {
    case MG_EV_ACCEPT:
      limit_connections(c);
      break;
    case MG_EV_HTTP_MSG: {
      struct mg_http_message *hm = (struct mg_http_message *) ev_data;
      fprintf(stderr, "[HTTP] %.*s %.*s\n",
              (int) hm->method.len, hm->method.buf,
              (int) hm->uri.len, hm->uri.buf);

      if (mg_match(hm->uri, mg_str("/ws"), NULL)) {
        fprintf(stderr, "[WS] Upgrade requested\n");
        mg_ws_upgrade(c, hm, NULL);
        return;
      }
      if (mg_match(hm->uri, mg_str("/log"), NULL)) { serve_log(c); return; }
      if (mg_match(hm->uri, mg_str("/download"), NULL)) { serve_download(c, hm); return; }
      if (mg_match(hm->uri, mg_str("/config"), NULL)) { serve_config(c, hm, c->mgr); return; }
      if (mg_match(hm->uri, mg_str("/status"), NULL)) { serve_status(c); return; }

      struct mg_http_serve_opts opts = {
        .root_dir = WEB_ROOT,
        .extra_headers = "Cache-Control: no-store\r\n"
      };
      mg_http_serve_dir(c, hm, &opts);
      break;
    }
    case MG_EV_WS_OPEN:
      ws_clients++;
      fprintf(stderr, "[WS] Client connected (total %d)\n", ws_clients);

      // First the lines that are already there
      for (int i = 0; i < line_count; i++) {
        mg_ws_send(c, lines[i], strlen(lines[i]), WEBSOCKET_OP_TEXT);
      }
      break;
    case MG_EV_WS_MSG:
    {
      struct mg_ws_message *wm = (struct mg_ws_message *) ev_data;
      fprintf(stderr, "[WS] Message from client: %.*s\n", (int) wm->data.len, wm->data.buf);
      break;
    }
    case MG_EV_CLOSE:
      if (c->is_websocket && ws_clients > 0) {
        ws_clients--;
        fprintf(stderr, "[WS] Client disconnected (total %d)\n", ws_clients);
      }
      break;
    case MG_EV_ERROR:
      fprintf(stderr, "[ERR] Connection error: %s\n", (char *) ev_data);
      break;
  }
}

int main(void) {
  struct mg_mgr mgr;
  mg_mgr_init(&mgr);
  const char *addr = "http://0.0.0.0:8000";
  if (!mg_http_listen(&mgr, addr, ev_handler, NULL)) {
    fprintf(stderr, "Failed to listen on %s\n", addr);
    return 1;
  }
  fprintf(stderr, "Serving static from %s and log from %s on %s\n", WEB_ROOT, LOG_FILE, addr);

  read_log(&mgr);
  if (log_fd < 0) fprintf(stderr, "[LOG] Waiting for %s\n", LOG_FILE);

  for (;;) {
    mg_mgr_poll(&mgr, 100);
    read_log(&mgr);
  }
}
