/*
 * @copyright Copyright © contributors to Project Ocre,
 * which has been established as Project Ocre a Series of LF Projects, LLC

 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

 */

/*
 * The functions of ocre_api.h on top of virtual files, which are in fixed places:
 *
 * /dev/timerfd        Timers
 * /dev/bus            Messages
 * /dev/gpio/NAME      A pin, which is a directory. For the functions without a name, NAME is PORT/PIN
 *
 * README.md has the options for them.
 */

#include "ocre_api.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/timerfd.h>
#include <time.h>
#include <unistd.h>

#define BUS "/dev/bus/"
#define GPIO "/dev/gpio/"
#define VALUE "/value"
#define EDGE "/edge"
#define MAX_PIN_NAME 32

/* Limits of the driver messages: a topic, and what a read of all of them returns */
#define MAX_TOPIC_NAME 64
#define MAX_MESSAGE 1024

/* If the program is too slow, only this many events of a timer wait */
#define MAX_PENDING 32

/* How long ocre_process_events() waits if there is nothing to do */
#define IDLE_MS 20

#define MAX_EVENTS_PER_CALL 5

struct timer
{
    bool used;
    int fd;
    uint64_t pending; /* How many times it has expired, without an event for it yet */
    timer_callback_func_t callback;
};

struct pin
{
    char name[MAX_PIN_NAME]; /* "" if it is not used */
    int port;                /* -1 if the program only knows the name */
    int number;
    bool output;
    int fd;
    int edge_fd; /* -1 if nobody waits for changes */
    gpio_callback_func_t callback;
};

struct subscription
{
    char *topic; /* The beginning of the topics */
    bool subscribed;
    message_callback_func_t callback;
};

static struct timer timers[OCRE_MAX_TIMERS + 1];
static struct pin pins[CONFIG_OCRE_GPIO_MAX_PINS];
static struct subscription subscriptions[OCRE_MAX_CALLBACKS];
static int bus_fd = -1;

/* Says which file is missing, because old programs only know that something failed */
static int open_file(const char *path, int flags)
{
    int fd = open(path, flags);

    if (fd < 0)
    {
        const int error = errno;
        fprintf(stderr, "ocre_api: %s: %s\n", path, strerror(error));
        errno = error;
    }

    return fd;
}

static int last_error(void)
{
    switch (errno)
    {
    case ENODEV:
    case ENOENT:
        return OCRE_ERROR_NOT_FOUND;
    case ENOMEM:
        return OCRE_ERROR_NO_MEMORY;
    default:
        return OCRE_ERROR_INVALID;
    }
}

// =============================================================================
// Timers
// =============================================================================

static struct timer *get_timer(int id)
{
    return id > 0 && id <= OCRE_MAX_TIMERS && timers[id].used ? &timers[id] : NULL;
}

/* In milliseconds. 0 stops it */
static int set_timer(int id, int first, int interval)
{
    struct timer *timer = get_timer(id);
    const struct itimerspec times = {
        .it_value = {.tv_sec = first / 1000, .tv_nsec = first % 1000 * 1000000},
        .it_interval = {.tv_sec = interval / 1000, .tv_nsec = interval % 1000 * 1000000},
    };

    if (!timer)
    {
        return OCRE_ERROR_INVALID;
    }

    timer->pending = 0;

    return timerfd_settime(timer->fd, 0, &times, NULL) ? last_error() : OCRE_SUCCESS;
}

int ocre_timer_create(int id)
{
    if (id <= 0 || id > OCRE_MAX_TIMERS)
    {
        return OCRE_ERROR_INVALID;
    }

    struct timer *timer = &timers[id];
    if (timer->used)
    {
        return OCRE_ERROR_BUSY;
    }

    timer->fd = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK);
    if (timer->fd < 0)
    {
        const int error = last_error();
        perror("ocre_api: /dev/timerfd");
        return error;
    }

    timer->used = true;
    timer->pending = 0;

    return OCRE_SUCCESS;
}

int ocre_timer_delete(int id)
{
    struct timer *timer = get_timer(id);

    if (!timer)
    {
        return OCRE_ERROR_INVALID;
    }

    close(timer->fd);
    timer->used = false;

    return OCRE_SUCCESS;
}

