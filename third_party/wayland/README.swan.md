# Wayland protocols

For sw_workspaces, sw_active_title, sw_dock, fractional scales, the shape of the pointer and the window itself. Unchanged copies, with
their licences at the top of each file:

- `ext-workspace-v1.xml`, from wayland-protocols 1.50. It has been there since 1.39, but the
  distributions that swan is built on can have an older one.
- `wlr-foreign-toplevel-management-unstable-v1.xml`, from wlr-protocols, which distributions rarely
  install.
- `wlr-layer-shell-unstable-v1.xml`, also from wlr-protocols.
- `fractional-scale-v1.xml` and `cursor-shape-v1.xml`, from wayland-protocols 1.45. They have been there since 1.31
  and 1.32, and Ubuntu 22.04, where releases are compiled, has 1.25.
- `xdg-shell.xml`, also from wayland-protocols 1.45, for the same reason.
- `wayland.xml`, the core protocol, from Wayland 1.22. Ubuntu 22.04 has 1.20, which doesn't know
  `wl_surface.preferred_buffer_scale`.
