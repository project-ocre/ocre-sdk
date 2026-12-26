# Modbus Server example for the STM32 U585
- Modbus server runs on port 1502
- Writeable registers take effect immediately

## Register definitions
The following registers are exposed:

| Register Address | Name               | Description                         | Type      | Access     | Notes                            |
|------------------|--------------------|-------------------------------------|-----------|------------|----------------------------------|
| `0x00`           | `REGISTER_LED`     | LED control register                | `uint16`  | Read/Write | Bit 0x01 is Red, 0x02 is green   |
| `0x01`           | `REGISTER_BUTTON`  | Button press count                  | `uint16`  | Read       | Increments on press              |

There are no registers for the sensors anymore, because Ocre has no virtual files for them yet.
