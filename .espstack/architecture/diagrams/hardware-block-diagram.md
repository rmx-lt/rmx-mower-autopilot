# Hardware block diagram

Generated from .espstack/architecture/brief/world.yaml and .espstack/architecture/manifest by generate_diagrams.py; do not edit. Compare with the hand-drawn draft: compare_diagrams.py.

The processor and the devices it talks to directly, one line per bus or radio.

```mermaid
flowchart LR
  cpu_box["ESP32-P4"]
  n_i2c_hub["I2C hub"]
  n_pwm_board["PWM board"]
  n_shaft_encoders["shaft encoders"]
  n_battery_sensor["battery sensor"]
  n_start_button["start button"]
  n_usb_bridge["USB-UART bridge"]
  n_wifi_chip["Wi-Fi chip"]
  n_gnss_module["GNSS module"]
  n_flash_memory["flash"]
  n_gateway_board["gateway board"]
  cpu_box ---|"I2C0"| n_i2c_hub
  cpu_box ---|"I2C0"| n_pwm_board
  cpu_box ---|"GPIO"| n_pwm_board
  cpu_box ---|"I2C0"| n_shaft_encoders
  cpu_box ---|"ADC1"| n_battery_sensor
  cpu_box ---|"GPIO"| n_start_button
  cpu_box ---|"UART0"| n_usb_bridge
  cpu_box ---|"SDMMC slot 1"| n_wifi_chip
  cpu_box ---|"UART2"| n_gnss_module
  cpu_box ---|"SPI0/1"| n_flash_memory
  cpu_box ---|"UART1"| n_gateway_board
  classDef processor stroke-width:3px
  class cpu_box processor
  classDef device fill:none,stroke:#888
  class n_battery_sensor,n_start_button,n_usb_bridge,n_wifi_chip,n_gnss_module,n_flash_memory,n_gateway_board device
  classDef shared fill:none,stroke:#d98e04,stroke-width:2px
  class n_i2c_hub,n_pwm_board,n_shaft_encoders shared
```
