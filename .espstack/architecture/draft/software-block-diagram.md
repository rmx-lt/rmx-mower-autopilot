# Software block diagram

Drawn with the arch-diagrams skill, by its rules; not generated.

```mermaid
flowchart TD
  subgraph hub["I2C hub"]
    hub1["channel selection"]
  end
  subgraph pwm["PWM board"]
    pwm1["motor duties"]
    pwm2["output enable"]
  end
  subgraph enc["shaft encoders"]
    enc1["shaft angles"]
  end
  subgraph bat["battery sensor"]
    bat1["battery voltage"]
  end
  subgraph btn["start button"]
    btn1["button state"]
  end
  subgraph usb["USB-UART bridge"]
    usb1["console text"]
  end
  subgraph fl["flash"]
    fl1["stored data<hr/>settings<br/>test record"]
  end
  subgraph cpu["ESP32-P4"]
    i2c["I2C0"]
    gpio["GPIO"]
    adc["ADC1"]
    uart["UART0"]
    spi["SPI0/1"]
    motor_bus["motor link"]
    out_drv["motor output"]
    enc_drv["encoder"]
    bat_drv["battery voltage"]
    con_drv["console"]
    btn_drv["button"]
    store["flash storage<hr/>settings<br/>test record"]
    subgraph drive["drive"]
      mc["motion control"]
      sm["shaft motion"]
      wc["wheel control"]
      mg["motor guard"]
      mc ~~~ wc
      sm ~~~ mg
    end
    subgraph power["power"]
      bm["battery monitor"]
      bl["battery level"]
      bm ~~~ bl
    end
    subgraph tests["tests"]
      tr["test runner"]
      ts["test sequence"]
      tc["test command"]
      p[" "]
      tr ~~~ tc
      ts ~~~ p
    end
  end
  hub1 --- i2c
  pwm1 --- i2c
  pwm2 --- gpio
  enc1 --- i2c
  bat1 --- adc
  btn1 --- gpio
  usb1 --- uart
  fl1 --- spi
  i2c --- motor_bus
  gpio --- out_drv
  gpio --- btn_drv
  adc --- bat_drv
  uart --- con_drv
  spi --- store
  motor_bus --- out_drv
  motor_bus --- enc_drv
  motor_bus --- store
  motor_bus --- drive
  out_drv --- drive
  enc_drv --- drive
  store --- drive
  bat_drv --- power
  store --- power
  con_drv --- tests
  btn_drv --- tests
  store --- tests
  drive --- tests
  power --- tests
  classDef bus stroke:#58a6ff,stroke-width:2px
  class i2c,gpio,adc,uart,spi bus
  classDef driver stroke:#3fb950,stroke-width:2px
  class motor_bus,out_drv,enc_drv,bat_drv,con_drv,btn_drv,store driver
  classDef owner fill:#8884,stroke:#aaa,stroke-width:2px
  class drive,power,tests owner
  classDef device fill:none,stroke:#888
  class hub,hub1,pwm,pwm1,pwm2,enc,enc1,bat,bat1,btn,btn1,usb,usb1,fl,fl1 device
  classDef pad fill:none,stroke:none
  class p pad
```
