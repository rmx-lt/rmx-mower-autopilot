# Interface diagram

Generated from .espstack/architecture/brief/world.yaml and .espstack/architecture/manifest by generate_diagrams.py; do not edit. Compare with the hand-drawn draft: compare_diagrams.py.

Each feature and core group with its api headers and its components; an arrow from a user to the header it uses, a dashed arrow from a header to the headers it includes, a thick arrow from the component that implements an api header to it.

```mermaid
flowchart LR
  subgraph e_motion["motion (feature)"]
    h_motion_start["motion_start.h"]
    h_motion["motion.h"]
    h_motion_duty["motion_duty.h"]
    h_motion_silence["motion_silence.h"]
    h_motion_report["motion_report.h"]
    n_bus_report["bus report"]
    subgraph n_encoder_driver["encoder driver"]
      h_encoder_driver["encoder_driver.h"]
    end
    subgraph n_motion_control["motion control"]
      h_motion_control_bus["motion_control_bus.h"]
    end
    subgraph n_motor_bus["motor bus"]
      h_motor_bus_chip["motor_bus_chip.h"]
      h_motor_bus["motor_bus.h"]
      h_motor_bus_out["motor_bus_out.h"]
      h_motor_bus_repair["motor_bus_repair.h"]
      h_motor_bus_close["motor_bus_close.h"]
    end
    subgraph n_motor_guard["motor guard"]
      h_motor_guard["motor_guard.h"]
    end
    subgraph n_motor_output_driver["motor output driver"]
      h_motor_output_driver["motor_output_driver.h"]
      h_motor_output_driver_close["motor_output_driver_close.h"]
    end
    subgraph n_shaft_motion["shaft motion"]
      h_shaft_motion["shaft_motion.h"]
    end
    subgraph n_wheel_control["wheel control"]
      h_wheel_control["wheel_control.h"]
    end
  end
  subgraph e_battery["battery (feature)"]
    h_battery["battery.h"]
    h_battery_last["battery_last.h"]
    h_battery_now["battery_now.h"]
    subgraph n_battery_level["battery level"]
      h_battery_level["battery_level.h"]
    end
    n_battery_monitor["battery monitor"]
    subgraph n_battery_sensor_driver["battery sensor driver"]
      h_battery_sensor_driver["battery_sensor_driver.h"]
    end
  end
  subgraph e_drive_test["drive test (feature)"]
    h_drive_test["drive_test.h"]
    subgraph n_button_driver["button driver"]
      h_button_driver["button_driver.h"]
    end
    subgraph n_console_driver["console driver"]
      h_console_driver["console_driver.h"]
    end
    subgraph n_modem_test["modem test"]
      h_modem_test["modem_test.h"]
    end
    subgraph n_test_command["test command"]
      h_test_command["test_command.h"]
    end
    n_test_runner["test runner"]
    subgraph n_test_sequence["test sequence"]
      h_test_sequence["test_sequence.h"]
    end
  end
  subgraph e_update["update (feature)"]
    h_update_start["update_start.h"]
    h_update["update.h"]
    h_update_link["update_link.h"]
    subgraph n_firmware_file["firmware file"]
      h_firmware_file["firmware_file.h"]
    end
    n_update_task["update task"]
  end
  subgraph e_control["control (feature)"]
    h_control_start["control_start.h"]
    h_control["control.h"]
    h_control_receive["control_receive.h"]
    h_control_local["control_local.h"]
    h_control_borrow["control_borrow.h"]
    h_control_connection["control_connection.h"]
    h_control_catalogue["control_catalogue.h"]
    h_control_event["control_event.h"]
    subgraph n_axle_position["axle position"]
      h_axle_position["axle_position.h"]
    end
    subgraph n_control_message["control message"]
      h_control_message["control_message.h"]
    end
    n_control_task["control task"]
    subgraph n_metric_table["metric table"]
      h_metric_table["metric_table.h"]
      h_metric_table_stream["metric_table_stream.h"]
      h_metric_table_types["metric_table_types.h"]
    end
    subgraph n_monitor_task["monitor task"]
      h_monitor_task["monitor_task.h"]
    end
    subgraph n_mower_mode["mower mode"]
      h_mower_mode["mower_mode.h"]
    end
    subgraph n_stream_table["stream table"]
      h_stream_table["stream_table.h"]
      h_stream_table_types["stream_table_types.h"]
    end
    subgraph n_system_meter["system meter"]
      h_system_meter["system_meter.h"]
    end
  end
  subgraph e_enrollment["enrollment (feature)"]
    h_enrollment_start["enrollment_start.h"]
    h_enrollment_page["enrollment_page.h"]
    h_enrollment_login["enrollment_login.h"]
    subgraph n_code_message["code message"]
      h_code_message["code_message.h"]
    end
    subgraph n_code_page["code page"]
      h_code_page["code_page.h"]
    end
    subgraph n_code_state["code state"]
      h_code_state["code_state.h"]
    end
    n_enrollment_task["enrollment task"]
    subgraph n_server_request["server request"]
      h_server_request["server_request.h"]
    end
  end
  subgraph e_server_link["server link (feature)"]
    h_server_link_start["server_link_start.h"]
    h_server_link["server_link.h"]
    subgraph n_broker_session["broker session"]
      h_broker_session["broker_session.h"]
    end
    subgraph n_crash_message["crash message"]
      h_crash_message["crash_message.h"]
    end
    subgraph n_crash_sender["crash sender"]
      h_crash_sender["crash_sender.h"]
    end
    n_server_link_task["server link task"]
    subgraph n_server_state["server state"]
      h_server_state["server_state.h"]
    end
  end
  subgraph e_direct_link["direct link (feature)"]
    h_direct_link["direct_link.h"]
    subgraph n_access_point_driver["access point driver"]
      h_access_point_driver["access_point_driver.h"]
    end
    subgraph n_link_encryption["link encryption"]
      h_link_encryption["link_encryption.h"]
    end
    n_link_server["link server"]
    subgraph n_name_answer["name answer"]
      h_name_answer["name_answer.h"]
    end
    subgraph n_name_server["name server"]
      h_name_server["name_server.h"]
    end
    subgraph n_page_server["page server"]
      h_page_server["page_server.h"]
    end
  end
  subgraph e_storage["storage (core)"]
    h_storage_settings["storage_settings.h"]
    h_storage_edit["storage_edit.h"]
    h_storage_list["storage_list.h"]
    h_storage_log["storage_log.h"]
    h_storage_password["storage_password.h"]
    h_storage_password_edit["storage_password_edit.h"]
    h_storage_boot["storage_boot.h"]
    h_storage_fill["storage_fill.h"]
    h_storage_certificate["storage_certificate.h"]
    h_storage_update["storage_update.h"]
    h_storage_firmware["storage_firmware.h"]
    h_storage_identity["storage_identity.h"]
    h_storage_caster["storage_caster.h"]
    h_storage_caster_edit["storage_caster_edit.h"]
    n_firmware_place["firmware place"]
    n_flash_store["flash store"]
  end
  subgraph e_certificate["certificate (core)"]
    h_certificate["certificate.h"]
    h_certificate_edit["certificate_edit.h"]
    h_certificate_name["certificate_name.h"]
    h_certificate_new["certificate_new.h"]
    h_certificate_text["certificate_text.h"]
    h_certificate_login["certificate_login.h"]
    subgraph n_certificate_check["certificate check"]
      h_certificate_check["certificate_check.h"]
    end
    n_certificate_keeper["certificate keeper"]
    subgraph n_certificate_request["certificate request"]
      h_certificate_request["certificate_request.h"]
    end
  end
  subgraph e_gnss["gnss (core)"]
    h_gnss_start["gnss_start.h"]
    h_gnss["gnss.h"]
    h_gnss_gga["gnss_gga.h"]
    h_gnss_correction["gnss_correction.h"]
    subgraph n_gnss_message["gnss message"]
      h_gnss_message["gnss_message.h"]
    end
    n_gnss_receiver["gnss receiver"]
    subgraph n_gnss_uart_driver["gnss uart driver"]
      h_gnss_uart_driver["gnss_uart_driver.h"]
    end
  end
  subgraph e_gateway_link["gateway link (core)"]
    h_gateway_link_start["gateway_link_start.h"]
    h_gateway_link_data["gateway_link_data.h"]
    h_gateway_link_power["gateway_link_power.h"]
    h_gateway_link_power_key["gateway_link_power_key.h"]
    h_gateway_link_radio["gateway_link_radio.h"]
    h_gateway_link_radio_state["gateway_link_radio_state.h"]
    h_gateway_link_version["gateway_link_version.h"]
    n_bridge_channels["bridge channels"]
    subgraph n_bridge_frame["bridge frame"]
      h_bridge_frame["bridge_frame.h"]
    end
    subgraph n_bridge_uart_driver["bridge uart driver"]
      h_bridge_uart_driver["bridge_uart_driver.h"]
    end
  end
  subgraph e_internet["internet (core)"]
    h_internet_start["internet_start.h"]
    h_internet["internet.h"]
    h_internet_clock["internet_clock.h"]
    h_internet_pause["internet_pause.h"]
    h_internet_motors["internet_motors.h"]
    n_internet_task["internet task"]
    subgraph n_modem_session["modem session"]
      h_modem_session["modem_session.h"]
    end
    subgraph n_network_time["network time"]
      h_network_time["network_time.h"]
    end
  end
  subgraph e_corrections["corrections (core)"]
    h_corrections_start["corrections_start.h"]
    h_corrections["corrections.h"]
    subgraph n_caster_message["caster message"]
      h_caster_message["caster_message.h"]
    end
    subgraph n_caster_session["caster session"]
      h_caster_session["caster_session.h"]
    end
    subgraph n_caster_state["caster state"]
      h_caster_state["caster_state.h"]
    end
    n_corrections_task["corrections task"]
  end
  subgraph e_geometry["geometry (core)"]
    h_geometry["geometry.h"]
    n_geometry_table["geometry table"]
  end
  subgraph e_connection_memory["connection memory (core)"]
    h_connection_memory["connection_memory.h"]
    h_connection_memory_login["connection_memory_login.h"]
    n_memory_share["memory share"]
  end
  subgraph e_kept_text["kept text (core)"]
    h_kept_text["kept_text.h"]
    n_kept_text_ring["kept text ring"]
  end
  subgraph e_logbook["logbook (core)"]
    h_logbook_start["logbook_start.h"]
    h_logbook_send["logbook_send.h"]
    h_logbook_level["logbook_level.h"]
    h_logbook_secret["logbook_secret.h"]
    h_logbook_count["logbook_count.h"]
    subgraph n_log_filter["log filter"]
      h_log_filter["log_filter.h"]
    end
    n_log_keeper["log keeper"]
  end
  subgraph e_crash_report["crash report (core)"]
    h_crash_report_start["crash_report_start.h"]
    h_crash_report["crash_report.h"]
    h_crash_report_send["crash_report_send.h"]
    n_crash_store["crash store"]
  end
  n_main["main"]
  n_battery_monitor --> h_battery_sensor_driver
  n_battery_monitor --> h_battery_level
  n_battery_monitor --> h_storage_settings
  n_bridge_channels --> h_bridge_frame
  n_bridge_channels --> h_bridge_uart_driver
  n_broker_session --> h_connection_memory
  n_bus_report --> h_motion_control_bus
  n_certificate_keeper --> h_certificate_check
  n_certificate_keeper --> h_certificate_request
  n_certificate_keeper --> h_storage_certificate
  n_certificate_keeper --> h_storage_identity
  n_control_message --> h_geometry
  n_control_task --> h_mower_mode
  n_control_task --> h_control_message
  n_control_task --> h_metric_table
  n_control_task --> h_monitor_task
  n_control_task --> h_axle_position
  n_control_task --> h_geometry
  n_control_task --> h_system_meter
  n_control_task --> h_motion
  n_control_task --> h_battery_last
  n_control_task --> h_battery_now
  n_control_task --> h_kept_text
  n_control_task --> h_logbook_level
  n_control_task --> h_crash_report
  n_control_task --> h_gnss
  n_control_task --> h_storage_settings
  n_control_task --> h_storage_edit
  n_control_task --> h_storage_list
  n_control_task --> h_storage_boot
  n_control_task --> h_storage_fill
  n_control_task --> h_storage_caster_edit
  n_control_task --> h_certificate
  n_control_task --> h_certificate_edit
  n_control_task --> h_corrections
  n_control_task --> h_internet
  n_control_task --> h_internet_clock
  n_control_task --> h_internet_motors
  n_control_task --> h_gateway_link_version
  n_control_task --> h_gateway_link_power
  n_control_task --> h_update
  n_corrections_task --> h_caster_state
  n_corrections_task --> h_caster_message
  n_corrections_task --> h_caster_session
  n_corrections_task --> h_gnss_gga
  n_corrections_task --> h_gnss_correction
  n_corrections_task --> h_internet
  n_corrections_task --> h_storage_caster
  n_corrections_task --> h_logbook_secret
  n_crash_sender --> h_crash_message
  n_crash_sender --> h_crash_report_send
  n_crash_sender --> h_control_borrow
  n_crash_sender --> h_storage_boot
  n_encoder_driver --> h_motor_bus
  n_enrollment_task --> h_code_state
  n_enrollment_task --> h_code_message
  n_enrollment_task --> h_code_page
  n_enrollment_task --> h_server_request
  n_enrollment_task --> h_certificate_new
  n_enrollment_task --> h_certificate_name
  n_enrollment_task --> h_control_borrow
  n_enrollment_task --> h_internet
  n_enrollment_task --> h_internet_clock
  n_gnss_receiver --> h_gnss_message
  n_gnss_receiver --> h_gnss_uart_driver
  n_internet_task --> h_modem_session
  n_internet_task --> h_network_time
  n_internet_task --> h_gateway_link_power
  n_internet_task --> h_gateway_link_power_key
  n_internet_task --> h_gateway_link_radio
  n_internet_task --> h_gateway_link_radio_state
  n_link_encryption --> h_certificate_text
  n_link_encryption --> h_connection_memory
  n_link_server --> h_access_point_driver
  n_link_server --> h_link_encryption
  n_link_server --> h_name_server
  n_link_server --> h_page_server
  n_link_server --> h_storage_password
  n_link_server --> h_logbook_secret
  n_link_server --> h_control
  n_link_server --> h_control_receive
  n_link_server --> h_control_connection
  n_log_keeper --> h_log_filter
  n_log_keeper --> h_kept_text
  n_log_keeper --> h_internet_clock
  n_log_keeper --> h_storage_boot
  n_main --> h_logbook_start
  n_main --> h_crash_report_start
  n_main --> h_motion_start
  n_main --> h_control_start
  n_main --> h_gnss_start
  n_main --> h_gateway_link_start
  n_main --> h_internet_start
  n_main --> h_corrections_start
  n_main --> h_update_start
  n_main --> h_enrollment_start
  n_main --> h_server_link_start
  n_main --> h_drive_test
  n_main --> h_direct_link
  n_modem_session --> h_gateway_link_data
  n_modem_test --> h_gateway_link_data
  n_modem_test --> h_gateway_link_power
  n_modem_test --> h_gateway_link_power_key
  n_modem_test --> h_internet_pause
  n_monitor_task --> h_stream_table
  n_monitor_task --> h_stream_table_types
  n_monitor_task --> h_metric_table_types
  n_motion_control --> h_motor_bus_close
  n_motion_control --> h_motor_bus_repair
  n_motion_control --> h_motor_output_driver
  n_motion_control --> h_motor_output_driver_close
  n_motion_control --> h_encoder_driver
  n_motion_control --> h_shaft_motion
  n_motion_control --> h_wheel_control
  n_motion_control --> h_motor_guard
  n_motion_control --> h_storage_settings
  n_motion_control --> h_geometry
  n_motor_bus --> h_storage_settings
  n_motor_output_driver --> h_motor_bus
  n_motor_output_driver --> h_motor_bus_out
  n_name_server --> h_name_answer
  n_name_server --> h_certificate_name
  n_page_server --> h_enrollment_page
  n_server_link_task --> h_crash_sender
  n_server_link_task --> h_server_state
  n_server_link_task --> h_broker_session
  n_server_link_task --> h_certificate_login
  n_server_link_task --> h_connection_memory_login
  n_server_link_task --> h_control
  n_server_link_task --> h_control_receive
  n_server_link_task --> h_control_connection
  n_server_link_task --> h_control_catalogue
  n_server_link_task --> h_control_event
  n_server_link_task --> h_enrollment_login
  n_server_link_task --> h_internet
  n_server_link_task --> h_internet_clock
  n_server_link_task --> h_logbook_send
  n_server_link_task --> h_update_link
  n_server_request --> h_connection_memory
  n_stream_table --> h_metric_table_stream
  n_stream_table --> h_metric_table_types
  n_test_runner --> h_test_command
  n_test_runner --> h_test_sequence
  n_test_runner --> h_modem_test
  n_test_runner --> h_gateway_link_version
  n_test_runner --> h_gateway_link_power
  n_test_runner --> h_gateway_link_power_key
  n_test_runner --> h_gateway_link_radio
  n_test_runner --> h_corrections
  n_test_runner --> h_internet
  n_test_runner --> h_internet_clock
  n_test_runner --> h_server_link
  n_test_runner --> h_logbook_count
  n_test_runner --> h_motion
  n_test_runner --> h_motion_duty
  n_test_runner --> h_motion_silence
  n_test_runner --> h_motion_report
  n_test_runner --> h_battery
  n_test_runner --> h_gnss
  n_test_runner --> h_control_local
  n_test_runner --> h_control_borrow
  n_test_runner --> h_console_driver
  n_test_runner --> h_button_driver
  n_test_runner --> h_storage_settings
  n_test_runner --> h_storage_edit
  n_test_runner --> h_storage_list
  n_test_runner --> h_storage_log
  n_test_runner --> h_storage_password_edit
  n_update_task --> h_firmware_file
  n_update_task --> h_storage_firmware
  n_update_task --> h_storage_update
  n_update_task --> h_storage_boot
  n_motion_control ==>|implements| h_motion_start
  n_motion_control ==>|implements| h_motion
  n_motion_control ==>|implements| h_motion_duty
  n_motion_control ==>|implements| h_motion_silence
  n_bus_report ==>|implements| h_motion_report
  n_battery_monitor ==>|implements| h_battery
  n_battery_monitor ==>|implements| h_battery_last
  n_battery_monitor ==>|implements| h_battery_now
  n_test_runner ==>|implements| h_drive_test
  n_update_task ==>|implements| h_update_start
  n_update_task ==>|implements| h_update
  n_update_task ==>|implements| h_update_link
  n_control_task ==>|implements| h_control_start
  n_control_task ==>|implements| h_control
  n_control_task ==>|implements| h_control_receive
  n_control_task ==>|implements| h_control_local
  n_control_task ==>|implements| h_control_borrow
  n_control_task ==>|implements| h_control_connection
  n_control_task ==>|implements| h_control_catalogue
  n_control_task ==>|implements| h_control_event
  n_enrollment_task ==>|implements| h_enrollment_start
  n_enrollment_task ==>|implements| h_enrollment_page
  n_enrollment_task ==>|implements| h_enrollment_login
  n_server_link_task ==>|implements| h_server_link_start
  n_server_link_task ==>|implements| h_server_link
  n_link_server ==>|implements| h_direct_link
  n_flash_store ==>|implements| h_storage_settings
  n_flash_store ==>|implements| h_storage_edit
  n_flash_store ==>|implements| h_storage_list
  n_flash_store ==>|implements| h_storage_log
  n_flash_store ==>|implements| h_storage_password
  n_flash_store ==>|implements| h_storage_password_edit
  n_flash_store ==>|implements| h_storage_boot
  n_flash_store ==>|implements| h_storage_fill
  n_flash_store ==>|implements| h_storage_certificate
  n_flash_store ==>|implements| h_storage_update
  n_firmware_place ==>|implements| h_storage_firmware
  n_flash_store ==>|implements| h_storage_identity
  n_flash_store ==>|implements| h_storage_caster
  n_flash_store ==>|implements| h_storage_caster_edit
  n_certificate_keeper ==>|implements| h_certificate
  n_certificate_keeper ==>|implements| h_certificate_edit
  n_certificate_keeper ==>|implements| h_certificate_name
  n_certificate_keeper ==>|implements| h_certificate_new
  n_certificate_keeper ==>|implements| h_certificate_text
  n_certificate_keeper ==>|implements| h_certificate_login
  n_gnss_receiver ==>|implements| h_gnss_start
  n_gnss_receiver ==>|implements| h_gnss
  n_gnss_receiver ==>|implements| h_gnss_gga
  n_gnss_receiver ==>|implements| h_gnss_correction
  n_bridge_channels ==>|implements| h_gateway_link_start
  n_bridge_channels ==>|implements| h_gateway_link_data
  n_bridge_channels ==>|implements| h_gateway_link_power
  n_bridge_channels ==>|implements| h_gateway_link_power_key
  n_bridge_channels ==>|implements| h_gateway_link_radio
  n_bridge_channels ==>|implements| h_gateway_link_radio_state
  n_bridge_channels ==>|implements| h_gateway_link_version
  n_internet_task ==>|implements| h_internet_start
  n_internet_task ==>|implements| h_internet
  n_network_time ==>|implements| h_internet_clock
  n_internet_task ==>|implements| h_internet_pause
  n_internet_task ==>|implements| h_internet_motors
  n_corrections_task ==>|implements| h_corrections_start
  n_corrections_task ==>|implements| h_corrections
  n_geometry_table ==>|implements| h_geometry
  n_memory_share ==>|implements| h_connection_memory
  n_memory_share ==>|implements| h_connection_memory_login
  n_kept_text_ring ==>|implements| h_kept_text
  n_log_keeper ==>|implements| h_logbook_start
  n_log_keeper ==>|implements| h_logbook_send
  n_log_keeper ==>|implements| h_logbook_level
  n_log_keeper ==>|implements| h_logbook_secret
  n_log_keeper ==>|implements| h_logbook_count
  n_crash_store ==>|implements| h_crash_report_start
  n_crash_store ==>|implements| h_crash_report
  n_crash_store ==>|implements| h_crash_report_send
  h_metric_table -.-> h_metric_table_types
  h_metric_table_stream -.-> h_metric_table_types
  h_motor_bus -.-> h_motor_bus_chip
  h_motor_bus_out -.-> h_motor_bus_chip
  h_motor_bus_repair -.-> h_motor_bus_chip
  h_stream_table -.-> h_stream_table_types
  h_battery -.-> h_battery_last
  h_control_receive -.-> h_control
  classDef entry fill:none,stroke:#888,stroke-dasharray:3 3
  class e_motion,e_battery,e_drive_test,e_update,e_control,e_enrollment,e_server_link,e_direct_link,e_storage,e_certificate,e_gnss,e_gateway_link,e_internet,e_corrections,e_geometry,e_connection_memory,e_kept_text,e_logbook,e_crash_report entry
  classDef api stroke:#58a6ff,stroke-width:2px
  class h_motion_start,h_motion,h_motion_duty,h_motion_silence,h_motion_report,h_battery,h_battery_last,h_battery_now,h_drive_test,h_update_start,h_update,h_update_link,h_control_start,h_control,h_control_receive,h_control_local,h_control_borrow,h_control_connection,h_control_catalogue,h_control_event,h_enrollment_start,h_enrollment_page,h_enrollment_login,h_server_link_start,h_server_link,h_direct_link,h_storage_settings,h_storage_edit,h_storage_list,h_storage_log,h_storage_password,h_storage_password_edit,h_storage_boot,h_storage_fill,h_storage_certificate,h_storage_update,h_storage_firmware,h_storage_identity,h_storage_caster,h_storage_caster_edit,h_certificate,h_certificate_edit,h_certificate_name,h_certificate_new,h_certificate_text,h_certificate_login,h_gnss_start,h_gnss,h_gnss_gga,h_gnss_correction,h_gateway_link_start,h_gateway_link_data,h_gateway_link_power,h_gateway_link_power_key,h_gateway_link_radio,h_gateway_link_radio_state,h_gateway_link_version,h_internet_start,h_internet,h_internet_clock,h_internet_pause,h_internet_motors,h_corrections_start,h_corrections,h_geometry,h_connection_memory,h_connection_memory_login,h_kept_text,h_logbook_start,h_logbook_send,h_logbook_level,h_logbook_secret,h_logbook_count,h_crash_report_start,h_crash_report,h_crash_report_send api
  classDef main stroke-width:3px
  class n_main main
```
