#include "mongoose.h"
#include "ocre_api.h"

//=========================================================================
// Modbus server and register definitions
//=========================================================================

#define MODBUS_TCP_PORT         "1502"
#define MODBUS_TCP_ADDRESS      "tcp://0.0.0.0:" MODBUS_TCP_PORT

#define MODBUS_HEADER_SIZE      7
#define MODBUS_MAX_REGISTERS    64

// LED control
#define REGISTER_LED            0x00
#define REGISTER_LED_MASK_RED   0x01
#define REGISTER_LED_MASK_GREEN 0x02

// Button press count
#define REGISTER_BUTTON         0x01

static uint16_t holding_registers[MODBUS_MAX_REGISTERS] = {0};

//=======================================================================
// Button configuration and callback
//=======================================================================

// Needed for now since the *by_name API doesn't support GPIO callbacks
#define BUTTON_PORT 2
#define BUTTON_PIN 13

// GPIO callback function for button press
static void button_cb(void)
{
    // For the moment, GPIO callbacks do not support passing the button state and
    // trigger on both edges. Thus, we increment the button press count every other call.
    // Good enough for this demo.
    static bool press_state = 0;
    if (!press_state) {
        holding_registers[REGISTER_BUTTON]++; // Increment button press count
        printf("Press count=%d\n", holding_registers[REGISTER_BUTTON]);
    }
    press_state = !press_state; 
}

int button_init() {
    // Configure button as input
    if (ocre_gpio_configure(BUTTON_PORT, BUTTON_PIN, OCRE_GPIO_DIR_INPUT) != 0)
    {
        printf("Button config failed\n");
        return -1;
    }

    // Register callbacks
    if (ocre_gpio_register_callback(BUTTON_PORT, BUTTON_PIN) != 0)
    {
        printf("Failed to register button callback\n");
        return -1;
    }

    if (ocre_register_gpio_callback(BUTTON_PIN, BUTTON_PORT, button_cb) != 0)
    {
        printf("Failed to register GPIO callback function\n");
        return -1;
    }

    return 0;
}

//=======================================================================
// LED control
//=======================================================================

static void update_leds() {
    printf("Updating LEDs\n");
    // Active high in the registers, active low in the GPIO
    bool led0_state = holding_registers[REGISTER_LED] & REGISTER_LED_MASK_RED;
    bool led1_state = holding_registers[REGISTER_LED] & REGISTER_LED_MASK_GREEN;
    ocre_gpio_set_by_name("led0", led0_state ? OCRE_GPIO_PIN_RESET : OCRE_GPIO_PIN_SET);
    ocre_gpio_set_by_name("led1", led1_state ? OCRE_GPIO_PIN_RESET : OCRE_GPIO_PIN_SET);
}

int led_init() {
    // Configure LEDs as outputs
    if (ocre_gpio_configure_by_name("led0", OCRE_GPIO_DIR_OUTPUT) != 0 ||
        ocre_gpio_configure_by_name("led1", OCRE_GPIO_DIR_OUTPUT) != 0)
    {
        printf("LED config failed\n");
        return -1;
    }

    // Initialize LEDs to OFF
    ocre_gpio_set_by_name("led0", OCRE_GPIO_PIN_SET);
    ocre_gpio_set_by_name("led1", OCRE_GPIO_PIN_SET);
    
    return 0;
}

//=======================================================================
// Modbus functions
//=======================================================================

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

static void handle_modbus(struct mg_connection *c, const uint8_t *buf, size_t len) {
    if (len < MODBUS_HEADER_SIZE + 1) return;

    uint16_t transaction_id = (buf[0] << 8) | buf[1];
    uint8_t unit_id = buf[6];
    uint8_t function_code = buf[7];

    switch (function_code) {
        case 0x03: { // Read Holding Registers
            if (len < MODBUS_HEADER_SIZE + 5) break;
            uint16_t start = (buf[8] << 8) | buf[9];
            uint16_t count = (buf[10] << 8) | buf[11];

            if (start + count > MODBUS_MAX_REGISTERS || count > 125) {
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
            if (len < MODBUS_HEADER_SIZE + 5) break;
            uint16_t reg = (buf[8] << 8) | buf[9];
            uint16_t value = (buf[10] << 8) | buf[11];

            if (reg != 0x0) {
                // LED register is the only writable register
                send_exception(c, unit_id, transaction_id, function_code, 0x02);
                return;
            }

            if (holding_registers[reg] != value) {
                holding_registers[reg] = value;
                update_leds(); // Update LEDs based on holding registers
                printf("Register %d updated to %d\n", reg, value);
            }
            
            mg_send(c, buf, len); // Echo original request
            break;
        }

        default:
            send_exception(c, unit_id, transaction_id, function_code, 0x01); // Illegal function
            break;
    }
}

static void modbus_slave_handler(struct mg_connection *c, int ev, void *ev_data) {
    if (ev == MG_EV_READ) {
        handle_modbus(c, (const uint8_t *)c->recv.buf, c->recv.len);
        mg_iobuf_del(&c->recv, 0, c->recv.len);  // Clear recv buffer
    }
}

//=======================================================================
// Main
//=======================================================================

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);             // Logs don't show up reliably so disable stdout buffering

    // Initialize GPIO
    if (ocre_gpio_init() != 0)
    {
        printf("GPIO: init failed\n");
        return -1;
    }

    led_init();
    button_init();

    // Start Modbus server
    struct mg_mgr mgr;
    mg_mgr_init(&mgr);
    mg_listen(&mgr, MODBUS_TCP_ADDRESS, modbus_slave_handler, NULL);

    printf("Modbus Listening on %s\n", MODBUS_TCP_ADDRESS);
    
    for (;;) {
        mg_mgr_poll(&mgr, 100);
        ocre_process_events();
    }

    mg_mgr_free(&mgr);
    return 0;
}
