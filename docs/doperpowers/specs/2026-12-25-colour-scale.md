# One scale from value to colour

Format page for the ledger's row of the same name. Written 2026-12-25 by the schema's owner, on `C3-Manim-Advisor`'s words and fields. Status: **settled; `C3` builds the record, the leaf, the words, the key and `ColorBy`'s use of it for the fifty-second; `C12-lines-3d` reads it.**

## What it is for

A colour that means a number has to mean the same number wherever it is seen: on the ground, on the dot that crosses it, on ten thousand birds, on the bar beside them. Today whatever is coloured by a value holds a palette and a range of its own, and nothing keeps them alike. A scale is a thing of the scene that all of them name. Change its range over two seconds, and everything that wears it goes along.

## The record

```
// PropertyId ScaleRange  // 2: of a ColorScale, the numbers of its first and its last colour. Base (0, 1)
enum ScaleSpacing : ubyte { Even = 0, Ratio = 1 }

/// A definition, as a gradient is. The colour of a value v is its StopList's at the place
///   t = (v - low) / (high - low),   with Ratio log(v / low) / log(high / low),
/// held between 0 and 1; 1/2 where the range has no width. The number at a place where two stops lie has the colour on the side
/// of the greater ones. Where t is no number, or v larger than 1e30, it is the scale's own FillColor with its own Opacity. ScaleRange alone may move: the stops and the scale's own colour are constants, and refused otherwise.
table ColorScale {
  stops:uint = 4294967295 (id: 0);              // a StopList, its own or another's
  interpolation:Interpolation = OkLab (id: 1);
  spacing:ScaleSpacing (id: 2);
}

// ExprOp ScaleColor     // `index`: an entry of Composition.column_reads whose table is a ColorScale; its component is 0 to 2 for
                         // the colour, sRGB-encoded, and 3 for the opacity. `a`: the value; `b` and `c`: the scale's low and high,
                         // mostly Reads of its ScaleRange, so that what a formula waits for stands in it, as with a Field's moment
// ColorBy, Lines:  scale:uint = 4294967295   // a ColorScale, in place of a palette, an interpolation and a range of their own
```

- **Who mixes between places takes the number and the scale; who has one value a thing takes the leaf.** A surface between its corners, a line between its rows and a field between its places mix the *numbers*, and the colour comes after, or the way from cold to hot would lead through colours that aren't on the scale. (Of `Lines` with a scale the column `color` is therefore a Number one wide.) A dot, a label, a bar, a copy's `BaseColor` ask the leaf. A flat picture of a field, a gas and an author's shader (a field of its `Params`) take a scale by the same rule when somebody needs it.
- **A mixed colour is held to what a screen can show** (0 to 1 in linear sRGB), on a surface as in the leaf, so a surface and its label have one colour for one number. A way through OKLab can leave that range a little. A `ColorBy` with a palette of its own isn't held.
- **Classes and names need nothing of their own.** A colour that holds up to the next is two stops at one place, a hard edge, which every reader draws with a clean border already. The script gives whole numbers to names and puts each in the middle of its band.
- **At an edge the numbers are told apart, not their places.** Each reader works a place out in its own way, and the last bit of it is its own. So the number at each edge, `low + t (high - low)` or `low (high / low)^t`, is worked out in 64 bits, brought to 32, and compared there with the value: a value of 5 has the colour that was put at 5 on the ground, on the dot and on ten thousand birds. A kernel is handed the edges of the moment, and a surface has them in its list; within a pixel, what of it lies beyond an edge is counted from the pixel's middle, in the values' own measure.
- **What has no value.** Data with holes are refused at the build where the author gave no colour for them; a formula that gives no number there shows nothing (the script writes `Opacity` 0). On a surface that colour lies over its `BaseColor` by its opacity, so there is never a hole. By ratio, 0 lies below everything and takes the first colour, and what is below 0 has no value: both fall out of the formula.
- **The range is stated,** or worked out by the script from the data in its hand. One that the build finds is `ColorBy`'s own affair (`automatic`) and no scale's: it hangs on everything that wears it.
- **The same colour** means the same before light and look, to within half a step of a 10-bit picture. The same bits on the processor and on the card aren't asked for.
- **In a frame's key** stands, with each thing that wears a scale, what the scale is at that moment by value.

*Left for later, behind the same record:* colours that move, one palette turning into another; a spacing that is even about 0 and by ratio beyond, as one more `ScaleSpacing`; a colour for two values at once.
