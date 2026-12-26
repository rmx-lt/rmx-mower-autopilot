# Organigram

Generated from .espstack/architecture/brief/world.yaml and .espstack/architecture/manifest by generate_diagrams.py; do not edit. Compare with the hand-drawn draft: compare_diagrams.py.

Who directs whom, from the top down (the headers each component uses). Shared, more than one boss: flash_store, memory_share, motion_control, geometry_table, metric_table, battery_monitor, kept_text_ring, log_keeper, crash_store, gnss_receiver, certificate_keeper, corrections_task, internet_task, network_time, bridge_channels, update_task, control_task, motor_bus, enrollment_task, server_link_task, flash_spi.

```mermaid
flowchart TD
  n_main["main"]
  subgraph n_tests["tests"]
    n_modem_test["modem test"]
    n_test_command["test command"]
    n_test_runner["test runner"]
    n_test_sequence["test sequence"]
  end
  subgraph n_drive["drive"]
    n_bus_report["bus report"]
    n_motion_control["motion control"]
    n_motor_guard["motor guard"]
    n_shaft_motion["shaft motion"]
    n_wheel_control["wheel control"]
  end
  subgraph n_power["power"]
    n_battery_level["battery level"]
    n_battery_monitor["battery monitor"]
  end
  subgraph n_positioning["positioning"]
    n_gnss_message["gnss message"]
    n_gnss_receiver["gnss receiver"]
  end
  subgraph n_rtk["rtk"]
    n_caster_message["caster message"]
    n_caster_session["caster session"]
    n_caster_state["caster state"]
    n_corrections_task["corrections task"]
  end
  n_gnss_uart_driver["gnss uart driver"]
  n_console_driver["console driver"]
  n_button_driver["button driver"]
  n_motor_output_driver["motor output driver"]
  n_encoder_driver["encoder driver"]
  n_battery_sensor_driver["battery sensor driver"]
  n_motor_bus["motor bus"]
  subgraph n_flash_storage["flash storage"]
    n_crash_store["crash store"]
    n_firmware_place["firmware place"]
    n_flash_store["flash store"]
  end
  subgraph n_firmware["firmware"]
    n_firmware_file["firmware file"]
    n_update_task["update task"]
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
  end
  subgraph n_link["link"]
    n_link_encryption["link encryption"]
    n_link_server["link server"]
    n_name_answer["name answer"]
    n_name_server["name server"]
    n_page_server["page server"]
  end
  subgraph n_certificates["certificates"]
    n_certificate_check["certificate check"]
    n_certificate_keeper["certificate keeper"]
    n_certificate_request["certificate request"]
  end
  subgraph n_enrollment["enrollment"]
    n_code_message["code message"]
    n_code_page["code page"]
    n_code_state["code state"]
    n_enrollment_task["enrollment task"]
    n_server_request["server request"]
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
  end
  subgraph n_modem_link["modem link"]
    n_bridge_channels["bridge channels"]
    n_bridge_frame["bridge frame"]
  end
  subgraph n_online["online"]
    n_internet_task["internet task"]
    n_memory_share["memory share"]
    n_modem_session["modem session"]
    n_network_time["network time"]
  end
  n_bridge_uart_driver["bridge uart driver"]
  n_system_meter["system meter"]
  n_access_point_driver["access point driver"]
  n_wifi_sdio["SDMMC slot 1"]
  n_battery_adc["ADC1"]
  n_bridge_uart["UART1"]
  n_board_gpio["GPIO"]
  n_console_uart["UART0"]
  n_flash_spi["SPI0/1"]
  n_gnss_uart["UART2"]
  n_motor_i2c["I2C0"]
  n_battery_monitor --> n_battery_sensor_driver
  n_battery_monitor --> n_battery_level
  n_battery_monitor --> n_flash_store
  n_bridge_channels --> n_bridge_frame
  n_bridge_channels --> n_bridge_uart_driver
  n_broker_session --> n_memory_share
  n_bus_report --> n_motion_control
  n_certificate_keeper --> n_certificate_check
  n_certificate_keeper --> n_certificate_request
  n_certificate_keeper --> n_flash_store
  n_control_message --> n_geometry_table
  n_control_task --> n_mower_mode
  n_control_task --> n_control_message
  n_control_task --> n_metric_table
  n_control_task --> n_monitor_task
  n_control_task --> n_axle_position
  n_control_task --> n_geometry_table
  n_control_task --> n_system_meter
  n_control_task --> n_motion_control
  n_control_task --> n_battery_monitor
  n_control_task --> n_kept_text_ring
  n_control_task --> n_log_keeper
  n_control_task --> n_crash_store
  n_control_task --> n_gnss_receiver
  n_control_task --> n_flash_store
  n_control_task --> n_certificate_keeper
  n_control_task --> n_corrections_task
  n_control_task --> n_internet_task
  n_control_task --> n_network_time
  n_control_task --> n_bridge_channels
  n_control_task --> n_update_task
  n_corrections_task --> n_caster_state
  n_corrections_task --> n_caster_message
  n_corrections_task --> n_caster_session
  n_corrections_task --> n_gnss_receiver
  n_corrections_task --> n_internet_task
  n_corrections_task --> n_flash_store
  n_corrections_task --> n_log_keeper
  n_crash_sender --> n_crash_message
  n_crash_sender --> n_crash_store
  n_crash_sender --> n_control_task
  n_crash_sender --> n_flash_store
  n_encoder_driver --> n_motor_bus
  n_enrollment_task --> n_code_state
  n_enrollment_task --> n_code_message
  n_enrollment_task --> n_code_page
  n_enrollment_task --> n_server_request
  n_enrollment_task --> n_certificate_keeper
  n_enrollment_task --> n_control_task
  n_enrollment_task --> n_internet_task
  n_enrollment_task --> n_network_time
  n_gnss_receiver --> n_gnss_message
  n_gnss_receiver --> n_gnss_uart_driver
  n_internet_task --> n_modem_session
  n_internet_task --> n_network_time
  n_internet_task --> n_bridge_channels
  n_link_encryption --> n_certificate_keeper
  n_link_encryption --> n_memory_share
  n_link_server --> n_access_point_driver
  n_link_server --> n_link_encryption
  n_link_server --> n_name_server
  n_link_server --> n_page_server
  n_link_server --> n_flash_store
  n_link_server --> n_log_keeper
  n_link_server --> n_control_task
  n_log_keeper --> n_log_filter
  n_log_keeper --> n_kept_text_ring
  n_log_keeper --> n_network_time
  n_log_keeper --> n_flash_store
  n_main --> n_log_keeper
  n_main --> n_crash_store
  n_main --> n_motion_control
  n_main --> n_control_task
  n_main --> n_gnss_receiver
  n_main --> n_bridge_channels
  n_main --> n_internet_task
  n_main --> n_corrections_task
  n_main --> n_update_task
  n_main --> n_enrollment_task
  n_main --> n_server_link_task
  n_main --> n_test_runner
  n_main --> n_link_server
  n_modem_session --> n_bridge_channels
  n_modem_test --> n_bridge_channels
  n_modem_test --> n_internet_task
  n_monitor_task --> n_stream_table
  n_monitor_task --> n_metric_table
  n_motion_control --> n_motor_bus
  n_motion_control --> n_motor_output_driver
  n_motion_control --> n_encoder_driver
  n_motion_control --> n_shaft_motion
  n_motion_control --> n_wheel_control
  n_motion_control --> n_motor_guard
  n_motion_control --> n_flash_store
  n_motion_control --> n_geometry_table
  n_motor_bus --> n_flash_store
  n_motor_output_driver --> n_motor_bus
  n_name_server --> n_name_answer
  n_name_server --> n_certificate_keeper
  n_page_server --> n_enrollment_task
  n_server_link_task --> n_crash_sender
  n_server_link_task --> n_server_state
  n_server_link_task --> n_broker_session
  n_server_link_task --> n_certificate_keeper
  n_server_link_task --> n_memory_share
  n_server_link_task --> n_control_task
  n_server_link_task --> n_enrollment_task
  n_server_link_task --> n_internet_task
  n_server_link_task --> n_network_time
  n_server_link_task --> n_log_keeper
  n_server_link_task --> n_update_task
  n_server_request --> n_memory_share
  n_stream_table --> n_metric_table
  n_test_runner --> n_test_command
  n_test_runner --> n_test_sequence
  n_test_runner --> n_modem_test
  n_test_runner --> n_bridge_channels
  n_test_runner --> n_corrections_task
  n_test_runner --> n_internet_task
  n_test_runner --> n_network_time
  n_test_runner --> n_server_link_task
  n_test_runner --> n_log_keeper
  n_test_runner --> n_motion_control
  n_test_runner --> n_bus_report
  n_test_runner --> n_battery_monitor
  n_test_runner --> n_gnss_receiver
  n_test_runner --> n_control_task
  n_test_runner --> n_console_driver
  n_test_runner --> n_button_driver
  n_test_runner --> n_flash_store
  n_update_task --> n_firmware_file
  n_update_task --> n_firmware_place
  n_update_task --> n_flash_store
  n_access_point_driver --> n_wifi_sdio
  n_battery_sensor_driver --> n_battery_adc
  n_bridge_uart_driver --> n_bridge_uart
  n_button_driver --> n_board_gpio
  n_console_driver --> n_console_uart
  n_crash_store --> n_flash_spi
  n_firmware_place --> n_flash_spi
  n_flash_store --> n_flash_spi
  n_gnss_uart_driver --> n_gnss_uart
  n_motor_bus --> n_motor_i2c
  n_motor_output_driver --> n_board_gpio
  classDef main stroke-width:3px
  class n_main main
  classDef driver stroke:#3fb950,stroke-width:2px
  class n_gnss_uart_driver,n_console_driver,n_button_driver,n_motor_output_driver,n_encoder_driver,n_battery_sensor_driver,n_motor_bus,n_bridge_uart_driver,n_system_meter,n_access_point_driver driver
  classDef bus stroke:#58a6ff,stroke-width:2px
  class n_wifi_sdio,n_battery_adc,n_bridge_uart,n_board_gpio,n_console_uart,n_flash_spi,n_gnss_uart,n_motor_i2c bus
  classDef shared stroke:#d98e04,stroke-width:2px
  class n_flash_store,n_memory_share,n_motion_control,n_geometry_table,n_metric_table,n_battery_monitor,n_kept_text_ring,n_log_keeper,n_crash_store,n_gnss_receiver,n_certificate_keeper,n_corrections_task,n_internet_task,n_network_time,n_bridge_channels,n_update_task,n_control_task,n_motor_bus,n_enrollment_task,n_server_link_task,n_flash_spi shared
  classDef owner fill:#8884,stroke:#aaa,stroke-width:2px
  class n_tests,n_drive,n_power,n_positioning,n_rtk,n_firmware,n_control,n_link,n_certificates,n_enrollment,n_reporting,n_modem_link,n_online owner
  classDef owner_driver fill:#8884,stroke:#3fb950,stroke-width:2px
  class n_flash_storage owner_driver
```

