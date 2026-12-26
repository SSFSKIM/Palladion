# C2's SVG import on 30 unseen illustrations

> **Cites:** `docs/doperpowers/plans/2026-12-05-p1-c2-2d-illustration.md`, "Judged on new files".

**Question.** Does an illustration that nobody who built the importer has seen come out of Palladion's video path as the picture a browser shows of the same file?

**Answer, first round.** 23 of 30 are the picture the browser shows. Two are not because of a thing the importer refuses (u06, u17), and five because their text is in another typeface (u07, u10, u13, u21, u27).

**Answer, second round.** 29 of 30. The seven that failed pass, and so do six of the seven new files in their places. The seventh, s11, is not the same picture: its glow, `mix-blend-mode: plus-lighter`, is missing over the white page.

**Answer, third round.** 30 of 30 on one build, with s12 in s11's place. s11, now mended, is the same picture too, and so are the seven that failed first: 38 files in all. The Mac shows the same.

**Builds judged.** First round: `origin/c2/freeze`, 70fcff0cc3. Second round: `origin/c2/joined`, 4a9dde6e49. Third round: the same branch, 794d8d7e72. All on Vulkan (an NVIDIA L4), the third on Metal too (an M2 Pro). The browser's pictures are Chrome's, on `mini`.

## The files

Fixed, with their digests, before the first of them went through the importer (this section's first commit). The files stay out of the repository, in `~/.local/share/palladion-unseen-svg/svg/` on `mini`.

- **By lot.** Nineteen sources and searches: random numbers of openclipart.org; the lists of Reactome's diagrams, SwissBioPics, bioicons, unDraw, Open Doodles, Inkscape's examples, GNOME's backgrounds, KDE's games and the samples of svgweb; GitHub's code search by what Figma, Affinity Designer, Sketch, CorelDRAW, Visio, Krita, Boxy SVG, Vectornator and LibreOffice write into their files, one file a repository. Each list was shuffled by a seed (20261225 and the source's name), and its first 3 to 110 fetched, 598 files in all.
- **Who was passed over.** Looking at the browser's pictures alone: icons, logos, buttons, screens of text, blank pages, tests of one feature, and files known from Wikimedia Commons or Fluent Emoji. What remained was taken in the order of the lot. openclipart's were first divided by number of shapes, since half are one shape, and Affinity's third is the first with images in it.
- **Not used.** freesvg.org was in the lot too: its `robots.txt` closes the downloads to robots, which was seen after 28 had been fetched, so they were deleted. d-maps.com and W3C's sample directory answered with a check against robots and were left alone.
- **A spare (s…)** takes a place that a changed importer frees, the next of the same source first. Only the browser's picture of it has been looked at.

