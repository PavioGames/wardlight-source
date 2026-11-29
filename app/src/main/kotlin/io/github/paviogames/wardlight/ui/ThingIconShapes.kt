package io.github.paviogames.wardlight.ui

/**
 * Every thing's icon, as data: what the app draws ([ThingIcon]) and what the
 * game's own screens draw (game/tools/gen_tables.py turns it into a table
 * in game/generated.h, and screens.c draws it into a texture when the game
 * starts). One step a line, drawn in order, over the one before:
 *
 *     face left|right|top COLOUR        a face of the little cube a block is
 *     side T COLOUR                     a line around the cube's sides, T from its top (0) to its foot (1)
 *     line COLOUR x0 y0 x1 y1 W [round] a line W wide; W a share of the width, or Lk: k times the cube's lines
 *     circle COLOUR cx cy r
 *     oval COLOUR x y w h
 *     rect COLOUR x y w h
 *     rrect COLOUR x y w h r [rot DEGREES px py]   round corners, maybe turned around px, py
 *     path COLOUR M x y L x y Q x1 y1 x y C x1 y1 x2 y2 x y ... Z
 *
 * Places and sizes are shares of the icon's width (x) and height (y), from
 * the top left. A COLOUR is base or accent (the thing's colours in
 * BlocksPalette.kt), white, black or #AARRGGBB, then maybe -t (that much
 * darker), +t (lighter) or *a (that see-through).
 *
 * The cube: its top from (0.5, 0.06) to the corners (0.08, 0.3) and
 * (0.92, 0.3), its front edge down the middle to 0.94, its sides down to 0.7.
 */
