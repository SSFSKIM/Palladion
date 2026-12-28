# Rendering debt

- **Lit lines lose the colour of shown air.** [The sharp line raster](shaders/view3d/lines_draw.slang#L272) dims a covering emissive stroke but drops `airOver.shown` under `unlit=True` haze, clouds or shader volumes, or neutral unlit halos, cones and shafts. The two-view path follows it in these cases so the picture does not change when motion stops. Carry the covered share of shown colour alongside scene light through the sharp line resolve, then change both paths together.
