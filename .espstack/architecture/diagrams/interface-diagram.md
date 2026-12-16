# Interface diagram

Generated from .espstack/architecture/brief/world.yaml and .espstack/architecture/manifest by generate_diagrams.py; do not edit. Compare with the hand-drawn draft: compare_diagrams.py.

Each feature and core group with its api headers and its components; an arrow from a user to the header it uses, a dashed arrow from a header to the headers it includes, a thick arrow from the component that implements an api header to it.

```mermaid
flowchart LR
  subgraph e_motion["motion (feature)"]
    h_motion_start["motion_start.h"]
    h_motion["motion.h"]
    subgraph n_encoder_driver["encoder driver"]
      h_encoder_driver["encoder_driver.h"]
    end
    n_motion_control["motion control"]
    subgraph n_motor_bus["motor bus"]
      h_motor_bus["motor_bus.h"]
      h_motor_bus_out["motor_bus_out.h"]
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
    subgraph n_test_command["test command"]
      h_test_command["test_command.h"]
    end
    n_test_runner["test runner"]
    subgraph n_test_sequence["test sequence"]
      h_test_sequence["test_sequence.h"]
    end
  end
  subgraph e_direct_link["direct link (feature)"]
    h_direct_link["direct_link.h"]
    subgraph n_access_point_driver["access point driver"]
      h_access_point_driver["access_point_driver.h"]
    end
    n_link_server["link server"]
  end
  subgraph e_storage["storage (core)"]
    h_storage_settings["storage_settings.h"]
    h_storage_edit["storage_edit.h"]
    h_storage_list["storage_list.h"]
    h_storage_log["storage_log.h"]
    h_storage_password["storage_password.h"]
    h_storage_password_edit["storage_password_edit.h"]
    n_flash_store["flash store"]
  end
  n_main["main"]
  n_battery_monitor --> h_battery_sensor_driver
  n_battery_monitor --> h_battery_level
  n_battery_monitor --> h_storage_settings
  n_battery_monitor --> h_storage_edit
  n_encoder_driver --> h_motor_bus
  n_link_server --> h_access_point_driver
  n_link_server --> h_storage_password
  n_main --> h_motion_start
  n_main --> h_drive_test
  n_main --> h_direct_link
  n_motion_control --> h_motor_bus_close
  n_motion_control --> h_motor_output_driver
  n_motion_control --> h_motor_output_driver_close
  n_motion_control --> h_encoder_driver
  n_motion_control --> h_shaft_motion
  n_motion_control --> h_wheel_control
  n_motion_control --> h_motor_guard
  n_motion_control --> h_storage_settings
  n_motor_bus --> h_storage_settings
  n_motor_output_driver --> h_motor_bus
  n_motor_output_driver --> h_motor_bus_out
  n_test_runner --> h_test_command
  n_test_runner --> h_test_sequence
  n_test_runner --> h_motion
  n_test_runner --> h_battery
  n_test_runner --> h_console_driver
  n_test_runner --> h_button_driver
  n_test_runner --> h_storage_settings
  n_test_runner --> h_storage_edit
  n_test_runner --> h_storage_list
  n_test_runner --> h_storage_log
  n_test_runner --> h_storage_password_edit
  n_motion_control ==>|implements| h_motion_start
  n_motion_control ==>|implements| h_motion
  n_battery_monitor ==>|implements| h_battery
  n_test_runner ==>|implements| h_drive_test
  n_link_server ==>|implements| h_direct_link
  n_flash_store ==>|implements| h_storage_settings
  n_flash_store ==>|implements| h_storage_edit
  n_flash_store ==>|implements| h_storage_list
  n_flash_store ==>|implements| h_storage_log
  n_flash_store ==>|implements| h_storage_password
  n_flash_store ==>|implements| h_storage_password_edit
  classDef entry fill:none,stroke:#888,stroke-dasharray:3 3
  class e_motion,e_battery,e_drive_test,e_direct_link,e_storage entry
  classDef api stroke:#58a6ff,stroke-width:2px
  class h_motion_start,h_motion,h_battery,h_drive_test,h_direct_link,h_storage_settings,h_storage_edit,h_storage_list,h_storage_log,h_storage_password,h_storage_password_edit api
  classDef main stroke-width:3px
  class n_main main
```
