# What a Curve Can Hold

*Stills of the look, in `plan/`: `1-pot.png`, the pot in its light (the filmed shots begin and end on this picture); `2-open.png`, opened, twelve slices in it; `3-slice.png`, lying, one slice taken out; `4-rings.png`, a trial of scene 3's argument.*

A film of about eight and a half minutes on volumes of revolution by discs. Seven scenes, 1010 spoken words; the times are the words at 2.45 a second, and the pauses.

## The line of thought

1. A potter's hands hold still while the clay turns, so every point of the wall keeps one distance from a line: a whole pot is one curve, turned.
2. How much it holds is hard to say because its width is different at every height, and multiplying needs a width that stays.
3. So take a slice too thin for the width to change much: whatever turns at a fixed distance draws a circle, what lies between it and the axis fills the circle in, and the slice is a disc, π r² times its thickness.
4. The disc is not quite the slice, because the wall leans: one disc is a little too small, one a little too large, and we name that debt and pay it.
5. Fill the pot with the small discs, then with the large ones: its volume is caught between two sums, and what separates them, slid together, is about as much as three slices; so it shrinks to nothing with the thickness, and the one number left between is the integral.
6. Try that on a shape we know: the pot's wall straightens into a cone, and out comes one third of base times height, with the third now seen to come from integrating x².
7. The wall bends back, and the pot gives 320π cubic centimetres: a litre and a teaspoon, which is a claim that a bottle and a spoon can test.
8. To be filled the pot must stand, so its axis is no longer the x-axis, and we ask what that changes: only what the radius is measured from, and which way the slices are stacked.
9. One curve in a box shows it whole: about each of the box's four sides it makes another solid, and one sentence sets up all four.
10. Then we pour a litre: the water stops one millimetre short, the teaspoon brings it to the brim, and the hands come back to the next curve.

The sentence the viewer should carry off: **the radius is measured from the line you turn about, and the slices are stacked along it.**

## Look

One dark workshop with a window on the left. The light on the pot never changes sides; when mathematics begins the room goes dark and the pot stays lit, so it is the same pot in the same place. Five colours, each with one meaning all through:

| Colour | Means |
|---|---|
| clay | the wall. Freshly cut it is paler |
| blue | what the pot holds: slices, later water |
| gold | the distance from the axis: the curve, r, and r in every formula |
| mint | the thickness and the way the slices are stacked: dx, dy |
| pale rose, two tones | what lies between the small and the large discs: the gap |

Everything written is cream. The axis is a thin cream line. Discs have a small broken edge that catches the light, so that one tells them apart at any size, and stand a hair apart. (In the stills the hair is 5% of a disc; in the film it will be 1 to 2%. The sums are always of the full discs.)

The pot is opened always in the same way: the front half of the wall turns away about the axis, like a door that goes round, and leaves pale cut clay. In front: whole blue discs, that stand out of the half wall towards us. Behind them: the wall.

## The numbers

**The pot** (inside, in cm; x is the height over the floor)

- r(x)² = (x³ − 22x² + 120x + 144)/9 = 16 + x(x − 10)(x − 12)/9 on [0, 12]
- r = 4 at the floor, 6.124 at the belly (x = 3.62), 3.844 at the neck (x = 11.05), 4 at the rim
- r² at x = 0, 1, … 12, times 9: 144, 243, 304, 333, 336, 319, 288, 249, 208, 171, 144, 133, 144
- V = π/9 · [x⁴/4 − 22x³/3 + 60x² + 144x] from 0 to 12 = π/9 · (5184 − 12672 + 8640 + 1728) = π/9 · 2880 = **320π = 1005.31 cm³**
- a litre fills it to 1.06 mm under the rim (5.31 cm³ over an opening of 50.3 cm²); a level 5 ml spoon leaves 0.3 ml, six drops, to the brim
- the wall is 5.5 mm thick and lies outside the curve; nothing of it is counted

