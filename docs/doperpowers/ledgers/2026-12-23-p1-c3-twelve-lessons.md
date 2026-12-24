# C3: the twelve narrated lessons

> **On hold since 2026-12-24.** The owner on tests of whether agents can write with the SDK from its guide: "don't worry about it yet. We'll add agent skill for it later." No lesson is begun and no speech is bought until that skill exists; the commissions stay sealed as registered below.

Registered 2026-12-23, before any script of them was written. This is the completion bar the owner approved on 2026-12-22 (C3 plan, "Completion bar for this wider goal"): twelve unseen narrated lessons across the ordinary areas of mathematics, each with a substantial revision, from the public guide alone, with no engine or SDK change and no manual repair of dependent animation, and films the owner judges good enough to publish.

**Where the commissions come from.** An author who opened no repository, tool documentation or earlier lesson chose the topics inside the areas, wrote each commission as a teacher would, and at the same time wrote the change to be asked for afterwards. Topics used in earlier trials, examples and comparisons were excluded by name. Flat pictures only: 3D lessons wait for the 3D work.

**Rules**
- They begin on `main` after the landing that carries C3's present row, at one commit for all twelve.
- One new author a lesson, who has the commission, the public guide, the docstrings and the renderer, and nothing else. The first complete draft is kept before any checker has run on it (C8 studies what its checker would have found).
- A lesson is rehearsed on silent stand-in speech until its author calls it finished. Speech is bought then, and the script is frozen by hash.
- Only then does the author read the change. It is sealed below by its SHA-256 and is published with the results.
- The change's lines are counted as asked for or repair, as in the [third round](2026-12-23-p1-c3-third-round.md). Repair is a line changed only because something that depended on the change did not follow it. The bar is none.
- A lesson that needs an engine or SDK change fails. What it needed is fixed, the lesson becomes regression evidence, and a new unseen one takes its place.
- One reader checks each film against its commission's facts, above all the ones under "Do not claim wrongly". The owner judges whether it could be published.

| No. | Area | Change, SHA-256 |
|---|---|---|
| 01 | geometry and proof | `d2f7c0a184df919d7c4baf99f6b612d60f92fbac73ab832d4afeb05ee72a530d` |
| 02 | geometry and proof | `83539638f8b1f525c2f13e5e4002ffd7b055697c11b2ed85d2fde85908cb4e66` |
| 03 | calculus | `4f9f15cb75bfa14ca25efd69ca89fef4b95a2270f6457cff06a6f08df6e56834` |
| 04 | calculus | `d2f5675d7f521354832b15bf48bb4116a2de158734236266045aebb5d2e1a51e` |
| 05 | linear algebra | `e5458e1c079d87596e3e33d190b01cf0412fcc3eb432858379fbf300c6cab64c` |
| 06 | linear algebra | `b78c008701083c5a5647766c26ac55fd89ff2574036e1a6a37db135827201663` |
| 07 | differential equations | `da58327ce42103c49cbeb69f4727e4460e959aa521e682c3559dd4927e09e8c2` |
| 08 | complex functions | `3acaead1da402e596285d08ebef17939e3cdf1e99acf5d824a14740415b0cf36` |
| 09 | probability | `80bd7a6e78666003fbecebf62f21e201b03f6a50a1eafc24bae3cf813ab0856c` |
| 10 | statistics | `8e5cd202213fe65082e5fab3406d1f2f934dc340526b0e8262bc870d2305ad24` |
| 11 | discrete mathematics | `b47cea6b832c8ee3b33c25552667632fefcae68c708bee5bf3ec07912902fd78` |
| 12 | multivariable calculus | `ec57c3e9354e3203afc3c3c180c35d3948376659680bbb79643bf03f27c4016f` |

## The commissions

### 01. The angle that will not change

**Question.** Two points A and B are fixed on a circle. From a third point P on the circle you look at both. As P travels round, the lengths PA and PB keep changing. Why does the angle between them stay the same?

**Audience.** Pupils of 13 to 15. They know that a triangle's angles add to 180° and that an isosceles triangle has two equal angles. They have seen no circle theorem.

