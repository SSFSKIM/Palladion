# Glyph-to-glyph morphs over the whole owner set (a shape match)

Population: 4232 distinct scenes [5674 entries], every class defining construct. Counts are scenes, distinct [files]. Animations: ReplacementTransform, TransformMatchingTex, Transform, TransformMatchingShapes, TransformFromCopy.

| verdict (P1's mirror where it covers the scene) | whole | indexed | either |
|---|---|---|---|
| builds | 0 [0] | 0 [0] | 0 [0] |
| refused | 85 [108] | 17 [19] | 94 [119] |
| release-error | 1 [1] | 0 [0] | 1 [1] |
| not in P1's census | 983 [1247] | 208 [268] | 1108 [1411] |
| all | 1066 [1356] | 224 [287] | 1199 [1531] |

Without TransformFromCopy: 1086 [1383]; by animation (scenes): ReplacementTransform 657 [819], Transform 144 [184], TransformFromCopy 211 [270], TransformMatchingShapes 124 [162], TransformMatchingTex 269 [345]

A distinct scene is counted once, in every row any of its copies reaches (a scene with whole and indexed morphs is in both columns).
