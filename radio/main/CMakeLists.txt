idf_component_register(
    SRCS "main.c" "app.c" "audio_out.c" "board.c" "bt_audio.c" "console.c" "decoder.c" "exchange.c" "folder.c" "fonts.c" "gfx.c" "json.c" "lcd.c"
         "net.c" "pages.c" "player.c" "radio.c" "sdcard.c" "settings.c" "shuffle.c" "stations.c" "stats.c" "stream.c" "tags.c" "text.c" "touch.c"
         "ui.c" "utf8.c" "view.c" "view_card.c" "wallclock.c" "web.c"
    INCLUDE_DIRS "."
    EMBED_FILES "www/radio.html.gz" "www/setup.html.gz")
