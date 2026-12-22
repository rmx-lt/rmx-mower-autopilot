# Context diagram

Generated from .espstack/architecture/brief/world.yaml and .espstack/architecture/manifest by generate_diagrams.py; do not edit. Compare with the hand-drawn draft: compare_diagrams.py.

The device and the world around it.

```mermaid
flowchart TD
  n_system["rmx-mower-autopilot"]
  n_tester["tester"]
  n_phone["phone"]
  n_computer["computer"]
  n_satellites["satellites"]
  n_mower["mower"]
  n_gateway["gateway"]
  n_tester -- "commands" --> n_computer
  n_computer <-- "↓ commands<hr/>↑ live values, test results" --> n_system
  n_tester -- "start button" --> n_system
  n_system <-- "↓ state, wheel speeds, battery<hr/>↑ driving commands,<br/>new certificate" --> n_phone
  n_satellites -- "navigation signals" --> n_system
  n_system <-- "↓ motor power<hr/>↑ shaft angles,<br/>battery voltage" --> n_mower
  n_system <-- "↓ modem bytes, power key,<br/>questions<hr/>↑ modem bytes, modem state,<br/>pause, version" --> n_gateway
  classDef subject stroke-width:3px
  class n_system subject
  classDef person fill:none,stroke:#888
  class n_tester person
  classDef system fill:none,stroke:#58a6ff,stroke-width:2px
  class n_satellites system
  classDef device fill:none,stroke:#3fb950,stroke-width:2px
  class n_phone,n_computer,n_mower,n_gateway device
```
