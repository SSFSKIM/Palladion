"""Who and what the film is about, made once for all its scenes."""
import palladion as P

P.project.person("nurse", "a night nurse of about fifty with a tired, kind, long face, dark brown skin and greying black hair pinned up in a low bun, "
                 "wearing a pale blue hospital tunic with a fob watch, a dark blue cardigan with its sleeves pushed up, dark blue trousers and white clogs",
                 height=1.68, near=1.2)
P.project.creature("heron", "a grey heron with a long yellow bill, its wings folded", body="bird", height=.95, near=1.5)
P.project.thing("kettle", "an old enamelled camping kettle, dark green, chipped at the rim where the iron shows, with a curved spout, a round lid with a black "
                "wooden knob, and a wire handle with a turned wooden grip standing upright over it", size=(.30, .20, .30), made_of="enamelled iron", near=.8)
