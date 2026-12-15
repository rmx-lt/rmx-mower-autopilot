# Organigram

Drawn with the arch-diagrams skill, by its rules; not generated.

```mermaid
flowchart TD
  main["main"]
  subgraph tests["tests"]
    tr["test runner"]
    ts["test sequence"]
    tc["test command"]
  end
  subgraph drive["drive"]
    mc["motion control"]
    sm["shaft motion"]
    wc["wheel control"]
    mg["motor guard"]
  end
  subgraph power["power"]
    bm["battery monitor"]
    bl["battery level"]
  end
  con_drv["console driver"]
  btn_drv["button driver"]
  out_drv["motor output driver"]
  enc_drv["encoder driver"]
  bat_drv["battery sensor driver"]
  motor_bus["motor bus"]
  store["flash store"]
  i2c["I2C0"]
  gpio["GPIO"]
  adc["ADC1"]
  uart["UART0"]
  spi["SPI0/1"]
  main --> mc
  main --> tr
  tr --> ts
  tr --> tc
  tr --> mc
  tr --> bm
  tr --> con_drv
  tr --> btn_drv
  tr --> store
  mc --> sm
  mc --> wc
  mc --> mg
  mc --> out_drv
  mc --> enc_drv
  mc --> motor_bus
  mc --> store
  bm --> bl
  bm --> bat_drv
  bm --> store
  out_drv --> motor_bus
  enc_drv --> motor_bus
  motor_bus --> store
  motor_bus --> i2c
  out_drv --> gpio
  btn_drv --> gpio
  bat_drv --> adc
  con_drv --> uart
  store --> spi
  classDef main stroke-width:3px
  class main main
  classDef driver stroke:#3fb950,stroke-width:2px
  class motor_bus,out_drv,enc_drv,bat_drv,con_drv,btn_drv,store driver
  classDef bus stroke:#58a6ff,stroke-width:2px
  class i2c,gpio,adc,uart,spi bus
  classDef shared stroke:#d98e04,stroke-width:2px
  class mc,motor_bus,store shared
  classDef owner fill:#8884,stroke:#aaa,stroke-width:2px
  class drive,power,tests owner
```