**What they must understand at the end.** The angle at P is half the angle AOB at the centre O, and why: OA, OB and OP are equal radii, so the line PO cuts the figure into two isosceles triangles, and the exterior angle of each at O is twice its angle at P.

**Where movement is the point.** P travelling along the long arc while the triangle changes shape and the angle does not. Then the two halves of the argument adding up at one stopped position.

**The example.** The angle AOB is 100°, so the angle at P is 50°. Stop where angle OPA = 20° and angle OPB = 30°: the exterior angles are 40° and 60°, together 100°. With P opposite the middle of the short arc, both parts are 25°.

**Do not claim wrongly.** The result here is for P on the long arc only; say so, and do not say "anywhere on the circle". When P is near A or B, the centre lies outside the angle and the two parts are subtracted, not added (80° − 30° = 50°). One sentence on this is enough, but never show a sum where a difference is true. At A or B itself there is no angle.

**Length.** 90 to 150 seconds of speech.

### 02. The square that cannot be drawn

**Question.** Can a square with whole-number side have exactly twice the area of another square with whole-number side? In other words, is √2 a fraction?

**Audience.** Curious people from 14 up who can expand a bracket. They may have heard that √2 is irrational, never why.

**What they must understand at the end.** The proof by descent. Suppose a² = 2b² with a and b whole, and take the smallest such pair. Place two squares of side b in opposite corners of the square of side a. They overlap in a square of side 2b − a and leave bare two squares of side a − b. The areas balance only if the overlap equals the bare part: (2b − a)² = 2(a − b)². That is the same relation in smaller whole numbers, so the smallest pair was not the smallest. No pair exists.

**Where movement is the point.** The two squares sliding into the corners, so that overlap and bare corners appear together. Then the small figure taking the place of the large one.

**The example.** a = 17, b = 12: 289 against 288, a miss by one. The overlap has side 7 and area 49; the bare corners have side 5 and area 2 × 25 = 50. The miss is again one.

**Do not claim wrongly.** 17 and 12 are not a solution; no true whole-number figure can be drawn, and the film must say that its figure is a near miss. The new sides must be seen to be whole, positive and smaller, which holds because b < a < 2b. "It keeps getting smaller" is a proof only because positive whole numbers cannot decrease for ever.

**Length.** 90 to 150 seconds of speech.

### 03. The slowest way to infinity

**Question.** Add 1 + 1/2 + 1/3 + 1/4 + … The terms shrink towards nothing. Does the total ever stop growing?

**Audience.** Students at the start of calculus. They can add fractions; they have met sequences, not series. Most will guess that the total settles down.

**What they must understand at the end.** The total passes every number you care to name, and why. Group the terms: 1/3 + 1/4 is more than 2 × 1/4; the next four are at least 4 × 1/8; the next eight at least 8 × 1/16. Every group gives at least another half, and there is always another group. After 2ᵏ terms the total is at least 1 + k/2.

**Where movement is the point.** The running total over a very long time: quick at first, then so slow that it seems to have stopped. And the terms gathering into groups, each group twice as numerous as the one before and each worth at least a half.

**The example.** Totals: 2.083 after 4 terms, 2.718 after 8, 3.381 after 16, 5.187 after 100, 7.485 after 1,000. It first exceeds 10 at term 12,367. After a million terms it is only 14.39. The grouping argument guarantees 10 by term 2¹⁸ = 262,144; the real total gets there far sooner.

**Do not claim wrongly.** No partial total is infinite: each is finite, and no finite number bounds them all. Do not say that a sum with shrinking terms must settle, nor that it must grow without limit. The 2.718 after 8 terms is not e. Each group is worth at least a half; only the first, 1/2 itself, equals it.

**Length.** 90 to 150 seconds of speech.

### 04. Integration by parts is one rectangle

**Question.** How do you find the integral of x eˣ from 0 to 1, and why does the recipe called integration by parts work?

**Audience.** First-year calculus students. They integrate powers and eˣ, and know an integral as an area. They have memorised ∫u dv = uv − ∫v du.

**What they must understand at the end.** The rule compares two areas. Put u = x and v = eˣ. As x runs from 0 to 1, the point (u, v) runs along a curve from (0, 1) to (1, e). The area under the curve is ∫v du, the area between the curve and the v-axis is ∫u dv, and together they fill a rectangle of area e.