**One slice**, from x = 6 to 7: r(6)² = 32 and r(7)² = 27.67, so the larger disc has 32π = 100.5 cm³, the smaller 27.67π = 86.9 cm³. The true slice is 93.8.

**The stacks.** In each slice the smallest and the largest radius the wall has there:

| slices | thickness | small discs | large discs | gap |
|---|---|---|---|---|
| 12 | 1 cm | 931.6 | 1073.9 | 142.3 |
| 24 | 5 mm | 968.9 | 1040.3 | 71.4 |
| 48 | 2.5 mm | 987.3 | 1023.0 | 35.7 |
| 120 | 1 mm | 998.1 | 1012.4 | 14.3 |

Why the gap goes: in 12 slices it is 12 rings. Going from the floor to the belly each ring begins at the radius where the one before it ended, so slid together they fill one flat ring, from 4 to 6.124. From the belly to the neck they fill a second, from 6.11 down to 3.845. The last, at the lip, is a third, very thin one, 3.844 to 4. Three rings as thick as one slice: together never more than π · 45.5 cm² times dx, whatever the number of slices (12 slices: 45.29, 24: 45.44, 120: 45.45). The thickness goes to 0, so the gap does. (This is the real reason, not only a picture of it, for a wall that goes out and in a few times. The film says "the picture shows why", and does not say "proof".)

**The cone** on the same [0, 12]: r = x/2, V = π∫x²/4 dx = (π/4)(12³/3) = 144π, and ⅓ · π·6² · 12 = 144π.

**Four lines**, y = √x from (0, 0) to (4, 2) in the box [0, 4] × [0, 2]. Always the region between the curve and the line, so that it touches the line all along and every slice is whole:

| line | radius | stacked along | integral | volume |
|---|---|---|---|---|
| y = 0 | √x | x, [0, 4] | ∫ π(√x)² dx | 8π = 25.1 |
| y = 2 | 2 − √x | x, [0, 4] | ∫ π(2 − √x)² dx = π(16 − 64/3 + 8) | 8π/3 = 8.4 |
| x = 0 | y² | y, [0, 2] | ∫ π(y²)² dy | 32π/5 = 20.1 |
| x = 4 | 4 − y² | y, [0, 2] | ∫ π(4 − y²)² dy = π(32 − 64/3 + 32/5) | 256π/15 = 53.6 |

**The litre** stands over the pot in a glass cylinder of radius 6 cm, so 8.84 cm high; both levels are worked out from one amount of water at every moment. The spoon is a hemisphere of radius 1.34 cm, which is 5 ml, drawn that large.

## Scenes

Words in quotation marks are spoken. (…) is a pause.

### 1 · Hands — about 57 s

> "Look at the hands. (…) They hardly move. It is the clay that moves: every turn of the wheel brings the whole wall past them. (…)
> A point on that wall keeps its height, and it keeps its distance from the middle line, the axis. So take the whole pot away, but for one curve. (…) Turn the curve once about the axis, and the pot is back.
> And now a plain question. How much does it hold?
> A box would be easy: multiply. But which width should I take here? This pot has another one at every height."

- Black. The first filmed shot fades up (8 s, below). The hands draw away; the last filmed picture is my pot, on my wheel, turning. No cut: what is seen next is drawn.
- "A point on that wall": a gold dot on the turning wall, with its circle drawn behind it, and a gold line to the axis that does not change its length. The room darkens to a tenth.
- "take the whole pot away": the wall turns away about the axis, a full turn backwards, until only its profile stands there in gold, with the axis. "Turn the curve once": it comes round again, slowly, the gold edge leading.
- Title over the turning pot, two seconds, small, low on the left.
- "How much": silence for a second. Then gold widths at three heights, 4, 6.1, 3.8, each with its number.

### 2 · A slice — about 85 s

