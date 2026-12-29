"""The icons of the user interface as paths, all drawn for this project.

Used by mkfont.py for the bitmaps of the firmware. An icon stands on a canvas of fixed size that is centred in its key. Paths use the SVG commands M, L, H, V, Q, A and Z, upper or lower case.
"""

FILL = 0  # width 0 fills the path, every other value is the width of a stroke with round ends

KEY_SIZE = 24     # canvas of the icons on keys
STATUS_SIZE = 16  # canvas height of the small icons between texts


def circle(cx, cy, r):
    """Returns the path of a full circle."""
    return f"M{cx - r} {cy}a{r} {r} 0 1 0 {2 * r} 0a{r} {r} 0 1 0 {-2 * r} 0z"


STAR = "M300.0 9.0 L302.5 15.0 L309.0 15.6 L304.1 19.8 L305.6 26.2 L300.0 22.8 L294.4 26.2 L295.9 19.8 L291.0 15.6 L297.5 15.0 Z"
SMALL_STAR = "M7 1.4L8.8 5.6L13.4 6L9.9 9L11 13.5L7 11.1L3 13.5L4.1 9L0.6 6L5.2 5.6Z"
SPEAKER = "M10 175.5h3l4-3.5v12l-4-3.5h-3z"

# Name: (origin of the canvas in the coordinates of the paths, [(path, width), ...])
KEY_ICONS = {
    # Main view
    "PREV": ((14, 204), [("M34 208v16l-11-8zM19.5 208v16", 2)]),
    "NEXT": ((120, 204), [("M125 208v16l11-8zM139.5 208v16", 2)]),
    "STOP": ((67, 204), [("M73.5 209h11a1.5 1.5 0 0 1 1.5 1.5v11a1.5 1.5 0 0 1-1.5 1.5h-11a1.5 1.5 0 0 1-1.5-1.5v-11a1.5 1.5 0 0 1 1.5-1.5z", FILL)]),
    "PAUSE": ((0, 0), [("M7 5h3.2v14h-3.2zM13.8 5h3.2v14h-3.2z", FILL)]),
    "PLAY": ((0, 0), [("M7.5 4.5v15l12-7.5z", FILL), ("M7.5 4.5v15l12-7.5z", 1.5)]),
    "MINUS": ((173, 204), [("M178 216h15", 2.4)]),
    "PLUS": ((226, 204), [("M231 216h15M238.5 208.5v15", 2.4)]),
    "LIST": ((280, 204), [("M286 209h15M286 216h15M286 223h15", 2), ("M280 208h2v2h-2zM280 215h2v2h-2zM280 222h2v2h-2z", FILL)]),
    "FOLDER": ((0, 0), [("M3 6h6.4l2.2 2.6h9.4v11h-18z", 2)]),
    "STAR": ((288, 6), [(STAR, 1.8)]),
    "STAR_FULL": ((288, 6), [(STAR, FILL), (STAR, 1.8)]),
    "SHUFFLE": ((0, 0), [("M3 17.5h2.6q2 0 3.2-1.7l5.2-7.6q1.2-1.7 3.2-1.7h3M3 6.5h2.6q2 0 3.2 1.7l.8 1.2M13.2 14.6l.8 1.2q1.2 1.7 3.2 1.7h3", 2), ("M17.8 3.4l3.1 3.1-3.1 3.1M17.8 14.4l3.1 3.1-3.1 3.1", 2)]),
    # Lists
    "SLIDERS": ((222, 8), [("M225 13h18M225 20h18M225 27h18", 2), ("M228 10.5h4v5h-4zM236 17.5h4v5h-4zM229 24.5h4v5h-4z", FILL)]),
    "CLOSE": ((282, 8), [("M287 13l14 14M301 13l-14 14", 2)]),
    "UP": ((282, 77), [("M286 94l8-8 8 8", 2.4)]),
    "DOWN": ((282, 178), [("M286 187l8 8 8-8", 2.4)]),
    "LEVEL_UP": ((0, 0), [("M5 10.5l5-5 5 5M10 5.5v13h9", 2)]),
    "SEARCH": ((0, 0), [(circle(10.5, 10.5, 6.5), 2), ("M15.5 15.5l5.5 5.5", 2)]),
    # Menu and settings
    "OUTPUT": ((0, 0), [("M6 3h12v18h-12z", 2), (circle(12, 15, 3), 2), (circle(12, 7.2, 1.3), FILL)]),
    "BT": ((0, 0), [("M6.5 7.5l11 9-5.5 4.7v-18.4l5.5 4.7-11 9", 2)]),
    "WIFI": ((0, 0), [("M2.5 9.5q9.5-8.5 19 0M5.8 13.2q6.2-5.4 12.4 0M9.1 16.7q2.9-2.4 5.8 0", 2), (circle(12, 20, 1.5), FILL)]),
    "SETTINGS": ((0, 0), [(circle(12, 12, 6), 2), (circle(12, 12, 1.8), FILL), ("M12 6v-3.4M12 18v3.4M6 12h-3.4M18 12h3.4M7.76 7.76l-2.4-2.4M16.24 16.24l2.4 2.4M7.76 16.24l-2.4 2.4M16.24 7.76l2.4-2.4", 2.4)]),
    "INFO": ((0, 0), [(circle(12, 12, 9), 2), ("M12 11.5v5", 2.2), (circle(12, 7.7, 1.4), FILL)]),
    "LANGUAGE": ((0, 0), [(circle(12, 12, 9), 2), ("M12 3a4.2 9 0 1 0 0 18a4.2 9 0 1 0 0-18zM3 12h18", 1.6)]),
    "ZONE": ((0, 0), [(circle(12, 12, 9), 2), ("M12 6.8v5.2l3.8 2.4", 2)]),
    "BRIGHTNESS": ((0, 0), [(circle(12, 12, 4), 2), ("M12 2.6v2M12 19.4v2M2.6 12h2M19.4 12h2M5.35 5.35l1.4 1.4M17.25 17.25l1.4 1.4M5.35 18.65l1.4-1.4M17.25 6.75l1.4-1.4", 2)]),
    "ROTATE": ((0, 0), [("M4.6 9.2a8 8 0 0 1 14.8 0M19.4 14.8a8 8 0 0 1-14.8 0", 2), ("M19.8 4.4v4.9h-4.9M4.2 19.6v-4.9h4.9", 2)]),
    "TOUCH": ((0, 0), [(circle(12, 12, 6.5), 2), ("M12 2v6M12 16v6M2 12h6M16 12h6", 2)]),
    "CARD": ((0, 0), [("M6 3h8l4.5 4.5v13.5h-12.5z", 2), ("M9.2 6.5v3M12.2 6.5v3M15.2 8.5v1", 1.6)]),
    "RADIO": ((0, 0), [("M3.5 9h17v11h-17z", 2), ("M7 9l10-5.5", 2), ("M8.5 14.5m-2.4 0a2.4 2.4 0 1 0 4.8 0a2.4 2.4 0 1 0-4.8 0", 1.8), ("M14.5 13h3M14.5 16.2h3", 1.8)]),
    "DAC": ((0, 0), [("M9 2.5h6v6h-6zM7 8.5h10v7h-10z", 2), ("M12 15.5v6", 2.4)]),
}