**Where movement is the point.** The point (u, v) tracing the curve while the two areas grow. Then each piece of the written formula being matched to its piece of the rectangle.

**The example.** This film carries the algebra in full, line by line: u = x, dv = eˣ dx, du = dx, v = eˣ. So ∫₀¹ x eˣ dx = [x eˣ]₀¹ − ∫₀¹ eˣ dx = e − (e − 1) = 1. The antiderivative is x eˣ − eˣ + C; check it by differentiating. Then show the poor choice, u = eˣ and dv = x dx, which leaves ∫(x²/2) eˣ dx, harder than what we started with.

**Do not claim wrongly.** The rectangle has area e, not e − 1. The poor choice is true but useless; do not call it an error. The picture is drawn for u and v both increasing from u = 0; do not say that every case looks like this.

**Length.** 90 to 150 seconds of speech.

### 05. What the determinant measures

**Question.** Why does the number ad − bc, computed from the four entries of a matrix, deserve a name?

**Audience.** Students in the first weeks of linear algebra. They can multiply a 2 × 2 matrix by a vector and know that its columns are where (1, 0) and (0, 1) go. They have computed determinants, not knowing what for.

**What they must understand at the end.** A matrix carries the unit square to a parallelogram whose area is the determinant, and it multiplies the area of every other region by that same number, because any region can be filled ever more closely with small squares.

**Where movement is the point.** The whole plane, with its square grid, being carried from its old position to its new one, straight lines staying straight and evenly spaced. And one region of another shape carried along with it.

**The example.** The matrix with rows (3, 2) and (1, 2), so its columns are (3, 1) and (2, 2). Its determinant is 3 × 2 − 2 × 1 = 4. Find the area without the formula: the parallelogram fits in a rectangle 5 by 3, area 15; remove two triangles of total area 3, two of total area 4, and two rectangles 2 by 1: 15 − 3 − 4 − 4 = 4. Then the triangle with corners (0, 0), (2, 0), (0, 2): its area goes from 2 to 8.

**Do not claim wrongly.** Areas are multiplied by 4; lengths and angles are not, and differ by direction. Do not say that ad − bc is always an area: in this example it is positive, and the film should claim no more.

**Length.** 90 to 150 seconds of speech.

### 06. A formula for the Fibonacci numbers

**Question.** Each Fibonacci number is the sum of the two before it. Can you get the tenth, or the hundredth, without computing all the others? And what is √5 doing in the answer?

**Audience.** Students who have just learnt eigenvalues and eigenvectors and wonder what they are for.

**What they must understand at the end.** The step (current, previous) → (sum, current) is a matrix. Along its two eigenvectors a step is mere multiplication by a number, so the plan is: split the start along them, multiply, add up again.

**Where movement is the point.** The vector (Fₙ₊₁, Fₙ) stepping onward, falling alternately on either side of one fixed line and closing in on its direction.

**The example.** This film is mostly algebra; show it all. M has rows (1, 1) and (1, 0). Eigenvalues solve λ² = λ + 1: φ = (1 + √5)/2 ≈ 1.618 and ψ = (1 − √5)/2 ≈ −0.618, with eigenvectors (φ, 1) and (ψ, 1). The start (F₁, F₀) = (1, 0) is [(φ, 1) − (ψ, 1)]/√5. After n steps the second entry gives Fₙ = (φⁿ − ψⁿ)/√5. Check n = 10: φ¹⁰ ≈ 122.9919, ψ¹⁰ ≈ 0.0081, difference 122.9837, divided by √5: 55. The sequence is 0, 1, 1, 2, 3, 5, 8, 13, 21, 34, 55.

**Do not claim wrongly.** M multiplies by φ only along the direction (φ, 1); on the Fibonacci vectors themselves this is only nearly true. φⁿ/√5 alone is not Fₙ, though rounding it to the nearest whole number gives Fₙ. ψ is negative; its powers alternate in sign.

**Length.** 90 to 150 seconds of speech.

### 07. How much brake does a door need?

**Question.** A door closer is a spring with a brake. With too little brake the door swings past the frame; with too much it creeps. Which strength closes it fastest without swinging past?

