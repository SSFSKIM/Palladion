# What a film claims, and on what grounds

Format page for the ledger's row "What a number stands for" (root `H5`). Settled 2026-12-25 by the schema's owner, from `science-animation`'s list of 70 things that a viewer of its four shots could take as true. Status: **settled; built** on `c8/claims` for the 51st with its first reader, the list in `<stem>.storyboard.md`, and the SDK's words agreed with `C3-Manim-Advisor`.

## What it is for

Whoever makes a science film knows, while making it, which things are measured, which computed and which only staged. A week later nobody does, and no frame shows it. The record keeps it, for three readers: a credit on screen, the list in the review page that says what the film presents as true and why, and the author who revises it.

Filling it in on paper showed what `H5`'s own list lacks:

- **"Changed by" was the field used most.** About twenty of the 70 are measured or computed and then altered by a known amount: time slowed 83 million times, a colour difference drawn 1.4 times as strong, an aurora 2.5 times too high. Without it an honest film files a measured thing as staged, or keeps silent.
- **How something is known has more than two answers.** A protein's two shapes are measured, and the way between them is not.

## The record

```
/// How the thing itself is known, before anything in `changed`.
enum Grounds : ubyte { NotSaid = 0, Measured = 1, Computed = 2,
  Between = 3,         // staged between two measured ends
  Staged = 4, NotEstablished = 5,
  LeftOut = 6 }        // what is really there and this film doesn't show
table ClaimSource { name:string (id: 0); version:string (id: 1); address:string (id: 2); licence:string (id: 3); }
table ClaimSubject { node:uint (id: 0); column:uint = 4294967295 (id: 1);   // a column of a Table or a SampledField
  name:string (id: 2); }  // what the script calls it: `lines` (Circle, field.py:18)

/// Something a viewer will take as true, and on what grounds. For people and agents: nothing drawn depends on it.
table Claim {
  says:string (id: 0);            // the sentence a viewer would believe; empty where only a source or a unit is stated
  grounds:Grounds (id: 1);
  sources:[ClaimSource] (id: 2);
  model:string (id: 3);           // what computed it
  holds:string (id: 4);           // the range in which that model is good
  leaves:string (id: 5);          // where this film goes outside that range; empty: nowhere
  value:string (id: 6);
  unit:string (id: 7);
  checked:string (id: 8);         // the check that was made, and its figure
  changed:[string] (id: 9);       // each thing the film alters on purpose, and by how much
  about:[ClaimSubject] (id: 10);  // what shows it; none for something left out
  provenance:Provenance (id: 11);
}
// Composition.claims:[Claim], non_semantic
```

- **It lies beside the scene and points into it,** so no node and no column gets a field for it, and it enters no key. When a claim is on screen follows from its nodes.
- **One thing may stand on two grounds:** the solar wind's path is computed and its look staged; an aurora's place is computed, its height and brightness are not. That is two claims about one subject, so the review page groups its list by subject, or a reader sees a contradiction.
- **What the film says without a claim** is a second list below the first, and never a finding: sentences of the narration with a figure in them, texts and axes with a figure that no claim is about, pictures and rows without a source. The danger is in what the author didn't think to claim. It appears only in a film that claims something.
- **States shown as a movement.** Pictures that are each computed for their own instant, run together as if one thing moved, are `Computed` with a line in `changed` ("shown as a movement; the model has no time"), and not `Between`, whose ends are measured. The guide gives it as an example, since viewers misread exactly this.
- **Texts and no numbers,** since people and agents read them and nothing computes with them.
- **Nothing is refused.** A measured or computed claim without a source or a model stands in the review page's list as open. Whether a claim is *true* is judged by whoever reviews the film.

## What a script says

The words are on the SDK's side (`c8/claims`); what the study asked for:

- `source=` and `unit=` on `P.Rows`, `P.Field`, a sampled table and a picture, where the numbers come in and the author has them at hand. That alone makes a claim without a sentence, and is worth having first.
- One call for a sentence, with its grounds, what shows it, and what is changed.
- What the film prints as its credits, from these.
