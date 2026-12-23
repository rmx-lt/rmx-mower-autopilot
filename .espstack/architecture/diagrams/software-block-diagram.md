# Software block diagram

Generated from .espstack/architecture/brief/world.yaml and .espstack/architecture/manifest by generate_diagrams.py; do not edit. Compare with the hand-drawn draft: compare_diagrams.py.

From the hardware to the product function.

```mermaid
flowchart TD
  subgraph n_i2c_hub["I2C hub"]
    a_i2c_hub_motor_i2c["channel selection"]
  end
  subgraph n_pwm_board["PWM board"]
    a_pwm_board_motor_i2c["motor duties"]
    a_pwm_board_board_gpio["output enable"]
  end
  subgraph n_shaft_encoders["shaft encoders"]
    a_shaft_encoders_motor_i2c["shaft angles"]
  end
  subgraph n_battery_sensor["battery sensor"]
    a_battery_sensor_battery_adc["battery voltage"]
  end
  subgraph n_start_button["start button"]
    a_start_button_board_gpio["button state"]
  end
  subgraph n_usb_bridge["USB-UART bridge"]
    a_usb_bridge_console_uart["console text"]
  end
  subgraph n_wifi_chip["Wi-Fi chip"]
    a_wifi_chip_wifi_sdio["access point"]
  end
  subgraph n_gnss_module["GNSS module"]
    a_gnss_module_gnss_uart["position data<hr/>position messages<br/>corrections"]
  end
  subgraph n_flash_memory["flash"]
    a_flash_memory_flash_spi["stored data<hr/>settings<br/>Wi-Fi password<br/>login of the caster<br/>certificates<br/>boot counter<br/>test record<br/>crash report<br/>firmware<br/>open update"]
  end
  subgraph n_gateway_board["gateway board"]
    a_gateway_board_bridge_uart["bridge frames"]
  end
  subgraph cpu_box["ESP32-P4"]
    n_motor_i2c["I2C0"]
    n_board_gpio["GPIO"]
    n_battery_adc["ADC1"]
    n_console_uart["UART0"]
    n_wifi_sdio["SDMMC slot 1"]
    n_gnss_uart["UART2"]
    n_bridge_uart["UART1"]
    n_flash_spi["SPI0/1"]
    subgraph n_tests["tests"]
      n_modem_test["modem test"]
      n_test_command["test command"]
      n_test_runner["test runner"]
      n_test_sequence["test sequence"]
      n_modem_test ~~~ n_test_runner
      n_test_command ~~~ n_test_sequence
    end
    subgraph n_drive["drive"]
      n_motion_control["motion control"]
      n_motor_guard["motor guard"]
      n_shaft_motion["shaft motion"]
      n_wheel_control["wheel control"]
      n_motion_control ~~~ n_shaft_motion
      n_motor_guard ~~~ n_wheel_control
    end
    subgraph n_power["power"]
      n_battery_level["battery level"]
      n_battery_monitor["battery monitor"]
      n_battery_level ~~~ n_battery_monitor
    end
    subgraph n_positioning["positioning"]
      n_gnss_message["gnss message"]
      n_gnss_receiver["gnss receiver"]
      n_gnss_message ~~~ n_gnss_receiver
    end
    subgraph n_rtk["rtk"]
      n_caster_message["caster message"]
      n_caster_session["caster session"]
      n_caster_state["caster state"]
      n_corrections_task["corrections task"]
      n_caster_message ~~~ n_caster_state
      n_caster_session ~~~ n_corrections_task
    end
    n_gnss_link["gnss link"]
    n_console["console"]
    n_button["button"]
    n_motor_output["motor output"]
    n_encoder["encoder"]
    n_battery_voltage["battery voltage"]
    n_motor_link["motor link"]
    subgraph n_flash_storage["flash storage"]
      n_crash_store["crash store<hr/>crash report"]
      n_firmware_place["firmware place<hr/>free firmware place<br/>image check<br/>place that starts"]
      n_flash_store["flash store<hr/>settings<br/>Wi-Fi password<br/>login of the caster<br/>certificates<br/>boot counter<br/>open update<br/>test record"]
      p_n_crash_store[" "]
      n_crash_store ~~~ n_flash_store
      n_firmware_place ~~~ p_n_crash_store
    end
    subgraph n_firmware["firmware"]
      n_firmware_file["firmware file"]
      n_firmware_signature["firmware signature"]
      n_update_task["update task"]
      p_n_firmware_file[" "]
      n_firmware_file ~~~ n_update_task
      n_firmware_signature ~~~ p_n_firmware_file
    end
    subgraph n_control["control"]
      n_axle_position["axle position"]
      n_control_message["control message"]
      n_control_task["control task"]
      n_geometry_table["geometry table"]
      n_metric_table["metric table"]
      n_monitor_task["monitor task"]
      n_mower_mode["mower mode"]
      n_stream_table["stream table"]
      n_axle_position ~~~ n_metric_table
      n_control_message ~~~ n_monitor_task
      n_control_task ~~~ n_mower_mode
      n_geometry_table ~~~ n_stream_table
    end
    subgraph n_link["link"]
      n_link_encryption["link encryption"]
      n_link_server["link server"]
      n_name_answer["name answer"]
      n_name_server["name server"]
      n_page_server["page server"]
      p_n_link_encryption[" "]
      n_link_encryption ~~~ n_name_server
      n_link_server ~~~ n_page_server
      n_name_answer ~~~ p_n_link_encryption
    end
    subgraph n_certificates["certificates"]
      n_certificate_check["certificate check"]
      n_certificate_keeper["certificate keeper"]
      n_certificate_request["certificate request"]
      p_n_certificate_check[" "]
      n_certificate_check ~~~ n_certificate_request
      n_certificate_keeper ~~~ p_n_certificate_check
    end
    subgraph n_enrollment["enrollment"]
      n_code_message["code message"]
      n_code_page["code page"]
      n_code_state["code state"]
      n_enrollment_task["enrollment task"]
      n_server_request["server request"]
      p_n_code_message[" "]
      n_code_message ~~~ n_enrollment_task
      n_code_page ~~~ n_server_request
      n_code_state ~~~ p_n_code_message
    end
    subgraph n_reporting["reporting"]
      n_broker_session["broker session"]
      n_crash_message["crash message"]
      n_crash_sender["crash sender"]
      n_kept_text_ring["kept text ring"]
      n_log_filter["log filter"]
      n_log_keeper["log keeper"]
      n_server_link_task["server link task"]
      n_server_state["server state"]
      n_broker_session ~~~ n_log_filter
      n_crash_message ~~~ n_log_keeper
      n_crash_sender ~~~ n_server_link_task
      n_kept_text_ring ~~~ n_server_state
    end
    subgraph n_modem_link["modem link"]
      n_bridge_channels["bridge channels"]
      n_bridge_frame["bridge frame"]
      n_bridge_channels ~~~ n_bridge_frame
    end
    subgraph n_online["online"]
      n_internet_task["internet task"]
      n_memory_share["memory share"]
      n_modem_session["modem session"]
      n_network_time["network time"]
      n_internet_task ~~~ n_modem_session
      n_memory_share ~~~ n_network_time
    end
    n_bridge["bridge"]
    n_processor["processor"]
    n_wifi["wifi"]
  end
  a_i2c_hub_motor_i2c --- n_motor_i2c
  a_pwm_board_motor_i2c --- n_motor_i2c
  a_pwm_board_board_gpio --- n_board_gpio
  a_shaft_encoders_motor_i2c --- n_motor_i2c
  a_battery_sensor_battery_adc --- n_battery_adc
  a_start_button_board_gpio --- n_board_gpio
  a_usb_bridge_console_uart --- n_console_uart
  a_wifi_chip_wifi_sdio --- n_wifi_sdio
  a_gnss_module_gnss_uart --- n_gnss_uart
  a_flash_memory_flash_spi --- n_flash_spi
  a_gateway_board_bridge_uart --- n_bridge_uart
  n_wifi_sdio --- n_wifi
  n_battery_adc --- n_battery_voltage
  n_bridge_uart --- n_bridge
  n_board_gpio --- n_button
  n_console_uart --- n_console
  n_flash_spi --- n_flash_storage
  n_gnss_uart --- n_gnss_link
  n_motor_i2c --- n_motor_link
  n_board_gpio --- n_motor_output
  n_battery_voltage --- n_power
  n_flash_storage --- n_power
  n_bridge --- n_modem_link
  n_online --- n_reporting
  n_certificates --- n_flash_storage
  n_control --- n_processor
  n_control --- n_drive
  n_control --- n_power
  n_control --- n_reporting
  n_control --- n_flash_storage
  n_control --- n_positioning
  n_certificates --- n_control
  n_control --- n_rtk
  n_control --- n_online
  n_control --- n_modem_link
  n_control --- n_firmware
  n_positioning --- n_rtk
  n_online --- n_rtk
  n_flash_storage --- n_rtk
  n_reporting --- n_rtk
  n_flash_storage --- n_reporting
  n_encoder --- n_motor_link
  n_certificates --- n_enrollment
  n_control --- n_enrollment
  n_enrollment --- n_online
  n_gnss_link --- n_positioning
  n_modem_link --- n_online
  n_certificates --- n_link
  n_link --- n_online
  n_link --- n_wifi
  n_flash_storage --- n_link
  n_link --- n_reporting
  n_control --- n_link
  n_modem_link --- n_tests
  n_online --- n_tests
  n_drive --- n_motor_link
  n_drive --- n_motor_output
  n_drive --- n_encoder
  n_drive --- n_flash_storage
  n_flash_storage --- n_motor_link
  n_motor_link --- n_motor_output
  n_enrollment --- n_link
  n_certificates --- n_reporting
  n_enrollment --- n_reporting
  n_firmware --- n_reporting
  n_rtk --- n_tests
  n_reporting --- n_tests
  n_drive --- n_tests
  n_power --- n_tests
  n_positioning --- n_tests
  n_control --- n_tests
  n_console --- n_tests
  n_button --- n_tests
  n_flash_storage --- n_tests
  n_firmware --- n_flash_storage
  classDef bus stroke:#58a6ff,stroke-width:2px
  class n_motor_i2c,n_board_gpio,n_battery_adc,n_console_uart,n_wifi_sdio,n_gnss_uart,n_bridge_uart,n_flash_spi bus
  classDef driver stroke:#3fb950,stroke-width:2px
  class n_gnss_link,n_console,n_button,n_motor_output,n_encoder,n_battery_voltage,n_motor_link,n_flash_storage,n_bridge,n_processor,n_wifi driver
  classDef owner fill:#8884,stroke:#aaa,stroke-width:2px
  class n_tests,n_drive,n_power,n_positioning,n_rtk,n_firmware,n_control,n_link,n_certificates,n_enrollment,n_reporting,n_modem_link,n_online owner
  classDef device fill:none,stroke:#888
  class n_i2c_hub,a_i2c_hub_motor_i2c,n_pwm_board,a_pwm_board_motor_i2c,a_pwm_board_board_gpio,n_shaft_encoders,a_shaft_encoders_motor_i2c,n_battery_sensor,a_battery_sensor_battery_adc,n_start_button,a_start_button_board_gpio,n_usb_bridge,a_usb_bridge_console_uart,n_wifi_chip,a_wifi_chip_wifi_sdio,n_gnss_module,a_gnss_module_gnss_uart,n_flash_memory,a_flash_memory_flash_spi,n_gateway_board,a_gateway_board_bridge_uart device
  classDef pad fill:none,stroke:none
  class p_n_crash_store,p_n_firmware_file,p_n_link_encryption,p_n_certificate_check,p_n_code_message pad
```
