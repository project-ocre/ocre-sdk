/*
 * @copyright Copyright © contributors to Project Ocre,
 * which has been established as Project Ocre a Series of LF Projects, LLC

 * SPDX-License-Identifier: Apache-2.0

 */

// This example demonstrates a simple blinky application using the Ocre GPIO and timer APIs.
#include <stdio.h>
#include <stdbool.h>
#include "../../../ocre-sdk/ocre_api.h"


// Define the timer ID and interval for the periodic timer
#define TIMER_ID        1
#define TIMER_INTERVAL  50

// Define a common struct for configuring a GPIO pin 
typedef struct {
    int port;
    int pin;
    ocre_gpio_direction_t direction;
    ocre_gpio_pin_state_t state;
} gpio_config_t;

// Define the GPIO port, pin, state, and direction for the LED.
// The LEDs are active LOW, so we use OCRE_GPIO_PIN_SET (logic HIGH) to turn it OFF initially.
static const gpio_config_t led_config = {
    .port = 10, // Port K
    .pin = 7, // Red LED on pin 5, Green LED on pin 6, Blue LED is on pin 7
    .direction = OCRE_GPIO_DIR_OUTPUT,
    .state = OCRE_GPIO_PIN_SET,
};

// Manages the LED state, and called by the timer callback function
void blink_led(void) {
    static bool led_state = false;
    led_state = !led_state;
	ocre_gpio_pin_toggle(led_config.port, led_config.pin);
    printf("%s\n", led_state ? "+" : ".");
}

int main(void) {
    int ret;

    // Initialize app
    setvbuf(stdout, NULL, _IOLBF, 0);
    printf("Blinky app initializing...\n");

    // Initialize the GPIO subsystem
    ret = ocre_gpio_init();
    if (ret != 0) {
        printf("Failed to initialize GPIO: %d\n", ret);
        return ret;
    }

    // Configure the LED pin
    ret = ocre_gpio_configure(led_config.port, led_config.pin, led_config.direction);
    if (ret != 0) {
        printf("Failed to configure GPIO: port=%d, pin=%d, direction=%d ret=%d\n", 
               led_config.port, led_config.pin, led_config.direction, ret);
        return ret;
    }

    // Set initial PIN State
    ret = ocre_gpio_pin_set(led_config.port, led_config.pin, led_config.state);
    if (ret != 0) {
        printf("Failed to set GPIO pin state: port=%d, pin=%d, state=%d, ret=%d\n", 
               led_config.port, led_config.pin, led_config.state, ret);
        return ret;
    }

    ret = ocre_register_timer_callback(TIMER_ID, blink_led);
    if (ret != 0) {
        printf("Failed to register timer callback: %d\n", ret);
        return ret;
    }

    // Create and start the periodic timer using the ocre timer API
    ret = ocre_timer_create(TIMER_ID);
    if (ret != 0) {
        printf("Failed to create timer: %d\n", ret);
        return ret;
    }

    ret = ocre_timer_start(TIMER_ID, TIMER_INTERVAL, true);
    if (ret != 0) {
        printf("Failed to start timer: %d\n", ret);
        return ret;
    }
    
    // Wait for the timer, and call the function above
    while (1) {
        ocre_process_events();
    }

    return 0;
}
