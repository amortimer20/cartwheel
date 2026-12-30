# Wii validation suite

Run `./build/cartwheel.exe tests/wii_suite` on desktop. In the devkitPPC container, run
`cmake --preset wii -B build-wii-test -DCARTWHEEL_WII_GAME=tests/wii_suite`
and `cmake --build build-wii-test`. Load `build-wii-test/cartwheel_wii.dol` in Dolphin or on Wii.

Tap left or right to change pages. The highlighted bar shows the current page.
Desktop A, B and Start are Z, X and Enter. On a sideways Wii Remote use 2, 1 and +.

1. **Cyan** — Watch the yellow cross with a white bottom-right pixel move through
   the hollow cyan box. The lower bar turns green during collider overlap.
   Check for clipped sprites and cyan rectangles on all four edges, with no wrapping.
2. **Gold** — A flashes 20 bars and requests 20 simultaneous blips for 16 voices.
   Listen for one short burst followed by silence. B alternates a one-second
   jingle (shrinking gold bar) and continuous looping (green bar). Start stops music.
   The bars show script requests. Check playback by ear.
3. **Red** — A triggers a deliberate error. B runs an infinite loop until the
   instruction limit stops it. After each error, reload with R on desktop,
   minus on Wii Remote or Classic Controller, or Z on GameCube. Expect the
   cyan page to animate again. Left from cyan goes straight back to red.