int ocre_timer_start(int id, int interval, int is_periodic)
{
    return interval > 0 ? set_timer(id, interval, is_periodic ? interval : 0) : OCRE_ERROR_INVALID;
}

int ocre_timer_stop(int id)
{
    return set_timer(id, 0, 0);
}

int ocre_timer_get_remaining(int id)
{
    const struct timer *timer = get_timer(id);
    struct itimerspec times;

    if (!timer || timerfd_gettime(timer->fd, &times))
    {
        return OCRE_ERROR_INVALID;
    }

    return (int)(times.it_value.tv_sec * 1000 + (times.it_value.tv_nsec + 999999) / 1000000);
}

static bool take_timer_event(int id, event_data_t *event)
{
    struct timer *timer = get_timer(id);
    uint64_t count;

    if (!timer)
    {
        return false;
    }

    if (read(timer->fd, &count, sizeof(count)) == sizeof(count))
    {
        timer->pending += count;
        timer->pending = timer->pending < MAX_PENDING ? timer->pending : MAX_PENDING;
    }

    if (!timer->pending)
    {
        return false;
    }

    timer->pending--;
    *event = (event_data_t){.type = OCRE_RESOURCE_TYPE_TIMER, .id = (uint32_t)id};

    return true;
}

int ocre_register_timer_callback(int timer_id, timer_callback_func_t callback)
{
    /* A program can do this before it creates the timer */
    if (timer_id < 0 || timer_id > OCRE_MAX_TIMERS || !callback)
    {
        return OCRE_ERROR_INVALID;
    }

    timers[timer_id].callback = callback;

    return OCRE_SUCCESS;
}

int ocre_unregister_timer_callback(int timer_id)
{
    if (timer_id < 0 || timer_id > OCRE_MAX_TIMERS)
    {
        return OCRE_ERROR_INVALID;
    }

    if (!timers[timer_id].callback)
    {
        return OCRE_ERROR_NOT_FOUND;
    }

    timers[timer_id].callback = NULL;

    return OCRE_SUCCESS;
}

// =============================================================================
// Pins
// =============================================================================

static struct pin *find_pin(const char *name)
{
    for (int i = 0; name && *name && i < CONFIG_OCRE_GPIO_MAX_PINS; i++)
    {
        if (!strcmp(pins[i].name, name))
        {
            return &pins[i];
        }
    }

    return NULL;
}

static struct pin *find_pin_number(int port, int number)
{
    for (int i = 0; port >= 0 && i < CONFIG_OCRE_GPIO_MAX_PINS; i++)
    {
        if (pins[i].name[0] && pins[i].port == port && pins[i].number == number)
        {
            return &pins[i];
        }
    }

    return NULL;
}

static int unregister_pin(struct pin *pin)
{
    if (!pin || pin->edge_fd < 0)
    {
        return OCRE_ERROR_INVALID;
    }

    close(pin->edge_fd);
    pin->edge_fd = -1;

    return OCRE_SUCCESS;
}

static int configure_pin(const char *name, int port, int number, int direction)
{
    const bool output = direction == OCRE_GPIO_DIR_OUTPUT;
    struct pin *pin = find_pin(name);
    char path[sizeof(GPIO) + MAX_PIN_NAME + sizeof(VALUE)];

    if (!name || !*name || strlen(name) >= MAX_PIN_NAME || (!output && direction != OCRE_GPIO_DIR_INPUT))
    {
        return OCRE_ERROR_INVALID;
    }

    snprintf(path, sizeof(path), GPIO "%s" VALUE, name);

    int fd = open_file(path, output ? O_RDWR : O_RDONLY);
    if (fd < 0)
    {
        return last_error();
    }

    if (pin)
    {
        close(pin->fd);
        unregister_pin(pin);
    }

    for (int i = 0; !pin && i < CONFIG_OCRE_GPIO_MAX_PINS; i++)
    {
        pin = pins[i].name[0] ? NULL : &pins[i];
    }

    if (!pin)
    {
        close(fd);
        return OCRE_ERROR_NO_MEMORY;
    }

    *pin = (struct pin){
        .port = port, .number = number, .output = output, .fd = fd, .edge_fd = -1, .callback = pin->callback};
    strcpy(pin->name, name);

    return OCRE_SUCCESS;
}