| Task | Component | Purpose |
|---|---|---|
| `motion` | motion_control | Works in rounds, 50 per second by default. A round reads the encoders in pairs, controls the motors and stops them on a fault. While the bus is silent, it looks at the commands every 5 ms and keeps the outputs on or switches them off. The only task that uses the motor bus. It is on the task watchdog. |
| `test` | test_runner | Reads commands and the button, runs the sequences, updates the battery level, writes the records of the bus failures into the log, and writes the settings and the record. |
| `gnss` | gnss_receiver | Tells the GNSS module to send, and reads its messages. |
| `control` | control_task | Stops the motors when the setpoints stop, watches for faults, and sends the state and the telemetry. |
| `monitor` | monitor_task | Takes the samples of the streams. It exists only while a stream runs. |
| `link` | link_server | The web server of ESP-IDF. It receives and sends the messages of the direct link. |
| `gateway` | bridge_channels | Reads the bridge link, keeps the modem bytes for their reader, and asks for the state and the version. |
| `internet` | internet_task | Restarts the modem, opens the internet connection, checks it, and repairs it. |
| `update` | update_task | Downloads and checks a new version, restarts into it, and starts the old one again if the new one does not reach the server. |
| `code` | enrollment_task | Asks the server for a code and for the certificates, and stores them. |
| `login` | server_link_task | Opens the connection to the server, sends the status, the state and the answers, and opens it again. |
| `mqtt` | broker_session | The task of esp-mqtt, while a connection is open. It reads and writes the MQTT messages, and gives each command to control at once. |
| `corrections` | corrections_task | Opens the connection to the NTRIP caster, sends the position, and gives the corrections to the GNSS module. |
| `page` | page_server | The web server of ESP-IDF for the page with the code. |
| `modem` | modem_session | Gives the bytes of the modem to esp_modem, while a session is open. |
