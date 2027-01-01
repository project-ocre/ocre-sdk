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
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#define LOG_FILE      "/log/syslog"
#define WEB_ROOT      "/web"
#define MAX_LINES     200
#define MQTT_HOST_DEFAULT "127.0.0.1"
#define MQTT_PORT_DEFAULT 1883

// Each connection needs some stack and memory, so there is a limit. The stack in CMakeLists.txt has room for them. The one
// that waits for clients is one of them
#define MAX_CONNECTIONS 20

// If somebody does not read what they get, it stays in the memory. With more than this, they miss the next lines
#define MAX_UNSENT (256 * 1024)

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
static bool log_finished = true;  // There was nothing more to read
static struct stat log_seen;      // What the system said about the file the last time
static char log_tail[64];         // The last bytes that were read, to recognize the file
static size_t log_tail_size;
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

  if (mqtt_ready && mqtt_conn->send.len < MAX_UNSENT) {
    struct mg_mqtt_opts pub = {0};
    pub.topic = mg_str("demo/syslog/lines");
    pub.message = mg_str_n(line, len);
    mg_mqtt_pub(mqtt_conn, &pub);
  }

  for (struct mg_connection *c = mgr->conns; c != NULL; c = c->next) {
    if (c->is_websocket && c->send.len < MAX_UNSENT) mg_ws_send(c, line, len, WEBSOCKET_OP_TEXT);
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

static void use_log(int fd, off_t position) {
  if (log_fd >= 0) close(log_fd);
  log_fd = fd;
  lseek(fd, position, SEEK_SET);
}

static void keep_tail(const char *buf, size_t len) {
  if (len > sizeof(log_tail)) {
    buf += len - sizeof(log_tail);
    len = sizeof(log_tail);
  }
  size_t old = sizeof(log_tail) - len;
  if (old > log_tail_size) old = log_tail_size;
  memmove(log_tail, log_tail + log_tail_size - old, old);
  memcpy(log_tail + old, buf, len);
  log_tail_size = old + len;
}

// Read the new lines of the open file. Returns false if there is more: the connections would wait for too long
static bool read_lines(struct mg_mgr *mgr) {
  bool finished = false;

  for (int count = 0; count < 64 && !finished; count++) {
    char buf[512];
    ssize_t r = read(log_fd, buf, sizeof(buf));
    finished = r <= 0;
    if (r > 0) keep_tail(buf, (size_t) r);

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
  return finished;
}

// On a device, a new file with the same name has the same number as the old one. So only the content can tell if this is
// still the same log
static bool is_same_log(int fd, off_t position) {
  char buf[sizeof(log_tail)];
  if (log_tail_size == 0) return position == 0;
  ssize_t r = pread(fd, buf, log_tail_size, position - log_tail_size);
  return r == (ssize_t) log_tail_size && memcmp(buf, log_tail, log_tail_size) == 0;
}

static bool is_changed(const struct stat *st) {
  return st->st_ino != log_seen.st_ino || st->st_size != log_seen.st_size ||
         st->st_mtim.tv_sec != log_seen.st_mtim.tv_sec || st->st_mtim.tv_nsec != log_seen.st_mtim.tv_nsec;
}

// The number of the file goes to *st. It can be another file than a moment before
static int open_log(struct stat *st) {
  struct stat opened;
  int fd = open(LOG_FILE, O_RDONLY);
  if (fd >= 0 && fstat(fd, &opened) != 0) {
    close(fd);
    return -1;
  }
  if (fd >= 0) st->st_ino = opened.st_ino;
  return fd;
}

// Look if there is something new in the log. The first time, these are the last lines
static void read_log(struct mg_mgr *mgr) {
  static int looks = 0;
  struct stat st;
  int fd = -1;

  if ((log_fd < 0 || log_finished) && stat(LOG_FILE, &st) == 0) {
    // Not every file system has the time of the last change. So from time to time, look into the file
    if (log_fd >= 0 && !is_changed(&st) && ++looks < 10) return;
    looks = 0;

    // With littlefs, a file that is open does not show what others write later, so open it again
    fd = open_log(&st);
  }

  if (fd < 0) {
    // There is more in the open one. Or it was removed or replaced, but the program that writes it still has it open
    if (log_fd >= 0) log_finished = read_lines(mgr);
    return;
  }

  if (log_fd < 0) {
    fprintf(stderr, "[LOG] Opened %s\n", LOG_FILE);
    use_log(fd, find_last_lines(fd, MAX_LINES));
  } else {
    off_t position = lseek(log_fd, 0, SEEK_CUR);
    bool is_other = st.st_ino != log_seen.st_ino;

    // First read the old file to its end
    if (is_other && !read_lines(mgr)) {
      log_finished = false;
      close(fd);
      return;
    }
    if (is_other || !is_same_log(fd, position)) {
      position = 0;
      linelen = 0;
      log_tail_size = 0;
    }
    use_log(fd, position);
  }

  log_seen = st;
  log_finished = read_lines(mgr);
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
  if (log_fd < 0) fprintf(stderr, "[LOG] Waiting for %s: %s\n", LOG_FILE, strerror(errno));

  for (;;) {
    mg_mgr_poll(&mgr, log_finished ? 100 : 0);
    read_log(&mgr);
  }
}
