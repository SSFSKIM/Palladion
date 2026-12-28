# Your film: volumes by discs

Read `../COMMON.md` first: what you may read, how to run, the order of work, the notes. This page adds what is special here. `commission.md` says what the film is for and what must hold. Words, story, staging and design are yours.

**Size.** 1920 × 1080 while you work, 60 pictures a second, 4K at the end.

**First show me the plan.** Write `storyboard.md` and report back before you build scenes. In it: the line of thought in ten sentences; each scene's spoken words and pictures; the numbers, worked out; which passages go without a cut, and why; what the filmed shots show, and the picture each begins and ends with. With it, two or three stills that show the look: the pot in its light, and the same solid opened, with its slices.

**How far a picture can go.** `~/.local/share/palladion-cinematic-3d/set/3-clock-target.mp4` and `4-earth-target.mp4` were made to find out what light, material and one continuous change into a diagram can do. Cut pictures out of them with `ffmpeg` and look before you design. They are samples of a level, neither your design nor a limit: where you see something richer or clearer, make that. Nothing else in that folder is for you.

**The filmed shots.** The guide says under "A generated shot" how a scene asks for one. Until it is bought a striped plate stands in for it, for as long. Don't buy any: write the description as carefully as a scene (who, hands, clay, room, light, lens, camera, what moves and what stays still, how it begins and ends), and design your own pot so that it can take over. Its first and last picture can be given to the model from your own scene; use that. I have drafts made from your descriptions, you choose with me and change the words. Models draw hands and turning things wrongly now and then: plan a shot that holds with little: one calm movement, no cut inside, 4 to 8 seconds.

**3D is slower to draw than the guide's flat scenes** on the machine without a graphics card. Work on stills, small (`--size 960x540`), and use videos for motion.

**Sound.** `scene.add_sound("file.wav", at=..., gain=...)` plays a file you made. Quiet, true sounds of the things one sees, and silence where someone thinks. Speech must always be understood at once: noises under words stay 15 dB or more below them.

**Margins.** Writing keeps 4% of the width and 5% of the height free on every side, and is readable on a phone.

**If a tool fails you,** go round it, and keep the smallest script that shows the fault in `faults/`. Those scripts go to the people who can mend it.