> "So don't measure the pot. Measure a slice of it, so thin that the width has hardly time to change. (…)
> What shape is it? One point of the wall, going round, stays at one distance from the axis. That draws a circle. And all that lies between that point and the axis goes round with it, and fills the circle in. The slice is a disc.
> Its area is pi r squared. Give it a thickness, and you have a volume: pi r squared, times the thickness. Six centimetres up, r squared is thirty-two. One centimetre thick, that slice is about a hundred cubic centimetres.
> About: the wall leans, and a disc's edge is straight. Take the radius from below, and the disc is a little too large; from above, a little too small. We owe something here. (…)
> Now tip your head to the side. (…) The axis is an x-axis. The wall is the graph of a function, and its height over the axis is the radius. A slice at x has the volume pi, times f of x squared, times dx: a small step along the axis."

- Same shot goes on. The front of the wall turns away; inside, dark and empty, one thin layer lights up blue at 6 to 7 cm.
- The layer appears as it is explained: a gold dot goes round, its circle is drawn; then the gold radius sweeps like a clock's hand, and what it has swept is blue. It takes a thickness upward, in mint.
- It slides out to the right, still at the size it has. π r² is written on the round, "· thickness" beside the mint edge; then 32π · 1 ≈ 100.5 cm³.
- "The wall leans": closer on the wall's cut face: the straight edge, the leaning wall, the small wedge between, true to scale. The two discs, 100.5 and 86.9.
- "Tip your head": the camera rolls a quarter turn, the pot does not move, its light goes with it. The floor lies left, the rim right. The camera comes down until it looks square at the axis, and the pot's outline *is* the graph: axes, numbers 0 to 12 in cm, y = f(x) grow on it where it stands. The words r and "thickness" turn into f(x) and dx.

### 3 · Caught between two stacks — about 82 s

> "Now fill the pot. First only with discs that fit, twelve of them, one centimetre each. Together: nine hundred and thirty-two cubic centimetres. So it holds more than that.
> Then with the smallest discs that cover the wall. One thousand and seventy-four. It holds less than that.
> Thinner. Twenty-four slices. (…) Forty-eight. Each time the slices get half as thick, and the gap gets half as wide. Why?
> The gap is made of rings, one round each disc. Slide them along the axis. From the floor to the belly, each begins where the last one ended. So together they fill one flat ring, one slice thick. From the belly to the neck, one more. And a thin one at the lip. Three rings: that's all the gap there is, whether you cut the pot into twelve slices or twelve thousand.
> And a slice gets as thin as you like. So the gap closes, and what we owed is paid: one number is left between the two. That number is the volume. It has a sign you know: the integral, from zero to twelve, of pi f of x squared, dx."

- No cut from scene 2: the same lying pot, the same frame (it begins on the picture the last one ended on).
- Small discs come one by one from the floor, each with a soft click, the sum counting with each. Then the large ones: a pale rose ring round each blue disc, which cuts a little into the clay.
- Below, a number line from 900 to 1100 with two marks, and the pale stretch between them. It shrinks with 24, 48, 120. The marks move by themselves with the stacks; their numbers are the sums of the discs on the screen.
- The rings: the discs go dim, twelve pale rings stay. Four go to one place, seven to a second, the last stays alone; they nest, and one sees 4 to 6.12 filled without a hole or an overlap. With 24 slices the same three rings, half as thick.
- "It has a sign": Σ becomes ∫, the slice's own dx stays mint, r stays gold. The discs melt into one smooth blue body.

### 4 · A cone, then the pot — about 78 s

> "Can we trust it? Try it on something whose volume you know. (…) Let the wall go straight. That is a cone: at each x the radius is x over two.
> Pi, times x over two squared, dx. x squared becomes x cubed over three, from zero to twelve: a hundred and forty-four pi. And one third of base times height? A hundred and forty-four pi. (…) So that is where the third in the cone comes from. You integrated x squared.
> Now bend it back. The inside of our pot follows this curve, in centimetres. It looks wild. But the volume asks for the radius *squared*, and the root is gone. What stays is powers of x, one by one. (…) Two thousand eight hundred and eighty, over nine. Three hundred and twenty pi.
> That is a thousand and five cubic centimetres. A cubic centimetre is a millilitre: one litre, and one teaspoon.
> That can be checked. But to be filled, the pot has to stand."