**Audience.** Students in a first course on differential equations, or engineers who remember one. They know that e^(rt) is a natural guess for a solution.

**What they must understand at the end.** Trying e^(rt) in x″ + c x′ + 4x = 0 gives r² + c r + 4 = 0. Its roots decide the behaviour: complex roots oscillate, real roots creep, and the borderline, a double root at c = 4, is the fastest that never crosses zero.

**Where movement is the point.** Three motions released together from x = 1 at rest and compared over the same time, until they are practically still.

**The example.** All start with x(0) = 1, x′(0) = 0.
c = 2: roots −1 ± i√3; x = e^(−t)(cos √3t + sin √3t/√3); first crosses zero at t ≈ 1.21, swings to −0.163 at t ≈ 1.81.
c = 4: root −2 twice; x = (1 + 2t)e^(−2t); 0.092 at t = 2.
c = 5: roots −1 and −4; x = (4e^(−t) − e^(−4t))/3; 0.180 at t = 2.
At t = 3 they are at −0.002, 0.017 and 0.066.

**Do not claim wrongly.** c = 4 is the fastest among motions that do not cross zero, not "the fastest" without qualification. More brake does not mean quicker stopping. The first motion crosses zero for ever, with shrinking swings; it does not stop after a few. The model is linear; a real door is only roughly this.

**Length.** 90 to 150 seconds of speech.

### 08. Why every polynomial has a root

**Question.** x² + 1 = 0 has no real solution. Why can no polynomial equation escape like this once complex numbers are allowed?

**Audience.** People who know complex numbers as points of the plane and can multiply them (lengths multiply, angles add), but have never seen why this theorem holds.

**What they must understand at the end.** Let z go once round a circle of radius r about 0 and watch the value p(z), which draws a closed loop. For tiny r the loop stays near p(0) and does not go round 0. For large r the highest power dominates and the loop goes round 0 as many times as the degree. The loop changes continuously with r, so the count can change only when the loop passes through 0, and there p(z) = 0.

**Where movement is the point.** The radius growing, the loop deforming with it, and the instant at which it sweeps across 0 and the count changes.

**The example.** p(z) = z² + z − 2, with p(0) = −2. For r = 0.5 the loop goes round 0 no times; for r = 1.5 once; for r = 3 twice. It passes through 0 at r = 1, where z = 1, and at r = 2, where z = −2. At r = 3 the square has size 9, the other terms together at most 5.

**Do not claim wrongly.** The count is a whole number and jumps; it never passes through one half. When the loop goes through 0 it has no count. If p(0) = 0 there is nothing to prove. Constants are excluded. The argument shows that a root exists, not how to compute it.

**Length.** 90 to 150 seconds of speech.

### 09. Random is not even

**Question.** A pavement has 400 tiles. Exactly 400 raindrops fall on it, each landing on any tile with equal chance. That is one drop per tile on average. How many tiles stay dry?

**Audience.** The general public. They know that chances of independent events multiply; nothing more. Most will expect only a few dry tiles, and will suspect a pattern when they see clusters.

**What they must understand at the end.** Chance does not spread things evenly. A given drop misses a given tile with chance 399/400, so all 400 miss it with chance (399/400)⁴⁰⁰ ≈ 0.367. More than a third of the tiles stay dry, and others must therefore collect several drops. Clusters need no cause.

**Where movement is the point.** The drops falling one after another, every one of them, with gaps and clusters forming while nothing guides them. Then the tiles sorted by how many drops they caught.

**The example.** Average numbers of tiles: 147 with no drop, 147 with one, 74 with two, 24 with three, 8 with four or more; together 400. Exactly one drop on every tile is possible, but its chance is about 1 in 10¹⁷².

**Do not claim wrongly.** These are averages over many showers. One shower typically leaves between about 135 and 159 tiles dry; if the film shows a particular shower, the numbers it states for that shower must be those of the drops shown. The dry tiles are not "due" for the next drop. 0.367 is close to 1/e ≈ 0.368, not equal to it. A cluster does not prove that there is no cause, only that none is needed.

**Length.** 90 to 150 seconds of speech.

### 10. The best line through points that are not on a line

