# rmx-mower-autopilot — notes for agents

Project-wide agent rules live in the meta repo's [CLAUDE.md](https://github.com/rmx-lt/blade-of-grass/blob/development/CLAUDE.md); read it first. This file only adds what is specific to this repo.

## Firmware

The design is `.espstack/architecture/`: the brief (requirements first), the manifest, and the generated diagrams. Change it with the espstack plugin (`esp-mode`, playbook `arch-change`) before the code. Code never cites a requirement ID.

The first architecture covers the epic https://github.com/rmx-lt/rmx-mower-autopilot/issues/26. Each later epic adds its own requirements and components.