| file | what it shows | drawing program | shapes | from | SHA-256 |
|---|---|---|---|---|---|
| u01-crown | a crown with gradients, glow and lit edges | Inkscape | 55 | [openclipart.org](https://openclipart.org/download/336303) | `8aa944c8de4d2824` |
| u02-television | a wooden television, gradients, clips, masks | Inkscape | 50 | [openclipart.org](https://openclipart.org/download/210514) | `24c34a38c21f7b0b` |
| u03-flowers | a spiral of flowers, 1,231 gradients | Illustrator | 1,230 | [openclipart.org](https://openclipart.org/download/244800) | `015d5d0ff171b6f7` |
| u04-roses | a floral pattern, 5,848 flat shapes | says none | 5,848 | [openclipart.org](https://openclipart.org/download/242093) | `d5d6a00c0da8a32b` |
| u05-heme-pathway | a pathway diagram of a cell, 66 masks | Figma | 356 | [reactome.org](https://reactome.org/download/current/ehld/R-HSA-9711123.svg) | `4bfcfba013521a1c` |
| u06-archaea-cell | a cell drawn with labels, CSS, clips, a mask | Illustrator | 422 | [www.swissbiopics.org](https://www.swissbiopics.org/api/2190/sl/0086) | `379fd1d5f240cd86` |
| u07-population-pyramid | a hatched hand-drawn chart | Excalidraw | 54 | [duerrsimon/bioicons](https://raw.githubusercontent.com/duerrsimon/bioicons/30f1dd71314bf99d22668318769e5f91834660ee/static/icons/mit/Scientific_graphs/dbs-sticky/population-pyramid.svg) | `a9fb8d258ab666f1` |
| u08-voice-messages | a flat phone screen | says none | 61 | [cdn.undraw.co](https://cdn.undraw.co/illustration/voice-messages_anpq.svg) | `979cc9b641839f4c` |
| u09-chilling | an inked figure | Sketch 57.1 | 2 | [opendoodles.s3-us-west-1.amazonaws.com](https://opendoodles.s3-us-west-1.amazonaws.com/chilling.svg) | `bd2d45ec903eb4ed` |
| u10-about-screen | a painted figure at a laptop, 95 filters, blends, meshes | Inkscape | 295 | [gitlab.com](https://gitlab.com/inkscape/inkscape/-/raw/4c39eccb3adaa568a8b535c4a522058c57405a65/share/screens/about.svg) | `19ddef888c5c2006` |
| u11-glass | a glass of water, translucent gradients | Inkscape | 12 | [gitlab.com](https://gitlab.com/inkscape/inkscape/-/raw/4c39eccb3adaa568a8b535c4a522058c57405a65/share/examples/glass.svg) | `407d199613d0d66f` |
| u12-morphogenesis | a wallpaper, one shape of a great many curves | Illustrator | 2 | [GNOME/gnome-backgrounds](https://raw.githubusercontent.com/GNOME/gnome-backgrounds/40571d36848fcadc5979b09f2e0adee7925cea83/backgrounds/morphogenesis-d.svg) | `647c751e008ca818` |
| u13-runner | a sheet of a running figure, 539 uses, text | Inkscape | 357 | [KDE/kgoldrunner](https://raw.githubusercontent.com/KDE/kgoldrunner/0ba56eb1091c75c3a21a39b0dcbcb0eda078432a/themes/nostalgia/gold-enemy.svg) | `13b7be1bbda0f5a9` |
| u14-robot-workshop | a workshop scene, gradients, a filter | Inkscape | 420 | [KDE/ktuberling](https://raw.githubusercontent.com/KDE/ktuberling/f5b0889e0d4483406af923a4069c3672034b9deb/pics/robot_workshop.svgz) | `91fd371bb3f3ee29` |
| u15-scimitar | a sabre on a red oval, blurs, clips | Inkscape | 86 | [BradNeuberg/svgweb](https://raw.githubusercontent.com/BradNeuberg/svgweb/a9a1170965d920d192619d75a439fd15d5ecf90f/samples/svg-files/scimitar.svg) | `c2bf8a793924d69e` |
| u16-vehicles | vehicles strewn round a page, 27 filters | Figma | 95 | [voc/streaming-website](https://raw.githubusercontent.com/voc/streaming-website/a5240adeacf00c5c69bdeb94ec273b04da01469a/configs/archive/mrmcd/img/bg.svg) | `c10260b978279a8b` |
| u17-globe | a globe with rings, blends, masks, blur | Figma | 20 | [ProtonMail/WebClients](https://raw.githubusercontent.com/ProtonMail/WebClients/4b8352661937484a06c109df0f8e9cc73c1d3306/packages/styles/assets/img/onboarding/b2b/img-b2b-globe-vpn.svg) | `853f7ae68ab33a0b` |
| u18-mountains | a mountain landscape | Figma | 22 | [raulmahya123/portopoliomahya](https://raw.githubusercontent.com/raulmahya123/portopoliomahya/b0d78f8d0e4dbfaa2010741bf265f95235b6be63/public/images/illustrations/mountain-landscape.svg) | `1e404c99a297d0ab` |
| u19-thumbs-up | an inked woman | Affinity | 40 | [nsdevaraj/SVGDepot-cdn-04](https://raw.githubusercontent.com/nsdevaraj/SVGDepot-cdn-04/537e033db86987ca0d62f04663bf67b8ae7133f7/illustrations/doodles-character-illustration-svg-png/illustration-three-doodles-character-illustration-svg-png.svg) | `d2e57126a2b64ae3` |
| u20-magnifier | a magnifier over a page, gradients | Affinity | 21 | [KeyWorksRW/wxUiEditor](https://raw.githubusercontent.com/KeyWorksRW/wxUiEditor/11b278f4903c0ffaa06da7a56c9354e63fbdabc9/src/art_src/filePicker.svg) | `8dee982e87ec48da` |
| u21-microbit | a circuit board with labels, images, markers | Affinity; Inkscape | 203 | [microbit-foundation/dev-docs](https://raw.githubusercontent.com/microbit-foundation/dev-docs/469ea5f9faa31989fdb296e726ca24fd558931f4/hardware/assets/microbit-overview-back-2.2.svg) | `617c76c6baede1c5` |
| u22-ladder | an isometric scene, 30 filters, 80 uses, 15 masks | Sketch 39.1 | 144 | [clarkdo/hare](https://raw.githubusercontent.com/clarkdo/hare/7bd071b469e5b320195e993f0194be531d8d7700/client/assets/img/banner-bg.svg) | `173222441a8e4fa8` |
| u23-books | books on a disc, a pattern of an image, masks | Sketch 39.1 | 65 | [voteview/WebVoteView](https://raw.githubusercontent.com/voteview/WebVoteView/5de52a28f429839b59f41c79f4c205c21322ab51/static/BookReader/images/books_graphic.svg) | `aa490b7e9de79673` |
| u24-fruits | botanical fruit types, an image, a label | CorelDRAW X5 | 269 | [ifpindia/wikwio_idao_web_revised](https://raw.githubusercontent.com/ifpindia/wikwio_idao_web_revised/0ddf07892ba85579d50e44e5fa81402a431b9650/quest/Typ_fruit.svg) | `0449766068afe457` |
| u25-world-map | a map of the world by colour, masks | CorelDRAW X7 | 22 | [scipy-latinamerica/scipyla2017-web](https://raw.githubusercontent.com/scipy-latinamerica/scipyla2017-web/e3dd74376c9ac0706c9b6a27f5801990297c3a01/assets/img/geo.svg) | `4b30ddea3e1a3540` |
| u26-race-track | a map of a race track | CorelDRAW | 61 | [seagomezar/sebastian-gomez-site](https://raw.githubusercontent.com/seagomezar/sebastian-gomez-site/447af4046fcca04564d3782dafca44d2acb5dec7/public/portfolio/real-time-coach-codelab/01_map.svg) | `ae78af7932ce1359` |
| u27-cpu-cluster | a block diagram with text | Visio | 124 | [syntacore/scr1](https://raw.githubusercontent.com/syntacore/scr1/6a4ed70df7f45f639d9b066e44d13eff760357eb/docs/img/scr1_cluster.svg) | `fb4aaa3a4bb3edab` |
| u28-pose | a figure in thin lines | Krita | 41 | [MarkMoHR/JoSTC](https://raw.githubusercontent.com/MarkMoHR/JoSTC/2975528dfab1b28d6229354efaefcbb2d00a5a32/sample_inputs/rough/svg/22-0.svg) | `1c15fce59535870f` |
| u29-network | isometric servers on planes, an image | Vectornator | 180 | [devonfw/devonfw.github.io](https://raw.githubusercontent.com/devonfw/devonfw.github.io/5d981c41e8a94d62bd2a917fe8cab8eb8f37b21a/static/img/net.svg) | `54c86fe55e953ae0` |
| u30-atomic-swap | a flow diagram with text | LibreOffice | 138 | [decred/atomicswap](https://raw.githubusercontent.com/decred/atomicswap/fdc473d3510233396a43c89ce38ff41d1ec2b456/workflow.svg) | `5d762b879ccb2bed` |
| s01-creature | a creature under noise and light filters | Inkscape | 40 | [openclipart.org](https://openclipart.org/download/294467) | `c78f3ee9c0a73dd2` |
| s02-pied-piper | an engraving, 3,138 shapes | Affinity | 3,138 | [openclipart.org](https://openclipart.org/download/317888) | `43b8efa5806a941b` |
| s03-smad-signalling | a pathway diagram, 98 gradients | Figma | 266 | [reactome.org](https://reactome.org/download/current/ehld/R-HSA-9006936.svg) | `6f4ccdb8ee0c7776` |
| s04-animal-cell | a cell drawn with labels | Illustrator | 849 | [www.swissbiopics.org](https://www.swissbiopics.org/api/7227/sl/0039) | `396b090edfba8881` |
| s05-dna-coil | a coiled double helix | says none | 349 | [duerrsimon/bioicons](https://raw.githubusercontent.com/duerrsimon/bioicons/30f1dd71314bf99d22668318769e5f91834660ee/static/icons/cc-by-3.0/Nucleic_acids/Servier/dna-1.svg) | `680a80b4580ec735` |
| s06-terms | a woman signing | says none | 27 | [cdn.undraw.co](https://cdn.undraw.co/illustration/terms_sx63.svg) | `e85d846b8d9de60a` |
| s07-meditating | an inked figure | Sketch 57.1 | 20 | [opendoodles.s3-us-west-1.amazonaws.com](https://opendoodles.s3-us-west-1.amazonaws.com/meditating.svg) | `fbd94062293864a0` |
| s08-drool | a wallpaper of drops | Illustrator; Inkscape | 3 | [GNOME/gnome-backgrounds](https://raw.githubusercontent.com/GNOME/gnome-backgrounds/40571d36848fcadc5979b09f2e0adee7925cea83/backgrounds/drool-d.svg) | `4f0890bcadae4577` |
| s09-warships | a sheet of warships and seas, 2,175 shapes, 4,324 gradients | Illustrator; Inkscape | 2,175 | [KDE/knavalbattle](https://raw.githubusercontent.com/KDE/knavalbattle/0e0a8acbc0d08c7f098c8d808c98cc30ba0a5e92/themes/default.svg) | `7b038f98ba07a8fa` |
| s10-metal-flask | a metal flask, 11 patterns | Inkscape | 131 | [BradNeuberg/svgweb](https://raw.githubusercontent.com/BradNeuberg/svgweb/a9a1170965d920d192619d75a439fd15d5ecf90f/samples/svg-files/rg1024_metal_effect.svg) | `bea3712e842b247b` |
| s11-dots | a night sky of 286 radial gradients | Figma | 292 | [luisnavarro76/trading-integration-project](https://raw.githubusercontent.com/luisnavarro76/trading-integration-project/f984eaea59c75e5710e7669ae68be704449c916b/public/Herobg.svg) | `8b4aa81067751ff1` |
| s12-crossing | an isometric crossing | Figma | 622 | [rl-institut/django-simba](https://raw.githubusercontent.com/rl-institut/django-simba/040d02e00f58c69d53ac21752f14aa95fecd66bb/core/static/core/images/hero_iso_img.svg) | `fbeaf71ea93b5c87` |
| s13-vectors | a figure of vectors and an ellipsoid | Affinity; Inkscape | 59 | [pygae/galgebra](https://raw.githubusercontent.com/pygae/galgebra/d160238c6ddbedce676e633d69840fdaab83ab86/doc/images/n_vector_positive_spherical.svg) | `13a68f3f581e9201` |
| s14-gantry | a technical drawing of a gantry | Affinity | 233 | [Opentrons/opentrons](https://raw.githubusercontent.com/Opentrons/opentrons/e17f5911ac74bba9a6aedfaa7dbc74b13fc1001f/docs/flex/docs/images/gantry-diagram.svg) | `48cb34e2c8c2995a` |
| s15-fingerprint | a magnifier over a fingerprint | Sketch 55.2 | 66 | [MicrosoftDocs/learn](https://raw.githubusercontent.com/MicrosoftDocs/learn/83c42c45572c8e15b07dc063100ec48c8851adcc/learn-pr/achievements/enable-external-access-with-b2c.svg) | `50910600a8d809fc` |
| s16-people | portraits joined by lines | Sketch 61.2 | 438 | [usdot-jpo-codehub/codehub-ui](https://raw.githubusercontent.com/usdot-jpo-codehub/codehub-ui/84791b9cf60047f64d997c872b0e9dc600ffa216/img/connect-people.svg) | `0d88c42389c3546c` |
| s17-probe | a temperature probe, images and masks | CorelDRAW X6; Illustrator; Inkscape | 27 | [amperka/hardware-drawings](https://raw.githubusercontent.com/amperka/hardware-drawings/9f70cd626402c8cc18a84609e827691d6bbc0c56/sealed-temperature-sensor-ds18b20.svg) | `bad611c074abdc33` |
| s18-andhra | a map with labels | CorelDRAW | 361 | [theckpatil/explore-our-india](https://raw.githubusercontent.com/theckpatil/explore-our-india/cd705c1c4acf945b9aaec966f05ce0ca432db913/public/images/states/andhra_map.svg) | `cec3fad1b7aac2e6` |
| s19-crab | a crab in a robe, in lines | Boxy | 305 | [symposium-dev/symposium](https://raw.githubusercontent.com/symposium-dev/symposium/2b931e4551467a05f7d35c3cb342594734172655/md/artwork/ferris-in-a-robe.svg) | `3af38b0510cbde5d` |
| s20-beer | a glass of beer | Krita | 44 | [snorremd/snorreio](https://raw.githubusercontent.com/snorremd/snorreio/2f42fc67ecf9f178108a61371e2046b7d0fcbb5e/src/assets/images/beer.svg) | `ea6bf6b578534b68` |
| s21-man | a man in a vest | Vectornator | 44 | [williamforster/chat-animator](https://raw.githubusercontent.com/williamforster/chat-animator/0c5b6d24aaf4047c1e71210df88cd987431d45ad/images/char1.svg) | `a9ee987c142f4018` |
| s22-chips | chips and buses | LibreOffice | 216 | [sysprog21/jitboy](https://raw.githubusercontent.com/sysprog21/jitboy/418d1c5f10ac25d6a7a4bc693ec4fcef014a65e4/assets/mmu.svg) | `1c4cb95996ed120e` |

## First round: 70fcff0cc3

**How.** `P.SVGMobject(file, height=8, page=True)` on white, `--encode --preset master-1080p`, and the first frame of the finished film at full size, beside Chrome's picture of the same file as an `<img>` of the same size (so no script and nothing from outside the file, as in the importer). A page wider than the frame is `width=128/9` instead, so that all of it shows. Each pair was looked at whole, at the three places that differ most and the richest one at three times the size, and wherever else a difference was suspected. A difference that lies between two pixels was settled by Chrome's picture at four times the size.

**Seconds** are those of the whole command, then of the script and of the encoding in it. The frame loop drew all 30. u01 ran first and alone, on a cold build; u02 started the daemon.

| file | is it the same picture? | what the importer said it could not carry | shapes | seconds | script | encoding |
|---|---|---|---|---|---|---|
| u01-crown | same |  | 55 | 9.2 | 2.56 | 5.88 |
| u02-television | same |  | 50 | 5.3 | 3.37 | 0.66 |
| u03-flowers | same. The violet outline of the 35-pixel flower at the right is greyer: the film keeps colour at half the resolution |  | 1,230 | 13.1 | 9.00 | 1.26 |
| u04-roses | same; Chrome shows pale hairlines between touching shapes, Palladion none |  | 5,848 | 9.3 | 6.56 | 0.45 |
| u05-heme-pathway | same |  | 356 | 3.7 | 2.66 | 0.11 |
| u06-archaea-cell | **not the same.** The halo round the cell is a flat grey ring with a hard edge. In Chrome it is lighter and fades to white outward, and the thin ring inside the wall is white, here grey | `feColorMatrix` on a group (line 25), which is what the halo's mask is made with; Times New Roman set in Liberation Serif; metadata | 422 | 5.5 | 4.21 | 0.13 |
| u07-population-pyramid | **not the same: the typeface of the title.** Chrome shows Times, Palladion Noto Sans, and it runs wider. The chart is the same | Virgil set in Noto Sans; `@font-face` from outside | 54 | 2.6 | 1.84 | 0.07 |
| u08-voice-messages | same; Chrome's thin rings break up, Palladion's are even |  | 61 | 2.5 | 1.71 | 0.06 |
| u09-chilling | same |  | 2 | 2.4 | 1.67 | 0.07 |
| u10-about-screen | **not the same: the typeface of "1.3"** beside the name. Chrome shows Times, Palladion Noto Sans. The painting is the same | Linux Libertine Display O and Foxlite Script set in Noto Sans; mesh gradients and the script that would draw them (Chrome, too, draws nothing for them here) | 295 | 3.0 | 1.98 | 0.21 |
| u11-glass | same |  | 12 | 2.5 | 1.65 | 0.16 |
| u12-morphogenesis | same |  | 2 | 2.6 | 1.83 | 0.07 |
| u13-runner | **not the same: the typeface of the row labels and of the cell numbers.** Chrome shows Times, Palladion Noto Sans and Noto Sans Mono. The figures are the same | Bitstream Vera Sans set in Noto Sans, DejaVu Sans Mono in Noto Sans Mono | 357 | 3.3 | 2.25 | 0.12 |
| u14-robot-workshop | same | Bitstream Vera Sans set in Noto Sans, in text that shows in neither picture | 420 | 2.7 | 1.87 | 0.09 |
| u15-scimitar | same; the shadows are within 6 of 255 | two strokes that name gradients the file lacks | 86 | 2.6 | 1.76 | 0.07 |
| u16-vehicles | same; Chrome's blurred parts have stepped edges, Palladion's are smooth | a mask the file lacks | 95 | 2.5 | 1.78 | 0.04 |
| u17-globe | **not the same: the land is too saturated a blue.** South America is (58, 168, 225) in Chrome, (43, 173, 244) here, and North America's edge is more violet | `mix-blend-mode: color` on a group (line 34) | 20 | 2.5 | 1.78 | 0.04 |
| u18-mountains | same; Chrome draws pale hairlines inside the mountains where shapes touch, which its own picture at four times the size all but loses |  | 22 | 3.4 | 2.52 | 0.04 |
| u19-thumbs-up | same |  | 40 | 2.5 | 1.69 | 0.03 |
| u20-magnifier | same. Chrome has a pale grey line one pixel wide right of the sheet, from two edges that coincide: it is one pixel wide at four times the size too, so it is no part of the drawing |  | 21 | 2.5 | 1.79 | 0.05 |
| u21-microbit | **not the same: the typeface of the bold labels.** Chrome shows Helvetica, Palladion Noto Sans: "Power indictator" runs into its dot, "ST LSM303AGR" stops short of its own. The board is the same | GT Walsheim set in Noto Sans, Helvetica in Liberation Sans; `flowRoot`, `shape-inside` | 203 | 3.0 | 2.12 | 0.05 |
| u22-ladder | same |  | 144 | 3.2 | 2.31 | 0.05 |
| u23-books | same; the teal book is (10, 145, 170) for (13, 145, 171) | layers of two filters merged in linear light | 65 | 2.7 | 1.95 | 0.04 |
| u24-fruits | same | an image that is not in the file; a text without letters | 269 | 2.8 | 1.91 | 0.03 |
| u25-world-map | same |  | 22 | 2.5 | 1.77 | 0.02 |
| u26-race-track | same |  | 61 | 2.5 | 1.76 | 0.02 |
| u27-cpu-cluster | **not the same: the typeface of every label.** Chrome shows Times, Palladion Noto Sans, and several labels run over the edge of their boxes ("Control-Status", "System Control Unit") | Calibri set in Noto Sans | 124 | 2.7 | 1.90 | 0.03 |
| u28-pose | same |  | 41 | 2.5 | 1.78 | 0.02 |
| u29-network | same |  | 180 | 2.6 | 1.80 | 0.03 |
| u30-atomic-swap | same; letters are a little lighter than macOS draws them |  | 138 | 2.6 | 1.86 | 0.03 |

### What is wrong

- **u06, a filter in a mask.** Illustrator writes an opacity mask as an image whose colours a `feColorMatrix` turns to their negatives. The filter is refused, and the ring behind the mask comes out even and in full.
- **u17, `mix-blend-mode: color`.** The refused group is a pale blue at 0.6 over the whole globe.
- **u07, u10, u13, u21, u27, the typeface.** None of these files holds its typeface and neither side has it, so each takes another. Chrome takes Times where the file names nothing else (u07, u10, u13, u27) and Helvetica for `sans-serif` (u21). The importer goes by the name (`fonts.rs`): an unknown one is Noto Sans, or Noto Serif or Noto Sans Mono if a word in it says so. "Libertine" says nothing to it, though it is a face with serifs (u10, "inkscape.org"; the "1.3" is in Foxlite Script). Noto Sans is wider than what either the file or the browser uses, so labels overrun their boxes (u21, u27). An author who has the face installed sees a third picture, which neither side shows.

### Not the importer's

- The film keeps colour at half the resolution, so a coloured line one pixel wide has a faint fringe when enlarged (u03, u28). Lightness agrees to within a pixel everywhere outside text.
- In u10 the words "inkscape.org", 5 % off white on white, are smeared past reading by the film's compression at `master-1080p`. In Chrome they are barely visible.

## Second round: 4a9dde6e49

**How.** As in the first round, all on one build: the seven that failed, the next unseen files in their places, and the other 23. A typeface that is neither in the file nor on the machine is a named limit (the design session's ruling): a file whose only difference is that passes if no text runs over anything and the importer says which face it put for which.

**Drawn on the card.** The encoder's report now says how many frames and draws the processor did (`processor_frames`, `processor_draws`): none, in all 38 films.

**Seconds** are higher than in the first round because the machine did other sessions' work beside it. u06 ran first, on a cold build.

| file | is it the same picture? | what the importer said it could not carry | shapes | seconds | script | encoding |
|---|---|---|---|---|---|---|
| u06-archaea-cell | same: the halo fades to white and the ring inside the wall is white; tones within 3 of 255 | Times New Roman set in Liberation Serif; metadata | 422 | 22.5 | 8.25 | 12.43 |
| u07-population-pyramid | passes under the limit: the title is Liberation Sans, in Chrome Times; it runs over nothing | Virgil set in Liberation Sans; `@font-face` from outside | 54 | 7.1 | 3.76 | 2.21 |
| u10-about-screen | passes under the limit: "1.3" is Liberation Sans, in Chrome Times; it runs over nothing | Foxlite Script set in Liberation Sans, Linux Libertine Display O in Liberation Serif; mesh gradients and their script, as before | 295 | 6.8 | 4.98 | 0.17 |
| u13-runner | passes under the limit: labels are DejaVu Sans, which is as wide as the face named, and numbers DejaVu Sans Mono, which is the face named; in Chrome Times | Bitstream Vera Sans set in DejaVu Sans | 357 | 7.0 | 5.13 | 0.1 |
| u17-globe | same: the land is within 4 of 255 |  | 20 | 5.0 | 3.77 | 0.08 |
| u21-microbit | same: every label begins and ends where it does in Chrome | GT Walsheim and Helvetica set in Liberation Sans; `flowRoot`, `shape-inside` | 203 | 6.2 | 4.63 | 0.09 |
| u27-cpu-cluster | passes under the limit: the labels are Carlito, which is as wide as the face named, and fit their boxes; in Chrome Times, whose "Control-Status" touches its box | Calibri set in Carlito | 124 | 5.0 | 3.72 | 0.1 |
| s04-animal-cell | same (for u06) | Times New Roman set in Liberation Serif; metadata | 849 | 11.4 | 9.29 | 0.18 |
| s05-dna-coil | same (for u07) |  | 349 | 4.9 | 3.56 | 0.06 |
| s01-creature | same (for u10) |  | 40 | 4.6 | 3.4 | 0.05 |
| s09-warships | same but for the labels' typeface, DejaVu Sans, which is as wide as the face named; in Chrome Times (for u13). The small dark fish in the seas are fainter: that is the film's compression, not the drawing (below) | Bitstream Vera Sans set in DejaVu Sans; gradients that paint nothing | 2,175 | 15.0 | 10.26 | 0.71 |
| s11-dots | **not the same: the glow over the horizon is missing** (for u17). In Chrome it lies as a rosy veil over the whole width, (209, 188, 177) at its left; here the page shows through white, (255, 246, 235) | `plus-lighter` on a group (line 302): “adds light, and no alpha where nothing lies below” | 292 | 5.6 | 3.84 | 0.19 |
| s13-vectors | same (for u21) |  | 59 | 4.7 | 3.43 | 0.05 |
| s02-pied-piper | same (for u27) |  | 3,138 | 6.6 | 4.68 | 0.14 |
| s12-crossing | same (for s11, once that is mended). Chrome shows pale hairlines between touching shapes, Palladion none |  | 622 | 1.8 | 0.75 | 0.59 |

**The other 23** are the same pictures as in the first round. The upper half of every frame is identical to the bit. The lower half is only compressed anew, because the encoder now makes a frame in two parts: it is as close to Chrome's as before, and where the parts meet (line 576) nothing shows.

### What is wrong

- **s11, `mix-blend-mode: plus-lighter`.** The group adds its light, but not its alpha, where the file has drawn nothing yet. A browser adds both, so over an empty part of the page the group is an ordinary half-transparent veil. Here it is light added to the white behind the drawing, which can't get lighter.

### Not the importer's

- In s09, small dark fish come out 7 of 255 below the water around them, and faint edges in the seas go soft. An uncompressed picture of the same frame (`--at 0`) has them at 9 (in Chrome 10). The film stands still, and its last frame is no better than its first: 64 kB go to the first frame and 52 bytes to each later one. So `master-1080p` leaves a picture that stands still as soft as its first frame came out. The same smears "inkscape.org" in u10.

## Third round: 794d8d7e72

**How.** As before, all 38 files on one build: the 30 (the 23 that passed at first, and s01, s02, s04, s05, s09, s13 and s12), s11, and the seven that had failed. Every frame was drawn anew by the loop on the card: none came from a cache, and the processor drew none (`rendered` 1, `cached` 0, `processor_draws` 0).

- **s11-dots: the same picture.** The veil over the horizon is there, with its colour and its strength: (208, 187, 177) at its left for Chrome's (209, 188, 177). The importer has nothing to say about the file any more. The middle of the dark cloud behind the stars, a blur 150 units wide, is up to 7 of 255 lighter than in Chrome, evenly over its whole width. Beside each other the two look alike. The difference is Chrome's: it makes a wide blur out of three passes of a box, as SVG allows, and Palladion's is the Gaussian. Computed for this ellipse, the box is darker by 8 near the middle, 6 at 120 units from it and 4.5 at 160; the two pictures show 7, 4 and 4.
- **The other 37 keep their verdicts.** 34 first frames are identical to the bit to the second round's. Those of s12, u10 and u23 differ from it in a few thousand pixels, by at most 6, 6 and 10 of 255. These three were looked at again beside Chrome's: the same pictures (u10 under the typeface limit), and as close to Chrome's in the mean as before.
- **What the importer says** is as in the second round, but for s11.

**Seconds.** 1.4 to 6.7 for the whole command, 8.7 for s11, which ran first, on a cold build. The machine was shared, so they are no measurement; the slowest scripts are s09 (4.1), s04 (3.8), u03 (2.7) and u04 (2.4).

### On the Mac

The same commit on Metal (an M2 Pro), the same command, all 38 files. Six were looked at whole and enlarged beside Chrome's: s11, u06, u10, u17, u22 and s09. All six are the same pictures (u10 and s09 under the typeface limit). The other 32 were compared with the L4's frames, which had been looked at: none has more than 56 pixels that differ by over 16 of 255, and no such patch is larger than 6 pixels, so they are the same pictures as well.

- The loop drew every frame on the card there too, and the processor none. No pass was refused as too long for one dispatch, which had happened to five synthetic frames of the engine's own tests on this build.
- Every frame is a little nearer to Chrome's than the L4's, because the Mac's encoder gives a still picture more bytes: 98 kB for s09 against 65. The small fish in its seas are clear there.
- The importer says the same as on Linux.
- 1.1 to 3.3 seconds for the whole command, 7.0 for s11, which ran first.