object ThingIconShapes {
    val ALL: Map<BuildBlock, String> = mapOf(
        BuildBlock.PLANKS to """
            face left base
            face right base-0.3
            face top base+0.18
            side 0.33 accent-0.1
            side 0.66 accent-0.1
        """,
        BuildBlock.STONE_BRICKS to """
            face left base
            face right base-0.3
            face top base+0.18
            side 0.5 accent
            line accent 0.29 0.6 0.29 0.8 L1
        """,
        BuildBlock.BRICKS to """
            face left base
            face right base-0.3
            face top base+0.18
            side 0.33 accent
            side 0.66 accent
        """,
        BuildBlock.GLASS to """
            face left base
            face right base-0.3
            face top base+0.18
            face top accent*0.35
            line white*0.8 0.18 0.42 0.38 0.5 L1.5
        """,
        BuildBlock.ROOF to """
            face left base
            face right base-0.3
            face top base+0.18
            side 0.5 base-0.4
        """,
        BuildBlock.PLASTER to """
            face left base
            face right base-0.3
            face top base+0.18
        """,
        BuildBlock.LAMP to """
            face left base
            face right base-0.15
            face top base+0.4
            circle white*0.55 0.5 0.55 0.14
            side 0 accent
            side 1 accent
        """,
        BuildBlock.WOOD to """
            face left base
            face right base-0.3
            face top accent
            line base-0.25 0.2 0.4 0.2 0.7 L1
            line base-0.45 0.66 0.5 0.66 0.82 L1
        """,
        BuildBlock.STONE to """
            face left base
            face right base-0.3
            face top base+0.18
            line base-0.3 0.2 0.5 0.36 0.62 L1
            line base-0.4 0.6 0.7 0.78 0.58 L1
        """,
        BuildBlock.DIRT to """
            face left base
            face right base-0.3
            face top base+0.18
            circle base-0.3 0.3 0.6 0.035
            circle base-0.3 0.66 0.7 0.035
        """,
        BuildBlock.SAND to """
            face left base
            face right base-0.3
            face top base+0.18
        """,
        BuildBlock.LEAVES to """
            face left base
            face right base-0.3
            face top base+0.18
            circle base-0.35 0.25 0.45 0.05
            circle base-0.35 0.35 0.65 0.05
            circle base-0.35 0.7 0.5 0.05
            circle base-0.35 0.62 0.75 0.05
            circle base-0.35 0.5 0.22 0.05
        """,
        BuildBlock.SHADE to """
            face left base
            face right base-0.3
            face top base+0.18
            circle accent 0.3 0.55 0.05
            circle accent 0.68 0.68 0.04
        """,
        BuildBlock.KILN to """
            face left base
            face right base-0.3
            face top base+0.18
            rrect accent 0.18 0.52 0.22 0.18 0.06
        """,
        BuildBlock.STOVE to """
            face left base
            face right base-0.3
            face top accent
            rrect #FF1E1E22 0.56 0.56 0.24 0.16 0.03
        """,
        BuildBlock.CAMPFIRE to """
            rrect accent 0.12 0.72 0.76 0.12 0.05 rot -25 0.5 0.78
            rrect accent-0.15 0.12 0.72 0.76 0.12 0.05 rot 25 0.5 0.78
            path #FFFF8C26 M 0.5 0.12 C 0.78 0.42 0.74 0.72 0.5 0.74 C 0.26 0.72 0.22 0.42 0.5 0.12 Z
            path #FFFFDB85 M 0.5 0.38 C 0.64 0.55 0.62 0.7 0.5 0.71 C 0.38 0.7 0.36 0.55 0.5 0.38 Z
            circle #FF858585 0.1 0.9 0.07
            circle #FF858585 0.3 0.9 0.07
            circle #FF858585 0.7 0.9 0.07
            circle #FF858585 0.9 0.9 0.07
        """,
        BuildBlock.STICK to """
            line base 0.18 0.84 0.84 0.16 0.12 round
            line base 0.55 0.46 0.74 0.52 0.072 round
            line accent 0.22 0.84 0.84 0.2 0.03 round
        """,
        BuildBlock.FLINT to """
            path base M 0.2 0.62 L 0.38 0.22 L 0.74 0.18 L 0.86 0.52 L 0.6 0.84 L 0.3 0.8 Z
            path accent M 0.38 0.22 L 0.74 0.18 L 0.56 0.48 Z
        """,
        BuildBlock.KNIFE to """
            line accent 0.16 0.84 0.4 0.6 0.132 round
            path base M 0.38 0.56 L 0.86 0.12 L 0.5 0.68 Z
        """,
        BuildBlock.SAW to """
            rrect accent 0.08 0.3 0.22 0.34 0.06
            rect base 0.28 0.34 0.62 0.22
            path base-0.2 M 0.28 0.56 L 0.33 0.66 L 0.38 0.56 L 0.43 0.66 L 0.48 0.56 L 0.53 0.66 L 0.58 0.56 L 0.63 0.66 L 0.68 0.56 L 0.73 0.66 L 0.78 0.56 L 0.83 0.66 L 0.88 0.56 Z
        """,
        BuildBlock.AXE to """
            line accent 0.22 0.88 0.62 0.18 0.12 round
            path base M 0.5 0.2 L 0.84 0.12 L 0.9 0.48 L 0.56 0.4 Z
        """,
        BuildBlock.PICK to """
            line accent 0.5 0.9 0.5 0.24 0.12 round
            path base M 0.08 0.42 Q 0.5 0.02 0.92 0.42 Q 0.5 0.18 0.08 0.42 Z
        """,
        BuildBlock.BERRIES to """
            line accent 0.5 0.12 0.5 0.36 0.048 round
            oval accent 0.5 0.12 0.3 0.14
            circle base 0.34 0.56 0.17
            circle base+0.5 0.28 0.5 0.04
            circle base 0.64 0.56 0.17
            circle base+0.5 0.58 0.5 0.04
            circle base 0.49 0.76 0.17
            circle base+0.5 0.43 0.7 0.04
        """,
        BuildBlock.RAW_MEAT to """
            oval base 0.12 0.2 0.62 0.56
            oval base-0.2 0.22 0.3 0.3 0.22
            line accent 0.62 0.6 0.86 0.84 0.096 round
            circle accent 0.88 0.8 0.07
            circle accent 0.82 0.88 0.07
        """,
        BuildBlock.COOKED_MEAT to """
            oval base 0.12 0.2 0.62 0.56
            oval base-0.2 0.22 0.3 0.3 0.22
            line #FFEDE6D6 0.62 0.6 0.86 0.84 0.096 round
            circle #FFEDE6D6 0.88 0.8 0.07
            circle #FFEDE6D6 0.82 0.88 0.07
        """,
        BuildBlock.FRIED_MEAT to """
            oval base 0.12 0.2 0.62 0.56
            oval base-0.2 0.22 0.3 0.3 0.22
            line #FFEDE6D6 0.62 0.6 0.86 0.84 0.096 round
            circle #FFEDE6D6 0.88 0.8 0.07
            circle #FFEDE6D6 0.82 0.88 0.07
        """,
        BuildBlock.FAT to """
            rrect base 0.16 0.3 0.68 0.48 0.16
            rrect accent 0.24 0.36 0.3 0.12 0.06
        """,
        BuildBlock.HIDE to """
            path base M 0.2 0.18 Q 0.5 0.3 0.8 0.18 Q 0.72 0.5 0.84 0.84 Q 0.5 0.72 0.16 0.84 Q 0.28 0.5 0.2 0.18 Z
            circle accent 0.42 0.48 0.06
            circle accent 0.6 0.6 0.05
        """,
        BuildBlock.WOOL to """
            circle accent 0.32 0.58 0.2
            circle base 0.32 0.58 0.17
            circle accent 0.62 0.56 0.22
            circle base 0.62 0.56 0.19
            circle accent 0.47 0.38 0.22
            circle base 0.47 0.38 0.19
        """,
        BuildBlock.COAT to """
            path base M 0.36 0.12 L 0.64 0.12 L 0.92 0.3 L 0.82 0.5 L 0.72 0.44 L 0.72 0.9 L 0.28 0.9 L 0.28 0.44 L 0.18 0.5 L 0.08 0.3 Z
            line accent 0.36 0.13 0.64 0.13 0.108 round
            line base-0.3 0.5 0.2 0.5 0.88 0.024
        """,
        BuildBlock.CHEST to """
            face left base
            face right base-0.3
            face top base+0.18
            side 0.3 #FF4A4642
            rrect accent 0.22 0.44 0.12 0.16 0.02
        """,
        BuildBlock.PORTAL_PARTS to """
            line base 0.2 0.84 0.2 0.2 0.132 round
            line base 0.2 0.2 0.52 0.2 0.132 round
            line base 0.8 0.36 0.8 0.84 0.132 round
            line base 0.8 0.84 0.48 0.84 0.132 round
            circle accent 0.5 0.52 0.13
            circle white 0.5 0.52 0.05
        """,
        BuildBlock.WORKBENCH to """
            face left base
            face right base-0.3
            face top base+0.18
            side 0.15 accent
            rect base-0.55 0.18 0.46 0.22 0.22
            rect base-0.55 0.58 0.5 0.22 0.22
        """,
        BuildBlock.PORTAL to """
            face left base
            face right base-0.3
            face top base+0.18
            path accent M 0.17 0.73 L 0.17 0.5 Q 0.27 0.36 0.39 0.56 L 0.39 0.86 Z
            path #FF0D0D0F M 0.21 0.74 L 0.21 0.53 Q 0.27 0.45 0.35 0.59 L 0.35 0.83 Z
        """,
        // Half blocks (what the saw cuts off): the cube, as the app has drawn them.
        BuildBlock.HALF_WOOD to """
            face left base
            face right base-0.3
            face top base+0.18
        """,
        BuildBlock.HALF_PLANKS to """
            face left base
            face right base-0.3
            face top base+0.18
        """,
        BuildBlock.HALF_STONE to """
            face left base
            face right base-0.3
            face top base+0.18
        """,
        BuildBlock.HALF_STONE_BRICKS to """
            face left base
            face right base-0.3
            face top base+0.18
        """,
        BuildBlock.HALF_BRICKS to """
            face left base
            face right base-0.3
            face top base+0.18
        """,
        BuildBlock.HALF_GLASS to """
            face left base
            face right base-0.3
            face top base+0.18
        """,
        BuildBlock.HALF_ROOF to """
            face left base
            face right base-0.3
            face top base+0.18
        """,
        BuildBlock.HALF_PLASTER to """
            face left base
            face right base-0.3
            face top base+0.18
        """,
        BuildBlock.CHISEL to """
            line accent 0.18 0.86 0.52 0.52 0.14 round
            path base M 0.46 0.5 L 0.76 0.18 L 0.86 0.28 L 0.56 0.6 Z
            path base+0.3 M 0.76 0.18 L 0.9 0.1 L 0.86 0.28 Z
        """,

        BuildBlock.HAMMER to """
            line accent 0.24 0.86 0.6 0.4 0.12 round
            path base M 0.44 0.3 L 0.66 0.08 L 0.92 0.34 L 0.7 0.56 Z
            path base+0.3 M 0.66 0.08 L 0.74 0.12 L 0.96 0.38 L 0.92 0.34 Z
        """,

        BuildBlock.POCKET_KEY to """
            line base 0.44 0.46 0.86 0.84 0.1 round
            line base 0.66 0.64 0.56 0.74 0.08
            line base 0.78 0.75 0.68 0.85 0.08
            circle base 0.32 0.32 0.22
            circle base-0.45 0.32 0.32 0.13
            path accent M 0.27 0.42 L 0.27 0.31 Q 0.32 0.22 0.37 0.31 L 0.37 0.42 Z
        """,
        BuildBlock.LAMPPOST to """
            face left base
            face right base-0.15
            face top accent
            circle white*0.6 0.5 0.55 0.13
            side 0 accent
            side 1 accent
        """,
        BuildBlock.CRYSTAL_SHARDS to """
            path base M 0.18 0.84 L 0.30 0.30 L 0.44 0.84 Z
            path base+0.2 M 0.38 0.84 L 0.54 0.14 L 0.70 0.84 Z
            path base-0.1 M 0.62 0.84 L 0.76 0.44 L 0.86 0.84 Z
            line accent 0.54 0.24 0.50 0.70 0.05 round
            line accent 0.30 0.40 0.32 0.72 0.04 round
        """,
        BuildBlock.CONCRETE to """
            face left base
            face right base-0.3
            face top base+0.18
            circle accent 0.27 0.5 0.03
            circle accent 0.36 0.72 0.025
            circle accent 0.7 0.58 0.03
            circle accent 0.62 0.8 0.025
        """,
        BuildBlock.METAL to """
            face left base
            face right base-0.3
            face top base+0.18
            side 0.25 accent
            side 0.75 accent
            circle accent 0.2 0.52 0.025
            circle accent 0.8 0.52 0.025
        """,
        BuildBlock.LIT_WINDOW to """
            face left accent
            face right accent-0.2
            face top base+0.18
            side 0 base
            side 0.5 base
            side 1 base
            line base 0.29 0.4 0.29 0.82 L1.5
            line base 0.71 0.4 0.71 0.82 L1.5
        """,
        BuildBlock.COT to """
            rrect base 0.08 0.42 0.84 0.24 0.05
            rrect white*0.85 0.12 0.38 0.24 0.12 0.05
            line accent 0.12 0.66 0.12 0.82 0.05 round
            line accent 0.88 0.66 0.88 0.82 0.05 round
            line accent 0.08 0.66 0.92 0.66 0.04
        """,
        BuildBlock.SIGN to """
            rrect base 0.06 0.3 0.88 0.4 0.05
            path accent M 0.16 0.62 L 0.25 0.38 L 0.34 0.62 L 0.3 0.62 L 0.25 0.48 L 0.2 0.62 Z
            line accent 0.42 0.38 0.42 0.62 0.05
            line accent 0.42 0.62 0.52 0.62 0.05
            line accent 0.58 0.38 0.72 0.38 0.05
            line accent 0.65 0.38 0.65 0.62 0.05
            circle accent 0.82 0.5 0.04
        """,
        BuildBlock.LUME to """
            face left base
            face right base-0.15
            face top base+0.12
            line accent 0.22 0.46 0.40 0.70 L1
            line accent 0.60 0.38 0.74 0.62 L1
            circle white*0.5 0.5 0.3 0.08
        """,
        BuildBlock.EGG to """
            path base M 0.5 0.16 C 0.70 0.16 0.80 0.46 0.80 0.60 C 0.80 0.78 0.66 0.88 0.5 0.88 C 0.34 0.88 0.20 0.78 0.20 0.60 C 0.20 0.46 0.30 0.16 0.5 0.16 Z
            path accent M 0.30 0.66 C 0.34 0.78 0.44 0.84 0.56 0.84 C 0.44 0.80 0.36 0.74 0.30 0.66 Z
        """,
        BuildBlock.COOKED_EGG to """
            path base M 0.20 0.50 C 0.16 0.30 0.40 0.20 0.56 0.24 C 0.78 0.28 0.88 0.46 0.80 0.64 C 0.72 0.82 0.40 0.86 0.28 0.74 C 0.20 0.66 0.22 0.58 0.20 0.50 Z
            circle accent 0.50 0.52 0.15
        """,
        BuildBlock.COAL to """
            path base M 0.22 0.70 L 0.34 0.40 L 0.58 0.30 L 0.78 0.48 L 0.72 0.74 L 0.44 0.82 Z
            path accent M 0.36 0.46 L 0.56 0.38 L 0.64 0.50 L 0.46 0.56 Z
        """,
        BuildBlock.ANTE_KEY to """
            line base 0.44 0.46 0.86 0.84 0.12 round
            line base 0.66 0.64 0.54 0.76 0.09
            line base 0.78 0.75 0.66 0.87 0.09
            line base 0.86 0.84 0.76 0.94 0.09
            circle base 0.32 0.32 0.24
            circle accent 0.32 0.32 0.12
        """,
        BuildBlock.DRAFT_BOARD to """
            rrect base 0.12 0.16 0.76 0.68 0.06 rot -8 0.5 0.5
            rect accent 0.2 0.24 0.6 0.5
            line #FF5A7FB0 0.28 0.62 0.28 0.36 0.03
            line #FF5A7FB0 0.28 0.36 0.56 0.36 0.03
            line #FF5A7FB0 0.56 0.36 0.56 0.62 0.03
            line #FF5A7FB0 0.42 0.62 0.72 0.62 0.03
            line base-0.4 0.66 0.78 0.86 0.3 0.05 round
        """,
    )
}