static int set_pin(const struct pin *pin, bool level)
{
    if (!pin || !pin->output)
    {
        return OCRE_ERROR_INVALID;
    }

    return pwrite(pin->fd, level ? "1" : "0", 1, 0) == 1 ? OCRE_SUCCESS : last_error();
}

static int get_pin(const struct pin *pin)
{
    char level;

    if (!pin || pread(pin->fd, &level, 1, 0) != 1)
    {
        return OCRE_ERROR_INVALID;
    }

    return level == '1' ? OCRE_GPIO_PIN_SET : OCRE_GPIO_PIN_RESET;
}

static int toggle_pin(const struct pin *pin)
{
    const int level = get_pin(pin);

    return level < 0 ? level : set_pin(pin, level == OCRE_GPIO_PIN_RESET);
}

static int register_pin(struct pin *pin)
{
    char path[sizeof(GPIO) + MAX_PIN_NAME + sizeof(EDGE)];

    if (!pin || pin->output)
    {
        return OCRE_ERROR_INVALID;
    }

    if (pin->edge_fd < 0)
    {
        snprintf(path, sizeof(path), GPIO "%s" EDGE, pin->name);
        pin->edge_fd = open_file(path, O_RDONLY | O_NONBLOCK);
    }

    return pin->edge_fd < 0 ? last_error() : OCRE_SUCCESS;
}

static bool take_pin_event(const struct pin *pin, event_data_t *event)
{
    char level[2];

    if (!pin->name[0] || pin->edge_fd < 0 || read(pin->edge_fd, level, sizeof(level)) <= 0)
    {
        return false;
    }

    *event = (event_data_t){
        .type = OCRE_RESOURCE_TYPE_GPIO,
        .id = (uint32_t)pin->number,
        .port = (uint32_t)pin->port,
        .state = level[0] == '1' ? OCRE_GPIO_PIN_SET : OCRE_GPIO_PIN_RESET,
    };

    return true;
}

int ocre_gpio_init(void)
{
    return OCRE_SUCCESS;
}

int ocre_gpio_configure(int port, int pin, int direction)
{
    char name[MAX_PIN_NAME];

    if (port < 0 || pin < 0)
    {
        return OCRE_ERROR_INVALID;
    }

    snprintf(name, sizeof(name), "%d/%d", port, pin);

    return configure_pin(name, port, pin, direction);
}

int ocre_gpio_pin_set(int port, int pin, ocre_gpio_pin_state_t state)
{
    return set_pin(find_pin_number(port, pin), state != OCRE_GPIO_PIN_RESET);
}

ocre_gpio_pin_state_t ocre_gpio_pin_get(int port, int pin)
{
    return (ocre_gpio_pin_state_t)get_pin(find_pin_number(port, pin));
}

int ocre_gpio_pin_toggle(int port, int pin)
{
    return toggle_pin(find_pin_number(port, pin));
}

int ocre_gpio_register_callback(int port, int pin)
{
    return register_pin(find_pin_number(port, pin));
}

int ocre_gpio_unregister_callback(int port, int pin)
{
    return unregister_pin(find_pin_number(port, pin));
}

int ocre_gpio_configure_by_name(const char *name, int direction)
{
    return configure_pin(name, -1, -1, direction);
}

int ocre_gpio_set_by_name(const char *name, int state)
{
    return set_pin(find_pin(name), state != OCRE_GPIO_PIN_RESET);
}

int ocre_gpio_get_by_name(const char *name)
{
    return get_pin(find_pin(name));
}

int ocre_gpio_toggle_by_name(const char *name)
{
    return toggle_pin(find_pin(name));
}

int ocre_gpio_register_callback_by_name(const char *name)
{
    return register_pin(find_pin(name));
}

int ocre_gpio_unregister_callback_by_name(const char *name)
{
    return unregister_pin(find_pin(name));
}

int ocre_register_gpio_callback(int pin, int port, gpio_callback_func_t callback)
{
    struct pin *found = find_pin_number(port, pin);

    if (!found || !callback)
    {
        return OCRE_ERROR_INVALID;
    }

    found->callback = callback;

    return register_pin(found);
}