# Name: (width of the canvas, origin, [(path, width), ...])
STATUS_ICONS = {
    "SPEAKER": (18, (9, 170), [(SPEAKER, FILL), ("M20 175q2 3 0 6M22.5 173q3.5 5 0 10", 1.5)]),
    "MUTE": (18, (9, 170), [(SPEAKER, FILL), ("M20.5 175.5l5 5M25.5 175.5l-5 5", 1.5)]),
    "BT_SMALL": (12, (276, 170), [("M278.5 174l7 7-3.5 3.5v-13l3.5 3.5-7 7", 1.5)]),
    "WIFI_SMALL": (18, (294, 170), [("M296 176q7-6 14 0M298.6 179q4.4-3.8 8.8 0", 1.6), ("M301.4 182.4a1.6 1.6 0 1 0 3.2 0a1.6 1.6 0 1 0-3.2 0", FILL)]),
    "STAR_SMALL": (14, (0, -1), [(SMALL_STAR, FILL)]),
    "FOLDER_SMALL": (16, (0, 0), [("M1.5 3.5h4.6l1.6 1.8h6.8v8.2h-13z", FILL), ("M1.5 3.5h4.6l1.6 1.8h6.8v8.2h-13z", 1.2)]),
    "NOTE_SMALL": (16, (0, 0), [("M6 12v-8.6l6.5-1.4v8.6", 1.5), ("M2.4 12a1.9 1.7 0 1 0 3.8 0a1.9 1.7 0 1 0-3.8 0M8.9 10.6a1.9 1.7 0 1 0 3.8 0a1.9 1.7 0 1 0-3.8 0", FILL)]),
}
