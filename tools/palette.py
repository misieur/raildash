# Shared palette definition: used by mkgfx.py (C output) and shot.py (screenshots).
# Index 0 is the sprite transparent color. Indices >= len(PALETTE) are unused.
PALETTE = [
    ("TRANSP",    (255, 0, 255)),
    ("BLACK",     (16, 16, 24)),
    ("WHITE",     (248, 248, 248)),
    # --- sky / distant city (static background) ---
    ("SKY0",      (88, 172, 236)),
    ("SKY1",      (124, 196, 244)),
    ("SKY2",      (172, 222, 252)),
    ("CLOUD",     (250, 252, 255)),
    ("CLOUD_DK",  (214, 232, 248)),
    ("CITY0",     (150, 196, 232)),    # far towers (hazy)
    ("CITY1",     (124, 172, 216)),
    # --- track (static colours; ties / gravel / walkway scroll through palette groups) ---
    ("BALLAST",   (92, 76, 96)),       # purple-grey ballast between the ties
    ("BALLAST_DK", (70, 56, 76)),
    ("GRAVEL0",   (118, 98, 114)),     # between the track beds
    ("GRAVEL1",   (106, 88, 104)),
    ("TIE",       (138, 92, 58)),
    ("TIE_DK",    (92, 58, 40)),
    ("TIE_FAR",   (106, 76, 74)),      # ties + ballast seen from far away
    ("RAIL",      (222, 222, 232)),
    ("RAIL_DK",   (120, 112, 128)),
    ("CURB",      (204, 176, 160)),
    ("CURB_DK",   (150, 120, 112)),
    ("WALK0",     (200, 150, 136)),    # pink cobbled walkway
    ("WALK1",     (186, 136, 124)),
    ("WALKLINE",  (156, 112, 104)),
    # --- side walls: wooden fence below, town houses above ---
    ("BASE",      (84, 58, 52)),
    ("PLANK",     (180, 116, 64)),
    ("PLANK_DK",  (124, 76, 44)),
    ("POST",      (112, 68, 38)),
    ("POST_DK",   (84, 50, 30)),
    ("LEDGE",     (232, 212, 176)),
    ("LEDGE_DK",  (168, 140, 116)),
    ("FAC_A",     (240, 152, 96)),     # house colours
    ("FAC_B",     (230, 118, 124)),
    ("FAC_C",     (112, 186, 196)),
    ("FAC_D",     (240, 204, 120)),
    ("FAC_GAP",   (96, 70, 72)),       # alley / drainpipe between houses
    ("GLASS",     (64, 112, 196)),
    ("GLASS_FAR", (150, 140, 160)),
    ("ROOF",      (156, 64, 56)),
    ("ROOF_LT",   (200, 92, 72)),
    # --- trains: scheme A cream / red, B teal, C yellow ---
    ("TRA",       (240, 232, 212)),
    ("TRA_DK",    (196, 184, 164)),
    ("TRA_LO",    (214, 48, 48)),
    ("TRA_RF",    (178, 38, 44)),
    ("TRA_RFL",   (226, 88, 80)),
    ("TRB",       (86, 196, 222)),
    ("TRB_DK",    (44, 136, 168)),
    ("TRB_LO",    (52, 150, 186)),
    ("TRB_RF",    (130, 220, 238)),
    ("TRB_RFL",   (186, 240, 250)),
    ("TRC",       (246, 196, 44)),
    ("TRC_DK",    (190, 140, 24)),
    ("TRC_LO",    (64, 96, 176)),
    ("TRC_RF",    (220, 150, 28)),
    ("TRC_RFL",   (252, 226, 120)),
    ("WINDOW",    (56, 96, 186)),
    ("WIN_LT",    (140, 190, 244)),
    ("WINDSH",    (36, 52, 96)),
    ("WINLIT",    (136, 192, 232)),
    ("HEADL",     (255, 248, 168)),
    ("UNDER",     (40, 34, 44)),       # bogies / shadow under a train
    ("RAMP",      (240, 200, 40)),
    ("RAMPDK",    (60, 60, 60)),
    ("BAR_RED",   (224, 48, 40)),
    ("BAR_WHT",   (244, 240, 232)),
    ("POST_GREY", (112, 112, 120)),
    ("COIN",      (252, 200, 24)),
    ("COIN_LT",   (255, 244, 160)),
    ("COIN_DK",   (184, 120, 8)),
    ("SKIN",      (236, 180, 140)),
    ("SKIN_DK",   (196, 136, 100)),
    ("HAT",       (240, 112, 32)),
    ("HAT_DK",    (192, 72, 16)),
    ("JACK",      (56, 176, 96)),
    ("JACK_DK",   (32, 120, 64)),
    ("JEANS",     (56, 80, 160)),
    ("JEANS_DK",  (36, 52, 112)),
    ("SHOE",      (248, 248, 248)),
    ("SHOE_DK",   (168, 168, 176)),
    ("PACK",      (144, 72, 176)),
    ("PACK_DK",   (100, 44, 128)),
    ("HAIR",      (96, 56, 32)),
    ("SHADOW",    (58, 46, 60)),
    ("DRONE",     (180, 188, 200)),
    ("DRONE_DK",  (100, 108, 124)),
    ("DRONE_EYE", (255, 48, 48)),
    ("MAGNET",    (220, 40, 40)),
    ("METAL",     (200, 200, 210)),
    ("BOOTS",     (40, 200, 220)),
    ("BOOTS_DK",  (20, 130, 150)),
    ("MULT",      (176, 64, 220)),
    ("MULT_LT",   (224, 160, 248)),
    ("SHIELD",    (64, 120, 248)),
    ("SHIELD_LT", (160, 200, 255)),
    ("HUDBG",     (24, 32, 48)),
    ("HUDBLUE",   (40, 120, 220)),
    ("HUDBLUE_LT", (120, 190, 255)),
    ("YELLOW",    (255, 224, 64)),
    ("POLE",      (70, 74, 82)),
    ("LAMP",      (255, 240, 180)),
    ("GREEN",     (80, 220, 80)),
    ("ORANGE",    (255, 150, 40)),
    ("CONC",      (168, 164, 156)),   # pillars
    ("CONC_DK",   (118, 114, 110)),
    ("GATE",      (104, 92, 108)),    # tunnel gate walls
    ("GATE_DK",   (66, 58, 72)),
    ("GATE_TRIM", (196, 176, 120)),
    ("BUSH",      (72, 152, 60)),
    ("BUSH_DK",   (40, 104, 44)),
    ("DUMP",      (44, 124, 92)),     # dumpster
    ("DUMP_DK",   (26, 82, 60)),
    ("PLAT",      (200, 188, 164)),   # station platform
    ("PLAT_DK",   (142, 130, 110)),
    ("PLAT_EDGE", (240, 208, 64)),
    ("SIG_RED",   (255, 64, 40)),     # signal post lamps
    ("SIG_GRN",   (64, 240, 96)),
]
NAMES = {n: i for i, (n, _) in enumerate(PALETTE)}

# Palette slots recoloured every frame to scroll the static background (see render.c).
# (name, first slot, slot count, base colour used for screenshots without a palette dump)
GROUPS = [
    ("TIE",   128, 16, "BALLAST"),
    ("WALK",  144, 16, "WALK0"),
    ("PLANK", 160, 32, "PLANK"),
    ("WINL",  192, 32, "FAC_A"),
    ("WINR",  224, 32, "FAC_B"),
]
