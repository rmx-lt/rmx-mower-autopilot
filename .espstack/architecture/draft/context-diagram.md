# Context diagram

Drawn with the arch-diagrams skill, by its rules; not generated.

```mermaid
flowchart TD
  tester["tester"]
  computer["computer"]
  fw["rmx-mower-autopilot"]
  mower["mower"]
  tester -- "commands" --> computer
  tester -- "start button" --> fw
  computer <-- "↓ commands<hr/>↑ live values, test results" --> fw
  fw <-- "↓ motor power<hr/>↑ shaft angles, battery voltage" --> mower
  classDef subject stroke-width:3px
  class fw subject
  classDef person fill:none,stroke:#888
  class tester person
  classDef device fill:none,stroke:#3fb950,stroke-width:2px
  class computer,mower device
```