int ocre_unregister_gpio_callback(int pin, int port)
{
    struct pin *found = find_pin_number(port, pin);

    if (!found || !found->callback)
    {
        return OCRE_ERROR_NOT_FOUND;
    }

    found->callback = NULL;

    return unregister_pin(found);
}

// =============================================================================
// Messages
// =============================================================================

/*
 * The driver messages only allows names with a-z, 0-9, '.', '_' and '-', that do not begin with '.'. So '/' becomes '.',
 * and other characters become '_' and two hexadecimal digits: "Home/Room 1" is "_48ome._52oom_201".
 */

static bool encode_topic(const char *topic, char *name)
{
    size_t used = 0;

    for (const char *c = topic; *c; c++)
    {
        char text[4] = {*c == '/' ? '.' : *c};

        if (!((*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == '-' || (*c == '/' && c != topic)))
        {
            snprintf(text, sizeof(text), "_%02x", (unsigned char)*c);
        }

        if (used + strlen(text) > MAX_TOPIC_NAME)
        {
            return false;
        }

        strcpy(name + used, text);
        used += strlen(text);
    }

    return used > 0;
}

/* Names that come from other programs can have a '_' that means nothing else */
static void decode_topic(char *name)
{
    char *to = name;

    for (const char *from = name; *from; from++, to++)
    {
        const char digits[] = {from[1], from[1] ? from[2] : '\0', '\0'};

        if (*from == '_' && strspn(digits, "0123456789abcdef") == 2 && strcmp(digits, "00"))
        {
            *to = (char)strtoul(digits, NULL, 16);
            from += 2;
        }
        else
        {
            *to = *from == '.' ? '/' : *from;
        }
    }

    *to = '\0';
}

static struct subscription *find_subscription(const char *topic)
{
    for (int i = 0; i < OCRE_MAX_CALLBACKS; i++)
    {
        if (subscriptions[i].topic && !strcmp(subscriptions[i].topic, topic))
        {
            return &subscriptions[i];
        }
    }

    return NULL;
}

/* Finds it, or adds it */
static struct subscription *add_subscription(const char *topic)
{
    struct subscription *subscription = find_subscription(topic);

    for (int i = 0; !subscription && i < OCRE_MAX_CALLBACKS; i++)
    {
        if (!subscriptions[i].topic)
        {
            subscriptions[i] = (struct subscription){.topic = strdup(topic)};
            return subscriptions[i].topic ? &subscriptions[i] : NULL;
        }
    }

    return subscription;
}

static bool matches(const struct subscription *subscription, const char *topic)
{
    return subscription->topic && !strncmp(subscription->topic, topic, strlen(subscription->topic));
}

static bool is_subscribed(const char *topic)
{
    for (int i = 0; i < OCRE_MAX_CALLBACKS; i++)
    {
        if (subscriptions[i].subscribed && matches(&subscriptions[i], topic))
        {
            return true;
        }
    }

    return false;
}

void ocre_msg_system_init(void)
{
}

int ocre_publish_message(const char *topic, const char *content_type, const void *payload, uint32_t payload_len)
{
    char path[sizeof(BUS) + MAX_TOPIC_NAME] = BUS;

    if (!topic || !content_type || !*content_type || strchr(content_type, '\n') || !payload || !payload_len ||
        !encode_topic(topic, path + strlen(BUS)))
    {
        return OCRE_ERROR_INVALID;
    }

    /* A message is only data, so the content type is its first line */
    const size_t type_len = strlen(content_type) + 1;
    if (payload_len > MAX_MESSAGE || type_len + payload_len > MAX_MESSAGE)
    {
        return OCRE_ERROR_INVALID;
    }

    char *message = malloc(type_len + payload_len);
    if (!message)
    {
        return OCRE_ERROR_NO_MEMORY;
    }

    memcpy(message, content_type, type_len - 1);
    message[type_len - 1] = '\n';
    memcpy(message + type_len, payload, payload_len);

    int rc = OCRE_SUCCESS;
    int fd = open_file(path, O_WRONLY);
    if (fd < 0 || write(fd, message, type_len + payload_len) < 0)
    {
        rc = last_error();
    }

    if (fd >= 0)
    {
        close(fd);
    }

    free(message);

    return rc;
}

int ocre_subscribe_message(const char *topic)
{
    if (!topic || !*topic)
    {
        return OCRE_ERROR_INVALID;
    }

    /* A subscription is for all the topics that begin with this, also for later ones. So get all of them. */
    if (bus_fd < 0)
    {
        bus_fd = open_file(BUS ".all", O_RDONLY | O_NONBLOCK);
        if (bus_fd < 0)
        {
            return last_error();
        }
    }

    struct subscription *subscription = add_subscription(topic);
    if (!subscription)
    {
        return OCRE_ERROR_NO_MEMORY;
    }

    subscription->subscribed = true;

    return OCRE_SUCCESS;
}

int ocre_messaging_free_module_event_data(uint32_t topic_offset, uint32_t content_offset, uint32_t payload_offset)
{
    free((void *)topic_offset);
    free((void *)content_offset);
    free((void *)payload_offset);

    return OCRE_SUCCESS;
}

static bool take_message_event(event_data_t *event)
{
    static uint32_t message_id = 0;
    static char data[MAX_TOPIC_NAME + 1 + MAX_MESSAGE + 1];
    ssize_t size;

    while (bus_fd >= 0 && (size = read(bus_fd, data, sizeof(data) - 1)) > 0)
    {
        /* The topic, the content type and the payload. Another program may have sent it without a content type. */
        char *type = memchr(data, '\n', size);
        if (!type)
        {
            continue;
        }

        *type++ = '\0';
        decode_topic(data);

        if (!is_subscribed(data))
        {
            continue;
        }

        char *payload = memchr(type, '\n', data + size - type);
        if (payload)
        {
            *payload++ = '\0';
        }
        else
        {
            payload = type;
            type = "";
        }

        const size_t payload_len = data + size - payload;
        char *topic_copy = strdup(data);
        /* Another program can send a longer one, but callbacks have a buffer of this size for it */
        char *type_copy = strndup(type, OCRE_MAX_CONTENT_TYPE_LEN - 1);
        char *payload_copy = calloc(1, payload_len + 1);

        if (!topic_copy || !type_copy || !payload_copy)
        {
            free(topic_copy);
            free(type_copy);
            free(payload_copy);
            return false;
        }

        memcpy(payload_copy, payload, payload_len);
        *event = (event_data_t){
            .type = OCRE_RESOURCE_TYPE_MESSAGE,
            .id = message_id++,
            .port = (uint32_t)topic_copy,
            .state = (uint32_t)type_copy,
            .extra = (uint32_t)payload_copy,
            .payload_len = (uint32_t)payload_len,
        };

        return true;
    }

    return false;
}

int ocre_register_message_callback(const char *topic, message_callback_func_t callback)
{
    if (!topic || !*topic || !callback)
    {
        return OCRE_ERROR_INVALID;
    }

    struct subscription *subscription = add_subscription(topic);
    if (!subscription)
    {
        return OCRE_ERROR_NO_MEMORY;
    }

    subscription->callback = callback;

    return OCRE_SUCCESS;
}

int ocre_unregister_message_callback(const char *topic)
{
    if (!topic || !*topic)
    {
        return OCRE_ERROR_INVALID;
    }

    struct subscription *subscription = find_subscription(topic);
    if (!subscription || !subscription->callback)
    {
        return OCRE_ERROR_NOT_FOUND;
    }

    subscription->callback = NULL;

    /* There is no function to end a subscription, so it stays */
    if (!subscription->subscribed)
    {
        free(subscription->topic);
        subscription->topic = NULL;
    }

    return OCRE_SUCCESS;
}

// =============================================================================
// Events
// =============================================================================

/* All the files with events are read without waiting. Each time, it begins after the last one that had an event, so a
 * fast timer does not stop the others. */
static bool take_event(event_data_t *event)
{
    enum
    {
        PINS = OCRE_MAX_TIMERS + 1,
        MESSAGES = PINS + CONFIG_OCRE_GPIO_MAX_PINS,
        COUNT,
    };
    static int last = 0;

    for (int i = 1; i <= COUNT; i++)
    {
        const int source = (last + i) % COUNT;

        if (source < PINS           ? take_timer_event(source, event)
            : source < MESSAGES ? take_pin_event(&pins[source - PINS], event)
                                : take_message_event(event))
        {
            last = source;
            return true;
        }
    }

    return false;
}

static void wait_for_event(int milliseconds)
{
    struct pollfd files[OCRE_MAX_TIMERS + CONFIG_OCRE_GPIO_MAX_PINS + 1];
    nfds_t count = 0;

    for (int id = 1; id <= OCRE_MAX_TIMERS; id++)
    {
        if (timers[id].used)
        {
            files[count++] = (struct pollfd){.fd = timers[id].fd, .events = POLLIN};
        }
    }

    for (int i = 0; i < CONFIG_OCRE_GPIO_MAX_PINS; i++)
    {
        if (pins[i].name[0] && pins[i].edge_fd >= 0)
        {
            files[count++] = (struct pollfd){.fd = pins[i].edge_fd, .events = POLLIN};
        }
    }

    if (bus_fd >= 0)
    {
        files[count++] = (struct pollfd){.fd = bus_fd, .events = POLLIN};
    }

    if (count)
    {
        poll(files, count, milliseconds);
    }
    else
    {
        ocre_sleep(milliseconds);
    }
}

static void handle_message(const event_data_t *event)
{
    const char *topic = (const char *)event->port;

    for (int i = 0; i < OCRE_MAX_CALLBACKS; i++)
    {
        if (subscriptions[i].callback && matches(&subscriptions[i], topic))
        {
            subscriptions[i].callback(topic, (const char *)event->state, (const void *)event->extra,
                                      event->payload_len);
            break;
        }
    }

    ocre_messaging_free_module_event_data(event->port, event->state, event->extra);
}

static void handle_event(const event_data_t *event)
{
    if (event->type == OCRE_RESOURCE_TYPE_TIMER)
    {
        if (timers[event->id].callback)
        {
            timers[event->id].callback();
        }
    }
    else if (event->type == OCRE_RESOURCE_TYPE_GPIO)
    {
        const struct pin *pin = find_pin_number((int)event->port, (int)event->id);

        if (pin && pin->callback)
        {
            pin->callback();
        }
    }
    else
    {
        handle_message(event);
    }
}

int ocre_get_event(uint32_t type_offset, uint32_t id_offset, uint32_t port_offset, uint32_t state_offset,
                   uint32_t extra_offset, uint32_t payload_len_offset)
{
    event_data_t event;

    if (!type_offset || !id_offset || !port_offset || !state_offset || !extra_offset || !payload_len_offset)
    {
        return OCRE_ERROR_INVALID;
    }

    if (!take_event(&event))
    {
        return OCRE_ERROR_NOT_FOUND;
    }

    *(uint32_t *)type_offset = event.type;
    *(uint32_t *)id_offset = event.id;
    *(uint32_t *)port_offset = event.port;
    *(uint32_t *)state_offset = event.state;
    *(uint32_t *)extra_offset = event.extra;
    *(uint32_t *)payload_len_offset = event.payload_len;

    return OCRE_SUCCESS;
}

void ocre_process_events(void)
{
    event_data_t event;
    int count = 0;

    while (count < MAX_EVENTS_PER_CALL && take_event(&event))
    {
        handle_event(&event);
        count++;
    }

    /* Programs call this in a loop, so do not use the whole processor */
    if (!count)
    {
        wait_for_event(IDLE_MS);
    }
}

int ocre_register_dispatcher(ocre_resource_type_t type, const char *function_name)
{
    /* The functions above do not need it. Who calls ocre_get_event() still has to do this. */
    return function_name && (type == OCRE_RESOURCE_TYPE_TIMER || type == OCRE_RESOURCE_TYPE_GPIO ||
                             type == OCRE_RESOURCE_TYPE_MESSAGE)
               ? OCRE_SUCCESS
               : OCRE_ERROR_INVALID;
}

// =============================================================================
// The rest
// =============================================================================

int ocre_sleep(int milliseconds)
{
    if (milliseconds < 0)
    {
        return OCRE_ERROR_INVALID;
    }

    const struct timespec time = {.tv_sec = milliseconds / 1000, .tv_nsec = milliseconds % 1000 * 1000000};

    nanosleep(&time, NULL);

    return OCRE_SUCCESS;
}

/* uname() is the one of the C library. Its structure has the same fields. */
