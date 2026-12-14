| row | at 3bbc16e96 | fade plays at 3bbc16e96 (differing frames, by offset) | fade plays at efeb50ef9 | frames moved efeb50ef9 -> 3bbc16e96 |
|---|---|---|---|---|
| gen0124 solved | differs at 121 (play 3 frame 31 of 60, presence: release ['t1', 'x1'], SDK ['t1', 'x0', 'x1']) | equal | play 0 frames 1-29 | 1-29 (29) |
| gen0124 windows | differs at 121 (play 3 frame 31 of 60, presence: release ['t1', 'x1'], SDK ['t1', 'x0', 'x1']) | equal | play 0 frames 1-29 | 1-29 (29) |
| gen0159 solved | differs at 0 (play 0 frame 0 of 30, presence: release ['t1', 'x0', 'x1'], SDK ['x0', 'x1']) | play 1 frames 1-29; play 3 frames 1-29 | play 1 frames 1-29; play 3 frames 1-29 | 31-59 (29) |
| gen0159 windows | differs at 0 (play 0 frame 0 of 30, presence: release ['t1', 'x0', 'x1'], SDK ['x0', 'x1']) | play 1 frames 1-29; play 3 frames 1-29 | play 1 frames 1-29; play 3 frames 1-29 | 31-59 (29) |
| gen0273 solved | differs at 30 (play 0 frame 30 of 32, presence: release ['x2', "a2'", 'x1', 'x0'], SDK ['x2', "a2'", 'x0']) | play 0 frames 30-30 | play 0 frames 1-30 | 1-30 (30) |
| gen0273 windows | differs at 30 (play 0 frame 30 of 32, presence: release ['x2', "a2'", 'x1', 'x0'], SDK ['x2', "a2'", 'x0']) | play 0 frames 30-30 | play 0 frames 1-30 | 1-30 (30) |
| gen0296 solved | differs at 61 (play 2 frame 1 of 30, order: release ['t1', 'x1', "a4'", 'x0'], SDK ['t1', 'x1', 'x0', "a4'"]) | play 2 frames 1-29 | play 0 frames 1-29; play 2 frames 1-29 | 1-29 (29) |
| gen0296 windows | differs at 61 (play 2 frame 1 of 30, order: release ['t1', 'x1', "a4'", 'x0'], SDK ['t1', 'x1', 'x0', "a4'"]) | play 2 frames 1-29 | play 0 frames 1-29; play 2 frames 1-29 | 1-29 (29) |
| gen0309 solved | differs at 0 (play 0 frame 0 of 30, presence: release ['x2'], SDK ['x2', 'x1']) | play 1 frames 0-59 | play 1 frames 0-59 | 61-89 (29) |
| gen0309 windows | differs at 0 (play 0 frame 0 of 30, presence: release ['x2'], SDK ['x2', 'x1']) | play 1 frames 0-59 | play 1 frames 0-59 | 61-89 (29) |
| gen0332 solved | differs at 60 (play 2 frame 0 of 30, presence: release ['t1', 't2', 't3', 'x0'], SDK ['t1', 't2', 'x0']) | equal | play 0 frames 1-29; play 1 frames 1-29 | 1-59 (58) |
| gen0332 windows | differs at 60 (play 2 frame 0 of 30, presence: release ['t1', 't2', 't3', 'x0'], SDK ['t1', 't2', 'x0']) | equal | play 0 frames 1-29; play 1 frames 1-29 | 1-59 (58) |
| gen0365 solved | equal to the release | equal | play 1 frames 1-29 | 31-59 (29) |
| gen0365 windows | equal to the release | equal | play 1 frames 1-29 | 31-59 (29) |
| gen0568 solved | differs at 30 (play 1 frame 0 of 60, presence: release ['x3', 'x1', 'x0', "a3'"], SDK ['x3', 'x1', 'x0']) | play 1 frames 0-59 | play 1 frames 0-59 | 61-89 (29) |
| gen0568 windows | differs at 30 (play 1 frame 0 of 60, presence: release ['x3', 'x1', 'x0', "a3'"], SDK ['x3', 'x1', 'x0']) | play 1 frames 0-59 | play 1 frames 0-59 | 61-89 (29) |
| own0005 solved | differs at 30 (play 1 frame 0 of 30, presence: release ['x2'], SDK ['x2', 'x1']) | play 2 frames 0-29; play 4 frames 0-29 | play 2 frames 0-29; play 4 frames 0-29 | 121-149 (29) |
| own0005 windows | differs at 30 (play 1 frame 0 of 30, presence: release ['x2'], SDK ['x2', 'x1']) | play 2 frames 0-29; play 4 frames 0-29 | play 2 frames 0-29; play 4 frames 0-29 | 121-149 (29) |
| own0021 solved | equal to the release | equal | play 1 frames 1-29 | 31-59 (29) |
| own0021 windows | equal to the release | equal | play 1 frames 1-29 | 31-59 (29) |
| own0134 solved | differs at 30 (play 1 frame 0 of 30, presence: release ['t1', 't3', 'x0'], SDK ['t1', 'x0']) | play 3 frames 1-29 | play 0 frames 1-29; play 3 frames 1-29 | 1-29 (29) |
| own0134 windows | differs at 30 (play 1 frame 0 of 30, presence: release ['t1', 't3', 'x0'], SDK ['t1', 'x0']) | play 3 frames 1-29 | play 0 frames 1-29; play 3 frames 1-29 | 1-29 (29) |
| own0155 solved | differs at 1 (play 0 frame 1 of 30, order: release ["a1'.0", "a1'.1", "a1'.2", 'x0', 'x2', 'x1'], SDK ['x0', "a1'.0", "a1'.1", "a1'.2", 'x2', 'x1']) | play 0 frames 1-29 | play 0 frames 1-29 | 1-29 (29) |
| own0155 windows | differs at 1 (play 0 frame 1 of 30, order: release ["a1'.0", "a1'.1", "a1'.2", 'x0', 'x2', 'x1'], SDK ['x0', "a1'.0", "a1'.1", "a1'.2", 'x2', 'x1']) | play 0 frames 1-29 | play 0 frames 1-29 | 1-29 (29) |
| own0168 solved | equal to the release | equal | play 1 frames 1-29 | 31-59 (29) |
| own0168 windows | equal to the release | equal | play 1 frames 1-29 | 31-59 (29) |
| own0220 solved | differs at 0 (play 0 frame 0 of 30, presence: release ['x0', 'x1', 't1'], SDK ['x0', 'x1']) | play 2 frames 30-59 | play 2 frames 1-59 | 61-119 (59) |
| own0220 windows | differs at 0 (play 0 frame 0 of 30, presence: release ['x0', 'x1', 't1'], SDK ['x0', 'x1']) | play 2 frames 30-59 | play 2 frames 1-59 | 61-119 (59) |
| own0343 solved | equal to the release | equal | play 0 frames 1-29 | 1-29 (29) |
| own0343 windows | equal to the release | equal | play 0 frames 1-29 | 1-29 (29) |
| own0357 solved | equal to the release | equal | play 3 frames 1-29 | 91-119 (29) |
| own0357 windows | equal to the release | equal | play 3 frames 1-29 | 91-119 (29) |
| own0416 solved | differs at 90 (play 3 frame 0 of 30, presence: release ['x2', 't1', 't2'], SDK ['x2', 't1']) | equal | play 1 frames 1-29 | 31-59 (29) |
| own0416 windows | differs at 90 (play 3 frame 0 of 30, presence: release ['x2', 't1', 't2'], SDK ['x2', 't1']) | equal | play 1 frames 1-29 | 31-59 (29) |
| own0635 solved | equal to the release | equal | play 3 frames 1-29 | 121-149 (29) |
| own0635 windows | equal to the release | equal | play 3 frames 1-29 | 121-149 (29) |
| own0668 solved | equal to the release | equal | play 0 frames 1-29 | 1-29 (29) |
| own0668 windows | equal to the release | equal | play 0 frames 1-29 | 1-29 (29) |
| own0736 solved | differs at 61 (play 2 frame 1 of 30, order: release ["a4'", 'x3', 'x0', 'x1'], SDK ['x3', 'x0', "a4'", 'x1']) | play 2 frames 1-29 | play 2 frames 1-29 | 61-89 (29) |
| own0736 windows | differs at 61 (play 2 frame 1 of 30, order: release ["a4'", 'x3', 'x0', 'x1'], SDK ['x3', 'x0', "a4'", 'x1']) | play 2 frames 1-29 | play 2 frames 1-29 | 61-89 (29) |
| own0794 solved | equal to the release | equal | equal | 61-89 (29) |
| own0794 windows | equal to the release | equal | equal | 61-89 (29) |