- No cut: the gold curve straightens, the body goes with it, wall and all, from pot to cone, and later back. The lines of the working stand at the right, one under the other, at most three at a time.
- The cone in its cylinder, a thin glass one: "one third".
- 1005.3 cm³ stays in the corner and will still be there when the water comes.
- "the pot has to stand": the camera rolls back. Pot upright, axis upward.

### 5 · Any line — about 113 s

> "On the page the axis is now the y-axis. So the slices are stacked upward, and their thickness is dy. The radius lies sideways, from the axis to the wall. The discs don't know which way you hold them.
> Then why not any other line? Take one curve, the square root of x, in a box four wide and two high. The box has four sides. Turn it about each.
> About the bottom, the x-axis. The radius goes from the axis up to the curve: root x. Squared, that is x. Eight pi.
> About the top, the line y equals two. The radius hangs from the line down to the curve. So it is not root x. It is two, minus root x. The slices still go along x. Square it, integrate: eight thirds pi.
> About the left side, the y-axis. The line stands up, so the slices are stacked upward: dy. At the height y, the curve is y squared away. That's the radius. Thirty-two fifths of pi.
> The last one is yours. About the right side, the line x equals four. What is the radius, and which way do you stack? (… four seconds …)
> From the line to the curve: four, minus y squared. Stacked upward, dy, from zero to two. It comes to two hundred and fifty-six fifteenths pi.
> Four lines, four bodies, one sentence. The radius is measured from the line you turn about, and the slices are stacked along it."

- After "which way you hold them" a cut, the only hard one in the argument: a new example.
- One scene without a cut: the box drawn flat, the curve in gold from corner to corner, exact axes. Each time the side lights up as the axis, the region between it and the curve fills, one gold radius and one mint edge show in it, and *then* the page leans back into space and the region turns round its side into the solid, slices first and then smooth. The solid shrinks into its own corner and stays. The box never moves.
- In the pause: only the box, the lit side, a question mark each for radius and stacking. No voice, no music.
- At the end the four bodies stand round their box, each on its own side, true to one scale; under each its integral. The sentence is written once, gold word and mint word.
- Regions always touch their line along its whole length. The film says once "between the curve and the line", and shows no other.

### 6 · One litre and a spoon — about 58 s

> "Back to the pot. Fired, glazed, and open to our eyes. It should hold a thousand and five.
> Here is one litre. (…) See how it climbs: slowly through the belly, where a slice is wide, and fast in the neck. Each new film of water is one of our discs. (…)
> The litre is gone. And the water stands a millimetre below the rim. (…)
> One teaspoon. (…)
> Full to the brim."

- Dissolve, a lapse of time. The same pot, same window, daylight up again, glazed inside. Opened as before, the water stands in it like one body; its level is worked out from the amount poured. Over it the glass cylinder with its marks, 1000, 750, … 0, running dry as the pot fills. A stream between.
- The counter: poured, in millilitres; at the left the y-scale with the level in centimetres.
- As the litre ends the front of the wall comes round and closes the pot. The camera goes to the rim, close: a millimetre of dry clay all round. The spoon comes in from the right, tips; the ring of dry clay goes. Silence.
- Sounds: the pour, whose note climbs as the air in the pot gets shorter, as it does in a real one; six drops from the spoon.

### 7 · The next curve — about 32 s

> "Another curve would be another pot. (…) You'd know what to do: find the line it turns about, measure the radius from there, and add up the slices along it.
> The hands hold still. The clay goes round. (…) And one curve says how much there is room for."

