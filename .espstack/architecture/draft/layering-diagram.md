# Layering diagram

Drawn with the arch-diagrams skill, by its rules; not generated.

```mermaid
flowchart TD
  subgraph l1["product functions"]
    tr["test runner"]
    mc["motion control"]
    bm["battery monitor"]
  end
  subgraph l2["algorithms"]
    ts["test sequence"]
    tc["test command"]
    sm["shaft motion"]
    wc["wheel control"]
    mg["motor guard"]
    bl["battery level"]
  end
  subgraph l3["drivers"]
    con_drv["console driver"]
    btn_drv["button driver"]
    out_drv["motor output driver"]
    enc_drv["encoder driver"]
    bat_drv["battery sensor driver"]
    motor_bus["motor bus"]
    store["flash store"]
  end
  subgraph l4["communication"]
    i2c["I2C0"]
    gpio["GPIO"]
    adc["ADC1"]
    uart["UART0"]
    spi["SPI0/1"]
  end
  l1 ~~~ l2
  l2 ~~~ l3
  l3 ~~~ l4
  tr --- ts
  tr --- tc
  tr --- mc
  tr --- bm
  tr --- con_drv
  tr --- btn_drv
  tr --- store
  mc --- sm
  mc --- wc
  mc --- mg
  mc --- out_drv
  mc --- enc_drv
  mc --- motor_bus
  mc --- store
  bm --- bl
  bm --- bat_drv
  bm --- store
  out_drv --- motor_bus
  enc_drv --- motor_bus
  motor_bus --- store
  motor_bus --- i2c
  out_drv --- gpio
  btn_drv --- gpio
  bat_drv --- adc
  con_drv --- uart
  store --- spi
  classDef layer fill:none,stroke:#888,stroke-dasharray:3 3
  class l1,l2,l3,l4 layer
  classDef bus stroke:#58a6ff,stroke-width:2px
  class i2c,gpio,adc,uart,spi bus
  classDef large stroke-width:4px
  class motor_bus,store large
```
