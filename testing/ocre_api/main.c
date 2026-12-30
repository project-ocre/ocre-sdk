/*
 * @copyright Copyright © contributors to Project Ocre,
 * which has been established as Project Ocre a Series of LF Projects, LLC

 * SPDX-License-Identifier: Apache-2.0

 */

/*
 * Test of the library ocre_api. It does not need a board: instead of the driver gpio, there is something else behind each
 * file of the two pins. LED and BUTTON are files of the host, and BUTTON contains "1". A topic has the changes of the
 * button:
 *
 * -D /dev/timerfd=timerfd -D /dev/bus=messages -D /dev/gpio/led0/value=bind,src=LED
 * -D /dev/gpio/2/13/value=bind,src=BUTTON,ro -D /dev/gpio/2/13/edge=messages,topic=button,ro
 *
 * The exit code is 0 if everything works.
 */

#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include <ocre_api.h>

#define CHECK(condition)                                                 \
    do                                                                   \
    {                                                                    \
        if (!(condition))                                                \
        {                                                                \
            fprintf(stderr, "line %d: %s\n", __LINE__, #condition);      \
            return 1;                                                    \
        }                                                                \
    } while (0)

static int fast, slow, pressed, received;
static char last_topic[OCRE_MAX_TOPIC_LEN], last_type[OCRE_MAX_CONTENT_TYPE_LEN], last_payload[OCRE_MAX_PAYLOAD_LEN];
static size_t type_len;
static uint32_t last_len;

static void on_fast(void)
{
    fast++;
}

static void on_slow(void)
{
    slow++;
}

static void on_press(void)
{
    pressed++;
}

static void on_message(const char *topic, const char *content_type, const void *payload, uint32_t payload_len)
{
    received++;
    strcpy(last_topic, topic);
    type_len = strlen(content_type);
    snprintf(last_type, sizeof(last_type), "%s", content_type);
    memcpy(last_payload, payload, payload_len);
    last_len = payload_len;
}

static void process(int milliseconds)
{
    struct timespec now;

    clock_gettime(CLOCK_MONOTONIC, &now);

    const int64_t end = now.tv_sec * 1000 + now.tv_nsec / 1000000 + milliseconds;

    do
    {
        ocre_process_events();
        clock_gettime(CLOCK_MONOTONIC, &now);
    } while (now.tv_sec * 1000 + now.tv_nsec / 1000000 < end);
}

static int test_timers(void)
{
    CHECK(ocre_timer_create(0) == OCRE_ERROR_INVALID);
    CHECK(ocre_timer_create(OCRE_MAX_TIMERS + 1) == OCRE_ERROR_INVALID);
    CHECK(ocre_timer_start(1, 10, 1) == OCRE_ERROR_INVALID);
    CHECK(ocre_register_timer_callback(1, on_fast) == OCRE_SUCCESS);
    CHECK(ocre_register_timer_callback(16, on_slow) == OCRE_SUCCESS);
    CHECK(ocre_timer_create(1) == OCRE_SUCCESS);
    CHECK(ocre_timer_create(1) == OCRE_ERROR_BUSY);
    CHECK(ocre_timer_create(16) == OCRE_SUCCESS);
    CHECK(ocre_timer_get_remaining(1) == 0);
    CHECK(ocre_timer_start(1, 0, 1) == OCRE_ERROR_INVALID);

    /* The first one is so fast that there is always an event. The other one still gets its own. */
    CHECK(ocre_timer_start(1, 1, 1) == OCRE_SUCCESS);
    CHECK(ocre_timer_start(16, 100, 0) == OCRE_SUCCESS);
    process(300);
    CHECK(fast > 50 && slow == 1);

    CHECK(ocre_timer_stop(1) == OCRE_SUCCESS);
    fast = 0;
    process(50);
    CHECK(fast == 0);

    /* The program is slow, but gets each one */
    CHECK(ocre_timer_start(1, 100, 1) == OCRE_SUCCESS);
    CHECK(ocre_timer_get_remaining(1) > 50 && ocre_timer_get_remaining(1) <= 100);
    ocre_sleep(550);
    ocre_process_events();
    CHECK(fast == 5);

    CHECK(ocre_unregister_timer_callback(1) == OCRE_SUCCESS);
    CHECK(ocre_unregister_timer_callback(1) == OCRE_ERROR_NOT_FOUND);
    CHECK(ocre_timer_delete(1) == OCRE_SUCCESS);
    CHECK(ocre_timer_delete(1) == OCRE_ERROR_INVALID);
    CHECK(ocre_timer_delete(16) == OCRE_SUCCESS);

    return 0;
}

static int publish(const char *topic, const char *text)
{
    return ocre_publish_message(topic, "text/plain", text, strlen(text) + 1);
}

static int test_messages(void)
{
    static char large[OCRE_MAX_PAYLOAD_LEN + 1];

    ocre_msg_system_init();
    CHECK(publish("Home/early", "x") == OCRE_SUCCESS);
    CHECK(ocre_register_message_callback("Home/", on_message) == OCRE_SUCCESS);
    CHECK(ocre_subscribe_message("Home/") == OCRE_SUCCESS);

    /* A name that the virtual files do not allow */
    CHECK(publish("Home/Room 1/a.b_c", "one\ntwo") == OCRE_SUCCESS);
    CHECK(publish("other/Home/", "x") == OCRE_SUCCESS);
    process(100);
    CHECK(received == 1);
    CHECK(!strcmp(last_topic, "Home/Room 1/a.b_c") && !strcmp(last_type, "text/plain"));
    CHECK(last_len == 8 && !memcmp(last_payload, "one\ntwo", 8));

    /* The largest one */
    memset(large, 'x', sizeof(large));
    CHECK(ocre_publish_message("Home/", "a/b", large, 1020) == OCRE_SUCCESS);
    CHECK(ocre_publish_message("Home/", "a/b", large, 1021) == OCRE_ERROR_INVALID);
    CHECK(ocre_publish_message("Home/", "a/b", large, UINT32_MAX) == OCRE_ERROR_INVALID);
    process(100);
    CHECK(received == 2 && last_len == 1020 && !strcmp(last_topic, "Home/") && !strcmp(last_type, "a/b"));

    /* A callback can have a buffer of OCRE_MAX_CONTENT_TYPE_LEN for the type, so a longer one is cut off */
    char long_type[2 * OCRE_MAX_CONTENT_TYPE_LEN + 1] = "";
    memset(long_type, 't', sizeof(long_type) - 1);
    CHECK(ocre_publish_message("Home/", long_type, "x", 2) == OCRE_SUCCESS);
    process(100);
    CHECK(received == 3 && last_len == 2 && !strcmp(last_payload, "x"));
    CHECK(type_len == OCRE_MAX_CONTENT_TYPE_LEN - 1 && !strncmp(last_type, long_type, type_len));

    /* From a program that does not use this library */
    CHECK(ocre_register_message_callback("temperature", on_message) == OCRE_SUCCESS);
    CHECK(ocre_subscribe_message("temperature") == OCRE_SUCCESS);
    int fd = open("/dev/bus/temperature.in_side", O_WRONLY);
    CHECK(fd >= 0 && write(fd, "21.5", 4) == 4 && !close(fd));
    process(100);
    CHECK(received == 4 && last_len == 4 && !memcmp(last_payload, "21.5", 4));
    CHECK(!strcmp(last_topic, "temperature/in_side") && !*last_type);

    CHECK(ocre_unregister_message_callback("Home/") == OCRE_SUCCESS);
    CHECK(ocre_unregister_message_callback("Home/") == OCRE_ERROR_NOT_FOUND);
    CHECK(publish("Home/x", "x") == OCRE_SUCCESS);
    process(100);
    CHECK(received == 4);
    CHECK(publish("", "x") == OCRE_ERROR_INVALID);
    CHECK(publish("THIS/TOPIC/IS/TOO/LONG/BECAUSE/OF/THE/LARGE/LETTERS", "x") == OCRE_ERROR_INVALID);

    return 0;
}

static int press(const char *level)
{
    int fd = open("/dev/bus/button", O_WRONLY);

    CHECK(fd >= 0 && write(fd, level, 2) == 2 && !close(fd));
    process(50);

    return 0;
}

static int test_pins(void)
{
    event_data_t event;

    CHECK(ocre_gpio_init() == OCRE_SUCCESS);
    CHECK(ocre_gpio_set_by_name("led0", 1) == OCRE_ERROR_INVALID);
    CHECK(ocre_gpio_configure_by_name("led1", OCRE_GPIO_DIR_OUTPUT) == OCRE_ERROR_NOT_FOUND);
    CHECK(ocre_gpio_configure_by_name("led0", OCRE_GPIO_DIR_OUTPUT) == OCRE_SUCCESS);
    CHECK(ocre_gpio_set_by_name("led0", OCRE_GPIO_PIN_SET) == OCRE_SUCCESS);
    CHECK(ocre_gpio_get_by_name("led0") == OCRE_GPIO_PIN_SET);
    CHECK(ocre_gpio_toggle_by_name("led0") == OCRE_SUCCESS);
    CHECK(ocre_gpio_get_by_name("led0") == OCRE_GPIO_PIN_RESET);
    CHECK(ocre_gpio_toggle_by_name("led0") == OCRE_SUCCESS);
    CHECK(ocre_gpio_get_by_name("led0") == OCRE_GPIO_PIN_SET);
    CHECK(ocre_gpio_register_callback_by_name("led0") == OCRE_ERROR_INVALID);

    CHECK(ocre_gpio_configure(2, 13, OCRE_GPIO_DIR_INPUT) == OCRE_SUCCESS);
    CHECK(ocre_gpio_pin_get(2, 13) == OCRE_GPIO_PIN_SET);
    CHECK(ocre_gpio_pin_set(2, 13, OCRE_GPIO_PIN_SET) == OCRE_ERROR_INVALID);
    CHECK(ocre_gpio_register_callback(2, 13) == OCRE_SUCCESS);
    CHECK(ocre_register_gpio_callback(13, 2, on_press) == OCRE_SUCCESS);
    CHECK(!press("0\n") && pressed == 1);
    CHECK(!press("1\n") && pressed == 2);

    /* The same, without the callback */
    int fd = open("/dev/bus/button", O_WRONLY);
    CHECK(fd >= 0 && write(fd, "1\n", 2) == 2 && !close(fd));
    ocre_sleep(50);
    CHECK(ocre_get_event((uint32_t)&event.type, (uint32_t)&event.id, (uint32_t)&event.port, (uint32_t)&event.state,
                         (uint32_t)&event.extra, (uint32_t)&event.payload_len) == OCRE_SUCCESS);
    CHECK(event.type == OCRE_RESOURCE_TYPE_GPIO && event.id == 13 && event.port == 2 && event.state == 1);

    CHECK(ocre_unregister_gpio_callback(13, 2) == OCRE_SUCCESS);
    CHECK(ocre_unregister_gpio_callback(13, 2) == OCRE_ERROR_NOT_FOUND);
    CHECK(!press("0\n") && pressed == 2);

    return 0;
}

int main(void)
{
    struct _ocre_posix_utsname name;

    CHECK(!test_timers());
    CHECK(!test_messages());
    CHECK(!test_pins());
    CHECK(!uname(&name) && name.sysname[0] && name.machine[0]);
    printf("ocre_api works\n");

    return 0;
}
