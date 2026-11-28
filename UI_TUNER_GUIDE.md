# CYD UI tuner

Open `UI_TUNER.html` in a desktop browser. Keep `tft-fonts.js` and `UI_TUNER_EDITOR.js` alongside it. No server, installation, or external dependencies are required.

- Choose one of four pages and a layer. Click/drag text directly; text wins over background redraw regions. Use **Pick → Geometry only**, the element menu, or layer list to select a card, icon, divider, or redraw region.
- Edit text (including multiple lines), left/center/right anchor alignment, native TFT font ID, color, X/Y, or geometry width/height. Geometry changes do not move child text. Unsupported glyphs are listed; numeric fonts 6/7 do not support arbitrary words.
- Arrow keys nudge the selection 1 logical pixel; Shift+arrow nudges 10. Shortcuts do not intercept typing in form controls. Ctrl/Cmd+Z undoes; Ctrl/Cmd+Shift+Z or Ctrl/Cmd+Y redoes. Focus the canvas/body or an action button to use editor shortcuts. Dragging is a single undo step; field input is recorded per change. History is limited to 100 edits and is not retained after reload.
- Grid is an optional overlay. Snap uses the editable 1–64 pixel step for dragging and X/Y input. Arrow nudges intentionally remain exact 1/10 pixel steps. Zoom changes the real display size; scroll the preview when zoomed beyond available space. All exported positions remain 320×240 logical pixels.
- Inspector reports measured multiline TFT advance dimensions, selection bounds, unsupported characters, and out-of-screen warnings. Off-screen positions are allowed intentionally (bounded to ±4096). Size values must be positive integers, at most 4096.
- Changes are saved locally in this browser when storage is available. Storage errors are reported without blocking editing. Browser/file-origin policies can restrict persistence: export regularly.
- **Download layout JSON** exports all four pages, including unchanged text, geometry, source metadata, tab rectangles, and conditional fallback text. The read-only JSON view updates after every edit. Preview-only grid and zoom are not exported.
- **Import JSON** accepts the existing complete snapshot format. All four pages, expected text/geometry IDs, numeric bounds, geometry types, font IDs, colors and alignment are validated before any edit is applied. Invalid imports leave current edits and history untouched. Navigation rectangles and conditional fallback text are reference/derived metadata, not independently editable; import reconstructs them from the original tab defaults and imported icon positions.
- **Reset page** asks for confirmation and resets only the current page; it is undoable. It does not reset other pages.

**JSON requires manual firmware translation.** This editor does not generate firmware, update `ClockWeatherCYD/ClockWeatherCYD.ino`, connect to the device, or flash it. Transfer intended values into the matching firmware draw calls and account for runtime centering, dynamic text, and color rules. Preview text edits are sample values, not live sensor settings. Clock defaults retain Font 7 HH:MM and smaller Font 4 :SS.

