# Layering diagram

Generated from .espstack/architecture/brief/world.yaml and .espstack/architecture/manifest by generate_diagrams.py; do not edit. Compare with the hand-drawn draft: compare_diagrams.py.

Layers from the top; each box joined to what it uses below.

```mermaid
flowchart TD
  subgraph n_product_functions["product functions"]
    n_battery_monitor["battery monitor"]
    n_bridge_channels["bridge channels"]
    n_broker_session["broker session"]
    n_bus_report["bus report"]
    n_caster_session["caster session"]
    n_certificate_keeper["certificate keeper"]
    n_control_task["control task"]
    n_corrections_task["corrections task"]
    n_crash_sender["crash sender"]
    n_enrollment_task["enrollment task"]
    n_gnss_receiver["gnss receiver"]
    n_internet_task["internet task"]
    n_link_encryption["link encryption"]
    n_link_server["link server"]
    n_log_keeper["log keeper"]
    n_memory_share["memory share"]
    n_modem_session["modem session"]
    n_modem_test["modem test"]
    n_monitor_task["monitor task"]
    n_motion_control["motion control"]
    n_name_server["name server"]
    n_network_time["network time"]
    n_page_server["page server"]
    n_server_link_task["server link task"]
    n_server_request["server request"]
    n_test_runner["test runner"]
    n_update_task["update task"]
  end
  subgraph n_algorithms["algorithms"]
    n_axle_position["axle position"]
    n_battery_level["battery level"]
    n_bridge_frame["bridge frame"]
    n_caster_message["caster message"]
    n_caster_state["caster state"]
    n_certificate_check["certificate check"]
    n_certificate_request["certificate request"]
    n_code_message["code message"]
    n_code_page["code page"]
    n_code_state["code state"]
    n_control_message["control message"]
    n_crash_message["crash message"]
    n_firmware_file["firmware file"]
    n_geometry_table["geometry table"]
    n_gnss_message["gnss message"]
    n_kept_text_ring["kept text ring"]
    n_log_filter["log filter"]
    n_metric_table["metric table"]
    n_motor_guard["motor guard"]
    n_mower_mode["mower mode"]
    n_name_answer["name answer"]
    n_server_state["server state"]
    n_shaft_motion["shaft motion"]
    n_stream_table["stream table"]
    n_test_command["test command"]
    n_test_sequence["test sequence"]
    n_wheel_control["wheel control"]
  end
  subgraph n_drivers["drivers"]
    n_access_point_driver["access point driver"]
    n_battery_sensor_driver["battery sensor driver"]
    n_bridge_uart_driver["bridge uart driver"]
    n_button_driver["button driver"]
    n_console_driver["console driver"]
    n_crash_store["crash store"]
    n_encoder_driver["encoder driver"]
    n_firmware_place["firmware place"]
    n_flash_store["flash store"]
    n_gnss_uart_driver["gnss uart driver"]
    n_motor_bus["motor bus"]
    n_motor_output_driver["motor output driver"]
    n_system_meter["system meter"]
  end
  subgraph n_communication["communication"]
    n_wifi_sdio["SDMMC slot 1"]
    n_battery_adc["ADC1"]
    n_bridge_uart["UART1"]
    n_board_gpio["GPIO"]
    n_console_uart["UART0"]
    n_flash_spi["SPI0/1"]
    n_gnss_uart["UART2"]
    n_motor_i2c["I2C0"]
  end
  n_product_functions ~~~ n_algorithms
  n_algorithms ~~~ n_drivers
  n_drivers ~~~ n_communication
  n_battery_monitor --- n_battery_sensor_driver
  n_battery_monitor --- n_battery_level
  n_battery_monitor --- n_flash_store
  n_bridge_channels --- n_bridge_frame
  n_bridge_channels --- n_bridge_uart_driver
  n_broker_session --- n_memory_share
  n_bus_report --- n_motion_control
  n_certificate_keeper --- n_certificate_check
  n_certificate_keeper --- n_certificate_request
  n_certificate_keeper --- n_flash_store
  n_control_message --- n_geometry_table
  n_control_task --- n_mower_mode
  n_control_task --- n_control_message
  n_control_task --- n_metric_table
  n_control_task --- n_monitor_task
  n_control_task --- n_axle_position
  n_control_task --- n_geometry_table
  n_control_task --- n_system_meter
  n_control_task --- n_motion_control
  n_control_task --- n_battery_monitor
  n_control_task --- n_kept_text_ring
  n_control_task --- n_log_keeper
  n_control_task --- n_crash_store
  n_control_task --- n_gnss_receiver
  n_control_task --- n_flash_store
  n_control_task --- n_certificate_keeper
  n_control_task --- n_corrections_task
  n_control_task --- n_internet_task
  n_control_task --- n_network_time
  n_control_task --- n_bridge_channels
  n_control_task --- n_update_task
  n_corrections_task --- n_caster_state
  n_corrections_task --- n_caster_message
  n_corrections_task --- n_caster_session
  n_corrections_task --- n_gnss_receiver
  n_corrections_task --- n_internet_task
  n_corrections_task --- n_flash_store
  n_corrections_task --- n_log_keeper
  n_crash_sender --- n_crash_message
  n_crash_sender --- n_crash_store
  n_crash_sender --- n_control_task
  n_crash_sender --- n_flash_store
  n_encoder_driver --- n_motor_bus
  n_enrollment_task --- n_code_state
  n_enrollment_task --- n_code_message
  n_enrollment_task --- n_code_page
  n_enrollment_task --- n_server_request
  n_enrollment_task --- n_certificate_keeper
  n_enrollment_task --- n_control_task
  n_enrollment_task --- n_internet_task
  n_enrollment_task --- n_network_time
  n_gnss_receiver --- n_gnss_message
  n_gnss_receiver --- n_gnss_uart_driver
  n_internet_task --- n_modem_session
  n_internet_task --- n_network_time
  n_internet_task --- n_bridge_channels
  n_link_encryption --- n_certificate_keeper
  n_link_encryption --- n_memory_share
  n_link_server --- n_access_point_driver
  n_link_server --- n_link_encryption
  n_link_server --- n_name_server
  n_link_server --- n_page_server
  n_link_server --- n_flash_store
  n_link_server --- n_log_keeper
  n_link_server --- n_control_task
  n_log_keeper --- n_log_filter
  n_log_keeper --- n_kept_text_ring
  n_log_keeper --- n_network_time
  n_log_keeper --- n_flash_store
  n_modem_session --- n_bridge_channels
  n_modem_test --- n_bridge_channels
  n_modem_test --- n_internet_task
  n_monitor_task --- n_stream_table
  n_monitor_task --- n_metric_table
  n_motion_control --- n_motor_bus
  n_motion_control --- n_motor_output_driver
  n_motion_control --- n_encoder_driver
  n_motion_control --- n_shaft_motion
  n_motion_control --- n_wheel_control
  n_motion_control --- n_motor_guard
  n_motion_control --- n_flash_store
  n_motion_control --- n_geometry_table
  n_motor_bus --- n_flash_store
  n_motor_output_driver --- n_motor_bus
  n_name_server --- n_name_answer
  n_name_server --- n_certificate_keeper
  n_page_server --- n_enrollment_task
  n_server_link_task --- n_crash_sender
  n_server_link_task --- n_server_state
  n_server_link_task --- n_broker_session
  n_server_link_task --- n_certificate_keeper
  n_server_link_task --- n_memory_share
  n_server_link_task --- n_control_task
  n_server_link_task --- n_enrollment_task
  n_server_link_task --- n_internet_task
  n_server_link_task --- n_network_time
  n_server_link_task --- n_log_keeper
  n_server_link_task --- n_update_task
  n_server_request --- n_memory_share
  n_stream_table --- n_metric_table
  n_test_runner --- n_test_command
  n_test_runner --- n_test_sequence
  n_test_runner --- n_modem_test
  n_test_runner --- n_bridge_channels
  n_test_runner --- n_corrections_task
  n_test_runner --- n_internet_task
  n_test_runner --- n_network_time
  n_test_runner --- n_server_link_task
  n_test_runner --- n_log_keeper
  n_test_runner --- n_motion_control
  n_test_runner --- n_bus_report
  n_test_runner --- n_battery_monitor
  n_test_runner --- n_gnss_receiver
  n_test_runner --- n_control_task
  n_test_runner --- n_console_driver
  n_test_runner --- n_button_driver
  n_test_runner --- n_flash_store
  n_update_task --- n_firmware_file
  n_update_task --- n_firmware_place
  n_update_task --- n_flash_store
  n_access_point_driver --- n_wifi_sdio
  n_battery_sensor_driver --- n_battery_adc
  n_bridge_uart_driver --- n_bridge_uart
  n_button_driver --- n_board_gpio
  n_console_driver --- n_console_uart
  n_crash_store --- n_flash_spi
  n_firmware_place --- n_flash_spi
  n_flash_store --- n_flash_spi
  n_gnss_uart_driver --- n_gnss_uart
  n_motor_bus --- n_motor_i2c
  n_motor_output_driver --- n_board_gpio
  classDef layer fill:none,stroke:#888,stroke-dasharray:3 3
  class n_product_functions,n_algorithms,n_drivers,n_communication layer
  classDef bus stroke:#58a6ff,stroke-width:2px
  class n_wifi_sdio,n_battery_adc,n_bridge_uart,n_board_gpio,n_console_uart,n_flash_spi,n_gnss_uart,n_motor_i2c bus
  classDef large stroke-width:4px
  class n_flash_store,n_memory_share,n_motion_control,n_geometry_table,n_metric_table,n_battery_monitor,n_kept_text_ring,n_log_keeper,n_crash_store,n_gnss_receiver,n_certificate_keeper,n_corrections_task,n_internet_task,n_network_time,n_bridge_channels,n_update_task,n_control_task,n_motor_bus,n_enrollment_task large
```

| Layer | Holds |
|---|---|
| `product_functions` | What the mower does: motion, battery, the tests and control. |
| `algorithms` | Pure logic without ESP-IDF drivers, with host tests. |
| `drivers` | One driver per device, and the owner of the motor I2C bus. |
| `communication` | The buses and pins that go off the processor. |