**Question.** Five points nearly follow a straight line. Many lines look good. What does "the best one" mean, and which is it?

**Audience.** Secondary pupils and anyone who has pressed "add trend line". They know y = mx + b and averages.

**What they must understand at the end.** Measure each point's vertical distance to the line, square it, add. The best line is the one with the smallest total. It always passes through the point of averages, so finding it is only a matter of turning a line about that point.

**Where movement is the point.** The squares, real squares standing on the vertical gaps, growing and shrinking while the line turns about the point of averages, and their total falling to a lowest value and rising again.

**The example.** Five pupils: hours of practice and points scored: (1, 2), (2, 3), (3, 5), (4, 4), (5, 6). Averages: (3, 4). A level line, y = 4, gives a total of 10. The tempting line y = x + 1 goes exactly through three of the five points and gives 2. The best is y = 0.9x + 1.3: gaps −0.2, −0.1, 1, −0.9, 0.2, squares 0.04, 0.01, 1, 0.81, 0.04, total 1.9. For slope m through (3, 4) the total is 10m² − 18m + 10.

**Do not claim wrongly.** The best line need not pass through any data point; this one passes through none. Distances are vertical, not perpendicular to the line. "Best" means by this measure; others exist. The line does not prove that practice causes points.

**Length.** 90 to 150 seconds of speech.

### 11. The last one in the circle

**Question.** Thirteen players stand in a circle, numbered 1 to 13. Counting starts at 1: player 1 stays, 2 leaves, 3 stays, 4 leaves, and so on round and round until one is left. Where should you stand?

**Audience.** Anyone from 12 up who likes puzzles; no algebra beyond powers of two.

**What they must understand at the end.** If the number of players is a power of two, the player at whom the count starts wins: each full round removes exactly every second one and comes back to the same player, with half as many left. Any other number is brought to that case by letting the surplus leave first.

**Where movement is the point.** The count going round, players leaving, the circle thinning out. And the moment when exactly eight are left and the problem becomes the easy one.

**The example.** 13 = 8 + 5. After five have left (2, 4, 6, 8, 10) eight remain and the count stands at player 11, so 11 wins. Full order of leaving: 2, 4, 6, 8, 10, 12, 1, 5, 9, 13, 7, 3. Winners for 1 to 16 players: 1, 1, 3, 1, 3, 5, 7, 1, 3, 5, 7, 9, 11, 13, 15, 1. In general, with n = 2ᵏ + s and s smaller than 2ᵏ, the winner is 2s + 1.

**Do not claim wrongly.** The first player wins only for powers of two, not for every even number: with 6 players the winner is 5. The power of two is the largest one not above n. The rule is for every second player leaving; for every third there is no such simple formula.

**Length.** 90 to 150 seconds of speech.

### 12. The highest point of a walk

**Question.** You may walk only along the closed curve x² + 4y² = 8. At each point the value f = xy is written on the ground. Where on the walk is it largest?

**Audience.** Students of multivariable calculus who can take partial derivatives and have met level curves and the gradient. They have met the Lagrange condition as an equation to solve.

**What they must understand at the end.** Where the walk crosses a level curve of f, you can still climb, forwards or backwards. At the largest value they do not cross but touch. Gradients stand at right angles to level curves, so there the gradients of f and of g = x² + 4y² lie along one line: ∇f = λ∇g.

**Where movement is the point.** One point going round the curve, the level curve through it changing, the two gradients turning, and the moment when they line up.

**The example.** ∇f = (y, x), ∇g = (2x, 8y). At (2, 1): ∇f = (1, 2), ∇g = (4, 8), so λ = 1/4 and f = 2. The level curve xy = 1 crosses the walk at four points; xy = 3 never meets it. Solving: y = 2λx and x = 8λy give x² = 4y², so x² = 4 and y² = 1. The largest value 2 occurs at (2, 1) and (−2, −1), the smallest, −2, at (2, −1) and (−2, 1).

**Do not claim wrongly.** The gradients are parallel, not equal. The condition finds candidates: it holds at the smallest values too, with λ = −1/4. ∇f is not zero at the maximum. Keep it flat: no surface.

**Length.** 90 to 150 seconds of speech.