- Dissolve to the wheel of scene 1, wet clay, turning. The wall changes: a bowl, a bottle, a tall jar, our pot again, with the gold curve on its edge all the time; beside it, unchanged, V = ∫ π r² d(along the line), written with dx.
- Second filmed shot, 8 s, from my pot: the hands come back. Fade to black with the wheel's hum.

## Without a cut, and why

- **Filmed pot → drawn pot → curve → pot → slice → graph** (scenes 1 to 2). This is the claim itself: the thing, the turned curve and the graph are one object. A cut would make it three.
- **Graph → stacks → limit → integral → cone → pot** (scenes 2 to 4). All on one interval [0, 12] in one frame, so that the only thing that changes is what is being talked about.
- **Lying → standing**, twice, by the camera alone. The pot never moves, so it's plain that nothing of it changes.
- **The four sides** round one box, which doesn't move.
- **The litre**, from the first drop to the last: a cut there would be a place to cheat.

Scenes 2, 3 and 4 are separate in the script. Each starts on exactly the picture the one before ended on, so no cut is seen.

## The filmed shots

Both are made for this frame: the pot in the middle, 12.8 cm high in a frame 22 cm high, camera at 64 cm, 13° above, window left. Nothing in them turns but wheel and pot; the camera is on a stand.

### `wheel/hands-leave` · 8 s · scene 1

*First picture:* an image made from my still of the pot on the wheel, with two hands added and nothing else changed. *Last picture:* my scene's own frame after the clip (`last=True`): the pot, turning, no hands.

> A locked-off medium close-up in a dim pottery workshop, natural window light from the left. In the middle a wet, reddish-brown clay pot with a round belly, a slightly narrower neck and a plain thin rim turns steadily on a potter's wheel, anticlockwise seen from above, about one turn a second. Two bare hands of one adult potter, wet with thin clay, sleeves rolled above the wrist, come in from the left and right edges of the frame. The pads of the fingers rest lightly on the two sides of the belly. For the first five seconds the hands stay completely still while the clay slides round under the fingertips. Then both hands together open and draw slowly outward, level, and leave the frame at the left and at the right. The pot is untouched: its shape, size and place do not change at all, it goes on turning at the same speed. Fine horizontal finger rings and streaks of slip on the clay, soft wet highlights on its left side that stay where they are while the surface moves through them. A round grey metal wheel head with a ring of reddish slip. Behind, far out of focus, a pale window at the left and two dark shelves with pots at the right. 50 mm lens, shallow depth of field, quiet, warm, true colours. One continuous shot. The camera does not move. No face, no tools, no water jet, no text.

*Its one movement* is the hands' leaving. If a model bends the pot, the same shot without the leaving holds with less: the hands rest for 6 s, and a dissolve of half a second lets them fade off my pot.

### `wheel/hands-return` · 8 s · scene 7

*First picture:* my scene's frame before the clip (`first=True`): the same pot, turning, alone. *Last:* free; the film fades out over it.

> The same locked-off shot, light, wheel and pot. For two seconds the pot turns alone. Then two bare hands of one adult potter, wet with thin clay, come in slowly and level from the left and right edges of the frame and lay the pads of their fingers on the two sides of the pot's belly. From then on they are completely still, and the clay slides round under them. The pot's shape, size and place do not change. The camera does not move. No face, no tools, no text.

## What I am unsure of

- Whether a model keeps the pot's outline while hands lie on it. My last picture ties it down at the end; in the middle a slight drift would not show, a new shape would.
- Scene 3's rings: the still `still_rings` shows that they read (they are yellow there, which is wrong: yellow is the radius; they will be rose). What I don't know yet is how they read while they move.
- Scene 5 carries most of the teaching and is the scene that could turn into a list. The four bodies must be seen being made by the same movement, faster each time.
- Eight and a half minutes is full. If it runs over that the 120 slices and one of the two worked lines in scene 5 go first, not the pauses.
