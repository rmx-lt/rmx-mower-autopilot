# Hardware block diagram

Drawn with the arch-diagrams skill, by its rules; not generated.

```mermaid
flowchart LR
  cpu["ESP32-P4"]
  hub["I2C hub"]
  pwm["PWM board"]
  enc["shaft encoders"]
  bat["battery sensor"]
  btn["start button"]
  usb["USB-UART bridge"]
  fl["flash"]
  cpu ---|"I2C0"| hub
  cpu ---|"I2C0"| pwm
  cpu ---|"GPIO"| pwm
  cpu ---|"I2C0"| enc
  cpu ---|"ADC1"| bat
  cpu ---|"GPIO"| btn
  cpu ---|"UART0"| usb
  cpu ---|"SPI0/1"| fl
  classDef processor stroke-width:3px
  class cpu processor
  classDef device fill:none,stroke:#888
  class bat,btn,usb,fl device
  classDef shared fill:none,stroke:#d98e04,stroke-width:2px
  class hub,pwm,enc shared
```
